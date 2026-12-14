"""Shared parsing helpers and constants for the perf tools."""

from __future__ import annotations
import csv
import difflib
import gzip
import heapq
import html as html_module
import json
import math
import re
import statistics
import time
from array import array
from datetime import datetime, timedelta, timezone
from pathlib import Path
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.paths import relative_to_saved as _relative, saved_dir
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
from unrealmcp.tools.logs import search_log
_MAX_CSV_BYTES = 64 * 1024 * 1024

_MAX_CSV_ROWS = 200_000

_MAX_CSV_SECONDS = 20.0

_MAX_TOP_ROWS = 200

_MAX_MEMREPORT_BYTES = 200 * 1024 * 1024

_MAX_MEMREPORT_LINES = 2_000_000

_MAX_MEMREPORT_SECONDS = 20.0

_MEMREPORT_WAIT_SECONDS = 15.0

_MAX_REPORT_BYTES = 20 * 1024 * 1024

_REPORT_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$")

_TRACE_STATE: dict[str, Any] = {}

def _editor_identity() -> tuple[Optional[int], Optional[int]]:
    """Return (port, pid) from the editor port file, or (None, None) when unavailable."""
    try:
        port, pid = read_port_file(default_port_file())
        return port, pid
    except EditorUnavailable:
        return None, None

_MAX_LOG_BYTES = 100 * 1024 * 1024

_MAX_LOG_LINES = 2_000_000

_MAX_LOG_SECONDS = 20.0

_SEVERITY_RE = re.compile(r":\s*(Warning|Error)\s*:", re.IGNORECASE)

_LOG_NUMBER_RE = re.compile(
    r"\b0x[0-9A-Fa-f]+\b|\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}\b|\b\d+(?:\.\d+)?\b"
)

_PREFERRED_COLUMNS = (
    "FrameTime",
    "GameThreadTime",
    "RenderThreadTime",
    "GPUFrameTime",
    "RHIThreadTime",
)

_CAPTURE_POLL_SECONDS = 0.5

def _capture_summary_source(client: Any, stop: bool) -> dict[str, Any]:
    """Return the last capture, refusing to stop a running one unless stop is set."""
    status = _unwrap(client.call(messages.PERF_CAPTURE_STATUS, timeout=30.0))
    running = bool((status.get("sample") or {}).get("running"))
    if running and not stop:
        return _error(
            "CaptureRunning",
            "A frame capture is running; pass stop=true to finish it before summarizing.",
        )
    result = _unwrap(client.call(messages.PERF_CAPTURE_STOP, timeout=90.0))
    if "error" not in result:
        result["capture_was_running"] = running
        result["capture_stopped"] = running
    return result

_OBJECT_ROW_RE = re.compile(
    r"^\s*(\S+)\s+(\d+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s+([\d.]+)\s*$"
)

_OBJECT_TOTAL_RE = re.compile(
    r"^(\d+) Objects \(Total:\s*([\d.]+)M\s*/\s*Max:\s*([\d.]+)M\s*/\s*Res:\s*([\d.]+)M"
    r"(?:\s*\|\s*ResDedSys:\s*([\d.]+)M\s*/\s*ResShrSys:\s*([\d.]+)M"
    r"\s*/\s*ResDedVid:\s*([\d.]+)M\s*/\s*ResShrVid:\s*([\d.]+)M"
    r"\s*/\s*ResUnknown:\s*([\d.]+)M)?\)"
)

_RHI_ROW_RE = re.compile(r"^\s*(\d+)\s+-\s+(.*?)\s+-\s+STAT_")

_RHI_TOTAL_RE = re.compile(r"^([\d.]+)MB total")

_MEMORY_STAT_RE = re.compile(r"^\s*(\d+)\s+-\s+(\S+)\s+-\s+STAT_")

_PROCESS_PHYSICAL_RE = re.compile(r"^Process Physical Memory:\s*([\d.]+) MB used,\s*([\d.]+) MB peak")

_PROCESS_VIRTUAL_RE = re.compile(r"^Process Virtual Memory:\s*([\d.]+) MB used,\s*([\d.]+) MB peak")

_SYSTEM_PHYSICAL_RE = re.compile(r"^Physical Memory:\s*([\d.]+) MB used,\s*([\d.]+) MB free,\s*([\d.]+) MB total")

_SYSTEM_VIRTUAL_RE = re.compile(r"^Virtual Memory:\s*([\d.]+) MB used,\s*([\d.]+) MB free,\s*([\d.]+) MB total")

_MEMORY_KEY_RE = re.compile(r"^([A-Za-z][^=]*?)\s*=\s*(.+)$")

_MB_RE = re.compile(r"([\d.]+)\s*MB")

_LEVEL_RE = re.compile(r"^\s*(?:->\s*)?(/\S+)\s*(.*)$")

_ACTOR_LIST_RE = re.compile(r"^Listing spawned actors in (.*):\s*$")

_ACTOR_TOTAL_RE = re.compile(r"^Total:\s*(\d+)\s*$")

_MEMREPORT_SORT_KEYS = {"num_kb": "num_kb", "count": "count", "res_exc_kb": "res_exc_kb"}

def _profiling_root() -> Path:
    return saved_dir() / "Profiling"

def _resolve_saved(file: str) -> Path:
    root = saved_dir().resolve()
    candidate = Path(file)
    resolved = candidate.resolve() if candidate.is_absolute() else (root / file).resolve()
    try:
        resolved.relative_to(root)
    except ValueError:
        raise ValueError(f"file must be under {root}: {file}")
    if not resolved.is_file():
        raise FileNotFoundError(f"file not found: {file}")
    return resolved

