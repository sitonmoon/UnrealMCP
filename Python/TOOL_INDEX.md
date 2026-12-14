# UnrealMCP Tool Index

<!-- BEGIN GENERATED: tool-index -->
Generated from `src/unrealmcp/tools/` recursively by `tool_index.py --write`. 816 tools. Do not edit by hand.

## Namespaces

`UNREALMCP_TOOLSET` filters by these names. Start with `asset` for discovery, `level` for the open world, and the type-specific namespace for deeper reads. Prefix a token with `@` to expand a preset (`@core`, `@level`, `@ui`, `@anim`, `@content`, `@perf`); the preset lists and tool counts are in `README.md`.

| Namespace | Tools | Purpose |
| --- | --- | --- |
| `anim` | 73 | AnimSequence, Montage, Composite, BlendSpace, Skeleton |
| `animblueprint` | 46 | Animation Blueprint graph, state machines, variables |
| `asset` | 46 | Asset search, info, references, collections, import/save, move/rename/delete |
| `audio` | 2 | SoundWave import and audio asset info |
| `behaviortree` | 29 | Behavior Tree assets, graph nodes, and blackboard bindings |
| `blackboard` | 13 | Blackboard Data keys, parent chain, and key types |
| `blueprint` | 102 | Blueprint graphs, nodes, variables, functions, components |
| `console` | 2 | Editor console commands |
| `curve` | 7 | Curve assets and keys |
| `curvetable` | 9 | CurveTable rows and channels |
| `dataasset` | 2 | DataAsset schema and values |
| `datatable` | 10 | DataTable rows, CSV/JSON import and export |
| `editor` | 6 | Editor status, readiness, quit |
| `enum` | 6 | User Defined Enum values |
| `fbx` | 1 | FBX static/skeletal mesh and animation import |
| `gas` | 16 | Gameplay Ability System components, abilities, effects, attributes, tags |
| `input` | 11 | Action and axis mappings |
| `level` | 120 | Open world actors (spatial search), components, levels, streaming, selection |
| `logs` | 3 | Saved log files and text search |
| `material` | 24 | Material and instance parameters, expressions, settings |
| `messagelog` | 2 | Editor Message Log |
| `mpc` | 7 | Material Parameter Collections |
| `niagara` | 44 | Niagara systems, emitters, modules, renderers, data interfaces |
| `particle` | 1 | Cascade particle systems: emitters, modules, and LODs |
| `perf` | 37 | Frame timing, hitches, CSV/stat captures, memory snapshot |
| `physicsasset` | 1 | Physics Asset bodies, shapes, and constraints |
| `pie` | 27 | Play-In-Editor runtime actors, camera, world state, UMG, input gestures, and capture |
| `poseasset` | 1 | Pose Asset poses and tracks |
| `project` | 1 | Project-wide text reference scan |
| `sequencer` | 49 | Level Sequences, tracks, sections, keys |
| `skeletalmesh` | 10 | Skeletal Mesh info, materials, sockets, LODs |
| `sourcecontrol` | 9 | Perforce status, checkout, sync, history |
| `staticmesh` | 9 | Static Mesh info, materials, sockets, LODs |
| `stats` | 1 | UnrealMCP execution statistics |
| `stringtable` | 8 | String Table entries |
| `struct` | 5 | User Defined Struct fields |
| `texture` | 8 | Texture, render target, and volume texture info, import, and source rebuild |
| `vectorfield` | 1 | Vector Field assets |
| `widget` | 67 | Widget Blueprint tree, styles, bindings, animations, capture |

## anim

| Tool | Summary |
| --- | --- |
| `anim_blendspace_get_info` | Get a BlendSpace or Aim Offset: axes, sample animations, and sample coordinates. |
| `anim_blendspace_set_samples` | Replace BlendSpace samples, and optionally the axis bounds. |
| `anim_composite_add_segment` | Add an AnimSequence or AnimComposite segment. |
| `anim_composite_create` | Create an AnimComposite. |
| `anim_composite_get_info` | Get an AnimComposite length, rate scale, additive type, preview pose, and segment count. |
| `anim_composite_list_segments` | List AnimComposite segments in playback order. |
| `anim_composite_remove_segment` | Remove one AnimComposite segment. The last segment can be removed. |
| `anim_composite_set_segment` | Update one AnimComposite segment. |
| `anim_composite_set_settings` | Set an AnimComposite rate scale or preview base pose. |
| `anim_montage_add_segment` | Append or insert an AnimSequence or AnimComposite segment on an existing montage slot. |
| `anim_montage_add_slot` | Add a montage slot track. |
| `anim_montage_create` | Create an AnimMontage. |
| `anim_montage_get_info` | Get an AnimMontage's length, blend in/out, auto blend out, sync group, preview base pose, and section, slot, and notify counts. |
| `anim_montage_get_info_many` | Get 1 to 20 AnimMontage info payloads. |
| `anim_montage_list_sections` | List montage sections: name, start_time, end_time, next_section, and slot. |
| `anim_montage_list_segments` | List montage slot segments: group, animation, start position, anim range, play rate, and loop count. |
| `anim_montage_remove_section` | Remove a montage section by name. |
| `anim_montage_remove_segment` | Remove one montage segment. The slot track stays, even when it becomes empty. |
| `anim_montage_remove_slot` | Remove a montage slot track. The last slot cannot be removed. |
| `anim_montage_set_blend` | Set montage blend in/out time, option, custom curve, or blend-out trigger time. |
| `anim_montage_set_section` | Update a montage section, or create it when name is missing and start_time is set. |
| `anim_montage_set_segment` | Update one montage segment. |
| `anim_montage_set_settings` | Set montage rate scale, auto blend out, sync group, or preview base pose. |
| `anim_montage_set_slot` | Rename a montage slot or move its Skeleton slot into a group. |
| `anim_sequence_add_notifies` | Add 1 to 20 notifies to one AnimSequence, AnimMontage, or AnimComposite. |
| `anim_sequence_add_sync_marker` | Add a sync marker. |
| `anim_sequence_capture` | Render an Animation Sequence at one time as an isolated PNG. |
| `anim_sequence_get_bone_pose` | Get one bone's local pose at a time. |
| `anim_sequence_get_curve` | Get one float curve's times and values. |
| `anim_sequence_get_info` | Get an AnimSequence's length, frame rate, additive type, root motion, and notify/curve counts. |
| `anim_sequence_get_info_many` | Get 1 to 20 AnimSequence info payloads. |
| `anim_sequence_list_bone_tracks` | List bone names that have raw animation tracks on an AnimSequence. |
| `anim_sequence_list_curves` | List float curve names on an AnimSequence. |
| `anim_sequence_list_notifies` | List notifies on an AnimSequence, AnimMontage, or AnimComposite. |
| `anim_sequence_list_sync_markers` | List authored sync markers: name, time, and notify track. |
| `anim_sequence_offset_bone` | Add a local rotation or translation offset to every key of one bone. |
| `anim_sequence_remove_notify` | Remove a notify by index, or every notify with the given name. |
| `anim_sequence_remove_sync_marker` | Remove every sync marker with this name. |
| `anim_sequence_set_additive` | Set an AnimSequence's additive type and base pose. |
| `anim_sequence_set_curve` | Replace a float curve on an AnimSequence. |
| `anim_sequence_set_notify` | Update one notify's time, duration, name, or track. |
| `anim_sequence_set_settings` | Set AnimSequence play rate and root motion. |
| `anim_skeleton_add_curves` | Add 1 to 20 curve names on a Skeleton. |
| `anim_skeleton_add_notify` | Add a notify name on the Skeleton. |
| `anim_skeleton_add_slot` | Register a Skeleton animation slot. |
| `anim_skeleton_add_slot_group` | Add an empty Skeleton animation slot group. |
| `anim_skeleton_add_socket` | Add a socket to a Skeleton. |
| `anim_skeleton_add_sync_marker` | Add a sync marker name on the Skeleton. |
| `anim_skeleton_add_virtual_bone` | Add a Skeleton virtual bone from source to target. |
| `anim_skeleton_get_info` | Get a Skeleton bone tree, preview mesh, and name counts. |
| `anim_skeleton_get_info_many` | Get 1 to 20 Skeleton info payloads with the default compact bone fields. |
| `anim_skeleton_get_ref_pose` | Read the reference (bind) pose of a Skeleton, SkeletalMesh, or Animation Sequence. |
| `anim_skeleton_list_blend_profiles` | List Skeleton blend profiles. |
| `anim_skeleton_list_curves` | List Skeleton curve names. |
| `anim_skeleton_list_notifies` | List notify names stored on the Skeleton. |
| `anim_skeleton_list_retarget_sources` | List Skeleton retarget sources. |
| `anim_skeleton_list_slots` | List Skeleton animation slot groups and the slot names in each group. |
| `anim_skeleton_list_sockets` | List sockets stored on a Skeleton. |
| `anim_skeleton_list_sync_markers` | List sync marker names stored on the Skeleton. |
| `anim_skeleton_list_virtual_bones` | List Skeleton virtual bones. |
| `anim_skeleton_remove_curve` | Remove a curve name from the Skeleton. |
| `anim_skeleton_remove_notify` | Remove a notify name from the Skeleton. |
| `anim_skeleton_remove_slot` | Remove one Skeleton animation slot name. |
| `anim_skeleton_remove_slot_group` | Remove a Skeleton animation slot group and every slot name in it. |
| `anim_skeleton_remove_socket` | Remove one Skeleton socket by name. |
| `anim_skeleton_remove_sync_marker` | Remove a sync marker name from the Skeleton. |
| `anim_skeleton_remove_virtual_bone` | Remove one Skeleton virtual bone. |
| `anim_skeleton_rename_slot` | Rename a Skeleton animation slot. |
| `anim_skeleton_rename_virtual_bone` | Rename a Skeleton virtual bone. |
| `anim_skeleton_set_preview_mesh` | Set or clear a Skeleton preview mesh. |
| `anim_skeleton_set_retarget_mode` | Set a bone's translation retarget mode. |
| `anim_skeleton_set_slot_group` | Move a Skeleton animation slot into a group. |
| `anim_skeleton_set_socket` | Update a Skeleton socket's name, bone, or relative transform. |

