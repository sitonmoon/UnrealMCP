from __future__ import annotations

import difflib
import re
import time
from datetime import datetime, timedelta
from pathlib import Path
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.paths import editor_log_name, relative_to_saved as _relative, saved_dir
from unrealmcp.tools._common import error_response as _error, parse_time_arg, parse_ue_log_time

_MAX_FILE_BYTES = 100 * 1024 * 1024
_MAX_SCAN_LINES = 2_000_000
_MAX_SCAN_SECONDS = 20.0
_TAIL_SCAN_SECONDS = 10.0
_DEFAULT_LOG = editor_log_name()


def _resolve_log(file: str) -> Path:
    root = saved_dir().resolve()
    candidate = Path(file)
    resolved = candidate.resolve() if candidate.is_absolute() else (root / file).resolve()
    if not resolved.is_file() and not candidate.is_absolute():
        for sub in ("Logs", "UnrealMCP_Py"):
            alternative = (root / sub / file).resolve()
            if alternative.is_file():
                resolved = alternative
                break
    try:
        resolved.relative_to(root)
    except ValueError:
        raise ValueError(f"Log file must be under {root}: {file}")
    if not resolved.is_file():
        raise FileNotFoundError(f"Log file not found: {file}")
    if resolved.stat().st_size > _MAX_FILE_BYTES:
        raise ValueError(f"FileTooLarge: {file} is larger than {_MAX_FILE_BYTES} bytes")
    return resolved


def _log_names() -> list[str]:
    root = saved_dir().resolve()
    names: list[str] = []
    for directory in (root / "Logs", root / "UnrealMCP_Py"):
        if directory.is_dir():
            names.extend(path.name for path in directory.glob("*.log"))
    return sorted(set(names))


def _log_error(exc: Exception) -> dict[str, Any]:
    message = str(exc)
    if isinstance(exc, FileNotFoundError):
        requested = message.split(":", 1)[-1].strip() if ":" in message else message
        candidates = difflib.get_close_matches(requested, _log_names(), n=5, cutoff=0.4)
        return _error(
            "LogNotFound",
            message,
            {"kind": "log", "requested": requested, "candidates": candidates},
        )
    if message.startswith("FileTooLarge:"):
        return _error("FileTooLarge", message.split(":", 1)[1].strip())
    if "must be under" in message:
        return _error("InvalidPath", message)
    return _error("LogUnavailable", message)


def _read_lines(path: Path) -> list[str]:
    return path.read_text(encoding="utf-8", errors="replace").splitlines()


def _collect_context(path: Path, line_numbers: list[int], radius: int) -> dict[int, str]:
    ranges: list[tuple[int, int]] = []
    for number in sorted(line_numbers):
        start = max(1, number - radius)
        end = number + radius
        if ranges and start <= ranges[-1][1] + 1:
            ranges[-1] = (ranges[-1][0], max(ranges[-1][1], end))
        else:
            ranges.append((start, end))

    collected: dict[int, str] = {}
    range_index = 0
    with path.open("r", encoding="utf-8", errors="replace") as handle:
        for number, text in enumerate(handle, start=1):
            while range_index < len(ranges) and number > ranges[range_index][1]:
                range_index += 1
            if range_index >= len(ranges):
                break
            if number >= ranges[range_index][0]:
                collected[number] = text.rstrip("\r\n")
    return collected