def _column_stats(values: array) -> dict[str, Any]:
    ordered = sorted(values)
    if not ordered:
        return {"count": 0}
    return {
        "count": len(ordered),
        "min": ordered[0],
        "avg": round(math.fsum(ordered) / len(ordered), 3),
        "p50": _percentile(ordered, 50),
        "p95": _percentile(ordered, 95),
        "p99": _percentile(ordered, 99),
        "max": ordered[-1],
    }

def _open_capture_text(path: Path):
    deadline = time.monotonic() + 2.0
    while True:
        try:
            if path.suffix == ".gz":
                return gzip.open(path, "rt", encoding="utf-8", errors="replace", newline="")
            return open(path, "rt", encoding="utf-8", errors="replace", newline="")
        except PermissionError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.1)

def _open_text_with_retry(path: Path, timeout: float = 2.0):
    deadline = time.monotonic() + timeout
    while True:
        try:
            return path.open("r", encoding="utf-8", errors="replace")
        except PermissionError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.1)

def _summarize_capture(
    path: Path,
    columns: Optional[list[str]],
    sort_column: str,
    offset: int,
    limit: int,
    frame_from: Optional[int] = None,
    frame_to: Optional[int] = None,
    series_columns: Optional[list[str]] = None,
    series_limit: int = 0,
    probe_frames: Optional[list[int]] = None,
) -> dict[str, Any]:
    started = time.monotonic()
    size = path.stat().st_size
    if size > _MAX_CSV_BYTES:
        return _error("FileTooLarge", f"{path.name} is larger than {_MAX_CSV_BYTES} bytes")

    page_offset = max(0, offset)
    if page_offset >= _MAX_TOP_ROWS:
        return _error(
            "InvalidRequest",
            f"offset exceeds the {_MAX_TOP_ROWS}-row cap; narrow frame_from/frame_to",
        )
    page_limit = max(1, min(limit, _MAX_TOP_ROWS - page_offset))
    keep = page_offset + page_limit
    stopped_reason = ""
    range_from = max(0, frame_from) if frame_from is not None else 0
    range_to = frame_to
    if range_to is not None and range_to < range_from:
        return _error("InvalidRequest", "frame_to must be greater than or equal to frame_from")
    series_limit = max(0, min(int(series_limit), 1000))
    probe_set = {max(0, int(frame)) for frame in (probe_frames or [])}
    if len(probe_set) > 256:
        return _error("TooManyItems", "probe_frames accepts at most 256 frames")

    try:
        handle = _open_capture_text(path)
    except OSError as exc:
        return _error(
            "FileBusy",
            f"{path.name} is still being written or cannot be read: {exc}; retry after the capture finishes",
        )
    with handle:
        reader = csv.reader(handle)
        header = next(reader, None)
        if not header:
            return _error("InvalidRequest", f"{path.name} is empty")
        header = [cell.strip().lstrip("\ufeff") for cell in header]
        available = header[1:]
        selected = [name for name in (columns or ()) if name]
        if not selected:
            selected = [name for name in _PREFERRED_COLUMNS if name in available]
        if not selected:
            selected = available[:8]
        missing = [name for name in selected if name not in header]
        if missing:
            return _error(
                "InvalidRequest",
                f"columns not found in {path.name}: {', '.join(missing)}; available: {', '.join(available[:20])}",
            )
        if len(selected) > 20:
            return _error("TooManyItems", "columns accepts at most 20 names")
        series_selected = [name for name in (series_columns or ()) if name]
        if series_limit > 0 and not series_selected:
            series_selected = list(selected)
        missing_series = [name for name in series_selected if name not in header]
        if missing_series:
            return _error(
                "InvalidRequest",
                f"series columns not found in {path.name}: {', '.join(missing_series)}",
            )
        if len(series_selected) > 20:
            return _error("TooManyItems", "series_columns accepts at most 20 names")

        indices = [header.index(name) for name in selected]
        series_indices = [header.index(name) for name in series_selected]
        values = {name: array("d") for name in selected}
        bad_cells = {name: 0 for name in selected}
        ranking_column = sort_column or (selected[0] if selected else "")
        ranking_index = header.index(ranking_column) if ranking_column in header else None

        def parse_cell(row: list[str], index: int) -> Any:
            cell = row[index] if index < len(row) else ""
            try:
                return float(cell)
            except ValueError:
                return cell

        scanned = 0
        in_range = 0
        ranked = 0
        series: list[dict[str, Any]] = []
        probe: list[dict[str, Any]] = []
        worst: list[tuple[float, int, list[Any]]] = []
        for row in reader:
            if not row:
                continue
            first = row[0].strip()
            if first == "EVENTS" or first.startswith("["):
                continue
            scanned += 1
            if scanned > _MAX_CSV_ROWS:
                stopped_reason = "rows"
                break
            if time.monotonic() - started > _MAX_CSV_SECONDS:
                stopped_reason = "time"
                break
            frame = scanned - 1
            if frame in probe_set:
                probe.append(
                    {
                        "frame": frame,
                        "values": {
                            name: parse_cell(row, index)
                            for name, index in zip(selected, indices)
                        },
                    }
                )
            if frame < range_from or (range_to is not None and frame > range_to):
                continue
            in_range += 1
            parsed_cells: list[Any] = []
            for name, index in zip(selected, indices):
                cell = row[index] if index < len(row) else ""
                try:
                    number = float(cell)
                except ValueError:
                    bad_cells[name] += 1
                    parsed_cells.append(cell)
                else:
                    values[name].append(number)
                    parsed_cells.append(number)
            if series_limit > 0 and len(series) < series_limit:
                series.append(
                    {
                        "frame": frame,
                        "values": {
                            name: parse_cell(row, index)
                            for name, index in zip(series_selected, series_indices)
                        },
                    }
                )
            if ranking_index is None or ranking_index >= len(row):
                continue
            try:
                rank_value = float(row[ranking_index])
            except ValueError:
                continue
            ranked += 1
            item = (rank_value, frame, parsed_cells)
            if len(worst) < keep:
                heapq.heappush(worst, item)
            elif rank_value > worst[0][0]:
                heapq.heapreplace(worst, item)

    rows = [
        {"frame": row_index, "values": dict(zip(selected, cells))}
        for _, row_index, cells in sorted(worst, reverse=True)[page_offset : page_offset + page_limit]
    ]
    stats = {}
    for name in selected:
        entry = _column_stats(values[name])
        entry["bad_cells"] = bad_cells[name]
        stats[name] = entry
    payload = {
        "file": _relative(path),
        "path": str(path.resolve()),
        "bytes": size,
        "rows_scanned": scanned,
        "rows_in_range": in_range,
        "frame_from": range_from,
        "frame_to": range_to,
        "columns_available": available[:200],
        "columns_total": len(available),
        "columns": selected,
        "sort_column": ranking_column,
        "stats": stats,
        "top": rows,
        "total": ranked,
        "count": len(rows),
        "offset": page_offset,
        "limit": page_limit,
        "cap": _MAX_TOP_ROWS,
        "truncated": page_offset + len(rows) < ranked,
        "total_exact": not stopped_reason,
        "stopped_reason": stopped_reason,
        "elapsed_ms": round((time.monotonic() - started) * 1000.0),
    }
    if series_limit > 0:
        payload["series_columns"] = series_selected
        payload["series"] = series
        payload["series_truncated"] = len(series) < in_range
    if probe_frames is not None:
        payload["probe"] = probe
        payload["probe_missing"] = sorted(probe_set - {row["frame"] for row in probe})
    return payload

