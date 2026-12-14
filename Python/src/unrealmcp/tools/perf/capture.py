"""Frame, CSV, and stat captures plus hitch drill-down."""

from __future__ import annotations

import csv
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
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
    _capture_summary_source,
    _resolve_saved,
    _run_capture,
    _summarize_capture,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def perf_snapshot() -> dict[str, Any]:
        """Read current frame, thread, memory, and object counters from the editor.

        mode is editor, play, or simulate. timing carries fps, avg_ms, frame_ms, and the
        game/render/rhi thread times; thread_times_available is false when no viewport is
        rendering. memory values are bytes. captures summarizes the running capture kinds.
        When PIE is not running, mode is editor and hint explains that timing is idle-frame data.
        """
        return _unwrap(client.call(messages.PERF_SNAPSHOT, timeout=30.0))

    @mcp.tool()
    def perf_capture_start(
        warmup_seconds: int = 2,
        duration_seconds: int = 10,
        hitch_threshold_ms: int = 50,
        max_hitches: int = 20,
        max_frames: int = 60000,
        include_gpu: bool = False,
    ) -> dict[str, Any]:
        """Start sampling frame and thread times on the game thread.

        warmup_seconds: 0-60 samples discarded before counting (default 2).
        duration_seconds: 1-300 capture window (default 10); the capture stops itself.
        hitch_threshold_ms: 1-10000, a frame at or above this is a hitch (default 50).
        max_hitches: 1-200 worst frames returned by perf_capture_stop (default 20).
        max_frames: 1-200000 stored samples (default 60000).
        include_gpu: also sample GPU frame time. The tool enables the unit stat group if it
        is off and restores it when the capture stops. This changes the editor stat display
        for the duration of the capture; gpu_available reports whether GPU samples arrived.
        CaptureAlreadyRunning means a capture is already active. Sampling runs in the
        editor process, so PIE must be running for representative numbers.
        """
        params: dict[str, Any] = {
            "warmup_seconds": warmup_seconds,
            "duration_seconds": duration_seconds,
            "hitch_threshold_ms": hitch_threshold_ms,
            "max_hitches": max_hitches,
            "max_frames": max_frames,
            "include_gpu": include_gpu,
        }
        return _unwrap(client.call(messages.PERF_CAPTURE_START, params, timeout=30.0))

    @mcp.tool()
    def perf_capture_status() -> dict[str, Any]:
        """Report sample, CSV, and stat-file capture state.

        sample has running, finished, elapsed_seconds, frames, hitches_total, and
        stopped_reason. csv has capturing, writing, and file; writing stays true until the
        CSV file has been finalized. stat_file has recording and file.
        """
        return _unwrap(client.call(messages.PERF_CAPTURE_STATUS, timeout=30.0))

    @mcp.tool()
    def perf_capture_stop() -> dict[str, Any]:
        """Stop the capture and return frame, thread, and hitch statistics.

        frame and threads carry min, avg, p50, p95, p99, and max in milliseconds. threads is
        omitted when thread counters were unavailable. hitches lists the worst frames up to
        max_hitches with offset_ms from the capture start. fps_avg, window with UTC and local
        timestamps, and stopped_reason are included. Calling it after the capture stopped
        returns the same result; CaptureNotRunning means nothing was started.
        """
        return _unwrap(client.call(messages.PERF_CAPTURE_STOP, timeout=90.0))

    @mcp.tool()
    def perf_capture_series(
        offset: int = 0,
        limit: int = 200,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Read stored frame samples from the last capture, one page at a time.

        offset is a 0-based sample index and limit is 1-5000 (default 200). fields is an
        optional projection of frame, offset_ms, frame_ms, game_ms, render_ms, rhi_ms, and
        gpu_ms (present when the capture used include_gpu); omit it or pass ["*"] for all.
        Samples are in capture order and offset_ms is
        measured from the start of the recorded window. total, offset, limit, count, and
        truncated describe the page; threshold_ms is the capture hitch threshold and window
        is present after the capture stops. CaptureNotRunning means no capture was started.
        """
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.PERF_CAPTURE_SERIES, params, timeout=30.0))

    @mcp.tool()
    def perf_capture_phases(max_phases: int = 20, stop: bool = False) -> dict[str, Any]:
        """Summarize the last capture by marker phase.

        Requires a stopped capture. If one is still running, pass stop=true to finish it first;
        otherwise CaptureRunning is returned and the capture keeps running. It then splits the
        samples at the perf_marker frames. The first phase is named start; each marker starts the
        next phase. Each phase has name, start_frame, end_frame, frames, duration_ms, fps_avg,
        hitches, frame percentiles, and game/render/rhi p95 when thread counters were
        available. max_phases is 1-50 and truncated reports more phases than the cap.
        CaptureNotRunning means no capture was started.
        """
        return _unwrap(
            client.call(
                messages.PERF_CAPTURE_PHASES,
                {"max_phases": max_phases, "stop": stop},
                timeout=60.0,
            )
        )

    @mcp.tool()
    def perf_hitch_context(
        max_hitches: int = 5,
        radius_frames: int = 5,
        fields: Optional[list[str]] = None,
        stop: bool = False,
    ) -> dict[str, Any]:
        """Return frame windows around the worst hitches of the last capture.

        Requires a stopped capture. If one is still running, pass stop=true to finish it
        first; otherwise CaptureRunning is returned and the capture keeps running. It takes
        the top max_hitches (1-10) frames at or above the capture threshold and reads
        radius_frames (1-60) samples on each side from perf_capture_series. Each window keeps
        the hitch frame, frame_ms, offset_ms, and thread times, plus its samples. fields
        projects the samples. windows_total counts the windows and errors lists windows that
        could not be read. capture_was_running and capture_stopped report whether stop=true
        ended an active capture.
        """
        stop = _capture_summary_source(client, stop)
        if "error" in stop:
            return stop
        limit = max(1, min(int(max_hitches), 10))
        radius = max(1, min(int(radius_frames), 60))
        total_frames = int(stop.get("frames", 0) or 0)
        hitches = (stop.get("hitches") or [])[:limit]

        windows: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        for hitch in hitches:
            frame = int(hitch.get("frame", 0) or 0)
            start = max(0, frame - radius)
            end = min(total_frames, frame + radius + 1)
            params: dict[str, Any] = {"offset": start, "limit": max(1, end - start)}
            if fields is not None:
                params["fields"] = fields
            series = _unwrap(client.call(messages.PERF_CAPTURE_SERIES, params, timeout=30.0))
            if "error" in series:
                errors.append({"frame": frame, "error": series.get("error")})
                continue
            windows.append(
                {
                    "frame": frame,
                    "frame_ms": hitch.get("frame_ms"),
                    "offset_ms": hitch.get("offset_ms"),
                    "game_ms": hitch.get("game_ms"),
                    "render_ms": hitch.get("render_ms"),
                    "rhi_ms": hitch.get("rhi_ms"),
                    "count": series.get("count"),
                    "samples": series.get("samples"),
                }
            )
        return {
            "mode": stop.get("mode"),
            "pie_running": stop.get("pie_running"),
            "frames": total_frames,
            "hitches_total": stop.get("hitches_total"),
            "windows_total": len(windows),
            "radius_frames": radius,
            "capture_was_running": stop.get("capture_was_running"),
            "capture_stopped": stop.get("capture_stopped"),
            "windows": windows,
            "errors": errors,
        }

    @mcp.tool()
    def perf_hitch_columns(
        csv_file: str,
        frame_offset: int = 0,
        align_radius: int = 8,
        max_hitches: int = 5,
        columns: Optional[list[str]] = None,
        columns_per_hitch: int = 5,
        stop: bool = False,
    ) -> dict[str, Any]:
        """Correlate the worst hitches with the columns of a CSV profiler capture.

        Requires a stopped capture; pass stop=true to finish a running one first, otherwise
        CaptureRunning is returned and it keeps running. Takes the top max_hitches (1-10) frames. The CSV
        frame counters can differ from the sampler by a few frames, so with align_radius
        (0-20, default 8) the tool searches that many frames around each mapped row and
        picks the row whose FrameTime is closest to the hitch frame_ms; frame_offset
        (-1000 to 1000) shifts the search center first. Each column value is compared with
        its whole-file p50 and p95; columns are ranked by value/p50 and the top
        columns_per_hitch (1-20) are returned with value, p50, p95, ratio_p50, ratio_p95,
        delta_p50, and delta_p95. columns defaults to the frame columns present in the file.
        missing frames are listed in missing_csv_frames and skipped rows carry missing: true.
        """
        stop = _capture_summary_source(client, stop)
        if "error" in stop:
            return stop
        limit = max(1, min(int(max_hitches), 10))
        per_hitch = max(1, min(int(columns_per_hitch), 20))
        frame_shift = max(-1000, min(int(frame_offset), 1000))
        radius = max(0, min(int(align_radius), 20))
        try:
            path = _resolve_saved(csv_file)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))

        hitches = (stop.get("hitches") or [])[:limit]
        if not hitches:
            return {
                "mode": stop.get("mode"),
                "frames": stop.get("frames"),
                "hitches_total": stop.get("hitches_total", 0),
                "capture_was_running": stop.get("capture_was_running"),
                "capture_stopped": stop.get("capture_stopped"),
                "hitches": [],
                "note": "No hitches at the capture threshold.",
            }

        base_frames = [
            max(0, int(hitch.get("frame", 0) or 0) + frame_shift)
            for hitch in hitches
        ]
        probes = sorted(
            {
                max(0, frame + delta)
                for frame in base_frames
                for delta in range(-radius, radius + 1)
            }
        )
        summary = _summarize_capture(path, columns, "", 0, 1, probe_frames=probes)
        if "error" in summary:
            return summary
        stats = summary.get("stats") or {}
        probe_by_frame = {int(row["frame"]): row for row in summary.get("probe") or []}

        rows: list[dict[str, Any]] = []
        missing_frames: list[int] = []
        for hitch, base_frame in zip(hitches, base_frames):
            chosen_frame = base_frame
            probe_row = probe_by_frame.get(base_frame)
            if radius > 0 and hitch.get("frame_ms") is not None:
                best: Optional[tuple[float, int, dict[str, Any]]] = None
                for delta in range(-radius, radius + 1):
                    candidate_frame = max(0, base_frame + delta)
                    candidate = probe_by_frame.get(candidate_frame)
                    if candidate is None:
                        continue
                    try:
                        frame_value = float((candidate.get("values") or {}).get("FrameTime"))
                    except (TypeError, ValueError):
                        continue
                    difference = abs(frame_value - float(hitch["frame_ms"]))
                    if best is None or difference < best[0]:
                        best = (difference, candidate_frame, candidate)
                if best is not None:
                    chosen_frame, probe_row = best[1], best[2]
            entry: dict[str, Any] = {
                "frame": hitch.get("frame"),
                "csv_frame": chosen_frame,
                "align_delta": chosen_frame - base_frame,
                "frame_ms": hitch.get("frame_ms"),
                "game_ms": hitch.get("game_ms"),
                "render_ms": hitch.get("render_ms"),
                "offset_ms": hitch.get("offset_ms"),
            }
            if probe_row is None:
                entry["missing"] = True
                missing_frames.append(base_frame)
                rows.append(entry)
                continue
            ranked: list[dict[str, Any]] = []
            for name, value in (probe_row.get("values") or {}).items():
                try:
                    numeric = float(value)
                except (TypeError, ValueError):
                    continue
                column_stats = stats.get(name) or {}
                p50 = column_stats.get("p50")
                p95 = column_stats.get("p95")
                ratio_p50 = (numeric / p50) if p50 else None
                ratio_p95 = (numeric / p95) if p95 else None
                ranked.append(
                    {
                        "column": name,
                        "value": numeric,
                        "p50": p50,
                        "p95": p95,
                        "ratio_p50": round(ratio_p50, 2) if ratio_p50 is not None else None,
                        "ratio_p95": round(ratio_p95, 2) if ratio_p95 is not None else None,
                        "delta_p50": round(numeric - p50, 3) if p50 is not None else None,
                        "delta_p95": round(numeric - p95, 3) if p95 is not None else None,
                    }
                )
            ranked.sort(
                key=lambda item: (
                    item["ratio_p50"] is None,
                    -(item["ratio_p50"] or 0.0),
                )
            )
            entry["columns"] = ranked[:per_hitch]
            if entry["columns"]:
                entry["top_column"] = entry["columns"][0]["column"]
            rows.append(entry)

        return {
            "mode": stop.get("mode"),
            "frames": stop.get("frames"),
            "hitches_total": stop.get("hitches_total"),
            "csv_file": summary.get("file"),
            "frame_offset": frame_shift,
            "align_radius": radius,
            "capture_was_running": stop.get("capture_was_running"),
            "capture_stopped": stop.get("capture_stopped"),
            "columns": summary.get("columns"),
            "missing_csv_frames": missing_frames,
            "hitches": rows,
        }

    @mcp.tool()
    def perf_capture(
        duration_seconds: int = 10,
        warmup_seconds: int = 2,
        hitch_threshold_ms: int = 50,
        max_hitches: int = 20,
        csv: bool = False,
        include_gpu: bool = False,
    ) -> dict[str, Any]:
        """Capture frame statistics for a number of seconds and return the report.

        Starts a capture, waits for it to finish, and stops it. duration_seconds is 1-300
        and warmup_seconds is 0-60. When csv is true the same window is also recorded with
        the CSV profiler and csv_file names the written file. include_gpu also samples GPU
        time by toggling the unit stat group for the capture window. The call blocks for
        about warmup_seconds + duration_seconds. Requires the editor; PIE should be running.
        """
        params: dict[str, Any] = {
            "warmup_seconds": warmup_seconds,
            "duration_seconds": duration_seconds,
            "hitch_threshold_ms": hitch_threshold_ms,
            "max_hitches": max_hitches,
            "max_frames": 60000,
            "include_gpu": include_gpu,
        }
        return _run_capture(client, params, csv)

    @mcp.tool()
    def perf_csv_start(file: str = "") -> dict[str, Any]:
        """Start a CSV profiler capture.

        file: optional file name without directories; the capture is written under
        Saved/Profiling/CSV. A missing .csv extension is added. An empty name lets the editor
        generate Profile(<timestamp>).csv. CaptureAlreadyRunning means a foreign capture is
        already running. CsvProfilerUnavailable means this build has no CSV profiler.
        capturing means the start command was accepted; start_pending is true until the
        profiler processes it on a later frame, so poll perf_capture_status before assuming
        the capture is live.
        """
        params: dict[str, Any] = {}
        if file:
            params["file"] = file
        return _unwrap(client.call(messages.PERF_CSV_START, params, timeout=30.0))

    @mcp.tool()
    def perf_csv_stop() -> dict[str, Any]:
        """Stop the CSV capture started by perf_csv_start.

        writing is true until the file has been finalized; poll perf_capture_status for
        csv.file. CaptureNotRunning means no CSV capture is active.
        """
        return _unwrap(client.call(messages.PERF_CSV_STOP, timeout=60.0))

    @mcp.tool()
    def perf_marker(name: str) -> dict[str, Any]:
        """Write a named marker into the stats stream and the active CSV metadata.

        name is 1-64 letters, digits, or underscores. The marker is emitted with
        stat namedmarker, so it appears in .ue4stats captures. When a CSV capture is active,
        the same name is also stored as CSV metadata; CSV metadata is file-level, not a
        timeline event. Returns name, command, mode, pie_running, handled, csv_metadata, and
        a hint. CommandNotFound means the stats command was not handled.
        """
        return _unwrap(client.call(messages.PERF_MARKER, {"name": name}, timeout=30.0))
