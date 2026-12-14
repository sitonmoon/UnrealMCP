"""Aggregate tool usage from the UnrealMCP exec log. Read-only, no editor required."""

from __future__ import annotations

import re
import time
from datetime import datetime, timedelta
from pathlib import Path
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp import exec_log
from unrealmcp.paths import editor_log_name, saved_dir
from unrealmcp.tools._common import error_response as _error, parse_ue_log_time, percentile as _percentile

LINE_RE = re.compile(r"method=(\S+) ok=([01]) elapsed_ms=(\d+)")
BYTES_RE = re.compile(r"\bbytes=(\d+)")
ERROR_RE = re.compile(r'error=\{"code":"([A-Za-z0-9_]+)"')
EDITOR_LINE_RE = re.compile(r"End id=(\S+) method=(\S+) ok=([01]) elapsed_ms=(\d+)")
FILE_RE = re.compile(r"^(\d{8})-(\d{2})\.log$")
SORT_KEYS = {
    "calls": "calls",
    "failures": "failures",
    "max_ms": "max_ms",
    "max_bytes": "max_bytes",
    "avg_ms": "avg_ms",
    "p95_ms": "p95_ms",
    "p99_ms": "p99_ms",
}
_MAX_EDITOR_BYTES = 200 * 1024 * 1024
_MAX_EDITOR_LINES = 1_000_000
_LOG_CACHE: dict[Path, tuple[float, int, list[str]]] = {}
_LOG_CACHE_LIMIT = 8
_LOG_CACHE_BYTES = 64 * 1024 * 1024


def _read_log_lines(path: Path) -> tuple[list[str], bool]:
    stat = path.stat()
    key = (stat.st_mtime, stat.st_size)
    cached = _LOG_CACHE.get(path)
    if cached and cached[0] == key[0] and cached[1] == key[1]:
        return cached[2], True
    lines = path.read_text(encoding="utf-8", errors="ignore").splitlines()
    _LOG_CACHE[path] = (key[0], key[1], lines)
    # Keep the newest entry even when it alone exceeds the byte budget.
    while len(_LOG_CACHE) > 1:
        cached_bytes = sum(entry[1] for entry in _LOG_CACHE.values())
        if len(_LOG_CACHE) <= _LOG_CACHE_LIMIT and cached_bytes <= _LOG_CACHE_BYTES:
            break
        _LOG_CACHE.pop(next(iter(_LOG_CACHE)))
    return lines, False


def _recent_logs(hours: int, max_files: int) -> tuple[list[Path], bool]:
    cutoff = datetime.now() - timedelta(hours=hours)
    entries: list[tuple[Path, float]] = []
    for path in exec_log.default_log_dir().glob("*.log"):
        match = FILE_RE.match(path.name)
        if not match:
            continue
        try:
            started = datetime.strptime(match.group(1) + match.group(2), "%Y%m%d%H")
        except ValueError:
            continue
        if started + timedelta(hours=1) < cutoff:
            continue
        try:
            entries.append((path, path.stat().st_mtime))
        except OSError:
            continue
    entries.sort(key=lambda item: item[1], reverse=True)
    truncated = len(entries) > max_files
    if truncated:
        entries = entries[:max_files]
    return [path for path, _ in entries], truncated