def _resolve_log_file(file: str) -> Path:
    root = saved_dir().resolve()
    candidate = Path(file)
    if candidate.is_absolute():
        resolved = candidate.resolve()
    else:
        resolved = (root / file).resolve()
        if not resolved.is_file():
            for sub in ("Logs", "UnrealMCP_Py"):
                alternative = (root / sub / file).resolve()
                if alternative.is_file():
                    resolved = alternative
                    break
    try:
        resolved.relative_to(root)
    except ValueError:
        raise ValueError(f"log file must be under {root}: {file}")
    if not resolved.is_file():
        raise FileNotFoundError(f"log file not found: {file}")
    if resolved.stat().st_size > _MAX_LOG_BYTES:
        raise ValueError(f"FileTooLarge: {file} is larger than {_MAX_LOG_BYTES} bytes")
    return resolved

def _capture_files() -> list[dict[str, Any]]:
    root = _profiling_root()
    now = time.time()
    files: list[dict[str, Any]] = []
    for kind, folder, patterns in (
        ("csv", root / "CSV", ("*.csv", "*.csv.gz")),
        ("stats", root / "UnrealStats", ("**/*.ue4stats", "**/*.ue4stats.inprogress")),
        ("memreport", root / "MemReports", ("**/*.memreport",)),
        ("trace", root, ("*.utrace",)),
    ):
        if not folder.is_dir():
            continue
        for pattern in patterns:
            for path in folder.glob(pattern):
                try:
                    stat = path.stat()
                except OSError:
                    continue
                files.append(
                    {
                        "file": _relative(path),
                        "path": str(path.resolve()),
                        "size": stat.st_size,
                        "modified": stat.st_mtime,
                        "kind": kind,
                        "in_progress": path.name.endswith(".inprogress") or now - stat.st_mtime < 5.0,
                    }
                )
    return files

def _run_capture(client: EditorClient, params: dict[str, Any], csv_enabled: bool) -> dict[str, Any]:
    started = _unwrap(client.call(messages.PERF_CAPTURE_START, params, timeout=30.0))
    if "error" in started:
        return started

    csv_error: Optional[dict[str, Any]] = None
    csv_file: Optional[str] = None
    csv_active = False
    if csv_enabled:
        csv_started = _unwrap(client.call(messages.PERF_CSV_START, {}, timeout=30.0))
        if "error" in csv_started:
            csv_error = csv_started.get("error")
        else:
            csv_active = True
            csv_file = csv_started.get("file")

    warmup = max(0, int(params.get("warmup_seconds", 0)))
    duration = max(1, int(params.get("duration_seconds", 1)))
    deadline = time.monotonic() + warmup + duration + 30.0
    finished = False
    poll_error: Optional[dict[str, Any]] = None
    while time.monotonic() < deadline:
        status = _unwrap(client.call(messages.PERF_CAPTURE_STATUS, timeout=30.0))
        if "error" in status:
            poll_error = status.get("error")
            break
        if (status.get("sample") or {}).get("finished"):
            finished = True
            break
        time.sleep(_CAPTURE_POLL_SECONDS)

    result = _unwrap(client.call(messages.PERF_CAPTURE_STOP, timeout=90.0))
    try:
        if "error" in result:
            return result
        if not finished:
            result["stopped_reason"] = "poll_error" if poll_error else "deadline"
        if poll_error is not None:
            result["poll_error"] = poll_error
        result["mode"] = started.get("mode")
        result["pie_running"] = started.get("pie_running")
        if started.get("hint"):
            result["hint"] = started["hint"]
        return result
    finally:
        if csv_active:
            stop = _unwrap(client.call(messages.PERF_CSV_STOP, timeout=60.0))
            if "error" in stop and csv_error is None:
                csv_error = stop.get("error")
            csv_deadline = time.monotonic() + 30.0
            while time.monotonic() < csv_deadline:
                status = _unwrap(client.call(messages.PERF_CAPTURE_STATUS, timeout=30.0))
                state = status.get("csv") or {}
                if not state.get("writing"):
                    csv_file = state.get("file") or csv_file
                    break
                time.sleep(_CAPTURE_POLL_SECONDS)
            result["csv_file"] = csv_file
            if csv_error is not None:
                result["csv_error"] = csv_error

