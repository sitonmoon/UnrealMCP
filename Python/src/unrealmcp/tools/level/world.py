"""Navigation, lighting, landscapes, foliage-free splines, and editor volumes."""

from __future__ import annotations

import time
from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, call_many as _call_many, error_response as _error, instance_params as _instance_params, page_error as _page_error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, validate_world as _validate_world

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def level_build_navigation() -> dict[str, Any]:
        """Start an editor navigation build for the open world.

        This starts the same navigation generator as Build Paths and does not open the hidden-level dialog.
        Generation continues on later editor ticks, so the call does not wait.
        Poll level_get_navigation until building is false. NavigationBuildInProgress means a build is already running.
        NavigationUnavailable means the world has no navigation system. This does not save.
        """
        return _unwrap(client.call(messages.LEVEL_BUILD_NAVIGATION))

    @mcp.tool()
    def level_get_navigation() -> dict[str, Any]:
        """Read navigation status for the open editor world.

        Returns building, remaining_tasks, has_nav_data, nav_data, optional bounds_min and bounds_max, and agents.
        This does not start a build.
        """
        return _unwrap(client.call(messages.LEVEL_GET_NAVIGATION))

    @mcp.tool()
    def level_cancel_navigation() -> dict[str, Any]:
        """Cancel an in-progress navigation build in the open editor world.

        Returns cancelled, was_building, and the navigation status after the call.
        NavigationUnavailable means the world has no navigation system. Cancelling when no
        build is running is not an error (was_building=false).
        """
        return _unwrap(client.call(messages.LEVEL_CANCEL_NAVIGATION))

    @mcp.tool()
    def level_project_navigation(
        location: dict[str, float],
        extent: Optional[dict[str, float]] = None,
    ) -> dict[str, Any]:
        """Project a point onto the editor navigation mesh.

        location is {x, y, z}. extent is the optional search box. PointOffNavMesh means the projection missed.
        NavigationNotBuilt means there is no navigation data yet. The query uses the editor world, not PIE.
        """
        params: dict[str, Any] = {"location": location}
        if extent is not None:
            params["extent"] = extent
        return _unwrap(client.call(messages.LEVEL_PROJECT_NAVIGATION, params))

    @mcp.tool()
    def level_find_navigation_path(start: dict[str, float], end: dict[str, float]) -> dict[str, Any]:
        """Find a path on the editor navigation mesh.

        start and end are {x, y, z}. The result has points, length, and partial.
        PathNotFound means there is no path. NavigationNotBuilt means there is no navigation data yet.
        """
        return _unwrap(client.call(messages.LEVEL_FIND_NAVIGATION_PATH, {"start": start, "end": end}))

    @mcp.tool()
    def level_get_spline(name: str, level: str = "", component: str = "") -> dict[str, Any]:
        """Read one spline component in world space.

        component is the component object name. Empty uses the actor's first spline.
        Each point has location, arrive, leave, and type. type is linear, curve, curve_clamped, curve_custom, or constant.
        closed reports whether the spline loops. SplineNotFound means the actor has no matching spline.
        """
        return _unwrap(
            client.call(messages.LEVEL_GET_SPLINE, {"name": name, "level": level, "component": component})
        )

    @mcp.tool()
    def level_set_spline(
        name: str,
        points: Optional[list[dict[str, Any]]] = None,
        closed: Optional[bool] = None,
        level: str = "",
        component: str = "",
    ) -> dict[str, Any]:
        """Replace spline points or set whether the spline is closed.

        points is [{location, arrive?, leave?, type?}], at most 200. Coordinates are world space.
        type defaults to curve. At least one of points or closed is required.
        """
        params: dict[str, Any] = {"name": name, "level": level, "component": component}
        if points is not None:
            params["points"] = points
        if closed is not None:
            params["closed"] = closed
        return _unwrap(client.call(messages.LEVEL_SET_SPLINE, params))

    @mcp.tool()
    def level_build_lighting(quality: str = "preview", current_level: bool = False) -> dict[str, Any]:
        """Start a lighting build and return without waiting.

        quality is preview, medium, high, or production. current_level true builds only the current level.
        This does not open the lighting quality dialog. LightingBuildInProgress means a build is already running.
        Poll level_get_lighting until building is false.
        """
        return _unwrap(
            client.call(messages.LEVEL_BUILD_LIGHTING, {"quality": quality, "current_level": current_level})
        )

    @mcp.tool()
    def level_get_lighting() -> dict[str, Any]:
        """Read whether a lighting build is running or exporting.

        This does not start a build.
        """
        return _unwrap(client.call(messages.LEVEL_GET_LIGHTING))

    @mcp.tool()
    def level_wait_build(
        kind: str = "lighting", timeout: float = 600.0, poll: float = 1.0
    ) -> dict[str, Any]:
        """Wait for a lighting or navigation build to finish.

        kind is lighting (waits for building=false and exporting=false) or navigation (waits for
        building=false). timeout is seconds (default 600) and poll is the interval in seconds
        (default 1.0, 0.05-5). The result is the final status payload plus kind, waited_ms, and
        poll. WaitTimeout means the build was still running when timeout expired; its details
        carry the last status. This does not start or cancel a build.
        """
        if kind not in ("lighting", "navigation"):
            return _error(
                "InvalidRequest",
                'kind must be "lighting" or "navigation"',
                {"parameter": "kind", "allowed": ["lighting", "navigation"]},
            )
        if timeout <= 0:
            return _error(
                "InvalidRequest",
                "timeout must be > 0",
                {"parameter": "timeout", "min": 0, "got": timeout},
            )
        if poll < 0.05 or poll > 5:
            return _error(
                "InvalidRequest",
                "poll must be from 0.05 to 5 seconds",
                {"parameter": "poll", "min": 0.05, "max": 5, "got": poll},
            )
        method = (
            messages.LEVEL_GET_LIGHTING
            if kind == "lighting"
            else messages.LEVEL_GET_NAVIGATION
        )
        started = time.monotonic()
        deadline = started + timeout
        last: dict[str, Any] = {}
        while True:
            last = _unwrap(client.call(method))
            if "error" in last:
                return last
            building = bool(last.get("building"))
            exporting = bool(last.get("exporting")) if kind == "lighting" else False
            if not building and not exporting:
                payload: dict[str, Any] = dict(last)
                payload.update(
                    {
                        "kind": kind,
                        "waited_ms": int((time.monotonic() - started) * 1000),
                        "poll": poll,
                        "timed_out": False,
                    }
                )
                return payload
            now = time.monotonic()
            if now >= deadline:
                return _error(
                    "WaitTimeout",
                    f"{kind} build did not finish within {timeout} seconds",
                    {
                        "kind": kind,
                        "timeout": timeout,
                        "waited_ms": int((now - started) * 1000),
                        "state": last,
                    },
                )
            time.sleep(min(poll, max(0.0, deadline - now)))

    @mcp.tool()
    def level_list_landscapes(
        offset: int = 0, limit: int = 0, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """List loaded landscape proxies.

        Each item has name, level, location, resolution, component_count, and material.
        Rows are sorted by (level, name); offset/limit page them (limit 0 means 2000, max 2000;
        negative values return InvalidRequest) and the result has total, offset, limit, count,
        truncated, and landscapes_total. fields keeps only the named row fields.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_LANDSCAPES, params))

    @mcp.tool()
    def level_get_landscape_height(
        name: str,
        x: int,
        y: int,
        width: int,
        height: int,
        level: str = "",
    ) -> dict[str, Any]:
        """Read landscape heights in local grid coordinates.

        Returns min and max. samples is included only when both width and height are 64 or less.
        """
        return _unwrap(
            client.call(
                messages.LEVEL_GET_LANDSCAPE_HEIGHT,
                {"name": name, "level": level, "x": x, "y": y, "width": width, "height": height},
            )
        )

    @mcp.tool()
    def level_set_landscape_height(
        name: str,
        x: int,
        y: int,
        width: int,
        height: int,
        level: str = "",
        height_value: Optional[int] = None,
        raw: Optional[str] = None,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Fill a landscape height rectangle or import a little-endian uint16 raw file.

        Pass exactly one of height_value or raw. A raw file must contain width * height * 2 bytes.
        Each edge is limited to 2048. Coordinates are landscape grid coordinates.
        timeout: seconds to wait. Large rectangles run on the editor game thread.
        """
        params: dict[str, Any] = {"name": name, "level": level, "x": x, "y": y, "width": width, "height": height}
        if height_value is not None:
            params["height"] = height_value
        if raw is not None:
            params["raw"] = raw
        return _unwrap(client.call(messages.LEVEL_SET_LANDSCAPE_HEIGHT, params, timeout=timeout))

    @mcp.tool()
    def level_list_landscape_layers(
        name: str,
        level: str = "",
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List landscape paint layers and the grass types read from the landscape material.

        Each layer has name, layer_info, and grass. grass is the material grass list, repeated on every layer.
        offset/limit page the layers (limit 0 means 2000; negative values return InvalidRequest);
        the payload reports layers_total plus offset, limit, count, and truncated. grass_total
        covers the full grass list. fields projects row keys.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "offset": offset,
            "limit": limit,
        }
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_LANDSCAPE_LAYERS, params))

    @mcp.tool()
    def level_set_landscape_layer(
        name: str,
        layer: str,
        x: int,
        y: int,
        width: int,
        height: int,
        level: str = "",
        weight: Optional[int] = None,
        raw: Optional[str] = None,
    ) -> dict[str, Any]:
        """Paint one landscape layer over a grid rectangle.

        Pass exactly one of weight or raw. weight is 0 to 255. A raw mask must contain width * height bytes.
        """
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "layer": layer,
            "x": x,
            "y": y,
            "width": width,
            "height": height,
        }
        if weight is not None:
            params["weight"] = weight
        if raw is not None:
            params["raw"] = raw
        return _unwrap(client.call(messages.LEVEL_SET_LANDSCAPE_LAYER, params))

    @mcp.tool()
    def level_set_landscape_grass(layer_info: str, grass: list[str]) -> dict[str, Any]:
        """Replace grass types on a landscape layer info asset when that property exists.

        This engine keeps grass on the landscape material, so GrassTypesUnavailable is returned when the layer info has no grass list.
        """
        return _unwrap(client.call(messages.LEVEL_SET_LANDSCAPE_GRASS, {"layer_info": layer_info, "grass": grass}))

    @mcp.tool()
    def level_spawn_volume(
        kind: str,
        extent: dict[str, float],
        location: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        level: str = "",
    ) -> dict[str, Any]:
        """Spawn a trigger, blocking, post_process, lightmass, or camera volume.

        extent is the box size {x, y, z}. location and rotation match level_spawn_actor.
        """
        params: dict[str, Any] = {"kind": kind, "extent": extent, "level": level}
        if location is not None:
            params["location"] = location
        if rotation is not None:
            params["rotation"] = rotation
        return _unwrap(client.call(messages.LEVEL_SPAWN_VOLUME, params))

    @mcp.tool()
    def level_list_landscape_splines(
        name: str,
        level: str = "",
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List landscape spline control points.

        Each point has index, world location, half-width, and layer. count is 0 when the landscape has no spline.
        offset/limit page the control points (limit 0 means 2000; negative values return
        InvalidRequest); the payload reports points_total plus offset, limit, count, and
        truncated. fields projects row keys.
        """
        invalid = _page_error(offset, limit, 2000)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {
            "name": name,
            "level": level,
            "offset": offset,
            "limit": limit,
        }
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.LEVEL_LIST_LANDSCAPE_SPLINES, params))

    @mcp.tool()
    def level_add_landscape_spline_point(
        name: str,
        location: dict[str, float],
        level: str = "",
        width: Optional[float] = None,
        layer: Optional[str] = None,
    ) -> dict[str, Any]:
        """Add one landscape spline control point and connect it to the previous point.

        location is world space. width is the half-width. layer is the paint layer name. At most 200 points.
        """
        params: dict[str, Any] = {"name": name, "level": level, "location": location}
        if width is not None:
            params["width"] = width
        if layer is not None:
            params["layer"] = layer
        return _unwrap(client.call(messages.LEVEL_ADD_LANDSCAPE_SPLINE_POINT, params))

    @mcp.tool()
    def level_set_landscape_spline_point(
        name: str,
        index: int,
        level: str = "",
        width: Optional[float] = None,
        layer: Optional[str] = None,
    ) -> dict[str, Any]:
        """Set the half-width or paint layer of one landscape spline control point.

        Pass width, layer, or both. An empty layer clears the paint layer. PointNotFound means the index is missing.
        """
        params: dict[str, Any] = {"name": name, "level": level, "index": index}
        if width is not None:
            params["width"] = width
        if layer is not None:
            params["layer"] = layer
        return _unwrap(client.call(messages.LEVEL_SET_LANDSCAPE_SPLINE_POINT, params))