## animblueprint

| Tool | Summary |
| --- | --- |
| `animblueprint_add_blend_list_pose` | Add one pose to a Blend Poses by Int node. |
| `animblueprint_add_blend_pose` | Add one blend pose to a Layered Bone Blend. |
| `animblueprint_add_conduit` | Add a conduit to a state machine owned by this Anim Blueprint. |
| `animblueprint_add_node` | Add a pose-graph node to an animation graph or a state graph. |
| `animblueprint_add_state` | Add a state to a state machine owned by this Anim Blueprint. |
| `animblueprint_add_transition` | Add a transition between two states or conduits. |
| `animblueprint_connect` | Connect two pins. Node arguments are guids from animblueprint_list_nodes or animblueprint_add_node. |
| `animblueprint_create` | Create an Anim Blueprint or an Animation Layer Interface. |
| `animblueprint_disconnect` | Break one pin link. disconnected is false when the pins were not linked. |
| `animblueprint_get_info` | Get an Anim Blueprint's skeleton, preview, parent class, and graph counts. |
| `animblueprint_list_blend_layers` | List Layered Bone Blend layers. Each layer has index, weight, and bones with bone and depth. |
| `animblueprint_list_graphs` | List Anim Blueprint graphs, including inherited parent graphs. |
| `animblueprint_list_layers` | List Linked Anim Graph and Linked Anim Layer nodes. |
| `animblueprint_list_nodes` | List nodes and pins in one Anim Blueprint graph. |
| `animblueprint_list_nodes_many` | Run animblueprint_list_nodes for 1 to 20 parameter sets. |
| `animblueprint_list_overrides` | List this Anim Blueprint's parent animation overrides. |
| `animblueprint_list_players` | List asset player nodes in this Anim Blueprint and its parents. |
| `animblueprint_list_slots` | List Slot nodes. slot is the gameplay slot name. |
| `animblueprint_list_state_machines` | List state machines, their states, conduits, transitions, and each state's direct players. |
| `animblueprint_remove_blend_list_pose` | Remove one pose from a Blend Poses by Int node. |
| `animblueprint_remove_blend_pose` | Remove one blend pose. index does not include the base pose. |
| `animblueprint_remove_node` | Remove one pose-graph node by guid. |
| `animblueprint_remove_state` | Remove a state or conduit and the transitions connected to it. |
| `animblueprint_remove_transition` | Remove one transition. node is its guid. |
| `animblueprint_rename_cache` | Rename a Save Cached Pose. CacheExists means that name is already used. |
| `animblueprint_rename_state` | Rename a state or conduit owned by this Anim Blueprint. |
| `animblueprint_rename_state_machine` | Rename a state machine graph owned by this Anim Blueprint. GraphExists means that name is already used. |
| `animblueprint_set_additive` | Set the alpha of an Apply Additive node. A connected alpha pin returns PinConnected. |
| `animblueprint_set_blend_layer` | Replace the bone filters on one blend layer. |
| `animblueprint_set_conduit_rule` | Replace a conduit rule with one getter compared to threshold. |
| `animblueprint_set_entry` | Point a state machine entry at a state or conduit. |
| `animblueprint_set_ik` | Set Two Bone IK bone, effector, or stretch. effector_space: world, component, parent_bone, or bone. |
| `animblueprint_set_layer` | Set the interface, layer, instance class, tag, or notify flags on a linked animation node. |
| `animblueprint_set_modify_bone` | Set a Modify Bone node. Modes are ignore, replace, or additive. Spaces match effector_space. |
| `animblueprint_set_node` | Move a node owned by this Anim Blueprint. Pass x, y, or both. |
| `animblueprint_set_override` | Set or clear a parent player override. |
| `animblueprint_set_pin` | Set the default value of an unconnected pin. |
| `animblueprint_set_pin_binding` | Bind an optional pin property to a member variable, or clear it. |
| `animblueprint_set_pin_visibility` | Show or hide an optional property pin. |
| `animblueprint_set_player` | Set the animation, sync group, or playback values on a player owned by this Anim Blueprint. |
| `animblueprint_set_preview` | Set the preview mesh, preview Anim Blueprint, application method, or tag. |
| `animblueprint_set_settings` | Set multi-threaded update or blueprint-usage warnings. |
| `animblueprint_set_slot` | Set the slot name or source update flag on a Slot node owned by this Anim Blueprint. |
| `animblueprint_set_state` | Set a state's type or its single animation. |
| `animblueprint_set_transition` | Set blend and rule fields on a transition owned by this Anim Blueprint. |
| `animblueprint_set_transition_rule` | Replace a transition rule with one getter compared to threshold. |

## asset

| Tool | Summary |
| --- | --- |
| `asset_close_editors` | Close asset editors. Pass paths, or all=true, but not both. |
| `asset_collection_add` | Add /Game assets to a static collection. paths has 1 to 100 exact asset paths. |
| `asset_collection_remove` | Remove /Game assets from a static collection. paths has 1 to 100 exact asset paths. |
| `asset_create` | Create an asset of any class at an exact /Game package path. |
| `asset_create_collection` | Create a Content Browser collection. |
| `asset_create_folder` | Create an empty /Game folder. Missing parent folders are created too. |
| `asset_delete` | Delete one exact /Game asset. This is the default delete tool; call it once per asset. |
| `asset_delete_collection` | Delete one collection. share is local, private, or shared. |
| `asset_delete_folder` | Delete one /Game folder and everything inside it, including subfolders. |
| `asset_delete_many` | Delete up to 10 /Game assets that reference each other. Paths must be exact. |
| `asset_duplicate` | Copy one /Game asset to a new package path. The source asset is not changed. |
| `asset_duplicate_folder` | Copy one /Game folder to a new folder path. The source folder and its assets stay in place. |
| `asset_duplicate_many` | Copy 1 to 20 /Game assets. duplicates is [{path, destination}]. The sources are not changed. |
| `asset_exists` | Check whether one /Game asset exists without raising AssetNotFound. |
| `asset_fixup_redirectors` | Fix up redirectors in a /Game folder or on one redirector asset, like the Content Browser command. |
| `asset_get_delete_plan` | Predict whether one asset can be deleted without force (read-only). |
| `asset_get_folder_references` | Summarize packages outside a folder that reference assets inside it. |
| `asset_get_info` | Get type, package path, filesystem path, native class, and redirector state for a uasset. |
| `asset_get_info_many` | Get type, package path, filesystem path, native class, and redirector state for 1 to 20 uassets. |
| `asset_get_properties` | Read editable reflected properties of any /Game asset as JSON. |
| `asset_get_properties_many` | Read editable properties for 1 to 20 assets of any class. |
| `asset_get_reference_report` | Classify the references to or from one asset (read-only, Asset Registry based). |
| `asset_get_references_many` | Run asset_get_reference_report for 1 to 20 parameter sets. |
| `asset_import` | Import any editor-supported file into one asset. |
| `asset_import_many` | Run asset_import for 1 to 20 parameter sets. |
| `asset_list_collection_assets` | List object paths in one static collection. Paging matches asset_search. |
| `asset_list_collections` | List Content Browser collections. |
| `asset_list_dirty` | List dirty packages that asset_save_dirty would try to save. |
| `asset_list_editors` | List assets that currently have an editor open. |
| `asset_locate` | Sync the Content Browser to a uasset and optionally open its editor. |
| `asset_move` | Move one /Game asset to a new package path, or rename it in its current folder. |
| `asset_move_folder` | Move one /Game folder to a new folder path, or rename it in its current parent. |
| `asset_move_many` | Move 1 to 20 /Game assets in one call. moves is [{path, destination}]. |
| `asset_reimport` | Reimport an asset from its recorded source file, or from file when set. |
| `asset_reload` | Reload one loaded /Game package from disk. |
| `asset_rename_collection` | Rename a collection. new_share defaults to the current share. |
| `asset_rename_many` | Rename 1 to 20 /Game assets in their current folders. renames is [{path, new_name}]. |
| `asset_reparent_collection` | Move a collection under another collection, or to the root when parent is empty. |
| `asset_resave` | Resave 1 to 20 existing /Game assets without changing their properties. |
| `asset_save` | Save one loaded /Game package. |
| `asset_save_dirty` | Save every dirty package the editor would include in Save All. |
| `asset_search` | Search uasset records in the Asset Registry. |
| `asset_search_by_property` | Find assets whose editable property matches a value. |
| `asset_set_properties` | Patch editable reflected properties on any /Game asset. |
| `asset_set_properties_many` | Patch editable properties on 1 to 20 assets of any class. |
| `asset_set_tags` | Write Asset Registry tags that are editable AssetRegistrySearchable properties. |

## audio

| Tool | Summary |
| --- | --- |
| `audio_get_info` | Get one audio asset: SoundWave, SoundCue, SoundClass, or a related audio asset. |
| `audio_import` | Import one .wav as a SoundWave. |