def _capture_memreport(client: EditorClient, full: bool) -> dict[str, Any]:
    started = time.monotonic()
    before = time.time()
    command = "memreport -full" if full else "memreport"
    response = client.call(
        messages.CONSOLE_EXEC,
        {"command": command, "target": "auto"},
        timeout=120.0,
    )
    if not response.get("ok"):
        return response
    exec_result = response.get("result") or {}
    if not exec_result.get("handled"):
        return _error(
            "CommandNotFound",
            f"{command} was not handled: {exec_result.get('output', '')[:200]}",
        )

    found: Optional[dict[str, Any]] = None
    deadline = time.monotonic() + _MEMREPORT_WAIT_SECONDS
    while True:
        for item in _capture_files():
            if item["kind"] != "memreport" or item["modified"] < before - 2.0:
                continue
            if found is None or item["modified"] > found["modified"]:
                found = item
        if found is not None or time.monotonic() >= deadline:
            break
        time.sleep(0.25)
    if found is None:
        return _error(
            "MemReportNotFound",
            "memreport ran but no .memreport file appeared under Saved/Profiling/MemReports",
        )

    writing = True
    readable_deadline = time.monotonic() + 10.0
    while time.monotonic() < readable_deadline:
        try:
            with open(found["path"], "rb") as handle:
                handle.read(1)
        except OSError:
            time.sleep(0.25)
            continue
        writing = False
        break

    try:
        final_size = Path(found["path"]).stat().st_size
    except OSError:
        final_size = found["size"]
    payload = {
        "file": found["path"],
        "relative": found["file"],
        "bytes": final_size,
        "full": full,
        "target": exec_result.get("target", ""),
        "writing": writing,
        "waited_ms": round((time.monotonic() - started) * 1000.0),
    }
    if writing:
        payload["hint"] = "The engine still holds the memreport file; retry the summary once writing is false."
    return payload

