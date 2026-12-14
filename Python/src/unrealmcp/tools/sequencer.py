from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import call_many as _call_many, error_response as _error, unwrap as _unwrap, with_optionals as _with_optionals, WRITE_TIMEOUT as _WRITE_TIMEOUT

_SEQUENCER_FLOAT_KEYS = {
    "fade": messages.SEQUENCER_GET_FADE_KEYS,
    "slomo": messages.SEQUENCER_GET_SLOMO_KEYS,
}
_SEQUENCER_FLOAT_KEY_SETS = {
    "fade": messages.SEQUENCER_SET_FADE_KEYS,
    "slomo": messages.SEQUENCER_SET_SLOMO_KEYS,
}
_SEQUENCER_BOOL_KEYS = {
    "visibility": messages.SEQUENCER_GET_VISIBILITY_KEYS,
    "spawn": messages.SEQUENCER_GET_SPAWN_KEYS,
}
_SEQUENCER_BOOL_KEY_SETS = {
    "visibility": messages.SEQUENCER_SET_VISIBILITY_KEYS,
    "spawn": messages.SEQUENCER_SET_SPAWN_KEYS,
}


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def sequencer_create(
        path: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create an empty Level Sequence.

        path: /Game/Cinematics/LS_Example
        Playback starts at 0 seconds and ends at 5. Display rate and tick resolution follow the editor defaults.
        save defaults to true and marks the new asset for add. save=false leaves the package dirty.
        AlreadyExists, InvalidPath, CreateFailed, EditorInPlay, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_CREATE,
                {"path": path, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_get_info(path: str) -> dict[str, Any]:
        """Read a Level Sequence playback range, frame rates, and director blueprint.

        display_rate and tick_resolution are {numerator, denominator}.
        start and end are inclusive seconds. director is empty until an event creates it.
        NotLevelSequence means the asset is not a Level Sequence. AssetNotFound means the path is missing.
        """
        return _unwrap(client.call(messages.SEQUENCER_GET_INFO, {"path": path}))

    @mcp.tool()
    def sequencer_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Level Sequence info payloads.

        Each path matches sequencer_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.SEQUENCER_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def sequencer_set_playback(
        path: str,
        display_rate: Optional[Any] = None,
        start: Optional[float] = None,
        end: Optional[float] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the display rate or inclusive playback range.

        display_rate is a positive whole frames-per-second number, or {numerator, denominator}.
        At least one of display_rate, start, or end is required. Omitted range bounds stay unchanged.
        end must be greater than start after tick snapping. save defaults to true.
        InvalidRequest, NotLevelSequence, EditorInPlay, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_PLAYBACK,
                _with_optionals(
                    {"path": path, "save": save},
                    display_rate=display_rate,
                    start=start,
                    end=end,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_bindings(
        path: str,
        offset: int = 0,
        limit: int = 100,
        binding_fields: Optional[list[str]] = None,
        fields: Optional[list[str]] = None,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """List possessable and spawnable bindings.

        Each binding has id, name, class, kind (possessable or spawnable), parent, and children.
        id is a hyphenated MovieScene GUID.
        offset/limit page the rows (limit defaults to 100; pass 0 for every row, max 2000).
        fields is the preferred projection name; binding_fields is the legacy alias. Pass one,
        not both. It keeps only the named fields: id, name, class, kind, parent, children.
        The default omits children; selecting it costs one scan of every possessable.
        max_seconds (0.1-120, default 10) bounds serializing the page; when it stops early,
        scan_truncated is true and stopped_reason is time. total is complete because only rows
        are paged. The result adds total, offset, limit, count, truncated, total_exact,
        scan_truncated, stopped_reason, and elapsed_ms; count is the page size.
        """
        if fields is not None and binding_fields is not None:
            return _error("InvalidRequest", "pass fields or binding_fields, not both")
        effective_fields = fields if fields is not None else binding_fields
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_BINDINGS,
                {
                    "path": path,
                    "offset": offset,
                    "limit": limit,
                    "max_seconds": max_seconds,
                    "binding_fields": effective_fields
                    if effective_fields is not None
                    else ["id", "name", "kind", "parent", "class"],
                },
            )
        )

    @mcp.tool()
    def sequencer_add_possessable(
        path: str,
        name: str,
        level: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Bind an actor that is already loaded in the editor.

        name is the actor object name from level_search_actors. level may be omitted when that name is unique.
        BindingExists means the actor is already bound.
        ActorNotFound, ActorAmbiguous, LevelNotFound, NoEditorWorld, EditorInPlay, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_POSSESSABLE,
                _with_optionals({"path": path, "name": name, "save": save}, level=level),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_add_spawnable(
        path: str,
        class_name: Optional[str] = None,
        spawnable_asset: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a spawnable from an actor class or an asset.

        Pass class_name or spawnable_asset, not both. class_name example: /Script/CinematicCamera.CineCameraActor.
        The class must be a non-abstract Actor. spawnable_asset is an exact path the editor can spawn.
        A spawn track is created with the binding.
        InvalidRequest, InvalidClass, InvalidPath, AssetNotFound, CreateFailed, EditorInPlay,
        CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_SPAWNABLE,
                _with_optionals({"path": path, "save": save}, class_name=class_name, asset=spawnable_asset),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_remove_binding(
        path: str,
        binding: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one binding.

        binding is the GUID from sequencer_list_bindings. ChildrenRemain means child bindings must be removed first.
        BindingNotFound, EditorInPlay, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_REMOVE_BINDING,
                {"path": path, "binding": binding, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_rename_binding(
        path: str,
        binding: str,
        new_name: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename a binding.

        new_name is the display name. BindingNotFound, EditorInPlay, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_RENAME_BINDING,
                {"path": path, "binding": binding, "new_name": new_name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_tracks(
        path: str,
        binding: Optional[str] = None,
        offset: int = 0,
        limit: int = 100,
        track_fields: Optional[list[str]] = None,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List master tracks and binding tracks.

        Optional binding limits the list to one binding. The default fields are binding, master, type,
        index, class, section_count, and key_count. type is transform, visibility, animation, camera_cut,
        event, audio, fade, subsequence, shot, spawn, attach, material, material_collection,
        level_visibility, slomo, float, bool, vector, color, or other. index is among tracks of that
        type on the same owner and is not renumbered by paging.
        offset/limit page the rows (limit defaults to 100; pass 0 for every row, max 2000).
        fields is the preferred projection name; track_fields is the legacy alias. Pass one, not
        both. It keeps only the named fields; pass ["*"] to add property, path, material_index,
        and collection.
        The result adds total, offset, limit, count, and truncated.
        """
        if fields is not None and track_fields is not None:
            return _error("InvalidRequest", "pass fields or track_fields, not both")
        effective_fields = fields if fields is not None else track_fields
        params = _with_optionals(
            {"path": path, "offset": offset, "limit": limit}, binding=binding
        )
        params["track_fields"] = effective_fields if effective_fields is not None else [
            "binding",
            "master",
            "type",
            "index",
            "class",
            "section_count",
            "key_count",
        ]
        return _unwrap(client.call(messages.SEQUENCER_LIST_TRACKS, params))

    @mcp.tool()
    def sequencer_get_transform_keys(
        path: str,
        binding: str,
        index: int = 0,
        offset: int = 0,
        limit: int = 200,
    ) -> dict[str, Any]:
        """Read transform keys on one binding.

        Each key has time, location {x, y, z}, rotation {pitch, yaw, roll}, and scale {x, y, z}.
        index selects the transform track and defaults to 0. TrackNotFound means it is missing.
        offset/limit page the frame-sorted keys (limit defaults to 200; pass 0 for every key, max 2000).
        The result adds total, offset, limit, count, and truncated.
        sequencer_set_transform_keys replaces the whole track, so collect every page before writing back.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_GET_TRANSFORM_KEYS,
                {
                    "path": path,
                    "binding": binding,
                    "index": index,
                    "offset": offset,
                    "limit": limit,
                },
            )
        )

    @mcp.tool()
    def sequencer_set_transform_keys(
        path: str,
        binding: str,
        keys: list[dict[str, Any]],
        interp: str = "cubic",
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace transform keys on one binding.

        Each key is {time, location:{x,y,z}, rotation:{pitch,yaw,roll}, scale:{x,y,z}}.
        interp is cubic, linear, or constant. An empty keys array clears an existing track.
        A missing track is created when keys is not empty. DuplicateTime means two keys snap to the same tick.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_TRANSFORM_KEYS,
                {
                    "path": path,
                    "binding": binding,
                    "keys": keys,
                    "interp": interp,
                    "index": index,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_get_bool_keys(
        path: str,
        kind: str,
        binding: str,
        index: int = 0,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read visibility keys on one binding or spawn keys on a spawnable binding.

        kind is visibility or spawn. Each key is {time, value}: true means visible for
        visibility and spawned for spawn. index selects the visibility track and must be 0
        for spawn. A possessable binding returns InvalidRequest for spawn.
        offset/limit page the keys (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        """
        kind = kind.lower()
        method = _SEQUENCER_BOOL_KEYS.get(kind)
        if method is None:
            return _error(
                "InvalidRequest",
                "kind must be visibility or spawn",
                {"parameter": "kind", "allowed": sorted(_SEQUENCER_BOOL_KEYS)},
            )
        params: dict[str, Any] = {
            "path": path,
            "binding": binding,
            "offset": offset,
            "limit": limit,
        }
        if kind == "visibility":
            params["index"] = index
        elif index != 0:
            return _error(
                "InvalidRequest",
                "index is only supported for kind=visibility",
                {"parameter": "index"},
            )
        return _unwrap(client.call(method, params))

    @mcp.tool()
    def sequencer_set_bool_keys(
        path: str,
        kind: str,
        binding: str,
        keys: list[dict[str, Any]],
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace visibility keys on one binding or spawn keys on a spawnable binding.

        kind is visibility or spawn. Each key is {time, value}: true means visible for
        visibility and spawned for spawn. An empty keys array clears an existing track.
        index selects the visibility track and must be 0 for spawn.
        """
        kind = kind.lower()
        method = _SEQUENCER_BOOL_KEY_SETS.get(kind)
        if method is None:
            return _error(
                "InvalidRequest",
                "kind must be visibility or spawn",
                {"parameter": "kind", "allowed": sorted(_SEQUENCER_BOOL_KEY_SETS)},
            )
        params: dict[str, Any] = {
            "path": path,
            "binding": binding,
            "keys": keys,
            "save": save,
        }
        if kind == "visibility":
            params["index"] = index
        elif index != 0:
            return _error(
                "InvalidRequest",
                "index is only supported for kind=visibility",
                {"parameter": "index"},
            )
        return _unwrap(client.call(method, params, timeout=timeout))

    @mcp.tool()
    def sequencer_list_animations(
        path: str, binding: str, index: int = 0, offset: int = 0, limit: int = 100
    ) -> dict[str, Any]:
        """List skeletal animation sections on a binding.

        Each section has section, animation, start, end, duration, play_rate, slot, and reverse.
        A missing animation track returns an empty list.
        offset/limit page the sections (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_ANIMATIONS,
                {
                    "path": path,
                    "binding": binding,
                    "index": index,
                    "offset": offset,
                    "limit": limit,
                },
            )
        )

    @mcp.tool()
    def sequencer_add_animation(
        path: str,
        binding: str,
        animation: str,
        start: float,
        duration: Optional[float] = None,
        play_rate: float = 1.0,
        slot: Optional[str] = None,
        reverse: bool = False,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a skeletal animation section.

        animation is an AnimSequence, AnimComposite, or AnimMontage path.
        Omitted duration uses the animation length divided by play_rate. play_rate must be greater than 0.
        NotAnimation means the asset is not an animation.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_ANIMATION,
                _with_optionals(
                    {
                        "path": path,
                        "binding": binding,
                        "animation": animation,
                        "start": start,
                        "play_rate": play_rate,
                        "reverse": reverse,
                        "save": save,
                    },
                    duration=duration,
                    slot=slot,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_set_animation(
        path: str,
        binding: str,
        section: int = 0,
        animation: Optional[str] = None,
        start: Optional[float] = None,
        duration: Optional[float] = None,
        play_rate: Optional[float] = None,
        slot: Optional[str] = None,
        reverse: Optional[bool] = None,
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch one skeletal animation section.

        section defaults to 0. At least one of animation, start, duration, play_rate, slot, or reverse is required.
        SectionNotFound means that section index is missing.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_ANIMATION,
                _with_optionals(
                    {"path": path, "binding": binding, "section": section, "index": index, "save": save},
                    animation=animation,
                    start=start,
                    duration=duration,
                    play_rate=play_rate,
                    slot=slot,
                    reverse=reverse,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_camera_cuts(
        path: str, offset: int = 0, limit: int = 100
    ) -> dict[str, Any]:
        """List master camera cuts.

        Each cut has section, binding, start, and end. start and end are inclusive seconds.
        offset/limit page the cuts (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_CAMERA_CUTS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_set_camera_cuts(
        path: str,
        cuts: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace the master camera cut track.

        Each cut is {binding, start, end}. binding must be a camera actor or camera component.
        start and end are inclusive seconds. Overlapping ranges return InvalidRequest.
        An empty cuts array clears the sections and keeps the track. NotCamera rejects other bindings.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_CAMERA_CUTS,
                {"path": path, "cuts": cuts, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_close(
        path: str,
        restore_time: Optional[float] = None,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Close the Sequencer editor for one Level Sequence and stop playback.

        Pauses playback first and returns was_playing and previous_time. Optional restore_time
        sets the playhead before closing (seconds); restored reports whether it was applied.
        Only editors for this sequence are closed; nothing is saved or checked out.
        SequencerNotOpen means this sequence has no open Sequencer editor.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_CLOSE,
                _with_optionals({"path": path}, restore_time=restore_time),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_audio(path: str, offset: int = 0, limit: int = 100) -> dict[str, Any]:
        """List master audio sections.

        Each item has section, sound, start, end, and duration. Rows are sorted by start, then
        section, before paging in the editor. offset/limit page the rows (limit defaults to 100,
        max 1000; pass 0 for every row). The result includes total, total_exact, offset, limit,
        count, and truncated; count is the page size and total is the full section count.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_AUDIO,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_add_audio(
        path: str,
        sound: str,
        start: float,
        duration: Optional[float] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a sound on the master audio track.

        sound is a SoundBase asset path. Optional duration overrides the section length.
        NotSound means the asset is not a sound.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_AUDIO,
                _with_optionals(
                    {"path": path, "sound": sound, "start": start, "save": save},
                    duration=duration,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_get_float_keys(
        path: str,
        kind: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read master fade or slomo keys.

        kind is fade or slomo. Each key is {time, value}; slomo keys also carry tangent fields.
        offset/limit page the keys (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        """
        method = _SEQUENCER_FLOAT_KEYS.get(kind.lower())
        if method is None:
            return _error(
                "InvalidRequest",
                "kind must be fade or slomo",
                {"parameter": "kind", "allowed": sorted(_SEQUENCER_FLOAT_KEYS)},
            )
        return _unwrap(
            client.call(method, {"path": path, "offset": offset, "limit": limit})
        )

    @mcp.tool()
    def sequencer_set_float_keys(
        path: str,
        kind: str,
        keys: list[dict[str, Any]],
        interp: str = "cubic",
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace master fade or slomo keys.

        kind is fade or slomo. Each key is {time, value}; slomo keys also accept tangent fields.
        interp is cubic, linear, or constant. An empty keys array clears an existing track.
        """
        method = _SEQUENCER_FLOAT_KEY_SETS.get(kind.lower())
        if method is None:
            return _error(
                "InvalidRequest",
                "kind must be fade or slomo",
                {"parameter": "kind", "allowed": sorted(_SEQUENCER_FLOAT_KEY_SETS)},
            )
        return _unwrap(
            client.call(
                method,
                {"path": path, "keys": keys, "interp": interp, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_subsequences(
        path: str, offset: int = 0, limit: int = 100
    ) -> dict[str, Any]:
        """List subsequence and cinematic shot sections.

        Each item has kind (subsequence or shot), section, sequence, start, end, and duration.
        offset/limit page the sections (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_SUBSEQUENCES,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_add_subsequence(
        path: str,
        sequence: str,
        start: float,
        duration: float,
        kind: str = "subsequence",
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a Level Sequence as a subsequence or cinematic shot.

        kind is subsequence or shot. start and duration are seconds.
        CircularSequence means the target contains this sequence.
        NotLevelSequence means the target is not a Level Sequence.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_SUBSEQUENCE,
                {
                    "path": path,
                    "sequence": sequence,
                    "start": start,
                    "duration": duration,
                    "kind": kind,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_events(
        path: str, offset: int = 0, limit: int = 100
    ) -> dict[str, Any]:
        """List sequencer event keys.

        Each event has time, binding, section, key, and name.
        binding is empty for a master event. name is empty when the key has no director endpoint.
        offset/limit page the events (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_EVENTS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_add_event(
        path: str,
        time: float,
        name: Optional[str] = None,
        binding: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add an event key and a director blueprint custom event.

        Optional binding puts the event on that binding. Otherwise it is a master event.
        Optional name names the new custom event. This does not edit the event graph.
        The result includes director and name. NameConflict means that event name already exists.
        CompileFailed means the director blueprint did not compile.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_EVENT,
                _with_optionals({"path": path, "time": time, "save": save}, name=name, binding=binding),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_remove_track(
        path: str,
        type: str,
        binding: Optional[str] = None,
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one track.

        type is transform, visibility, animation, camera_cut, event, audio, fade, subsequence, shot, spawn, attach, material, material_collection, level_visibility, slomo, float, bool, vector, color, or other.
        Binding tracks require binding. Master tracks reject binding. index defaults to 0.
        TrackNotFound means that track is missing.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_REMOVE_TRACK,
                _with_optionals(
                    {"path": path, "type": type, "index": index, "save": save},
                    binding=binding,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_remove_section(
        path: str,
        type: str,
        section: int,
        binding: Optional[str] = None,
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one section and keep the track.

        section is the section index. SectionNotFound means it is missing.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_REMOVE_SECTION,
                _with_optionals(
                    {"path": path, "type": type, "section": section, "index": index, "save": save},
                    binding=binding,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_open(path: str, timeout: float = 180.0) -> dict[str, Any]:
        """Open a Level Sequence in Sequencer.

        Returns time in seconds and playing. OpenFailed means the editor did not open it.
        SequencerNotOpen means Sequencer did not attach to this asset. EditorInPlay rejects the call.
        This does not check out or save. timeout: seconds to wait for the editor to open it.
        """
        return _unwrap(client.call(messages.SEQUENCER_OPEN, {"path": path}, timeout=timeout))

    @mcp.tool()
    def sequencer_get_time(path: str) -> dict[str, Any]:
        """Read the Sequencer playhead for an open Level Sequence.

        Returns time in seconds and playing. SequencerNotOpen means this sequence is not open.
        """
        return _unwrap(client.call(messages.SEQUENCER_GET_TIME, {"path": path}))

    @mcp.tool()
    def sequencer_set_time(path: str, time: float) -> dict[str, Any]:
        """Move the Sequencer playhead.

        time is seconds. SequencerNotOpen means this sequence is not open.
        EditorInPlay rejects the call. This does not check out or save.
        """
        return _unwrap(client.call(messages.SEQUENCER_SET_TIME, {"path": path, "time": time}))

    @mcp.tool()
    def sequencer_play(path: str) -> dict[str, Any]:
        """Start Sequencer playback for an open Level Sequence.

        SequencerNotOpen means this sequence is not open. EditorInPlay rejects the call.
        This does not check out or save.
        """
        return _unwrap(client.call(messages.SEQUENCER_PLAY, {"path": path}))

    @mcp.tool()
    def sequencer_pause(path: str) -> dict[str, Any]:
        """Pause Sequencer playback for an open Level Sequence.

        SequencerNotOpen means this sequence is not open. EditorInPlay rejects the call.
        This does not check out or save.
        """
        return _unwrap(client.call(messages.SEQUENCER_PAUSE, {"path": path}))

    @mcp.tool()
    def sequencer_list_attachments(
        path: str,
        binding: Optional[str] = None,
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """List attach sections.

        Optional binding limits the list to one binding. Each item has binding, index, section, target,
        socket, component, location_rule, rotation_rule, scale_rule, start, end, and duration.
        Rules are keep, snap, or keep_world. start and end are inclusive seconds.
        offset/limit page the sections (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_ATTACHMENTS,
                _with_optionals(
                    {"path": path, "offset": offset, "limit": limit}, binding=binding
                ),
            )
        )

    @mcp.tool()
    def sequencer_add_attachment(
        path: str,
        binding: str,
        target: str,
        start: float,
        duration: float,
        socket: Optional[str] = None,
        component: Optional[str] = None,
        location_rule: str = "keep",
        rotation_rule: str = "keep",
        scale_rule: str = "keep",
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Attach one binding to another for a time range.

        target is a binding GUID in the same sequence. start and duration are seconds.
        socket and component name the attach point on the target. Rules are keep, snap, or keep_world.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_ATTACHMENT,
                _with_optionals(
                    {
                        "path": path,
                        "binding": binding,
                        "target": target,
                        "start": start,
                        "duration": duration,
                        "location_rule": location_rule,
                        "rotation_rule": rotation_rule,
                        "scale_rule": scale_rule,
                        "save": save,
                    },
                    socket=socket,
                    component=component,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_material_parameters(
        path: str,
        binding: str,
        material_index: int,
        component: Optional[str] = None,
        offset: int = 0,
        limit: int = 50,
        parameter_fields: Optional[list[str]] = None,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List component material parameter curves.

        material_index is the material slot. component is the component object name when binding is an actor.
        Parameter type is scalar, vector, color, or bool. A missing track returns an empty list.
        offset/limit page the parameters (limit default 50; pass 0 for all, max 2000).
        fields is the preferred projection name; parameter_fields is the legacy alias. Pass one,
        not both. The default is name and type; pass ["*"] to add keys and count. Each parameter
        keeps at most 1000 keys and reports keys_total and keys_truncated.
        The result adds total, offset, limit, count, and truncated; count is the page size.
        """
        if fields is not None and parameter_fields is not None:
            return _error("InvalidRequest", "pass fields or parameter_fields, not both")
        effective_fields = fields if fields is not None else parameter_fields
        params = _with_optionals(
            {
                "path": path,
                "binding": binding,
                "material_index": material_index,
                "offset": offset,
                "limit": limit,
                "parameter_fields": ["name", "type"] if effective_fields is None else effective_fields,
            },
            component=component,
        )
        return _unwrap(client.call(messages.SEQUENCER_LIST_MATERIAL_PARAMETERS, params))

    @mcp.tool()
    def sequencer_set_material_parameters(
        path: str,
        binding: str,
        material_index: int,
        parameters: list[dict[str, Any]],
        component: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace named component material parameters.

        Each parameter has name, type (scalar, vector, or color), and keys.
        scalar keys are {time, value}. vector keys are {time, x, y, z}. color keys are {time, r, g, b, a}.
        Optional interp and tangent fields match fade keys. An empty keys array removes that parameter.
        Other parameters on the track stay unchanged.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_MATERIAL_PARAMETERS,
                _with_optionals(
                    {
                        "path": path,
                        "binding": binding,
                        "material_index": material_index,
                        "parameters": parameters,
                        "save": save,
                    },
                    component=component,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_collection_parameters(
        path: str,
        index: int = 0,
        offset: int = 0,
        limit: int = 50,
        parameter_fields: Optional[list[str]] = None,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List Material Parameter Collection curves on a master track.

        index selects the collection track and defaults to 0. A missing track returns an empty list.
        offset/limit page the parameters (limit default 50; pass 0 for all, max 2000).
        fields is the preferred projection name; parameter_fields is the legacy alias. Pass one,
        not both. The default is name and type; pass ["*"] to add keys and count. Each parameter
        keeps at most 1000 keys and reports keys_total and keys_truncated.
        The result adds total, offset, limit, count, and truncated; count is the page size.
        """
        if fields is not None and parameter_fields is not None:
            return _error("InvalidRequest", "pass fields or parameter_fields, not both")
        effective_fields = fields if fields is not None else parameter_fields
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_COLLECTION_PARAMETERS,
                {
                    "path": path,
                    "index": index,
                    "offset": offset,
                    "limit": limit,
                    "parameter_fields": ["name", "type"] if effective_fields is None else effective_fields,
                },
            )
        )

    @mcp.tool()
    def sequencer_set_collection_parameters(
        path: str,
        collection: str,
        parameters: list[dict[str, Any]],
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace named Material Parameter Collection parameters.

        collection is the asset path. Scalar parameters use type scalar. Vector parameters on the collection use type color.
        ParameterNotFound means that name is not on the collection. NotCollection means the asset is not a collection.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_COLLECTION_PARAMETERS,
                {
                    "path": path,
                    "collection": collection,
                    "parameters": parameters,
                    "index": index,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_level_visibility(
        path: str, offset: int = 0, limit: int = 100
    ) -> dict[str, Any]:
        """List master level visibility sections.

        Each section has section, visibility (visible or hidden), levels, start, and end.
        offset/limit page the sections (limit default 100; pass 0 for all, max 2000).
        The result adds total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_LEVEL_VISIBILITY,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_set_level_visibility(
        path: str,
        sections: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace master level visibility sections.

        Each section is {levels, visibility, start, end}. visibility is visible or hidden.
        start and end are inclusive seconds. An empty sections array clears the sections and keeps the track.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_LEVEL_VISIBILITY,
                {"path": path, "sections": sections, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_add_component(
        path: str,
        binding: str,
        component: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a component child binding under an actor binding.

        component is the component object name. BindingExists means that component is already a child.
        ComponentNotFound means the actor has no component with that name.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_ADD_COMPONENT,
                {"path": path, "binding": binding, "component": component, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_list_properties(
        path: str,
        binding: str,
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """List float, bool, vector, and color property tracks on a binding.

        Each item has type, property, property_path, index, and key_count. index counts every row
        before paging. offset/limit page the rows (limit default 100, max 2000; 0 = all); the result
        includes total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_LIST_PROPERTIES,
                {"path": path, "binding": binding, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def sequencer_get_property_keys(
        path: str,
        binding: str,
        property: str,
        property_path: Optional[str] = None,
        index: int = 0,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read keys for one property on a binding.

        property is the property name. property_path defaults to property and can address a nested field.
        offset/limit page the keys (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        A missing track returns an empty list. UnsupportedProperty means the property is not float, bool, vector, or color.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_GET_PROPERTY_KEYS,
                _with_optionals(
                    {
                        "path": path,
                        "binding": binding,
                        "property": property,
                        "index": index,
                        "offset": offset,
                        "limit": limit,
                    },
                    property_path=property_path,
                ),
            )
        )

    @mcp.tool()
    def sequencer_set_property_keys(
        path: str,
        binding: str,
        property: str,
        keys: list[dict[str, Any]],
        property_path: Optional[str] = None,
        interp: str = "cubic",
        index: int = 0,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace keys for one property on a binding.

        Float keys are {time, value}. Bool keys are {time, value}. Vector keys are {time, x, y, z}.
        Color keys are {time, r, g, b, a}. Float, vector, and color keys accept tangent fields.
        An empty keys array clears an existing track.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_PROPERTY_KEYS,
                _with_optionals(
                    {
                        "path": path,
                        "binding": binding,
                        "property": property,
                        "keys": keys,
                        "interp": interp,
                        "index": index,
                        "save": save,
                    },
                    property_path=property_path,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sequencer_get_camera_keys(
        path: str,
        binding: str,
        property: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read cine camera keys.

        property is focal_length, aperture, or focus_distance.
        focal_length is CurrentFocalLength. aperture is CurrentAperture.
        focus_distance is FocusSettings.ManualFocusDistance.
        offset/limit page the keys (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        NotCamera means the binding is not a cine camera actor or component.
        A missing track returns an empty list.
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_GET_CAMERA_KEYS,
                {
                    "path": path,
                    "binding": binding,
                    "property": property,
                    "offset": offset,
                    "limit": limit,
                },
            )
        )

    @mcp.tool()
    def sequencer_set_camera_keys(
        path: str,
        binding: str,
        property: str,
        keys: list[dict[str, Any]],
        interp: str = "cubic",
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace cine camera keys.

        property is focal_length, aperture, or focus_distance. Keys are {time, value} plus optional tangent fields.
        A cine camera actor binding gets a camera component child binding when keys are written.
        NotCamera means the binding is not a cine camera.
                
        """
        return _unwrap(
            client.call(
                messages.SEQUENCER_SET_CAMERA_KEYS,
                {
                    "path": path,
                    "binding": binding,
                    "property": property,
                    "keys": keys,
                    "interp": interp,
                    "save": save,
                },
                timeout=timeout,
            )
        )