## behaviortree

| Tool | Summary |
| --- | --- |
| `behaviortree_add_composite_decorator` | Attach an AND/OR/NOT composite decorator built from one or more inner decorators. |
| `behaviortree_add_decorator` | Attach a decorator (UBTDecorator subclass) to a behavior tree node. |
| `behaviortree_add_inner_decorator` | Add a decorator inside an existing composite decorator's logic graph. |
| `behaviortree_add_logic_node` | Add an AND/OR/NOT logic node inside a composite decorator graph. |
| `behaviortree_add_node` | Add a composite or task node under a root/composite parent and compile the tree. |
| `behaviortree_add_service` | Attach a service (UBTService subclass) to a composite or task node. |
| `behaviortree_auto_arrange` | Lay the tree out deterministically in a depth/row grid and report how many nodes moved. |
| `behaviortree_build` | Build or replace the whole tree from a nested JSON spec with a single compile and save. |
| `behaviortree_create` | Create a Behavior Tree asset with a graph, root node, and an optional root composite. |
| `behaviortree_duplicate_node` | Deep-copy a node subtree, including decorators, services, composite decorator graphs, properties, and blackboard keys. |
| `behaviortree_export` | Export the tree as the nested spec accepted by behaviortree_build, for backup or round-trip editing. |
| `behaviortree_get_info` | Get a Behavior Tree's blackboard, graph state, root guid, and node counts. |
| `behaviortree_get_node` | Get one graph node's detail: parent, children, decorators, services, selectors, and composite decorator graph. |
| `behaviortree_get_runtime` | Read running Behavior Tree components in the Play-In-Editor world. |
| `behaviortree_get_tree` | Read the nested behavior tree structure from the graph. |
| `behaviortree_list_node_classes` | List composite, task, decorator, and service classes usable as behavior tree nodes. |
| `behaviortree_list_nodes` | List behavior tree graph nodes in pre-order with parent, child index, and depth. |
| `behaviortree_move_node` | Move a node under a new parent and/or to a child index, then compile the tree. |
| `behaviortree_remove_auxiliary` | Remove a decorator, service, or composite decorator from its owner node. |
| `behaviortree_remove_node` | Remove a graph node, optionally with its whole subtree. |
| `behaviortree_reorder_auxiliary` | Reorder a decorator or service among its siblings on the same owner node. |
| `behaviortree_set_blackboard` | Bind or clear the tree's blackboard and report selectors that no longer resolve. |
| `behaviortree_set_composite_decorator` | Rename a composite decorator or swap its root AND/OR logic while keeping its children. |
| `behaviortree_set_node_blackboard_key` | Point a node's blackboard selector at a blackboard key, or clear it with an empty key. |
| `behaviortree_set_node_blackboard_keys_many` | Point up to 50 node selectors at blackboard keys and compile the tree once. |
| `behaviortree_set_node_properties_many` | Patch properties on up to 50 nodes and compile the tree once. |
| `behaviortree_set_node_property` | Patch editable properties on a node instance (task, composite, decorator, or service). |
| `behaviortree_set_runtime_blackboard` | Write one blackboard key on a running Behavior Tree component in PIE. |
| `behaviortree_validate` | Rebuild the graph and report structural, blackboard, subtree, and decorator issues. |

## blackboard

| Tool | Summary |
| --- | --- |
| `blackboard_add_key` | Add one key to a Blackboard Data asset and return the stored key row. |
| `blackboard_add_keys_many` | Add up to 100 keys in one call and refresh key ids/propagation once. |
| `blackboard_build` | Build or replace a blackboard's own keys from an exported key spec. |
| `blackboard_create` | Create a Blackboard Data asset with optional keys and a parent blackboard. |
| `blackboard_export` | Export blackboard keys as the spec accepted by blackboard_build. |
| `blackboard_get_info` | Get a Blackboard Data asset's keys summary, parent, validity, issues, and referencing trees. |
| `blackboard_list_key_types` | List instantiable Blackboard key type classes and the parameters each accepts. |
| `blackboard_list_keys` | List blackboard keys with stable key ids, order, and type parameters. |
| `blackboard_remove_key` | Remove an own key from a Blackboard Data asset. |
| `blackboard_remove_keys_many` | Remove up to 100 own keys in one checkout/save. |
| `blackboard_set_key` | Update a key's name, type, type parameters, description, category, or sync flag. |
| `blackboard_set_keys_many` | Update up to 50 existing own keys in one call. |
| `blackboard_set_parent` | Set or clear the parent blackboard and report duplicate key names. |

## blueprint

