from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import call_many as _call_many, unwrap as _unwrap, with_optionals as _with_optionals, WRITE_TIMEOUT as _WRITE_TIMEOUT


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def animblueprint_get_info(path: str) -> dict[str, Any]:
        """Get an Anim Blueprint's skeleton, preview, parent class, and graph counts.

        Counts include parent Anim Blueprint graphs. NotAnimBlueprint means the asset is not an Anim Blueprint.
        """
        return _unwrap(client.call(messages.ANIMBLUEPRINT_GET_INFO, {"path": path}))

    @mcp.tool()
    def animblueprint_list_graphs(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List Anim Blueprint graphs, including inherited parent graphs.

        Each row includes an output field `kind`: anim, state, state_machine, transition,
        custom_transition, event, function, macro, or graph.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_GRAPHS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_list_state_machines(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List state machines, their states, conduits, transitions, and each state's direct players.

        entry is the state connected to the entry node. A conduit includes rule_graph.
        A transition's logic is standard_blend, inertialization, or custom.
        blend_mode uses the same names as montage blend options.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_STATE_MACHINES,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_list_players(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List asset player nodes in this Anim Blueprint and its parents.

        animation is the effective asset. authored is the node's own asset. override is this Blueprint's override.
        assignable is true when animblueprint_set_player can change the node. guid identifies the node.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_PLAYERS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_list_slots(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List Slot nodes. slot is the gameplay slot name.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_SLOTS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_list_layers(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List Linked Anim Graph and Linked Anim Layer nodes.

        kind is linked_anim_graph or linked_anim_layer. A layer includes interface and layer.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_LAYERS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_list_overrides(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List this Anim Blueprint's parent animation overrides.

        found is false when the parent node guid no longer exists.

        offset/limit: page the rows; limit 0 returns every row (max 2000).
        total, offset, count, and truncated describe the result.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_LIST_OVERRIDES,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def animblueprint_create(
        path: str,
        skeleton: str = "",
        parent_class: str = "/Script/Engine.AnimInstance",
        blueprint_type: str = "normal",
        preview_mesh: str = "",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create an Anim Blueprint or an Animation Layer Interface.

        skeleton is required for blueprint_type normal. parent_class must be an AnimInstance subclass.
        A parent Anim Blueprint must use the same skeleton. preview_mesh must be compatible with that skeleton.
        blueprint_type interface ignores skeleton, parent_class, and preview_mesh.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_CREATE,
                {
                    "path": path,
                    "skeleton": skeleton,
                    "parent_class": parent_class,
                    "blueprint_type": blueprint_type,
                    "preview_mesh": preview_mesh,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_preview(
        path: str,
        preview_mesh: Optional[str] = None,
        preview_animation_blueprint: Optional[str] = None,
        preview_method: Optional[str] = None,
        preview_tag: Optional[str] = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set the preview mesh, preview Anim Blueprint, application method, or tag.

        Pass at least one field. An empty preview_mesh or preview_animation_blueprint clears it.
        An empty preview_tag clears the tag. preview_method is linked_layers or linked_anim_graph.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_PREVIEW,
                _with_optionals(
                    {"path": path, "save": save},
                    preview_mesh=preview_mesh,
                    preview_animation_blueprint=preview_animation_blueprint,
                    preview_method=preview_method,
                    preview_tag=preview_tag,
                ),
            )
        )

    @mcp.tool()
    def animblueprint_set_player(
        path: str,
        node: str,
        animation: Optional[str] = None,
        sync_group: Optional[str] = None,
        sync_role: Optional[str] = None,
        sync_scope: Optional[str] = None,
        loop: Optional[bool] = None,
        play_rate: Optional[float] = None,
        start_position: Optional[float] = None,
        x: Optional[float] = None,
        y: Optional[float] = None,
        z: Optional[float] = None,
        explicit_time: Optional[float] = None,
        teleport: Optional[bool] = None,
        source_socket: Optional[str] = None,
        pivot_socket: Optional[str] = None,
        look_at: Optional[dict[str, float]] = None,
        alpha: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the animation, sync group, or playback values on a player owned by this Anim Blueprint.

        node is the guid from animblueprint_list_players and at least one field is required. sync_role is
        can_be_leader, always_leader, always_follower, transition_leader, or transition_follower; sync_scope is
        local or component. Sequence Player takes loop, play_rate, and start_position; BlendSpace Player takes
        x, y, z, loop, and play_rate; Sequence Evaluator takes explicit_time, loop, teleport, and start_position;
        Aim Offset takes source_socket, pivot_socket, look_at, and alpha. A connected pin returns PinConnected
        and inherited nodes return InheritedNode.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_PLAYER,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    animation=animation,
                    sync_group=sync_group,
                    sync_role=sync_role,
                    sync_scope=sync_scope,
                    loop=loop,
                    play_rate=play_rate,
                    start_position=start_position,
                    x=x,
                    y=y,
                    z=z,
                    explicit_time=explicit_time,
                    teleport=teleport,
                    source_socket=source_socket,
                    pivot_socket=pivot_socket,
                    look_at=look_at,
                    alpha=alpha,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_transition_rule(
        path: str,
        node: str,
        getter: str,
        threshold: float,
        compare: str = "less",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace a transition rule with one getter compared to threshold.

        getter: time_remaining, time_remaining_ratio, current_time, current_time_ratio, state_weight, or transition_duration.
        compare: less, less_equal, greater, greater_equal, or equal.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_TRANSITION_RULE,
                {
                    "path": path,
                    "node": node,
                    "getter": getter,
                    "threshold": threshold,
                    "compare": compare,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_conduit_rule(
        path: str,
        node: str,
        getter: str,
        threshold: float,
        compare: str = "less",
        player: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace a conduit rule with one getter compared to threshold.

        getter matches animblueprint_set_transition_rule, except state_weight returns InvalidRequest.
        Time getters require player, the guid of an asset player in this Blueprint. PlayerNotFound means it is missing.
        transition_duration does not use a player.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_CONDUIT_RULE,
                _with_optionals(
                    {
                        "path": path,
                        "node": node,
                        "getter": getter,
                        "threshold": threshold,
                        "compare": compare,
                        "compile": compile,
                        "save": save,
                    },
                    player=player,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_pin_binding(
        path: str,
        node: str,
        property: str,
        variable: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Bind an optional pin property to a member variable, or clear it.

        property comes from optional_pins. An empty variable removes the binding.
        VariableNotFound means the variable is missing. InvalidType means the types differ.
        A connected pin returns PinConnected.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_PIN_BINDING,
                {
                    "path": path,
                    "node": node,
                    "property": property,
                    "variable": variable,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_add_blend_list_pose(
        path: str,
        node: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add one pose to a Blend Poses by Int node.

        NodeNotBlendList means the node is not Blend Poses by Int.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_BLEND_LIST_POSE,
                {"path": path, "node": node, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_remove_blend_list_pose(
        path: str,
        node: str,
        index: int,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one pose from a Blend Poses by Int node.

        index is the BlendPose pin index. BlendPoseNotFound means that index is missing.
        NodeNotBlendList means the node is not Blend Poses by Int.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_REMOVE_BLEND_LIST_POSE,
                {"path": path, "node": node, "index": index, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_ik(
        path: str,
        node: str,
        bone: Optional[str] = None,
        effector: Optional[dict[str, float]] = None,
        effector_space: Optional[str] = None,
        effector_bone: Optional[str] = None,
        joint_target: Optional[dict[str, float]] = None,
        allow_stretching: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set Two Bone IK bone, effector, or stretch. effector_space: world, component, parent_bone, or bone."""
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_IK,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    bone=bone,
                    effector=effector,
                    effector_space=effector_space,
                    effector_bone=effector_bone,
                    joint_target=joint_target,
                    allow_stretching=allow_stretching,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_modify_bone(
        path: str,
        node: str,
        bone: Optional[str] = None,
        translation: Optional[dict[str, float]] = None,
        rotation: Optional[dict[str, float]] = None,
        scale: Optional[dict[str, float]] = None,
        translation_mode: Optional[str] = None,
        rotation_mode: Optional[str] = None,
        scale_mode: Optional[str] = None,
        translation_space: Optional[str] = None,
        rotation_space: Optional[str] = None,
        scale_space: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set a Modify Bone node. Modes are ignore, replace, or additive. Spaces match effector_space."""
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_MODIFY_BONE,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    bone=bone,
                    translation=translation,
                    rotation=rotation,
                    scale=scale,
                    translation_mode=translation_mode,
                    rotation_mode=rotation_mode,
                    scale_mode=scale_mode,
                    translation_space=translation_space,
                    rotation_space=rotation_space,
                    scale_space=scale_space,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_additive(
        path: str,
        node: str,
        alpha: float,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the alpha of an Apply Additive node. A connected alpha pin returns PinConnected."""
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_ADDITIVE,
                {"path": path, "node": node, "alpha": alpha, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_node(
        path: str,
        node: str,
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Move a node owned by this Anim Blueprint. Pass x, y, or both.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_NODE,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    x=x,
                    y=y,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_rename_cache(
        path: str,
        node: str,
        name: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename a Save Cached Pose. CacheExists means that name is already used.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_RENAME_CACHE,
                {"path": path, "node": node, "name": name, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_rename_state_machine(
        path: str,
        state_machine: str,
        name: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename a state machine graph owned by this Anim Blueprint. GraphExists means that name is already used."""
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_RENAME_STATE_MACHINE,
                {"path": path, "state_machine": state_machine, "name": name, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_list_blend_layers(path: str, node: str) -> dict[str, Any]:
        """List Layered Bone Blend layers. Each layer has index, weight, and bones with bone and depth."""
        return _unwrap(client.call(messages.ANIMBLUEPRINT_LIST_BLEND_LAYERS, {"path": path, "node": node}))

    @mcp.tool()
    def animblueprint_add_blend_pose(
        path: str,
        node: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add one blend pose to a Layered Bone Blend.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_BLEND_POSE,
                {"path": path, "node": node, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_remove_blend_pose(
        path: str,
        node: str,
        index: int,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one blend pose. index does not include the base pose.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_REMOVE_BLEND_POSE,
                {"path": path, "node": node, "index": index, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_blend_layer(
        path: str,
        node: str,
        index: int,
        bones: Optional[list[dict[str, Any]]] = None,
        weight: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace the bone filters on one blend layer.

        bones entries are {bone, depth}. depth defaults to 0 and must be >= 0. An empty list clears the filters.
        BoneNotFound means the bone is missing from the target skeleton.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_BLEND_LAYER,
                _with_optionals(
                    {"path": path, "node": node, "index": index, "compile": compile, "save": save},
                    bones=bones,
                    weight=weight,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_pin_visibility(
        path: str,
        node: str,
        property: str,
        shown: bool,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Show or hide an optional property pin.

        property comes from optional_pins on animblueprint_list_nodes.
        PinNotToggleable means the pin cannot change visibility. PinConnected means it is linked and cannot be hidden.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_PIN_VISIBILITY,
                {
                    "path": path,
                    "node": node,
                    "property": property,
                    "shown": shown,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_slot(
        path: str,
        node: str,
        slot: Optional[str] = None,
        always_update_source: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the slot name or source update flag on a Slot node owned by this Anim Blueprint.

        node is the guid from animblueprint_list_slots. Pass at least one field. slot must not be empty.
        Inherited nodes return InheritedNode.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_SLOT,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    slot=slot,
                    always_update_source=always_update_source,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_layer(
        path: str,
        node: str,
        interface: Optional[str] = None,
        layer: Optional[str] = None,
        instance_class: Optional[str] = None,
        tag: Optional[str] = None,
        receive_notifies: Optional[bool] = None,
        propagate_notifies: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the interface, layer, instance class, tag, or notify flags on a linked animation node.

        node is the guid from animblueprint_list_layers. Pass at least one field.
        An empty interface, instance_class, layer, or tag clears it.
        interface and layer apply only to linked_anim_layer.
        receive_notifies and propagate_notifies apply to a linked anim graph.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_LAYER,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    interface=interface,
                    layer=layer,
                    instance_class=instance_class,
                    tag=tag,
                    receive_notifies=receive_notifies,
                    propagate_notifies=propagate_notifies,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_transition(
        path: str,
        node: str,
        crossfade_duration: Optional[float] = None,
        blend_mode: Optional[str] = None,
        logic: Optional[str] = None,
        priority: Optional[int] = None,
        bidirectional: Optional[bool] = None,
        automatic: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set blend and rule fields on a transition owned by this Anim Blueprint.

        node is the transition guid from animblueprint_list_state_machines. Pass at least one field.
        crossfade_duration must be >= 0. blend_mode uses the montage blend option names.
        logic: standard_blend, inertialization, or custom. custom creates the custom transition graph.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_TRANSITION,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    crossfade_duration=crossfade_duration,
                    blend_mode=blend_mode,
                    logic=logic,
                    priority=priority,
                    bidirectional=bidirectional,
                    automatic=automatic,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_add_state(
        path: str,
        state_machine: str,
        name: str,
        x: float = 0,
        y: float = 0,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a state to a state machine owned by this Anim Blueprint.

        state_machine is the name from animblueprint_list_state_machines. StateExists means that name is already used.
        Inherited machines return InheritedGraph.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_STATE,
                {
                    "path": path,
                    "state_machine": state_machine,
                    "name": name,
                    "x": x,
                    "y": y,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_add_conduit(
        path: str,
        state_machine: str,
        name: str,
        x: float = 0,
        y: float = 0,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a conduit to a state machine owned by this Anim Blueprint.

        state_machine and name match animblueprint_add_state.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_CONDUIT,
                {
                    "path": path,
                    "state_machine": state_machine,
                    "name": name,
                    "x": x,
                    "y": y,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_rename_state(
        path: str,
        node: str,
        name: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename a state or conduit owned by this Anim Blueprint.

        node is the guid from animblueprint_list_state_machines. NodeNotState means it is neither.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_RENAME_STATE,
                {"path": path, "node": node, "name": name, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_remove_state(
        path: str,
        node: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove a state or conduit and the transitions connected to it.

        The entry node returns NodeNotDeletable.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_REMOVE_STATE,
                {"path": path, "node": node, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_add_transition(
        path: str,
        state_machine: str,
        from_state: str,
        to_state: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a transition between two states or conduits.

        from_state and to_state are names in that state machine. StateNotFound means a name is missing.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_TRANSITION,
                {
                    "path": path,
                    "state_machine": state_machine,
                    "from": from_state,
                    "to": to_state,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_remove_transition(
        path: str,
        node: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one transition. node is its guid.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_REMOVE_TRANSITION,
                {"path": path, "node": node, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_entry(
        path: str,
        state_machine: str,
        state: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Point a state machine entry at a state or conduit.

        An entry that already points there does not check out.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_ENTRY,
                {
                    "path": path,
                    "state_machine": state_machine,
                    "state": state,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_list_nodes(
        path: str,
        graph: str,
        offset: int = 0,
        limit: int = 100,
        node_fields: Optional[list[str]] = None,
        max_nodes: int = 5000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """List nodes and pins in one Anim Blueprint graph.

        graph is the name from animblueprint_list_graphs. GraphAmbiguous means more than one graph has that name.
        GraphNotFound includes error.details {kind, requested, candidates} with up to 5 graph names.
        A pin direction is input or output. linked_to entries have node and pin.
        default_value is empty when the pin is connected.
        optional_pins entries have property, shown, and can_toggle.
        offset/limit page the node list (limit defaults to 100; pass 0 for every node, max 2000).
        node_fields keeps only the named fields on each node: guid, class, title, x, y, pins, optional_pins;
        the default is compact (guid, class, title), so pass ["*"] or explicit fields to include pins.
        max_nodes (1-100000, default 5000) and max_seconds (0.1-120, default 10) bound the scan; the
        result has total, total_exact, offset, limit, count, truncated, scan_truncated, scanned_nodes,
        max_nodes, stopped_reason (nodes or time), and elapsed_ms.
        """
        params: dict[str, Any] = {
            "path": path,
            "graph": graph,
            "offset": offset,
            "limit": limit,
            "max_nodes": max_nodes,
            "max_seconds": max_seconds,
        }
        if node_fields is not None:
            params["node_fields"] = node_fields
        return _unwrap(client.call(messages.ANIMBLUEPRINT_LIST_NODES, params))

    @mcp.tool()
    def animblueprint_list_nodes_many(items: list[dict[str, Any]]) -> dict[str, Any]:
        """Run animblueprint_list_nodes for 1 to 20 parameter sets.

        Each item uses the same keys as animblueprint_list_nodes: path, graph, offset, limit, and
        node_fields. items keeps the input order; every entry has ok, input, and either result
        or error. failed is the number of entries that returned an error.
        """
        return _call_many(
            client,
            messages.ANIMBLUEPRINT_LIST_NODES,
            items,
            max_items=20,
            item_keys=(
                "path",
                "graph",
                "offset",
                "limit",
                "node_fields",
                "max_nodes",
                "max_seconds",
            ),
        )

    @mcp.tool()
    def animblueprint_set_pin(
        path: str,
        node: str,
        pin: str,
        value: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the default value of an unconnected pin.

        value is the pin default text, such as true or 0.5. A connected pin returns PinConnected.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_PIN,
                {"path": path, "node": node, "pin": pin, "value": value, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_add_node(
        path: str,
        graph: str,
        node_class: str,
        x: float = 0,
        y: float = 0,
        animation: Optional[str] = None,
        cache_name: Optional[str] = None,
        instance_class: Optional[str] = None,
        tag: Optional[str] = None,
        interface: Optional[str] = None,
        layer: Optional[str] = None,
        enum: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a pose-graph node to an animation graph or a state graph.

        node_class selects the node (sequence_player, blendspace_player, sequence_evaluator, aim_offset, blends,
        IK, cached pose, linked graph/layer, ...). linked_anim_graph and linked_anim_layer take instance_class
        and tag; a layer also takes interface and layer. blend_by_enum requires enum. animation applies to asset
        players and must match the skeleton. use_cached_pose requires cache_name. CacheNotFound, LayerNotFound,
        EnumNotFound, LinkedSelf, and SkeletonMismatch are reported. Full node_class list: README `animblueprint_add_node`.
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_ADD_NODE,
                _with_optionals(
                    {
                        "path": path,
                        "graph": graph,
                        "node_class": node_class,
                        "x": x,
                        "y": y,
                        "compile": compile,
                        "save": save,
                    },
                    animation=animation,
                    cache_name=cache_name,
                    instance_class=instance_class,
                    tag=tag,
                    interface=interface,
                    layer=layer,
                    enum=enum,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_state(
        path: str,
        node: str,
        type: Optional[str] = None,
        animation: Optional[str] = None,
        entered: Optional[str] = None,
        left: Optional[str] = None,
        fully_blended: Optional[str] = None,
        always_reset: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set a state's type or its single animation.

        type is single_animation or blend_graph. animation is an AnimSequence or AnimComposite.
        An empty result pin receives a new Sequence Player. A result already connected to another
        kind of node returns StateOccupied. A connected player that cannot use the animation returns
        AssetNotSupported. A conduit returns NodeNotState.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_STATE,
                _with_optionals(
                    {"path": path, "node": node, "compile": compile, "save": save},
                    type=type,
                    animation=animation,
                    entered=entered,
                    left=left,
                    fully_blended=fully_blended,
                    always_reset=always_reset,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_connect(
        path: str,
        from_node: str,
        from_pin: str,
        to_node: str,
        to_pin: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Connect two pins. Node arguments are guids from animblueprint_list_nodes or animblueprint_add_node.

        PinNotFound means the pin is missing. ConnectionRejected means the schema refused the link.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_CONNECT,
                {
                    "path": path,
                    "from_node": from_node,
                    "from_pin": from_pin,
                    "to_node": to_node,
                    "to_pin": to_pin,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_disconnect(
        path: str,
        from_node: str,
        from_pin: str,
        to_node: str,
        to_pin: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Break one pin link. disconnected is false when the pins were not linked.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_DISCONNECT,
                {
                    "path": path,
                    "from_node": from_node,
                    "from_pin": from_pin,
                    "to_node": to_node,
                    "to_pin": to_pin,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_remove_node(
        path: str,
        node: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one pose-graph node by guid.

        Entry and result nodes return NodeNotDeletable. States, conduits, and transitions use the state machine tools.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_REMOVE_NODE,
                {"path": path, "node": node, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_override(
        path: str,
        node: str,
        animation: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set or clear a parent player override.

        node is the parent node's guid. An empty animation removes this Blueprint's override.
        Setting the authored asset, or the asset already chosen by a higher parent, also removes the local override.
        removed is true when the local override was removed. NodeNotInherited means the node is owned here.
        compile defaults to true.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_OVERRIDE,
                {"path": path, "node": node, "animation": animation, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def animblueprint_set_settings(
        path: str,
        use_multi_threaded_animation_update: Optional[bool] = None,
        warn_about_blueprint_usage: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set multi-threaded update or blueprint-usage warnings.

        Pass at least one setting. compile defaults to true because the generated class copies the thread flag.
                
        """
        return _unwrap(
            client.call(
                messages.ANIMBLUEPRINT_SET_SETTINGS,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    use_multi_threaded_animation_update=use_multi_threaded_animation_update,
                    warn_about_blueprint_usage=warn_about_blueprint_usage,
                ),
                timeout=timeout,
            )
        )
