"""Generated profiling reports: compare, HTML, insights, and pruning."""

from __future__ import annotations

import html as html_module
import re
import statistics
import time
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

from unrealmcp.tools.perf._support import (
    _MAX_TOP_ROWS,
    _REPORT_NAME_RE,
    _capture_memreport,
    _capture_summary_source,
    _compare_reports,
    _delta,
    _downsample_series,
    _is_report_file,
    _list_report_files,
    _load_report,
    _parse_memreport,
    _read_capture_series,
    _read_report_sidecar,
    _report_metadata,
    _report_unavailable,
    _reports_root,
    _resolve_report,
    _resolve_saved,
    _run_capture,
    _same_map,
    _save_report,
    _summarize_capture,
    _wait_for_pie_stopped,
    _wait_for_stable_frames,
    _write_report_sidecar,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def perf_profile_report(
        duration_seconds: int = 10,
        warmup_seconds: int = 2,
        hitch_threshold_ms: int = 50,
        max_hitches: int = 20,
        include_csv: bool = True,
        include_memreport: bool = True,
        include_world_stats: bool = False,
        include_asset_memory: bool = False,
        include_trace: bool = False,
        include_stat_file: bool = False,
        trace_channels: str = "",
        include_series: bool = False,
        series_points: int = 200,
        log_pattern: str = "",
        log_limit: int = 20,
        save_as: str = "",
    ) -> dict[str, Any]:
        """Run one profiling pass and return a combined report.

        Takes a snapshot, samples frames (with an optional CSV capture), optionally writes
        and summarizes a memreport, optionally records world_stats and asset_memory, and
        optionally searches the editor log inside the capture window. include_trace starts a
        .utrace capture and include_stat_file runs stat startfile around the frame capture;
        both stop right after it so their windows align, and the report carries trace and
        stat_file. trace_channels is the optional Trace.Start channel set. include_series
        stores a downsampled frame series (series_points, 20-2000) that keeps the peak frame
        in each bucket, for charts and report insights.
        duration_seconds is 1-300 and warmup_seconds is 0-60. The call blocks for about
        warmup_seconds + duration_seconds plus the memreport and asset scan time. Optional
        steps that fail are listed under errors and do not discard the capture. csv and
        memreport summaries are capped to 5 and 10 rows; world_stats and asset_memory keep
        their top 10 rows. save_as writes the report to
        Saved/Profiling/Reports/<name>.json and adds report_name and report_file; the name is
        1-80 letters, digits, '.', '_' or '-'. Requires the editor; start PIE first for
        gameplay numbers.
        """
        report: dict[str, Any] = {"errors": []}
        snapshot = _unwrap(client.call(messages.PERF_SNAPSHOT, timeout=30.0))
        if "error" in snapshot:
            report["errors"].append({"step": "snapshot", "error": snapshot.get("error")})
        else:
            report["snapshot"] = snapshot

        trace_info: Optional[dict[str, Any]] = None
        stat_info: Optional[dict[str, Any]] = None
        trace_started = False
        stat_started = False
        if include_trace:
            started = perf_trace_start(channels=trace_channels)
            if "error" in started:
                report["errors"].append({"step": "trace_start", "error": started.get("error")})
            else:
                trace_started = True
                trace_info = {
                    "started": True,
                    "channels": started.get("channels"),
                    "command": started.get("command"),
                }
        if include_stat_file:
            started = perf_stat_start()
            if "error" in started:
                report["errors"].append(
                    {"step": "stat_file_start", "error": started.get("error")}
                )
            else:
                stat_started = True
                stat_info = {"started": True, "folder": started.get("folder")}

        params: dict[str, Any] = {
            "warmup_seconds": warmup_seconds,
            "duration_seconds": duration_seconds,
            "hitch_threshold_ms": hitch_threshold_ms,
            "max_hitches": max_hitches,
            "max_frames": 60000,
        }
        try:
            capture = _run_capture(client, params, include_csv)
        finally:
            if stat_started:
                stopped = perf_stat_stop()
                if "error" in stopped:
                    report["errors"].append(
                        {"step": "stat_file_stop", "error": stopped.get("error")}
                    )
                else:
                    stat_info = {
                        **(stat_info or {}),
                        **{
                            key: stopped.get(key)
                            for key in ("file", "bytes", "writing", "hint")
                        },
                    }
                    report["stat_file"] = stat_info
            if trace_started:
                stopped = perf_trace_stop()
                if "error" in stopped:
                    report["errors"].append({"step": "trace_stop", "error": stopped.get("error")})
                else:
                    trace_info = {
                        **(trace_info or {}),
                        **{
                            key: stopped.get(key)
                            for key in ("file", "relative", "bytes", "writing", "channels")
                        },
                    }
                    report["trace"] = trace_info
        if "error" in capture:
            if trace_info is not None:
                capture["trace"] = trace_info
            if stat_info is not None:
                capture["stat_file"] = stat_info
            return capture
        report["capture"] = capture
        report["mode"] = capture.get("mode")
        report["pie_running"] = capture.get("pie_running")
        report["window"] = capture.get("window")
        if capture.get("hint"):
            report["hint"] = capture["hint"]

        if include_series:
            rows, series_error = _read_capture_series(client)
            if series_error is not None:
                report["errors"].append({"step": "series", "error": series_error})
            else:
                points = max(20, min(int(series_points), 2000))
                report["series"] = _downsample_series(rows, points)
                report["series_points"] = points
                report["series_frames"] = len(rows)

        if include_csv:
            csv_file = capture.get("csv_file")
            if csv_file:
                summary = _summarize_capture(Path(csv_file), None, "", 0, 5)
                if "error" in summary:
                    report["errors"].append({"step": "csv_summary", "error": summary["error"]})
                report["csv"] = {"file": csv_file, "summary": summary}
            else:
                report["errors"].append(
                    {"step": "csv", "error": capture.get("csv_error") or {"code": "CsvUnavailable"}}
                )

        if include_memreport:
            memreport = _capture_memreport(client, True)
            if "error" in memreport:
                report["errors"].append({"step": "memreport", "error": memreport.get("error")})
            else:
                if memreport.get("writing"):
                    summary = {"error": {"code": "MemReportBusy", "message": "The engine is still writing the memreport"}}
                else:
                    summary = _parse_memreport(Path(memreport["file"]), "num_kb", "", 0, 10)
                if "error" in summary:
                    report["errors"].append({"step": "memreport_summary", "error": summary["error"]})
                report["memreport"] = {
                    "file": memreport["file"],
                    "bytes": memreport["bytes"],
                    "writing": memreport.get("writing", False),
                    "summary": summary,
                }

        if include_world_stats:
            world = _unwrap(
                client.call(
                    messages.PERF_WORLD_STATS,
                    {"limit": 10, "max_seconds": 5.0},
                    timeout=60.0,
                )
            )
            if "error" in world:
                report["errors"].append({"step": "world_stats", "error": world.get("error")})
            else:
                report["world"] = world

        if include_asset_memory:
            assets = _unwrap(
                client.call(
                    messages.PERF_ASSET_MEMORY,
                    {"limit": 10, "max_assets": 50000, "max_seconds": 15.0},
                    timeout=120.0,
                )
            )
            if "error" in assets:
                report["errors"].append({"step": "asset_memory", "error": assets.get("error")})
            else:
                report["assets"] = assets

        if log_pattern:
            window = report.get("window") or {}
            log = search_log(
                log_pattern,
                time_from=window.get("start_local", "") or "",
                limit=max(1, min(int(log_limit), 200)),
            )
            if "error" in log:
                report["errors"].append({"step": "log", "error": log.get("error")})
            else:
                report["log"] = {
                    "window": {"from": log.get("time_from"), "to": log.get("time_to")},
                    "total": log.get("total"),
                    "matches": log.get("matches"),
                }
        if save_as:
            try:
                path = _save_report(report, save_as)
            except (ValueError, OSError) as exc:
                report["errors"].append(
                    {"step": "save_report", "error": {"code": "ReportSaveFailed", "message": str(exc)}}
                )
            else:
                report["report_name"] = save_as
                report["report_file"] = str(path.resolve())
        return report

    @mcp.tool()
    def perf_pie_profile(
        duration_seconds: int = 10,
        warmup_seconds: int = 2,
        hitch_threshold_ms: int = 50,
        max_hitches: int = 20,
        map: str = "",
        settle_mode: str = "fixed",
        settle_seconds: int = 2,
        settle_max_seconds: int = 15,
        include_csv: bool = True,
        include_memreport: bool = False,
        include_world_stats: bool = False,
        include_asset_memory: bool = False,
        include_trace: bool = False,
        include_stat_file: bool = False,
        trace_channels: str = "",
        include_series: bool = False,
        series_points: int = 200,
        log_pattern: str = "",
        log_limit: int = 20,
        save_as: str = "",
    ) -> dict[str, Any]:
        """Profile the open map or a named map under PIE.

        With map empty this profiles the open map, starting and stopping PIE when needed.
        With map set and a different map open, it opens that map first (refusing when the
        open map has unsaved levels), profiles, then restores the original map; PIE must
        not be active. settle_mode fixed waits settle_seconds (0-30); auto polls frame_ms
        until three samples are within 2 ms or 15% and stops at settle_max_seconds (1-60).
        Capture options match perf_profile_report, including include_trace,
        include_stat_file, trace_channels, include_series, and series_points. The report
        gains pie.started_by_tool, pie.stopped, map, and settle; PIE is stopped only when
        this call started it.
        """
        if settle_mode not in ("fixed", "auto"):
            return _error("InvalidRequest", "settle_mode must be fixed or auto")
        status = _unwrap(client.call(messages.PIE_GET_STATUS, timeout=30.0))
        if "error" in status:
            return status

        map_info: dict[str, Any] = {
            "requested": map,
            "original": "",
            "switched": False,
            "restored": False,
        }
        original_map = ""
        if map:
            current = _unwrap(client.call(messages.LEVEL_GET_CURRENT, timeout=30.0))
            if "error" in current:
                return current
            original_map = (
                current.get("map_package")
                or current.get("map")
                or current.get("current_level")
                or ""
            )
            map_info["original"] = original_map
            if status.get("active"):
                if not _same_map(original_map, map):
                    return _error(
                        "PieAlreadyRunning",
                        "PIE is already active on another map; stop it before switching maps",
                    )
            elif original_map and not _same_map(original_map, map):
                levels = current.get("levels") or []
                if any(bool(level.get("is_dirty")) for level in levels):
                    return _error(
                        "LevelDirty",
                        "The open map has unsaved levels; save or discard them before switching maps",
                    )
                opened = _unwrap(
                    client.call(
                        messages.LEVEL_OPEN,
                        {"path": map, "save_dirty": False, "reload": False},
                        timeout=180.0,
                    )
                )
                if "error" in opened:
                    return opened
                map_info["switched"] = True

        started = False
        if not status.get("active"):
            start = _unwrap(
                client.call(
                    messages.PIE_START,
                    {"mode": "simulate", "destination": "viewport"},
                    timeout=180.0,
                )
            )
            if "error" in start:
                if map_info["switched"] and original_map:
                    _unwrap(
                        client.call(
                            messages.LEVEL_OPEN,
                            {"path": original_map, "save_dirty": False, "reload": False},
                            timeout=180.0,
                        )
                    )
                return start
            started = True
            deadline = time.monotonic() + 60.0
            active = False
            while time.monotonic() < deadline:
                state = _unwrap(client.call(messages.PIE_GET_STATUS, timeout=30.0))
                if "error" not in state and state.get("active"):
                    active = True
                    break
                time.sleep(0.5)
            if not active:
                _unwrap(client.call(messages.PIE_STOP, timeout=180.0))
                if map_info["switched"] and original_map:
                    _unwrap(
                        client.call(
                            messages.LEVEL_OPEN,
                            {"path": original_map, "save_dirty": False, "reload": False},
                            timeout=180.0,
                        )
                    )
                return _error("PieStartTimeout", "PIE did not become active within 60 seconds")

        settle_info: dict[str, Any] = {"mode": settle_mode}
        if settle_mode == "auto":
            stable, waited = _wait_for_stable_frames(
                client,
                max(1, min(int(settle_max_seconds), 60)),
            )
            settle_info.update({"stable": stable, "waited_ms": waited})
        else:
            settle = max(0, min(int(settle_seconds), 30))
            settle_info["seconds"] = settle
            if settle:
                time.sleep(settle)

        stop_info: dict[str, Any] = {"started_by_tool": started, "stopped": False}
        try:
            report = perf_profile_report(
                duration_seconds=duration_seconds,
                warmup_seconds=warmup_seconds,
                hitch_threshold_ms=hitch_threshold_ms,
                max_hitches=max_hitches,
                include_csv=include_csv,
                include_memreport=include_memreport,
                include_world_stats=include_world_stats,
                include_asset_memory=include_asset_memory,
                include_trace=include_trace,
                include_stat_file=include_stat_file,
                trace_channels=trace_channels,
                include_series=include_series,
                series_points=series_points,
                log_pattern=log_pattern,
                log_limit=log_limit,
                save_as=save_as,
            )
        finally:
            if started:
                stop = _unwrap(client.call(messages.PIE_STOP, timeout=180.0))
                if "error" in stop:
                    stop_info["stop_error"] = stop.get("error")
                else:
                    stop_info["stopped"] = True
                    stop_info["stop"] = stop
                    stop_info["fully_stopped"] = _wait_for_pie_stopped(client)
            if map_info["switched"] and original_map and (
                not started or stop_info.get("fully_stopped")
            ):
                restored = _unwrap(
                    client.call(
                        messages.LEVEL_OPEN,
                        {"path": original_map, "save_dirty": False, "reload": False},
                        timeout=180.0,
                    )
                )
                if "error" in restored:
                    map_info["restore_error"] = restored.get("error")
                else:
                    map_info["restored"] = True
        if "error" in report:
            report["pie"] = stop_info
            report["map"] = map_info
            report["settle"] = settle_info
            return report
        report["pie"] = stop_info
        report["map"] = map_info
        report["settle"] = settle_info
        return report

    @mcp.tool()
    def perf_profile_repeat(
        repeat: int = 3,
        duration_seconds: int = 10,
        warmup_seconds: int = 2,
        hitch_threshold_ms: int = 50,
        max_hitches: int = 20,
        include_csv: bool = False,
        include_memreport: bool = False,
        include_world_stats: bool = False,
        include_asset_memory: bool = False,
        log_pattern: str = "",
        log_limit: int = 20,
        save_as: str = "",
    ) -> dict[str, Any]:
        """Run perf_profile_report several times and summarize the spread.

        repeat is 1-10. Each run uses the same options; csv and memreport default to false
        to avoid creating many files. save_as, when set, saves each report as
        <save_as>_run<N>. The result has runs with frames, p95_ms, max_ms, hitches_total,
        and fps_avg, used_physical_mb, and uobject_count, plus a summary with values, median,
        min, and max per metric and a trend with first/last/delta/per_run. Failed runs are
        listed under errors. The call blocks for roughly repeat times the single-run cost,
        so keep duration_seconds small for interactive use.
        """
        runs = max(1, min(int(repeat), 10))
        values: dict[str, list[float]] = {
            "p95_ms": [],
            "max_ms": [],
            "hitches_total": [],
            "fps_avg": [],
            "used_physical_mb": [],
            "uobject_count": [],
        }
        run_rows: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        for index in range(runs):
            name = f"{save_as}_run{index + 1}" if save_as else ""
            report = perf_profile_report(
                duration_seconds=duration_seconds,
                warmup_seconds=warmup_seconds,
                hitch_threshold_ms=hitch_threshold_ms,
                max_hitches=max_hitches,
                include_csv=include_csv,
                include_memreport=include_memreport,
                include_world_stats=include_world_stats,
                include_asset_memory=include_asset_memory,
                log_pattern=log_pattern,
                log_limit=log_limit,
                save_as=name,
            )
            if "error" in report:
                errors.append({"run": index + 1, "error": report.get("error")})
                run_rows.append({"run": index + 1, "error": report.get("error")})
                continue
            capture = report.get("capture") or {}
            frame = capture.get("frame") or {}
            snapshot = report.get("snapshot") or {}
            memory = snapshot.get("memory") or {}
            used_bytes = memory.get("used_physical_bytes")
            used_mb = (
                float(used_bytes) / (1024.0 * 1024.0)
                if isinstance(used_bytes, (int, float))
                else None
            )
            uobjects = snapshot.get("uobject_count")
            row = {
                "run": index + 1,
                "frames": capture.get("frames"),
                "p95_ms": frame.get("p95"),
                "max_ms": frame.get("max"),
                "hitches_total": capture.get("hitches_total"),
                "fps_avg": capture.get("fps_avg"),
                "used_physical_mb": round(used_mb, 3) if used_mb is not None else None,
                "uobject_count": uobjects,
            }
            run_rows.append(row)
            for key, value in (
                ("p95_ms", frame.get("p95")),
                ("max_ms", frame.get("max")),
                ("hitches_total", capture.get("hitches_total")),
                ("fps_avg", capture.get("fps_avg")),
                ("used_physical_mb", used_mb),
                ("uobject_count", uobjects),
            ):
                if isinstance(value, (int, float)):
                    values[key].append(float(value))
            if report.get("errors"):
                errors.append({"run": index + 1, "errors": report["errors"]})

        summary: dict[str, Any] = {}
        for key, items in values.items():
            if not items:
                summary[key] = {"values": [], "median": None, "min": None, "max": None}
                continue
            ordered = sorted(items)
            summary[key] = {
                "values": [round(value, 3) for value in items],
                "median": round(statistics.median(ordered), 3),
                "min": round(ordered[0], 3),
                "max": round(ordered[-1], 3),
            }
        trend: dict[str, Any] = {}
        for key, items in values.items():
            if len(items) < 2:
                continue
            trend[key] = {
                "first": round(items[0], 3),
                "last": round(items[-1], 3),
                "delta": round(items[-1] - items[0], 3),
                "per_run": round((items[-1] - items[0]) / (len(items) - 1), 3),
            }
        return {
            "repeat": runs,
            "runs": run_rows,
            "summary": summary,
            "trend": trend,
            "errors": errors,
        }

    @mcp.tool()
    def perf_report_list(
        offset: int = 0, limit: int = 50, include_metadata: bool = True
    ) -> dict[str, Any]:
        """List saved profiling reports.

        Reports live under Saved/Profiling/Reports/<name>.json. Each row has name, file,
        path, size, modified, and, when include_metadata is true, the saved mode, saved_utc,
        frames, p95_ms, hitches_total, process_physical_used_mb, and objects_total. Rows are
        sorted by modified (newest first), ties by file name, before paging; the result has total, count, offset,
        limit, truncated, and skipped. limit is 1-200 (default 50). Reports saved by this server keep a
        <name>.meta.json sidecar, so listing reads the sidecar instead of the report body;
        older reports are parsed once and their sidecar is written (indexed counts those).
        A report that cannot be read keeps its file fields and adds error. Pass
        include_metadata=false to list without reading any metadata. Does not require the editor.
        """
        root = _reports_root()
        entries: list[tuple[Path, float]] = []
        skipped = 0
        if root.is_dir():
            for path in root.glob("*.json"):
                if not _is_report_file(path):
                    continue
                try:
                    entries.append((path, path.stat().st_mtime))
                except OSError:
                    skipped += 1
            entries.sort(key=lambda item: (-item[1], item[0].name))
        files = [path for path, _ in entries]
        page_offset = max(0, int(offset))
        page_limit = max(1, min(int(limit), 200))
        rows: list[dict[str, Any]] = []
        indexed = 0
        for path in files[page_offset : page_offset + page_limit]:
            try:
                stat = path.stat()
            except OSError:
                skipped += 1
                continue
            row: dict[str, Any] = {
                "name": path.stem,
                "file": _relative(path),
                "path": str(path.resolve()),
                "size": stat.st_size,
                "modified": stat.st_mtime,
            }
            if include_metadata:
                sidecar = _read_report_sidecar(path)
                if sidecar is not None:
                    row.update(
                        {
                            key: value
                            for key, value in sidecar.items()
                            if key not in {"report_size", "report_modified", "saved_name"}
                        }
                    )
                else:
                    try:
                        report = _load_report(path)
                    except (ValueError, OSError) as exc:
                        row["error"] = {"code": "InvalidReport", "message": str(exc)}
                    else:
                        row.update(_report_metadata(report))
                        _write_report_sidecar(path, report)
                        indexed += 1
            rows.append(row)
        return {
            "folder": str(root),
            "include_metadata": include_metadata,
            "indexed": indexed,
            "total": len(files),
            "total_exact": True,
            "count": len(rows),
            "offset": page_offset,
            "limit": page_limit,
            "truncated": page_offset + len(rows) < len(files),
            "skipped": skipped,
            "reports": rows,
        }

    @mcp.tool()
    def perf_report_compare(
        baseline: str = "",
        current: str = "",
        top: int = 10,
        baseline_prefix: str = "",
        max_p95_regression_pct: Optional[float] = None,
        max_hitch_increase: Optional[int] = None,
        max_memory_increase_mb: Optional[float] = None,
    ) -> dict[str, Any]:
        """Compare two saved profiling reports.

        baseline and current are report names or .json paths under Saved. When current is
        empty it uses the newest report; when baseline is empty it uses the newest report
        matching baseline_prefix that is not the current one. frame compares
        min/avg/p50/p95/p99/max, fps_avg, frames, hitches_total, and duration_ms; threads
        compares game/render/rhi p95. memory compares snapshot physical memory and the
        memreport process, object, RHI, and texture-group totals. world compares actor/tick
        totals; assets/asset_classes/asset_directories compare saved top asset rows. classes
        compares memreport classes present in both saved top rows, and csv_columns compares
        common column p95/avg. Each entry has baseline, current, delta, and pct (null when
        the baseline is zero).
        max_p95_regression_pct, max_hitch_increase, and max_memory_increase_mb add a verdict:
        violate them to get verdict "fail" with violations; otherwise "pass" when at least
        one threshold was evaluated, or "not_evaluated" when none could be. thresholds
        reports evaluated and skipped metrics. top (1-50) limits compared rows. missing lists
        sections absent from one side. A missing report returns ReportUnavailable with
        details.requested and details.candidates. Does not require the editor.
        """
        for name, value in (
            ("max_p95_regression_pct", max_p95_regression_pct),
            ("max_hitch_increase", max_hitch_increase),
            ("max_memory_increase_mb", max_memory_increase_mb),
        ):
            if value is not None and value < 0:
                return _error("InvalidRequest", f"{name} must be greater than or equal to 0")
        if baseline_prefix and not re.fullmatch(r"[A-Za-z0-9._-]{1,80}", baseline_prefix):
            return _error(
                "InvalidRequest",
                "baseline_prefix may only contain letters, digits, '.', '_' or '-'",
            )
        files = _list_report_files()
        try:
            if current:
                current_path = _resolve_report(current)
            else:
                if not files:
                    raise FileNotFoundError("no saved reports exist")
                current_path = files[0]
            if baseline:
                baseline_path = _resolve_report(baseline)
            else:
                current_resolved = current_path.resolve()
                baseline_path = None
                for path in files:
                    if path.resolve() == current_resolved:
                        continue
                    if baseline_prefix and not path.stem.startswith(baseline_prefix):
                        continue
                    baseline_path = path
                    break
                if baseline_path is None:
                    suffix = f" with prefix '{baseline_prefix}'" if baseline_prefix else ""
                    raise FileNotFoundError(f"no baseline report found{suffix}")
            baseline_report = _load_report(baseline_path)
            current_report = _load_report(current_path)
        except FileNotFoundError as exc:
            return _report_unavailable(current or baseline or "report", exc)
        except (ValueError, OSError) as exc:
            return _report_unavailable(current or baseline or "report", exc)
        limit = max(1, min(int(top), 50))
        result = _compare_reports(baseline_report, current_report, limit)
        result["baseline"]["file"] = _relative(baseline_path)
        result["current"]["file"] = _relative(current_path)

        violations: list[dict[str, Any]] = []
        skipped: list[dict[str, Any]] = []
        evaluated = 0

        if max_p95_regression_pct is not None:
            entry = (result.get("frame") or {}).get("p95")
            if entry is None or not entry.get("baseline"):
                skipped.append({"metric": "p95_ms", "reason": "missing"})
            else:
                limit_value = float(entry["baseline"]) * (1.0 + float(max_p95_regression_pct) / 100.0)
                evaluated += 1
                if float(entry["current"]) > limit_value:
                    violations.append(
                        {
                            "metric": "p95_ms",
                            "baseline": entry["baseline"],
                            "current": entry["current"],
                            "delta": entry["delta"],
                            "pct": entry["pct"],
                            "limit": round(limit_value, 3),
                            "limit_pct": max_p95_regression_pct,
                        }
                    )

        if max_hitch_increase is not None:
            entry = (result.get("frame") or {}).get("hitches_total")
            if entry is None or entry.get("baseline") is None:
                skipped.append({"metric": "hitches_total", "reason": "missing"})
            else:
                increase = float(entry["current"]) - float(entry["baseline"])
                evaluated += 1
                if increase > float(max_hitch_increase):
                    violations.append(
                        {
                            "metric": "hitches_total",
                            "baseline": entry["baseline"],
                            "current": entry["current"],
                            "delta": increase,
                            "limit": max_hitch_increase,
                        }
                    )

        if max_memory_increase_mb is not None:
            memory = result.get("memory") or {}
            entry = memory.get("process_physical_used_mb")
            scale = 1.0
            metric_name = "process_physical_used_mb"
            if entry is None:
                entry = memory.get("snapshot_used_physical_bytes")
                scale = 1024.0 * 1024.0
                metric_name = "snapshot_used_physical_bytes"
            if entry is None or entry.get("baseline") is None:
                skipped.append({"metric": metric_name, "reason": "missing"})
            else:
                increase_mb = (float(entry["current"]) - float(entry["baseline"])) / scale
                evaluated += 1
                if increase_mb > float(max_memory_increase_mb):
                    violations.append(
                        {
                            "metric": metric_name,
                            "baseline": entry["baseline"],
                            "current": entry["current"],
                            "delta_mb": round(increase_mb, 3),
                            "limit_mb": max_memory_increase_mb,
                        }
                    )

        result["thresholds"] = {"evaluated": evaluated, "skipped": skipped}
        result["violations"] = violations
        result["verdict"] = (
            "fail" if violations else ("pass" if evaluated else "not_evaluated")
        )
        return result

    @mcp.tool()
    def perf_report_html(name: str, output: str = "") -> dict[str, Any]:
        """Render a saved profiling report as a static HTML summary.

        name is a report name or .json path under Saved. output overrides the HTML file name
        (defaults to the report name) and is written next to the report as <name>.html.
        The page has summary cards, frame percentiles, threads, hitches, markers, memreport
        classes and sections, asset rows and directories, top CSV columns, and log matches
        when present. Returns name, file, path, and bytes. A missing report returns
        ReportUnavailable with details.candidates. Does not require the editor.
        """
        try:
            path = _resolve_report(name)
            report = _load_report(path)
        except FileNotFoundError as exc:
            return _report_unavailable(name, exc)
        except (ValueError, OSError) as exc:
            return _report_unavailable(name, exc)
        out_name = output or path.stem
        if not _REPORT_NAME_RE.match(out_name):
            return _error(
                "InvalidRequest",
                "output must be 1-80 characters of letters, digits, '.', '_' or '-'",
            )
        out_path = _reports_root() / f"{out_name}.html"
        out_path.parent.mkdir(parents=True, exist_ok=True)
        escape = html_module.escape

        def table(headers: list[str], rows: list[list[Any]]) -> str:
            if not rows:
                return "<p class=\"empty\">No data.</p>"
            head = "".join(f"<th>{escape(str(value))}</th>" for value in headers)
            body = "".join(
                "<tr>"
                + "".join(f"<td>{escape(str(value))}</td>" for value in row)
                + "</tr>"
                for row in rows
            )
            return f"<table><thead><tr>{head}</tr></thead><tbody>{body}</tbody></table>"

        capture = report.get("capture") or {}
        frame = capture.get("frame") or {}
        threads = capture.get("threads") or {}
        cards = [
            ("mode", report.get("mode")),
            ("frames", capture.get("frames")),
            ("p95_ms", frame.get("p95")),
            ("max_ms", frame.get("max")),
            ("fps_avg", capture.get("fps_avg")),
            ("hitches", capture.get("hitches_total")),
        ]
        card_html = "".join(
            f"<div class=\"card\"><div class=\"label\">{escape(str(label))}</div>"
            f"<div class=\"value\">{escape(str(value))}</div></div>"
            for label, value in cards
        )
        frame_rows = [[key, frame.get(key)] for key in ("min", "avg", "p50", "p95", "p99", "max")]
        thread_rows = [
            [group, (threads.get(group) or {}).get("p95"), (threads.get(group) or {}).get("max")]
            for group in ("game", "render", "rhi")
            if threads.get(group)
        ]
        hitch_rows = [
            [row.get("frame"), row.get("offset_ms"), row.get("frame_ms"), row.get("game_ms"), row.get("render_ms")]
            for row in capture.get("hitches") or []
        ]
        marker_rows = [
            [row.get("name"), row.get("offset_ms"), row.get("frame")]
            for row in capture.get("markers") or []
        ]
        memreport = ((report.get("memreport") or {}).get("summary") or {})
        class_rows = [
            [row.get("class"), row.get("count"), row.get("num_kb")]
            for row in ((memreport.get("objects") or {}).get("top") or [])
        ]
        section_rows = [
            [row.get("section"), row.get("total_count"), row.get("total_mb")]
            for row in memreport.get("object_sections") or []
        ]
        assets = report.get("assets") or {}
        asset_rows = [
            [row.get("path"), row.get("class"), row.get("mb"), row.get("disk_mb")]
            for row in assets.get("assets") or []
        ]
        directory_rows = [
            [row.get("path"), row.get("count"), row.get("mb")]
            for row in assets.get("directories") or []
        ]
        csv_stats = ((report.get("csv") or {}).get("summary") or {}).get("stats") or {}
        csv_rows = [
            [column, stats.get("p50"), stats.get("p95"), stats.get("max")]
            for column, stats in sorted(
                csv_stats.items(),
                key=lambda item: -(item[1].get("p95") or 0.0),
            )[:10]
        ]
        log = report.get("log") or {}
        log_rows = [
            [row.get("time"), row.get("text")]
            for row in log.get("matches") or []
        ]
        series = report.get("series") or []
        timeline = "<p class=\"empty\">No downsampled series in this report.</p>"
        if series:
            values = [float(row.get("frame_ms") or 0.0) for row in series]
            offsets = [
                float(row.get("offset_ms") or index)
                for index, row in enumerate(series)
            ]
            max_value = max([max(values), float(frame.get("p95") or 0.0), 1.0])
            max_offset = max(offsets) or 1.0
            width, height, pad = 900, 220, 28

            def px(value: float) -> float:
                return pad + (value / max_offset) * (width - 2 * pad)

            def py(value: float) -> float:
                return height - pad - (value / max_value) * (height - 2 * pad)

            polyline = " ".join(
                f"{px(offset):.1f},{py(value):.1f}"
                for offset, value in zip(offsets, values)
            )
            hitch_frames = {
                int(row.get("frame"))
                for row in capture.get("hitches") or []
                if row.get("frame") is not None
            }
            dots = "".join(
                f"<circle cx=\"{px(offset):.1f}\" cy=\"{py(value):.1f}\" r=\"2.5\" fill=\"#cf222e\"/>"
                for offset, value, row in zip(offsets, values, series)
                if int(row.get("frame") or -1) in hitch_frames
            )
            marker_lines = ""
            for marker in capture.get("markers") or []:
                offset = float(marker.get("offset_ms") or 0.0)
                marker_lines += (
                    f"<line x1=\"{px(offset):.1f}\" y1=\"{pad}\" "
                    f"x2=\"{px(offset):.1f}\" y2=\"{height - pad}\" "
                    f"stroke=\"#8250df\" stroke-dasharray=\"3,3\"/>"
                    f"<text x=\"{px(offset) + 3:.1f}\" y=\"{pad + 12}\" "
                    f"font-size=\"11\" fill=\"#8250df\">{escape(str(marker.get('name') or ''))}</text>"
                )
            p95 = frame.get("p95")
            p95_line = ""
            if isinstance(p95, (int, float)) and p95 > 0:
                p95_line = (
                    f"<line x1=\"{pad}\" y1=\"{py(float(p95)):.1f}\" "
                    f"x2=\"{width - pad}\" y2=\"{py(float(p95)):.1f}\" "
                    f"stroke=\"#0969da\" stroke-dasharray=\"6,4\"/>"
                    f"<text x=\"{width - pad - 120}\" y=\"{py(float(p95)) - 4:.1f}\" "
                    f"font-size=\"11\" fill=\"#0969da\">p95 {float(p95):.2f} ms</text>"
                )
            timeline = (
                f"<svg viewBox=\"0 0 {width} {height}\" width=\"100%\" "
                f"style=\"background:#fff;border:1px solid #d0d7de;border-radius:8px\">"
                f"<line x1=\"{pad}\" y1=\"{height - pad}\" x2=\"{width - pad}\" "
                f"y2=\"{height - pad}\" stroke=\"#d0d7de\"/>"
                f"<line x1=\"{pad}\" y1=\"{pad}\" x2=\"{pad}\" y2=\"{height - pad}\" stroke=\"#d0d7de\"/>"
                f"<text x=\"{pad}\" y=\"{pad - 8}\" font-size=\"11\" fill=\"#57606a\">"
                f"{max_value:.1f} ms</text>"
                f"<text x=\"{width - pad - 70}\" y=\"{height - pad + 16}\" "
                f"font-size=\"11\" fill=\"#57606a\">{max_offset / 1000.0:.1f} s</text>"
                f"{p95_line}{marker_lines}"
                f"<polyline fill=\"none\" stroke=\"#1f883d\" stroke-width=\"1.5\" points=\"{polyline}\"/>"
                f"{dots}</svg>"
            )
        title = escape(path.stem)
        document = f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>Perf report {title}</title>
<style>
body {{ font-family: -apple-system, Segoe UI, Arial, sans-serif; margin: 24px; color: #1f2328; background: #f6f8fa; }}
h1 {{ font-size: 22px; margin: 0 0 4px; }}
h2 {{ font-size: 16px; margin: 24px 0 8px; }}
.sub {{ color: #57606a; margin-bottom: 16px; }}
.cards {{ display: flex; gap: 12px; flex-wrap: wrap; }}
.card {{ background: #fff; border: 1px solid #d0d7de; border-radius: 8px; padding: 10px 14px; min-width: 120px; }}
.card .label {{ color: #57606a; font-size: 12px; text-transform: uppercase; }}
.card .value {{ font-size: 20px; font-weight: 600; }}
table {{ border-collapse: collapse; width: 100%; background: #fff; border: 1px solid #d0d7de; }}
th, td {{ border-bottom: 1px solid #eaeef2; padding: 6px 8px; text-align: left; font-size: 13px; }}
th {{ background: #f6f8fa; }}
.empty {{ color: #57606a; }}
</style></head><body>
<h1>Perf report {title}</h1>
<div class="sub">saved {escape(str(report.get("saved_utc") or "unknown"))} · source {escape(_relative(path))}</div>
<div class="cards">{card_html}</div>
<h2>Frame timeline</h2>{timeline}
<h2>Frame percentiles</h2>{table(["metric", "ms"], frame_rows)}
<h2>Threads (p95 / max)</h2>{table(["thread", "p95_ms", "max_ms"], thread_rows)}
<h2>Hitches</h2>{table(["frame", "offset_ms", "frame_ms", "game_ms", "render_ms"], hitch_rows)}
<h2>Markers</h2>{table(["name", "offset_ms", "frame"], marker_rows)}
<h2>Memreport top classes</h2>{table(["class", "count", "num_kb"], class_rows)}
<h2>Memreport extra sections</h2>{table(["section", "total_count", "total_mb"], section_rows)}
<h2>Asset memory</h2>{table(["path", "class", "mb", "disk_mb"], asset_rows)}
<h2>Asset directories</h2>{table(["path", "count", "mb"], directory_rows)}
<h2>CSV columns by p95</h2>{table(["column", "p50", "p95", "max"], csv_rows)}
<h2>Log matches</h2>{table(["time", "text"], log_rows)}
</body></html>
"""
        out_path.write_text(document, encoding="utf-8")
        return {
            "name": out_name,
            "file": _relative(out_path),
            "path": str(out_path.resolve()),
            "bytes": len(document.encode("utf-8")),
        }

    @mcp.tool()
    def perf_report_insights(name: str) -> dict[str, Any]:
        """Derive rule-based findings from a saved profiling report.

        name is a report name or .json path under Saved. Findings cover the largest thread
        p95, frame-time spread, worst hitch and its marker phase, unavailable GPU timing,
        top memreport class and RHI memory, top asset memory, world actor scale, and log
        matches when present. Each finding has kind, severity (info or warn), message, and
        supporting data. Rules are heuristics; confirm them with the drill-down tools. A
        missing report returns ReportUnavailable with details.candidates. Does not require
        the editor.
        """
        try:
            path = _resolve_report(name)
            report = _load_report(path)
        except FileNotFoundError as exc:
            return _report_unavailable(name, exc)
        except (ValueError, OSError) as exc:
            return _report_unavailable(name, exc)

        findings: list[dict[str, Any]] = []
        capture = report.get("capture") or {}
        frame = capture.get("frame") or {}
        threads = capture.get("threads") or {}
        thread_p95 = {
            group: (threads.get(group) or {}).get("p95")
            for group in ("game", "render", "rhi")
            if threads.get(group)
        }
        if thread_p95:
            top_group = max(thread_p95, key=lambda group: float(thread_p95[group] or 0.0))
            findings.append(
                {
                    "kind": "thread_bottleneck",
                    "severity": "info",
                    "message": f"{top_group} p95 {float(thread_p95[top_group] or 0):.2f} ms is the largest thread cost",
                    "data": thread_p95,
                }
            )
        p50 = frame.get("p50")
        p99 = frame.get("p99")
        if isinstance(p50, (int, float)) and isinstance(p99, (int, float)) and p50 > 0:
            if p99 / p50 >= 1.5:
                findings.append(
                    {
                        "kind": "frame_variance",
                        "severity": "warn",
                        "message": f"p99 is {p99 / p50:.2f}x p50; frame time is spiky",
                        "data": {"p50": p50, "p99": p99},
                    }
                )

        hitches = capture.get("hitches") or []
        if hitches:
            worst = hitches[0]
            total_frames = int(capture.get("frames") or 0)
            phase_name = None
            boundaries: list[tuple[str, int]] = [("start", 0)]
            for marker in sorted(
                capture.get("markers") or [],
                key=lambda row: int(row.get("frame") or 0),
            ):
                marker_frame = int(marker.get("frame") or 0)
                if marker_frame <= 0 or marker_frame >= total_frames:
                    continue
                if boundaries[-1][1] == marker_frame:
                    boundaries[-1] = (str(marker.get("name") or "marker"), marker_frame)
                else:
                    boundaries.append((str(marker.get("name") or "marker"), marker_frame))
            worst_frame = int(worst.get("frame") or 0)
            for index, (phase, start) in enumerate(boundaries):
                end = boundaries[index + 1][1] if index + 1 < len(boundaries) else total_frames
                if start <= worst_frame < end:
                    phase_name = phase
                    break
            message = (
                f"{capture.get('hitches_total')} hitches; worst "
                f"{float(worst.get('frame_ms') or 0):.1f} ms at "
                f"{float(worst.get('offset_ms') or 0) / 1000.0:.2f}s"
            )
            if phase_name:
                message += f" in phase '{phase_name}'"
            findings.append(
                {
                    "kind": "hitch",
                    "severity": "warn",
                    "message": message,
                    "data": {"worst": worst, "phase": phase_name},
                }
            )

        if capture.get("gpu_available") is False:
            findings.append(
                {
                    "kind": "gpu",
                    "severity": "info",
                    "message": "GPU time was not available in this capture",
                    "data": {"gpu_hint": capture.get("gpu_hint")},
                }
            )

        memreport = ((report.get("memreport") or {}).get("summary") or {})
        class_rows = ((memreport.get("objects") or {}).get("top") or [])
        if class_rows:
            top_class = class_rows[0]
            findings.append(
                {
                    "kind": "memory_class",
                    "severity": "info",
                    "message": (
                        f"{top_class.get('class')} is the top memreport class at "
                        f"{float(top_class.get('num_kb') or 0) / 1024.0:.1f} MB"
                    ),
                    "data": top_class,
                }
            )
        rhi_total = (memreport.get("rhi") or {}).get("total_mb")
        if isinstance(rhi_total, (int, float)) and rhi_total > 0:
            findings.append(
                {
                    "kind": "rhi_memory",
                    "severity": "info",
                    "message": f"RHI resources total {float(rhi_total):.1f} MB",
                    "data": {"total_mb": rhi_total},
                }
            )

        asset_rows = ((report.get("assets") or {}).get("assets") or [])
        if asset_rows:
            top_asset = asset_rows[0]
            findings.append(
                {
                    "kind": "asset_memory",
                    "severity": "info",
                    "message": (
                        f"{top_asset.get('path')} is the top asset at "
                        f"{float(top_asset.get('mb') or 0):.1f} MB"
                    ),
                    "data": top_asset,
                }
            )

        world = report.get("world") or {}
        if world.get("actors_total") is not None:
            findings.append(
                {
                    "kind": "world_scale",
                    "severity": "info",
                    "message": (
                        f"{world.get('actors_total')} actors, "
                        f"{world.get('ticking_actors')} ticking"
                    ),
                    "data": {
                        "actors_total": world.get("actors_total"),
                        "ticking_actors": world.get("ticking_actors"),
                    },
                }
            )

        log_total = (report.get("log") or {}).get("total")
        if isinstance(log_total, int) and log_total > 0:
            findings.append(
                {
                    "kind": "log_matches",
                    "severity": "info",
                    "message": f"{log_total} log matches in the capture window",
                    "data": {"total": log_total},
                }
            )

        warnings = sum(1 for finding in findings if finding["severity"] == "warn")
        return {
            "report": {"name": path.stem, "file": _relative(path)},
            "mode": report.get("mode"),
            "findings": findings,
            "summary": {"findings": len(findings), "warnings": warnings},
        }

    @mcp.tool()
    def perf_reports_prune(
        keep: int = 10,
        prefix: str = "",
        include_html: bool = True,
        dry_run: bool = True,
    ) -> dict[str, Any]:
        """Delete older saved reports while keeping the newest keep for a prefix.

        keep is 1-200 and prefix is an optional report-name prefix. The newest keep reports
        matching the prefix are kept; older ones are candidates. include_html also deletes
        the matching <name>.html next to each removed report. dry_run defaults to true and
        returns would_delete; pass false to delete and get deleted. Only files under
        Saved/Profiling/Reports are touched. Does not require the editor.
        """
        keep_count = max(1, min(int(keep), 200))
        if prefix and not re.fullmatch(r"[A-Za-z0-9._-]{1,80}", prefix):
            return _error(
                "InvalidRequest",
                "prefix may only contain letters, digits, '.', '_' or '-'",
            )
        files = [
            path
            for path in _list_report_files()
            if not prefix or path.stem.startswith(prefix)
        ]
        kept = [path.stem for path in files[:keep_count]]
        targets = files[keep_count:]
        removed: list[str] = []
        would_delete: list[str] = []
        errors: list[dict[str, Any]] = []
        for path in targets:
            entries = [path]
            if include_html:
                html_path = _reports_root() / f"{path.stem}.html"
                if html_path.is_file():
                    entries.append(html_path)
            if dry_run:
                would_delete.extend(_relative(entry) for entry in entries)
                continue
            for entry in entries:
                try:
                    entry.unlink()
                except OSError as exc:
                    errors.append({"file": _relative(entry), "error": str(exc)})
                else:
                    removed.append(_relative(entry))
        return {
            "prefix": prefix,
            "keep": keep_count,
            "total": len(files),
            "kept": kept,
            "dry_run": dry_run,
            "would_delete": would_delete if dry_run else [],
            "deleted": removed,
            "errors": errors,
        }

    @mcp.tool()
    def perf_csv_compare(
        baseline: str,
        current: str,
        columns: Optional[list[str]] = None,
        top: int = 10,
    ) -> dict[str, Any]:
        """Compare two CSV profiler captures directly.

        baseline and current are .csv or .csv.gz paths under Saved. Each column gets p95,
        avg, max, and count deltas, sorted by the absolute p95 delta and limited by top
        (1-50). missing_columns lists columns that appear in only one file. Does not require
        the editor.
        """
        try:
            base_path = _resolve_saved(baseline)
            current_path = _resolve_saved(current)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))
        limit = max(1, min(int(top), 50))
        base = _summarize_capture(base_path, columns, "", 0, 1)
        current = _summarize_capture(current_path, columns, "", 0, 1)
        if "error" in base:
            return base
        if "error" in current:
            return current
        base_stats = base.get("stats") or {}
        current_stats = current.get("stats") or {}
        rows = []
        for name in sorted(set(base_stats) & set(current_stats)):
            rows.append(
                {
                    "column": name,
                    "p95": _delta(base_stats[name].get("p95"), current_stats[name].get("p95")),
                    "avg": _delta(base_stats[name].get("avg"), current_stats[name].get("avg")),
                    "max": _delta(base_stats[name].get("max"), current_stats[name].get("max")),
                    "count": _delta(base_stats[name].get("count"), current_stats[name].get("count")),
                }
            )
        rows.sort(
            key=lambda row: abs(((row.get("p95") or {}).get("delta")) or 0.0),
            reverse=True,
        )
        return {
            "baseline": {"file": _relative(base_path), "rows_scanned": base.get("rows_scanned")},
            "current": {"file": _relative(current_path), "rows_scanned": current.get("rows_scanned")},
            "columns": rows[:limit],
            "columns_total": len(rows),
            "columns_truncated": len(rows) > limit,
            "missing_columns": sorted(set(base_stats) ^ set(current_stats))[:50],
            "missing_columns_total": len(set(base_stats) ^ set(current_stats)),
            "top": limit,
        }

    @mcp.tool()
    def perf_csv_summary(
        file: str,
        columns: Optional[list[str]] = None,
        sort_column: str = "",
        offset: int = 0,
        limit: int = 20,
        frame_from: Optional[int] = None,
        frame_to: Optional[int] = None,
        series_columns: Optional[list[str]] = None,
        series_limit: int = 0,
    ) -> dict[str, Any]:
        """Summarize a CSV profiler capture.

        file: a .csv or .csv.gz under Saved. columns defaults to the frame columns present
        (FrameTime, GameThreadTime, RenderThreadTime, GPUFrameTime, RHIThreadTime) or the
        first 8 series. stats carries count, min, avg, p50, p95, p99, max, and bad_cells per
        column. top pages the largest rows by sort_column, which defaults to the first
        selected column; rows have frame (row index) and values.
        frame_from/frame_to limit stats and ranking to an inclusive 0-based frame range;
        rows_scanned still counts every data row and rows_in_range counts the filtered ones.
        series_columns plus series_limit (1-1000) also returns the per-frame `series` rows in
        the range; omitted series_columns fall back to `columns`. Scans stop at 200k rows or
        20 s and report stopped_reason. Does not require the editor.
        """
        try:
            path = _resolve_saved(file)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))
        page_offset = max(0, int(offset))
        if page_offset >= _MAX_TOP_ROWS:
            return _error("InvalidRequest", f"offset exceeds the {_MAX_TOP_ROWS}-row cap")
        return _summarize_capture(
            path,
            columns,
            sort_column,
            page_offset,
            max(1, min(int(limit), _MAX_TOP_ROWS - page_offset)),
            None if frame_from is None else max(0, int(frame_from)),
            None if frame_to is None else max(0, int(frame_to)),
            series_columns,
            max(0, int(series_limit)),
        )

    @mcp.tool()
    def perf_csv_phases(
        csv_file: str,
        frame_offset: int = 0,
        max_phases: int = 20,
        columns: Optional[list[str]] = None,
        top_columns: int = 5,
        max_seconds: float = 30.0,
        stop: bool = False,
    ) -> dict[str, Any]:
        """Summarize CSV profiler columns per marker phase of the last capture.

        Requires a stopped capture; pass stop=true to finish a running one first, otherwise
        CaptureRunning is returned and it keeps running. It splits the sampler samples at
        perf_marker frames, then maps each phase to the CSV rows [start + frame_offset,
        end - 1 + frame_offset]. frame_offset (-1000 to 1000) compensates for CSV and sampler
        frame counters that differ. Each phase has name, start_frame, end_frame, csv_from,
        csv_to, rows_in_range, and the top_columns (1-20) by p95 with p50/p95/max/avg/count.
        columns defaults to the CSV frame columns. max_phases is 1-50 and max_seconds
        (0.1-120) bounds the total scan. phases_total counts every phase before the cap,
        phases_dropped counts phases skipped by max_phases or the time budget, and
        capture_was_running/capture_stopped describe an explicit stop.
        """
        stop = _capture_summary_source(client, stop)
        if "error" in stop:
            return stop
        total_frames = int(stop.get("frames", 0) or 0)
        markers = stop.get("markers") or []
        if total_frames <= 0:
            return {
                "mode": stop.get("mode"),
                "frames": 0,
                "capture_was_running": stop.get("capture_was_running"),
                "capture_stopped": stop.get("capture_stopped"),
                "phases": [],
                "note": "No framed samples are available.",
            }
        limit = max(1, min(int(max_phases), 50))
        per_phase = max(1, min(int(top_columns), 20))
        shift = max(-1000, min(int(frame_offset), 1000))
        max_seconds = max(0.1, min(float(max_seconds), 120.0))

        bounds: list[tuple[str, int]] = [("start", 0)]
        for marker in sorted(markers, key=lambda row: int(row.get("frame", 0) or 0)):
            frame = int(marker.get("frame", 0) or 0)
            if frame <= 0 or frame >= total_frames:
                continue
            name = str(marker.get("name") or "marker")
            if bounds[-1][1] == frame:
                bounds[-1] = (name, frame)
                continue
            bounds.append((name, frame))
        phases_total = len(bounds)
        truncated = phases_total > limit
        if truncated:
            bounds = bounds[:limit]

        try:
            path = _resolve_saved(csv_file)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))

        started = time.monotonic()
        phases: list[dict[str, Any]] = []
        stopped_reason = ""
        for index, (name, start_frame) in enumerate(bounds):
            if time.monotonic() - started > max_seconds:
                stopped_reason = "time"
                break
            end_frame = bounds[index + 1][1] if index + 1 < len(bounds) else total_frames
            if end_frame <= start_frame:
                continue
            csv_from = max(0, start_frame + shift)
            csv_to = max(csv_from, end_frame - 1 + shift)
            summary = _summarize_capture(
                path, columns, "", 0, 1, frame_from=csv_from, frame_to=csv_to
            )
            if "error" in summary:
                phases.append(
                    {
                        "name": name,
                        "start_frame": start_frame,
                        "end_frame": end_frame,
                        "csv_from": csv_from,
                        "csv_to": csv_to,
                        "error": summary.get("error"),
                    }
                )
                continue
            rows = []
            for column, column_stats in (summary.get("stats") or {}).items():
                rows.append(
                    {
                        "column": column,
                        "p50": column_stats.get("p50"),
                        "p95": column_stats.get("p95"),
                        "max": column_stats.get("max"),
                        "avg": column_stats.get("avg"),
                        "count": column_stats.get("count"),
                    }
                )
            rows.sort(key=lambda row: (row["p95"] is None, -(row["p95"] or 0.0)))
            phases.append(
                {
                    "name": name,
                    "start_frame": start_frame,
                    "end_frame": end_frame,
                    "csv_from": csv_from,
                    "csv_to": csv_to,
                    "rows_in_range": summary.get("rows_in_range"),
                    "columns": rows[:per_phase],
                }
            )
        return {
            "mode": stop.get("mode"),
            "frames": total_frames,
            "markers_total": len(markers),
            "csv_file": _relative(path),
            "frame_offset": shift,
            "capture_was_running": stop.get("capture_was_running"),
            "capture_stopped": stop.get("capture_stopped"),
            "truncated": truncated,
            "phases_total": phases_total,
            "phases_dropped": max(0, phases_total - len(phases)),
            "phases": phases,
            "stopped_reason": stopped_reason,
            "elapsed_ms": round((time.monotonic() - started) * 1000.0),
        }