| Tool | Summary |
| --- | --- |
| `blueprint_add_actor_event` | Bind one actor delegate on that actor's level Blueprint. |
| `blueprint_add_comment` | Add a comment box. color is {r, g, b, a}. Move it later with blueprint_move_node. |
| `blueprint_add_component` | Add an ActorComponent to a Blueprint SCS. |
| `blueprint_add_component_event` | Add a component bound event on an event graph. |
| `blueprint_add_construction_component` | Place an Add Component node in the construction script and create its template. |
| `blueprint_add_create_widget` | Place a Create Widget node and bind its widget class. |
| `blueprint_add_dispatcher` | Add an event dispatcher. parameters match blueprint_add_function and there is no return value. |
| `blueprint_add_event` | Add a custom event on an event graph. graph defaults to the first Ubergraph page. |
| `blueprint_add_event_graph` | Add an event graph. Interfaces, macro libraries, and function libraries return EventGraphNotSupported. |
| `blueprint_add_function` | Add a Blueprint function graph. |
| `blueprint_add_get_subsystem` | Place a Get Subsystem node bound to class_name. |
| `blueprint_add_input_action` | Place an Input Action node on an Actor Blueprint event graph. |
| `blueprint_add_input_axis` | Place an Input Axis event on an Actor Blueprint event graph. |
| `blueprint_add_input_key` | Place an Input Key node on an Actor Blueprint event graph. |
| `blueprint_add_input_touch` | Place one Input Touch node on an Actor Blueprint event graph. |
| `blueprint_add_interface` | Implement an interface on this Blueprint. |
| `blueprint_add_knot` | Add a reroute knot on a K2 graph. Connect its pins with blueprint_connect_pins. |
| `blueprint_add_local_variable` | Add a local variable to a Blueprint function. |
| `blueprint_add_macro` | Add a macro graph. parameters are inputs and returns are outputs. |
| `blueprint_add_node` | Add a K2 node. node_class is a short name such as K2Node_IfThenElse or a /Script class path. |
| `blueprint_add_override` | Add an override for a parent function or event. |
| `blueprint_add_pin` | Add one pin to a Sequence, Make Array/Set/Map, Select, Add/Multiply, or Switch node. |
| `blueprint_add_spawn_actor` | Place a Spawn Actor from Class node and bind its class. |
| `blueprint_add_timeline` | Add a timeline node on an event graph and create its template. |
| `blueprint_add_timeline_track` | Add a timeline track. |
| `blueprint_add_variable` | Add a Blueprint member variable. |
| `blueprint_break_pin_links` | Break every link on a pin, or only the link to to_node/to_pin when both are set. |
| `blueprint_compile` | Compile a Blueprint and return success/failure plus compiler messages. |
| `blueprint_connect_pins` | Connect two pins. Node arguments are guids from blueprint_find_nodes or blueprint_add_node. |
| `blueprint_copy_component` | Copy a component and its descendants to another Actor Blueprint. |
| `blueprint_copy_nodes` | Copy nodes inside one graph. nodes are guids from blueprint_find_nodes. |
| `blueprint_create` | Create a normal Actor/Object Blueprint. |
| `blueprint_duplicate_component` | Duplicate a component and its descendant components on this Blueprint. |
| `blueprint_find_node_references` | Find nodes that reference a function, variable, or event in one Blueprint (read-only). |
| `blueprint_find_nodes` | Find nodes in one K2 graph or every K2 graph on the Blueprint. |
| `blueprint_find_nodes_many` | Run blueprint_find_nodes for 1 to 20 parameter sets. |
| `blueprint_get_child_actor` | Read a Child Actor component's class and the editable properties of its child template. |
| `blueprint_get_class_settings` | Read this Blueprint's class settings. |
| `blueprint_get_collision` | Read collision profile, enabled state, and channel responses on a component template. |
| `blueprint_get_info` | Get Blueprint parent class, generated class, variables, components, functions, and graphs. |
| `blueprint_get_info_many` | Get parent class, variables, functions, and graphs for 1 to 20 Blueprints. |
| `blueprint_get_node` | Read one Blueprint node with resolved links (read-only). |
| `blueprint_get_property` | Get editable CDO or component template properties as JSON. |
| `blueprint_get_property_many` | Run blueprint_get_property for 1 to 20 parameter sets. |
| `blueprint_get_spline` | Read spline points on a component template in local space. |
| `blueprint_list_actor_events` | List BlueprintAssignable delegates on a loaded level actor. |
| `blueprint_list_callables` | List BlueprintCallable and BlueprintPure functions on this Blueprint, its parents, and interfaces. |
| `blueprint_list_component_events` | List BlueprintAssignable multicast delegates on this Blueprint's components. |
| `blueprint_list_component_overrides` | List editable property names that differ from the parent template. |
| `blueprint_list_component_sockets` | List sockets and bones on a scene component template. |
| `blueprint_list_components` | List SCS components, including inherited parent Blueprint components marked inherited=true. |
| `blueprint_list_dispatchers` | List event dispatchers declared on this Blueprint. Each item has name and parameters. |
| `blueprint_list_functions` | List Blueprint functions, custom events, and macros, including signatures. |
| `blueprint_list_graphs` | List Blueprint graphs: event graphs, functions, macros (read-only). |
| `blueprint_list_input_keys` | List keyboard, mouse, and gamepad keys that can be bound in a Blueprint. |
| `blueprint_list_interfaces` | List interfaces implemented by this Blueprint and inherited from its parents. |
| `blueprint_list_links` | List the edges attached to one Blueprint node (read-only). |
| `blueprint_list_local_variables` | List local variables on a Blueprint function. |
| `blueprint_list_overrides` | List parent functions and events this Blueprint can still override. |
| `blueprint_list_timelines` | List timelines on this Blueprint, including length, playback flags, node guid, and tracks. |
| `blueprint_list_variables` | List variables declared on this Blueprint (not inherited native properties). |
| `blueprint_move_node` | Move a node to graph coordinates x, y. |
| `blueprint_open_function` | Open the Blueprint editor and focus a function, macro, or event. |
| `blueprint_recombine_pin` | Recombine a split pin. pin may be the parent pin or one of its sub pins. |
| `blueprint_remove_component` | Remove a component declared on this Blueprint. Inherited components cannot be deleted. |
| `blueprint_remove_dispatcher` | Remove an event dispatcher, its signature graph, and nodes that call or bind it. |
| `blueprint_remove_event` | Remove a custom event. Built-in events cannot be removed. Overrides can be removed. |
| `blueprint_remove_event_graph` | Delete an event graph. The last event graph, and graphs that cannot be deleted, return GraphNotDeletable. |
| `blueprint_remove_function` | Remove a function graph from this Blueprint. UserConstructionScript cannot be removed. |
| `blueprint_remove_interface` | Remove an interface implemented by this Blueprint. |
| `blueprint_remove_local_variable` | Remove a function local variable and variable nodes that reference it in that function. |
| `blueprint_remove_macro` | Remove a macro graph from this Blueprint. |
| `blueprint_remove_node` | Remove a node by guid. Entry nodes, macro terminals, and built-in events return NodeNotDeletable. |
| `blueprint_remove_pin` | Remove one expandable pin. pin is the pin name. PinNotRemovable means that pin must stay. |
| `blueprint_remove_timeline` | Remove a timeline template and its node. |
| `blueprint_remove_timeline_track` | Remove one timeline track by name. |
| `blueprint_remove_variable` | Remove a variable declared on this Blueprint. Inherited variables cannot be removed. |
| `blueprint_rename_event_graph` | Rename an event graph. new_name must not already be used. |
| `blueprint_reset_component_override` | Restore inherited component overrides to the parent template. |
| `blueprint_search_node_references` | Search many Blueprint assets for nodes that reference a function, variable, or event. |
| `blueprint_search_nodes` | Search many Blueprint assets for nodes that match a function, variable, title, or class. |
| `blueprint_set_child_actor` | Set a Child Actor component's class or the editable properties of its child template. |
| `blueprint_set_class_settings` | Change class settings; omitted fields stay unchanged and at least one field is required. |
| `blueprint_set_collision` | Write collision on a component template. At least one of profile, collision_enabled, or responses is required. |
| `blueprint_set_comment` | Change a comment box. node is its guid. At least one of text, width, height, or color is required. |
| `blueprint_set_component` | Rename a component, attach it, set its parent socket or category, or make it the root. |
| `blueprint_set_dispatcher` | Rename an event dispatcher or replace its parameters. There is no return value. |
| `blueprint_set_event` | Change a custom event name, parameters, access, replication, or call_in_editor. |
| `blueprint_set_function` | Replace a function signature and metadata. Omitted fields stay unchanged. |
| `blueprint_set_local_variable` | Change a function local variable. Omitted fields stay unchanged. |
| `blueprint_set_macro` | Replace a macro signature. Passed parameters and returns replace the whole list. |
| `blueprint_set_node_comment` | Set a node's comment. node is its guid. An empty text clears the comment. |
| `blueprint_set_pin_default` | Set a pin default value. value is Unreal export text or an object path. |
| `blueprint_set_properties_many` | Patch 1 to 20 CDO or component property sets on one Blueprint. |
| `blueprint_set_property` | Set editable CDO or component properties from JSON. |
| `blueprint_set_spline` | Replace spline points or set the closed loop on a component template. |
| `blueprint_set_timeline` | Change a timeline name, length, length mode, or playback flags. At least one field is required. |
| `blueprint_set_timeline_track` | Rename a timeline track, replace its keys, or change its curve. |
| `blueprint_set_variable` | Change a member variable declared on this Blueprint. Omitted fields stay unchanged. |
| `blueprint_set_variable_default` | Set an editable Blueprint variable default on the CDO. The Blueprint should already be compiled. |
| `blueprint_split_pin` | Split a struct or vector pin into its member pins. PinNotSplittable means the pin cannot be split. |
| `blueprint_trace_flow` | Walk the exec flow from one node inside a single graph (read-only). |

## console

| Tool | Summary |
| --- | --- |
| `console_exec` | Run one console command the same way as the editor console. |
| `console_python_exec` | Run Python code inside the Unreal Editor and return its captured output. |

## curve

| Tool | Summary |
| --- | --- |
| `curve_create` | Create a CurveFloat, CurveVector, or CurveLinearColor. |
| `curve_eval` | Evaluate a curve at one time. |
| `curve_get_info` | Get a curve's type, channel key counts, and time and value range. |
| `curve_get_info_many` | Get 1 to 20 curve info payloads. |
| `curve_get_keys` | Get every channel on a curve. |
| `curve_set_keys` | Replace one or more channels on a curve. |
| `curve_set_settings` | Update float event flag or linear color adjustments. |

## curvetable

| Tool | Summary |
| --- | --- |
| `curvetable_create` | Create a Curve Table. |
| `curvetable_eval` | Evaluate one Curve Table row at a time. |
| `curvetable_find_rows` | Find Curve Table rows whose curve evaluates to value at time. |
| `curvetable_get_info` | Get a Curve Table's mode, row count, and combined time and value range. |
| `curvetable_get_row` | Get one Curve Table row. |
| `curvetable_list_rows` | List Curve Table row names. |
| `curvetable_remove_rows` | Remove many Curve Table rows in one checkout/save. |
| `curvetable_rename_row` | Rename one Curve Table row. |
| `curvetable_set_rows` | Create or overwrite many Curve Table rows in one checkout/save. |

## dataasset

| Tool | Summary |
| --- | --- |
| `dataasset_get_info` | Get identity for a Data Asset or Primary Data Asset. |
| `dataasset_get_schema` | List editable properties on a Data Asset or Primary Data Asset. |

## datatable

| Tool | Summary |
| --- | --- |
| `datatable_create` | Create a DataTable asset. |
| `datatable_export` | Export the DataTable as CSV or JSON text. |
| `datatable_find_rows` | Find DataTable rows whose columns match values, or list rows when no filter is given. |
| `datatable_get_row` | Get one DataTable row as JSON. |
| `datatable_get_row_count` | Get the number of rows in a DataTable. Returns path and total; does not list row names. |
| `datatable_get_schema` | Get the RowStruct field schema of a DataTable so rows can be authored as JSON. |
| `datatable_import` | Import CSV or JSON text into a DataTable. |
| `datatable_remove_rows` | Remove many DataTable rows in one checkout/save. |
| `datatable_set_rows` | Create or overwrite many DataTable rows in one checkout/save. |
| `datatable_update_rows` | Patch fields on many existing DataTable rows in one checkout/save. |

## editor

| Tool | Summary |
| --- | --- |
| `editor_cancel_request` | Ask the editor to stop a long-running scan request. |
| `editor_get_request_result` | Fetch the cached result of an earlier request by its request id. |
| `editor_ping` | Check whether the Unreal Editor UnrealMCP plugin is running. Requires the editor to be open. |
| `editor_quit` | Ask the editor to quit; the response is sent before the engine shuts down. |
| `editor_status` | Report the editor port file, process, and TCP port state without contacting the editor. |
| `editor_wait_ready` | Wait until the editor port file exists, its PID is alive, and editor_ping succeeds. |

## enum

| Tool | Summary |
| --- | --- |
| `enum_add_value` | Append an enumerator to a User Defined Enum. name is the display name. |
| `enum_create` | Create a User Defined Enum asset. |
| `enum_get` | Get a User Defined Enum: display names, internal names, values, and bitflags. |
| `enum_remove_value` | Remove an enumerator from a User Defined Enum. |
| `enum_rename_value` | Change an enumerator's display name. |
| `enum_set_bitflags` | Set or clear Bitflags metadata on a User Defined Enum. Values stay 0, 1, 2, ... |

## fbx

| Tool | Summary |
| --- | --- |
| `fbx_import` | Import one .fbx as a StaticMesh, SkeletalMesh, or AnimSequence. |

## gas

