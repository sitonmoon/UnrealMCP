from __future__ import annotations

import ctypes
import json
import os
import re
import socket
import struct
import sys
import threading
import time
import uuid
from pathlib import Path
from typing import Any, Optional

from unrealmcp import exec_log
from unrealmcp.error_details import promote_error_details
from unrealmcp.paths import saved_dir

DEFAULT_HOST = os.environ.get("UNREALMCP_HOST", "127.0.0.1")
DEFAULT_TIMEOUT = float(os.environ.get("UNREALMCP_TIMEOUT", "125"))
CONNECT_TIMEOUT = 10.0
MAX_MESSAGE_BYTES = 16 * 1024 * 1024
_ERROR_ACCESS_DENIED = 5
_SYNCHRONIZE = 0x00100000

# Only for tools that do not accept a timeout parameter. A tool signature default is
# authoritative; keep those values out of this table so the two cannot drift.
METHOD_TIMEOUTS: dict[str, float] = {
    "editor.ping": 15.0,
    "asset.get_reference_report": 90.0,
}

_SUGGESTION_RE = re.compile(r"Did you mean:\s*(.+?)\?")
_FUNCTION_RE = re.compile(r"Function '([^']+)' was not found on ([^\s]+)")
_PROPERTY_RE = re.compile(r"(?:Field|Property) '([^']+)'")
_REQUESTED_RE = re.compile(r"Asset not found:\s*(\S+)")
_ACTOR_RE = re.compile(r"Actor '([^']+)' was not found")
_LEVEL_RE = re.compile(r"Loaded level '([^']+)' was not found")
_DETAIL_CODES = {
    "AssetNotFound",
    "FunctionNotFound",
    "PropertyNotFound",
    "BoneNotFound",
    "PinNotFound",
    "WidgetNotFound",
    "LevelNotFound",
    "ActorNotFound",
}


def _enrich_error(response: Any) -> Any:
    if not isinstance(response, dict) or response.get("ok") is not False:
        return response
    error = response.get("error")
    if not isinstance(error, dict):
        return response
    message = error.get("message")
    if not isinstance(message, str):
        return response

    existing = error.get("details")
    details = dict(existing) if isinstance(existing, dict) else {}
    changed = False
    if "candidates" not in details:
        # Every namespace puts suggestions inline as "Did you mean: ...?"; promote them
        # here so clients get structured candidates without per-handler plumbing.
        match = _SUGGESTION_RE.search(message)
        if match:
            candidates = [part.strip() for part in match.group(1).split(",") if part.strip()]
            if candidates:
                details["candidates"] = candidates[:5]
                changed = True
    changed = promote_error_details(message, details) or changed
    code = error.get("code")
    if code == "AssetNotFound":
        if "requested" not in details:
            match = _REQUESTED_RE.search(message)
            if match:
                details["requested"] = match.group(1)
                changed = True
        if "hint" not in details:
            details["hint"] = (
                "Use asset_exists to check a path without an error; "
                "asset_delete and asset_delete_many accept ignore_missing for cleanup."
            )
            changed = True
    elif code == "FunctionNotFound":
        match = _FUNCTION_RE.search(message)
        if match:
            details.setdefault("function", match.group(1))
            details.setdefault("class", match.group(2))
            changed = True
    elif code == "PropertyNotFound" and "property" not in details:
        match = _PROPERTY_RE.search(message)
        if match:
            details["property"] = match.group(1)
            changed = True
    elif code == "ActorNotFound":
        match = _ACTOR_RE.search(message)
        if match:
            details.setdefault("actor", match.group(1))
            changed = True
        if "hint" not in details:
            details["hint"] = "Use level_list_actors to see actor names and labels; labels are accepted."
            changed = True
    elif code == "LevelNotFound":
        match = _LEVEL_RE.search(message)
        if match:
            details.setdefault("level", match.group(1))
            changed = True
        if "hint" not in details:
            details["hint"] = "Use level_get_current to see loaded levels and streaming levels."
            changed = True
    if changed:
        error["details"] = details
    return response