def _aggregate(
    files: list[Path], tool: str, max_seconds: float
) -> tuple[dict[str, dict[str, Any]], int, int, int, int, int, str, int]:
    stats: dict[str, dict[str, Any]] = {}
    calls = failures = truncated = files_failed = files_read = 0
    cache_hits = 0
    stopped_reason = ""
    deadline = time.monotonic() + max_seconds
    for path in files:
        if time.monotonic() > deadline:
            stopped_reason = "time"
            break
        try:
            lines, cache_hit = _read_log_lines(path)
        except OSError:
            files_failed += 1
            continue
        files_read += 1
        if cache_hit:
            cache_hits += 1
        for line_index, line in enumerate(lines):
            if line_index % 512 == 0 and time.monotonic() > deadline:
                stopped_reason = "time"
                break
            match = LINE_RE.search(line)
            if not match:
                continue
            method = match.group(1)
            if tool and tool not in method:
                continue
            entry = stats.setdefault(
                method,
                {"calls": 0, "failures": 0, "times": [], "max_bytes": 0, "error_codes": {}},
            )
            calls += 1
            entry["calls"] += 1
            entry["times"].append(int(match.group(3)))
            if match.group(2) == "0":
                failures += 1
                entry["failures"] += 1
                error = ERROR_RE.search(line)
                code = error.group(1) if error else "Unknown"
                entry["error_codes"][code] = entry["error_codes"].get(code, 0) + 1
            size = BYTES_RE.search(line)
            entry["max_bytes"] = max(entry["max_bytes"], int(size.group(1)) if size else len(line))
            if line.rstrip().endswith("...truncated"):
                truncated += 1
        if stopped_reason == "time":
            break
    return stats, calls, failures, truncated, files_failed, files_read, stopped_reason, cache_hits


def _editor_aggregate(
    hours: int, tool: str, max_seconds: float
) -> tuple[Optional[dict[str, dict[str, Any]]], int, bool, Optional[str], str]:
    path = saved_dir() / "Logs" / editor_log_name()
    if not path.is_file():
        return None, 0, False, f"log not found: {path}", ""
    try:
        if path.stat().st_size > _MAX_EDITOR_BYTES:
            return None, 0, False, f"log is larger than {_MAX_EDITOR_BYTES} bytes", ""
        handle = path.open("r", encoding="utf-8", errors="ignore")
    except OSError as exc:
        return None, 0, False, str(exc), ""

    cutoff = datetime.now() - timedelta(hours=hours)
    stats: dict[str, dict[str, Any]] = {}
    scanned = 0
    read_lines = 0
    truncated = False
    stopped_reason = ""
    deadline = time.monotonic() + max_seconds
    with handle:
        for line in handle:
            read_lines += 1
            if read_lines % 512 == 0 and time.monotonic() > deadline:
                stopped_reason = "time"
                break
            stamp = parse_ue_log_time(line)
            if stamp is None or stamp < cutoff:
                continue
            match = EDITOR_LINE_RE.search(line)
            if not match:
                continue
            method = match.group(2)
            if tool and tool not in method:
                continue
            entry = stats.setdefault(method, {"calls": 0, "times": []})
            entry["calls"] += 1
            entry["times"].append(int(match.group(4)))
            scanned += 1
            if scanned >= _MAX_EDITOR_LINES:
                truncated = True
                break
    return stats, scanned, truncated, None, stopped_reason


