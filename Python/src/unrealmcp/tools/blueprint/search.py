"""Graph node lookup, link enumeration, and flow tracing."""

from __future__ import annotations

import time
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, page_matches as _page_matches, unwrap as _unwrap, validate_item_keys as _validate_item_keys, write_batch_result as _write_batch_result
from unrealmcp.tools._validation import IntRange, NumberRange, param_rules

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def blueprint_find_nodes_many(items: list[dict[str, Any]]) -> dict[str, Any]:
        """Run blueprint_find_nodes for 1 to 20 parameter sets.

        Each item uses the same keys as blueprint_find_nodes: path, graph, title, variable,
        function, class_name, offset, limit, node_fields, max_nodes, and max_seconds. items keeps the input order; every entry has
        ok, input, and either result or error. failed is the number of entries that returned an error.
        """
        return _call_many(
            client,
            messages.BLUEPRINT_FIND_NODES,
            items,
            max_items=20,
            item_keys=(
                "path",
                "graph",
                "title",
                "variable",
                "function",
                "class_name",
                "offset",
                "limit",
                "node_fields",
                "max_nodes",
                "max_seconds",
            ),
        )

    @mcp.tool()
    def blueprint_find_nodes(
        path: str,
        graph: str = "",
        title: str = "",
        variable: str = "",
        function: str = "",
        class_name: str = "",
        offset: int = 0,
        limit: int = 100,
        node_fields: Optional[list[str]] = None,
        max_nodes: int = 5000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Find nodes in one K2 graph or every K2 graph on the Blueprint.

        title, variable, and function are case-insensitive substrings. class_name is a node class
        or Blueprint path; subclasses match. With no filter every node in scope is returned, which
        replaces the retired blueprint_list_nodes tools.
        title matches the node title. variable matches Get and Set nodes. function matches call nodes.
        Each item has guid, class, title, graph, x, and y.
        offset/limit page the matches (limit defaults to 100; pass 0 for all, max 2000).
        max_nodes (default 5000) and max_seconds (default 10) bound the scan; stopped_reason is
        nodes, time, or cancelled. node_fields keeps only the named fields on each item.
        The result also has total, offset, count, truncated, total_exact, scan_truncated,
        scanned_nodes, and elapsed_ms.
        """
        params: dict[str, Any] = {
            "path": path,
            "offset": offset,
            "limit": limit,
            "max_nodes": max_nodes,
            "max_seconds": max_seconds,
        }
        if graph:
            params["graph"] = graph
        if title:
            params["title"] = title
        if variable:
            params["variable"] = variable
        if function:
            params["function"] = function
        if class_name:
            params["class_name"] = class_name
        if node_fields is not None:
            params["node_fields"] = node_fields
        return _unwrap(client.call(messages.BLUEPRINT_FIND_NODES, params))

    @mcp.tool()
    def blueprint_get_node(path: str, graph: str = "", guid: str = "") -> dict[str, Any]:
        """Read one Blueprint node with resolved links (read-only).

        guid accepts a full GUID or a unique prefix of at least 8 characters.
        graph empty selects the event graph.
        Each pin has the fields from blueprint_find_nodes, and each linked_to entry also has
        node_class and node_title.
        An ambiguous prefix returns error.code AmbiguousGuid with error.details.candidates.
        A missing graph or node returns GraphNotFound or NodeNotFound with error.details
        {kind, requested, candidates}; candidates lists up to 5 matching names.
        """
        return _unwrap(
            client.call(messages.BLUEPRINT_GET_NODE, {"path": path, "graph": graph, "guid": guid})
        )

    @mcp.tool()
    def blueprint_list_links(
        path: str,
        guid: str,
        graph: str = "",
        direction: str = "both",
        pin: str = "",
        offset: int = 0,
        limit: int = 0,
        fields: list[str] | None = None,
    ) -> dict[str, Any]:
        """List the edges attached to one Blueprint node (read-only).

        direction: both, in, or out.
        pin: optional node-side pin name; an unknown pin returns PinNotFound with details.available_pins.
        Each edge has direction, from, to, pin_kind (exec or data), and hidden.
        from and to each have node_guid, node_class, node_title, pin, pin_kind, and pin_type.
        offset/limit page the edges (limit 0 = all, max 2000); the result includes total, offset,
        limit, count, and truncated. fields selects direction, from, to, pin_kind, and hidden;
        the default keeps every field.
        """
        params: dict[str, Any] = {
            "path": path,
            "guid": guid,
            "direction": direction,
            "offset": offset,
            "limit": limit,
        }
        if graph:
            params["graph"] = graph
        if pin:
            params["pin"] = pin
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.BLUEPRINT_LIST_LINKS, params))

    @mcp.tool()
    def blueprint_trace_flow(
        path: str,
        guid: str,
        graph: str = "",
        direction: str = "down",
        start_pin: str = "",
        max_nodes: int = 200,
        max_depth: int = 50,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Walk the exec flow from one node inside a single graph (read-only).

        direction: down follows output exec pins, up follows input exec pins.
        start_pin: optional start pin; it only filters the start node.
        max_nodes: 1-1000, default 200. max_depth: 1-100, default 50.
        max_seconds (default 10) bounds the walk. A reused reroute may be expanded at most
        twice on the same path. The walk stops at macro and tunnel boundaries; that is not
        dead code. Returns steps, step_count, truncated, stop_reasons, stopped_reason,
        scanned_nodes, elapsed_ms, and total_exact.
        """
        params: dict[str, Any] = {
            "path": path,
            "guid": guid,
            "direction": direction,
            "max_nodes": max_nodes,
            "max_depth": max_depth,
            "max_seconds": max_seconds,
        }
        if graph:
            params["graph"] = graph
        if start_pin:
            params["start_pin"] = start_pin
        return _unwrap(client.call(messages.BLUEPRINT_TRACE_FLOW, params))

    @mcp.tool()
    def blueprint_find_node_references(
        path: str,
        function: str = "",
        variable: str = "",
        event: str = "",
        graph: str = "",
        offset: int = 0,
        limit: int = 0,
        max_seconds: float = 10.0,
        max_nodes: int = 100000,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Find nodes that reference a function, variable, or event in one Blueprint (read-only).

        At least one of function, variable, or event is required. All provided filters must match.
        Matches are case-insensitive substrings. graph empty searches every K2 graph.
        Each item has guid, class, title, graph, x, y, match, and value. Only rows on the
        requested page are serialized. max_seconds (0.1-60, default 10) and max_nodes
        (1-1000000, default 100000) bound the walk; scanned_nodes, scan_truncated,
        total_exact, stopped_reason, and elapsed_ms describe it.
        offset/limit page the matches (limit 0 = all, max 2000); the result includes total, offset,
        limit, count, and truncated. fields projects node keys (["*"] is accepted).
        """
        params: dict[str, Any] = {
            "path": path,
            "offset": offset,
            "limit": limit,
            "max_seconds": max_seconds,
            "max_nodes": max_nodes,
        }
        for key, value in (
            ("function", function),
            ("variable", variable),
            ("event", event),
            ("graph", graph),
        ):
            if value:
                params[key] = value
        result = _unwrap(client.call(messages.BLUEPRINT_FIND_NODE_REFERENCES, params))
        field_error = _apply_row_fields(result, "nodes", fields)
        return field_error if field_error is not None else result

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 200),
        matches_per_asset=IntRange(1, 100),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
        timeout=NumberRange(1, 1800),
    )
    def blueprint_search_nodes(
        function: str = "",
        variable: str = "",
        title: str = "",
        node_class: str = "",
        path: str = "/Game",
        asset_class: str = "Blueprint",
        name_query: str = "",
        graph: str = "",
        matches_per_asset: int = 20,
        max_assets: int = 50,
        offset: int = 0,
        limit: int = 100,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        timeout: float = 180.0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Search many Blueprint assets for nodes that match a function, variable, title, or class.

        Read-only. At least one of function, variable, title, or node_class is required; all
        provided filters must match (case-insensitive substrings). node_class is a node class or
        Blueprint path and matches subclasses. path and name_query select candidate assets;
        asset_class is the Asset Registry class, such as Blueprint, WidgetBlueprint, or AnimBlueprint.
        graph empty searches every K2 graph. Up to max_assets (1-200) assets are loaded and each
        returns at most matches_per_asset (1-100) nodes. max_seconds (default 30) bounds the wall
        time; stopped_reason is limit, time, assets, or empty. offset/limit page the accumulated
        matches (limit 0-500; 0 = all rows). max_matches (default 500, max
        2000) caps the scan, which stops between assets once the requested page is filled;
        rows are sorted by asset, graph, title, and guid before paging. total is observed;
        total_exact is false when the scan stopped early,
        and per_asset_truncated counts assets whose own match list was cut short.
        Each match has asset plus guid, class, title, graph, x, y, match, and value. Assets that
        fail to load are listed in errors and do not fail the batch. The result includes
        assets_scanned, assets_matched, total, total_exact, offset, count, limit, scan_truncated,
        per_asset_truncated, stopped_reason, elapsed_ms, and truncated. fields projects match
        keys (["*"] is accepted).
        """
        if not function and not variable and not title and not node_class:
            return {
                "ok": False,
                "error": {
                    "code": "InvalidRequest",
                    "message": "one of function, variable, title, or node_class is required",
                },
            }
        max_assets = int(max_assets)
        matches_per_asset = int(matches_per_asset)
        page_offset = int(offset)
        limit = int(limit)
        if limit == 0:
            limit = 500
        stop_at = min(int(max_matches), page_offset + limit)
        started = time.monotonic()
        deadline = started + float(max_seconds)

        search_params: dict[str, Any] = {
            "path": path,
            "class": asset_class,
            "limit": max_assets,
            "fields": ["object_path", "class"],
        }
        if name_query:
            search_params["query"] = name_query
        search = _unwrap(client.call(messages.ASSET_SEARCH, search_params, timeout=60.0))
        if "error" in search:
            return search

        matches: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        matched_assets: set[str] = set()
        scanned = 0
        per_asset_truncated = 0
        budget_exhausted = False
        stopped = ""
        assets, search_error = _asset_search_rows(search)
        if search_error is not None:
            return search_error
        for asset in assets:
            if len(matches) >= stop_at:
                stopped = "limit"
                break
            if time.monotonic() > deadline:
                stopped = "time"
                break
            asset_path = asset.get("object_path") or asset.get("asset_name") or ""
            if not asset_path:
                continue
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                stopped = "time"
                break
            params: dict[str, Any] = {
                "path": asset_path,
                "offset": 0,
                "limit": matches_per_asset,
                "max_nodes": matches_per_asset,
                "max_seconds": min(10.0, remaining),
            }
            for key, value in (
                ("function", function),
                ("variable", variable),
                ("title", title),
                ("class_name", node_class),
                ("graph", graph),
            ):
                if value:
                    params[key] = value
            response = client.call(
                messages.BLUEPRINT_FIND_NODES, params, timeout=min(timeout, 60.0)
            )
            scanned += 1
            if not response.get("ok"):
                errors.append({"asset": asset_path, "error": response.get("error")})
                continue
            result = response.get("result")
            nodes = result.get("nodes", []) if isinstance(result, dict) else []
            if isinstance(result, dict) and result.get("stopped_reason") == "time":
                budget_exhausted = True
            if isinstance(result, dict) and result.get("truncated"):
                per_asset_truncated += 1
            for node in nodes:
                matches.append({"asset": asset_path, **node})
                matched_assets.add(asset_path)

        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "asset_class": asset_class,
            "filters": {
                "function": function,
                "variable": variable,
                "title": title,
                "node_class": node_class,
                "graph": graph,
            },
            "assets_scanned": scanned,
            "assets_matched": len(matched_assets),
            "budget_exhausted": budget_exhausted or stopped == "time",
            "errors": errors,
        }
        matches.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("graph", "")),
                str(row.get("title", "")),
                str(row.get("guid", "")),
            )
        )
        payload.update(
            _page_matches(
                matches,
                page_offset,
                limit,
                started=started,
                stopped_reason=stopped or ("assets" if search.get("truncated") else ""),
                per_asset_truncated=per_asset_truncated,
                scan_truncated=bool(search.get("truncated")),
                field="matches",
            )
        )
        field_error = _apply_row_fields(payload, "matches", fields)
        return field_error if field_error is not None else payload

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 200),
        matches_per_asset=IntRange(1, 100),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
        timeout=NumberRange(1, 1800),
    )
    def blueprint_search_node_references(
        function: str = "",
        variable: str = "",
        event: str = "",
        path: str = "/Game",
        asset_class: str = "Blueprint",
        name_query: str = "",
        graph: str = "",
        matches_per_asset: int = 20,
        max_assets: int = 50,
        offset: int = 0,
        limit: int = 100,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        timeout: float = 180.0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Search many Blueprint assets for nodes that reference a function, variable, or event.

        Read-only. At least one of function, variable, or event is required; all provided filters
        must match (case-insensitive substrings). path and name_query select candidate assets;
        asset_class is the Asset Registry class. graph empty searches every K2 graph. Up to
        max_assets (1-200) assets are loaded and each returns at most matches_per_asset (1-100) nodes.
        max_seconds (default 30) bounds the wall time; stopped_reason is limit, time, assets, or empty.
        offset/limit page the accumulated matches (limit 0-500; 0 = all rows).
        max_matches (default 500, max 2000) caps the scan, which stops between assets once the
        requested page is filled; rows are sorted by asset, graph, title, and guid before paging. total is observed; total_exact is
        false when the scan stopped early, and per_asset_truncated counts assets whose own match list
        was cut short.
        Each match has asset, match, value, and the node fields from
        blueprint_find_node_references. Assets that fail to load are listed in errors and do not
        fail the batch. The result includes assets_scanned, assets_matched, total, total_exact,
        offset, count, limit, scan_truncated, per_asset_truncated, stopped_reason, elapsed_ms, and
        truncated.
        """
        if not function and not variable and not event:
            return {
                "ok": False,
                "error": {
                    "code": "InvalidRequest",
                    "message": "one of function, variable, or event is required",
                },
            }
        max_assets = int(max_assets)
        matches_per_asset = int(matches_per_asset)
        page_offset = int(offset)
        limit = int(limit)
        if limit == 0:
            limit = 500
        stop_at = min(int(max_matches), page_offset + limit)
        started = time.monotonic()
        deadline = started + float(max_seconds)

        search_params: dict[str, Any] = {
            "path": path,
            "class": asset_class,
            "limit": max_assets,
            "fields": ["object_path", "class"],
        }
        if name_query:
            search_params["query"] = name_query
        search = _unwrap(client.call(messages.ASSET_SEARCH, search_params, timeout=60.0))
        if "error" in search:
            return search

        matches: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        matched_assets: set[str] = set()
        scanned = 0
        per_asset_truncated = 0
        budget_exhausted = False
        stopped = ""
        assets, search_error = _asset_search_rows(search)
        if search_error is not None:
            return search_error
        for asset in assets:
            if len(matches) >= stop_at:
                stopped = "limit"
                break
            if time.monotonic() > deadline:
                stopped = "time"
                break
            asset_path = asset.get("object_path") or ""
            if not asset_path:
                continue
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                stopped = "time"
                break
            params: dict[str, Any] = {
                "path": asset_path,
                "offset": 0,
                "limit": matches_per_asset,
                "max_nodes": matches_per_asset,
                "max_seconds": min(10.0, remaining),
            }
            for key, value in (
                ("function", function),
                ("variable", variable),
                ("event", event),
                ("graph", graph),
            ):
                if value:
                    params[key] = value
            response = client.call(
                messages.BLUEPRINT_FIND_NODE_REFERENCES, params, timeout=min(timeout, 60.0)
            )
            scanned += 1
            if not response.get("ok"):
                errors.append({"asset": asset_path, "error": response.get("error")})
                continue
            result = response.get("result")
            rows = result.get("nodes", []) if isinstance(result, dict) else []
            if isinstance(result, dict) and result.get("stopped_reason") == "time":
                budget_exhausted = True
            if isinstance(result, dict) and result.get("truncated"):
                per_asset_truncated += 1
            for row in rows:
                matches.append({"asset": asset_path, **row})
                matched_assets.add(asset_path)

        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "asset_class": asset_class,
            "filters": {"function": function, "variable": variable, "event": event, "graph": graph},
            "assets_scanned": scanned,
            "assets_matched": len(matched_assets),
            "budget_exhausted": budget_exhausted or stopped == "time",
            "errors": errors,
        }
        matches.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("graph", "")),
                str(row.get("title", "")),
                str(row.get("guid", "")),
            )
        )
        payload.update(
            _page_matches(
                matches,
                page_offset,
                limit,
                started=started,
                stopped_reason=stopped or ("assets" if search.get("truncated") else ""),
                per_asset_truncated=per_asset_truncated,
                scan_truncated=bool(search.get("truncated")),
                field="matches",
            )
        )
        field_error = _apply_row_fields(payload, "matches", fields)
        return field_error if field_error is not None else payload