| Tool | Summary |
| --- | --- |
| `gas_activate_ability` | Activate a granted ability by handle or index (debug write). |
| `gas_apply_effect` | Apply a GameplayEffect to a component (debug write). |
| `gas_cancel_ability` | Cancel an active ability instance by handle or index (debug write). |
| `gas_clear_ability` | Remove one granted ability by handle or index (debug write). |
| `gas_clear_all_abilities` | Remove every granted ability from a component (debug write). |
| `gas_get_attributes` | List the attributes of every attribute set spawned on a component. |
| `gas_get_component` | Describe one ability system component reachable from an actor or object. |
| `gas_get_tags` | List the gameplay tags owned by a component with their counts. |
| `gas_give_ability` | Grant a GameplayAbility to a component (debug write). |
| `gas_init_actor_info` | Re-run InitAbilityActorInfo for a component (debug write). |
| `gas_list_abilities` | List the ability specs granted to a component. |
| `gas_list_components` | List GameplayAbilitySystem components loaded in a world. |
| `gas_list_effects` | List the gameplay effects currently active on a component. |
| `gas_remove_effects` | Remove active gameplay effects by handle, handle list, class, or everything. |
| `gas_set_attribute` | Set the base value of one attribute (debug write). |
| `gas_set_tags` | Add, remove, or force the loose gameplay tag counts of a component (debug write). |

## input

| Tool | Summary |
| --- | --- |
| `input_add_actions_many` | Add 1 to 20 Action Mapping chords and save once. |
| `input_add_axis` | Add one Axis Mapping. scale defaults to 1. |
| `input_list_actions` | List project Action Mappings from the input settings. |
| `input_list_axes` | List project Axis Mappings from the input settings. |
| `input_remove_actions_many` | Remove 1 to 20 Action Mapping chords and save once. |
| `input_remove_axis` | Remove one Axis Mapping. name, key, and scale must all match. |
| `input_rename_action` | Rename an action's key mappings. Blueprint InputAction nodes are not updated. |
| `input_rename_axis` | Rename an axis's mappings. Blueprint Input Axis nodes are not updated. |
| `input_save` | Save the current Action and Axis mappings to Config/DefaultInput.ini. |
| `input_set_action` | Replace every key bound to one action. |
| `input_set_axis` | Replace every key bound to one axis. |

## level

| Tool | Summary |
| --- | --- |
| `level_add_actors_to_layer` | Add actors to an existing editor layer. |
| `level_add_component` | Add an instance component to one actor. |
| `level_add_foliage` | Add foliage instances to one loaded level. |
| `level_add_landscape_spline_point` | Add one landscape spline control point and connect it to the previous point. |
| `level_add_streaming` | Add a streaming level to the open world. |
| `level_align_actors` | Align actor bounds on one axis in one undo transaction. |
| `level_attach_actor` | Attach an actor or one of its instance components to another actor. |
| `level_build_hlod` | Build one HLOD cluster, or run the full Build HLOD command for the open world. |
| `level_build_lighting` | Start a lighting build and return without waiting. |
| `level_build_navigation` | Start an editor navigation build for the open world. |
| `level_call_function` | Call a reflected function on an actor or component in the editor or a play world. |
| `level_call_function_many` | Call a reflected function on up to 100 actors in one request. |
| `level_cancel_navigation` | Cancel an in-progress navigation build in the open editor world. |
| `level_capture` | Save a PNG of the active level editor viewport, or of a play session. |
| `level_capture_actor` | Move the level viewport around one actor and save a PNG. |
| `level_compare_actor` | Compare an editor actor with its Play In Editor counterpart. |
| `level_copy_actors` | Copy 1 to 20 actors into another loaded level. |
| `level_create` | Create a map under /Game, save the .umap, and open it. |
| `level_destroy_actor` | Delete one actor from the open editor world or a running play world. |
| `level_destroy_actors` | Delete actors in one undo transaction, or in a play world per item. |
| `level_detach_actor` | Detach an actor from its parent and keep its world transform. |
| `level_duplicate` | Copy one World asset to a new package path. |
| `level_duplicate_actor` | Duplicate one actor in its current level. |
| `level_find_navigation_path` | Find a path on the editor navigation mesh. |
| `level_focus_actors` | Frame one or more actors in the active level viewport, or point the pie camera. |
| `level_get_actor` | Get one actor in the open editor world, or in a running play world. |
| `level_get_actor_many` | Get 1 to 20 actors by object name, in the editor world or a running play world. |
| `level_get_collision` | Read a component collision profile, enabled mode, and channel responses. |
| `level_get_components` | List the components on one editor actor. |
| `level_get_current` | Describe the map open in the Unreal Editor. |
| `level_get_landscape_height` | Read landscape heights in local grid coordinates. |
| `level_get_level_bounds` | Read the level bounds actor in a loaded level. |
| `level_get_lighting` | Read whether a lighting build is running or exporting. |
| `level_get_mobility` | Read Static, Stationary, or Movable on a scene component. |
| `level_get_navigation` | Read navigation status for the open editor world. |
| `level_get_object` | Read a UObject reachable from an actor or object through a dotted property path. |
| `level_get_pivot` | Read an actor's editor pivot offset. |
| `level_get_post_process` | Read exposure, color, and depth of field on a post process volume. |
| `level_get_property` | Read one editable property from an actor, or from one of its components. |
| `level_get_references` | Report the asset dependencies or referencers of one loaded level or map path. |
| `level_get_selection` | List selected actors in the level editor, or the play-world subset when world=pie. |
| `level_get_spline` | Read one spline component in world space. |
| `level_get_summary` | Summarize loaded levels: actor counts, class histogram, and optional components/bounds. |
| `level_get_transform_report` | Report the full transform chain of one actor or component. |
| `level_get_undo` | Read whether the editor can undo or redo, and the next action labels. |
| `level_get_viewport` | Read the active level viewport camera. |
| `level_get_world_origin` | Read the world origin in integer centimeters and whether origin rebasing is enabled. |
| `level_get_world_settings` | Read the open world's World Settings actor. |
| `level_goto_bookmark` | Move the active level viewport to one camera bookmark. |
| `level_group_actors` | Group actors in one loaded level. |
| `level_list` | List World assets without opening them. |
| `level_list_bookmarks` | List camera bookmarks stored on the world. |
| `level_list_folders` | List outliner folders in the loaded levels. |
| `level_list_foliage` | List foliage types in one loaded level. |
| `level_list_functions` | List reflected functions on an actor or one of its components. |
| `level_list_hlod` | List HLOD clusters in loaded levels. |
| `level_list_landscape_layers` | List landscape paint layers and the grass types read from the landscape material. |
| `level_list_landscape_splines` | List landscape spline control points. |
| `level_list_landscapes` | List loaded landscape proxies. |
| `level_list_layers` | List editor layers in the open world. |
| `level_list_materials` | List material slots on one actor's mesh components. |
| `level_list_sockets` | List sockets available on one actor's scene components. |
| `level_list_streaming_volumes` | List level streaming volumes in loaded levels. |
| `level_load_streaming` | Load one streaming level that is already referenced by the open world. |
| `level_merge_meshes` | Merge static mesh actors into one static mesh asset. |
| `level_move` | Move or rename one World asset. Provide destination or new_name, not both. |
| `level_move_actors` | Move actors into one loaded level. |
| `level_open` | Open an existing map as the editor's current world. |
| `level_project_navigation` | Project a point onto the editor navigation mesh. |
| `level_redo` | Redo the last undone editor transaction. |
| `level_remove_actors_from_layer` | Remove actors from an editor layer without deleting the actors. |
| `level_remove_component` | Remove one instance component from an actor. |
| `level_remove_foliage` | Remove foliage instances by index. |
| `level_remove_hlod` | Delete one HLOD cluster actor. |
| `level_remove_streaming` | Remove a streaming level reference from the open world. |
| `level_rename_actor` | Rename one actor's object name in the open editor world. |
| `level_replace_actors` | Replace actors with a class or Blueprint, keeping the editor replace behavior. |
| `level_save` | Save dirty loaded levels in the open editor world. |
| `level_save_bookmark` | Save the active level viewport into a camera bookmark slot from 0 to 9. |
| `level_search_actors` | Search loaded actors with one query across names, labels, classes, or tags. |
| `level_search_actors_by_property` | Find loaded actors or components whose editable property matches a value. |
| `level_select` | Select actors or components in the level editor by names, one folder, or one tag. |
| `level_set_actor` | Set an actor's outliner label, folder, or editor-hidden flag. |
| `level_set_actors` | Set label, folder, editor-hidden, or tags on 1 to 100 actors in one transaction. |
| `level_set_collision` | Set a component collision profile, collision enabled mode, or channel responses. |
| `level_set_component_transform` | Move, rotate, or scale one scene component in the editor world. |
| `level_set_current` | Make one loaded level the Levels panel current level. |
| `level_set_folder` | Move actors into an outliner folder, or clear the folder when folder is empty. |
| `level_set_landscape_grass` | Replace grass types on a landscape layer info asset when that property exists. |
| `level_set_landscape_height` | Fill a landscape height rectangle or import a little-endian uint16 raw file. |
| `level_set_landscape_layer` | Paint one landscape layer over a grid rectangle. |
| `level_set_landscape_spline_point` | Set the half-width or paint layer of one landscape spline control point. |
| `level_set_layer` | Show, create, or delete one editor layer. |
| `level_set_level` | Show, lock, or move one level in the open world. |
| `level_set_material` | Assign a material to a mesh slot or a decal. |
| `level_set_mesh` | Assign a static mesh to one component. |
| `level_set_mobility` | Set Static, Stationary, or Movable. |
| `level_set_pivot` | Set an actor's editor pivot offset without moving its world location. |
| `level_set_post_process` | Change post process fields that are provided and enable their overrides. |
| `level_set_properties` | Set editable properties on an actor or one component. Unknown property names fail. |
| `level_set_properties_many` | Set properties on many actors or components in one undo transaction. |
| `level_set_spline` | Replace spline points or set whether the spline is closed. |
| `level_set_streaming_volumes` | Replace the streaming volumes bound to one loaded streaming level. |
| `level_set_tags` | Replace one actor's tags. |
| `level_set_transform` | Move an actor in the open editor world, or in a running play world. |
| `level_set_transforms` | Set transforms on many actors in one undo transaction. |
| `level_set_viewport` | Move the active level viewport camera. |
| `level_set_world_origin` | Move the world origin to an absolute integer centimeter position. |
| `level_set_world_settings` | Patch World Settings in one undo transaction. |
| `level_snap_actors` | Snap actor locations in one undo transaction. |
| `level_spawn_actor` | Spawn an actor into the open editor world or a running play world. |
| `level_spawn_actors` | Spawn 1 to 50 actors in one request. |
| `level_spawn_volume` | Spawn a trigger, blocking, post_process, lightmass, or camera volume. |
| `level_trace` | Trace a line through the open editor world, or a running play world. |
| `level_trace_viewport` | Trace forward from the active level camera. |
| `level_undo` | Undo the last editor transaction. |
| `level_ungroup_actors` | Disband the groups that these actors belong to. |
| `level_unload_streaming` | Unload one dynamic streaming level and keep its reference. |
| `level_update_level_bounds` | Recalculate level bounds. create spawns a bounds actor when the level has none. |
| `level_wait_build` | Wait for a lighting or navigation build to finish. |