def _parse_memreport(
    path: Path,
    sort: str,
    class_filter: str,
    offset: int,
    limit: int,
) -> dict[str, Any]:
    started = time.monotonic()
    try:
        size = path.stat().st_size
    except OSError as exc:
        return _error("FileUnavailable", str(exc))
    if size > _MAX_MEMREPORT_BYTES:
        return _error("FileTooLarge", f"{path.name} is larger than {_MAX_MEMREPORT_BYTES} bytes")
    sort_key = _MEMREPORT_SORT_KEYS.get(sort)
    if sort_key is None:
        return _error("InvalidRequest", "sort must be num_kb, count, or res_exc_kb")

    page_offset = max(0, offset)
    if page_offset >= _MAX_TOP_ROWS:
        return _error("InvalidRequest", f"offset exceeds the {_MAX_TOP_ROWS}-row cap; narrow the range")
    page_limit = max(1, min(limit, _MAX_TOP_ROWS - page_offset))
    keep = page_offset + page_limit
    needle = class_filter.lower()

    process: dict[str, Any] = {}
    memory_stats: dict[str, Any] = {}
    texture_groups: list[tuple[int, str]] = []
    objects_total: dict[str, Any] = {}
    rhi_total_mb: Optional[float] = None
    rhi_rows: list[dict[str, Any]] = []
    levels: list[dict[str, Any]] = []
    actor_totals: list[dict[str, Any]] = []
    top: list[tuple[Any, ...]] = []
    class_count = 0
    ranked = 0
    scanned = 0
    stopped_reason = ""
    section = "header"
    pending_actors = ""
    pending_section = ""
    seen_objects = False
    extra_sections: list[dict[str, Any]] = []
    current_extra: Optional[dict[str, Any]] = None

    def finalize_extra() -> None:
        nonlocal current_extra
        if current_extra is None:
            return
        rows = sorted(current_extra["rows"], reverse=True)[:5]
        if (rows or current_extra["total_count"] is not None) and len(extra_sections) < 10:
            extra_sections.append(
                {
                    "section": current_extra["section"],
                    "total_count": current_extra["total_count"],
                    "total_mb": current_extra["total_mb"],
                    "rows": [
                        {
                            "class": class_name,
                            "count": count,
                            "num_kb": num_kb,
                            "num_mb": round(num_kb / 1024.0, 3),
                        }
                        for num_kb, class_name, count in rows
                    ],
                }
            )
        current_extra = None

    try:
        with _open_text_with_retry(path) as handle:
            for raw in handle:
                if scanned >= _MAX_MEMREPORT_LINES:
                    stopped_reason = "lines"
                    break
                if time.monotonic() - started > _MAX_MEMREPORT_SECONDS:
                    stopped_reason = "time"
                    break
                scanned += 1
                line = raw.rstrip("\r\n")
                stripped = line.strip()
                if stripped == "Memory Stats:":
                    section = "memory"
                    continue
                if stripped == "Objects:":
                    if not seen_objects:
                        section = "objects"
                        seen_objects = True
                    else:
                        finalize_extra()
                        current_extra = {
                            "section": pending_section or "objects",
                            "total_count": None,
                            "total_mb": None,
                            "rows": [],
                        }
                        section = "extra_objects"
                    continue
                if stripped.startswith("RHI resource memory"):
                    section = "rhi"
                    continue
                if stripped == "Levels:":
                    section = "levels"
                    continue

                if section == "header":
                    match = _PROCESS_PHYSICAL_RE.match(stripped)
                    if match:
                        process["physical_used_mb"] = float(match.group(1))
                        process["physical_peak_mb"] = float(match.group(2))
                        continue
                    match = _PROCESS_VIRTUAL_RE.match(stripped)
                    if match:
                        process["virtual_used_mb"] = float(match.group(1))
                        process["virtual_peak_mb"] = float(match.group(2))
                        continue
                    match = _SYSTEM_PHYSICAL_RE.match(stripped)
                    if match:
                        process["system_used_mb"] = float(match.group(1))
                        process["system_free_mb"] = float(match.group(2))
                        process["system_total_mb"] = float(match.group(3))
                        continue
                    match = _SYSTEM_VIRTUAL_RE.match(stripped)
                    if match:
                        process["system_virtual_used_mb"] = float(match.group(1))
                        process["system_virtual_free_mb"] = float(match.group(2))
                        process["system_virtual_total_mb"] = float(match.group(3))
                    continue

                if section == "memory":
                    match = _MEMORY_STAT_RE.match(line)
                    if match:
                        texture_groups.append((int(match.group(1)), match.group(2)))
                        continue
                    match = _MEMORY_KEY_RE.match(stripped)
                    if match and len(memory_stats) < 50:
                        name = match.group(1).strip()
                        numbers = _MB_RE.findall(match.group(2))
                        if len(numbers) == 1:
                            memory_stats[name] = float(numbers[0])
                        elif len(numbers) >= 2:
                            memory_stats[name] = {"used_mb": float(numbers[0]), "unused_mb": float(numbers[1])}
                    continue

                if section == "objects":
                    match = _OBJECT_TOTAL_RE.match(stripped)
                    if match:
                        objects_total = {
                            "total_count": int(match.group(1)),
                            "total_mb": float(match.group(2)),
                            "max_mb": float(match.group(3)),
                            "res_mb": float(match.group(4)),
                            "res_ded_sys_mb": float(match.group(5) or 0.0),
                            "res_shr_sys_mb": float(match.group(6) or 0.0),
                            "res_ded_vid_mb": float(match.group(7) or 0.0),
                            "res_shr_vid_mb": float(match.group(8) or 0.0),
                            "res_unknown_mb": float(match.group(9) or 0.0),
                        }
                        section = "post_objects"
                        continue
                    match = _OBJECT_ROW_RE.match(line)
                    if not match:
                        continue
                    class_name = match.group(1)
                    count = int(match.group(2))
                    num_kb = float(match.group(3))
                    max_kb = float(match.group(4))
                    res_kb = float(match.group(5))
                    class_count += 1
                    if needle and needle not in class_name.lower():
                        continue
                    ranked += 1
                    key = {"num_kb": num_kb, "count": count, "res_exc_kb": res_kb}[sort_key]
                    item = (key, class_name, count, num_kb, max_kb, res_kb)
                    if len(top) < keep:
                        heapq.heappush(top, item)
                    elif key > top[0][0]:
                        heapq.heapreplace(top, item)
                    continue

                if section == "extra_objects":
                    match = _OBJECT_TOTAL_RE.match(stripped)
                    if match and current_extra is not None:
                        current_extra["total_count"] = int(match.group(1))
                        current_extra["total_mb"] = float(match.group(2))
                        finalize_extra()
                        section = "post"
                        continue
                    match = _OBJECT_ROW_RE.match(line)
                    if match and current_extra is not None:
                        current_extra["rows"].append(
                            (float(match.group(3)), match.group(1), int(match.group(2)))
                        )
                        continue
                    finalize_extra()
                    section = "post"
                    if stripped.endswith(":") and 1 <= len(stripped) <= 120 and stripped[0].isalpha():
                        pending_section = stripped[:-1]
                    continue

                if section == "rhi":
                    match = _RHI_TOTAL_RE.match(stripped)
                    if match:
                        rhi_total_mb = float(match.group(1))
                        continue
                    match = _RHI_ROW_RE.match(line)
                    if match:
                        byte_count = int(match.group(1))
                        rhi_rows.append(
                            {
                                "name": match.group(2),
                                "bytes": byte_count,
                                "mb": round(byte_count / (1024.0 * 1024.0), 3),
                            }
                        )
                    continue

                if section == "levels":
                    if not stripped:
                        continue
                    match = _ACTOR_LIST_RE.match(stripped)
                    if match:
                        pending_actors = match.group(1)
                        section = "actors"
                        continue
                    match = _LEVEL_RE.match(line)
                    if match and len(levels) < 200:
                        state = match.group(2).strip()
                        levels.append(
                            {
                                "package": match.group(1),
                                "state": state,
                                "loaded": "Unloaded" not in state,
                            }
                        )
                        continue
                    section = "post"
                    continue

                if section == "actors":
                    match = _ACTOR_TOTAL_RE.match(stripped)
                    if match and pending_actors:
                        actor_totals.append({"level": pending_actors, "total": int(match.group(1))})
                        pending_actors = ""
                        continue
                    match = _ACTOR_LIST_RE.match(stripped)
                    if match:
                        pending_actors = match.group(1)
                        continue
                    if not stripped:
                        continue
                    section = "post"
                    continue

                if section == "post":
                    match = _ACTOR_LIST_RE.match(stripped)
                    if match:
                        pending_actors = match.group(1)
                        section = "actors"
                        continue
                    if stripped.endswith(":") and 1 <= len(stripped) <= 120 and stripped[0].isalpha():
                        pending_section = stripped[:-1]
                    continue
    except PermissionError as exc:
        return _error(
            "FileBusy",
            f"{path.name} is still being written or cannot be read: {exc}; retry after perf_memreport_capture reports writing=false",
        )
    except OSError as exc:
        return _error("FileUnavailable", f"Unable to read {path}: {exc}")

    finalize_extra()
    rows = [
        {
            "class": class_name,
            "count": count,
            "num_kb": num_kb,
            "num_mb": round(num_kb / 1024.0, 3),
            "max_kb": max_kb,
            "res_exc_kb": res_kb,
        }
        for _, class_name, count, num_kb, max_kb, res_kb in sorted(top, reverse=True)[
            page_offset : page_offset + page_limit
        ]
    ]
    texture_groups.sort(reverse=True)
    return {
        "file": _relative(path),
        "path": str(path.resolve()),
        "bytes": size,
        "process": process,
        "memory_stats": memory_stats,
        "texture_groups": [
            {"name": name, "bytes": byte_count, "mb": round(byte_count / (1024.0 * 1024.0), 3)}
            for byte_count, name in texture_groups[:20]
        ],
        "texture_groups_total_mb": round(
            sum(byte_count for byte_count, _ in texture_groups) / (1024.0 * 1024.0), 3
        ),
        "objects": {
            **objects_total,
            "class_count": class_count,
            "sort": sort,
            "class_filter": class_filter,
            "top": rows,
            "total": ranked,
            "count": len(rows),
            "offset": page_offset,
            "limit": page_limit,
            "cap": _MAX_TOP_ROWS,
            "truncated": page_offset + len(rows) < ranked,
            "total_exact": not stopped_reason,
            "stopped_reason": stopped_reason,
        },
        "rhi": {
            "total_mb": rhi_total_mb,
            "resources": sorted(rhi_rows, key=lambda row: row["bytes"], reverse=True),
        },
        "levels": {"loaded": levels, "actor_totals": actor_totals},
        "object_sections": extra_sections,
        "scanned_lines": scanned,
        "stopped_reason": stopped_reason,
        "elapsed_ms": round((time.monotonic() - started) * 1000.0),
    }