class EditorUnavailable(Exception):
    def __init__(self, message: str, reason: str = "Unavailable", *, sent: bool = False) -> None:
        super().__init__(message)
        self.reason = reason
        # True once the whole request frame was written to the socket. A failure after that
        # point may still have run in the editor, so callers must not retry blindly.
        self.sent = sent


class _RequestNotSent(OSError):
    """Connection failure before the request frame was fully written; safe to retry."""


def _env_port_override() -> Optional[int]:
    raw = os.environ.get("UNREALMCP_PORT")
    if raw is None or raw.strip() == "":
        return None
    return int(raw)


def default_port_file() -> Path:
    env = os.environ.get("UNREALMCP_PORT_FILE")
    if env:
        return Path(env)
    return saved_dir() / "UnrealMCPPort.txt"


def _pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    kernel32 = ctypes.windll.kernel32
    handle = kernel32.OpenProcess(_SYNCHRONIZE, False, pid)
    if handle:
        kernel32.CloseHandle(handle)
        return True
    return kernel32.GetLastError() == _ERROR_ACCESS_DENIED


def read_port_file(path: Path) -> tuple[int, int]:
    if not path.is_file():
        raise EditorUnavailable(f"Port file not found: {path}", "PortFileMissing")
    try:
        text = path.read_text(encoding="utf-8")
    except OSError as exc:
        raise EditorUnavailable(f"Failed to read port file {path}: {exc}", "PortFileUnreadable") from exc

    port: Optional[int] = None
    pid: Optional[int] = None
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or "=" not in line:
            continue
        key, _, value = line.partition("=")
        key = key.strip().lower()
        value = value.strip()
        try:
            parsed = int(value)
        except ValueError as exc:
            raise EditorUnavailable(f"Invalid port file {path}: expected integer values", "InvalidPortFile") from exc
        if key == "port":
            port = parsed
        elif key == "pid":
            pid = parsed

    if port is None or pid is None:
        raise EditorUnavailable(f"Invalid port file {path}: expected port= and pid=", "InvalidPortFile")
    if not _pid_alive(pid):
        raise EditorUnavailable(
            f"Unreal Editor process {pid} from {path} is not running (stale port file)",
            "ProcessDead",
        )
    return port, pid


def _log_call_end(
    request_id: str,
    method: str,
    elapsed_ms: float,
    response: Optional[dict[str, Any]],
) -> None:
    if response is None:
        exc = sys.exc_info()[1]
        error = {
            "code": type(exc).__name__ if exc else "Unknown",
            "message": str(exc) if exc else "no response",
        }
        exec_log.log_info(
            f"End id={request_id} method={method} ok=0 elapsed_ms={elapsed_ms:.0f} "
            f"error={exec_log.compact_json(error)}"
        )
        return
    if response.get("ok"):
        result = response.get("result")
        if isinstance(result, dict) and "png_base64" in result:
            result = dict(result)
            encoded = result.get("png_base64")
            result["png_base64"] = f"<{len(encoded) if isinstance(encoded, str) else 0} chars>"
        text, size = exec_log.compact_json_with_size(result)
        exec_log.log_info(
            f"End id={request_id} method={method} ok=1 elapsed_ms={elapsed_ms:.0f} "
            f"bytes={size} result={text}"
        )
        return
    exec_log.log_info(
        f"End id={request_id} method={method} ok=0 elapsed_ms={elapsed_ms:.0f} "
        f"error={exec_log.compact_json(response.get('error'))}"
    )


