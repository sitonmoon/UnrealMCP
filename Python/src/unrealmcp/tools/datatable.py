from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import error_response as _error, unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def datatable_get_schema(path: str) -> dict[str, Any]:
        """Get the RowStruct field schema of a DataTable so rows can be authored as JSON."""
        return _unwrap(client.call(messages.DATATABLE_GET_SCHEMA, {"path": path}))

    @mcp.tool()
    def datatable_get_row_count(path: str) -> dict[str, Any]:
        """Get the number of rows in a DataTable. Returns path and total; does not list row names."""
        return _unwrap(client.call(messages.DATATABLE_GET_ROW_COUNT, {"path": path}))

    @mcp.tool()
    def datatable_find_rows(
        path: str,
        column: str = "",
        value: Any = None,
        filters: Optional[dict[str, Any]] = None,
        match: str = "eq",
        case_sensitive: bool = False,
        include_values: bool = False,
        offset: int = 0,
        limit: int = 50,
        max_scan: int = 5000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Find DataTable rows whose columns match values, or list rows when no filter is given.

        With no column and no filters this lists row names (the old datatable_list_rows shape);
        include_values also returns each row as JSON, limit defaults to 50, and pass 0 for all.
        Pass column plus value, or filters as a {name: value} object for an AND match.
        match is eq (default), contains, or regex; contains and regex require string values.
        Column names are matched case-insensitively; values must be strings, numbers, or bools,
        and strings also match soft object paths with or without the trailing .Object suffix.
        Only the compared columns are serialized. offset/limit page the matches (default 50,
        max 500). max_scan (default 5000) and max_seconds (default 10) bound the scan;
        max_seconds 0 stops at the first row. scan_truncated is true when the row cap or the
        deadline stopped the scan before every row was read, so total is then a lower bound.
        Each match has row, column, value, and values (all matched columns); the result includes
        total, offset, limit, count, truncated, scanned_rows, max_scan, scan_truncated,
        total_exact, stopped_reason, and elapsed_ms. ColumnNotFound lists candidate field names in
        error.details.candidates.
        """
        if not column and not filters:
            return _unwrap(
                client.call(
                    messages.DATATABLE_LIST_ROWS,
                    {
                        "path": path,
                        "include_values": include_values,
                        "offset": offset,
                        "limit": limit,
                    },
                )
            )
        if match not in ("eq", "contains", "regex"):
            return _error("InvalidRequest", "match must be eq, contains, or regex")
        if filters:
            if column:
                return _error("InvalidRequest", "pass either column/value or filters, not both")
        else:
            if not column:
                return _error("InvalidRequest", "column or filters is required")
            if value is None:
                return _error("InvalidRequest", "value must be a string, number, or bool")
        params: dict[str, Any] = {
            "path": path,
            "match": match,
            "case_sensitive": case_sensitive,
            "offset": offset,
            "limit": limit,
            "max_scan": max_scan,
            "max_seconds": max_seconds,
        }
        if filters:
            params["filters"] = filters
        else:
            params["column"] = column
            params["value"] = value
        return _unwrap(client.call(messages.DATATABLE_FIND_ROWS, params))

    @mcp.tool()
    def datatable_get_row(path: str, row_name: str) -> dict[str, Any]:
        """Get one DataTable row as JSON."""
        return _unwrap(client.call(messages.DATATABLE_GET_ROW, {"path": path, "row_name": row_name}))

    @mcp.tool()
    def datatable_set_rows(
        path: str,
        rows: list[dict[str, Any]],
        save: bool = True,
        overwrite: bool = False,
    ) -> dict[str, Any]:
        """Create or overwrite many DataTable rows in one checkout/save.

        At most 1000 rows per call; more returns TooManyItems.

        rows: [{ "row_name": "RowId", "values": { ... } }, ...]
        overwrite: default false. When false, any existing row_name fails the whole request and
        nothing is written; pass true to replace existing rows.
        Any validation error leaves the table unchanged.
        Object references must be soft paths like /Game/Foo.Foo.
        The result reports ok, total, count, succeeded, failed, failed_count, partial,
        save_requested, saved, and dirty.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_SET_ROWS,
                {"path": path, "rows": rows, "save": save, "overwrite": overwrite},
            )
        )

    @mcp.tool()
    def datatable_update_rows(
        path: str,
        rows: list[dict[str, Any]],
        save: bool = True,
    ) -> dict[str, Any]:
        """Patch fields on many existing DataTable rows in one checkout/save.

        At most 1000 rows per call; more returns TooManyItems.

        rows: [{ "row_name": "RowId", "values": { ... } }, ...]
        Each row must already exist. Unknown field names fail. Any validation error leaves the table unchanged.
        Nested structs merge; arrays/maps/sets replace the whole container.
        Object references must be soft paths like /Game/Foo.Foo.
        The result reports ok, total, succeeded, partial, save_requested, saved, and dirty.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_UPDATE_ROWS,
                {"path": path, "rows": rows, "save": save},
            )
        )

    @mcp.tool()
    def datatable_remove_rows(
        path: str,
        row_names: list[str],
        save: bool = True,
        missing: str = "skip",
    ) -> dict[str, Any]:
        """Remove many DataTable rows in one checkout/save.

        At most 1000 names per call; more returns TooManyItems.

        missing: 'skip' (default) ignores names that are already absent; 'error' fails the whole request.
        Any validation error leaves the table unchanged.
        removed and skipped list the affected names. The result reports ok (nothing skipped), total,
        succeeded, partial, save_requested, saved, and dirty.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_REMOVE_ROWS,
                {"path": path, "row_names": row_names, "save": save, "missing": missing},
            )
        )

    @mcp.tool()
    def datatable_create(path: str, row_struct: str, save: bool = True) -> dict[str, Any]:
        """Create a DataTable asset.

        path: destination such as /Game/Data/DT_Example.
        row_struct: FTableRowBase struct, e.g. /Script/Engine.CurveTableRow or a project struct path such as /Script/MyGame.FMyRowStruct.
        save: when true (default), write the uasset and then mark it for add. false leaves it dirty in memory.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_CREATE,
                {"path": path, "row_struct": row_struct, "save": save},
            )
        )

    @mcp.tool()
    def datatable_export(
        path: str,
        format: str = "csv",
        row_offset: int = 0,
        row_limit: int = 0,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Export the DataTable as CSV or JSON text.

        format: csv (default) or json.
        row_offset/row_limit export a slice after sorting row names; row_limit 0 exports the rest
        from row_offset. Both 0 (default) export every row.
        Returns path, format, row_count (full), rows_exported, row_offset, row_limit, and text.
        The text can be passed to datatable_import. TextTooLarge means the export exceeds 8 MB.
        timeout: seconds to wait.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_EXPORT,
                {
                    "path": path,
                    "format": format,
                    "row_offset": row_offset,
                    "row_limit": row_limit,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def datatable_import(
        path: str,
        text: str,
        format: str = "csv",
        dry_run: bool = True,
        allow_problems: bool = False,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Import CSV or JSON text into a DataTable.

        dry_run: default true. Parses into a transient table, then returns problem_count and
        problems without changing the asset.
        Set dry_run=false to replace every row with the imported rows. Import always replaces
        the whole table, not just the rows in the text.
        The import is applied only when there are no problems, unless allow_problems is true.
        ImportProblems means nothing was written; the problems are in error.details.problems.
        allow_problems: when true, apply even when the engine reported problems.
        save: when true (default), write the uasset after applying.
        A failed import leaves the original rows unchanged.
        """
        return _unwrap(
            client.call(
                messages.DATATABLE_IMPORT,
                {
                    "path": path,
                    "text": text,
                    "format": format,
                    "dry_run": dry_run,
                    "allow_problems": allow_problems,
                    "save": save,
                },
                timeout=timeout,
            )
        )
