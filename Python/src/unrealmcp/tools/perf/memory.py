"""Memreport capture/summary/compare and asset/level memory scans."""

from __future__ import annotations

import time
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

from unrealmcp.tools.perf._support import (
    _MAX_TOP_ROWS,
    _capture_memreport,
    _delta,
    _parse_memreport,
    _resolve_saved,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def perf_memory_watch(duration_seconds: int = 10, interval_ms: int = 250) -> dict[str, Any]:
        """Sample process memory and UObject count over time.

        duration_seconds is 1-300 and interval_ms is 50-5000. Each sample is one
        perf_snapshot round-trip, so very short intervals add measurable overhead; at most
        1000 samples are kept. summary reports start, end, min, max, delta, and
        slope_per_second for used physical/virtual memory, available physical memory, and
        the UObject count, plus *_mb variants for memory. series has the raw samples with
        t_ms. truncated means the sample cap stopped the watch early.
        """
        duration = max(1, min(int(duration_seconds), 300))
        interval = max(50, min(int(interval_ms), 5000)) / 1000.0
        max_samples = max(1, min(int(duration / interval) + 1, 1000))
        started = time.monotonic()
        samples: list[dict[str, Any]] = []
        while len(samples) < max_samples:
            elapsed = time.monotonic() - started
            if elapsed >= duration:
                break
            snapshot = _unwrap(client.call(messages.PERF_SNAPSHOT, timeout=30.0))
            if "error" in snapshot:
                if not samples:
                    return snapshot
                break
            memory = snapshot.get("memory") or {}
            samples.append(
                {
                    "t_ms": round((time.monotonic() - started) * 1000),
                    "mode": snapshot.get("mode"),
                    "used_physical_bytes": memory.get("used_physical_bytes"),
                    "used_virtual_bytes": memory.get("used_virtual_bytes"),
                    "available_physical_bytes": memory.get("available_physical_bytes"),
                    "uobject_count": snapshot.get("uobject_count"),
                }
            )
            remaining = duration - (time.monotonic() - started)
            if remaining <= 0:
                break
            time.sleep(min(interval, remaining))
        if not samples:
            return _error("NoSamples", "No snapshot samples were collected")

        def summarize(key: str, scale: float = 1.0) -> Optional[dict[str, Any]]:
            values = [
                float(row[key]) / scale
                for row in samples
                if isinstance(row.get(key), (int, float))
            ]
            if not values:
                return None
            seconds = max(
                1e-6,
                (samples[-1]["t_ms"] - samples[0]["t_ms"]) / 1000.0,
            )
            delta = values[-1] - values[0]
            return {
                "start": round(values[0], 3),
                "end": round(values[-1], 3),
                "min": round(min(values), 3),
                "max": round(max(values), 3),
                "delta": round(delta, 3),
                "slope_per_second": round(delta / seconds, 3),
            }

        summary: dict[str, Any] = {}
        for key in (
            "used_physical_bytes",
            "used_virtual_bytes",
            "available_physical_bytes",
            "uobject_count",
        ):
            entry = summarize(key)
            if entry is not None:
                summary[key] = entry
        for key in ("used_physical_bytes", "used_virtual_bytes", "available_physical_bytes"):
            entry = summarize(key, 1024.0 * 1024.0)
            if entry is not None:
                summary[key.replace("_bytes", "_mb")] = entry
        return {
            "duration_seconds": duration,
            "interval_ms": int(interval * 1000),
            "samples": len(samples),
            "truncated": len(samples) >= max_samples and (
                time.monotonic() - started
            ) < duration,
            "summary": summary,
            "series": samples,
        }

    @mcp.tool()
    def perf_memreport_capture(full: bool = True) -> dict[str, Any]:
        """Write a memreport and return the new file.

        Runs memreport -full (or the plain command when full is false) through the editor
        console, then waits up to 15 seconds for the .memreport file under
        Saved/Profiling/MemReports. The editor picks the target world: the PIE world while
        PIE runs, otherwise the editor world. Returns file, relative, bytes, full, target, and
        waited_ms. MemReportNotFound means the command ran but no file appeared.
        """
        return _capture_memreport(client, full)

    @mcp.tool()
    def perf_memreport_summary(
        file: str,
        sort: str = "num_kb",
        class_filter: str = "",
        offset: int = 0,
        limit: int = 20,
    ) -> dict[str, Any]:
        """Summarize a .memreport file.

        file is a .memreport under Saved. process has process and system memory in MB.
        memory_stats holds the Memory Stats name/value lines; texture_groups lists the
        largest TEXTUREGROUP entries with bytes and MB. objects has the total line
        (total_count, total_mb, max_mb, res_mb, res_ded_vid_mb, ...), class_count, and the
        top classes by sort (num_kb, count, or res_exc_kb) with class_filter as a
        case-insensitive substring. rhi lists the RHI resource memory rows and total_mb.
        levels lists loaded level packages and per-level actor totals. object_sections
        summarizes up to 10 extra Objects tables that follow section headers (for example
        ParticleSystems or Listing all sounds) with their total and top 5 classes. Scans
        stop at 2,000,000 lines or 20 seconds. Does not require the editor.
        """
        try:
            path = _resolve_saved(file)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))
        page_offset = max(0, int(offset))
        if page_offset >= _MAX_TOP_ROWS:
            return _error("InvalidRequest", f"offset exceeds the {_MAX_TOP_ROWS}-row cap")
        return _parse_memreport(
            path,
            sort,
            class_filter,
            page_offset,
            max(1, min(int(limit), _MAX_TOP_ROWS - page_offset)),
        )

    @mcp.tool()
    def perf_memreport_compare(baseline: str, current: str, top: int = 10) -> dict[str, Any]:
        """Compare two .memreport files directly.

        baseline and current are .memreport paths under Saved. The result has metrics for
        process memory, object totals, RHI memory, and texture-group memory; classes
        compares classes present in both saved top rows; object_sections compares extra
        section totals. top (1-50) limits classes and sections. Does not require the editor.
        """
        try:
            base_path = _resolve_saved(baseline)
            current_path = _resolve_saved(current)
        except (ValueError, FileNotFoundError) as exc:
            return _error("FileUnavailable", str(exc))
        limit = max(1, min(int(top), 50))
        base = _parse_memreport(base_path, "num_kb", "", 0, limit)
        current = _parse_memreport(current_path, "num_kb", "", 0, limit)
        if "error" in base:
            return base
        if "error" in current:
            return current

        metrics: dict[str, Any] = {}

        def compare_group(label: str, base_group: Any, current_group: Any, names: tuple[str, ...]) -> None:
            for name in names:
                entry = _delta((base_group or {}).get(name), (current_group or {}).get(name))
                if entry is not None:
                    metrics[f"{label}.{name}"] = entry

        compare_group(
            "process",
            base.get("process"),
            current.get("process"),
            (
                "physical_used_mb",
                "physical_peak_mb",
                "virtual_used_mb",
                "virtual_peak_mb",
                "system_used_mb",
                "system_free_mb",
            ),
        )
        compare_group(
            "objects",
            base.get("objects"),
            current.get("objects"),
            (
                "total_count",
                "total_mb",
                "max_mb",
                "res_mb",
                "res_ded_sys_mb",
                "res_ded_vid_mb",
                "res_unknown_mb",
            ),
        )
        for name in ("rhi_total_mb", "texture_groups_total_mb"):
            base_value = (
                (base.get("rhi") or {}).get("total_mb")
                if name == "rhi_total_mb"
                else base.get(name)
            )
            current_value = (
                (current.get("rhi") or {}).get("total_mb")
                if name == "rhi_total_mb"
                else current.get(name)
            )
            entry = _delta(base_value, current_value)
            if entry is not None:
                metrics[name] = entry

        def class_map(report: dict[str, Any]) -> dict[str, float]:
            rows = (report.get("objects") or {}).get("top") or []
            return {
                row["class"]: float(row.get("num_kb", 0.0))
                for row in rows
                if isinstance(row, dict) and row.get("class")
            }

        base_classes = class_map(base)
        current_classes = class_map(current)
        classes = []
        for name in sorted(set(base_classes) & set(current_classes)):
            entry = _delta(base_classes[name], current_classes[name])
            if entry is not None:
                classes.append({"class": name, **entry})
        classes.sort(key=lambda row: abs(row["delta"]), reverse=True)

        def section_map(report: dict[str, Any]) -> dict[str, dict[str, Any]]:
            return {
                section["section"]: section
                for section in report.get("object_sections") or []
                if isinstance(section, dict) and section.get("section")
            }

        base_sections = section_map(base)
        current_sections = section_map(current)
        sections = []
        for name in sorted(set(base_sections) & set(current_sections)):
            count = _delta(
                base_sections[name].get("total_count"),
                current_sections[name].get("total_count"),
            )
            megabytes = _delta(
                base_sections[name].get("total_mb"),
                current_sections[name].get("total_mb"),
            )
            if count is not None or megabytes is not None:
                sections.append(
                    {"section": name, "total_count": count, "total_mb": megabytes}
                )

        return {
            "baseline": {"file": _relative(base_path)},
            "current": {"file": _relative(current_path)},
            "metrics": metrics,
            "classes": classes[:limit],
            "classes_total": len(classes),
            "classes_truncated": len(classes) > limit,
            "classes_note": "Only classes present in both saved top rows are compared.",
            "object_sections": sections[:limit],
            "object_sections_total": len(sections),
            "object_sections_truncated": len(sections) > limit,
            "top": limit,
        }

    @mcp.tool()
    def perf_world_stats(
        class_filter: str = "",
        level_filter: str = "",
        include_components: bool = False,
        offset: int = 0,
        limit: int = 50,
        level_offset: int = 0,
        level_limit: int = 0,
        max_actors: int = 200000,
        max_seconds: float = 10.0,
        refresh: bool = False,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Summarize the open world by actor class, level, and tick activity.

        class_filter and level_filter are case-insensitive substrings on the class name and
        level package. include_components also counts components and components with ticking
        enabled, which costs more. The result has world, actors_total, actors_matched,
        ticking_actors, loaded_levels/levels_total, level_stats with per-level actors and
        ticking, and classes paged by offset/limit (1-200, default 50); component fields appear only
        with include_components. level_stats is paged by level_offset/level_limit (0 = all,
        max 500) and reports level_stats_offset, level_stats_limit, level_stats_count, and
        level_stats_truncated. loaded_levels_truncated is true past 200 levels. max_actors
        (default 200000) and max_seconds (default 10) bound the scan and set stopped_reason
        to actors or time. Repeating the same parameters within 5 seconds reuses the actor
        snapshot: snapshot_cached is true and snapshot_age_ms reports its age. refresh=true
        bypasses the snapshot and rescans. Reads the PIE world when PIE is running.
        """
        params: dict[str, Any] = {
            "class_filter": class_filter,
            "level_filter": level_filter,
            "include_components": include_components,
            "offset": offset,
            "limit": limit,
            "level_offset": level_offset,
            "level_limit": level_limit,
            "max_actors": max_actors,
            "max_seconds": max_seconds,
            "refresh": refresh,
        }
        result = _unwrap(client.call(messages.PERF_WORLD_STATS, params, timeout=60.0))
        for key in ("classes", "level_stats"):
            field_error = _apply_row_fields(result, key, fields)
            if field_error is not None:
                return field_error
        return result

    @mcp.tool()
    def perf_asset_memory(
        class_filter: str = "",
        offset: int = 0,
        limit: int = 20,
        top_n: int = 20,
        max_assets: int = 50000,
        max_seconds: float = 15.0,
        refresh: bool = False,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Rank loaded assets by exclusive resource memory.

        class_filter is a case-insensitive substring on the asset class. Each scan calls
        GetResourceSizeEx in Exclusive mode, so it can take seconds on a large project.
        max_assets (default 50000) and max_seconds (default 15) bound the scan and set
        stopped_reason to assets or time. refresh=true bypasses the 5-second snapshot cache. The result has assets_scanned, assets_matched,
        assets_with_size, total_bytes/total_mb, total_disk_bytes/total_disk_mb, classes and
        directories (top top_n by bytes, default 20, max 100; directories group by the first
        content folder such as /Game/UI). assets are sorted largest first and paged by
        offset/limit (1-200, default 20), each with path, class, bytes, mb, disk_bytes, and disk_mb from
        the Asset Registry package data; DiskSize is 0 when the registry has no package size.
        Assets that report zero memory bytes are counted but omitted from the page.
        """
        params: dict[str, Any] = {
            "class_filter": class_filter,
            "offset": offset,
            "limit": limit,
            "top_n": top_n,
            "max_assets": max_assets,
            "max_seconds": max_seconds,
        }
        if refresh:
            params["refresh"] = True
        result = _unwrap(client.call(messages.PERF_ASSET_MEMORY, params, timeout=120.0))
        for key in ("assets", "classes", "directories"):
            field_error = _apply_row_fields(result, key, fields)
            if field_error is not None:
                return field_error
        return result

    @mcp.tool()
    def perf_level_memory(
        max_depth: int = 1,
        max_dependencies: int = 5000,
        max_seconds: float = 10.0,
        max_objects: int = 200000,
        max_scan_seconds: float = 3.0,
    ) -> dict[str, Any]:
        """Estimate per-level asset memory from Asset Registry dependencies.

        For every loaded level package, walks its package dependencies up to max_depth
        (1-3), intersects them with loaded assets, and sums their exclusive resource memory.
        max_objects (1-2000000) caps the global object scan; max_scan_seconds (0.1-60,
        default 3, clamped to max_seconds) bounds the dependency walk and max_seconds
        (0.1-60) bounds the whole call. Only packages reachable from the loaded levels are
        sized; sized_packages and scan_scope report that. scanned_objects,
        scan_truncated, stopped_reason (objects, time, or empty), elapsed_ms, and total_exact
        describe the scan. total_exact is false when any budget stopped the scan early.
        The result has levels with package, assets, dependencies, bytes, and mb, plus
        total_bytes/total_mb. Assets shared by several levels are counted in each of them.
        """
        params: dict[str, Any] = {
            "max_depth": max_depth,
            "max_dependencies": max_dependencies,
            "max_seconds": max_seconds,
            "max_objects": max_objects,
            "max_scan_seconds": max_scan_seconds,
        }
        return _unwrap(client.call(messages.PERF_LEVEL_MEMORY, params, timeout=120.0))