class EditorClient:
    """Length-prefixed JSON TCP client for the UnrealMCP editor plugin."""

    def __init__(
        self,
        host: str = DEFAULT_HOST,
        port: Optional[int] = None,
        timeout: float = DEFAULT_TIMEOUT,
        port_file: Optional[os.PathLike[str] | str] = None,
    ) -> None:
        self.host = host
        self.port = port if port is not None else _env_port_override()
        self.timeout = timeout
        self.port_file = Path(port_file) if port_file is not None else default_port_file()
        self._sock: Optional[socket.socket] = None
        self._lock = threading.Lock()
        self._last_endpoint = f"{self.host}:<port-file>"

    def close(self) -> None:
        with self._lock:
            self._close_unlocked()

    def _port_file_mtime(self) -> Optional[int]:
        if self.port is not None:
            return None
        try:
            return self.port_file.stat().st_mtime_ns
        except OSError:
            return None

    def _request_with_port_retry(
        self,
        payload: dict[str, Any],
        recv_timeout: float,
        port_mtime: Optional[int],
    ) -> dict[str, Any]:
        try:
            return self._request(payload, recv_timeout)
        except TimeoutError:
            raise
        except (OSError, EditorUnavailable) as exc:
            # Only replay requests that never reached the editor. A restarted editor publishes
            # a new port file, but the previous process may already have executed the request.
            if getattr(exc, "sent", True):
                raise
            if self.port is None and self._port_file_mtime() != port_mtime:
                return self._request(payload, recv_timeout)
            raise

    def call(
        self,
        method: str,
        params: Optional[dict[str, Any]] = None,
        timeout: Optional[float] = None,
    ) -> dict[str, Any]:
        payload: dict[str, Any] = {
            "id": str(uuid.uuid4()),
            "method": method,
            "params": params or {},
        }
        if self.port is None:
            self._last_endpoint = f"{self.host}:<port-file>"
        requested_timeout = timeout if timeout is not None else METHOD_TIMEOUTS.get(method)
        recv_timeout = self.timeout
        if requested_timeout is not None:
            payload["timeout"] = float(requested_timeout)
            # Wait slightly longer than the editor so a Timeout JSON can arrive.
            recv_timeout = float(requested_timeout) + 5.0

        request_id = payload["id"]
        port_mtime = self._port_file_mtime()
        exec_log.log_info(
            f"Begin id={request_id} method={method} params={exec_log.compact_json(payload['params'])}"
        )
        start = time.perf_counter()
        response: Optional[dict[str, Any]] = None
        try:
            try:
                response = self._request_with_port_retry(payload, recv_timeout, port_mtime)
            except TimeoutError as exc:
                response = {
                    "ok": False,
                    "error": {
                        "code": "Timeout",
                        "message": (
                            f"Editor did not respond within {recv_timeout:.0f}s ({exc}) "
                            f"at {self._last_endpoint}"
                        ),
                        "details": {
                            "still_running": True,
                            "sent": True,
                            "timeout_ms": int(recv_timeout * 1000),
                            "endpoint": self._last_endpoint,
                            "request_id": request_id,
                            "hint": (
                                "The editor may still be executing this request. Poll the matching "
                                "state tool before retrying a write."
                            ),
                        },
                    },
                }
                return response
            except (OSError, EditorUnavailable, json.JSONDecodeError, ValueError) as exc:
                reason = getattr(exc, "reason", type(exc).__name__)
                sent = bool(getattr(exc, "sent", False))
                details: dict[str, Any] = {
                    "reason": reason,
                    "endpoint": self._last_endpoint,
                    "request_id": request_id,
                    "sent": sent,
                }
                if sent:
                    details["may_have_executed"] = True
                    details["hint"] = (
                        "The request reached the editor but no response arrived. Its effects may "
                        "still have landed; poll the matching state tool before retrying a write."
                    )
                else:
                    details["hint"] = "The request was not delivered; retrying it is safe."
                response = {
                    "ok": False,
                    "error": {
                        "code": "EditorUnavailable",
                        "message": (
                            f"{str(exc).rstrip('.')}. Start Unreal Editor with the UnrealMCP plugin "
                            f"loaded if it is not running."
                        ),
                        "details": details,
                    },
                }
                return response

            if not isinstance(response, dict):
                response = {
                    "ok": False,
                    "error": {"code": "InvalidResponse", "message": "Editor returned a non-object JSON payload"},
                }
            return response
        finally:
            elapsed_ms = (time.perf_counter() - start) * 1000.0
            _log_call_end(request_id, method, elapsed_ms, response)

    def _request(self, payload: dict[str, Any], timeout: Optional[float] = None) -> dict[str, Any]:
        data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        if len(data) > MAX_MESSAGE_BYTES:
            raise ValueError("Request exceeds maximum message size")

        recv_timeout = self.timeout if timeout is None else timeout
        with self._lock:
            try:
                try:
                    return self._exchange_unlocked(data, recv_timeout)
                except _RequestNotSent:
                    # Nothing was dispatched, so replaying the same request id is safe.
                    self._close_unlocked()
                    return self._exchange_unlocked(data, recv_timeout)
            finally:
                self._close_unlocked()

    def _resolve_port_unlocked(self) -> int:
        if self.port is not None:
            return self.port
        port, _pid = read_port_file(self.port_file)
        return port

    def _exchange_unlocked(self, data: bytes, recv_timeout: float) -> dict[str, Any]:
        try:
            sock = self._connect_unlocked(recv_timeout)
        except OSError as exc:
            raise _RequestNotSent(f"Cannot connect to the editor: {exc}") from exc
        sock.settimeout(recv_timeout)
        try:
            sock.sendall(struct.pack(">I", len(data)) + data)
        except OSError as exc:
            # An incomplete frame is never dispatched, so replaying is safe.
            raise _RequestNotSent(f"Failed to send the request: {exc}") from exc

        response_bytes = self._recv_message_unlocked(sock)
        try:
            response = json.loads(response_bytes.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise EditorUnavailable(
                f"Editor returned an invalid JSON response: {exc}", "InvalidResponse", sent=True
            ) from exc
        if not isinstance(response, dict):
            raise EditorUnavailable(
                "Editor returned a non-object JSON payload", "InvalidResponse", sent=True
            )
        response = _enrich_error(response)
        if response.get("deduplicated") and isinstance(response.get("result"), dict):
            response["result"].setdefault("transport_deduplicated", True)
        return response

    def _connect_unlocked(self, connect_timeout: Optional[float] = None) -> socket.socket:
        self._close_unlocked()
        port = self._resolve_port_unlocked()
        self._last_endpoint = f"{self.host}:{port}"
        timeout = self.timeout if connect_timeout is None else min(connect_timeout, CONNECT_TIMEOUT)
        sock = socket.create_connection((self.host, port), timeout=timeout)
        sock.settimeout(self.timeout)
        self._sock = sock
        exec_log.log_info(f"Connected {self._last_endpoint}")
        return sock

    def _recv_message_unlocked(self, sock: socket.socket) -> bytes:
        header = self._recv_exact_unlocked(sock, 4)
        length = struct.unpack(">I", header)[0]
        if length <= 0 or length > MAX_MESSAGE_BYTES:
            raise EditorUnavailable(
                f"Invalid response length: {length}", "InvalidResponse", sent=True
            )
        return self._recv_exact_unlocked(sock, length)

    def _recv_exact_unlocked(self, sock: socket.socket, size: int) -> bytes:
        chunks = bytearray()
        while len(chunks) < size:
            try:
                chunk = sock.recv(size - len(chunks))
            except TimeoutError:
                raise
            except OSError as exc:
                raise EditorUnavailable(
                    f"Connection lost after the request was sent: {exc}", "ConnectionLost", sent=True
                ) from exc
            if not chunk:
                raise EditorUnavailable(
                    "Editor closed the connection before responding", "ConnectionLost", sent=True
                )
            chunks.extend(chunk)
        return bytes(chunks)

    def _close_unlocked(self) -> None:
        if self._sock is not None:
            try:
                self._sock.close()
            except OSError:
                pass
            self._sock = None
