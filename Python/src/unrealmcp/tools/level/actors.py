"""Actor lookup, properties, transforms, components, and actor-level edits."""

from __future__ import annotations

from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, call_many as _call_many, error_response as _error, instance_params as _instance_params, page_error as _page_error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, validate_world as _validate_world
from unrealmcp.tools import _validation as _v


def _property_page_error(offset: int, limit: int) -> dict[str, Any] | None:
    if offset < 0:
        return _error(
            "InvalidRequest",
            "property_offset must be >= 0",
            {"parameter": "property_offset", "min": 0},
        )
    if limit < 0 or limit > 5000:
        return _error(
            "InvalidRequest",
            "property_limit must be from 0 to 5000",
            {"parameter": "property_limit", "min": 0, "max": 5000},
        )
    return None


def _add_property_page(
    params: dict[str, Any],
    fields: Optional[list[str]],
    offset: int,
    limit: int,
) -> None:
    if fields is not None:
        params["property_fields"] = fields
    params["property_offset"] = offset
    params["property_limit"] = limit


def _pie_set_properties_many(
    client: EditorClient,
    actors: list[dict[str, Any]],
    pie_instance: Optional[int],
) -> dict[str, Any]:
    calls_total = sum(len(item.get("values") or {}) for item in actors)
    if calls_total == 0:
        return _error(
            "InvalidRequest", "every item needs at least one property in values"
        )
    if calls_total > 1000:
        return _error(
            "TooManyItems",
            f"values expands to {calls_total} property writes; the limit is 1000",
            {"max_calls": 1000, "got": calls_total},
        )
    rows: list[dict[str, Any]] = []
    failed = 0
    stopped_reason = ""
    for index, item in enumerate(actors):
        values = item.get("values") or {}
        applied: list[str] = []
        failures: list[dict[str, Any]] = []
        for prop, value in values.items():
            params: dict[str, Any] = {
                "name": item["name"],
                "level": item.get("level", ""),
                "component": item.get("component", ""),
                "property": prop,
                "value": value,
            }
            params.update(_instance_params(pie_instance))
            response = client.call(messages.PIE_SET_PROPERTY, params)
            if response.get("ok"):
                applied.append(prop)
                continue
            error = response.get("error")
            failures.append({"property": prop, "error": error})
            code = error.get("code") if isinstance(error, dict) else ""
            if code in ("Timeout", "EditorUnavailable"):
                stopped_reason = "timeout" if code == "Timeout" else "disconnected"
                break
        ok = bool(applied) and not failures
        if not ok:
            failed += 1
        row: dict[str, Any] = {
            "index": index,
            "ok": ok,
            "input": item,
            "applied": applied,
            "applied_count": len(applied),
        }
        if failures:
            row["property_failures"] = failures
            if not applied:
                row["error"] = failures[0]["error"]
        rows.append(row)
        if stopped_reason:
            for skipped_index in range(index + 1, len(actors)):
                rows.append(
                    {
                        "index": skipped_index,
                        "ok": False,
                        "skipped": True,
                        "input": actors[skipped_index],
                        "error": {
                            "code": "SkippedAfterTimeout",
                            "message": (
                                f"item {index} returned a transport error; "
                                "the remaining items were not sent"
                            ),
                        },
                    }
                )
            break
    succeeded = sum(1 for row in rows if row.get("ok"))
    result: dict[str, Any] = {
        "ok": failed == 0,
        "total": len(rows),
        "count": len(rows),
        "failed": failed,
        "failed_count": failed,
        "succeeded": succeeded,
        "partial": 0 < succeeded < len(rows),
        "saved": False,
        "save_requested": False,
        "runtime": True,
        "atomic": False,
        "items": rows,
    }
    if stopped_reason:
        result["skipped"] = sum(1 for row in rows if row.get("skipped"))
        result["stopped_reason"] = stopped_reason
    return result

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def level_search_actors(
        query: str = "",
        scope: str = "all",
        class_name: str = "",
        tag: str = "",
        level: str = "",
        name: str = "",
        label: str = "",
        near: Optional[dict[str, float]] = None,
        radius: Optional[float] = None,
        nearest: bool = False,
        offset: int = 0,
        limit: int = 50,
        max_actors: int = 200000,
        max_seconds: float = 15.0,
        fields: list[str] | None = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Search loaded actors with one query across names, labels, classes, or tags.

        query is a case-insensitive substring or wildcard (* ?). scope is all, name, label,
        tag, or class; class matches the class name or path. class_name and tag add exact
        filters, and level limits the search to one loaded level. Pass name or label for an
        exact object-name or label filter; that path uses the actor-list scan and returns
        its total/offset/limit/count/truncated and scan fields. An empty query matches
        every actor that passes the explicit filters.
        near is {x, y, z} and radius is a positive distance; both are required together and
        keep only actors within radius of that world location. Each row then carries distance,
        and nearest=true sorts the matched set by distance before paging (ties by name).
        offset/limit page the rows (default 50, max 500; 0 means 500; negative values return
        InvalidRequest). max_actors (default 200000) and max_seconds (default 15) bound the scan;
        scanned_actors, scan_truncated, stopped_reason, elapsed_ms, and total_exact describe it,
        and total is an observed lower bound when scan_truncated is true. The result includes
        query, scope, total, offset, limit, count, and truncated.
        fields defaults to name, label, class, level, and location; pass ["*"] for folder,
        parent, hidden, hidden_at_startup, rotation, and scale.
        world is editor (default) or pie; the pie branch lists the running play world and
        accepts only class_name, name, label, level, near, radius, nearest, offset, limit,
        max_actors, max_seconds, and fields. query, tag, and scope are editor-only and return
        InvalidRequest for world=pie. pie_instance selects one world from pie_get_status.
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if (near is None) != (radius is None):
            return _error(
                "InvalidRequest",
                "near and radius must be provided together",
                {"parameter": "near" if near is None else "radius"},
            )
        if nearest and near is None:
            return _error("InvalidRequest", "nearest requires near", {"parameter": "nearest"})
        spatial: dict[str, Any] = {}
        if near is not None:
            if not isinstance(near, dict) or not all(
                key in near for key in ("x", "y", "z")
            ):
                return _error(
                    "InvalidRequest",
                    "near must contain x, y, and z",
                    {"parameter": "near", "allowed": ["x", "y", "z"]},
                )
            if not all(
                isinstance(near[key], (int, float)) and not isinstance(near[key], bool)
                for key in ("x", "y", "z")
            ):
                return _error(
                    "InvalidRequest", "near x, y, and z must be numbers", {"parameter": "near"}
                )
            if not isinstance(radius, (int, float)) or isinstance(radius, bool) or radius <= 0:
                return _error(
                    "InvalidRequest",
                    "radius must be a positive number",
                    {"parameter": "radius"},
                )
            spatial = {"near": near, "radius": float(radius), "nearest": nearest}
        if world == "pie":
            if query:
                return _error(
                    "InvalidRequest",
                    "query is not supported for world=pie; use class_name, name, or label",
                )
            if tag:
                return _error("InvalidRequest", "tag is not supported for world=pie")
            if scope not in ("", "all"):
                return _error("InvalidRequest", "scope is not supported for world=pie")
            params: dict[str, Any] = {
                "class": class_name,
                "name": name,
                "label": label,
                "level": level,
                "offset": offset,
                "limit": limit,
                "max_actors": max_actors,
                "max_seconds": max_seconds,
                "fields": ["name", "label", "class", "level", "location"]
                if fields is None
                else fields,
            }
            params.update(spatial)
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_LIST_ACTORS, params))
        if name or label:
            return _unwrap(
                client.call(
                    messages.LEVEL_LIST_ACTORS,
                    {
                        "class": class_name,
                        "name": name,
                        "label": label,
                        "level": level,
                        "tag": tag,
                        "offset": offset,
                        "limit": limit,
                        "max_actors": max_actors,
                        "max_seconds": max_seconds,
                        "fields": ["name", "label", "class", "level", "location"]
                        if fields is None
                        else fields,
                        **spatial,
                    },
                )
            )
        return _unwrap(
            client.call(
                messages.LEVEL_SEARCH_ACTORS,
                {
                    "query": query,
                    "scope": scope,
                    "class": class_name,
                    "tag": tag,
                    "level": level,
                    "offset": offset,
                    "limit": limit,
                    "max_actors": max_actors,
                    "max_seconds": max_seconds,
                    "fields": ["name", "label", "class", "level", "location"]
                    if fields is None
                    else fields,
                    **spatial,
                },
            )
        )

    @mcp.tool()
    def level_search_actors_by_property(
        property: str = "",
        value: Any = None,
        properties: Optional[dict[str, Any]] = None,
        match: str = "eq",
        class_name: str = "",
        name: str = "",
        search_components: bool = False,
        component_class: str = "",
        component_name: str = "",
        offset: int = 0,
        limit: int = 20,
        max_actors: int = 500,
        max_components: int = 5000,
        max_seconds: float = 15.0,
        case_sensitive: bool = False,
        fields: Optional[list[str]] = None,
        timeout: float = 180.0,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Find loaded actors or components whose editable property matches a value.

        Pass property plus value, or properties as a {name: value} object for an AND match.
        match is eq (default), contains, or regex; contains and regex require string values.
        property is a reflected editable property (case-insensitive). value must be a string,
        number, or bool; string values also match soft object paths with or without the trailing
        .Object suffix. class_name filters the actor class and name matches object name or label.
        search_components scans component properties instead; component_class filters the component
        class and component_name matches the component object name. Actors are sorted by level
        package then object name; up to max_actors (1-5000) and max_components (1-100000) are scanned.
        max_seconds (default 15) bounds the wall time; stopped_reason is limit, time, actors,
        components, or empty.
        Each actor match has name, label, class, level, property, value, and values (all matched
        properties); component matches add component and component_class. fields projects row keys
        and defaults to name, label, class, level, property, and value (plus component and
        component_class when search_components is set); pass ["*"] for every key. values is only
        built when requested, so the default skips that extra object. offset/limit page the
        matched rows (limit defaults to 20, max 200, 0 means 200; negative values return
        InvalidRequest). The result includes total, offset (the requested offset), limit, count,
        truncated, scanned_actors, scanned_components, max_actors, max_components, scan_truncated,
        total_exact, load_failures, and elapsed_ms. timeout bounds the editor call (default 180
        seconds). world is editor (default) or pie; pie scans the running play world and
        pie_instance selects one world from pie_get_status.
        """
        invalid = _page_error(offset, limit, 200)
        if invalid is not None:
            return invalid
        if max_actors < 1 or max_actors > 5000:
            return _error(
                "InvalidRequest",
                "max_actors must be from 1 to 5000",
                {"parameter": "max_actors", "min": 1, "max": 5000, "got": max_actors},
            )
        if max_components < 1 or max_components > 100000:
            return _error(
                "InvalidRequest",
                "max_components must be from 1 to 100000",
                {
                    "parameter": "max_components",
                    "min": 1,
                    "max": 100000,
                    "got": max_components,
                },
            )
        if max_seconds < 0.1 or max_seconds > 120:
            return _error(
                "InvalidRequest",
                "max_seconds must be from 0.1 to 120",
                {"parameter": "max_seconds", "min": 0.1, "max": 120, "got": max_seconds},
            )
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if match not in ("eq", "contains", "regex"):
            return _error("InvalidRequest", "match must be eq, contains, or regex")
        if properties:
            if property:
                return _error("InvalidRequest", "pass either property/value or properties, not both")
        else:
            if not property:
                return _error("InvalidRequest", "property or properties is required")
            if value is None:
                return _error("InvalidRequest", "value must be a string, number, or bool")
        params: dict[str, Any] = {
            "match": match,
            "search_components": search_components,
            "offset": offset,
            "limit": limit,
            "max_actors": max_actors,
            "max_components": max_components,
            "max_seconds": max_seconds,
            "case_sensitive": case_sensitive,
        }
        if fields is not None:
            params["fields"] = fields
        if properties:
            params["properties"] = properties
        else:
            params["property"] = property
            params["value"] = value
        if class_name:
            params["class_name"] = class_name
        if name:
            params["name"] = name
        if component_class:
            params["component_class"] = component_class
        if component_name:
            params["component_name"] = component_name
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(
                client.call(
                    messages.PIE_SEARCH_ACTORS_BY_PROPERTY, params, timeout=timeout
                )
            )
        return _unwrap(
            client.call(messages.LEVEL_SEARCH_ACTORS_BY_PROPERTY, params, timeout=timeout)
        )

    @mcp.tool()
    def level_get_actor(
        name: str,
        level: str = "",
        include_properties: bool = False,
        include_components: bool = False,
        fields: Optional[list[str]] = None,
        component_offset: int = 0,
        component_limit: int = 0,
        component_fields: Optional[list[str]] = None,
        property_fields: Optional[list[str]] = None,
        property_offset: int = 0,
        property_limit: int = 0,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Get one actor in the open editor world, or in a running play world.

        level: loaded level package. Required when the same object name exists in more than one loaded level.
        include_properties: when true, include the actor's reflected properties.
        property_fields keeps only the named property keys (["*"] for all); property_offset and
        property_limit page the sorted keys (limit 0 = all, max 5000). properties_count,
        properties_total, property_offset, property_limit, and properties_truncated report the page.
        Unknown property names return UnknownParameter with details.parameter/unknown/allowed.
        include_components: when true, add components sorted by name (max 100) plus components_total,
        components_offset, components_limit, components_count, and components_truncated.
        component_offset/component_limit page that list (component_limit 0 keeps up to 100);
        component_fields projects the component keys name, class, parent, is_root, is_scene, and creation.
        fields projects actor keys; the default is all actor fields, and ["*"] is accepted.
        Actor fields include name, label, class, level, folder, parent, hidden, location,
        rotation, scale, native_class, class_chain, tags, bounds, attach_socket, and component_count.
        The object name is the identity; the editor label is accepted as a fallback when no object
        name matches. Use level_search_actors to search by label.
        world is editor (default) or pie. A pie actor name keeps the UEDPIE_N_ prefix and adds
        editor_name; include_components works in both worlds with the same component fields and
        paging. pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        invalid_page = _property_page_error(property_offset, property_limit)
        if invalid_page is not None:
            return invalid_page
        if component_offset < 0 or component_limit < 0 or component_limit > 500:
            return _error(
                "InvalidRequest",
                "component_offset must be >= 0 and component_limit from 0 to 500",
                {
                    "parameter": "component_offset/component_limit",
                    "min": 0,
                    "max": 500,
                    "got": component_offset if component_offset < 0 else component_limit,
                },
            )
        if world == "pie":
            params: dict[str, Any] = {
                "name": name,
                "level": level,
                "include_properties": include_properties,
                "include_components": include_components,
            }
            if fields is not None:
                params["fields"] = fields
            if include_properties:
                _add_property_page(params, property_fields, property_offset, property_limit)
            if include_components:
                params["component_offset"] = component_offset
                params["component_limit"] = component_limit
                if component_fields is not None:
                    params["component_fields"] = component_fields
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_ACTOR, params))
        params = {
            "name": name,
            "level": level,
            "include_properties": include_properties,
            "include_components": include_components,
        }
        if fields is not None:
            params["fields"] = fields
        if include_properties:
            _add_property_page(params, property_fields, property_offset, property_limit)
        if include_components:
            params["component_offset"] = component_offset
            params["component_limit"] = component_limit
            if component_fields is not None:
                params["component_fields"] = component_fields
        return _unwrap(client.call(messages.LEVEL_GET_ACTOR, params))

    @mcp.tool()
    def level_get_object(
        target: str,
        property_path: str = "",
        mode: str = "object",
        property: str = "",
        level: str = "",
        max_depth: int = 4,
        max_properties: int = 100,
        property_fields: Optional[list[str]] = None,
        property_offset: int = 0,
        property_limit: Optional[int] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read a UObject reachable from an actor or object through a dotted property path.

        target is an actor name/label or a full /Game object path. property_path is a dot
        separated list of object-reference properties, for example AbilityProxy.AbilitySystem
        or RootComponent; an actor segment may also name a component. Only object, weak, and
        soft references are traversed; arrays and maps are rejected with the segment index.
        mode is object (identity only), properties (editable reflected properties), or property
        (one editable property, named by property).
        mode=properties accepts property_fields (["*"] for all), property_offset, and
        property_limit (limit 0 = all, max 5000); max_properties is the page size when
        property_limit is omitted. The page reports properties_count, properties_total,
        property_offset, property_limit, and properties_truncated.
        mode=property accepts a dotted path such as CharacterMovement.MaxWalkSpeed or
        Inventory.Items[0].Count; array elements use [index] and only struct or object elements
        can be traversed.
        Returns target, segments (segment, property, class, resolved_via), the final object
        identity (name, class, path, outer, actor, component), depth, and the requested
        properties or value. max_depth is 1-8. PathSegmentNotFound lists candidate properties
        and components for the failing segment; ObjectNotFound means a segment resolved to
        null. world is editor (default) or pie; pie_instance selects one play world.
        """
        if mode not in ("object", "properties", "property"):
            return _error(
                "InvalidRequest",
                "mode must be object, properties, or property",
                {"parameter": "mode", "allowed": ["object", "properties", "property"]},
            )
        if mode == "property" and not property:
            return _error("InvalidRequest", "property is required for mode=property")
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if property_offset < 0:
            return _error(
                "InvalidRequest",
                "property_offset must be >= 0",
                {"parameter": "property_offset", "min": 0},
            )
        if property_limit is not None and (property_limit < 0 or property_limit > 5000):
            return _error(
                "InvalidRequest",
                "property_limit must be from 0 to 5000",
                {"parameter": "property_limit", "min": 0, "max": 5000},
            )
        params: dict[str, Any] = {
            "target": target,
            "property_path": property_path,
            "mode": mode,
            "max_depth": max_depth,
            "max_properties": max_properties,
        }
        if mode == "properties":
            if property_fields is not None:
                params["property_fields"] = property_fields
            if property_offset:
                params["property_offset"] = property_offset
            if property_limit is not None:
                params["property_limit"] = property_limit
        if level:
            params["level"] = level
        if property:
            params["property"] = property
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_OBJECT, params))
        return _unwrap(client.call(messages.LEVEL_GET_OBJECT, params))

    @mcp.tool()
    def level_get_actor_many(
        actors: list[dict[str, Any]],
        level: str = "",
        include_properties: bool = False,
        include_components: bool = False,
        fields: Optional[list[str]] = None,
        property_fields: Optional[list[str]] = None,
        property_offset: int = 0,
        property_limit: int = 0,
        component_offset: int = 0,
        component_limit: int = 0,
        component_fields: Optional[list[str]] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Get 1 to 20 actors by object name, in the editor world or a running play world.

        actors is [{name, level?, include_properties?, include_components?, fields?,
        property_fields?, property_offset?, property_limit?, component_fields?,
        component_offset?, component_limit?}]. The top-level arguments are defaults; each item
        overrides them. level is required when the same object name exists in more than one
        loaded level. include_properties and the property page match level_get_actor; include_components
        adds the component page (component_offset/component_limit, limit 0 = up to 100, max 500).
        world is editor (default) or pie; pie_instance selects one world from pie_get_status.
        items keeps the input order; every entry has ok, input, and either result or error, so one
        missing actor does not fail the batch. failed is the number of entries that returned an error.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        invalid_page = _property_page_error(property_offset, property_limit)
        if invalid_page is not None:
            return invalid_page
        if component_offset < 0:
            return _error(
                "InvalidRequest",
                "component_offset must be >= 0",
                {"parameter": "component_offset", "min": 0, "got": component_offset},
            )
        if component_limit < 0 or component_limit > 500:
            return _error(
                "InvalidRequest",
                "component_limit must be from 0 to 500",
                {"parameter": "component_limit", "min": 0, "max": 500, "got": component_limit},
            )

        item_keys = (
            "name",
            "level",
            "include_properties",
            "include_components",
            "fields",
            "property_fields",
            "property_offset",
            "property_limit",
            "component_fields",
            "component_offset",
            "component_limit",
        )
        invalid_item = _validate_item_keys(actors, item_keys)
        if invalid_item is not None:
            return invalid_item

        params: list[dict[str, Any]] = []
        for index, entry in enumerate(actors):
            if not str(entry.get("name", "")).strip():
                return _error(
                    "InvalidRequest",
                    f"actors[{index}] needs a non-empty name",
                    {"index": index, "parameter": "name"},
                )
            item_property_offset = int(entry.get("property_offset", property_offset))
            item_property_limit = int(entry.get("property_limit", property_limit))
            bad_page = _property_page_error(item_property_offset, item_property_limit)
            if bad_page is not None:
                bad_page["error"]["details"]["index"] = index
                return bad_page
            item_component_offset = int(entry.get("component_offset", component_offset))
            item_component_limit = int(entry.get("component_limit", component_limit))
            if item_component_offset < 0 or item_component_limit < 0 or item_component_limit > 500:
                return _error(
                    "InvalidRequest",
                    f"actors[{index}] has an invalid component page",
                    {
                        "index": index,
                        "parameter": "component_offset/component_limit",
                        "min": 0,
                        "max": 500,
                    },
                )
            item_include_properties = bool(
                entry.get("include_properties", include_properties)
            )
            item_include_components = bool(
                entry.get("include_components", include_components)
            )
            item: dict[str, Any] = {
                "name": entry["name"],
                "level": entry.get("level", level),
                "include_properties": item_include_properties,
                "include_components": item_include_components,
            }
            item_fields = entry.get("fields", fields)
            if item_fields is not None:
                item["fields"] = item_fields
            if item_include_properties:
                item_property_fields = entry.get("property_fields", property_fields)
                _add_property_page(
                    item, item_property_fields, item_property_offset, item_property_limit
                )
            if item_include_components:
                item["component_offset"] = item_component_offset
                item["component_limit"] = item_component_limit
                item_component_fields = entry.get("component_fields", component_fields)
                if item_component_fields is not None:
                    item["component_fields"] = item_component_fields
            params.append(item)

        method = messages.PIE_GET_ACTOR if world == "pie" else messages.LEVEL_GET_ACTOR
        if world == "pie":
            instance = _instance_params(pie_instance)
            for item in params:
                item.update(instance)
        return _call_many(
            client,
            method,
            params,
            max_items=20,
            item_keys=item_keys + ("pie_instance",),
        )

    @mcp.tool()
    def level_get_components(
        name: str,
        level: str = "",
        component_class: str = "",
        component_name: str = "",
        include_properties: bool = False,
        include_transform: bool = False,
        offset: int = 0,
        limit: int = 50,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List the components on one editor actor.

        component_class filters by component class (name or path); component_name matches the
        component object name exactly (case-insensitive). include_properties adds the reflected
        editable property JSON; include_transform adds relative and world transforms for scene
        components. Rows carry name, class, parent, is_root, is_scene, creation, and optionally
        relative/world. offset/limit page the rows (limit 0 means 500, max 500; negative values
        return InvalidRequest). fields projects row keys (["*"] is accepted).
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "include_properties": include_properties,
            "include_transform": include_transform,
            "offset": offset,
            "limit": limit,
        }
        if component_class:
            params["component_class"] = component_class
        if component_name:
            params["component_name"] = component_name
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_COMPONENTS, params))

    @mcp.tool()
    def level_set_component_transform(
        name: str,
        component: str = "",
        level: str = "",
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        world: bool = False,
    ) -> dict[str, Any]:
        """Move, rotate, or scale one scene component in the editor world.

        component is the component object name; empty uses the actor root component.
        location/rotation/scale use the same forms as level_set_transform. world=false (default)
        writes relative transforms; true writes world location/rotation and still uses relative
        scale. At least one field is required. Non-scene components return ComponentNotScene.
        The transaction marks the level dirty and returns relative and world transforms; call
        level_save to write the .umap.
        """
        if location is None and rotation is None and scale is None:
            return _error(
                "InvalidRequest", "location, rotation, or scale is required"
            )
        params: dict[str, Any] = {
            "name": name,
            "component": component,
            "level": level,
            "world": world,
        }
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if scale is not None:
            params["scale"] = scale
        return _unwrap(client.call(messages.LEVEL_SET_COMPONENT_TRANSFORM, params))

    @mcp.tool()
    def level_get_property(
        name: str,
        property_name: str,
        level: str = "",
        component: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read one editable property from an actor, or from one of its components.

        component: component object name, such as StaticMeshComponent0. Empty reads the actor.
        property_name also accepts a dotted path such as CharacterMovement.MaxWalkSpeed or
        Inventory.Items[0].Count; array elements use [index] and only struct or object elements
        can be traversed. Path failures return PathSegmentNotFound with details.index/segment/
        candidates, or ObjectNotFound for a null object segment.
        Structs are objects and arrays are arrays. PropertyNotEditable means the property is not editable.
        world is editor (default) or pie; pie reads the running play world. pie_instance selects one
        world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            params: dict[str, Any] = {
                "name": name,
                "property": property_name,
                "level": level,
                "component": component,
            }
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_PROPERTY, params))
        return _unwrap(
            client.call(
                messages.LEVEL_GET_PROPERTY,
                {"name": name, "property": property_name, "level": level, "component": component},
            )
        )

    @mcp.tool()
    def level_set_properties(
        name: str,
        values: dict[str, Any],
        level: str = "",
        component: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Set editable properties on an actor or one component. Unknown property names fail.

        values use the same JSON forms as blueprint property writes.
        A values key also accepts a dotted path such as CharacterMovement.MaxWalkSpeed or
        Inventory.Items[0].Count; array elements use [index] and only struct or object elements
        can be traversed. Path keys are validated before any write; failures return
        PathSegmentNotFound (details.index/segment/candidates) or ObjectNotFound.
        Structs are objects and arrays are arrays. null clears an object reference or a container.
        A string is still Unreal export text.
        The level package is only marked dirty. Call level_save to check out and write the .umap.
        The result also reports save_requested=false, saved=false, dirty, and package.
        world is editor (default) or pie. A pie write is runtime only and accepts exactly one
        property per call; pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            if len(values) != 1:
                return _error(
                    "InvalidRequest",
                    "world=pie accepts exactly one property per call",
                    {"got": len(values)},
                )
            property_name, value = next(iter(values.items()))
            params: dict[str, Any] = {
                "name": name,
                "property": property_name,
                "value": value,
                "level": level,
                "component": component,
            }
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_SET_PROPERTY, params))
        return _unwrap(
            client.call(
                messages.LEVEL_SET_PROPERTIES,
                {"name": name, "values": values, "level": level, "component": component},
            )
        )

    @mcp.tool()
    def level_set_transform(
        name: str,
        level: str = "",
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Move an actor in the open editor world, or in a running play world.

        location is {x, y, z}. rotation is {pitch, yaw, roll}. scale is {x, y, z}.
        Omitted objects stay unchanged. Omitted components inside an object stay unchanged.
        At least one of location, rotation, or scale is required.
        The level package is only marked dirty; the result reports save_requested=false, saved=false,
        dirty, and package. Call level_save to write the .umap.
        world is editor (default) or pie; a pie write is runtime only and saves nothing.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {"name": name, "level": level}
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if scale is not None:
            params["scale"] = scale
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_SET_TRANSFORM, params))
        return _unwrap(client.call(messages.LEVEL_SET_TRANSFORM, params))

    @mcp.tool()
    def level_spawn_actor(
        class_name: str,
        level: str = "",
        label: str = "",
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        properties: Optional[dict[str, Any]] = None,
        components: Optional[dict[str, dict[str, Any]]] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Spawn an actor into the open editor world or a running play world.

        class_name: /Script/Engine.StaticMeshActor or a Blueprint asset path.
        level: loaded level package. Empty uses the Levels panel current level.
        components: { "StaticMeshComponent0": { "StaticMesh": "/Game/Mesh.Mesh" } }.
        Collision is ignored (AlwaysSpawn). A failed property write destroys the new actor.
        world is editor (default) or pie. The pie branch spawns into the play world and rejects
        level, label, and components; the new actor is runtime-only and is not saved.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            if level or label or components is not None:
                return _error(
                    "InvalidRequest",
                    "world=pie does not accept level, label, or components",
                    {"allowed": ["class_name", "location", "rotation", "scale", "properties"]},
                )
            pie_params: dict[str, Any] = {"class_name": class_name}
            if location is not None:
                pie_params["location"] = location
            if rotation is not None:
                pie_params["rotation"] = rotation
            if scale is not None:
                pie_params["scale"] = scale
            if properties is not None:
                pie_params["properties"] = properties
            pie_params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_SPAWN_ACTOR, pie_params))
        params: dict[str, Any] = {"class": class_name, "level": level, "label": label}
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if scale is not None:
            params["scale"] = scale
        if properties is not None:
            params["properties"] = properties
        if components is not None:
            params["components"] = components
        return _unwrap(client.call(messages.LEVEL_SPAWN_ACTOR, params))

    @mcp.tool()
    def level_spawn_actors(
        actors: list[dict[str, Any]], timeout: float = 180.0
    ) -> dict[str, Any]:
        """Spawn 1 to 50 actors in one request.

        actors is [{class_name, level?, label?, location?, rotation?, scale?, properties?,
        components?}]. Each item follows level_spawn_actor (AlwaysSpawn collision); a failed
        property write destroys that item's new actor. Items are independent: a failure does not
        undo the actors spawned before it, and every item gets its own undo transaction. The
        result carries ok (true only when every item succeeded), total, count, succeeded,
        failed, failed_count, items (index, ok, name/level or error), dirty, save_requested=false,
        and saved=false. Nothing is saved until level_save.
        """
        invalid = _validate_item_keys(
            actors,
            (
                "class_name",
                "level",
                "label",
                "location",
                "rotation",
                "scale",
                "properties",
                "components",
            ),
        )
        if invalid is not None:
            return invalid
        if not actors or len(actors) > 50:
            return _error(
                "InvalidRequest" if not actors else "TooManyItems",
                "actors must contain 1 to 50 entries",
                {"max_items": 50, "got": len(actors)},
            )
        params: list[dict[str, Any]] = []
        for index, entry in enumerate(actors):
            class_name = str(entry.get("class_name", "")).strip()
            if not class_name:
                return _error(
                    "InvalidRequest",
                    f"actors[{index}] needs a non-empty class_name",
                    {"index": index, "parameter": "class_name"},
                )
            item: dict[str, Any] = {"class": class_name}
            for key in ("level", "label", "location", "rotation", "scale", "properties", "components"):
                if entry.get(key) is not None:
                    item[key] = entry[key]
            params.append(item)
        return _unwrap(
            client.call(messages.LEVEL_SPAWN_ACTORS, {"actors": params}, timeout=timeout)
        )

    @mcp.tool()
    def level_destroy_actor(
        name: str,
        level: str = "",
        ignore_missing: bool = False,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Delete one actor from the open editor world or a running play world.

        ignore_missing: when true, an actor that is already gone returns ok with destroyed false
        and missing true instead of ActorNotFound.
        world is editor (default) or pie; the pie branch destroys a runtime actor only.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            params: dict[str, Any] = {"name": name, "ignore_missing": ignore_missing}
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_DESTROY_ACTOR, params))
        return _unwrap(
            client.call(
                messages.LEVEL_DESTROY_ACTOR,
                {"name": name, "level": level, "ignore_missing": ignore_missing},
            )
        )

    @mcp.tool()
    def level_list_functions(
        name: str,
        level: str = "",
        component: str = "",
        offset: int = 0,
        limit: int = 50,
        fields: list[str] | None = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List reflected functions on an actor or one of its components.

        Includes UFUNCTION and Blueprint functions, including custom events.
        Delegate signatures and ubergraph functions are omitted.
        offset/limit: page the rows after sorting by name; limit defaults to 50, max 1000, and 0
        means 1000. Negative values return InvalidRequest.
        functions_total, offset, count, and truncated describe the full list.
        fields: default is compact: name, pure, const. Pass ["*"] for call_in_editor and parameters.
        world is editor (default) or pie; pie lists runtime functions and returns every field, so
        fields cannot be combined with world=pie. pie_instance selects one world from pie_get_status.
        """
        invalid = _page_error(offset, limit, 1000)
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            if fields is not None:
                return _error(
                    "InvalidRequest",
                    "fields is not supported for world=pie",
                )
            params: dict[str, Any] = {
                "name": name,
                "level": level,
                "component": component,
                "offset": offset,
                "limit": 1000 if limit == 0 else limit,
            }
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_LIST_FUNCTIONS, params))
        return _unwrap(
            client.call(
                messages.LEVEL_LIST_FUNCTIONS,
                {
                    "name": name,
                    "level": level,
                    "component": component,
                    "offset": offset,
                    "limit": limit,
                    "fields": ["name", "pure", "const"] if fields is None else fields,
                },
            )
        )

    @mcp.tool()
    def level_call_function(
        name: str,
        function: str,
        level: str = "",
        component: str = "",
        args: Optional[dict[str, Any]] = None,
        timeout: float = 180.0,
        suppress_dialogs: bool = False,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Call a reflected function on an actor or component in the editor or a play world.

        function comes from level_list_functions; args maps parameter names to JSON values. The call runs
        immediately via ProcessEvent. Latent, non-UFUNCTION, and non-Blueprint functions are rejected;
        with world=editor, PIE or Simulate returns EditorInPlay. suppress_dialogs is editor-only; it captures
        FMessageDialog calls and returns each dialog's safe default, adding suppressed and dialogs to the result.
        world is editor (default) or pie; a pie call runs on the runtime duplicate and does not create an
        undo transaction. pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie" and suppress_dialogs:
            return _error("InvalidRequest", "suppress_dialogs is not supported for world=pie")
        if world == "pie":
            params: dict[str, Any] = {
                "name": name,
                "function": function,
                "level": level,
                "component": component,
                "args": {} if args is None else args,
            }
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_CALL_FUNCTION, params, timeout=timeout))
        return _unwrap(
            client.call(
                messages.LEVEL_CALL_FUNCTION,
                {
                    "name": name,
                    "function": function,
                    "level": level,
                    "component": component,
                    "args": {} if args is None else args,
                    "suppress_dialogs": suppress_dialogs,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_call_function_many(
        actors: list[dict[str, Any]],
        function: str,
        args: Optional[dict[str, Any]] = None,
        suppress_dialogs: Optional[bool] = None,
        continue_on_error: Optional[bool] = None,
        timeout: float = 180.0,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Call a reflected function on up to 100 actors in one request.

        actors is [{name, level?, component?, args?}]; an item-level args overrides the top-level args.
        Each actor call gets its own undo transaction, so continue_on_error defaults to true and a
        failure does not roll back earlier calls. With continue_on_error=false the first failure
        stops the batch and the remaining items are marked skipped. Per-item rows are in results;
        each row has index, input, name, level, and ok, plus function/return/outputs or error
        (skipped rows carry skipped=true). suppress_dialogs defaults to true so a modal inside one
        call cannot block the editor. The payload has ok (true only when nothing failed and nothing
        was skipped), total, count, and failed. timeout: seconds to wait.
        world is editor (default) or pie. A pie batch always continues after a failure and does not
        support suppress_dialogs; passing continue_on_error=false or suppress_dialogs explicitly
        with world=pie returns InvalidRequest. pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        invalid = _validate_item_keys(
            actors, ("name", "level", "component", "args")
        )
        if invalid is not None:
            return invalid
        if world == "pie":
            if continue_on_error is False:
                return _error(
                    "InvalidRequest",
                    "continue_on_error=false is not supported for world=pie",
                    {"parameter": "continue_on_error", "world": "pie"},
                )
            if suppress_dialogs is not None:
                return _error(
                    "InvalidRequest",
                    "suppress_dialogs is not supported for world=pie",
                    {"parameter": "suppress_dialogs", "world": "pie"},
                )
            instance = _instance_params(pie_instance)
            items = []
            for actor in actors:
                item = dict(actor)
                item["function"] = function
                item.setdefault("args", {} if args is None else args)
                item.update(instance)
                items.append(item)
            return _call_many(
                client,
                messages.PIE_CALL_FUNCTION,
                items,
                max_items=100,
                timeout=timeout,
                item_keys=("name", "level", "component", "args", "function", "pie_instance"),
            )
        return _unwrap(
            client.call(
                messages.LEVEL_CALL_FUNCTION_MANY,
                {
                    "actors": actors,
                    "function": function,
                    "args": {} if args is None else args,
                    "suppress_dialogs": True if suppress_dialogs is None else suppress_dialogs,
                    "continue_on_error": True
                    if continue_on_error is None
                    else continue_on_error,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_set_actor(
        name: str,
        level: str = "",
        label: Optional[str] = None,
        folder: Optional[str] = None,
        hidden: Optional[bool] = None,
    ) -> dict[str, Any]:
        """Set an actor's outliner label, folder, or editor-hidden flag.

        At least one of label, folder, or hidden is required.
        label must not be empty. An empty folder moves the actor to the outliner root.
        hidden writes the saved bHiddenEd flag and the current viewport hide flag.
        The level package is only marked dirty; the result reports save_requested=false, saved=false,
        dirty, and package. Call level_save to write the .umap.
        """
        params: dict[str, Any] = {"name": name, "level": level}
        if label is not None:
            params["label"] = label
        if folder is not None:
            params["folder"] = folder
        if hidden is not None:
            params["hidden"] = hidden
        return _unwrap(client.call(messages.LEVEL_SET_ACTOR, params))

    @mcp.tool()
    def level_set_actors(
        actors: list[dict[str, Any]], timeout: float = 180.0
    ) -> dict[str, Any]:
        """Set label, folder, editor-hidden, or tags on 1 to 100 actors in one transaction.

        actors is [{name, level?, label?, folder?, hidden?, tags?}]. Each item needs at least one
        edit field. label must not be empty; an empty folder moves the actor to the outliner root;
        hidden writes the saved and current viewport flags; tags replaces the actor's tags and an
        empty list clears them. The batch is atomic: any invalid or missing actor cancels the
        transaction and leaves every actor unchanged. The result carries ok, total, count,
        failed, succeeded, applied, and items; a failure also puts rolled_back=true, the processed
        items, and the failing index in error.details. Nothing is saved until level_save.
        """
        invalid = _validate_item_keys(
            actors, ("name", "level", "label", "folder", "hidden", "tags")
        )
        if invalid is not None:
            return invalid
        if not actors or len(actors) > 100:
            return _error(
                "InvalidRequest" if not actors else "TooManyItems",
                "actors must contain 1 to 100 entries",
                {"max_items": 100, "got": len(actors)},
            )
        for index, entry in enumerate(actors):
            if not str(entry.get("name", "")).strip():
                return _error(
                    "InvalidRequest",
                    f"actors[{index}] needs a non-empty name",
                    {"index": index, "parameter": "name"},
                )
            if not any(
                key in entry for key in ("label", "folder", "hidden", "tags")
            ):
                return _error(
                    "InvalidRequest",
                    f"actors[{index}] needs label, folder, hidden, or tags",
                    {"index": index, "parameter": "label/folder/hidden/tags"},
                )
            if "tags" in entry and not isinstance(entry["tags"], list):
                return _error(
                    "InvalidRequest",
                    f"actors[{index}].tags must be a list",
                    {"index": index, "parameter": "tags"},
                )
        return _unwrap(
            client.call(messages.LEVEL_SET_ACTORS, {"actors": actors}, timeout=timeout)
        )

    @mcp.tool()
    @_v.param_rules(copy_offset=_v.ObjectKeys(("x", "y", "z")))
    def level_copy_actors(
        actors: list[dict[str, Any]],
        target_level: str,
        count: int = 1,
        copy_offset: Optional[dict[str, float]] = None,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Copy 1 to 20 actors into another loaded level.

        actors is [{name, level?}]. Each actor is duplicated in its own level with level_duplicate_actor
        (count 1-20, optional copy_offset added once per copy) and the copies are then moved into
        target_level through level_move_actors. The total number of copies must not exceed 50.
        This is not atomic: if a duplicate or the move fails, the copies created so far are
        destroyed best-effort and the error carries created, moved, and cleanup_failed. Both
        levels must be loaded; nothing is saved until level_save.
        """
        invalid = _validate_item_keys(actors, ("name", "level"))
        if invalid is not None:
            return invalid
        if not actors or len(actors) > 20:
            return _error(
                "InvalidRequest" if not actors else "TooManyItems",
                "actors must contain 1 to 20 entries",
                {"max_items": 20, "got": len(actors)},
            )
        if count < 1 or count > 20:
            return _error(
                "InvalidRequest",
                "count must be from 1 to 20",
                {"parameter": "count", "min": 1, "max": 20, "got": count},
            )
        if not target_level.strip():
            return _error("InvalidRequest", "target_level must not be empty")
        if len(actors) * count > 50:
            return _error(
                "TooManyItems",
                "the copy batch expands to more than 50 actors",
                {"max_items": 50, "got": len(actors) * count},
            )

        created: list[dict[str, Any]] = []
        create_error: Optional[dict[str, Any]] = None
        for entry in actors:
            params: dict[str, Any] = {"name": entry["name"], "count": count}
            if entry.get("level"):
                params["level"] = entry["level"]
            if copy_offset is not None:
                params["offset"] = copy_offset
            duplicated = _unwrap(
                client.call(messages.LEVEL_DUPLICATE_ACTOR, params, timeout=timeout)
            )
            if "error" in duplicated:
                create_error = duplicated["error"]
                break
            for row in duplicated.get("actors") or []:
                if isinstance(row, dict) and row.get("name"):
                    created.append(
                        {
                            "name": row["name"],
                            "level": row.get("level") or entry.get("level", ""),
                        }
                    )
                elif isinstance(row, str):
                    created.append({"name": row, "level": entry.get("level", "")})

        def destroy(rows: list[dict[str, Any]], reason: str) -> list[str]:
            if not rows:
                return []
            cleaned = _unwrap(
                client.call(
                    messages.LEVEL_DESTROY_ACTORS,
                    {"actors": rows, "ignore_missing": True},
                    timeout=timeout,
                )
            )
            if "error" in cleaned:
                return [f"{reason}: {cleaned['error'].get('code', 'DestroyFailed')}"]
            return []

        if create_error is not None:
            cleanup_failed = destroy(created, "duplicate")
            return _error(
                create_error.get("code", "DuplicateFailed"),
                create_error.get("message", "Failed to duplicate actors"),
                {
                    "created": created,
                    "cleanup_failed": cleanup_failed,
                },
            )

        moved = _unwrap(
            client.call(
                messages.LEVEL_MOVE_ACTORS,
                {"level": target_level, "actors": created, "ignore_missing": False},
                timeout=timeout,
            )
        )
        if "error" in moved:
            cleanup_failed = destroy(created, "move")
            details = dict(moved.get("error", {}).get("details") or {})
            details.update(
                {
                    "created": created,
                    "cleanup_failed": cleanup_failed,
                    "target_level": target_level,
                }
            )
            return {
                "ok": False,
                "error": {
                    "code": moved["error"].get("code", "MoveFailed"),
                    "message": moved["error"].get("message", "Failed to move copies"),
                    "details": details,
                },
            }
        return {
            "ok": True,
            "target_level": target_level,
            "total": len(created),
            "count": len(created),
            "created": created,
            "moved": moved.get("moved", created),
            "move": moved,
            "save_requested": False,
            "saved": False,
        }

    @mcp.tool()
    def level_rename_actor(
        name: str,
        new_name: str,
        level: str = "",
    ) -> dict[str, Any]:
        """Rename one actor's object name in the open editor world.

        name is the current object name; level narrows a search across loaded levels.
        new_name must be a valid actor object name and must not collide with another actor.
        The outliner label is left unchanged; use level_set_actor to change it. References that
        store the old object name must be updated by the caller. Returns the actor payload plus
        previous_name and changed (false when the name already matches). The level package is only
        marked dirty; call level_save to write it.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_RENAME_ACTOR,
                {"name": name, "new_name": new_name, "level": level},
            )
        )

    @mcp.tool()
    def level_duplicate_actor(
        name: str,
        level: str = "",
        count: int = 1,
        copy_offset: Optional[dict[str, float]] = None,
    ) -> dict[str, Any]:
        """Duplicate one actor in its current level.

        count is 1 to 20. copy_offset is {x, y, z} added once per copy, so the nth copy moves by n * copy_offset.
        Attached actors are duplicated with the source and included in actors. count is the number of source copies.
        The new actors stay selected. World Settings and brush actors return ActorNotDuplicable.
        A hidden source level returns LevelHidden. A locked level returns LevelLocked.
        """
        params: dict[str, Any] = {"name": name, "level": level, "count": count}
        if copy_offset is not None:
            params["offset"] = copy_offset
        return _unwrap(client.call(messages.LEVEL_DUPLICATE_ACTOR, params))

    @mcp.tool()
    def level_attach_actor(
        name: str,
        parent: str,
        level: str = "",
        parent_level: str = "",
        socket: str = "",
        keep_world: bool = True,
        component: str = "",
        parent_component: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Attach an actor or one of its instance components to another actor.

        parent is the parent object name. parent_level is required when that name is not unique.
        socket is optional and must exist on the attach target (the parent root component, the
        parent_component, or the component being attached).
        keep_world defaults to true. Attaching an actor to itself or to one of its children fails.
        component attaches that instance scene component of the actor instead of the actor itself;
        parent_component is the scene component on the parent to attach to (default: parent root).
        Non-scene components return ComponentNotScene, non-instance components return
        ComponentNotInstance, and the actor root returns ComponentIsRoot.
        world is editor (default) or pie. The pie branch attaches runtime actors/components in the
        play world without editor transactions or saving; the response adds runtime=true.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {
            "name": name,
            "parent": parent,
            "level": level,
            "parent_level": parent_level,
            "socket": socket,
            "keep_world": keep_world,
        }
        if component:
            params["component"] = component
        if parent_component:
            params["parent_component"] = parent_component
        if world == "pie":
            params["world"] = "pie"
            params.update(_instance_params(pie_instance))
        return _unwrap(client.call(messages.LEVEL_ATTACH_ACTOR, params))

    @mcp.tool()
    def level_detach_actor(
        name: str,
        level: str = "",
        component: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Detach an actor from its parent and keep its world transform.

        NotAttached means the actor has no parent actor.
        component detaches that instance scene component from its attach parent instead (returns
        detached=true and the component name); the actor root returns ComponentIsRoot.
        world is editor (default) or pie; the pie branch detaches at runtime without saving and
        adds runtime=true to the response. pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {"name": name, "level": level}
        if component:
            params["component"] = component
        if world == "pie":
            params["world"] = "pie"
            params.update(_instance_params(pie_instance))
        return _unwrap(client.call(messages.LEVEL_DETACH_ACTOR, params))

    @mcp.tool()
    def level_list_sockets(
        name: str,
        component: str = "",
        level: str = "",
        offset: int = 0,
        limit: int = 100,
        fields: Optional[list[str]] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List sockets available on one actor's scene components.

        Use this before level_attach_actor so the socket name is known instead of guessed.
        component limits the scan to one component name or class (for example SkeletalMeshComponent0).
        Each row has component, component_class, and socket. Rows are sorted by component then
        socket; offset/limit page them (limit default 100, max 1000, 0 means 1000; negative values
        return InvalidRequest). fields projects row keys. The result includes total, offset,
        limit, count, truncated, and total_exact. ComponentNotFound lists nothing.
        world is editor (default) or pie; pie lists runtime sockets. pie_instance selects one world
        from pie_get_status.
        """
        invalid = _page_error(offset, limit, 1000)
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "offset": offset,
            "limit": limit,
        }
        if component:
            params["component"] = component
        if fields is not None:
            if world == "pie":
                return _error(
                    "InvalidRequest",
                    "fields is not supported for world=pie",
                    {"parameter": "fields", "world": "pie"},
                )
            params["fields"] = fields
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_LIST_SOCKETS, params))
        return _unwrap(client.call(messages.LEVEL_LIST_SOCKETS, params))

    @mcp.tool()
    def level_list_materials(
        name: str,
        component: str = "",
        level: str = "",
        offset: int = 0,
        limit: int = 100,
        world: str = "editor",
        pie_instance: Optional[int] = None,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List material slots on one actor's mesh components.

        Use this before level_set_material so the slot index and slot name are known.
        component limits the scan to one component name or class.
        Each row has component, component_class, index, slot, material (object path), and
        material_name. offset/limit page the rows (limit default 100, max 1000, 0 means 1000;
        negative values return InvalidRequest); the result includes total, offset, limit, count,
        truncated, and total_exact. world is editor (default) or pie; pie lists runtime materials,
        including dynamic instances. pie_instance selects one world from pie_get_status.
        """
        invalid = _page_error(offset, limit, 1000)
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "offset": offset,
            "limit": limit,
        }
        if component:
            params["component"] = component
        if world == "pie":
            params.update(_instance_params(pie_instance))
            result = _unwrap(client.call(messages.PIE_LIST_MATERIALS, params))
        else:
            result = _unwrap(client.call(messages.LEVEL_LIST_MATERIALS, params))
        field_error = _apply_row_fields(
            result,
            "materials",
            fields,
            ("component", "component_class", "index", "slot", "material", "material_name"),
        )
        return field_error if field_error is not None else result

    @mcp.tool()
    def level_add_component(
        name: str,
        class_name: str,
        level: str = "",
        component: str = "",
        parent: str = "",
        socket: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Add an instance component to one actor.

        class_name is a component class such as /Script/Engine.StaticMeshComponent.
        component is the optional object name. An empty name is generated.
        parent is an existing scene component on this actor. It is valid only for a scene component.
        socket is optional and requires parent; it must exist on that parent scene component.
        A class default component is not created here. The new component uses CreationMethod Instance.
        ComponentNotCreated means the construction script destroyed it.
        world is editor (default) or pie. The pie branch creates and registers a runtime instance
        component, does not rerun the construction script, saves nothing, and adds runtime=true.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {
            "name": name,
            "class": class_name,
            "level": level,
            "component": component,
            "parent": parent,
        }
        if socket:
            params["socket"] = socket
        if world == "pie":
            params["world"] = "pie"
            params.update(_instance_params(pie_instance))
        return _unwrap(client.call(messages.LEVEL_ADD_COMPONENT, params))

    @mcp.tool()
    def level_remove_component(
        name: str,
        component: str,
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Remove one instance component from an actor.

        Native, Blueprint construction-script, and default scene-root components return ComponentNotRemovable.
        world is editor (default) or pie. The pie branch destroys a runtime instance component,
        saves nothing, and adds runtime=true; roots and non-instance components are rejected.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {"name": name, "component": component, "level": level}
        if world == "pie":
            params["world"] = "pie"
            params.update(_instance_params(pie_instance))
        return _unwrap(client.call(messages.LEVEL_REMOVE_COMPONENT, params))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_move_actors(
        level: str,
        actors: list[dict[str, Any]],
        ignore_missing: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Move actors into one loaded level.

        level is the destination package. actors is [{name, level?}], at most 100.
        ignore_missing defaults to false; true records missing actors in missing and moves the rest.
        Actors already in that level stay put. World Settings and brush actors return ActorNotMovable.
        Locked source or destination levels return LevelLocked.
        The editor restores the clipboard when the move finishes. Moved actors become selected.
        moved is how many actors changed level. actors includes actors that were already there.
        The result has total, failed, and items with index, name, level, and ok; a failure also puts
        the processed items and the failing index in error.details.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_MOVE_ACTORS,
                {"level": level, "actors": actors, "ignore_missing": ignore_missing},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_set_transforms(
        actors: list[dict[str, Any]],
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Set transforms on many actors in one undo transaction.

        actors is [{name, level?, location?, rotation?, scale?}], from 1 to 100.
        Each item needs at least one of location, rotation, or scale.
        Omitted objects and omitted components stay unchanged.
        Any invalid actor or transform cancels the transaction and leaves the level unchanged.
        The result has total, count, failed, succeeded, ok, partial=false, and items with index, name,
        level, and ok; a failed item and every processed item are also listed in error.details.items
        with the failing index. The level package is only marked dirty: save_requested=false,
        saved=false, dirty, and package are reported; call level_save to write the .umap.
        world is editor (default) or pie. The pie branch sends one runtime pie.set_transform per
        item, is not atomic, saves nothing, and adds saved=false, save_requested=false,
        runtime=true, and atomic=false to the batch envelope. pie_instance selects one world
        from pie_get_status.
        """
        invalid = _validate_item_keys(
            actors, ("name", "level", "location", "rotation", "scale")
        )
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            for index, item in enumerate(actors):
                if not any(key in item for key in ("location", "rotation", "scale")):
                    return _error(
                        "InvalidRequest",
                        f"actors[{index}] needs location, rotation, or scale",
                        {"index": index},
                    )
            params: list[dict[str, Any]] = []
            for item in actors:
                entry: dict[str, Any] = {
                    "name": item["name"],
                    "level": item.get("level", ""),
                }
                for key in ("location", "rotation", "scale"):
                    if key in item:
                        entry[key] = item[key]
                entry.update(_instance_params(pie_instance))
                params.append(entry)
            result = _call_many(
                client,
                messages.PIE_SET_TRANSFORM,
                params,
                max_items=100,
                item_keys=(
                    "name",
                    "level",
                    "location",
                    "rotation",
                    "scale",
                    "pie_instance",
                ),
            )
            if "error" not in result:
                result["saved"] = False
                result["save_requested"] = False
                result["runtime"] = True
                result["atomic"] = False
            return result
        return _unwrap(client.call(messages.LEVEL_SET_TRANSFORMS, {"actors": actors}))

    @mcp.tool()
    def level_set_properties_many(
        actors: list[dict[str, Any]],
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Set properties on many actors or components in one undo transaction.

        actors is [{name, level?, component?, values}], from 1 to 100.
        values uses the same JSON forms as level_set_properties, including dotted path keys such
        as CharacterMovement.MaxWalkSpeed or Inventory.Items[0].Count. component is the component
        object name. Any unknown property, invalid path, or missing actor cancels the transaction
        and leaves the level unchanged.
        The result has total, count, failed, succeeded, ok, partial=false, and items with index, name,
        level, and ok; a failed item and every processed item are also listed in error.details.items
        with the failing index. The level package is only marked dirty: save_requested=false,
        saved=false, dirty, and package are reported; call level_save to write the .umap.
        world is editor (default) or pie. The pie branch sends one runtime pie.set_property per
        key in values (limit 1000 writes), is not atomic, saves nothing, and adds saved=false,
        save_requested=false, runtime=true, and atomic=false to the batch envelope; each item
        reports applied, applied_count, and property_failures. pie_instance selects one world
        from pie_get_status.
        """
        invalid = _validate_item_keys(actors, ("name", "level", "component", "values"))
        if invalid is not None:
            return invalid
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            return _pie_set_properties_many(client, actors, pie_instance)
        return _unwrap(client.call(messages.LEVEL_SET_PROPERTIES_MANY, {"actors": actors}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_group_actors(actors: list[dict[str, Any]]) -> dict[str, Any]:
        """Group actors in one loaded level.

        actors is [{name, level?}], from 2 to 100. They must share a level.
        GroupingInactive means the editor grouping option is off. This does not turn it on.
        ActorsNotInSameLevel, ActorNotMovable, and LevelLocked reject the group.
        The result is the new group actor.
        """
        return _unwrap(client.call(messages.LEVEL_GROUP_ACTORS, {"actors": actors}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_ungroup_actors(actors: list[dict[str, Any]]) -> dict[str, Any]:
        """Disband the groups that these actors belong to.

        actors is [{name, level?}], from 1 to 100. NotInGroup means none of them are grouped.
        """
        return _unwrap(client.call(messages.LEVEL_UNGROUP_ACTORS, {"actors": actors}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_snap_actors(actors: list[dict[str, Any]], mode: str) -> dict[str, Any]:
        """Snap actor locations in one undo transaction.

        mode is grid or floor. grid uses the editor translation grid. GridDisabled means that grid is off.
        floor drops each actor onto the first WorldStatic surface below its bounds. NoSurface means a miss.
        actors is [{name, level?}], from 1 to 100. Any invalid actor leaves every actor unchanged.
        """
        return _unwrap(client.call(messages.LEVEL_SNAP_ACTORS, {"actors": actors, "mode": mode}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_align_actors(
        actors: list[dict[str, Any]],
        axis: str,
        mode: str,
        target: Optional[dict[str, str]] = None,
    ) -> dict[str, Any]:
        """Align actor bounds on one axis in one undo transaction.

        axis is x, y, or z. mode is min, center, or max.
        Without target, the first actor is the reference and at least two actors are required.
        target is {name, level?}. Only location on that axis changes.
        """
        params: dict[str, Any] = {"actors": actors, "axis": axis, "mode": mode}
        if target is not None:
            params["target"] = target
        return _unwrap(client.call(messages.LEVEL_ALIGN_ACTORS, params))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_replace_actors(actors: list[dict[str, Any]], class_name: str) -> dict[str, Any]:
        """Replace actors with a class or Blueprint, keeping the editor replace behavior.

        class_name matches level_spawn_actor. actors is [{name, level?}], from 1 to 100.
        World Settings and brushes return ActorNotReplaceable. The new actors keep the old object names.
        """
        return _unwrap(
            client.call(messages.LEVEL_REPLACE_ACTORS, {"actors": actors, "class": class_name})
        )

    @mcp.tool()
    def level_set_tags(name: str, tags: list[str], level: str = "") -> dict[str, Any]:
        """Replace one actor's tags.

        An empty tags list clears them. level is required when the object name is not unique.
        """
        return _unwrap(client.call(messages.LEVEL_SET_TAGS, {"name": name, "level": level, "tags": tags}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_destroy_actors(
        actors: list[dict[str, Any]],
        ignore_missing: bool = False,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Delete actors in one undo transaction, or in a play world per item.

        actors is [{name, level?}], from 1 to 100. Any undeletable actor leaves every actor in place.
        ignore_missing defaults to false: a missing actor fails the whole batch. Pass true to list
        missing actors in missing and destroy the rest. The rejection rules match level_destroy_actor.
        The envelope reports ok (all requested actors destroyed and none missing), total, count,
        succeeded, failed_count, missing_count, partial, save_requested=false, saved=false, dirty,
        and package; the level is only marked dirty until level_save.
        world is editor (default) or pie. The pie branch destroys runtime actors item by item with
        no transaction; its envelope reports destroyed_count, missing_count, failed_count, and items.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            pie_params: dict[str, Any] = {
                "actors": [
                    {"name": item.get("name", ""), "level": item.get("level", "")}
                    for item in actors
                ],
                "ignore_missing": ignore_missing,
            }
            pie_params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_DESTROY_ACTORS, pie_params))
        return _unwrap(
            client.call(
                messages.LEVEL_DESTROY_ACTORS,
                {"actors": actors, "ignore_missing": ignore_missing},
            )
        )

    @mcp.tool()
    def level_list_foliage(
        level: str = "",
        foliage_type: str = "",
        offset: int = 0,
        limit: int = 50,
        type_offset: int = 0,
        type_limit: int = 50,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List foliage types in one loaded level.

        level empty uses the current level. types is sorted by foliage type path and paged by
        type_offset/type_limit (default 50, max 500; 0 means 500; negative values return
        InvalidRequest). Each type has foliage_type, name, and count. types_total is the full
        type count, type_count is the same full count, and
        types_offset/types_limit/types_count/types_truncated describe the type page. Without
        foliage_type, the top-level total/offset/limit/count/truncated mirror the type page.
        When foliage_type is set, instances includes index, location, rotation, and scale;
        index is absolute within that foliage type. offset and limit page those instances
        (max 500; 0 means 500) and the top-level total/offset/limit/count/truncated describe the
        instance page. fields projects the types and instances rows (["*"] is accepted).
        """
        invalid = _page_error(offset, limit, 500) or _page_error(
            type_offset, type_limit, 500, offset_key="type_offset", limit_key="type_limit"
        )
        if invalid is not None:
            return invalid
        result = _unwrap(
            client.call(
                messages.LEVEL_LIST_FOLIAGE,
                {
                    "level": level,
                    "foliage_type": foliage_type,
                    "offset": offset,
                    "limit": limit,
                    "type_offset": type_offset,
                    "type_limit": type_limit,
                },
            )
        )
        for key in ("types", "instances"):
            field_error = _apply_row_fields(result, key, fields)
            if field_error is not None:
                return field_error
        return result

    @mcp.tool()
    def level_add_foliage(
        foliage_type: str,
        instances: list[dict[str, Any]],
        level: str = "",
    ) -> dict[str, Any]:
        """Add foliage instances to one loaded level.

        foliage_type is a Foliage Type asset. instances is [{location, rotation?, scale?}], from 1 to 100.
        location, rotation, and scale use the same objects as actor transforms. A missing foliage actor is created.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_ADD_FOLIAGE,
                {"foliage_type": foliage_type, "instances": instances, "level": level},
            )
        )

    @mcp.tool()
    def level_remove_foliage(foliage_type: str, indices: list[int], level: str = "") -> dict[str, Any]:
        """Remove foliage instances by index.

        indices comes from level_list_foliage and holds 1 to 100 values. FoliageNotFound means that type is not painted here.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_REMOVE_FOLIAGE,
                {"foliage_type": foliage_type, "indices": indices, "level": level},
            )
        )

    @mcp.tool()
    def level_set_mesh(name: str, mesh: str, level: str = "", component: str = "") -> dict[str, Any]:
        """Assign a static mesh to one component.

        component empty uses the actor's first static mesh component. WrongAssetType means the asset is not a Static Mesh.
        """
        return _unwrap(
            client.call(messages.LEVEL_SET_MESH, {"name": name, "mesh": mesh, "level": level, "component": component})
        )

    @mcp.tool()
    def level_set_material(
        name: str,
        material: str,
        index: int = 0,
        level: str = "",
        component: str = "",
    ) -> dict[str, Any]:
        """Assign a material to a mesh slot or a decal.

        index is the material slot. Decal components ignore it. component empty uses the first static mesh, otherwise the first decal.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_SET_MATERIAL,
                {"name": name, "material": material, "index": index, "level": level, "component": component},
            )
        )

    @mcp.tool()
    def level_get_collision(
        name: str,
        level: str = "",
        component: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read a component collision profile, enabled mode, and channel responses.

        component empty uses the root primitive. enabled is no_collision, query, physics, or query_and_physics.
        world is editor (default) or pie; the pie read describes the runtime component.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            params: dict[str, Any] = {
                "name": name,
                "level": level,
                "component": component,
            }
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_COLLISION, params))
        return _unwrap(client.call(messages.LEVEL_GET_COLLISION, {"name": name, "level": level, "component": component}))

    @mcp.tool()
    def level_set_collision(
        name: str,
        level: str = "",
        component: str = "",
        profile: Optional[str] = None,
        collision_enabled: Optional[str] = None,
        responses: Optional[dict[str, str]] = None,
    ) -> dict[str, Any]:
        """Set a component collision profile, collision enabled mode, or channel responses.

        collision_enabled is no_collision, query, physics, or query_and_physics.
        responses keys are visibility, camera, world_static, world_dynamic, pawn, physics_body, vehicle, or destructible.
        Values are ignore, overlap, or block. At least one of profile, collision_enabled, or responses is required.
        """
        params: dict[str, Any] = {"name": name, "level": level, "component": component}
        if profile is not None:
            params["profile"] = profile
        if collision_enabled is not None:
            params["enabled"] = collision_enabled
        if responses is not None:
            params["responses"] = responses
        return _unwrap(client.call(messages.LEVEL_SET_COLLISION, params))

    @mcp.tool()
    def level_get_mobility(name: str, level: str = "", component: str = "") -> dict[str, Any]:
        """Read Static, Stationary, or Movable on a scene component.

        component empty uses the root component. MobilityUnavailable means there is no scene component.
        """
        return _unwrap(client.call(messages.LEVEL_GET_MOBILITY, {"name": name, "level": level, "component": component}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_set_mobility(
        mobility: str,
        name: str = "",
        level: str = "",
        component: str = "",
        actors: Optional[list[dict[str, Any]]] = None,
    ) -> dict[str, Any]:
        """Set Static, Stationary, or Movable.

        Pass actors [{name, level?}] for up to 100 actors, or name for one actor, but not both.
        component empty uses each root.
        """
        if bool(name) == (actors is not None):
            return _error("InvalidRequest", "pass name or actors, not both")
        params: dict[str, Any] = {"mobility": mobility, "name": name, "level": level, "component": component}
        if actors is not None:
            params["actors"] = actors
        return _unwrap(client.call(messages.LEVEL_SET_MOBILITY, params))

    @mcp.tool()
    def level_get_pivot(name: str, level: str = "") -> dict[str, Any]:
        """Read an actor's editor pivot offset.

        offset is relative to the actor. location is the unchanged world position.
        """
        return _unwrap(client.call(messages.LEVEL_GET_PIVOT, {"name": name, "level": level}))

    @mcp.tool()
    def level_set_pivot(name: str, pivot_offset: dict[str, float], level: str = "") -> dict[str, Any]:
        """Set an actor's editor pivot offset without moving its world location.

        pivot_offset is {x, y, z} in actor space.
        """
        return _unwrap(client.call(messages.LEVEL_SET_PIVOT, {"name": name, "level": level, "offset": pivot_offset}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_merge_meshes(
        actors: list[dict[str, Any]],
        path: str,
        timeout: float = 300.0,
    ) -> dict[str, Any]:
        """Merge static mesh actors into one static mesh asset.

        actors is [{name, level?}], from 2 to 100. path is a /Game package. Source actors stay in the level.
        The asset is not saved. MergeFailed means no mesh was created. timeout: seconds to wait.
        """
        return _unwrap(
            client.call(messages.LEVEL_MERGE_MESHES, {"actors": actors, "path": path}, timeout=timeout)
        )

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_set_folder(actors: list[dict[str, Any]], folder: str, recursive: bool = False) -> dict[str, Any]:
        """Move actors into an outliner folder, or clear the folder when folder is empty.

        actors is [{name, level?}], from 1 to 100. recursive also moves attached children.
        """
        return _unwrap(client.call(messages.LEVEL_SET_FOLDER, {"actors": actors, "folder": folder, "recursive": recursive}))