def _same_map(left: str, right: str) -> bool:
    return bool(left) and bool(right) and left.split(".")[0] == right.split(".")[0]

def _read_capture_series(
    client: EditorClient,
    max_frames: int = 60000,
) -> tuple[list[dict[str, Any]], Optional[dict[str, Any]]]:
    rows: list[dict[str, Any]] = []
    offset = 0
    while offset < max_frames:
        page = _unwrap(
            client.call(
                messages.PERF_CAPTURE_SERIES,
                {
                    "offset": offset,
                    "limit": min(5000, max_frames - offset),
                    "fields": ["frame", "offset_ms", "frame_ms", "game_ms", "render_ms"],
                },
                timeout=30.0,
            )
        )
        if "error" in page:
            return rows, page.get("error")
        samples = page.get("samples") or []
        rows.extend(samples)
        offset += len(samples)
        total = int(page.get("total", 0) or 0)
        if not samples or offset >= total:
            break
    return rows, None

def _downsample_series(rows: list[dict[str, Any]], points: int) -> list[dict[str, Any]]:
    if not rows or points <= 0:
        return []
    if len(rows) <= points:
        return rows
    bucket = math.ceil(len(rows) / points)
    peaks: list[dict[str, Any]] = []
    for start in range(0, len(rows), bucket):
        chunk = rows[start : start + bucket]
        peaks.append(max(chunk, key=lambda row: float(row.get("frame_ms") or 0.0)))
    return peaks[:points]

def _wait_for_pie_stopped(client: EditorClient, max_seconds: float = 30.0) -> bool:
    deadline = time.monotonic() + max_seconds
    while time.monotonic() < deadline:
        status = _unwrap(client.call(messages.PIE_GET_STATUS, timeout=30.0))
        if "error" not in status and not status.get("active"):
            return True
        time.sleep(0.5)
    return False

def _wait_for_stable_frames(
    client: EditorClient,
    max_seconds: float,
) -> tuple[bool, int]:
    started = time.monotonic()
    samples: list[float] = []
    while time.monotonic() - started < max_seconds:
        snapshot = _unwrap(client.call(messages.PERF_SNAPSHOT, timeout=30.0))
        if "error" not in snapshot:
            frame_ms = (snapshot.get("timing") or {}).get("frame_ms")
            if isinstance(frame_ms, (int, float)):
                samples.append(float(frame_ms))
                samples = samples[-3:]
                if len(samples) == 3:
                    spread = max(samples) - min(samples)
                    if spread <= max(2.0, 0.15 * statistics.mean(samples)):
                        return True, round((time.monotonic() - started) * 1000.0)
        time.sleep(0.5)
    return False, round((time.monotonic() - started) * 1000.0)

def _reports_root() -> Path:
    return _profiling_root() / "Reports"

def _report_path(name: str) -> Path:
    if not _REPORT_NAME_RE.match(name):
        raise ValueError(
            "report name must be 1-80 characters of letters, digits, '.', '_' or '-'"
        )
    return _reports_root() / f"{name}.json"

def _report_unavailable(value: str, exc: Exception) -> dict[str, Any]:
    names = [path.stem for path in _list_report_files()]
    candidates = difflib.get_close_matches(value, names, n=5, cutoff=0.4)
    if not candidates:
        candidates = names[:5]
    details: dict[str, Any] = {"kind": "report", "requested": value}
    if candidates:
        details["candidates"] = candidates
    return _error("ReportUnavailable", str(exc), details)

def _is_report_file(path: Path) -> bool:
    return path.suffix.lower() == ".json" and not path.name.endswith(".meta.json")

def _list_report_files() -> list[Path]:
    root = _reports_root()
    if not root.is_dir():
        return []
    entries: list[tuple[Path, float]] = []
    for path in root.glob("*.json"):
        if not _is_report_file(path):
            continue
        try:
            entries.append((path, path.stat().st_mtime))
        except OSError:
            continue
    entries.sort(key=lambda item: item[1], reverse=True)
    return [path for path, _ in entries]