def search_log(
    pattern: str,
    file: str = _DEFAULT_LOG,
    regex: bool = False,
    max_matches: Optional[int] = None,
    context: int = 0,
    ignore_case: bool = True,
    offset: int = 0,
    limit: Optional[int] = None,
    time_from: str = "",
    time_to: str = "",
    last_minutes: Optional[int] = None,
) -> dict[str, Any]:
    """Search one log file and return the log_search payload."""
    if not pattern:
        return _error("InvalidRequest", "pattern is required")
    if last_minutes is not None and time_from:
        return _error("InvalidRequest", "pass either last_minutes or time_from, not both")
    try:
        start_time = parse_time_arg(time_from)
        end_time = parse_time_arg(time_to)
    except ValueError as exc:
        return _error("InvalidRequest", str(exc))
    if last_minutes is not None:
        minutes = max(1, min(int(last_minutes), 1440))
        start_time = datetime.now() - timedelta(minutes=minutes)

    try:
        path = _resolve_log(file)
    except (ValueError, FileNotFoundError) as exc:
        return _log_error(exc)

    if max_matches is not None and limit is not None:
        return _error("AmbiguousLimit", "pass either limit or max_matches, not both")
    requested_limit = 200 if limit is None else int(limit)
    page_limit = max(1, min(int(max_matches) if max_matches is not None else requested_limit, 1000))
    page_offset = max(0, int(offset))
    context_lines = max(0, min(int(context), 20))
    flags = re.IGNORECASE if ignore_case else 0
    try:
        if regex:
            matcher = re.compile(pattern, flags)
            matches_at = lambda text: matcher.search(text) is not None
        else:
            needle = pattern.lower() if ignore_case else pattern
            matches_at = lambda text: (needle in text.lower()) if ignore_case else (needle in text)
    except re.error as exc:
        return _error("InvalidPattern", str(exc))

    windowed = start_time is not None or end_time is not None
    started = time.monotonic()
    matches: list[dict[str, Any]] = []
    total = 0
    scanned = 0
    skipped_no_time = 0
    stopped_reason = ""
    current_time: Optional[datetime] = None
    try:
        with path.open("r", encoding="utf-8", errors="replace") as handle:
            for index, text in enumerate(handle):
                text = text.rstrip("\r\n")
                if scanned >= _MAX_SCAN_LINES or time.monotonic() - started > _MAX_SCAN_SECONDS:
                    stopped_reason = "lines" if scanned >= _MAX_SCAN_LINES else "time"
                    break
                scanned += 1
                parsed = parse_ue_log_time(text)
                if parsed is not None:
                    current_time = parsed
                if windowed:
                    if current_time is None:
                        skipped_no_time += 1
                        continue
                    if start_time is not None and current_time < start_time:
                        continue
                    if end_time is not None and current_time > end_time:
                        continue
                if not matches_at(text):
                    continue
                if page_offset <= total < page_offset + page_limit:
                    matches.append(
                        {
                            "line": index + 1,
                            "text": text,
                            "time": current_time.isoformat(timespec="milliseconds") if current_time else None,
                            "time_unix": current_time.timestamp() if current_time else None,
                            "context": [],
                        }
                    )
                total += 1
    except OSError as exc:
        return _error("LogUnavailable", f"Unable to read {file}: {exc}")

    if context_lines and matches:
        context_map = _collect_context(path, [row["line"] for row in matches], context_lines)
        for row in matches:
            line_number = row["line"]
            row["context"] = [
                {"line": number, "text": context_map[number]}
                for number in range(max(1, line_number - context_lines), line_number + context_lines + 1)
                if number in context_map
            ]

    return {
        "file": _relative(path),
        "path": str(path),
        "pattern": pattern,
        "regex": regex,
        "time_from": start_time.isoformat(timespec="milliseconds") if start_time else None,
        "time_to": end_time.isoformat(timespec="milliseconds") if end_time else None,
        "scanned_lines": scanned,
        "skipped_no_timestamp": skipped_no_time,
        "total": total,
        "total_exact": not stopped_reason,
        "offset": page_offset,
        "limit": page_limit,
        "count": len(matches),
        "returned": len(matches),
        "truncated": page_offset + len(matches) < total or bool(stopped_reason),
        "stopped_reason": stopped_reason,
        "elapsed_ms": round((time.monotonic() - started) * 1000.0),
        "matches": matches,
    }


