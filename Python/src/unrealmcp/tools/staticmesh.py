from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import call_many as _call_many, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result, WRITE_TIMEOUT as _WRITE_TIMEOUT


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def staticmesh_get_info(path: str) -> dict[str, Any]:
        """Get a Static Mesh bounds, LOD summary, material slots, and collision settings.

        path: /Game/Folder/SM_Asset or /Game/Folder/SM_Asset.SM_Asset
        bounds has origin, box_extent, and sphere_radius.
        vertex_count and triangle_count are LOD 0.
        materials include index, slot, and material.
        collision_complexity is empty when the mesh has no body setup.
        NotStaticMesh means the asset is not a Static Mesh. AssetNotFound means the path is missing.
        """
        return _unwrap(client.call(messages.STATICMESH_GET_INFO, {"path": path}))

    @mcp.tool()
    def staticmesh_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Static Mesh info payloads.

        Each path matches staticmesh_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.STATICMESH_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def staticmesh_list_lods(path: str) -> dict[str, Any]:
        """List Static Mesh LOD vertex, triangle, section, and screen size values.

        Each item has index, vertices, triangles, sections, and screen_size.
        screen_size is the default platform value. This does not build or reduce LODs.
        NotStaticMesh means the asset is not a Static Mesh.
        """
        return _unwrap(client.call(messages.STATICMESH_LIST_LODS, {"path": path}))

    @mcp.tool()
    def staticmesh_set_materials(
        path: str,
        materials: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Assign materials to 1 to 20 Static Mesh slots in one call.

        Each item has material and may set index, slot, or both; the rules match
        staticmesh_set_material. Items are applied in order with save disabled, then the mesh is
        saved once when every item succeeded and save is true.
        Every entry has index, ok, input, and either result or error. ok is true only when every
        item succeeded. Any failure leaves saved false and the mesh dirty.
        """
        if not materials:
            return _error("InvalidRequest", "materials must not be empty")
        if len(materials) > 20:
            return _error(
                "TooManyItems",
                "materials has more than 20 entries",
                {"max_items": 20, "got": len(materials)},
            )
        invalid = _validate_item_keys(materials, ("material", "index", "slot"))
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for position, item in enumerate(materials):
            params: dict[str, Any] = {
                "path": path,
                "material": item.get("material", ""),
                "save": False,
            }
            if item.get("index") is not None:
                params["index"] = int(item["index"])
            if item.get("slot"):
                params["slot"] = str(item["slot"])
            response = client.call(messages.STATICMESH_SET_MATERIAL, params, timeout=timeout)
            if response.get("ok"):
                result = response.get("result")
                results.append(
                    {
                        "index": position,
                        "ok": True,
                        "input": item,
                        "result": result if isinstance(result, dict) else {"result": result},
                    }
                )
            else:
                failed += 1
                results.append(
                    {"index": position, "ok": False, "input": item, "error": response.get("error")}
                )

        saved = False
        if failed == 0 and save:
            response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
            result = response.get("result")
            saved = bool(response.get("ok")) and isinstance(result, dict) and bool(result.get("saved"))

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results},
        )

    @mcp.tool()
    def staticmesh_list_sockets(
        path: str, offset: int = 0, limit: int = 50
    ) -> dict[str, Any]:
        """List sockets on a Static Mesh.

        Each item has index, name, location, rotation, scale, and tag.
        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}. Rows are sorted by
        name and paged by offset/limit (default 50, max 500; limit=0 clamps to 1); index is the
        mesh's own socket index. total, offset, limit, count, and truncated describe the page.
        """
        return _unwrap(
            client.call(
                messages.STATICMESH_LIST_SOCKETS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def staticmesh_add_socket(
        path: str,
        name: str,
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        tag: str = "",
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a socket to a Static Mesh.

        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}.
        Omitted location and rotation are zero. Omitted scale is 1,1,1.
        SocketExists means that name is already present.
        """
        params = _with_optionals(
            {"path": path, "name": name, "tag": tag, "save": save},
            location=location,
            rotation=rotation,
            scale=scale,
        )
        return _unwrap(client.call(messages.STATICMESH_ADD_SOCKET, params))

    @mcp.tool()
    def staticmesh_remove_socket(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove one Static Mesh socket by name.

        When several sockets share a name, the first one is removed.
        SocketNotFound means that name is missing.
        """
        return _unwrap(client.call(messages.STATICMESH_REMOVE_SOCKET, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def staticmesh_set_socket(
        path: str,
        name: str,
        new_name: str = "",
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        tag: str = "",
        save: bool = True,
    ) -> dict[str, Any]:
        """Update a Static Mesh socket name, transform, or tag.

        Pass only the fields that should change. An empty new_name or tag leaves the current value.
        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}.
        SocketNotFound means the socket is missing. SocketExists means new_name is already used.
        """
        params: dict[str, Any] = {"path": path, "name": name, "save": save}
        if new_name:
            params["new_name"] = new_name
        if tag:
            params["tag"] = tag
        return _unwrap(
            client.call(
                messages.STATICMESH_SET_SOCKET,
                _with_optionals(params, location=location, rotation=rotation, scale=scale),
            )
        )

    @mcp.tool()
    def staticmesh_set_settings(
        path: str,
        lightmap_resolution: Optional[int] = None,
        lightmap_coordinate_index: Optional[int] = None,
        lod_for_collision: Optional[int] = None,
        collision_complexity: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Update Static Mesh lightmap, collision LOD, or collision complexity.

        At least one setting is required.
        lightmap_resolution is an integer from 1 to 4096.
        lightmap_coordinate_index must be >= 0, and less than the LOD 0 UV channel count when that LOD has UVs.
        lod_for_collision must refer to an existing LOD.
        collision_complexity: project_default, simple_and_complex, simple_as_complex, or complex_as_simple.
        Changing complexity recreates physics meshes and does not build render LODs.
        BodySetupMissing means the mesh has no body setup. The result physics_meshes is false when recreation fails.
                
        """
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                messages.STATICMESH_SET_SETTINGS,
                _with_optionals(
                    params,
                    lightmap_resolution=lightmap_resolution,
                    lightmap_coordinate_index=lightmap_coordinate_index,
                    lod_for_collision=lod_for_collision,
                    collision_complexity=collision_complexity,
                ),
                timeout=timeout,
            )
        )