def register(mcp: MCPServer) -> None:
    @mcp.tool()
    def stats_summary(
        hours: int = 12,
        tool: str = "",
        top: Optional[int] = None,
        sort: str = "calls",
        include_editor: bool = False,
        max_files: int = 168,
        max_seconds: float = 10.0,
        offset: int = 0,
        limit: Optional[int] = None,
    ) -> dict[str, Any]:
        """Summarize tool calls from the UnrealMCP exec log. Does not require the editor.

        hours: look-back window in hours (1-168, default 12).
        tool: optional substring filter on the method name, such as "asset".
        top or limit: number of rows to return (1-100, default 20); pass one, not both.
        offset pages the sorted rows.
        sort: calls, failures, avg_ms, p95_ms, p99_ms, max_ms, or max_bytes.
        tools_total is the full row count; tools_offset/tools_count/tools_truncated describe the page.
        Each row has calls, failures, min_ms, avg_ms, p50_ms, p95_ms, p99_ms, max_ms,
        max_bytes, and error_codes. truncated_lines counts log lines whose payload was cut
        at the 64KB log cap; max_bytes comes from the untruncated response size.
        max_files (1-1000, default 168) keeps the newest log files and max_seconds
        (0.1-120, default 10) bounds the read time; files_scanned, files_failed,
        files_truncated, stopped_reason, cache_hits, and elapsed_ms describe the scan.
        cache_hits counts log files reused from the in-process line cache.
        include_editor: also parse Saved/Logs/<ProjectName>.log End lines and join by method.
        It adds editor_calls, editor_p95_ms, and editor_max_ms to matching rows, plus
        editor_file, editor_lines_scanned, editor_lines_truncated, and
        editor_stopped_reason. The join is by method only because the two logs do not share
        per-call ids. The editor log is capped at 1,000,000 lines, 200 MB, and max_seconds.
        """
        if top is not None and limit is not None:
            return _error("AmbiguousLimit", "pass top or limit, not both")
        window = max(1, min(int(hours), 168))
        page_limit = max(1, min(int(limit if limit is not None else top if top is not None else 20), 100))
        row_offset = max(0, min(int(offset), 10000))
        file_limit = max(1, min(int(max_files), 1000))
        time_limit = max(0.1, min(float(max_seconds), 120.0))
        key = SORT_KEYS.get(sort)
        if key is None:
            return _error(
                "InvalidRequest",
                "sort must be calls, failures, avg_ms, p95_ms, p99_ms, max_ms, or max_bytes",
            )

        started = time.monotonic()
        files, files_truncated = _recent_logs(window, file_limit)
        stats, calls, failures, truncated, files_failed, files_read, stopped, cache_hits = _aggregate(
            files, tool, time_limit
        )
        stopped_reason = stopped or ("files" if files_truncated else "")

        editor_stats: Optional[dict[str, dict[str, Any]]] = None
        editor_scanned = 0
        editor_truncated = False
        editor_error: Optional[str] = None
        if include_editor:
            remaining = max(0.1, time_limit - (time.monotonic() - started))
            editor_stats, editor_scanned, editor_truncated, editor_error, editor_stopped = (
                _editor_aggregate(window, tool, remaining)
            )

        rows = []
        for name, entry in stats.items():
            times = sorted(entry["times"])
            row = {
                "tool": name,
                "calls": entry["calls"],
                "failures": entry["failures"],
                "min_ms": times[0],
                "avg_ms": round(sum(times) / len(times), 1),
                "p50_ms": times[len(times) // 2],
                "p95_ms": _percentile(times, 95),
                "p99_ms": _percentile(times, 99),
                "max_ms": times[-1],
                "max_bytes": entry["max_bytes"],
                "error_codes": entry["error_codes"],
            }
            if editor_stats is not None and name in editor_stats:
                editor_times = sorted(editor_stats[name]["times"])
                row["editor_calls"] = editor_stats[name]["calls"]
                row["editor_p95_ms"] = _percentile(editor_times, 95)
                row["editor_max_ms"] = editor_times[-1]
            rows.append(row)
        rows.sort(key=lambda row: (row[key], row["calls"]), reverse=True)
        page = rows[row_offset : row_offset + page_limit]

        result: dict[str, Any] = {
            "since_hours": window,
            "files": [path.name for path in files],
            "files_scanned": files_read,
            "files_failed": files_failed,
            "files_truncated": files_truncated,
            "max_files": file_limit,
            "max_seconds": time_limit,
            "stopped_reason": stopped_reason,
            "cache_hits": cache_hits,
            "elapsed_ms": round((time.monotonic() - started) * 1000.0),
            "calls": calls,
            "failures": failures,
            "truncated_lines": truncated,
            "tools_total": len(rows),
            "tools_total_exact": not stopped_reason,
            "tools_offset": row_offset,
            "tools_limit": page_limit,
            "tools_count": len(page),
            "tools_truncated": row_offset + len(page) < len(rows) or bool(stopped_reason),
            "tools": page,
        }
        if include_editor:
            result["editor_file"] = f"Logs/{editor_log_name()}"
            result["editor_lines_scanned"] = editor_scanned
            result["editor_stopped_reason"] = editor_stopped
            result["editor_lines_truncated"] = editor_truncated
            if editor_error is not None:
                result["editor_error"] = editor_error
        return result
