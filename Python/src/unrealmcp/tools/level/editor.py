"""Viewport, selection, undo, folders/layers, bookmarks, traces, and captures."""

from __future__ import annotations

import math
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.capture import save_capture
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, call_many as _call_many, error_response as _error, instance_params as _instance_params, page_error as _page_error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, validate_world as _validate_world
from unrealmcp.tools import _validation as _v

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def level_get_selection(
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
        include_components: bool = False,
        component_offset: int = 0,
        component_limit: int = 0,
        component_fields: Optional[list[str]] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List selected actors in the level editor, or the play-world subset when world=pie.

        Does not mark a level dirty. Each actor uses the same identity fields as level_get_actor.
        Actors are sorted by object name so paging is stable. offset is 0-based and limit 0
        (default) means the 500-actor selection cap; negative values return InvalidRequest. The
        payload reports total, offset, limit, count, and truncated. fields projects actor keys
        (the default is all fields, and ["*"] is accepted). include_components adds the selected
        components page (component_offset/component_limit, limit 0 means 500) with component_fields
        projection; components rows carry actor and level. world is editor (default) or pie. A pie selection only includes selected actors
        that belong to the play world; pie_instance selects one world from pie_get_status.
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        invalid_component_page = _page_error(
            component_offset,
            component_limit,
            500,
            offset_key="component_offset",
            limit_key="component_limit",
        )
        if invalid_component_page is not None:
            return invalid_component_page
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        if include_components:
            if world == "pie":
                return _error(
                    "InvalidRequest",
                    "include_components is not supported for world=pie",
                    {"parameter": "include_components", "world": "pie"},
                )
            params["include_components"] = True
            params["component_offset"] = component_offset
            params["component_limit"] = component_limit
            if component_fields is not None:
                params["component_fields"] = component_fields
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_SELECTION, params))
        return _unwrap(client.call(messages.LEVEL_GET_SELECTION, params))

    @mcp.tool()
    def level_select(
        actors: Optional[list[dict[str, Any]]] = None,
        folder: Optional[str] = None,
        tag: Optional[str] = None,
        components: Optional[list[dict[str, Any]]] = None,
        level: str = "",
        recursive: bool = True,
        replace: bool = True,
        clear: bool = False,
    ) -> dict[str, Any]:
        """Select actors or components in the level editor by names, one folder, or one tag.

        Provide exactly one selector: actors, components, folder, tag, or clear=true.
        actors: [{name, level?}]. level is required when that object name exists in more than one loaded level.
        components: [{name, level?, component}] selects component object names; use
        level_get_selection(include_components=true) to read them back.
        folder may be empty to select the outliner root; recursive includes child folders.
        tag selects actors that carry that tag. level limits folder and tag selection to one loaded level.
        replace defaults to true and clears the selection first. clear also clears first and cannot be
        combined with folder, tag, or a non-empty actors/components list.
        An empty actors list with replace or clear empties the selection. Selection does not mark a level dirty.
        At most 500 actors or components. previous_actors and previous_count describe the selection
        before the call; pass previous_actors to level_select to restore it.
        FolderNotFound means no loaded actor is in that folder; TagNotFound means no loaded actor has that tag.
        """
        selectors = (
            (actors is not None)
            + (folder is not None)
            + (tag is not None)
            + (components is not None)
        )
        if clear:
            if folder is not None or tag is not None or actors or components:
                return _error(
                    "InvalidRequest",
                    "clear cannot be combined with folder, tag, actors, or components",
                    {"parameter": "clear"},
                )
        elif selectors != 1:
            return _error(
                "InvalidRequest",
                "provide exactly one of actors, components, folder, tag, or clear=true",
                {
                    "parameter": "actors/components/folder/tag",
                    "allowed": ["actors", "components", "folder", "tag", "clear"],
                },
            )
        if components is not None:
            if not components or len(components) > 500:
                return _error(
                    "InvalidRequest",
                    "components must contain 1 to 500 entries",
                    {"max_items": 500, "got": len(components)},
                )
            invalid_components = _validate_item_keys(
                components, ("name", "level", "component")
            )
            if invalid_components is not None:
                return invalid_components
            return _unwrap(
                client.call(
                    messages.LEVEL_SELECT_COMPONENTS,
                    {"components": components, "replace": replace},
                )
            )
        if folder is not None:
            return _unwrap(
                client.call(
                    messages.LEVEL_SELECT_FOLDER,
                    {"folder": folder, "level": level, "recursive": recursive, "replace": replace},
                )
            )
        if tag is not None:
            return _unwrap(
                client.call(
                    messages.LEVEL_SELECT_TAG,
                    {"tag": tag, "level": level, "replace": replace},
                )
            )
        params: dict[str, Any] = {"replace": replace, "clear": clear}
        if actors is not None:
            params["actors"] = actors
        return _unwrap(client.call(messages.LEVEL_SELECT, params))

    @mcp.tool()
    def level_get_viewport() -> dict[str, Any]:
        """Read the active level viewport camera.

        Returns location {x, y, z}, rotation {pitch, yaw, roll}, and fov.
        NoViewport means no level viewport is active.
        """
        return _unwrap(client.call(messages.LEVEL_GET_VIEWPORT))

    @mcp.tool()
    def level_set_viewport(
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        fov: Optional[float] = None,
        ortho_zoom: Optional[float] = None,
        ortho: Optional[bool] = None,
    ) -> dict[str, Any]:
        """Move the active level viewport camera.

        location is {x, y, z}. rotation is {pitch, yaw, roll}. fov is from 5 to 170.
        ortho_zoom is the orthographic zoom amount, greater than 0: larger values zoom out and
        smaller values zoom in. It only affects an orthographic viewport, and fov only affects
        a perspective one. ortho true switches to the top orthographic view, false switches to
        perspective; omitted keeps the current mode.
        At least one is required. Omitted fields stay unchanged. This does not mark a level dirty.
        """
        params: dict[str, Any] = {}
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        if fov is not None:
            params["fov"] = fov
        if ortho_zoom is not None:
            params["ortho_zoom"] = ortho_zoom
        if ortho is not None:
            params["ortho"] = ortho
        return _unwrap(client.call(messages.LEVEL_SET_VIEWPORT, params))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_focus_actors(
        actors: list[dict[str, Any]],
        distance: Optional[float] = None,
        yaw: Optional[float] = None,
        pitch: Optional[float] = None,
        fov: Optional[float] = None,
        padding: Optional[float] = None,
        restore: bool = False,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Frame one or more actors in the active level viewport, or point the pie camera.

        actors is [{name, level?}], from 1 to 100. This does not mark a level dirty.
        distance/yaw/pitch/fov override the default view around the first actor: distance is
        in centimeters and defaults to about twice the actor bounds; yaw defaults to 225 and
        pitch to -25. NoViewport means no level viewport is active.
        padding scales the framing. In an orthogonal viewport the zoom is fitted to all actors
        and padding defaults to 1.25; the view location and rotation are kept.
        world is editor (default) or pie. A pie focus spawns a transient camera and sets it as
        the view target; it accepts exactly one actor, rejects padding, and returns
        previous_view_target. restore=true (pie only) destroys that camera and restores the
        previous view target instead of focusing. Use level_capture(world="pie") for the image.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if world == "pie":
            if padding is not None:
                return _error(
                    "InvalidRequest",
                    "padding is not supported for world=pie",
                    {"parameter": "padding"},
                )
            if not restore and len(actors) != 1:
                return _error(
                    "InvalidRequest",
                    "world=pie focuses exactly one actor; pass restore=true to restore the camera",
                    {"parameter": "actors", "got": len(actors)},
                )
            params: dict[str, Any] = {"restore": restore}
            if not restore:
                params["name"] = actors[0].get("name", "")
                params["level"] = actors[0].get("level", "")
            if distance is not None:
                params["distance"] = distance
            if yaw is not None:
                params["yaw"] = yaw
            if pitch is not None:
                params["pitch"] = pitch
            if fov is not None:
                params["fov"] = fov
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_FOCUS_ACTOR, params))
        if restore:
            return _error(
                "InvalidRequest",
                "restore is only supported for world=pie",
                {"parameter": "restore"},
            )
        params = {"actors": actors}
        if distance is not None:
            params["distance"] = distance
        if yaw is not None:
            params["yaw"] = yaw
        if pitch is not None:
            params["pitch"] = pitch
        if fov is not None:
            params["fov"] = fov
        if padding is not None:
            params["padding"] = padding
        return _unwrap(client.call(messages.LEVEL_FOCUS_ACTORS, params))

    @mcp.tool()
    def level_list_folders(
        level: str = "",
        offset: int = 0,
        limit: int = 50,
        max_seconds: float = 15.0,
        max_actors: int = 200000,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List outliner folders in the loaded levels.

        Each item has folder, level, and actor_count. An empty folder is the outliner root.
        level limits the list to one loaded level. offset and limit match level_search_actors
        (limit defaults to 50, max 500; 0 means 500; negative values return InvalidRequest).
        max_seconds (default 15) and max_actors (default 200000) bound the actor scan;
        scanned_actors, max_actors, scan_truncated, stopped_reason, and elapsed_ms describe it,
        and the result includes total, offset, limit, count, truncated, and total_exact.
        fields projects folder rows (["*"] is accepted).
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        result = _unwrap(
            client.call(
                messages.LEVEL_LIST_FOLDERS,
                {
                    "level": level,
                    "offset": offset,
                    "limit": limit,
                    "max_seconds": max_seconds,
                    "max_actors": max_actors,
                },
            )
        )
        field_error = _apply_row_fields(
            result, "folders", fields, ("folder", "level", "actor_count")
        )
        return field_error if field_error is not None else result

    @mcp.tool()
    def level_list_layers(
        offset: int = 0, limit: int = 50, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """List editor layers in the open world.

        Each item has name, visible, and actor_count. Layers are sorted by name and paged by
        offset/limit (default 50, max 500; 0 means 500; negative values return InvalidRequest);
        total, offset, limit, count, and truncated describe the page, and actor_count is computed
        only for the returned page. fields projects row keys (name, visible, actor_count).
        """
        invalid = _page_error(offset, limit, 500)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_LAYERS, params))

    @mcp.tool()
    def level_set_layer(
        name: str,
        visible: Optional[bool] = None,
        create: bool = False,
        remove: bool = False,
    ) -> dict[str, Any]:
        """Show, create, or delete one editor layer.

        create true makes the layer when it is missing. remove true deletes the layer and keeps its actors.
        LayerNotFound means the layer is missing and create is false. At least one of visible, create, or remove is required.
        """
        params: dict[str, Any] = {"name": name, "create": create, "remove": remove}
        if visible is not None:
            params["visible"] = visible
        return _unwrap(client.call(messages.LEVEL_SET_LAYER, params))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_add_actors_to_layer(layer: str, actors: list[dict[str, Any]]) -> dict[str, Any]:
        """Add actors to an existing editor layer.

        actors is [{name, level?}], from 1 to 100. A locked level returns LevelLocked.
        """
        return _unwrap(client.call(messages.LEVEL_ADD_ACTORS_TO_LAYER, {"layer": layer, "actors": actors}))

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_remove_actors_from_layer(layer: str, actors: list[dict[str, Any]]) -> dict[str, Any]:
        """Remove actors from an editor layer without deleting the actors.

        actors is [{name, level?}], from 1 to 100.
        """
        return _unwrap(client.call(messages.LEVEL_REMOVE_ACTORS_FROM_LAYER, {"layer": layer, "actors": actors}))

    @mcp.tool()
    def level_get_undo() -> dict[str, Any]:
        """Read whether the editor can undo or redo, and the next action labels."""
        return _unwrap(client.call(messages.LEVEL_GET_UNDO))

    @mcp.tool()
    def level_undo() -> dict[str, Any]:
        """Undo the last editor transaction.

        NothingToUndo means the undo buffer is empty.
        """
        return _unwrap(client.call(messages.LEVEL_UNDO))

    @mcp.tool()
    def level_redo() -> dict[str, Any]:
        """Redo the last undone editor transaction.

        NothingToRedo means there is nothing to redo.
        """
        return _unwrap(client.call(messages.LEVEL_REDO))

    @mcp.tool()
    def level_trace(
        start: dict[str, float],
        end: dict[str, float],
        channel: str = "visibility",
        complex: bool = False,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Trace a line through the open editor world, or a running play world.

        channel is visibility, camera, world_static, or world_dynamic. complex defaults to false.
        A miss returns hit false. A hit includes location, normal, distance, actor, level, and
        component; a pie hit also names bone and physical_material.
        world is editor (default) or pie. pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        params: dict[str, Any] = {
            "start": start,
            "end": end,
            "channel": channel,
            "complex": complex,
        }
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_TRACE, params))
        return _unwrap(
            client.call(
                messages.LEVEL_TRACE,
                params,
            )
        )

    @mcp.tool()
    def level_trace_viewport(distance: float = 100000.0) -> dict[str, Any]:
        """Trace forward from the active level camera.

        distance defaults to 100000. NoViewport means no level viewport is active.
        """
        return _unwrap(client.call(messages.LEVEL_TRACE_VIEWPORT, {"distance": distance}))

    @mcp.tool()
    def level_list_bookmarks(
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List camera bookmarks stored on the world.

        Each item has index, location, and rotation. Empty slots are omitted. Slots are 0 to 9;
        offset/limit page the rows (limit defaults to 0, meaning 10; negative values return
        InvalidRequest), and total, offset, limit, count, and truncated describe the page.
        fields projects row keys (index, location, rotation).
        """
        invalid = _page_error(offset, limit, 10)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_BOOKMARKS, params))

    @mcp.tool()
    def level_goto_bookmark(index: int) -> dict[str, Any]:
        """Move the active level viewport to one camera bookmark.

        BookmarkNotFound means that slot is empty. NoViewport means no level viewport is active.
        """
        return _unwrap(client.call(messages.LEVEL_GOTO_BOOKMARK, {"index": index}))

    @mcp.tool()
    def level_save_bookmark(index: int, overwrite: bool = False) -> dict[str, Any]:
        """Save the active level viewport into a camera bookmark slot from 0 to 9.

        This does not change level visibility. An occupied slot returns BookmarkExists with
        details.previous unless overwrite=true; overwriting echoes the prior location/rotation.
        BookmarkUnavailable means the slot cannot store a camera bookmark.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_SAVE_BOOKMARK, {"index": index, "overwrite": overwrite}
            )
        )

    @_v.param_rules(actors=_v.ListOf(_v.ObjectKeys(("name", "level"), required=("name",))))
    @mcp.tool()
    def level_capture(
        max_edge: Optional[int] = None,
        force_redraw: Optional[bool] = None,
        actors: Optional[list[dict[str, Any]]] = None,
        padding: Optional[float] = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
        widget: str = "",
        widget_owner: str = "",
    ) -> dict[str, Any]:
        """Save a PNG of the active level editor viewport, or of a play session.

        The image is the viewport's pixels, including the grid and selection highlight.
        force_redraw redraws the viewport before reading pixels (default true), which avoids the
        previous frame or a black image.
        actors: optional [{name, level?}]; crops the image to their projected bounding box.
        padding: pixels added around that box, default 16.
        max_edge defaults to 2048 and scales the image down when either side is longer; the maximum
        is 4096. NoViewport means no level viewport is active. While PIE uses this viewport, the
        image is the play session. path in the result is the PNG file.
        ImageTooLarge means the PNG does not fit in one response; pass a smaller max_edge.
        world is editor (default) or pie. A pie capture redraws through Slate first, so the image
        includes scene, HUD, and UMG content. actors and force_redraw are editor-only;
        passing either with world=pie returns InvalidRequest. pie_instance selects one world
        from pie_get_status. widget optionally crops the pie image to one play-world widget;
        widget_owner selects the UUserWidget that contains a descendant name. A world-space
        WidgetComponent returns NotInViewport; a widget outside the viewport returns
        WidgetOffscreen. padding (0-1024, default 8) expands that crop and is pie-only when
        widget is set. The result adds widget, widget_class, widget_owner, and
        crop {left, top, right, bottom, width, height, clamped}.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if widget_owner and not widget:
            return _error(
                "InvalidRequest",
                "widget_owner requires widget",
                {"parameter": "widget_owner"},
            )
        if world == "pie":
            editor_only = {
                "actors": actors,
                "force_redraw": force_redraw,
            }
            if padding is not None and not widget:
                editor_only["padding"] = padding
            supplied = [name for name, value in editor_only.items() if value is not None]
            if supplied:
                return _error(
                    "InvalidRequest",
                    f"{supplied[0]} is editor-only and cannot be combined with world=\"pie\"",
                    {"parameter": supplied[0], "world": "pie"},
                )
            params: dict[str, Any] = _instance_params(pie_instance)
            if max_edge is not None:
                params["max_edge"] = max_edge
            if widget:
                params["widget"] = widget
            if widget_owner:
                params["widget_owner"] = widget_owner
            if padding is not None:
                if (
                    isinstance(padding, bool)
                    or not isinstance(padding, (int, float))
                    or not math.isfinite(float(padding))
                    or padding < 0
                    or padding > 1024
                ):
                    return _error(
                        "InvalidRequest",
                        "padding must be from 0 to 1024",
                        {"parameter": "padding", "min": 0, "max": 1024, "got": padding},
                    )
                params["padding"] = padding
            return save_capture(
                client.call(messages.PIE_CAPTURE, params, timeout=120), "pie"
            )
        if widget or widget_owner:
            return _error(
                "InvalidRequest",
                "widget and widget_owner require world=\"pie\"",
                {"parameter": "widget", "world": "editor"},
            )
        params: dict[str, Any] = {
            "force_redraw": True if force_redraw is None else force_redraw
        }
        if max_edge is not None:
            params["max_edge"] = max_edge
        if actors is not None:
            params["actors"] = actors
            params["padding"] = 16.0 if padding is None else padding
        return save_capture(client.call(messages.LEVEL_CAPTURE, params, timeout=120), "level")

    @mcp.tool()
    def level_get_transform_report(
        name: str,
        level: str = "",
        component: str = "",
        include_components: bool = True,
        include_bones: bool = False,
        bones: str = "",
        max_bones: int = 200,
        offset: int = 0,
        limit: int = 0,
        world: str = "editor",
        pie_instance: Optional[int] = None,
        include_anim: bool = False,
    ) -> dict[str, Any]:
        """Report the full transform chain of one actor or component.

        Returns the actor transform, the root component, every scene component with its
        relative and world transform plus attach parent/socket, and for a SkeletalMeshComponent
        the animation state and optional per-bone transforms.
        include_anim resolves the actor's SkeletalMeshComponent and returns animation even when
        bones are not requested; it replaces the retired pie animation-info reads.
        bones: comma-separated bone names or wildcards; implies include_bones.
        Each bone reports world/component/local transforms and delta_from_ref_* from the reference pose.
        offset/limit page the bones (limit 0 = all, capped by max_bones); the result reports
        bones_total, bones_offset, bones_limit, bones_count, and bones_truncated.
        This is the fastest way to see why an actor looks different from its actor transform.
        world is editor (default) or pie; the pie report describes the runtime duplicate.
        pie_instance selects one world from pie_get_status.
        """
        invalid_world = _validate_world(world, pie_instance)
        if invalid_world is not None:
            return invalid_world
        if max_bones < 1 or max_bones > 5000:
            return _error(
                "InvalidRequest",
                "max_bones must be from 1 to 5000",
                {"parameter": "max_bones", "min": 1, "max": 5000, "got": max_bones},
            )
        invalid_page = _page_error(offset, limit, 5000)
        if invalid_page is not None:
            return invalid_page
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "component": component,
            "include_components": include_components,
            "include_bones": include_bones,
            "include_anim": include_anim,
            "max_bones": max_bones,
            "offset": offset,
            "limit": limit,
        }
        if bones:
            params["bones"] = bones
        if world == "pie":
            params.update(_instance_params(pie_instance))
            return _unwrap(client.call(messages.PIE_GET_TRANSFORM_REPORT, params))
        return _unwrap(client.call(messages.LEVEL_GET_TRANSFORM_REPORT, params))

    @mcp.tool()
    def level_capture_actor(
        name: str,
        level: str = "",
        yaw: float = 225.0,
        pitch: float = -25.0,
        distance: Optional[float] = None,
        fov: float = 60.0,
        max_edge: Optional[int] = None,
    ) -> dict[str, Any]:
        """Move the level viewport around one actor and save a PNG.

        distance defaults to about twice the actor bounds. yaw/pitch define the view direction.
        max_edge defaults to 2048 and accepts up to 4096. Orthographic viewports fit the actor
        bounds with ortho_zoom instead of fov. The camera is restored before the result returns;
        camera_restored reports it and ortho/ortho_zoom describe the shot. This moves the editor
        camera but does not mark a level dirty. NoViewport means no level viewport is active.
        path in the result is the PNG file.
        """
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "yaw": yaw,
            "pitch": pitch,
            "fov": fov,
        }
        if distance is not None:
            params["distance"] = distance
        if max_edge is not None:
            params["max_edge"] = max_edge
        return save_capture(
            client.call(messages.LEVEL_CAPTURE_ACTOR, params, timeout=120),
            f"level-{name}",
        )

    @mcp.tool()
    def level_compare_actor(name: str, level: str = "") -> dict[str, Any]:
        """Compare an editor actor with its Play In Editor counterpart.

        name is the editor object name. The play world actor is matched by its PIE-stripped
        object name or by being attached to that actor. Returns both transform reports, the
        actor transform deltas, the skeletal mesh world/relative rotation delta, and
        transform_equal. pie is null when no play world or no matching actor exists.
        """
        return _unwrap(client.call(messages.LEVEL_COMPARE_ACTOR, {"name": name, "level": level}))