def register(mcp: MCPServer) -> None:
    @mcp.tool()
    def log_list(offset: int = 0, limit: int = 50) -> dict[str, Any]:
        """List editor and MCP Python log files under <Project>/Saved.

        Each file has file (relative to Saved), path (absolute), size, and modified (Unix time).
        Files are sorted newest first, ties by file name, and paged by offset/limit (default 50, max 500; limit=0
        clamps to 1). total is the full file count, count is this page, and truncated reports
        more files. skipped counts log files that disappeared or could not be read.
        Does not require the editor to be running.
        """
        root = saved_dir().resolve()
        files: list[dict[str, Any]] = []
        skipped = 0
        for directory in (root / "Logs", root / "UnrealMCP_Py"):
            if not directory.is_dir():
                continue
            for path in directory.glob("*.log"):
                try:
                    stat = path.stat()
                except OSError:
                    skipped += 1
                    continue
                files.append(
                    {
                        "file": _relative(path.resolve()),
                        "path": str(path.resolve()),
                        "size": stat.st_size,
                        "modified": stat.st_mtime,
                    }
                )
        files.sort(key=lambda item: (-item["modified"], item["file"]))
        page_offset = max(0, int(offset))
        page_limit = min(max(1, int(limit)), 500)
        page = files[page_offset : page_offset + page_limit]
        return {
            "root": str(root),
            "total": len(files),
            "total_exact": True,
            "offset": page_offset,
            "limit": page_limit,
            "count": len(page),
            "truncated": page_offset + len(page) < len(files),
            "skipped": skipped,
            "files": page,
        }

    @mcp.tool()
    def log_tail(
        file: str = _DEFAULT_LOG,
        lines: int = 200,
        contains: str = "",
    ) -> dict[str, Any]:
        """Return the last lines of a log file, optionally filtered by a substring.

        file: name under Saved/Logs or Saved/UnrealMCP_Py, such as <ProjectName>.log.
        lines: 1-5000. contains: case-insensitive substring filter.
        Each returned item has line (1-based in the file) and text. The scan keeps only the last
        matching lines in memory and stops after 10 seconds; file_lines is the scanned line count
        (file_lines_exact=false when the time budget stopped it) and truncated reports that older
        matching lines were omitted. Does not require the editor to be running.
        """
        try:
            path = _resolve_log(file)
        except (ValueError, FileNotFoundError) as exc:
            return _log_error(exc)

        needle = contains.lower()
        limit = max(1, min(int(lines), 5000))
        tail: list[tuple[int, str]] = []
        scanned = 0
        dropped = 0
        stopped = ""
        started = time.monotonic()
        try:
            with path.open("r", encoding="utf-8", errors="replace") as handle:
                for raw in handle:
                    scanned += 1
                    if (scanned & 0xFFF) == 0 and time.monotonic() - started > _TAIL_SCAN_SECONDS:
                        stopped = "time"
                        break
                    text = raw.rstrip("\r\n")
                    if needle and needle not in text.lower():
                        continue
                    tail.append((scanned, text))
                    if len(tail) > limit:
                        tail.pop(0)
                        dropped += 1
        except OSError as exc:
            return _error("LogUnavailable", f"Unable to read {file}: {exc}")

        selected = [{"line": number, "text": text} for number, text in tail]
        return {
            "file": _relative(path),
            "path": str(path),
            "file_lines": scanned,
            "file_lines_exact": not stopped,
            "scanned_lines": scanned,
            "returned": len(selected),
            "truncated": dropped > 0 or bool(stopped),
            "stopped_reason": stopped,
            "elapsed_ms": int((time.monotonic() - started) * 1000),
            "lines": selected,
        }

    @mcp.tool()
    def log_search(
        pattern: str,
        file: str = _DEFAULT_LOG,
        regex: bool = False,
        max_matches: Optional[int] = None,
        context: int = 0,
        ignore_case: bool = True,
        offset: int = 0,
        limit: Optional[int] = None,
        time_from: str = "",
        time_to: str = "",
        last_minutes: Optional[int] = None,
    ) -> dict[str, Any]:
        """Search one log file for a substring or regular expression.

        pattern: required. regex: treat pattern as a regular expression.
        max_matches: legacy alias for limit; passing both returns AmbiguousLimit.
        limit is 1-1000 and defaults to 200 when neither is given.
        context: lines of context before and after each match (0-20).
        time_from/time_to: optional local-time window; accepts the UE log prefix
        [YYYY.MM.DD-HH.MM.SS:mmm], ISO YYYY-MM-DD[ T]HH:MM[:SS], or an epoch number.
        last_minutes: 1-1440, an alternative to time_from that starts now minus N minutes.
        Lines without a timestamp inherit the previous timestamp; when a window is set,
        lines with no known time are skipped and counted in skipped_no_timestamp.
        Each match has line, text, time, time_unix, and a context list of {line, text}.
        offset/limit page the matches; the result includes total, offset, limit, count,
        truncated, scanned_lines, stopped_reason, and elapsed_ms. The scan stops at 2,000,000
        lines or 20 seconds. Does not require the editor to be running.
        """
        return search_log(
            pattern,
            file=file,
            regex=regex,
            max_matches=max_matches,
            context=context,
            ignore_case=ignore_case,
            offset=offset,
            limit=limit,
            time_from=time_from,
            time_to=time_to,
            last_minutes=last_minutes,
        )