## logs

| Tool | Summary |
| --- | --- |
| `log_list` | List editor and MCP Python log files under <Project>/Saved. |
| `log_search` | Search one log file for a substring or regular expression. |
| `log_tail` | Return the last lines of a log file, optionally filtered by a substring. |

## material

| Tool | Summary |
| --- | --- |
| `material_add_expression` | Add an expression to a Material or Material Function. |
| `material_clear_parameter` | Clear one global parameter override on a Material Instance Constant. |
| `material_clear_parameters` | Clear every parameter override on a Material Instance Constant. |
| `material_connect` | Connect one expression output to another expression input. |
| `material_connect_property` | Connect an expression output to a Material property input. |
| `material_create` | Create an empty Material asset. |
| `material_create_function` | Create an empty Material Function asset. |
| `material_create_instance` | Create a Material Instance Constant from a parent Material or Material Instance. |
| `material_disconnect` | Disconnect an expression input, or a Material property input. |
| `material_get_expression` | Get one expression, its connections, and editable properties. |
| `material_get_function_info` | Get a Material Function's description, interface, expressions, and dependencies. |
| `material_get_info` | Get a Material, Material Instance Constant, or Material Function. |
| `material_get_info_many` | Get 1 to 20 Material info payloads. |
| `material_get_statistics` | Get shader statistics, used textures, and current material graph compile errors. |
| `material_list_expressions` | List expressions on a Material or Material Function. |
| `material_list_property_inputs` | List a Material's property inputs and the expression connected to each. |
| `material_recompile` | Recompile a Material, Material Instance Constant, or Material Function. |
| `material_remove_expression` | Remove one expression and break links to it. |
| `material_search_parameters` | Find materials or instances that expose a parameter name or value. |
| `material_set_expression` | Patch an expression's position, description, or reflected properties. |
| `material_set_function_settings` | Patch description and library exposure on a Material Function. |
| `material_set_parameters` | Set 1 to 20 global material parameters in one call. |
| `material_set_parent` | Set the parent of a Material Instance Constant. |
| `material_set_settings` | Patch settings on a Material or Material Instance Constant. |

## messagelog

| Tool | Summary |
| --- | --- |
| `messagelog_list` | Read one page of an editor Message Log listing. |
| `messagelog_list_logs` | List Message Log listings that already exist in the editor. |

## mpc

| Tool | Summary |
| --- | --- |
| `mpc_add_parameter` | Add one scalar or vector parameter. |
| `mpc_create` | Create a Material Parameter Collection. |
| `mpc_get_info_many` | Get 1 to 20 Material Parameter Collection info payloads. |
| `mpc_list_parameters` | List scalar parameters, then vector parameters. |
| `mpc_remove_parameter` | Remove one parameter by name. |
| `mpc_rename_parameter` | Rename one parameter and keep its guid. |
| `mpc_set_parameters_many` | Set 1 to 20 default parameter values on one Material Parameter Collection. |

## niagara

| Tool | Summary |
| --- | --- |
| `niagara_add_emitter` | Copy an Emitter asset into a Niagara System. |
| `niagara_add_event` | Add an event handler script to an emitter. |
| `niagara_add_module` | Add a Niagara module script to one emitter stage. |
| `niagara_add_parameter` | Add a User Parameter to a Niagara System. |
| `niagara_add_renderer` | Add a Sprite, Mesh, Ribbon, Light, or Component renderer. |
| `niagara_add_simulation_stage` | Add a generic simulation stage and its script. |
| `niagara_compile` | Compile a Niagara System and optionally save it. |
| `niagara_create_emitter` | Create a Niagara Emitter. |
| `niagara_create_system` | Create a Niagara System. |
| `niagara_get_info` | Read a Niagara System or Niagara Emitter. |
| `niagara_get_info_many` | Get 1 to 20 Niagara System info payloads. |
| `niagara_link_module_input` | Link one module input to a Niagara parameter. |
| `niagara_list_data_interfaces` | List Niagara data interfaces and the asset each one references. |
| `niagara_list_emitters` | List emitter handles on a Niagara System. |
| `niagara_list_events` | List event handlers on an emitter. |
| `niagara_list_module_inputs` | List inputs on one module. |
| `niagara_list_modules` | List modules on emitter scripts. |
| `niagara_list_renderer_bindings` | List attribute bindings and material parameter bindings on one renderer. |
| `niagara_list_renderers` | List renderers on an emitter. |
| `niagara_list_simulation_stages` | List simulation stages on an emitter. |
| `niagara_remove_emitter` | Remove one emitter handle from a Niagara System. |
| `niagara_remove_event` | Remove one event handler and its script output chain. |
| `niagara_remove_material_binding` | Remove one material parameter binding. |
| `niagara_remove_module` | Remove one module from an emitter stage. |
| `niagara_remove_parameter` | Remove a User Parameter from a Niagara System. |
| `niagara_remove_renderer` | Remove one renderer by index. |
| `niagara_remove_simulation_stage` | Remove one simulation stage and its script output chain. |
| `niagara_repoint_asset` | Repoint every matching data-interface asset reference inside one Niagara asset. |
| `niagara_script_get_info` | Read a Niagara Script: usage, version, dependencies, compile state, and parameters. |
| `niagara_search_data_interfaces` | Find Niagara assets whose data interfaces reference an asset or match a name or class. |
| `niagara_search_parameters` | Find Niagara Systems that expose a User Parameter name or value. |
| `niagara_set_data_interface_asset` | Set the asset on a Niagara data-interface user parameter or module input. |
| `niagara_set_dynamic_input` | Set a dynamic input script on one module input. |
| `niagara_set_emitter` | Rename an emitter handle or set whether it simulates. |
| `niagara_set_event` | Patch one event handler. |
| `niagara_set_material_binding` | Add or replace one material parameter binding. |
| `niagara_set_module` | Enable or disable one module. |
| `niagara_set_module_curve` | Replace keys on a curve data interface input. |
| `niagara_set_module_data` | Set the asset on a static mesh, skeletal mesh, texture, vector field, or audio input. |
| `niagara_set_module_inputs` | Write 1 to 20 static local values to module inputs in one call. |
| `niagara_set_parameter` | Set a User Parameter value on a Niagara System. |
| `niagara_set_renderer` | Patch common properties on a Sprite, Mesh, Ribbon, Light, or Component renderer. |
| `niagara_set_renderer_binding` | Set one renderer attribute binding. |
| `niagara_set_simulation_stage` | Patch one simulation stage. |

## particle

| Tool | Summary |
| --- | --- |
| `particle_get_info` | Get a Cascade Particle System: emitters, LOD levels, modules, and renderer types. |

## perf

| Tool | Summary |
| --- | --- |
| `perf_asset_memory` | Rank loaded assets by exclusive resource memory. |
| `perf_capture` | Capture frame statistics for a number of seconds and return the report. |
| `perf_capture_phases` | Summarize the last capture by marker phase. |
| `perf_capture_series` | Read stored frame samples from the last capture, one page at a time. |
| `perf_capture_start` | Start sampling frame and thread times on the game thread. |
| `perf_capture_status` | Report sample, CSV, and stat-file capture state. |
| `perf_capture_stop` | Stop the capture and return frame, thread, and hitch statistics. |
| `perf_csv_compare` | Compare two CSV profiler captures directly. |
| `perf_csv_phases` | Summarize CSV profiler columns per marker phase of the last capture. |
| `perf_csv_start` | Start a CSV profiler capture. |
| `perf_csv_stop` | Stop the CSV capture started by perf_csv_start. |
| `perf_csv_summary` | Summarize a CSV profiler capture. |
| `perf_hitch_columns` | Correlate the worst hitches with the columns of a CSV profiler capture. |
| `perf_hitch_context` | Return frame windows around the worst hitches of the last capture. |
| `perf_level_memory` | Estimate per-level asset memory from Asset Registry dependencies. |
| `perf_list_captures` | List CSV, stat, and memreport profiling files under Saved/Profiling. |
| `perf_log_summary` | Summarize warnings or errors in a log window by message template. |
| `perf_marker` | Write a named marker into the stats stream and the active CSV metadata. |
| `perf_memory_watch` | Sample process memory and UObject count over time. |
| `perf_memreport_capture` | Write a memreport and return the new file. |
| `perf_memreport_compare` | Compare two .memreport files directly. |
| `perf_memreport_summary` | Summarize a .memreport file. |
| `perf_pie_profile` | Profile the open map or a named map under PIE. |
| `perf_profile_repeat` | Run perf_profile_report several times and summarize the spread. |
| `perf_profile_report` | Run one profiling pass and return a combined report. |
| `perf_report_compare` | Compare two saved profiling reports. |
| `perf_report_html` | Render a saved profiling report as a static HTML summary. |
| `perf_report_insights` | Derive rule-based findings from a saved profiling report. |
| `perf_report_list` | List saved profiling reports. |
| `perf_reports_prune` | Delete older saved reports while keeping the newest keep for a prefix. |
| `perf_snapshot` | Read current frame, thread, memory, and object counters from the editor. |
| `perf_stat_group` | Show or hide a stat group and restore the previous state before returning. |
| `perf_stat_start` | Start a .ue4stats capture through stat startfile. |
| `perf_stat_stop` | Stop the .ue4stats capture and report the newest file. |
| `perf_trace_start` | Start a .utrace capture with the console Trace.Start command. |
| `perf_trace_stop` | Stop the .utrace capture started by perf_trace_start. |
| `perf_world_stats` | Summarize the open world by actor class, level, and tick activity. |