def _resolve_report(value: str) -> Path:
    raw = (value or "").strip()
    if not raw:
        raise ValueError("report name is required")
    if "/" in raw or "\\" in raw or raw.lower().endswith(".json"):
        path = _resolve_saved(raw)
        if path.suffix.lower() != ".json":
            raise ValueError(f"report must be a .json file: {value}")
        return path
    path = _report_path(raw)
    if not path.is_file():
        raise FileNotFoundError(f"report not found: {value}")
    return path

def _load_report(path: Path) -> dict[str, Any]:
    size = path.stat().st_size
    if size > _MAX_REPORT_BYTES:
        raise ValueError(f"report is larger than {_MAX_REPORT_BYTES} bytes")
    data = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or not ("capture" in data or "snapshot" in data):
        raise ValueError(f"not a perf report: {path.name}")
    return data

def _report_sidecar(path: Path) -> Path:
    return path.with_suffix(".meta.json")

def _write_report_sidecar(path: Path, report: dict[str, Any]) -> None:
    """Write the small metadata index next to a report so listing does not parse the body."""
    try:
        stat = path.stat()
        meta: dict[str, Any] = {"saved_name": report.get("saved_name")}
        meta.update(_report_metadata(report))
        meta["report_size"] = stat.st_size
        meta["report_modified"] = stat.st_mtime
        _report_sidecar(path).write_text(
            json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8"
        )
    except OSError:
        pass

