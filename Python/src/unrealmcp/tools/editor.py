from __future__ import annotations

import socket
import time
from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.tools._common import unwrap as _unwrap
from unrealmcp.transport.editor_client import (
    DEFAULT_HOST,
    EditorClient,
    EditorUnavailable,
    _pid_alive,
    default_port_file,
    read_port_file,
)


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def editor_ping() -> dict[str, Any]:
        """Check whether the Unreal Editor UnrealMCP plugin is running. Requires the editor to be open.

        configuration is the running editor build: Debug, DebugGame, Development, Shipping, Test, or Unknown.
        """
        return _unwrap(client.call(messages.EDITOR_PING))

    @mcp.tool()
    def editor_status() -> dict[str, Any]:
        """Report the editor port file, process, and TCP port state without contacting the editor.

        status is running when the recorded port accepts a connection, starting when the process is
        alive but the port is closed, stale when the process is gone, or not_running when there is no
        port file. reason is PortFileMissing, InvalidPortFile, ProcessDead, or Unreachable.
        Use it to diagnose EditorUnavailable errors without waiting for a ping timeout.
        """
        path = default_port_file()
        result: dict[str, Any] = {
            "port_file": str(path),
            "port_file_exists": path.is_file(),
            "port": None,
            "pid": None,
            "process_alive": False,
            "port_open": False,
            "status": "not_running",
            "reason": "",
        }
        try:
            port, pid = read_port_file(path)
        except EditorUnavailable as exc:
            result["reason"] = exc.reason
            result["status"] = "stale" if exc.reason == "ProcessDead" else "not_running"
            return result

        result.update(port=port, pid=pid, process_alive=True)
        try:
            with socket.create_connection((DEFAULT_HOST, port), timeout=0.5):
                result["port_open"] = True
        except OSError:
            result["reason"] = "Unreachable"
        result["status"] = "running" if result["port_open"] else "starting"
        return result

    @mcp.tool()
    def editor_get_request_result(request_id: str, timeout: float = 15.0) -> dict[str, Any]:
        """Fetch the cached result of an earlier request by its request id.

        Use error.details.request_id from a Timeout or EditorUnavailable response instead of
        resending a write. found=true carries ok plus the original result or error, and age_ms.
        The editor keeps responses for 120 seconds. A request that is still running is awaited
        up to timeout and then returns its result; an unknown or expired id returns
        RequestNotFound with a hint.
        """
        return _unwrap(
            client.call(
                messages.EDITOR_REQUEST_RESULT,
                {"request_id": request_id},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def editor_cancel_request(request_id: str) -> dict[str, Any]:
        """Ask the editor to stop a long-running scan request.

        request_id is the id from error.details.request_id, or the id you sent. The cancel is
        handled off the game thread, so it can reach a request that is still executing. Scans that
        poll cancellation stop with stopped_reason=cancelled and total_exact=false; writes and
        non-scanning tools finish normally. requested=false means that id is not running now
        (it finished, failed, or never started) - fetch it with editor_get_request_result.
        """
        return _unwrap(
            client.call(messages.EDITOR_CANCEL_REQUEST, {"request_id": request_id})
        )

    @mcp.tool()
    def editor_quit(discard_dirty: bool = False) -> dict[str, Any]:
        """Ask the editor to quit; the response is sent before the engine shuts down.

        discard_dirty: default false. When the editor has unsaved packages, the call returns
        error.code DirtyPackages with error.details.packages and does not quit.
        Set discard_dirty=true only when the user explicitly wants to discard those changes;
        discarded changes cannot be recovered after the editor exits.
        The result has requested, already_quitting, discard_dirty, discarded, dirty_count,
        dirty_packages, quits_in_ms, and pie_active. quits_in_ms is 0 because the exit starts
        immediately after the response. NoEditor, EditorBusy, and LightingBuildInProgress mean
        nothing was scheduled. Poll the process to confirm it exited.
        """
        return _unwrap(
            client.call(messages.EDITOR_QUIT, {"discard_dirty": discard_dirty})
        )

    @mcp.tool()
    def editor_wait_ready(timeout: float = 120.0, interval: float = 2.0) -> dict[str, Any]:
        """Wait until the editor port file exists, its PID is alive, and editor_ping succeeds.

        timeout: total seconds to wait (0-600). interval: seconds between attempts (0.2-5).
        Returns ready, port, pid, waited_ms, and last_error. Does not raise when the editor
        never becomes ready; ready is false instead. Use it right after starting the editor.
        """
        limit = max(0.0, min(float(timeout), 600.0))
        step = max(0.2, min(float(interval), 5.0))
        port_file = default_port_file()
        start = time.monotonic()
        last_error = ""
        port: Any = None
        pid: Any = None
        while True:
            waited_ms = int((time.monotonic() - start) * 1000)
            try:
                content = port_file.read_text(encoding="utf-8")
                port = None
                pid = None
                for line in content.splitlines():
                    key, _, value = line.partition("=")
                    if key == "port":
                        port = int(value)
                    elif key == "pid":
                        pid = int(value)
                if pid is None or not _pid_alive(pid):
                    last_error = f"Editor process from {port_file.name} is not running"
                elif port is None:
                    last_error = f"{port_file.name} has no port"
                else:
                    response = client.call(
                        messages.EDITOR_PING,
                        {},
                        timeout=max(1.0, min(5.0, step)),
                    )
                    if response.get("ok"):
                        return {
                            "ready": True,
                            "port": port,
                            "pid": pid,
                            "waited_ms": waited_ms,
                            "last_error": "",
                        }
                    error = response.get("error") or {}
                    last_error = str(error.get("message") or "editor_ping failed")
            except Exception as exc:
                last_error = f"{type(exc).__name__}: {exc}"

            if waited_ms >= limit * 1000:
                return {
                    "ready": False,
                    "port": port,
                    "pid": pid,
                    "waited_ms": waited_ms,
                    "last_error": last_error,
                }
            time.sleep(step)