## physicsasset

| Tool | Summary |
| --- | --- |
| `physicsasset_get_info` | Read a Physics Asset: bodies, collision shapes, and joint constraints. |

## pie

| Tool | Summary |
| --- | --- |
| `pie_click_actor` | Click a play-world actor at its current location with a real pointer event. |
| `pie_click_ground` | Tap a ground point with a real pointer event, the click-to-move path. |
| `pie_click_widget` | Click a control inside a play-world widget. |
| `pie_drag_widget` | Drag from one play-world widget to another and read the UMG drag operation. |
| `pie_gesture` | Run a swipe, pinch, or long press as real pointer events across frames. |
| `pie_get_camera` | Read the active player camera in a running PIE or Simulate world. |
| `pie_get_entity_info` | Read game entity fields from a PIE NPC actor through its reflected getters. |
| `pie_get_movement` | Read CharacterMovement state from a PIE pawn. |
| `pie_get_player` | Read one local player in a running PIE world. |
| `pie_get_status` | Describe the current Play In Editor or Simulate session. |
| `pie_get_widget` | Read one play-world UMG widget by object name or path. |
| `pie_get_world_state` | Read GameMode, GameState, GameInstance, players, and time state of a play world. |
| `pie_hit_test` | Report what sits under one viewport point or at a widget's center. |
| `pie_input_axis` | Feed one axis value through the PIE player controller. |
| `pie_input_key` | Press, release, or tap one key through the PIE player controller. |
| `pie_list_widgets` | List UMG widgets that exist in the running play world. |
| `pie_pan_camera` | Shift the followed camera by a world-space delta, runtime only. |
| `pie_pause` | Pause every in-process PIE world. |
| `pie_pointer` | Inject real Slate pointer events into the play viewport. |
| `pie_project` | Convert between world positions and viewport pixels. |
| `pie_resume` | Resume a paused in-process play session. |
| `pie_set_camera` | Point the play-world player camera at an actor, the pawn, or restore the original. |
| `pie_set_widget` | Write text, numeric, selection, visibility, state, or render state on a play-world widget. |
| `pie_start` | Queue Play In Editor or Simulate on the open editor map. |
| `pie_stop` | Request the end of the current play session. |
| `pie_wait` | Poll the play session until a session state or an observation holds. |
| `pie_widget_animation` | Control a UMG animation on one play-world widget. |

## poseasset

| Tool | Summary |
| --- | --- |
| `poseasset_get_info` | Read a Pose Asset: pose names, tracks, curve counts, and additive state. |

## project

| Tool | Summary |
| --- | --- |
| `project_scan_references` | Find text references to an asset path in project files, outside the Asset Registry. |

## sequencer

| Tool | Summary |
| --- | --- |
| `sequencer_add_animation` | Add a skeletal animation section. |
| `sequencer_add_attachment` | Attach one binding to another for a time range. |
| `sequencer_add_audio` | Add a sound on the master audio track. |
| `sequencer_add_component` | Add a component child binding under an actor binding. |
| `sequencer_add_event` | Add an event key and a director blueprint custom event. |
| `sequencer_add_possessable` | Bind an actor that is already loaded in the editor. |
| `sequencer_add_spawnable` | Add a spawnable from an actor class or an asset. |
| `sequencer_add_subsequence` | Add a Level Sequence as a subsequence or cinematic shot. |
| `sequencer_close` | Close the Sequencer editor for one Level Sequence and stop playback. |
| `sequencer_create` | Create an empty Level Sequence. |
| `sequencer_get_bool_keys` | Read visibility keys on one binding or spawn keys on a spawnable binding. |
| `sequencer_get_camera_keys` | Read cine camera keys. |
| `sequencer_get_float_keys` | Read master fade or slomo keys. |
| `sequencer_get_info` | Read a Level Sequence playback range, frame rates, and director blueprint. |
| `sequencer_get_info_many` | Get 1 to 20 Level Sequence info payloads. |
| `sequencer_get_property_keys` | Read keys for one property on a binding. |
| `sequencer_get_time` | Read the Sequencer playhead for an open Level Sequence. |
| `sequencer_get_transform_keys` | Read transform keys on one binding. |
| `sequencer_list_animations` | List skeletal animation sections on a binding. |
| `sequencer_list_attachments` | List attach sections. |
| `sequencer_list_audio` | List master audio sections. |
| `sequencer_list_bindings` | List possessable and spawnable bindings. |
| `sequencer_list_camera_cuts` | List master camera cuts. |
| `sequencer_list_collection_parameters` | List Material Parameter Collection curves on a master track. |
| `sequencer_list_events` | List sequencer event keys. |
| `sequencer_list_level_visibility` | List master level visibility sections. |
| `sequencer_list_material_parameters` | List component material parameter curves. |
| `sequencer_list_properties` | List float, bool, vector, and color property tracks on a binding. |
| `sequencer_list_subsequences` | List subsequence and cinematic shot sections. |
| `sequencer_list_tracks` | List master tracks and binding tracks. |
| `sequencer_open` | Open a Level Sequence in Sequencer. |
| `sequencer_pause` | Pause Sequencer playback for an open Level Sequence. |
| `sequencer_play` | Start Sequencer playback for an open Level Sequence. |
| `sequencer_remove_binding` | Remove one binding. |
| `sequencer_remove_section` | Remove one section and keep the track. |
| `sequencer_remove_track` | Remove one track. |
| `sequencer_rename_binding` | Rename a binding. |
| `sequencer_set_animation` | Patch one skeletal animation section. |
| `sequencer_set_bool_keys` | Replace visibility keys on one binding or spawn keys on a spawnable binding. |
| `sequencer_set_camera_cuts` | Replace the master camera cut track. |
| `sequencer_set_camera_keys` | Replace cine camera keys. |
| `sequencer_set_collection_parameters` | Replace named Material Parameter Collection parameters. |
| `sequencer_set_float_keys` | Replace master fade or slomo keys. |
| `sequencer_set_level_visibility` | Replace master level visibility sections. |
| `sequencer_set_material_parameters` | Replace named component material parameters. |
| `sequencer_set_playback` | Set the display rate or inclusive playback range. |
| `sequencer_set_property_keys` | Replace keys for one property on a binding. |
| `sequencer_set_time` | Move the Sequencer playhead. |
| `sequencer_set_transform_keys` | Replace transform keys on one binding. |

## skeletalmesh

| Tool | Summary |
| --- | --- |
| `skeletalmesh_add_socket` | Add a socket on the Skeletal Mesh. Skeleton sockets are not changed. |
| `skeletalmesh_capture` | Render a Skeletal Mesh as an isolated PNG in a preview scene. |
| `skeletalmesh_get_info` | Get a Skeletal Mesh bounds, LOD 0 counts, materials, and mesh settings. |
| `skeletalmesh_get_info_many` | Get 1 to 20 Skeletal Mesh info payloads. |
| `skeletalmesh_list_lods` | List Skeletal Mesh LOD vertex, triangle, section, and screen size values. |
| `skeletalmesh_list_sockets` | List sockets stored on the Skeletal Mesh itself. Skeleton sockets are omitted. |
| `skeletalmesh_remove_socket` | Remove one Skeletal Mesh socket by name. Skeleton sockets are not removed. |
| `skeletalmesh_set_materials` | Assign materials to 1 to 20 Skeletal Mesh slots in one call. |
| `skeletalmesh_set_settings` | Update Skeletal Mesh physics, shadow physics, post-process animation, or per-poly collision. |
| `skeletalmesh_set_socket` | Update a Skeletal Mesh socket name, bone, transform, or force_always_animated. |

## sourcecontrol

| Tool | Summary |
| --- | --- |
| `sourcecontrol_checkout` | Check out specified project files. If add_if_new is true, new files are marked for add. |
| `sourcecontrol_get_history` | Query Perforce revision history for one project file. Does not download file contents. |
| `sourcecontrol_get_opened` | List files opened in Perforce under the project directory. |
| `sourcecontrol_get_provider` | Get the editor Source Control provider name and whether it is enabled/available. |
| `sourcecontrol_get_status` | Query Perforce/editor Source Control status for one or more files. |
| `sourcecontrol_revert` | Revert project files, discarding local checkout or add. This loses unsaved local edits. |
| `sourcecontrol_submit` | Submit/check in specified project files with a changelist description. |
| `sourcecontrol_sync` | Sync project files to head or to a submitted changelist. |
| `sourcecontrol_sync_directory` | Sync one existing /Game directory recursively to head or to a submitted changelist. |