def _read_report_sidecar(path: Path) -> Optional[dict[str, Any]]:
    sidecar = _report_sidecar(path)
    try:
        if not sidecar.is_file() or sidecar.stat().st_mtime < path.stat().st_mtime:
            return None
        data = json.loads(sidecar.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else None
    except (OSError, ValueError):
        return None

def _save_report(report: dict[str, Any], name: str) -> Path:
    path = _report_path(name)
    path.parent.mkdir(parents=True, exist_ok=True)
    report["saved_name"] = name
    report["saved_utc"] = datetime.now(timezone.utc).isoformat(timespec="seconds")
    path.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    _write_report_sidecar(path, report)
    return path

def _delta(baseline: Any, current: Any) -> Optional[dict[str, Any]]:
    if baseline is None or current is None:
        return None
    try:
        delta = float(current) - float(baseline)
    except (TypeError, ValueError):
        return None
    percent = (delta / float(baseline) * 100.0) if float(baseline) else None
    return {
        "baseline": baseline,
        "current": current,
        "delta": round(delta, 3),
        "pct": round(percent, 1) if percent is not None else None,
    }

def _report_metadata(report: dict[str, Any]) -> dict[str, Any]:
    capture = report.get("capture") or {}
    frame = capture.get("frame") or {}
    memreport = ((report.get("memreport") or {}).get("summary") or {})
    objects = memreport.get("objects") or {}
    process = memreport.get("process") or {}
    world = report.get("world") or {}
    assets = report.get("assets") or {}
    return {
        "mode": report.get("mode"),
        "saved_utc": report.get("saved_utc"),
        "frames": capture.get("frames"),
        "p95_ms": frame.get("p95"),
        "hitches_total": capture.get("hitches_total"),
        "process_physical_used_mb": process.get("physical_used_mb"),
        "objects_total": objects.get("total_count"),
        "actors_total": world.get("actors_total"),
        "ticking_actors": world.get("ticking_actors"),
        "asset_total_mb": assets.get("total_mb"),
    }

def _report_top_classes(report: dict[str, Any]) -> dict[str, float]:
    summary = ((report.get("memreport") or {}).get("summary") or {})
    rows = (summary.get("objects") or {}).get("top") or []
    return {
        row["class"]: float(row.get("num_kb", 0.0))
        for row in rows
        if isinstance(row, dict) and "class" in row
    }

def _compare_reports(
    baseline: dict[str, Any],
    current: dict[str, Any],
    top: int,
) -> dict[str, Any]:
    result: dict[str, Any] = {
        "baseline": {
            "name": baseline.get("saved_name"),
            "saved_utc": baseline.get("saved_utc"),
            "mode": baseline.get("mode"),
        },
        "current": {
            "name": current.get("saved_name"),
            "saved_utc": current.get("saved_utc"),
            "mode": current.get("mode"),
        },
        "missing": [],
    }
    base_capture = baseline.get("capture") or {}
    current_capture = current.get("capture") or {}
    if base_capture and current_capture:
        frame = {}
        for key in ("min", "avg", "p50", "p95", "p99", "max"):
            entry = _delta(
                (base_capture.get("frame") or {}).get(key),
                (current_capture.get("frame") or {}).get(key),
            )
            if entry is not None:
                frame[key] = entry
        for key in ("fps_avg", "frames", "hitches_total", "duration_ms"):
            entry = _delta(base_capture.get(key), current_capture.get(key))
            if entry is not None:
                frame[key] = entry
        result["frame"] = frame

        threads = {}
        for group in ("game", "render", "rhi"):
            entry = _delta(
                ((base_capture.get("threads") or {}).get(group) or {}).get("p95"),
                ((current_capture.get("threads") or {}).get(group) or {}).get("p95"),
            )
            if entry is not None:
                threads[group] = entry
        if threads:
            result["threads"] = threads
    else:
        result["missing"].append("capture")

    memory_getters = {
        "snapshot_used_physical_bytes": lambda report: (
            (report.get("snapshot") or {}).get("memory") or {}
        ).get("used_physical_bytes"),
        "process_physical_used_mb": lambda report: (
            ((report.get("memreport") or {}).get("summary") or {}).get("process") or {}
        ).get("physical_used_mb"),
        "process_physical_peak_mb": lambda report: (
            ((report.get("memreport") or {}).get("summary") or {}).get("process") or {}
        ).get("physical_peak_mb"),
        "objects_total_count": lambda report: (
            (((report.get("memreport") or {}).get("summary") or {}).get("objects") or {})
        ).get("total_count"),
        "objects_total_mb": lambda report: (
            (((report.get("memreport") or {}).get("summary") or {}).get("objects") or {})
        ).get("total_mb"),
        "rhi_total_mb": lambda report: (
            ((report.get("memreport") or {}).get("summary") or {}).get("rhi") or {}
        ).get("total_mb"),
        "texture_groups_total_mb": lambda report: (
            (report.get("memreport") or {}).get("summary") or {}
        ).get("texture_groups_total_mb"),
    }
    memory = {}
    for name, getter in memory_getters.items():
        entry = _delta(getter(baseline), getter(current))
        if entry is not None:
            memory[name] = entry
    if memory:
        result["memory"] = memory

    if bool(baseline.get("world")) != bool(current.get("world")):
        result["missing"].append("world")
    world_metrics = {
        "actors_total": lambda report: (report.get("world") or {}).get("actors_total"),
        "actors_matched": lambda report: (report.get("world") or {}).get("actors_matched"),
        "ticking_actors": lambda report: (report.get("world") or {}).get("ticking_actors"),
        "components_total": lambda report: (report.get("world") or {}).get("components_total"),
        "ticking_components": lambda report: (report.get("world") or {}).get("ticking_components"),
    }
    world = {}
    for name, getter in world_metrics.items():
        entry = _delta(getter(baseline), getter(current))
        if entry is not None:
            world[name] = entry
    if world:
        result["world"] = world

    if bool(baseline.get("assets")) != bool(current.get("assets")):
        result["missing"].append("assets")
    base_assets = baseline.get("assets") or {}
    current_assets = current.get("assets") or {}
    asset_total = _delta(base_assets.get("total_mb"), current_assets.get("total_mb"))
    if asset_total is not None:
        result["asset_total_mb"] = asset_total

    def _asset_rows(
        assets: dict[str, Any], list_key: str, row_key: str
    ) -> dict[str, dict[str, Any]]:
        return {
            str(row.get(row_key)): row
            for row in assets.get(list_key) or []
            if isinstance(row, dict) and row.get(row_key) is not None
        }

    def _asset_deltas(list_key: str, row_key: str, top: int) -> list[dict[str, Any]]:
        base_rows = _asset_rows(base_assets, list_key, row_key)
        current_rows = _asset_rows(current_assets, list_key, row_key)
        rows = []
        for name in sorted(set(base_rows) & set(current_rows)):
            base_bytes = base_rows[name].get("bytes")
            current_bytes = current_rows[name].get("bytes")
            entry = _delta(base_bytes, current_bytes)
            if entry is None:
                continue
            rows.append(
                {
                    row_key: name,
                    "baseline_bytes": base_bytes,
                    "current_bytes": current_bytes,
                    "delta_bytes": entry["delta"],
                    "delta_mb": round(entry["delta"] / (1024.0 * 1024.0), 3),
                }
            )
        rows.sort(key=lambda row: abs(row["delta_bytes"]), reverse=True)
        return rows[:top]

    if base_assets.get("assets") and current_assets.get("assets"):
        result["assets"] = _asset_deltas("assets", "path", top)
        result["assets_note"] = "Only paths present in both saved top asset rows are compared."
    result.setdefault("assets_note", "Asset rows are limited to the top rows saved in each report.")
    if base_assets.get("classes") and current_assets.get("classes"):
        result["asset_classes"] = _asset_deltas("classes", "class", top)
    if base_assets.get("directories") and current_assets.get("directories"):
        result["asset_directories"] = _asset_deltas("directories", "path", top)

    if bool(baseline.get("memreport")) != bool(current.get("memreport")):
        result["missing"].append("memreport")
    base_classes = _report_top_classes(baseline)
    current_classes = _report_top_classes(current)
    common_classes = sorted(set(base_classes) & set(current_classes))
    if common_classes:
        rows = []
        for name in common_classes:
            entry = _delta(base_classes[name], current_classes[name])
            if entry is not None:
                rows.append({"class": name, **entry})
        rows.sort(key=lambda row: abs(row["delta"]), reverse=True)
        result["classes"] = rows[:top]
        result["classes_note"] = "Only classes present in both saved top rows are compared."

    if bool(baseline.get("csv")) != bool(current.get("csv")):
        result["missing"].append("csv")
    base_stats = ((baseline.get("csv") or {}).get("summary") or {}).get("stats") or {}
    current_stats = ((current.get("csv") or {}).get("summary") or {}).get("stats") or {}
    common_columns = sorted(set(base_stats) & set(current_stats))
    if common_columns:
        rows = []
        for name in common_columns:
            p95 = _delta((base_stats[name] or {}).get("p95"), (current_stats[name] or {}).get("p95"))
            avg = _delta((base_stats[name] or {}).get("avg"), (current_stats[name] or {}).get("avg"))
            if p95 is None and avg is None:
                continue
            rows.append({"column": name, "p95": p95, "avg": avg})
        rows.sort(
            key=lambda row: abs((row.get("p95") or {}).get("delta") or 0.0),
            reverse=True,
        )
        result["csv_columns"] = rows[:top]

    base_log = (baseline.get("log") or {}).get("total")
    current_log = (current.get("log") or {}).get("total")
    if base_log is not None or current_log is not None:
        result["log_total"] = _delta(base_log, current_log)

    result["top"] = top
    return result
