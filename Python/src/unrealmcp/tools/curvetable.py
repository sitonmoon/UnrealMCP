from __future__ import annotations

import math
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import error_response as _error, unwrap as _unwrap, with_optionals as _with_optionals, WRITE_TIMEOUT_SHORT as _WRITE_TIMEOUT


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def curvetable_create(
        path: str,
        rows: Optional[list[dict[str, Any]]] = None,
        mode: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Curve Table.

        Omit rows for an empty table, which cannot store a mode. With rows, mode is required and is simple or
        rich; mode without rows returns InvalidRequest. Simple rows use time/value keys with linear or constant
        interp. Rich rows use the same keys as curve_set_keys. Row names are FNames, so case-only differences are
        the same row. An existing package returns AssetExists. New assets are saved then marked for add;
        save=false leaves the package dirty.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                messages.CURVETABLE_CREATE,
                _with_optionals(params, rows=rows, mode=mode),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curvetable_get_info(path: str) -> dict[str, Any]:
        """Get a Curve Table's mode, row count, and combined time and value range.

        mode is empty, simple, or rich.
        time and value ranges ignore rows that have no keys.
        A composite Curve Table includes composite true and parents.
        NotCurveTable means the asset is not a Curve Table.
        AssetNotFound means the path is missing.
        """
        return _unwrap(client.call(messages.CURVETABLE_GET_INFO, {"path": path}))

    @mcp.tool()
    def curvetable_find_rows(
        path: str,
        time: float,
        value: float,
        tolerance: float = 1e-4,
        row: str = "",
        offset: int = 0,
        limit: int = 50,
        max_rows: int = 5000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Find Curve Table rows whose curve evaluates to value at time.

        time and value are required and must be finite. tolerance (default 1e-4, max 1e6)
        compares the evaluated value. row filters row names by case-insensitive substring.
        offset/limit page the matches (default 50, max 500); max_rows (default 5000) and
        max_seconds (default 10) bound the scan. Each match has row, time, and value; the
        result includes path, mode, time, value, tolerance, row_filter, total, total_exact,
        offset, limit, count, truncated, scanned_rows, max_rows, scan_truncated, stopped_reason,
        and elapsed_ms. total is an observed lower bound when scan_truncated is true.
        """
        if not math.isfinite(time) or not math.isfinite(value):
            return _error("InvalidRequest", "time and value must be finite")
        if tolerance < 0.0 or tolerance > 1e6:
            return _error("InvalidRequest", "tolerance must be from 0 to 1e6")
        return _unwrap(
            client.call(
                messages.CURVETABLE_FIND_ROWS,
                {
                    "path": path,
                    "time": time,
                    "value": value,
                    "tolerance": tolerance,
                    "row": row,
                    "offset": offset,
                    "limit": limit,
                    "max_rows": max_rows,
                    "max_seconds": max_seconds,
                },
            )
        )

    @mcp.tool()
    def curvetable_list_rows(
        path: str,
        include_keys: bool = False,
        offset: int = 0,
        limit: int = 200,
    ) -> dict[str, Any]:
        """List Curve Table row names.

        include_keys returns each row with keys, pre, post, and default.
        A simple row also includes interp.
        offset: rows to skip. Default 0.
        limit defaults to 200. 0 or a negative value returns every row.
        The result includes total, offset, limit, count, and truncated. Names are sorted ignoring case.
        """
        return _unwrap(
            client.call(
                messages.CURVETABLE_LIST_ROWS,
                {
                    "path": path,
                    "include_keys": include_keys,
                    "offset": offset,
                    "limit": limit,
                },
            )
        )

    @mcp.tool()
    def curvetable_get_row(
        path: str,
        name: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Get one Curve Table row.

        offset/limit page the row keys (limit 0 = all, max 2000); the result includes
        total, offset, limit, count, and truncated.
        RowNotFound means that name is missing.
        Row names are FNames, so comparison ignores case.
        """
        return _unwrap(
            client.call(
                messages.CURVETABLE_GET_ROW,
                {"path": path, "name": name, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def curvetable_set_rows(
        path: str,
        rows: list[dict[str, Any]],
        mode: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create or overwrite many Curve Table rows in one checkout/save.

        At most 1000 rows per call; more returns TooManyItems.

        Each row requires name and keys. Optional fields are interp, pre, post, and default.
        default null clears that row's default value. An omitted default leaves it unchanged.
        The whole batch is validated first. Any error leaves the table unchanged.
        mode is required when the table is empty and must match an existing table's mode otherwise; a mismatch returns ModeMismatch. DuplicateRow means the batch repeats a row name.
        An unchanged batch does not check out and reports ok=true, saved=false.
        The result also reports total, succeeded, partial, save_requested, and dirty.
        """
        params: dict[str, Any] = {"path": path, "rows": rows, "save": save}
        return _unwrap(
            client.call(
                messages.CURVETABLE_SET_ROWS,
                _with_optionals(params, mode=mode),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curvetable_remove_rows(
        path: str,
        names: list[str],
        missing: str = "skip",
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove many Curve Table rows in one checkout/save.

        At most 1000 names per call; more returns TooManyItems.

        missing is skip (default) or error. skip ignores names that are already absent;
        error fails the whole request. Any validation error leaves the table unchanged.
        Removing the last row sets mode back to empty.
        The result reports ok (nothing skipped), total, succeeded, partial, save_requested, saved,
        and dirty. An empty removal set does not check out.
        """
        return _unwrap(
            client.call(
                messages.CURVETABLE_REMOVE_ROWS,
                {"path": path, "names": names, "missing": missing, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curvetable_rename_row(
        path: str,
        name: str,
        new_name: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename one Curve Table row.

        RowNotFound means name is missing. RowExists means new_name is already a row.
        The same name, including a case-only change, returns InvalidRequest.
                
        """
        return _unwrap(
            client.call(
                messages.CURVETABLE_RENAME_ROW,
                {"path": path, "name": name, "new_name": new_name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curvetable_eval(path: str, name: str, time: float) -> dict[str, Any]:
        """Evaluate one Curve Table row at a time.

        Uses FRealCurve::Eval and returns value.
        A row with no keys returns its default, or 0 when the default is unset.
        RowNotFound means that name is missing.
        """
        return _unwrap(
            client.call(messages.CURVETABLE_EVAL, {"path": path, "name": name, "time": time})
        )
