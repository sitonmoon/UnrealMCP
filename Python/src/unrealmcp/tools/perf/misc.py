"""Capture listing, log summary, stat groups, and utrace lifecycle."""

from __future__ import annotations

import re
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.paths import editor_log_name, relative_to_saved as _relative, saved_dir
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import (
    EditorClient,
    EditorUnavailable,
    default_port_file,
    read_port_file,
)
from unrealmcp.tools._common import (
    apply_row_fields as _apply_row_fields,
    error_response as _error,
    parse_time_arg,
    parse_ue_log_time,
    percentile as _percentile,
    unwrap as _unwrap,
)

from unrealmcp.tools.perf._support import (
    _LOG_NUMBER_RE,
    _MAX_LOG_LINES,
    _MAX_LOG_SECONDS,
    _SEVERITY_RE,
    _TRACE_STATE,
    _capture_files,
    _editor_identity,
    _profiling_root,
    _resolve_log_file,
)

_DEFAULT_LOG = editor_log_name()


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def perf_stat_start() -> dict[str, Any]:
        """Start a .ue4stats capture through stat startfile.

        The editor writes it under Saved/Profiling/UnrealStats. StatFileFailed means the
        engine rejected the command. The file can only be analyzed in the editor Profiler;
        UnrealMCP does not parse .ue4stats.
        """
        return _unwrap(client.call(messages.PERF_STAT_START, timeout=30.0))

    @mcp.tool()
    def perf_stat_stop() -> dict[str, Any]:
        """Stop the .ue4stats capture and report the newest file.

        file is the newest .ue4stats written since perf_stat_start, or null when none
        appeared. writing is true when the engine is still flushing. CaptureNotRunning means
        no stat capture was started. Parse the file in the editor Profiler.
        """
        return _unwrap(client.call(messages.PERF_STAT_STOP, timeout=60.0))

    @mcp.tool()
    def perf_stat_group(
        group: str, enabled: bool = True, restore_previous: bool = True
    ) -> dict[str, Any]:
        """Show or hide a stat group and restore the previous state before returning.

        group is the stat group name (letters, digits, underscores) such as unit, game, or
        rhi. enabled true shows it and false hides it; the stat command runs only when the
        current state differs. changed reports whether a command ran, enabled is the state
        after the call, and mode is editor, play, or simulate. previous_enabled always reports
        the state found before the call. restore_previous defaults to true and re-applies that
        state, reporting restored; pass false to leave the group in the requested state.
        Changing a group changes what the editor viewport displays.
        """
        return _unwrap(
            client.call(
                messages.PERF_STAT_GROUP,
                {
                    "group": group,
                    "enabled": enabled,
                    "restore_previous": restore_previous,
                },
                timeout=30.0,
            )
        )

    @mcp.tool()
    def perf_trace_start(channels: str = "") -> dict[str, Any]:
        """Start a .utrace capture with the console Trace.Start command.

        channels is an optional comma-separated channel set (letters, digits, underscores,
        up to 128 characters), for example cpu,gpu,frame,bookmark. Files are written under
        Saved/Profiling as <timestamp>.utrace and are analyzed in UnrealInsights. Start only
        succeeds when a new file appears; TraceAlreadyRunning means the editor already has an
        active trace and needs a restart before another file can be created. Returns
        started, command, channels, target, file, and started_epoch.
        """
        if channels and not re.fullmatch(r"[A-Za-z0-9_,]{1,128}", channels):
            return _error(
                "InvalidRequest",
                "channels may only contain letters, digits, commas, and underscores",
            )
        command = "Trace.Start" + (f" {channels}" if channels else "")
        known = {
            item["path"] for item in _capture_files() if item["kind"] == "trace"
        }
        started_at = time.time()
        response = _unwrap(
            client.call(
                messages.CONSOLE_EXEC,
                {"command": command, "target": "auto"},
                timeout=60.0,
            )
        )
        if "error" in response:
            return response
        if not response.get("handled"):
            return _error(
                "TraceUnavailable",
                f"Trace.Start was not handled: {response.get('output', '')[:200]}",
            )

        found: Optional[dict[str, Any]] = None
        deadline = time.monotonic() + 3.0
        while True:
            for item in _capture_files():
                if item["kind"] != "trace" or item["path"] in known:
                    continue
                if found is None or item["modified"] > found["modified"]:
                    found = item
            if found is not None or time.monotonic() >= deadline:
                break
            time.sleep(0.2)
        if found is None:
            return _error(
                "TraceAlreadyRunning",
                "Trace.Start did not create a new .utrace file; the editor already has an active trace. Restart the editor to start a new file.",
            )
        port, pid = _editor_identity()
        _TRACE_STATE.clear()
        _TRACE_STATE.update(
            {
                "started_at": started_at,
                "channels": channels,
                "target": response.get("target", ""),
                "file": found["path"],
                "port": port,
                "pid": pid,
            }
        )
        return {
            "started": True,
            "command": command,
            "channels": channels,
            "target": response.get("target", ""),
            "file": found["path"],
            "started_epoch": started_at,
            "editor_pid": pid,
        }

    @mcp.tool()
    def perf_trace_stop() -> dict[str, Any]:
        """Stop the .utrace capture started by perf_trace_start.

        Runs Trace.Stop and returns the file recorded at start. In UE 4.27 Trace.Stop only
        disables channels, so writing stays true and the file is finalized when the editor
        exits; restart the editor before analyzing it in UnrealInsights. CaptureNotRunning
        means no trace was started. TraceNotFound means the recorded file disappeared.
        TraceStale means the editor restarted after the start, so the recorded file belongs to
        the previous session and is returned in error.details.file.
        """
        if not _TRACE_STATE:
            return _error("CaptureNotRunning", "No trace capture was started")
        started_pid = _TRACE_STATE.get("pid")
        _port_now, pid_now = _editor_identity()
        if started_pid is not None and pid_now is not None and pid_now != started_pid:
            stale_file = _TRACE_STATE.get("file")
            _TRACE_STATE.clear()
            return _error(
                "TraceStale",
                "The editor restarted since the trace started; the recorded file belongs to the previous session.",
                {"file": stale_file, "started_pid": started_pid, "current_pid": pid_now},
            )
        channels = _TRACE_STATE.get("channels", "")
        target = _TRACE_STATE.get("target", "") or "auto"
        file = _TRACE_STATE.get("file")
        response = _unwrap(
            client.call(
                messages.CONSOLE_EXEC,
                {"command": "Trace.Stop", "target": target},
                timeout=60.0,
            )
        )
        _TRACE_STATE.clear()
        if "error" in response:
            return response
        if not file or not Path(file).is_file():
            return _error(
                "TraceNotFound",
                "The trace file recorded at start no longer exists",
            )
        try:
            size = Path(file).stat().st_size
        except OSError:
            size = 0
        return {
            "stopped": True,
            "file": file,
            "relative": _relative(Path(file)),
            "bytes": size,
            "writing": True,
            "channels": channels,
            "hint": "UE 4.27 Trace.Stop only disables channels; the trace file stays open until the editor exits. Restart the editor for a finalized file, then open it in UnrealInsights.",
        }

    @mcp.tool()
    def perf_log_summary(
        file: str = _DEFAULT_LOG,
        severity: str = "warning",
        contains: str = "",
        time_from: str = "",
        time_to: str = "",
        last_minutes: Optional[int] = None,
        limit: int = 20,
        offset: int = 0,
        top: Optional[int] = None,
    ) -> dict[str, Any]:
        """Summarize warnings or errors in a log window by message template.

        severity is warning, error, or all. contains is an optional case-insensitive
        substring on the message after the severity tag. time_from/time_to/last_minutes use
        the same local-time rules as log_search; lines without a timestamp inherit the
        previous one and are counted in skipped_no_timestamp when a window is set. Numbers,
        hex values, and GUIDs are replaced with # before grouping, so repeated messages
        collapse into one pattern. Each pattern has count, first, last, sample, and severity,
        sorted by count and paged by limit (1-100, default 20) and offset; top is a legacy
        alias for limit and passing both with different values returns AmbiguousLimit.
        The result includes total, offset, limit, count, and truncated for the page, plus
        patterns_total/patterns_offset/patterns_count/patterns_truncated aliases. Scans stop
        at 2,000,000 lines or 20 seconds. Does not require the editor.
        """
        if top is not None:
            if limit != 20 and limit != top:
                return _error("AmbiguousLimit", "pass either limit or top, not both")
            limit = top
        if severity not in ("warning", "error", "all"):
            return _error("InvalidRequest", "severity must be warning, error, or all")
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
            path = _resolve_log_file(file)
        except (ValueError, FileNotFoundError) as exc:
            return _error(
                "LogNotFound", str(exc), {"kind": "log", "requested": file}
            )

        page_limit = max(1, min(int(limit), 100))
        row_offset = max(0, min(int(offset), 10000))
        needle = contains.lower()
        windowed = start_time is not None or end_time is not None
        started = time.monotonic()
        patterns: dict[str, dict[str, Any]] = {}
        scanned = 0
        matched = 0
        skipped_no_time = 0
        stopped_reason = ""
        current_time: Optional[datetime] = None
        try:
            with path.open("r", encoding="utf-8", errors="replace") as handle:
                for text in handle:
                    if scanned >= _MAX_LOG_LINES or time.monotonic() - started > _MAX_LOG_SECONDS:
                        stopped_reason = "lines" if scanned >= _MAX_LOG_LINES else "time"
                        break
                    scanned += 1
                    text = text.rstrip("\r\n")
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
                    match = _SEVERITY_RE.search(text)
                    if not match:
                        continue
                    level = match.group(1).lower()
                    if severity == "warning" and level != "warning":
                        continue
                    if severity == "error" and level != "error":
                        continue
                    message = text[match.end() :].strip()
                    if needle and needle not in message.lower():
                        continue
                    matched += 1
                    template = _LOG_NUMBER_RE.sub("#", message)
                    entry = patterns.setdefault(
                        template,
                        {
                            "count": 0,
                            "first": None,
                            "last": None,
                            "sample": message[:300],
                            "severity": level,
                        },
                    )
                    entry["count"] += 1
                    if current_time is not None:
                        stamp = current_time.isoformat(timespec="milliseconds")
                        if entry["first"] is None:
                            entry["first"] = stamp
                        entry["last"] = stamp
        except OSError as exc:
            return _error(
                "LogUnavailable",
                f"Unable to read {file}: {exc}",
                {"kind": "log", "requested": file},
            )

        patterns_total = len(patterns)
        sorted_rows = sorted(patterns.values(), key=lambda row: (-row["count"], row["sample"]))
        rows = sorted_rows[row_offset : row_offset + page_limit]
        truncated = row_offset + len(rows) < patterns_total or bool(stopped_reason)
        return {
            "file": _relative(path),
            "path": str(path),
            "severity": severity,
            "time_from": start_time.isoformat(timespec="milliseconds") if start_time else None,
            "time_to": end_time.isoformat(timespec="milliseconds") if end_time else None,
            "scanned_lines": scanned,
            "matched": matched,
            "skipped_no_timestamp": skipped_no_time,
            "patterns": rows,
            "total": patterns_total,
            "offset": row_offset,
            "limit": page_limit,
            "count": len(rows),
            "truncated": truncated,
            "patterns_total": patterns_total,
            "patterns_offset": row_offset,
            "patterns_count": len(rows),
            "patterns_truncated": truncated,
            "total_exact": not stopped_reason,
            "stopped_reason": stopped_reason,
            "elapsed_ms": round((time.monotonic() - started) * 1000.0),
        }

    @mcp.tool()
    def perf_list_captures(
        kind: str = "all",
        sort: str = "modified",
        offset: int = 0,
        limit: int = 50,
    ) -> dict[str, Any]:
        """List CSV, stat, and memreport profiling files under Saved/Profiling.

        kind is csv, stats, memreport, trace, or all. sort is modified (newest first) or size
        (largest first). Each file has file, path, size, modified, kind, and in_progress.
        limit is 1-200 (default 50). Rows are sorted before paging and the result has total, count,
        offset, limit, and truncated. Does not require the editor.
        """
        if kind not in ("csv", "stats", "memreport", "trace", "all"):
            return _error("InvalidRequest", "kind must be csv, stats, memreport, trace, or all")
        if sort not in ("modified", "size"):
            return _error("InvalidRequest", "sort must be modified or size")
        page_offset = max(0, int(offset))
        page_limit = max(1, min(int(limit), 200))

        files = [item for item in _capture_files() if kind == "all" or item["kind"] == kind]
        files.sort(key=lambda item: (-item[sort], item["file"]))
        page = files[page_offset : page_offset + page_limit]
        return {
            "folder": str(_profiling_root()),
            "total": len(files),
            "count": len(page),
            "offset": page_offset,
            "limit": page_limit,
            "truncated": page_offset + len(page) < len(files),
            "files": page,
        }
