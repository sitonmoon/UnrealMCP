from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.capture import save_capture
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def anim_skeleton_get_info(
        path: str,
        include_compatible_animations: bool = False,
        compatible_paths: Optional[list[str]] = None,
        max_compatible_assets: int = 5000,
        max_seconds: float = 2.0,
        bone_fields: Optional[list[str]] = None,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Get a Skeleton bone tree, preview mesh, and name counts.

        path: /Game/Folder/SK_Asset or /Game/Folder/SK_Asset.SK_Asset
        bones include name, parent, index, retarget_mode, and virtual.
        bone_fields keeps only the named bone fields and defaults to name and parent.
        Pass ["*"] for index, retarget_mode, and virtual as well.
        Counts cover virtual bones, slots, groups, curves, notifies, sync markers, blend profiles, and retarget sources.
        include_compatible_animations scans the asset registry and adds compatible_animation_count. Default is false.
        The scan is bounded: compatible_paths limits it to those /Game folders (omitted scans the
        whole registry), max_compatible_assets (default 5000) and max_seconds (default 2.0) cap it.
        compatible_animation_count_exact is false when the scan stopped early, so the count is a
        lower bound; compatible_animation_scan reports scanned_assets, max_assets, elapsed_ms,
        scan_truncated, total_exact, stopped_reason, and the scanned paths.
        offset/limit page the bones (limit 0 returns every bone, max 2000); bone_count stays the total.
        The result adds total, offset, limit, count, and truncated. A paged bone keeps its real
        reference-skeleton index; its parent name may point at a bone outside the page.
        """
        params: dict[str, Any] = {
            "path": path,
            "include_compatible_animations": include_compatible_animations,
            "bone_fields": ["name", "parent"] if bone_fields is None else bone_fields,
            "offset": offset,
            "limit": limit,
        }
        if compatible_paths is not None:
            params["compatible_paths"] = compatible_paths
        if include_compatible_animations:
            params["max_compatible_assets"] = max_compatible_assets
            params["max_seconds"] = max_seconds
        return _unwrap(client.call(messages.ANIM_SKELETON_GET_INFO, params))

    @mcp.tool()
    def anim_skeleton_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Skeleton info payloads with the default compact bone fields.

        Each path matches anim_skeleton_get_info with its defaults (name/parent bones, no
        compatible-animation scan). The envelope has ok, total, count, failed, and items with
        index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.ANIM_SKELETON_GET_INFO,
            [
                {
                    "path": path,
                    "include_compatible_animations": False,
                    "bone_fields": ["name", "parent"],
                    "offset": 0,
                    "limit": 0,
                }
                for path in paths
            ],
            max_items=20,
        )

    @mcp.tool()
    def anim_skeleton_list_sockets(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List sockets stored on a Skeleton.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_SOCKETS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_add_socket(
        path: str,
        name: str,
        bone: str,
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a socket to a Skeleton.

        location and scale are {x, y, z}. rotation is {pitch, yaw, roll}.
        Omitted location and rotation are zero. Omitted scale is 1,1,1.
        """
        params = _with_optionals(
            {"path": path, "name": name, "bone": bone, "save": save},
            location=location,
            rotation=rotation,
            scale=scale,
        )
        return _unwrap(client.call(messages.ANIM_SKELETON_ADD_SOCKET, params))

    @mcp.tool()
    def anim_skeleton_remove_socket(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove one Skeleton socket by name."""
        return _unwrap(client.call(messages.ANIM_SKELETON_REMOVE_SOCKET, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def anim_skeleton_set_socket(
        path: str,
        name: str,
        new_name: str = "",
        bone: str = "",
        location: Optional[dict] = None,
        rotation: Optional[dict] = None,
        scale: Optional[dict] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update a Skeleton socket's name, bone, or relative transform.

        Pass only the fields that should change. new_name and bone use an empty string to leave the current value.
        """
        params: dict[str, Any] = {"path": path, "name": name, "save": save}
        if new_name:
            params["new_name"] = new_name
        if bone:
            params["bone"] = bone
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_SET_SOCKET,
                _with_optionals(params, location=location, rotation=rotation, scale=scale),
            )
        )

    @mcp.tool()
    def anim_skeleton_set_retarget_mode(
        path: str,
        bone: str,
        mode: str,
        children: bool = False,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set a bone's translation retarget mode.

        mode: animation, skeleton, animation_scaled, animation_relative, or orient_and_scale.
        children applies the same mode to descendant bones.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_SET_RETARGET_MODE,
                {"path": path, "bone": bone, "mode": mode, "children": children, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_list_slots(path: str) -> dict[str, Any]:
        """List Skeleton animation slot groups and the slot names in each group.

        Each group has index, group, slots, and slots_total; the payload reports count,
        groups_total, and slots_total. The group list is bounded by the Skeleton and is not paged.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_SLOTS, {"path": path}))

    @mcp.tool()
    def anim_skeleton_set_preview_mesh(path: str, mesh: str = "", save: bool = True) -> dict[str, Any]:
        """Set or clear a Skeleton preview mesh.

        An empty mesh clears the preview mesh. The mesh must be a compatible Skeletal Mesh.
        MeshNotFound, NotSkeletalMesh, and MeshIncompatible reject the write. An unchanged mesh is not checked out.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_SET_PREVIEW_MESH,
                {"path": path, "mesh": mesh, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_add_slot(path: str, slot: str, group: str = "", save: bool = True) -> dict[str, Any]:
        """Register a Skeleton animation slot.

        An empty group uses DefaultGroup. A missing group is created.
        SlotExists means the slot name is already registered. Montages and Anim Blueprints are not updated.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_ADD_SLOT,
                {"path": path, "slot": slot, "group": group, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_remove_slot(path: str, slot: str, save: bool = True) -> dict[str, Any]:
        """Remove one Skeleton animation slot name.

        SlotNotFound means the name is not registered. Montages and Anim Blueprints that use it are left unchanged.
        """
        return _unwrap(
            client.call(messages.ANIM_SKELETON_REMOVE_SLOT, {"path": path, "slot": slot, "save": save})
        )

    @mcp.tool()
    def anim_skeleton_rename_slot(path: str, slot: str, new_name: str, save: bool = True) -> dict[str, Any]:
        """Rename a Skeleton animation slot.

        SlotNotFound means the current name is missing. SlotExists means new_name is already registered.
        The same name is not checked out. Montages and Anim Blueprints are not renamed.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_RENAME_SLOT,
                {"path": path, "slot": slot, "new_name": new_name, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_set_slot_group(path: str, slot: str, group: str, save: bool = True) -> dict[str, Any]:
        """Move a Skeleton animation slot into a group.

        A missing group is created. SlotNotFound means the slot is not registered.
        A slot already in that group is not checked out.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_SET_SLOT_GROUP,
                {"path": path, "slot": slot, "group": group, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_add_slot_group(path: str, group: str, save: bool = True) -> dict[str, Any]:
        """Add an empty Skeleton animation slot group.

        GroupExists means that group name is already present.
        """
        return _unwrap(
            client.call(messages.ANIM_SKELETON_ADD_SLOT_GROUP, {"path": path, "group": group, "save": save})
        )

    @mcp.tool()
    def anim_skeleton_remove_slot_group(path: str, group: str, save: bool = True) -> dict[str, Any]:
        """Remove a Skeleton animation slot group and every slot name in it.

        DefaultGroup returns GroupRequired. GroupNotFound means the group is missing.
        Montages and Anim Blueprints are not updated.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_REMOVE_SLOT_GROUP,
                {"path": path, "group": group, "save": save},
            )
        )

    @mcp.tool()
    def anim_skeleton_list_virtual_bones(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Skeleton virtual bones.

        Each item has name, source, and target.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_VIRTUAL_BONES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_add_virtual_bone(
        path: str,
        source: str,
        target: str,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add a Skeleton virtual bone from source to target.

        Both bones must already exist and must be different. The engine names it VB {source}_{target}.
        VirtualBoneExists means that pair is already present. BoneNotFound means a bone is missing.
        Loaded Skeletal Mesh links are refreshed and those meshes are not saved.
                
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_ADD_VIRTUAL_BONE,
                {"path": path, "source": source, "target": target, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def anim_skeleton_remove_virtual_bone(
        path: str,
        name: str,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Remove one Skeleton virtual bone.

        VirtualBoneNotFound means the name is not a virtual bone. A real bone is not removed.
        Child virtual bones that used this bone as source move to its source bone.
        Loaded Skeletal Mesh links are refreshed and those meshes are not saved.
                
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_REMOVE_VIRTUAL_BONE,
                {"path": path, "name": name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def anim_skeleton_rename_virtual_bone(
        path: str,
        name: str,
        new_name: str,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Rename a Skeleton virtual bone.

        VirtualBoneNotFound means the current name is not a virtual bone.
        BoneExists means new_name is already a bone. The same name is not checked out.
        Loaded Skeletal Mesh links are refreshed and those meshes are not saved.
                
        """
        return _unwrap(
            client.call(
                messages.ANIM_SKELETON_RENAME_VIRTUAL_BONE,
                {"path": path, "name": name, "new_name": new_name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def anim_skeleton_list_curves(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Skeleton curve names.

        Each item has name, material, morph, max_lod, and bones.
        max_lod 255 means the curve is evaluated at every LOD. Animation assets are not scanned.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_CURVES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_add_curves(
        path: str,
        names: list[str],
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add 1 to 20 curve names on a Skeleton.

        Each name matches anim_skeleton_add_curve. Names are added with save disabled, then the
        Skeleton is saved once when every name succeeded and save is true. Every entry has index,
        ok, input, and either result or error. Any failure leaves saved false.
        """
        precheck = _batch_precheck(names, 20, "names")
        if precheck is not None:
            return precheck

        results: list[dict[str, Any]] = []
        failed = 0
        for index, name in enumerate(names):
            response = client.call(
                messages.ANIM_SKELETON_ADD_CURVE,
                {"path": path, "name": name, "save": False},
                timeout=timeout,
            )
            if response.get("ok"):
                result = response.get("result")
                results.append(
                    {
                        "index": index,
                        "ok": True,
                        "input": {"name": name},
                        "result": result if isinstance(result, dict) else {"result": result},
                    }
                )
            else:
                failed += 1
                results.append(
                    {"index": index, "ok": False, "input": {"name": name}, "error": response.get("error")}
                )

        saved = False
        save_error: dict[str, Any] | None = None
        if failed == 0 and save:
            response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
            if response.get("ok"):
                saved = True
            else:
                save_error = response.get("error")

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results, "save_error": save_error},
        )

    @mcp.tool()
    def anim_skeleton_remove_curve(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove a curve name from the Skeleton.

        CurveNotFound means the name is missing. Curves on animation assets are left in place.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_REMOVE_CURVE, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def anim_skeleton_list_notifies(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List notify names stored on the Skeleton.

        This is the authored name list. It does not scan animation assets.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_NOTIFIES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_add_notify(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Add a notify name on the Skeleton.

        NotifyExists means that name is already stored. Animation assets are not changed.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_ADD_NOTIFY, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def anim_skeleton_remove_notify(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove a notify name from the Skeleton.

        NotifyNotFound means the name is missing. Notifies on animation assets are left in place.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_REMOVE_NOTIFY, {"path": path, "name": name, "save": save}))

    @mcp.tool()
    def anim_skeleton_list_sync_markers(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List sync marker names stored on the Skeleton.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_SYNC_MARKERS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_add_sync_marker(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Add a sync marker name on the Skeleton.

        MarkerExists means that name is already stored. Animation assets are not changed.
        """
        return _unwrap(
            client.call(messages.ANIM_SKELETON_ADD_SYNC_MARKER, {"path": path, "name": name, "save": save})
        )

    @mcp.tool()
    def anim_skeleton_remove_sync_marker(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove a sync marker name from the Skeleton.

        MarkerNotFound means the name is missing. Markers on animation assets are left in place.
        """
        return _unwrap(
            client.call(messages.ANIM_SKELETON_REMOVE_SYNC_MARKER, {"path": path, "name": name, "save": save})
        )

    @mcp.tool()
    def anim_skeleton_list_blend_profiles(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Skeleton blend profiles.

        Each profile has name and bones. A bone entry has bone and blend_scale.
        Only stored entries are returned.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_BLEND_PROFILES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_skeleton_list_retarget_sources(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Skeleton retarget sources.

        Each item has name, mesh, and bone_count. Reference pose transforms are omitted.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SKELETON_LIST_RETARGET_SOURCES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_sequence_get_info(path: str) -> dict[str, Any]:
        """Get an AnimSequence's length, frame rate, additive type, root motion, and notify/curve counts."""
        return _unwrap(client.call(messages.ANIM_SEQUENCE_GET_INFO, {"path": path}))

    @mcp.tool()
    def anim_sequence_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 AnimSequence info payloads.

        Each path matches anim_sequence_get_info. The envelope has ok, total, count, failed, and
        items with index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.ANIM_SEQUENCE_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def anim_sequence_list_notifies(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List notifies on an AnimSequence, AnimMontage, or AnimComposite.

        Each item has index, name, time, duration, track, track_index, class, and is_state.
        Index order is time order.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_LIST_NOTIFIES,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def anim_sequence_remove_notify(
        path: str,
        index: Optional[int] = None,
        name: str = "",
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a notify by index, or every notify with the given name.

        index wins when both are set. The asset may be an AnimSequence, AnimMontage, or AnimComposite.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        if index is not None:
            params["index"] = index
        elif name:
            params["name"] = name
        return _unwrap(client.call(messages.ANIM_SEQUENCE_REMOVE_NOTIFY, params))

    @mcp.tool()
    def anim_sequence_set_notify(
        path: str,
        index: int,
        time: Optional[float] = None,
        duration: Optional[float] = None,
        name: Optional[str] = None,
        track: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update one notify's time, duration, name, or track.

        The returned index may change because notifies are sorted by time.
        duration is rejected for an instant AnimNotify class.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_SET_NOTIFY,
                _with_optionals(
                    {"path": path, "index": index, "save": save},
                    time=time,
                    duration=duration,
                    name=name,
                    track=track,
                ),
            )
        )

    @mcp.tool()
    def anim_sequence_list_curves(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List float curve names on an AnimSequence.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SEQUENCE_LIST_CURVES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_sequence_get_curve(
        path: str, name: str, offset: int = 0, limit: int = 200
    ) -> dict[str, Any]:
        """Get one float curve's times and values.

        offset/limit page the parallel times and values arrays together (limit default 200;
        pass 0 for every key, max 2000). The result adds total, offset, limit, count, and
        truncated; count is the page size.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_GET_CURVE,
                {"path": path, "name": name, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def anim_sequence_set_curve(
        path: str,
        name: str,
        times: list[float],
        values: list[float],
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Replace a float curve on an AnimSequence.

        times and values must have the same length. Keys are sorted by time. Duplicate times are rejected.
        A new curve name is added to the Skeleton, which is checked out and saved too.
        An empty key list leaves the curve with no keys.
                
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_SET_CURVE,
                {"path": path, "name": name, "times": times, "values": values, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def anim_sequence_set_settings(
        path: str,
        rate_scale: Optional[float] = None,
        enable_root_motion: Optional[bool] = None,
        root_motion_lock: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set AnimSequence play rate and root motion.

        root_motion_lock: ref_pose, anim_first_frame, or zero.
        Pass at least one setting.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_SET_SETTINGS,
                _with_optionals(
                    {"path": path, "save": save},
                    rate_scale=rate_scale,
                    enable_root_motion=enable_root_motion,
                    root_motion_lock=root_motion_lock,
                ),
            )
        )

    @mcp.tool()
    def anim_sequence_list_bone_tracks(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List bone names that have raw animation tracks on an AnimSequence.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SEQUENCE_LIST_BONE_TRACKS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_sequence_get_bone_pose(
        path: str,
        bone: str,
        time: float,
        extract_root_motion: bool = False,
        include_ref: bool = False,
    ) -> dict[str, Any]:
        """Get one bone's local pose at a time.

        location and scale are {x, y, z}. rotation is {pitch, yaw, roll} in degrees.
        time must lie within the sequence length. extract_root_motion defaults to false.
        include_ref adds the skeleton reference-pose transform of the bone plus delta_rotation
        and delta_angle_deg (animation local pose relative to the reference pose). A large
        delta_angle_deg on the root bone means the sequence rotates the whole mesh.
        """
        params: dict[str, Any] = {
            "path": path,
            "bone": bone,
            "time": time,
            "extract_root_motion": extract_root_motion,
            "include_ref": include_ref,
        }
        return _unwrap(client.call(messages.ANIM_SEQUENCE_GET_BONE_POSE, params))

    @mcp.tool()
    def anim_sequence_offset_bone(
        path: str,
        bone: str,
        rotation: Optional[dict] = None,
        translation: Optional[dict] = None,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add a local rotation or translation offset to every key of one bone.

        Provide rotation or translation, not both. rotation is {pitch, yaw, roll} in degrees;
        translation is {x, y, z}. Each key becomes old transform times this offset, so the bone
        rotates or moves about its own axes; child bones follow. A near-zero offset does not check
        out or recompress. A missing track is created from the reference pose. Sequences with
        transform curves return TransformCurvesPresent. Default wait is 180 seconds because the
        sequence is recompressed.
        """
        if (rotation is None) == (translation is None):
            return _error(
                "InvalidRequest",
                "provide rotation or translation, not both",
                {"parameter": "rotation/translation", "allowed": ["rotation", "translation"]},
            )
        if rotation is not None:
            return _unwrap(
                client.call(
                    messages.ANIM_SEQUENCE_OFFSET_BONE_ROTATION,
                    {"path": path, "bone": bone, "rotation": rotation, "save": save},
                    timeout=timeout,
                )
            )
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_OFFSET_BONE_TRANSLATION,
                {"path": path, "bone": bone, "translation": translation, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def anim_sequence_list_sync_markers(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List authored sync markers: name, time, and notify track.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_SEQUENCE_LIST_SYNC_MARKERS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_sequence_add_notifies(
        path: str,
        notifies: list[dict[str, Any]],
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add 1 to 20 notifies to one AnimSequence, AnimMontage, or AnimComposite.

        Each item matches anim_sequence_add_notify: time and optional name, class_name, duration,
        and track. Items are added with save disabled, then the asset is saved once when every item
        succeeded and save is true. Every entry has index, ok, input, and either result or error.
        Any failure leaves saved false.
        """
        precheck = _batch_precheck(notifies, 20, "notifies")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(
            notifies, ("time", "name", "class_name", "duration", "track")
        )
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(notifies):
            params: dict[str, Any] = {
                "path": path,
                "time": item.get("time", 0.0),
                "name": item.get("name", ""),
                "class": item.get("class_name", ""),
                "duration": item.get("duration", 0.0),
                "track": item.get("track", ""),
                "save": False,
            }
            response = client.call(messages.ANIM_SEQUENCE_ADD_NOTIFY, params, timeout=timeout)
            if response.get("ok"):
                result = response.get("result")
                results.append(
                    {
                        "index": index,
                        "ok": True,
                        "input": item,
                        "result": result if isinstance(result, dict) else {"result": result},
                    }
                )
            else:
                failed += 1
                results.append(
                    {"index": index, "ok": False, "input": item, "error": response.get("error")}
                )

        saved = False
        save_error: dict[str, Any] | None = None
        if failed == 0 and save:
            response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
            if response.get("ok"):
                saved = True
            else:
                save_error = response.get("error")

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results, "save_error": save_error},
        )

    @mcp.tool()
    def anim_sequence_add_sync_marker(
        path: str,
        name: str,
        time: float,
        track: str = "",
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a sync marker.

        An empty track uses the first notify track. If the sequence has no tracks, a track named 1 is created.
        time must lie within the sequence length.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_ADD_SYNC_MARKER,
                {"path": path, "name": name, "time": time, "track": track, "save": save},
            )
        )

    @mcp.tool()
    def anim_sequence_remove_sync_marker(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove every sync marker with this name."""
        return _unwrap(
            client.call(messages.ANIM_SEQUENCE_REMOVE_SYNC_MARKER, {"path": path, "name": name, "save": save})
        )

    @mcp.tool()
    def anim_sequence_set_additive(
        path: str,
        additive_type: Optional[str] = None,
        base_pose: Optional[str] = None,
        base_animation: Optional[str] = None,
        frame_index: Optional[int] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set an AnimSequence's additive type and base pose.

        additive_type: none, local_space, or mesh_space.
        base_pose: ref_pose, animation, or frame.
        animation and frame require base_animation on a compatible Skeleton.
        frame also requires frame_index, which is clamped to that animation.
        Pass at least one of additive_type or base_pose.
        """
        return _unwrap(
            client.call(
                messages.ANIM_SEQUENCE_SET_ADDITIVE,
                _with_optionals(
                    {"path": path, "save": save},
                    additive_type=additive_type,
                    base_pose=base_pose,
                    base_animation=base_animation,
                    frame_index=frame_index,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_get_info(path: str) -> dict[str, Any]:
        """Get an AnimMontage's length, blend in/out, auto blend out, sync group, preview base pose, and section, slot, and notify counts."""
        return _unwrap(client.call(messages.ANIM_MONTAGE_GET_INFO, {"path": path}))

    @mcp.tool()
    def anim_montage_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 AnimMontage info payloads.

        Each path matches anim_montage_get_info. The envelope has ok, total, count, failed, and
        items with index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.ANIM_MONTAGE_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def anim_montage_list_sections(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List montage sections: name, start_time, end_time, next_section, and slot.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_MONTAGE_LIST_SECTIONS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_montage_set_section(
        path: str,
        name: str,
        start_time: Optional[float] = None,
        next_section: Optional[str] = None,
        slot: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update a montage section, or create it when name is missing and start_time is set.

        next_section is an empty string to clear the link. slot must already exist on the montage.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_SET_SECTION,
                _with_optionals(
                    {"path": path, "name": name, "save": save},
                    start_time=start_time,
                    next_section=next_section,
                    slot=slot,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_list_segments(
        path: str, max_segments: int = 2000
    ) -> dict[str, Any]:
        """List montage slot segments: group, animation, start position, anim range, play rate, and loop count.

        Each slot carries segments, segments_total, segments_returned, and segments_truncated.
        max_segments (default 2000, max 100000) caps the total segments returned across slots; the
        payload adds segments_total, segments_returned, segments_truncated, and max_segments.
        Slots themselves are bounded and are not paged. Each segment index is absolute in its slot.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_LIST_SEGMENTS,
                {"path": path, "max_segments": max_segments},
            )
        )

    @mcp.tool()
    def anim_montage_set_segment(
        path: str,
        slot: str,
        index: int,
        animation: Optional[str] = None,
        start_pos: Optional[float] = None,
        anim_start: Optional[float] = None,
        anim_end: Optional[float] = None,
        play_rate: Optional[float] = None,
        loop_count: Optional[int] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update one montage segment.

        slot and index select the segment. animation is an AnimSequence or AnimComposite and must use a
        compatible Skeleton. start_pos is the segment start on the montage. anim_start and anim_end are
        the source playback range. play_rate must be a non-zero finite number. loop_count must be >= 1.
        IncompatibleAnimation means the animation cannot be composed. RecursiveReference means it
        references this montage.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_SET_SEGMENT,
                _with_optionals(
                    {"path": path, "slot": slot, "index": index, "save": save},
                    animation=animation,
                    start_pos=start_pos,
                    anim_start=anim_start,
                    anim_end=anim_end,
                    play_rate=play_rate,
                    loop_count=loop_count,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_set_blend(
        path: str,
        blend_in_time: Optional[float] = None,
        blend_out_time: Optional[float] = None,
        blend_in_option: Optional[str] = None,
        blend_out_option: Optional[str] = None,
        blend_in_curve: Optional[str] = None,
        blend_out_curve: Optional[str] = None,
        blend_out_trigger_time: Optional[float] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set montage blend in/out time, option, custom curve, or blend-out trigger time.

        option: linear, cubic, hermite_cubic, sinusoidal, quadratic_in_out, cubic_in_out,
        quartic_in_out, quintic_in_out, circular_in, circular_out, circular_in_out,
        exp_in, exp_out, exp_in_out, or custom.
        custom requires the matching curve asset path. blend_out_trigger_time < 0 uses the blend out time.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_SET_BLEND,
                _with_optionals(
                    {"path": path, "save": save},
                    blend_in_time=blend_in_time,
                    blend_out_time=blend_out_time,
                    blend_in_option=blend_in_option,
                    blend_out_option=blend_out_option,
                    blend_in_curve=blend_in_curve,
                    blend_out_curve=blend_out_curve,
                    blend_out_trigger_time=blend_out_trigger_time,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_create(
        path: str,
        skeleton: Optional[str] = None,
        animation: Optional[str] = None,
        preview_mesh: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create an AnimMontage.

        skeleton or animation is required. animation is an AnimSequence or AnimComposite. When it is set,
        the montage uses that animation's Skeleton and places the full animation on DefaultSlot.
        An explicit skeleton must be compatible. preview_mesh must match the montage skeleton.
        The factory adds a Default section at time 0. AlreadyExists means the package exists.
        A missing DefaultSlot name is registered on the Skeleton. RecursiveReference means the
        AnimComposite references this montage.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_CREATE,
                _with_optionals(
                    {"path": path, "save": save},
                    skeleton=skeleton,
                    animation=animation,
                    preview_mesh=preview_mesh,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_add_slot(
        path: str,
        slot: str,
        group: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a montage slot track.

        slot must be a new name on this montage. Omitted group leaves an existing Skeleton slot in its
        group, or registers a new name in DefaultGroup. A new group is created when it is missing.
        The result includes skeleton_modified. SlotExists means the montage already has this slot.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_ADD_SLOT,
                _with_optionals({"path": path, "slot": slot, "save": save}, group=group),
            )
        )

    @mcp.tool()
    def anim_montage_remove_slot(path: str, slot: str, save: bool = True) -> dict[str, Any]:
        """Remove a montage slot track. The last slot cannot be removed.

        Sections and notifies on the removed slot move to the first remaining slot. Later slots keep
        their sections. The Skeleton slot name is left in place. SlotRequired means this is the only slot.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_REMOVE_SLOT,
                {"path": path, "slot": slot, "save": save},
            )
        )

    @mcp.tool()
    def anim_montage_set_slot(
        path: str,
        slot: str,
        new_name: Optional[str] = None,
        group: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename a montage slot or move its Skeleton slot into a group.

        new_name or group is required. The old Skeleton slot name stays registered. A new name is
        registered on the Skeleton. SlotExists means another track already uses new_name.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_SET_SLOT,
                _with_optionals(
                    {"path": path, "slot": slot, "save": save},
                    new_name=new_name,
                    group=group,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_add_segment(
        path: str,
        slot: str,
        animation: str,
        start_pos: Optional[float] = None,
        anim_start: Optional[float] = None,
        anim_end: Optional[float] = None,
        play_rate: Optional[float] = None,
        loop_count: Optional[int] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Append or insert an AnimSequence or AnimComposite segment on an existing montage slot.

        Omitted start_pos places the segment at the end of the slot. anim_start and anim_end default
        to the full source. play_rate defaults to 1 and must be a non-zero finite number.
        loop_count defaults to 1 and must be >= 1. The animation must be Skeleton-compatible and share
        the slot's additive type. IncompatibleAnimation means it cannot be added.
        RecursiveReference means the animation references this montage.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_ADD_SEGMENT,
                _with_optionals(
                    {"path": path, "slot": slot, "animation": animation, "save": save},
                    start_pos=start_pos,
                    anim_start=anim_start,
                    anim_end=anim_end,
                    play_rate=play_rate,
                    loop_count=loop_count,
                ),
            )
        )

    @mcp.tool()
    def anim_montage_remove_segment(path: str, slot: str, index: int, save: bool = True) -> dict[str, Any]:
        """Remove one montage segment. The slot track stays, even when it becomes empty."""
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_REMOVE_SEGMENT,
                {"path": path, "slot": slot, "index": index, "save": save},
            )
        )

    @mcp.tool()
    def anim_montage_remove_section(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove a montage section by name.

        next_section links that pointed at it are cleared. A montage keeps a section at time 0.
        Removing the last section creates Default again.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_REMOVE_SECTION,
                {"path": path, "name": name, "save": save},
            )
        )

    @mcp.tool()
    def anim_montage_set_settings(
        path: str,
        rate_scale: Optional[float] = None,
        auto_blend_out: Optional[bool] = None,
        sync_group: Optional[str] = None,
        preview_base_pose: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set montage rate scale, auto blend out, sync group, or preview base pose.

        rate_scale must be a non-zero finite number. An empty sync_group or preview_base_pose clears it.
        preview_base_pose must be a Skeleton-compatible AnimSequence.
        """
        return _unwrap(
            client.call(
                messages.ANIM_MONTAGE_SET_SETTINGS,
                _with_optionals(
                    {"path": path, "save": save},
                    rate_scale=rate_scale,
                    auto_blend_out=auto_blend_out,
                    sync_group=sync_group,
                    preview_base_pose=preview_base_pose,
                ),
            )
        )

    @mcp.tool()
    def anim_composite_get_info(path: str) -> dict[str, Any]:
        """Get an AnimComposite length, rate scale, additive type, preview pose, and segment count.

        NotAnimComposite means the asset is not an AnimComposite. Notifies stay on the sequence notify tools.
        """
        return _unwrap(client.call(messages.ANIM_COMPOSITE_GET_INFO, {"path": path}))

    @mcp.tool()
    def anim_composite_create(
        path: str,
        skeleton: Optional[str] = None,
        animation: Optional[str] = None,
        preview_mesh: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create an AnimComposite.

        skeleton or animation is required. animation is an AnimSequence or AnimComposite and becomes
        the first full-length segment. The composite uses that animation's Skeleton. An explicit skeleton
        must be compatible. preview_mesh must match that Skeleton. AlreadyExists means the package exists.
        IncompatibleAnimation means the animation cannot be composed.
        """
        return _unwrap(
            client.call(
                messages.ANIM_COMPOSITE_CREATE,
                _with_optionals(
                    {"path": path, "save": save},
                    skeleton=skeleton,
                    animation=animation,
                    preview_mesh=preview_mesh,
                ),
            )
        )

    @mcp.tool()
    def anim_composite_list_segments(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List AnimComposite segments in playback order.

        Each segment has index, animation, start_pos, anim_start, anim_end, play_rate, and loop_count.
        Segments are packed with no gaps, so start_pos is the packed time.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.ANIM_COMPOSITE_LIST_SEGMENTS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def anim_composite_add_segment(
        path: str,
        animation: str,
        start_pos: Optional[float] = None,
        anim_start: Optional[float] = None,
        anim_end: Optional[float] = None,
        play_rate: Optional[float] = None,
        loop_count: Optional[int] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add an AnimSequence or AnimComposite segment.

        Omitted start_pos appends the segment. start_pos only chooses the order. The result is packed
        with no gaps, and index is the packed index. anim_start and anim_end default to the full source.
        play_rate defaults to 1 and must be a non-zero finite number. loop_count defaults to 1 and must
        be >= 1. IncompatibleAnimation means the animation is empty, cannot be composed, or has a
        different additive type. RecursiveReference means it references this composite.
        """
        return _unwrap(
            client.call(
                messages.ANIM_COMPOSITE_ADD_SEGMENT,
                _with_optionals(
                    {"path": path, "animation": animation, "save": save},
                    start_pos=start_pos,
                    anim_start=anim_start,
                    anim_end=anim_end,
                    play_rate=play_rate,
                    loop_count=loop_count,
                ),
            )
        )

    @mcp.tool()
    def anim_composite_set_segment(
        path: str,
        index: int,
        animation: Optional[str] = None,
        start_pos: Optional[float] = None,
        anim_start: Optional[float] = None,
        anim_end: Optional[float] = None,
        play_rate: Optional[float] = None,
        loop_count: Optional[int] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Update one AnimComposite segment.

        Pass at least one field. animation is an AnimSequence or AnimComposite. Changing start_pos
        reorders the segment, then every segment is packed with no gaps. The returned index is the
        packed index. Equal start positions keep their previous order.
        """
        return _unwrap(
            client.call(
                messages.ANIM_COMPOSITE_SET_SEGMENT,
                _with_optionals(
                    {"path": path, "index": index, "save": save},
                    animation=animation,
                    start_pos=start_pos,
                    anim_start=anim_start,
                    anim_end=anim_end,
                    play_rate=play_rate,
                    loop_count=loop_count,
                ),
            )
        )

    @mcp.tool()
    def anim_composite_remove_segment(path: str, index: int, save: bool = True) -> dict[str, Any]:
        """Remove one AnimComposite segment. The last segment can be removed.

        Remaining segments are packed with no gaps. The result includes the packed segments.
        """
        return _unwrap(
            client.call(
                messages.ANIM_COMPOSITE_REMOVE_SEGMENT,
                {"path": path, "index": index, "save": save},
            )
        )

    @mcp.tool()
    def anim_composite_set_settings(
        path: str,
        rate_scale: Optional[float] = None,
        preview_base_pose: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set an AnimComposite rate scale or preview base pose.

        rate_scale or preview_base_pose is required. rate_scale must be a non-zero finite number.
        preview_base_pose is a Skeleton-compatible AnimSequence. An empty preview_base_pose clears it.
        """
        return _unwrap(
            client.call(
                messages.ANIM_COMPOSITE_SET_SETTINGS,
                _with_optionals(
                    {"path": path, "save": save},
                    rate_scale=rate_scale,
                    preview_base_pose=preview_base_pose,
                ),
            )
        )

    @mcp.tool()
    def anim_blendspace_get_info(path: str) -> dict[str, Any]:
        """Get a BlendSpace or Aim Offset: axes, sample animations, and sample coordinates."""
        return _unwrap(client.call(messages.ANIM_BLENDSPACE_GET_INFO, {"path": path}))

    @mcp.tool()
    def anim_blendspace_set_samples(
        path: str,
        samples: list[dict],
        axes: Optional[list[dict]] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace BlendSpace samples, and optionally the axis bounds.

        samples: [{animation, x, y, z, rate_scale}]. y is required for 2D spaces.
        For 1D spaces, omitted y uses the midpoint of the unused axis.
        axes: [{name, min, max, grid_num}] with one entry per used axis. min must be less than max.
        Samples must share a Skeleton-compatible additive type. Aim Offset samples must be additive.
        An empty samples list clears the samples.
        """
        return _unwrap(
            client.call(
                messages.ANIM_BLENDSPACE_SET_SAMPLES,
                _with_optionals({"path": path, "samples": samples, "save": save}, axes=axes),
            )
        )

    @mcp.tool()
    def anim_skeleton_get_ref_pose(
        path: str, offset: int = 0, limit: int = 0, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """Read the reference (bind) pose of a Skeleton, SkeletalMesh, or Animation Sequence.

        path may point at any of those asset types. Returns bone_count and bones with index,
        parent/parent_index, and the reference local location, rotation, and scale.
        offset/limit page the bones (limit 0 returns every bone, max 2000); bone_count stays the
        total. The result adds total, offset, limit, count, and truncated. A paged bone keeps its
        real reference index; its parent name may point at a bone outside the page.
        fields projects bone keys (["*"] is accepted). Use it together with
        anim_sequence_get_bone_pose(include_ref=True) to see how far an animation moves a bone
        away from the pose the editor previews.
        """
        result = _unwrap(
            client.call(
                messages.ANIM_SKELETON_GET_REF_POSE,
                {"path": path, "offset": offset, "limit": limit},
            )
        )
        field_error = _apply_row_fields(result, "bones", fields)
        return field_error if field_error is not None else result

    @mcp.tool()
    def anim_sequence_capture(
        path: str,
        time: float = 0.0,
        mesh: str = "",
        yaw: float = 225.0,
        pitch: float = -20.0,
        distance_scale: float = 1.15,
        max_edge: Optional[int] = None,
    ) -> dict[str, Any]:
        """Render an Animation Sequence at one time as an isolated PNG.

        Uses an offscreen preview scene with default lighting, so the result is independent of
        the level camera. mesh overrides the skeleton preview mesh. time is clamped to the
        sequence length. distance_scale fits the mesh bounds with the current FOV at 1.0;
        larger values pull the camera back. max_edge defaults to 1024 (maximum 4096).
        path in the result is the PNG file.
        """
        params: dict[str, Any] = {
            "path": path,
            "time": time,
            "yaw": yaw,
            "pitch": pitch,
            "distance_scale": distance_scale,
        }
        if mesh:
            params["mesh"] = mesh
        if max_edge is not None:
            params["max_edge"] = max_edge
        return save_capture(
            client.call(messages.ANIM_SEQUENCE_CAPTURE, params, timeout=120),
            "anim",
        )
