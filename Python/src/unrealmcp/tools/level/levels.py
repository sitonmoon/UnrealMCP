"""Current level, level assets, streaming, world settings, and HLOD."""

from __future__ import annotations

import time
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, call_many as _call_many, error_response as _error, instance_params as _instance_params, page_error as _page_error, page_window as _page_window, unwrap as _unwrap, validate_item_keys as _validate_item_keys, validate_world as _validate_world
from unrealmcp.tools import _validation as _v
from unrealmcp.tools.level._shared import (
    LEVEL_ASSET_DEFAULT_FIELDS as _LEVEL_ASSET_DEFAULT_FIELDS,
    LEVEL_ASSET_FIELDS as _LEVEL_ASSET_FIELDS,
    checkout_built_data as _checkout_built_data,
    current_level_payload as _current_level_payload,
    find_loaded_level as _find_loaded_level,
    level_package as _level_package,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def level_get_current(
        streaming_offset: int = 0,
        streaming_limit: int = 50,
        levels_offset: int = 0,
        levels_limit: int = 50,
    ) -> dict[str, Any]:
        """Describe the map open in the Unreal Editor.

        Returns the persistent map package, the Levels panel current level, and each loaded
        level's visibility, dirty flag, and actor count. levels is sorted by package and paged
        by levels_offset/levels_limit (default 50, max 2000; 0 means the hard cap) with
        levels_total, levels_count, and levels_truncated. Unloaded streaming levels are omitted
        from levels. Each level row reports has_level_script and, when present, the level_script
        object path that the Blueprint tools can edit.
        world_composition is true on a World Composition map, and world_root is its tile folder.
        streaming lists streaming references including unloaded ones, sorted by package and paged
        by streaming_offset/streaming_limit (default 50, max 2000; 0 means the hard cap).
        streaming_total, streaming_offset, streaming_limit, streaming_count, and
        streaming_truncated describe the page. On a composition map streaming lists tiles. Each
        tile has package, loaded, visible, is_current, is_locked, position, parent, layer,
        streaming_distance, and distance_streaming.
        Negative offsets or limits return InvalidRequest.
        """
        invalid = _page_error(
            levels_offset, levels_limit, 2000, offset_key="levels_offset", limit_key="levels_limit"
        ) or _page_error(
            streaming_offset,
            streaming_limit,
            2000,
            offset_key="streaming_offset",
            limit_key="streaming_limit",
        )
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.LEVEL_GET_CURRENT,
                {
                    "streaming_offset": streaming_offset,
                    "streaming_limit": streaming_limit,
                    "levels_offset": levels_offset,
                    "levels_limit": levels_limit,
                },
            )
        )

    @mcp.tool()
    def level_save(
        level: str = "", timeout: float = 180.0, checkout_related: bool = True
    ) -> dict[str, Any]:
        """Save dirty loaded levels in the open editor world.

        level: empty saves every dirty loaded level. A package path saves only that loaded level.
        Checks out the .umap through source control, then saves it. Saving a level also writes its
        <Map>_BuiltData.uasset when that package is dirty, so checkout_related (default true) also
        checks out the target level's and the persistent level's dirty MapBuildData packages before
        saving. The result reports checked_out_packages and built_data_packages; with
        checkout_related=false only the .umap is checked out (the engine may then prompt for the
        BuiltData checkout).
        One failing level does not stop the others: failed entries carry package/code/message, and
        the result adds saved (true when every dirty level was written), saved_packages, saved_count,
        failed_count, and dirty.
        An untitled level that has never been saved fails with LevelNotOnDisk. Use level_create for a new map.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_SAVE,
                {"level": level, "checkout_related": checkout_related},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_open(
        path: str,
        save_dirty: bool = False,
        reload: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Open an existing map as the editor's current world.

        path: /Game/Maps/Foo or /Game/Maps/Foo.Foo.
        save_dirty: when false, unsaved loaded levels fail with LevelDirty. When true, those
        levels are saved first. An untitled dirty level still fails.
        reload: when false (default) and the requested map is already current, returns at once
        with reloaded false and keeps unsaved changes. Pass true to reload from disk.
        Does not show a save dialog. PIE and an in-progress editor build are rejected.
        previous_map is the map that was open before the call; pass it back to level_open to
        restore the original editor state.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_OPEN,
                {"path": path, "save_dirty": save_dirty, "reload": reload},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_create(
        path: str,
        save_dirty: bool = False,
        template: str = "",
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Create a map under /Game, save the .umap, and open it.

        path: /Game/Maps/Foo. Fails with AssetExists when that package already exists.
        template: empty creates a blank map. A World package such as /Game/Maps/Base copies its
        actors and level script into the new map through UEditorLoadingAndSavingUtils::NewMapFromTemplate.
        TemplateNotFound means the template asset is missing; WrongAssetType means it is not a World.
        save_dirty behaves like level_open. The new file is marked for add in source control.
        timeout: seconds to wait. previous_map is the map that was open before the call; pass it
        back to level_open to restore the original editor state. A failed create restores the
        previous map file.
        """
        params: dict[str, Any] = {"path": path, "save_dirty": save_dirty}
        if template:
            params["template"] = template
        return _unwrap(client.call(messages.LEVEL_CREATE, params, timeout=timeout))

    @mcp.tool()
    def level_list(
        path: str = "/Game",
        query: str = "",
        recursive: bool = True,
        include_open_state: bool = True,
        offset: int = 0,
        limit: int = 50,
        fields: Optional[list[str]] = None,
        timeout: float = 60.0,
    ) -> dict[str, Any]:
        """List World assets without opening them.

        path is the content prefix, such as /Game or /Game/Maps. query matches the asset name
        or package path and accepts * and ? wildcards. recursive includes subfolders.
        offset/limit page the rows (limit defaults to 50, max 500, 0 means 500); negative values
        return InvalidRequest. Rows are sorted by object path and carry package, name,
        object_path, package_path, class, is_open, is_loaded, is_current, is_dirty, and
        is_streaming. include_open_state (default true) reads the open world to fill those flags;
        false skips that read and returns false for them, which is faster on large World
        Composition maps. fields projects row keys
        (default package, name, is_open, is_current; ["*"] adds object_path, package_path,
        class, is_dirty, is_loaded, is_streaming).
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        page_offset, page_limit = _page_window(offset, limit, 500)
        search = _unwrap(
            client.call(
                messages.ASSET_SEARCH,
                {
                    "path": path,
                    "class": "World",
                    "query": query,
                    "recursive": recursive,
                    "offset": page_offset,
                    "limit": page_limit,
                    "fields": [
                        "object_path",
                        "package_name",
                        "package_path",
                        "asset_name",
                        "class",
                    ],
                },
                timeout=timeout,
            )
        )
        rows, search_error = _asset_search_rows(search)
        if search_error is not None:
            return search_error

        current = (
            _current_level_payload(client, timeout=timeout)
            if include_open_state
            else {}
        )
        loaded: dict[str, dict[str, Any]] = {}
        for row in current.get("levels") or []:
            if isinstance(row, dict) and row.get("package"):
                loaded[row["package"]] = row
        streaming = {
            row["package"]
            for row in current.get("streaming") or []
            if isinstance(row, dict) and row.get("package")
        }
        current_level = current.get("current_level") or ""

        levels: list[dict[str, Any]] = []
        for row in rows:
            if not isinstance(row, dict):
                continue
            package = row.get("package_name") or _level_package(row.get("object_path", ""))
            level_row = loaded.get(package) or {}
            levels.append(
                {
                    "package": package,
                    "name": row.get("asset_name") or package.rsplit("/", 1)[-1],
                    "object_path": row.get("object_path", ""),
                    "package_path": row.get("package_path")
                    or package.rsplit("/", 1)[0],
                    "class": row.get("class", ""),
                    "is_open": package in loaded,
                    "is_loaded": package in loaded,
                    "is_current": package == current_level,
                    "is_dirty": bool(level_row.get("is_dirty", False)),
                    "is_streaming": package in streaming,
                }
            )

        payload: dict[str, Any] = {
            "path": path,
            "query": query,
            "recursive": recursive,
            "include_open_state": include_open_state,
            "open_map": current.get("map_package", ""),
            "current_level": current_level,
            "levels": levels,
            "total": search.get("total", len(levels)),
            "total_exact": search.get("total_exact", True),
            "offset": search.get("offset", page_offset),
            "limit": page_limit,
            "count": len(levels),
            "truncated": search.get(
                "truncated", bool(search.get("total", len(levels)) > page_offset + len(levels))
            ),
            "scanned_assets": search.get("scanned_assets", 0),
            "scan_truncated": search.get("scan_truncated", False),
            "stopped_reason": search.get("stopped_reason", ""),
            "elapsed_ms": search.get("elapsed_ms", 0),
        }
        projection = list(fields) if fields else list(_LEVEL_ASSET_DEFAULT_FIELDS)
        invalid_fields = _apply_row_fields(
            payload, "levels", projection, allowed=_LEVEL_ASSET_FIELDS
        )
        if invalid_fields is not None:
            return invalid_fields
        return payload

    @mcp.tool()
    def level_duplicate(
        source: str,
        destination: str,
        open: bool = False,
        include_streaming: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Copy one World asset to a new package path.

        source and destination are /Game map paths such as /Game/Maps/Base and
        /Game/Maps/Copy. The source is not changed and the copy is saved by the asset tool.
        The source must be a World and must not be open in the editor (level_in_use returns
        LevelInUse); save or close dirty maps first. When the destination's <Map>_BuiltData
        exists it is checked out too and reported in related_packages.
        include_streaming=true copies the source's World dependencies (streaming sublevels) into
        <destination>_Streaming and repoints the copy; it is only supported on non-composition
        maps and requires the current editor world to have no dirty levels (it opens the copy to
        repoint, then restores the previous map unless open=true). Nested streaming levels are
        not copied recursively and are reported in nested_streaming. This path is not atomic: on
        failure, created copies are listed in error.details.created for manual cleanup.
        open=true opens the copy as the current world after it is created; if that fails the
        copy still exists and open_error explains why. Nothing is submitted to source control.
        """
        plan = _unwrap(
            client.call(
                messages.ASSET_GET_DELETE_PLAN,
                {"path": source, "max_depth": 1, "limit": 1},
                timeout=timeout,
            )
        )
        if "error" in plan:
            return plan
        if not plan.get("is_level"):
            return _error(
                "WrongAssetType",
                f"'{source}' is not a World asset",
                {"parameter": "source", "path": source},
            )
        if plan.get("level_in_use"):
            return _error(
                "LevelInUse",
                f"'{source}' is open in the editor; save and close it before duplicating",
                {"parameter": "source", "path": source},
            )

        source_package = _level_package(source)
        previous_map = ""
        source_streaming: list[str] = []
        if include_streaming:
            current = _current_level_payload(client, timeout=timeout)
            if current.get("world_composition"):
                return _error(
                    "UnsupportedOnComposition",
                    "include_streaming is not supported on World Composition maps",
                    {"parameter": "include_streaming"},
                )
            previous_map = current.get("map_package", "")
            if any(row.get("is_dirty") for row in current.get("levels") or []):
                return _error(
                    "LevelDirty",
                    "save dirty levels before duplicating with include_streaming",
                    {"hint": "Use level_save or level_open(save_dirty=true) first."},
                )
            report = _unwrap(
                client.call(
                    messages.ASSET_GET_REFERENCE_REPORT,
                    {
                        "path": source,
                        "direction": "dependencies",
                        "max_depth": 1,
                        "ignore_labels": True,
                        "limit": 200,
                        "check_missing": False,
                        "fields": ["package_name", "class"],
                    },
                    timeout=timeout,
                )
            )
            if "error" in report:
                return report
            for row in report.get("referencers") or []:
                package = row.get("package_name", "")
                class_name = str(row.get("class", "")).split(".")[-1]
                if package and package != source_package and class_name == "World":
                    if package not in source_streaming:
                        source_streaming.append(package)
            source_streaming.sort()

        result = _unwrap(
            client.call(
                messages.ASSET_DUPLICATE,
                {"path": source, "destination": destination},
                timeout=timeout,
            )
        )
        if "error" in result:
            return result
        destination_path = result.get("destination") or destination
        destination_package = _level_package(destination_path)
        related = _checkout_built_data(client, destination_package, timeout=timeout)
        payload: dict[str, Any] = dict(result)
        payload.update(
            {
                "source": source,
                "destination": destination_path,
                "destination_package": destination_package,
                "opened": False,
                "related_packages": [related["package"]] if related.get("exists") else [],
                "built_data_packages": [related["package"]] if related.get("exists") else [],
            }
        )
        if related.get("exists"):
            payload["built_data_checkout"] = related
        if include_streaming and source_streaming:
            streaming_copies: list[dict[str, str]] = []
            nested_streaming: list[str] = []
            streaming_built_data: list[dict[str, Any]] = []
            base = f"{destination_package}_Streaming"
            for sub_package in source_streaming:
                short_name = sub_package.rsplit("/", 1)[-1]
                target = f"{base}/{short_name}"
                for suffix in range(1, 100):
                    exists = _unwrap(
                        client.call(
                            messages.ASSET_EXISTS,
                            {"path": target},
                            timeout=timeout,
                        )
                    )
                    if not exists.get("exists"):
                        break
                    target = f"{base}/{short_name}_{suffix}"
                copied = _unwrap(
                    client.call(
                        messages.ASSET_DUPLICATE,
                        {"path": sub_package, "destination": target},
                        timeout=timeout,
                    )
                )
                if "error" in copied:
                    payload.update(
                        {
                            "ok": False,
                            "streaming_error": copied["error"],
                            "created": [row["target"] for row in streaming_copies],
                        }
                    )
                    return payload
                streaming_copies.append({"source": sub_package, "target": target})
                built = _checkout_built_data(client, target, timeout=timeout)
                if built.get("exists"):
                    streaming_built_data.append(built)
                try:
                    nested = _unwrap(
                        client.call(
                            messages.ASSET_GET_REFERENCE_REPORT,
                            {
                                "path": sub_package,
                                "direction": "dependencies",
                                "max_depth": 1,
                                "ignore_labels": True,
                                "limit": 50,
                                "check_missing": False,
                                "fields": ["package_name", "class"],
                            },
                            timeout=timeout,
                        )
                    )
                except Exception:
                    nested = {}
                if isinstance(nested, dict) and "error" not in nested:
                    for row in nested.get("referencers") or []:
                        package = row.get("package_name", "")
                        class_name = str(row.get("class", "")).split(".")[-1]
                        if (
                            package
                            and class_name == "World"
                            and package != sub_package
                            and package != source_package
                            and package not in source_streaming
                            and package not in nested_streaming
                        ):
                            nested_streaming.append(package)

            opened = _unwrap(
                client.call(
                    messages.LEVEL_OPEN,
                    {"path": destination_package, "save_dirty": False, "reload": False},
                    timeout=timeout,
                )
            )
            if "error" in opened:
                payload.update(
                    {
                        "open_error": opened["error"],
                        "created": [row["target"] for row in streaming_copies],
                    }
                )
                return payload

            repointed: list[dict[str, Any]] = []
            repoint_failed: list[dict[str, Any]] = []
            for pair in streaming_copies:
                repoint = _unwrap(
                    client.call(
                        messages.LEVEL_REPOINT_STREAMING,
                        {"level": pair["source"], "path": pair["target"]},
                        timeout=timeout,
                    )
                )
                if "error" in repoint:
                    repoint_failed.append({**pair, "error": repoint["error"]})
                else:
                    repointed.append(repoint)

            saved = _unwrap(
                client.call(
                    messages.LEVEL_SAVE,
                    {"level": destination_package, "checkout_related": True},
                    timeout=timeout,
                )
            )
            payload.update(
                {
                    "streaming_source": source_streaming,
                    "streaming_copies": streaming_copies,
                    "streaming_built_data": streaming_built_data,
                    "streaming_repointed": len(repointed),
                    "streaming_failed": repoint_failed,
                    "nested_streaming": nested_streaming,
                    "saved": bool(saved.get("saved", False)) if "error" not in saved else False,
                }
            )
            if "error" in saved:
                payload["save_error"] = saved["error"]
            if open:
                payload["opened"] = True
            elif previous_map:
                restored = _unwrap(
                    client.call(
                        messages.LEVEL_OPEN,
                        {"path": previous_map, "save_dirty": False, "reload": False},
                        timeout=timeout,
                    )
                )
                if "error" in restored:
                    payload["restore_error"] = restored["error"]
                    payload["opened"] = True
                else:
                    payload["restored_map"] = previous_map
            return payload
        if open:
            opened = _unwrap(
                client.call(
                    messages.LEVEL_OPEN,
                    {"path": destination_package, "save_dirty": False, "reload": False},
                    timeout=timeout,
                )
            )
            if "error" in opened:
                payload["open_error"] = opened["error"]
            else:
                payload["opened"] = True
        return payload

    @mcp.tool()
    def level_move(
        source: str,
        destination: str = "",
        new_name: str = "",
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Move or rename one World asset. Provide destination or new_name, not both.

        source is /Game/Maps/Old; destination is /Game/NewFolder/Map or the same folder with a
        new name through new_name. The source must be a World and must not be open in the editor
        (LevelInUse); save and close it first. The asset tool checks out and rewrites referencers
        and may leave a redirector; nothing is submitted. When the new <Map>_BuiltData exists it
        is checked out too and reported in related_packages. This does not edit streaming
        references inside other maps beyond the asset redirector.
        """
        if bool(destination) == bool(new_name):
            return _error(
                "InvalidRequest",
                "provide destination or new_name, not both",
                {"parameter": "destination/new_name", "allowed": ["destination", "new_name"]},
            )
        plan = _unwrap(
            client.call(
                messages.ASSET_GET_DELETE_PLAN,
                {"path": source, "max_depth": 1, "limit": 1},
                timeout=timeout,
            )
        )
        if "error" in plan:
            return plan
        if not plan.get("is_level"):
            return _error(
                "WrongAssetType",
                f"'{source}' is not a World asset",
                {"parameter": "source", "path": source},
            )
        if plan.get("level_in_use"):
            return _error(
                "LevelInUse",
                f"'{source}' is open in the editor; open another map before moving it",
                {"parameter": "source", "path": source},
            )

        if destination:
            result = _unwrap(
                client.call(
                    messages.ASSET_MOVE,
                    {"path": source, "destination": destination},
                    timeout=timeout,
                )
            )
        else:
            result = _unwrap(
                client.call(
                    messages.ASSET_RENAME,
                    {"path": source, "new_name": new_name},
                    timeout=timeout,
                )
            )
        if "error" in result:
            return result
        destination_path = result.get("destination") or destination or ""
        destination_package = _level_package(destination_path)
        related = _checkout_built_data(client, destination_package, timeout=timeout)
        payload: dict[str, Any] = dict(result)
        payload.update(
            {
                "source": source,
                "destination": destination_path,
                "destination_package": destination_package,
                "related_packages": [related["package"]] if related.get("exists") else [],
                "built_data_packages": [related["package"]] if related.get("exists") else [],
            }
        )
        if related.get("exists"):
            payload["built_data_checkout"] = related
        return payload

    @mcp.tool()
    def level_load_streaming(level: str, timeout: float = 180.0) -> dict[str, Any]:
        """Load one streaming level that is already referenced by the open world.

        level is the streaming package, such as /Game/Maps/Sub. An already loaded level returns its current state.
        On a World Composition map, level is a tile under world_root. A tile outside the editable area
        is loaded but not shown. LOD packages return LodTileNotSupported. This does not save.
        Loading a composition tile clears the editor undo buffer.
        """
        return _unwrap(client.call(messages.LEVEL_LOAD_STREAMING, {"level": level}, timeout=timeout))

    @mcp.tool()
    def level_unload_streaming(
        level: str, fallback: str = "none", timeout: float = 180.0
    ) -> dict[str, Any]:
        """Unload one dynamic streaming level and keep its reference.

        Editor worlds keep streaming levels loaded for editing, so a loaded level returns UnloadNotSupported.
        fallback: none (default), hide, or remove. hide sets the editor visibility off; remove drops the
        streaming reference like level_remove_streaming. A used fallback returns ok with unloaded=false and
        fallback set, and remove includes removed=true.
        Always loaded levels return StreamingAlwaysLoaded while they are resident.
        In a game world, a level that is still loaded after the flush returns UnloadFailed.
        The persistent level cannot be unloaded. If the level is current, the persistent level becomes
        current first. On a World Composition map, this unloads the tile and keeps the .umap in the world
        root; fallback is not supported there. A locked loaded tile returns LevelLocked. Unloading a
        composition tile clears the editor undo buffer.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_UNLOAD_STREAMING,
                {"level": level, "fallback": fallback},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def level_add_streaming(
        path: str,
        streaming: str = "always_loaded",
        create: bool = False,
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add a streaming level to the open world.

        path is /Game/Maps/Sub; streaming is always_loaded or dynamic. create true makes and saves a blank map
        and marks it for add; create false adds an existing World. StreamingExists means it is already in the
        world and the add is rejected before the editor warning. The persistent map is marked dirty and not
        saved. On a World Composition map, path must be under world_root and dynamic, rotation, and scale are
        rejected; TileOutsideWorldRoot means the map is outside that folder.
        """
        params: dict[str, Any] = {"path": path, "streaming": streaming, "create": create}
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if scale is not None:
            params["scale"] = scale
        return _unwrap(client.call(messages.LEVEL_ADD_STREAMING, params, timeout=timeout))

    @mcp.tool()
    def level_remove_streaming(level: str, timeout: float = 180.0) -> dict[str, Any]:
        """Remove a streaming level reference from the open world.

        This does not delete the .umap. A locked level returns LevelLocked.
        Removing a loaded level clears the editor undo buffer. That is engine behavior.
        On a World Composition map, this unloads the tile and deletes the .umap. LOD packages stay on disk.
        A locked loaded tile returns LevelLocked.
        """
        return _unwrap(client.call(messages.LEVEL_REMOVE_STREAMING, {"level": level}, timeout=timeout))

    @mcp.tool()
    def level_set_current(level: str) -> dict[str, Any]:
        """Make one loaded level the Levels panel current level.

        level is the persistent map or a loaded streaming package.
        LevelNotLoaded means the streaming level still needs level_load_streaming.
        A locked level that cannot become current returns LevelLocked.
        """
        return _unwrap(client.call(messages.LEVEL_SET_CURRENT, {"level": level}))

    @mcp.tool()
    def level_set_level(
        level: str,
        visible: Optional[bool] = None,
        locked: Optional[bool] = None,
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        layer: Optional[str] = None,
        streaming_distance: Optional[int] = None,
        distance_streaming: Optional[bool] = None,
        parent: Optional[str] = None,
    ) -> dict[str, Any]:
        """Show, lock, or move one level in the open world.

        level is the persistent map, a loaded sublevel, or a World Composition tile.
        At least one field is required. visible and locked need a loaded level.
        location, rotation, and scale move a normal streaming level. Omitted components stay unchanged.
        On a World Composition map, location is the absolute tile position in centimeters, rounded to integers.
        layer, streaming_distance, distance_streaming, and parent edit that tile. An empty parent attaches it to the root.
        rotation and scale are rejected on a composition map. A tile outside the editable area cannot be shown.
        """
        params: dict[str, Any] = {"level": level}
        if visible is not None:
            params["visible"] = visible
        if locked is not None:
            params["locked"] = locked
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if scale is not None:
            params["scale"] = scale
        if layer is not None:
            params["layer"] = layer
        if streaming_distance is not None:
            params["streaming_distance"] = streaming_distance
        if distance_streaming is not None:
            params["distance_streaming"] = distance_streaming
        if parent is not None:
            params["parent"] = parent
        return _unwrap(client.call(messages.LEVEL_SET_LEVEL, params))

    @mcp.tool()
    def level_get_summary(
        level: str = "",
        top_classes: int = 20,
        include_components: bool = False,
        include_bounds: bool = False,
        include_level_classes: bool = False,
        include_package_size: bool = False,
        offset: int = 0,
        limit: int = 50,
        fields: Optional[list[str]] = None,
        max_actors: int = 200000,
        max_seconds: float = 15.0,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Summarize loaded levels: actor counts, class histogram, and optional components/bounds.

        level: empty covers every loaded level; a package or short name restricts the scan.
        top_classes keeps the N most common actor classes (1-100; 0 means every class up to
        500). include_components counts components per level and can be slow. include_bounds
        unions actor bounds. include_level_classes adds a class histogram per level row;
        include_package_size adds the .umap size. levels rows also report has_level_script/
        level_script. levels is paged by offset/limit (default 50, max 2000, 0 means 2000) and
        projected by fields. The scan is bounded by max_actors and max_seconds; when
        it stops early, total_exact is false, scan_truncated is true, and class counts are lower
        bounds. The result carries actors_total, actors_counted, classes_total, class_counts,
        levels_total/levels_count/levels_truncated, scanned_actors, stopped_reason, and
        elapsed_ms. Negative page values return InvalidRequest.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        if top_classes < 0 or top_classes > 100:
            return _error(
                "InvalidRequest",
                "top_classes must be between 0 and 100",
                {"parameter": "top_classes", "min": 0, "max": 100, "got": top_classes},
            )
        params: dict[str, Any] = {
            "level": level,
            "top_classes": top_classes,
            "include_components": include_components,
            "include_bounds": include_bounds,
            "include_level_classes": include_level_classes,
            "include_package_size": include_package_size,
            "offset": offset,
            "limit": limit,
            "max_actors": max_actors,
            "max_seconds": max_seconds,
        }
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_GET_SUMMARY, params, timeout=timeout))

    @mcp.tool()
    def level_get_references(
        path: str = "",
        level: str = "",
        direction: str = "dependencies",
        max_depth: int = 1,
        check_missing: bool = True,
        missing_limit: int = 2000,
        offset: int = 0,
        limit: int = 100,
        fields: Optional[list[str]] = None,
        max_seconds: float = 5.0,
        max_nodes: int = 20000,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Report the asset dependencies or referencers of one loaded level or map path.

        Provide path or level, not both; with neither, the currently open map is used. level
        matches an open level by package or short name; a package that is not loaded returns
        LevelNotFound. direction is dependencies (default) or referencers, max_depth is 1-3.
        check_missing (default true) marks dependency rows whose package is absent from disk and
        adds missing_count; missing_limit (default 2000, 0 means 20000) bounds those disk checks
        and missing_truncated reports a cap hit. rows are paged by offset/limit (default 100,
        max 2000, 0 means 2000); the scan is bounded by max_seconds and max_nodes. fields projects row keys; pass ["*"]
        for every key. The result includes target, level, items (rows), total, missing_count, and
        the reference-report summary fields.
        """
        if path and level:
            return _error(
                "InvalidRequest",
                "provide path or level, not both",
                {"parameter": "path/level", "allowed": ["path", "level"]},
            )
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        if direction not in ("dependencies", "referencers"):
            return _error(
                "InvalidRequest",
                "direction must be dependencies or referencers",
                {"parameter": "direction", "allowed": ["dependencies", "referencers"]},
            )
        if max_depth < 1 or max_depth > 3:
            return _error(
                "InvalidRequest",
                "max_depth must be between 1 and 3",
                {"parameter": "max_depth", "min": 1, "max": 3, "got": max_depth},
            )
        if missing_limit < 0 or missing_limit > 20000:
            return _error(
                "InvalidRequest",
                "missing_limit must be from 0 to 20000",
                {"parameter": "missing_limit", "min": 0, "max": 20000, "got": missing_limit},
            )

        target = path
        level_name = ""
        if level:
            row, _ = _find_loaded_level(client, level, timeout=timeout)
            if row is None:
                return _error(
                    "LevelNotFound",
                    f"Loaded level '{level}' was not found",
                    {"level": level, "hint": "Use level_get_current to see loaded levels."},
                )
            target = row.get("package", "")
            level_name = row.get("name", "")
        elif not target:
            current = _current_level_payload(client, timeout=timeout)
            target = current.get("map_package", "")
            level_name = current.get("map_name", "")
            if not target:
                return _error("NoEditorWorld", "No map is open in the editor")

        page_limit = 2000 if limit == 0 else limit
        params: dict[str, Any] = {
            "path": target,
            "direction": direction,
            "max_depth": max_depth,
            "ignore_labels": True,
            "check_missing": check_missing,
            "missing_limit": missing_limit,
            "offset": offset,
            "limit": page_limit,
            "max_seconds": max_seconds,
            "max_nodes": max_nodes,
        }
        if fields is not None:
            params["fields"] = fields
        report = _unwrap(client.call(messages.ASSET_GET_REFERENCE_REPORT, params, timeout=timeout))
        if "error" in report:
            return report
        payload: dict[str, Any] = dict(report)
        payload["target"] = target
        payload["level"] = level_name
        payload.setdefault("limit", page_limit)
        payload["items"] = payload.get("referencers") or []
        return payload

    @mcp.tool()
    def level_get_world_settings(include_properties: bool = False) -> dict[str, Any]:
        """Read the open world's World Settings actor.

        Returns name, level, and class. include_properties adds the reflected property JSON.
        """
        return _unwrap(
            client.call(messages.LEVEL_GET_WORLD_SETTINGS, {"include_properties": include_properties})
        )

    @mcp.tool()
    def level_set_world_settings(values: dict[str, Any]) -> dict[str, Any]:
        """Patch World Settings in one undo transaction.

        values uses the same JSON forms as level_set_properties. This marks the persistent level dirty and does not save.
        """
        return _unwrap(client.call(messages.LEVEL_SET_WORLD_SETTINGS, {"values": values}))

    @mcp.tool()
    def level_list_hlod(
        level: str = "",
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List HLOD clusters in loaded levels.

        Each item has name, level, lod_level, sub_actor_count, and mesh.
        Rows are sorted by (level, name); offset/limit page them (limit 0 = all, max 2000) and
        the result has total, offset, limit, count, truncated, and clusters_total. fields keeps
        only the named row fields.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {"level": level, "offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_HLOD, params))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_build_hlod(
        actors: Optional[list[dict[str, Any]]] = None,
        lod_level: int = 0,
        all: bool = False,
        timeout: float = 1800.0,
    ) -> dict[str, Any]:
        """Build one HLOD cluster, or run the full Build HLOD command for the open world.

        actors is [{name, level?}], from 1 to 100, and builds one cluster at lod_level.
        all=true instead runs FEditorBuildUtils BuildHierarchicalLOD for the whole world; actors
        must be empty. The full build is synchronous, can take minutes, and clears the editor
        undo buffer (undo_cleared=true). It returns HLODDisabled when World Settings has HLOD
        off, LevelHidden with the hidden streaming level packages (show them first), and
        HLODUnavailable/HLODBuildFailed when the build cannot run. Provide actors or all=true,
        not both; timeout defaults to 1800 seconds for the full build.
        """
        if all == bool(actors):
            return _error(
                "InvalidRequest",
                "provide actors or all=true, not both",
                {"parameter": "actors/all", "allowed": ["actors", "all"]},
            )
        if all:
            return _unwrap(client.call(messages.LEVEL_BUILD_HLOD_ALL, {}, timeout=timeout))
        return _unwrap(
            client.call(
                messages.LEVEL_BUILD_HLOD,
                {"actors": actors, "lod_level": lod_level},
            )
        )

    @mcp.tool()
    def level_remove_hlod(name: str, level: str = "") -> dict[str, Any]:
        """Delete one HLOD cluster actor."""
        return _unwrap(client.call(messages.LEVEL_REMOVE_HLOD, {"name": name, "level": level}))

    @mcp.tool()
    def level_list_streaming_volumes(
        offset: int = 0, limit: int = 0, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """List level streaming volumes in loaded levels.

        Each volume includes streaming_levels, the packages it currently loads.
        Rows are sorted by (level, name); offset/limit page them (limit 0 = all, max 2000) and
        the result has total, offset, limit, count, truncated, and volumes_total. fields keeps
        only the named row fields.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_STREAMING_VOLUMES, params))

    @mcp.tool()
    def level_set_streaming_volumes(level: str, volumes: list[dict[str, Any]]) -> dict[str, Any]:
        """Replace the streaming volumes bound to one loaded streaming level.

        volumes is [{name, level?}], up to 100. An empty list clears the binding. The persistent level is rejected.
        A World Composition tile must already be loaded. LevelNotLoaded means the streaming level is not in memory.
        """
        return _unwrap(client.call(messages.LEVEL_SET_STREAMING_VOLUMES, {"level": level, "volumes": volumes}))

    @mcp.tool()
    def level_get_world_origin() -> dict[str, Any]:
        """Read the world origin in integer centimeters and whether origin rebasing is enabled."""
        return _unwrap(client.call(messages.LEVEL_GET_WORLD_ORIGIN))

    @_v.param_rules(origin=_v.ObjectKeys(("x", "y", "z"), required=("x", "y", "z")))
    @mcp.tool()
    def level_set_world_origin(origin: dict[str, int]) -> dict[str, Any]:
        """Move the world origin to an absolute integer centimeter position.

        origin is {x, y, z}. OriginRebasingDisabled means rebasing is off. Actor world locations shift with the origin.
        This does not stream additional levels.
        """
        return _unwrap(client.call(messages.LEVEL_SET_WORLD_ORIGIN, {"origin": origin}))

    @mcp.tool()
    def level_get_post_process(name: str, level: str = "") -> dict[str, Any]:
        """Read exposure, color, and depth of field on a post process volume.

        exposure has bias, min_brightness, and max_brightness. color has saturation, contrast, and gain.
        dof has focal_distance, focal_region, scale, near_transition, far_transition, and fstop.
        Each group also reports which overrides are enabled. PostProcessNotFound means the actor is not a post process volume.
        """
        return _unwrap(client.call(messages.LEVEL_GET_POST_PROCESS, {"name": name, "level": level}))

    @mcp.tool()
    def level_set_post_process(
        name: str,
        level: str = "",
        enabled: Optional[bool] = None,
        unbound: Optional[bool] = None,
        blend_weight: Optional[float] = None,
        priority: Optional[float] = None,
        exposure: Optional[dict[str, Any]] = None,
        color: Optional[dict[str, Any]] = None,
        dof: Optional[dict[str, Any]] = None,
    ) -> dict[str, Any]:
        """Change post process fields that are provided and enable their overrides.

        blend_weight is from 0 to 1. color values are {x, y, z, w}; w defaults to 1.
        """
        params: dict[str, Any] = {"name": name, "level": level}
        if enabled is not None:
            params["enabled"] = enabled
        if unbound is not None:
            params["unbound"] = unbound
        if blend_weight is not None:
            params["blend_weight"] = blend_weight
        if priority is not None:
            params["priority"] = priority
        if exposure is not None:
            params["exposure"] = exposure
        if color is not None:
            params["color"] = color
        if dof is not None:
            params["dof"] = dof
        return _unwrap(client.call(messages.LEVEL_SET_POST_PROCESS, params))

    @mcp.tool()
    def level_get_level_bounds(level: str = "", name: str = "") -> dict[str, Any]:
        """Read the level bounds actor in a loaded level.

        Returns center, extent, auto_update, and using_default. Without name, more than one bounds actor returns LevelBoundsAmbiguous.
        """
        return _unwrap(client.call(messages.LEVEL_GET_LEVEL_BOUNDS, {"level": level, "name": name}))

    @mcp.tool()
    def level_update_level_bounds(
        level: str = "",
        name: str = "",
        create: bool = False,
        auto_update: Optional[bool] = None,
    ) -> dict[str, Any]:
        """Recalculate level bounds. create spawns a bounds actor when the level has none.

        auto_update sets whether the bounds keep updating from actors. LevelBoundsAmbiguous means the level has more than one unnamed bounds actor.
        """
        params: dict[str, Any] = {"level": level, "name": name, "create": create}
        if auto_update is not None:
            params["auto_update"] = auto_update
        return _unwrap(client.call(messages.LEVEL_UPDATE_LEVEL_BOUNDS, params))
