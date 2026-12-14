from __future__ import annotations

import time
from pathlib import Path
from typing import Any, Iterable, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.paths import project_dir
from unrealmcp.tools._common import error_response as _error

_MAX_FILE_BYTES = 2 * 1024 * 1024
_DEFAULT_GLOBS = (
    "Config/**/*.ini",
    "Source/**/*.h",
    "Source/**/*.cpp",
    "Source/**/*.cs",
    "Content/**/*.json",
    "Content/**/*.csv",
)


def _repo_root() -> Path:
    return project_dir()


def _iter_files(root: Path, patterns: Iterable[str]):
    for pattern in patterns:
        if Path(pattern).is_absolute():
            continue
        for path in root.glob(pattern):
            if not path.is_file():
                continue
            try:
                resolved = path.resolve()
                resolved.relative_to(root)
            except (OSError, ValueError):
                continue
            yield resolved


def _scan_text(
    path: Path, needle: str, case_sensitive: bool, deadline: float
) -> tuple[list[dict[str, Any]], bool]:
    text = path.read_text(encoding="utf-8", errors="replace")
    matches: list[dict[str, Any]] = []
    for index, line in enumerate(text.splitlines(), 1):
        if index % 512 == 0 and time.monotonic() > deadline:
            return matches, True
        haystack = line if case_sensitive else line.lower()
        if needle in haystack:
            matches.append({"line": index, "text": line.strip()[:500]})
    return matches, False


def _scan_xlsx(
    path: Path, needle: str, case_sensitive: bool, deadline: float
) -> tuple[list[dict[str, Any]], bool]:
    try:
        import openpyxl
    except ImportError as exc:
        raise RuntimeError(f"openpyxl is unavailable: {exc}") from exc

    workbook = openpyxl.load_workbook(path, read_only=True, data_only=True)
    matches: list[dict[str, Any]] = []
    timed_out = False
    scanned_rows = 0
    try:
        for sheet in workbook.worksheets:
            for row in sheet.iter_rows():
                scanned_rows += 1
                if scanned_rows % 256 == 0 and time.monotonic() > deadline:
                    timed_out = True
                    break
                for cell in row:
                    value = cell.value
                    if value is None:
                        continue
                    text = str(value)
                    haystack = text if case_sensitive else text.lower()
                    if needle in haystack:
                        matches.append(
                            {
                                "sheet": sheet.title,
                                "cell": cell.coordinate,
                                "text": text[:500],
                            }
                        )
            if timed_out:
                break
    finally:
        workbook.close()
    return matches, timed_out


def register(mcp: MCPServer) -> None:
    @mcp.tool()
    def project_scan_references(
        path: str,
        include_globs: Optional[list[str]] = None,
        max_matches: Optional[int] = None,
        case_sensitive: bool = False,
        offset: int = 0,
        limit: int = 200,
        max_files: int = 5000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Find text references to an asset path in project files, outside the Asset Registry.

        path: the string to find, usually a package path such as /Game/Blueprints/Example.
        Scans the project directory: Config (*.ini), Source (*.h, *.cpp, *.cs), and Content
        (*.json, *.csv). include_globs replaces the default glob list; globs are relative to the project
        directory, and *.xlsx files are scanned when openpyxl is installed.
        Text matches have line and text; xlsx matches have sheet, cell, and text.
        max_matches is a legacy alias for limit: it applies only when limit keeps its default of
        200; passing both with different values returns AmbiguousLimit. limit is 1-1000.
        max_files caps how many files are read (1-20000, default 5000); max_seconds (0.1-120,
        default 10) bounds the wall time. scan_truncated reports the file cap and stopped_reason is
        files, time, or empty. Rows are sorted by file, line, and cell before paging; the result
        includes ok, total, offset, limit, count, truncated, elapsed_ms, and stopped_reason.
        Files larger than 2 MB are skipped. This is a filesystem scan and does not require the
        editor to be running.
        """
        if not path:
            return _error("InvalidRequest", "path is required")
        if max_matches is not None and int(limit) != 200:
            return _error(
                "AmbiguousLimit", "pass either max_matches or limit, not both"
            )

        root = _repo_root()
        patterns = tuple(include_globs) if include_globs else _DEFAULT_GLOBS
        page_offset = max(0, int(offset))
        page_limit = max(1, min(int(limit if max_matches is None else max_matches), 1000))
        file_limit = max(1, min(int(max_files), 20000))
        time_limit = max(0.1, min(float(max_seconds), 120.0))
        needle = path if case_sensitive else path.lower()
        started = time.monotonic()
        deadline = started + time_limit

        matches: list[dict[str, Any]] = []
        matched_files: set[str] = set()
        scanned = 0
        skipped = 0
        scan_truncated = False
        stopped = ""

        files = sorted(set(_iter_files(root, patterns)))
        for file_path in files:
            if time.monotonic() > deadline:
                stopped = "time"
                break
            if scanned >= file_limit:
                scan_truncated = True
                break
            try:
                if file_path.stat().st_size > _MAX_FILE_BYTES:
                    skipped += 1
                    continue
            except OSError:
                skipped += 1
                continue

            relative = file_path.relative_to(root).as_posix()
            scanned += 1
            is_xlsx = file_path.suffix.lower() == ".xlsx"
            try:
                if is_xlsx:
                    file_matches, timed_out = _scan_xlsx(file_path, needle, case_sensitive, deadline)
                else:
                    file_matches, timed_out = _scan_text(file_path, needle, case_sensitive, deadline)
            except RuntimeError as exc:
                return _error("XlsxUnavailable", str(exc))
            except OSError:
                skipped += 1
                continue

            for item in file_matches:
                matches.append({"file": relative, "kind": "xlsx" if is_xlsx else "text", **item})
                matched_files.add(relative)
            if timed_out:
                stopped = "time"
                break

        matches.sort(
            key=lambda row: (
                row["file"],
                int(row.get("line") or 0),
                str(row.get("cell") or ""),
            )
        )
        total = len(matches)
        page = matches[page_offset : page_offset + page_limit]
        stopped_reason = stopped or ("files" if scan_truncated else "")

        return {
            "ok": True,
            "pattern": path,
            "include_globs": list(patterns),
            "scanned_files": scanned,
            "skipped_files": skipped,
            "max_files": file_limit,
            "max_seconds": time_limit,
            "scan_truncated": scan_truncated,
            "matched_files": len(matched_files),
            "total": total,
            "total_exact": not stopped_reason,
            "offset": page_offset,
            "limit": page_limit,
            "count": len(page),
            "truncated": page_offset + len(page) < total or bool(stopped_reason),
            "stopped_reason": stopped_reason,
            "elapsed_ms": int((time.monotonic() - started) * 1000),
            "matches": page,
        }
