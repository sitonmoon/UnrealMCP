from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.capture import save_capture
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import call_many as _call_many, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result, WRITE_TIMEOUT as _WRITE_TIMEOUT


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def skeletalmesh_get_info(path: str) -> dict[str, Any]:
        """Get a Skeletal Mesh bounds, LOD 0 counts, materials, and mesh settings.

        path: /Game/Folder/SK_Asset or /Game/Folder/SK_Asset.SK_Asset
        bounds has origin, box_extent, and sphere_radius.
        vertex_count and triangle_count are LOD 0.
        materials include index, slot, and material.
        socket_count counts sockets stored on the mesh. Skeleton sockets are omitted.
        morph_targets lists morph target names.
        post_process_anim_blueprint is empty when unset.
        NotSkeletalMesh means the asset is not a Skeletal Mesh. AssetNotFound means the path is missing.
        """
        return _unwrap(client.call(messages.SKELETALMESH_GET_INFO, {"path": path}))

    @mcp.tool()
    def skeletalmesh_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Skeletal Mesh info payloads.

        Each path matches skeletalmesh_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.SKELETALMESH_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def skeletalmesh_list_lods(path: str) -> dict[str, Any]:
        """List Skeletal Mesh LOD vertex, triangle, section, and screen size values.

        Each item has index, vertices, triangles, sections, and screen_size.
        screen_size is the default platform value. This does not build or reduce LODs.
        NotSkeletalMesh means the asset is not a Skeletal Mesh.
        """
        return _unwrap(client.call(messages.SKELETALMESH_LIST_LODS, {"path": path}))

    @mcp.tool()
    def skeletalmesh_set_materials(
        path: str,
        materials: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Assign materials to 1 to 20 Skeletal Mesh slots in one call.

        Each item has material and may set index, slot, or both; the rules match
        skeletalmesh_set_material. Items are applied in order with save disabled, then the mesh is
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
            response = client.call(messages.SKELETALMESH_SET_MATERIAL, params, timeout=timeout)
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
    def skeletalmesh_list_sockets(
        path: str, offset: int = 0, limit: int = 50
    ) -> dict[str, Any]:
        """List sockets stored on the Skeletal Mesh itself. Skeleton sockets are omitted.

        Each item has index, name, bone, location, rotation, scale, and force_always_animated.
        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}. Rows are sorted by
        name and paged by offset/limit (default 50, max 500; limit=0 clamps to 1); index is the
        mesh's own socket index. total, offset, limit, count, and truncated describe the page.
        """
        return _unwrap(
            client.call(
                messages.SKELETALMESH_LIST_SOCKETS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def skeletalmesh_add_socket(
        path: str,
        name: str,
        bone: str,
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        force_always_animated: Optional[bool] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a socket on the Skeletal Mesh. Skeleton sockets are not changed.

        bone is required and must exist on this mesh's reference skeleton.
        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}.
        Omitted location and rotation are zero. Omitted scale is 1,1,1.
        Omitted force_always_animated is false.
        SocketExists means that name is already on the mesh or its Skeleton.
        BoneNotFound means bone is not on the reference skeleton.
        """
        params = _with_optionals(
            {"path": path, "name": name, "bone": bone, "save": save},
            location=location,
            rotation=rotation,
            scale=scale,
            force_always_animated=force_always_animated,
        )
        return _unwrap(client.call(messages.SKELETALMESH_ADD_SOCKET, params))

    @mcp.tool()
    def skeletalmesh_remove_socket(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove one Skeletal Mesh socket by name. Skeleton sockets are not removed.

        When several mesh sockets share a name, the first one is removed.
        SocketNotFound means that name is missing from the mesh. A Skeleton socket with the same name is not removed.
        """
        return _unwrap(client.call(messages.SKELETALMESH_REMOVE_SOCKET, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def skeletalmesh_set_socket(
        path: str,
        name: str,
        new_name: str = "",
        bone: str = "",
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        force_always_animated: Optional[bool] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update a Skeletal Mesh socket name, bone, transform, or force_always_animated.

        Pass only the fields that should change. An empty new_name or bone leaves the current value.
        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}.
        An unchanged socket does not check out.
        SocketNotFound means the socket is missing from the mesh.
        SocketExists means new_name is already used on the mesh or its Skeleton.
        BoneNotFound means bone is not on the reference skeleton.
        """
        params: dict[str, Any] = {"path": path, "name": name, "save": save}
        if new_name:
            params["new_name"] = new_name
        if bone:
            params["bone"] = bone
        return _unwrap(
            client.call(
                messages.SKELETALMESH_SET_SOCKET,
                _with_optionals(
                    params,
                    location=location,
                    rotation=rotation,
                    scale=scale,
                    force_always_animated=force_always_animated,
                ),
            )
        )

    @mcp.tool()
    def skeletalmesh_set_settings(
        path: str,
        physics_asset: Optional[str] = None,
        shadow_physics_asset: Optional[str] = None,
        post_process_anim_blueprint: Optional[str] = None,
        enable_per_poly_collision: Optional[bool] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Update Skeletal Mesh physics, shadow physics, post-process animation, or per-poly collision.

        At least one setting is required. An empty physics_asset, shadow_physics_asset, or
        post_process_anim_blueprint clears that reference. Omitted settings stay unchanged.
        post_process_anim_blueprint is an Anim Blueprint asset path or a UAnimInstance class path.
        Changing physics_asset refreshes skeletal mesh components that use it.
        Changing enable_per_poly_collision rebuilds physics data and does not rebuild render LODs. An unchanged result does not check out.
        PhysicsAssetNotFound, AnimClassNotFound, InvalidRequest, CheckoutFailed, and SaveFailed are returned on failure.
                
        """
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                messages.SKELETALMESH_SET_SETTINGS,
                _with_optionals(
                    params,
                    physics_asset=physics_asset,
                    shadow_physics_asset=shadow_physics_asset,
                    post_process_anim_blueprint=post_process_anim_blueprint,
                    enable_per_poly_collision=enable_per_poly_collision,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def skeletalmesh_capture(
        path: str,
        animation: str = "",
        time: float = 0.0,
        yaw: float = 225.0,
        pitch: float = -20.0,
        distance_scale: float = 1.15,
        max_edge: Optional[int] = None,
    ) -> dict[str, Any]:
        """Render a Skeletal Mesh as an isolated PNG in a preview scene.

        animation optionally plays an Animation Asset at time before the capture.
        The preview uses default lighting and its own camera, so the level camera and
        selection do not affect the image. distance_scale fits the mesh bounds with the
        current FOV at 1.0; larger values pull the camera back. max_edge defaults to 1024
        (maximum 4096). path in the result is the PNG file.
        """
        params: dict[str, Any] = {
            "path": path,
            "time": time,
            "yaw": yaw,
            "pitch": pitch,
            "distance_scale": distance_scale,
        }
        if animation:
            params["animation"] = animation
        if max_edge is not None:
            params["max_edge"] = max_edge
        return save_capture(
            client.call(messages.SKELETALMESH_CAPTURE, params, timeout=120),
            "skeletalmesh",
        )