## staticmesh

| Tool | Summary |
| --- | --- |
| `staticmesh_add_socket` | Add a socket to a Static Mesh. |
| `staticmesh_get_info` | Get a Static Mesh bounds, LOD summary, material slots, and collision settings. |
| `staticmesh_get_info_many` | Get 1 to 20 Static Mesh info payloads. |
| `staticmesh_list_lods` | List Static Mesh LOD vertex, triangle, section, and screen size values. |
| `staticmesh_list_sockets` | List sockets on a Static Mesh. |
| `staticmesh_remove_socket` | Remove one Static Mesh socket by name. |
| `staticmesh_set_materials` | Assign materials to 1 to 20 Static Mesh slots in one call. |
| `staticmesh_set_settings` | Update Static Mesh lightmap, collision LOD, or collision complexity. |
| `staticmesh_set_socket` | Update a Static Mesh socket name, transform, or tag. |

## stats

| Tool | Summary |
| --- | --- |
| `stats_summary` | Summarize tool calls from the UnrealMCP exec log. Does not require the editor. |

## stringtable

| Tool | Summary |
| --- | --- |
| `stringtable_create` | Create a String Table asset. |
| `stringtable_find_entries` | Find String Table entries whose key or source matches query, or list them when empty. |
| `stringtable_get_entry` | Get one String Table entry: key, source, and metadata. |
| `stringtable_get_info` | Get a String Table's namespace, id, and entry count. |
| `stringtable_remove_entries` | Remove many String Table entries in one checkout/save. |
| `stringtable_rename_entry` | Rename one entry. Copies the source string and metadata, then removes the old key. |
| `stringtable_set_entries` | Create or overwrite many String Table entries in one checkout/save. |
| `stringtable_set_namespace` | Set the namespace shared by every entry in a String Table. |

## struct

| Tool | Summary |
| --- | --- |
| `struct_add_field` | Add a field to a User Defined Struct. |
| `struct_create` | Create a User Defined Struct asset. |
| `struct_get` | Get a User Defined Struct: fields, friendly names, internal names, and compile status. |
| `struct_remove_field` | Remove a field from a User Defined Struct. |
| `struct_set_field` | Rename a User Defined Struct field, change its type, or set its default. |

## texture

| Tool | Summary |
| --- | --- |
| `texture_create` | Create a Texture2D, Texture2DArray, VolumeTexture, or texture render target. |
| `texture_get_info` | Get one texture's settings: size, format, sampling, compression, and kind-specific fields. |
| `texture_get_info_many` | Get 1 to 20 texture info payloads of any kind. |
| `texture_import` | Create a texture by importing a file; the kind comes from the existing asset class. |
| `texture_import_many` | Run texture_import for 1 to 20 parameter sets. |
| `texture_reimport` | Reimport a texture from its recorded source file, or from file when set. |
| `texture_set_source` | Rebuild a VolumeTexture from a Texture2D atlas and explicit tile size. |
| `texture_set_sources` | Replace a Texture2DArray source list and rebuild its slices. |

## vectorfield

| Tool | Summary |
| --- | --- |
| `vectorfield_get_info` | Read a Vector Field asset. |

## widget

| Tool | Summary |
| --- | --- |
| `widget_add_animation_event` | Add a Started or Finished animation event node to the widget event graph. |
| `widget_add_widget` | Add a widget to a Widget Blueprint. |
| `widget_apply_layout` | Place CanvasPanel children by absolute pixel boxes. |
| `widget_audit_texts` | Audit text identity and localization across Widget Blueprints. |
| `widget_build` | Build a whole WidgetTree from one nested spec in a single transaction. |
| `widget_capture` | Render a Widget Blueprint off screen and save a PNG. |
| `widget_clear` | Remove every widget in this WidgetTree and its bindings, variables, and animation tracks. |
| `widget_clear_binding` | Remove the binding for one widget property or event. BindingNotFound means there is none. |
| `widget_copy` | Copy a widget subtree within the same Widget Blueprint or onto another one. |
| `widget_copy_animation` | Copy one animation within the same Widget Blueprint or onto another one. |
| `widget_create` | Create a Widget Blueprint and an optional root widget. |
| `widget_create_animation` | Create a widget animation. name may be empty and becomes NewAnimation with a suffix if needed. |
| `widget_create_binding` | Create a binding function and bind a widget property or event to it. |
| `widget_delete_animation` | Delete one widget animation and animation event nodes that pointed at it. |
| `widget_diff` | Compare two Widget Blueprints and return structural and property changes. |
| `widget_export` | Export this Widget Blueprint's tree as a widget_build-compatible spec. |
| `widget_get_animation` | Read one Widget Blueprint animation. |
| `widget_get_category` | Get the palette category stored on this Widget Blueprint. |
| `widget_get_designer` | Read the Widget Blueprint designer preview size, background, and tick frequency. |
| `widget_get_info` | Get a Widget Blueprint's parent class, generated class, root widget, and widget count. |
| `widget_get_info_many` | Get 1 to 20 Widget Blueprint info payloads. |
| `widget_get_keys` | Read keys for one widget or panel-slot property track. Times are seconds. |
| `widget_get_layout_report` | Report designer-time widget geometry, text, and overflow for a Widget Blueprint. |
| `widget_get_navigation` | Read one widget's navigation rules. |
| `widget_get_property` | Get editable widget properties, or panel slot properties when slot is true. |
| `widget_get_widget` | Get one widget and its editable properties, plus panel slot properties when it has a slot. |
| `widget_list_animatable` | List properties whose keys can be edited on this widget. |
| `widget_list_animation_events` | List Started and Finished animation event nodes. |
| `widget_list_animations` | List Widget Blueprint animations. |
| `widget_list_bindable` | List properties and events that can be bound on one widget. |
| `widget_list_bindings` | List property and event bindings on a Widget Blueprint. |
| `widget_list_classes` | List widget classes that can be placed. |
| `widget_list_material_parameters` | List material parameters on one brush or a RetainerBox effect material. |
| `widget_list_properties` | Read projected editable properties for every widget in this Widget Blueprint. |
| `widget_list_required` | List BindWidget and BindWidgetAnim properties required by the parent class. |
| `widget_list_slots` | List named slots on one placed widget. |
| `widget_list_texts` | List TextBlock, RichTextBlock, and text-input widgets with their current text. |
| `widget_list_tracks` | List animation tracks. animation limits the list to one animation. |
| `widget_list_widgets` | List widgets in this WidgetTree. |
| `widget_remove_animation_event` | Remove one Started or Finished animation event node. |
| `widget_remove_track` | Remove one property track. The possessable and animation binding are removed when no tracks remain. |
| `widget_remove_widget` | Remove a widget and its subtree. Removing the root clears the tree root. |
| `widget_rename_animation` | Rename an animation's display label, object, and MovieScene. |
| `widget_rename_widget` | Rename a widget. Variable widgets update Blueprint references. |
| `widget_replace` | Replace one widget with another class and keep its slot. |
| `widget_replace_with_child` | Remove a widget and put its only child in that widget's place. |
| `widget_search_properties` | Search Widget Blueprints for widgets whose editable property matches a value. |
| `widget_search_text` | Search Widget Blueprints for text content containing text. |
| `widget_set_animation_range` | Set an animation playback range in seconds. end must be greater than start after tick snapping. |
| `widget_set_animation_rate` | Set one animation's display rate. fps is an integer from 1 to 240. |
| `widget_set_binding` | Bind a widget property or event to an existing function, or to a property path. |
| `widget_set_category` | Set the palette category on this Widget Blueprint and its generated class defaults. |
| `widget_set_designer` | Patch designer preview settings. Pass only the fields to change. |
| `widget_set_designer_flags` | Set designer lock and hidden flags on one widget in this tree. |
| `widget_set_infinity` | Set pre and post infinity on every float channel of an existing track. |
| `widget_set_key` | Insert, replace, or remove one animation key on a property or material track. |
| `widget_set_keys` | Replace keys on one property track; a missing track is created and an empty list clears it. |
| `widget_set_navigation` | Set one navigation direction on a widget in this tree. |
| `widget_set_parent` | Move a widget under another panel or named slot. The root cannot be reparented. |
| `widget_set_properties` | Patch editable widget or panel slot properties. |
| `widget_set_properties_many` | Patch editable properties on 1 to 100 widgets in one transaction. |
| `widget_set_slot_layout` | Patch one widget's panel slot layout with friendly anchors and alignment. |
| `widget_set_style` | Set common styles on an Image, Button, TextBlock, ProgressBar, Border, Slider, text input, CheckBox, ComboBox, ScrollBox, ScrollBar, SpinBox, ExpandableArea, list view, or a UMG/CommonUI layout/state widget. |
| `widget_set_tracks_many` | Write 1 to 100 animation property tracks in one call. |
| `widget_set_variable` | Set bIsVariable. Compile adds or removes the generated Blueprint member variable. |
| `widget_validate` | Check one Widget Blueprint for structural and binding problems without writing it. |
| `widget_wrap` | Wrap one widget in a new panel. The panel keeps that widget's existing slot. |

<!-- END GENERATED: tool-index -->
