from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import (
    WRITE_TIMEOUT,
    apply_row_fields as _apply_row_fields,
    batch_precheck as _batch_precheck,
    unwrap as _unwrap,
    validate_item_keys as _validate_item_keys,
    with_optionals,
)


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def behaviortree_create(
        path: str,
        blackboard: str = "",
        root_composite: str = "BTComposite_Selector",
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Behavior Tree asset with a graph, root node, and an optional root composite.

        blackboard: optional Blackboard Data asset bound to the tree.
        root_composite: composite class for the first child of the root; pass an empty
        string to create an empty tree. Accepts a class name or path.
        The created asset is immediately editable in the Behavior Tree editor.
        Errors: InvalidRequest, InvalidPath, AssetExists, AssetNotFound, NotBlackboard,
        ClassNotFound, InvalidClass, EditorInPlay, CreateFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_CREATE,
                {
                    "path": path,
                    "blackboard": blackboard,
                    "root_composite": root_composite,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_get_info(path: str) -> dict[str, Any]:
        """Get a Behavior Tree's blackboard, graph state, root guid, and node counts.

        Returns blackboard{name,path}, graph{valid,name,node_count,root_guid}, counts
        (composite, task, subtree, decorator, service, composite_decorator),
        root_decorator_count, has_errors, and error_count. A tree without a graph still
        returns info with graph.valid=false. Errors: AssetNotFound, NotBehaviorTree.
        """
        return _unwrap(client.call(messages.BEHAVIORTREE_GET_INFO, {"path": path}))

    @mcp.tool()
    def behaviortree_set_blackboard(
        path: str,
        blackboard: str = "",
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Bind or clear the tree's blackboard and report selectors that no longer resolve.

        An empty blackboard clears the binding. unresolved_keys lists nodes whose
        blackboard selectors reference a missing key, so callers can re-point them.
        Errors: AssetNotFound, NotBehaviorTree, NotBlackboard, EditorInPlay,
        CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_BLACKBOARD,
                {"path": path, "blackboard": blackboard, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_list_node_classes(
        kind: str = "all",
        filter: str = "",
        offset: int = 0,
        limit: int = 100,
        max_seconds: float = 5.0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List composite, task, decorator, and service classes usable as behavior tree nodes.

        kind: all, composite, task, decorator, or service. filter matches class, display
        name, or category. Rows have class, class_path, display_name, category, kind,
        graph_node, abstract, deprecated, blueprint, and resolved. Blueprint node classes
        come from the asset registry even when their asset is not loaded; they carry
        resolved=false and a class_path that add_node accepts and loads on demand.
        max_seconds bounds the registry scan (scan_truncated/stopped_reason/elapsed_ms).
        fields projects row keys (["*"] is accepted).
        Errors: InvalidRequest.
        """
        result = _unwrap(
            client.call(
                messages.BEHAVIORTREE_LIST_NODE_CLASSES,
                {"kind": kind, "filter": filter, "offset": offset, "limit": limit, "max_seconds": max_seconds},
            )
        )
        field_error = _apply_row_fields(result, "classes", fields)
        return field_error if field_error is not None else result

    @mcp.tool()
    def behaviortree_get_tree(
        path: str,
        depth: int = 3,
        include_decorators: bool = True,
        include_services: bool = True,
        max_nodes: int = 500,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Read the nested behavior tree structure from the graph.

        depth bounds tree-node nesting (root is depth 0); max_nodes and max_seconds bound
        the walk. Each node has guid, class, kind, name, description, parent_guid,
        child_index, depth, execution_index, x, y, injected, has_errors, error_message,
        decorators, services, and children. truncated/stopped_reason report nodes, time,
        or depth limits. Errors: AssetNotFound, NotBehaviorTree, GraphMissing.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_GET_TREE,
                {
                    "path": path,
                    "depth": depth,
                    "include_decorators": include_decorators,
                    "include_services": include_services,
                    "max_nodes": max_nodes,
                    "max_seconds": max_seconds,
                },
            )
        )

    @mcp.tool()
    def behaviortree_list_nodes(
        path: str,
        kind: str = "all",
        name_contains: str = "",
        offset: int = 0,
        limit: int = 100,
        fields: Optional[list[str]] = None,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """List behavior tree graph nodes in pre-order with parent, child index, and depth.

        kind filters tree and auxiliary nodes (all, root, composite, simple_parallel, task,
        subtree, decorator, composite_decorator, service). name_contains matches name,
        description, or class. Rows are paged by offset/limit (limit 0 = all, max 1000).
        scan_truncated/total_exact/stopped_reason/elapsed_ms report scan budgets.
        Errors: AssetNotFound, NotBehaviorTree, GraphMissing, InvalidRequest.
        """
        params: dict[str, Any] = {
            "path": path,
            "kind": kind,
            "name_contains": name_contains,
            "offset": offset,
            "limit": limit,
            "max_seconds": max_seconds,
        }
        params = with_optionals(params, fields=fields)
        return _unwrap(client.call(messages.BEHAVIORTREE_LIST_NODES, params))

    @mcp.tool()
    def behaviortree_get_node(
        path: str,
        guid: str,
        include_properties: bool = False,
    ) -> dict[str, Any]:
        """Get one graph node's detail: parent, children, decorators, services, selectors, and composite decorator graph.

        guid accepts a full guid or a unique prefix. blackboard_selectors lists every
        FBlackboardKeySelector with field, key, key_id, resolved, needs_resolving, and
        allowed_types. include_properties adds the editable node instance properties.
        Errors: NodeNotFound, AmbiguousGuid, AssetNotFound, NotBehaviorTree, GraphMissing.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_GET_NODE,
                {"path": path, "guid": guid, "include_properties": include_properties},
            )
        )

    @mcp.tool()
    def behaviortree_add_node(
        path: str,
        parent_guid: str,
        class_name: str,
        index: int = -1,
        properties: Optional[dict[str, Any]] = None,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a composite or task node under a root/composite parent and compile the tree.

        index inserts at a child position (-1 appends); child order is the visual X order,
        so the tool normalizes sibling positions and returns the compiled child_index with
        verified=true when it matches the request. The root accepts exactly one composite.
        properties applies editable instance properties (first-character-lowercase engine
        names) before the tree compiles. Decorators and services use their dedicated tools.
        Errors: NodeNotFound, AmbiguousGuid, ClassNotFound, InvalidClass, NotGraphNode,
        InvalidParent, PropertyNotFound, EditorInPlay, CheckoutFailed, ConnectionFailed,
        SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_NODE,
                with_optionals(
                    {
                        "path": path,
                        "parent_guid": parent_guid,
                        "class_name": class_name,
                        "index": index,
                        "save": save,
                    },
                    properties=properties,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_remove_node(
        path: str,
        guid: str,
        recursive: bool = False,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove a graph node, optionally with its whole subtree.

        The root cannot be removed and injected subtree nodes are read-only. A node with
        children returns NodeHasChildren unless recursive=true. removed lists every guid
        that was deleted (children first).
        Errors: NodeNotFound, AmbiguousGuid, RootProtected, InjectedNode, NodeHasChildren,
        EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_REMOVE_NODE,
                {"path": path, "guid": guid, "recursive": recursive, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_move_node(
        path: str,
        guid: str,
        parent_guid: str = "",
        index: int = -1,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Move a node under a new parent and/or to a child index, then compile the tree.

        An empty parent_guid keeps the current parent. Moving a node under itself or a
        descendant returns CycleMove. verified compares the compiled child_index with the
        requested index. Errors: NodeNotFound, AmbiguousGuid, RootProtected, InjectedNode,
        InvalidParent, CycleMove, EditorInPlay, CheckoutFailed, ConnectionFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_MOVE_NODE,
                {"path": path, "guid": guid, "parent_guid": parent_guid, "index": index, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_set_node_property(
        path: str,
        guid: str,
        properties: dict[str, Any],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch editable properties on a node instance (task, composite, decorator, or service).

        Property names are engine names with the first character lowercased (waitTime,
        acceptableRadius, observationPoint). Decorators/Services/SubNodes are rejected;
        use the dedicated tools. Changing a subtree task's behaviorAsset refreshes the
        injected subtree nodes immediately (subtree_refreshed). Errors: NodeNotFound,
        PropertyNotFound, InvalidRequest, InjectedNode, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_NODE_PROPERTY,
                {"path": path, "guid": guid, "properties": properties, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_set_node_blackboard_key(
        path: str,
        guid: str,
        field: str,
        key: str = "",
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Point a node's blackboard selector at a blackboard key, or clear it with an empty key.

        field is the selector property name (for example BlackboardKey). The key type must
        be accepted by the selector's allowed types, otherwise KeyTypeMismatch lists them.
        The resolved key id is returned. Errors: NodeNotFound, SelectorNotFound,
        NoBlackboard, BlackboardKeyNotFound, KeyTypeMismatch, EditorInPlay, CheckoutFailed,
        SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_NODE_BLACKBOARD_KEY,
                {"path": path, "guid": guid, "field": field, "key": key, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_add_decorator(
        path: str,
        node_guid: str,
        class_name: str,
        index: int = -1,
        properties: Optional[dict[str, Any]] = None,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Attach a decorator (UBTDecorator subclass) to a behavior tree node.

        Decorators can be attached to the root, composites, and tasks; the root lands in
        the root decorator list. index orders the decorator among its siblings (-1
        appends). properties applies editable instance properties. Decorator or service
        owners return DecoratorNotAllowed.
        Errors: NodeNotFound, AmbiguousGuid, ClassNotFound, NotDecorator, DecoratorNotAllowed,
        PropertyNotFound, InjectedNode, EditorInPlay, CheckoutFailed, CreateFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_DECORATOR,
                with_optionals(
                    {
                        "path": path,
                        "node_guid": node_guid,
                        "class_name": class_name,
                        "index": index,
                        "save": save,
                    },
                    properties=properties,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_add_service(
        path: str,
        node_guid: str,
        class_name: str,
        index: int = -1,
        properties: Optional[dict[str, Any]] = None,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Attach a service (UBTService subclass) to a composite or task node.

        The root and auxiliary nodes cannot own services (ServiceNotAllowed). index orders
        the service among its siblings (-1 appends). properties applies editable instance
        properties.
        Errors: NodeNotFound, AmbiguousGuid, ClassNotFound, NotService, ServiceNotAllowed,
        PropertyNotFound, InjectedNode, EditorInPlay, CheckoutFailed, CreateFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_SERVICE,
                with_optionals(
                    {
                        "path": path,
                        "node_guid": node_guid,
                        "class_name": class_name,
                        "index": index,
                        "save": save,
                    },
                    properties=properties,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_remove_auxiliary(
        path: str,
        guid: str,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove a decorator, service, or composite decorator from its owner node.

        guid accepts a full guid or a unique prefix. Composite decorators also remove
        their bound inner graph. Injected subtree nodes and their auxiliary nodes cannot
        be edited. A tree node returns InvalidRequest; use behaviortree_remove_node.
        removed carries guid, kind, class, and title; remaining is the sibling count left
        on the owner.
        Errors: NodeNotFound, AmbiguousGuid, InvalidRequest, InjectedNode, EditorInPlay,
        CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_REMOVE_AUXILIARY,
                {"path": path, "guid": guid, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_reorder_auxiliary(
        path: str,
        guid: str,
        index: int,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Reorder a decorator or service among its siblings on the same owner node.

        index is clamped to the valid range; a negative index moves the node to the end.
        Reordering to the current position returns changed=false without checking out the
        asset. verified reports the index read back after the move; owner_kind is the
        owner node kind.
        Errors: NodeNotFound, AmbiguousGuid, InvalidRequest, InjectedNode, EditorInPlay,
        CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_REORDER_AUXILIARY,
                {"path": path, "guid": guid, "index": index, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_add_composite_decorator(
        path: str,
        node_guid: str,
        decorators: list[dict[str, Any]],
        logic: str = "and",
        name: str = "",
        show_operations: bool = True,
        index: int = -1,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Attach an AND/OR/NOT composite decorator built from one or more inner decorators.

        decorators: 1 to 16 entries {class_name, properties?, negate?}. A single entry links straight
        to the result; two or more are combined with logic (and/or) and per-entry negate
        wraps that entry in NOT. name sets the composite decorator label and
        show_operations exposes the inner operations in its description.
        Errors: NodeNotFound, AmbiguousGuid, ClassNotFound, NotDecorator, DecoratorNotAllowed,
        InvalidRequest, TooManyItems, InjectedNode, EditorInPlay, CheckoutFailed,
        CreateFailed, ConnectionFailed, SaveFailed.
        """
        precheck = _batch_precheck(decorators, 16, "decorators")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(
            decorators, ("class_name", "class_path", "properties", "negate")
        )
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_COMPOSITE_DECORATOR,
                {
                    "path": path,
                    "node_guid": node_guid,
                    "decorators": decorators,
                    "logic": logic,
                    "name": name,
                    "show_operations": show_operations,
                    "index": index,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_add_inner_decorator(
        path: str,
        guid: str,
        class_name: str,
        logic_guid: str = "",
        negate: bool = False,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a decorator inside an existing composite decorator's logic graph.

        guid is the composite decorator node. logic_guid selects an inner AND/OR node to
        attach to; empty attaches to the result node. negate wraps the new decorator in
        NOT. NoFreeInput means the target has no free input; add an AND/OR node or pass
        its logic_guid. Errors: NodeNotFound, NotCompositeDecorator, ClassNotFound,
        NotDecorator, NoFreeInput, EditorInPlay, CheckoutFailed, CreateFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_INNER_DECORATOR,
                {
                    "path": path,
                    "guid": guid,
                    "class_name": class_name,
                    "logic_guid": logic_guid,
                    "negate": negate,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_add_logic_node(
        path: str,
        guid: str,
        mode: str = "and",
        logic_guid: str = "",
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add an AND/OR/NOT logic node inside a composite decorator graph.

        mode is and, or, or not. logic_guid selects the parent logic node; empty links to
        the result node. The target must have a free input (NoFreeInput otherwise).
        Errors: NodeNotFound, NotCompositeDecorator, InvalidRequest, NoFreeInput, EditorInPlay,
        CheckoutFailed, CreateFailed, ConnectionFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_ADD_LOGIC_NODE,
                {"path": path, "guid": guid, "mode": mode, "logic_guid": logic_guid, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_set_composite_decorator(
        path: str,
        guid: str,
        name: Optional[str] = None,
        show_operations: Optional[bool] = None,
        logic: Optional[str] = None,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename a composite decorator or swap its root AND/OR logic while keeping its children.

        logic swaps a two-input AND/OR root node in place; other shapes return
        LogicRebuildRequired.
        Errors: NodeNotFound, NotCompositeDecorator, InvalidRequest, LogicRebuildRequired,
        EditorInPlay, CheckoutFailed, ConnectionFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_COMPOSITE_DECORATOR,
                with_optionals(
                    {"path": path, "guid": guid, "save": save},
                    name=name,
                    show_operations=show_operations,
                    logic=logic,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_validate(
        path: str,
        rebuild: bool = True,
        save: bool = False,
        max_issues: int = 200,
        max_seconds: float = 10.0,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rebuild the graph and report structural, blackboard, subtree, and decorator issues.

        rebuild re-derives the compiled tree (clears debugger state); save writes the
        rebuilt graph. Issues use missing_blackboard, empty_tree, missing_instance,
        node_error, unreachable, unresolved_key, stale_key, key_type_mismatch,
        empty_composite_decorator, broken_composite_decorator, subtree_asset_missing,
        subtree_asset_not_found, subtree_cycle, missing_key_type, duplicate_key,
        invalid_key_enum, unknown_enum, parent_key_conflict, and ignored_service. Each
        issue has a severity (error or warning). issue_count is the full number of findings;
        max_issues caps the returned rows (issues_truncated), and max_seconds bounds the scan
        (scan_truncated/stopped_reason/elapsed_ms). Returns the counts block from get_info.
        Errors: AssetNotFound, NotBehaviorTree, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_VALIDATE,
                {
                    "path": path,
                    "rebuild": rebuild,
                    "save": save,
                    "max_issues": max_issues,
                    "max_seconds": max_seconds,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_auto_arrange(
        path: str,
        x_spacing: float = 400.0,
        y_spacing: float = 160.0,
        save: bool = False,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Lay the tree out deterministically in a depth/row grid and report how many nodes moved.

        X is depth times x_spacing and Y is the pre-order row times y_spacing. This is a
        headless layout; it does not call the editor UI-only Auto Arrange.
        Errors: AssetNotFound, NotBehaviorTree, GraphMissing, EditorInPlay, CheckoutFailed,
        SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_AUTO_ARRANGE,
                {"path": path, "x_spacing": x_spacing, "y_spacing": y_spacing, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_get_runtime(
        tree: str = "",
        owner: str = "",
        class_name: str = "",
        include_blackboard: bool = True,
        include_stopped: bool = False,
        max_components: int = 50,
        max_keys: int = 100,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Read running Behavior Tree components in the Play-In-Editor world.

        tree filters by tree asset path or name; owner and class_name filter by actor name,
        class, or path. Each component reports owner, component_class, world_time, tree,
        root_tree, running, paused, active_instance_idx, active_node (class, name,
        execution_index, description), debug_info, and optionally blackboard key rows with
        value (display string), value_type, and value_json (typed bool/number/string/vector/
        rotator/object/class path). Read-only: no package is dirtied and no debugger flags
        change. Errors: NotPlaying, InvalidRequest.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_GET_RUNTIME,
                {
                    "tree": tree,
                    "owner": owner,
                    "class_name": class_name,
                    "include_blackboard": include_blackboard,
                    "include_stopped": include_stopped,
                    "max_components": max_components,
                    "max_keys": max_keys,
                    "max_seconds": max_seconds,
                },
            )
        )

    @mcp.tool()
    def behaviortree_duplicate_node(
        path: str,
        guid: str,
        parent_guid: str = "",
        index: int = -1,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Deep-copy a node subtree, including decorators, services, composite decorator graphs, properties, and blackboard keys.

        guid is the subtree root; parent_guid defaults to its current parent. index places
        the copy among the destination siblings (-1 appends). nodes_created,
        decorators_created, and services_created report the copy size, and verified
        compares the compiled child index with the request.
        Errors: NodeNotFound, AmbiguousGuid, RootProtected, InjectedNode, InvalidParent,
        InvalidRequest, ClassNotFound, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_DUPLICATE_NODE,
                {"path": path, "guid": guid, "parent_guid": parent_guid, "index": index, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_build(
        path: str,
        nodes: list[dict[str, Any]],
        replace: bool = False,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Build or replace the whole tree from a nested JSON spec with a single compile and save.

        nodes is the root-level list; exactly one entry is allowed because the root accepts
        one composite. Each entry is {class_name, properties?, blackboard_keys?,
        decorators?, services?, children?}; decorators/services entries are
        {class_name, properties?}. blackboard_keys maps selector property names to
        blackboard key names. A decorator entry may instead carry composite
        {name?, show_operations?, nodes:[{id, kind:"logic"|"decorator", mode?, class_name?,
        properties?, blackboard_keys?}], links:[{from, from_pin, to, to_pin}]} or negate=true.
        class_path (from export) takes precedence over class_name. replace=true removes the
        existing root child first, after the whole spec validates. nodes_created,
        decorators_created, and services_created report the result.
        Errors: InvalidRequest, InvalidParent, ClassNotFound, InvalidClass, PropertyNotFound,
        BlackboardKeyNotFound, KeyTypeMismatch, TooManyItems, EditorInPlay, CheckoutFailed,
        SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_BUILD,
                {"path": path, "nodes": nodes, "replace": replace, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_export(
        path: str,
        include_properties: bool = True,
        include_decorators: bool = True,
        include_services: bool = True,
    ) -> dict[str, Any]:
        """Export the tree as the nested spec accepted by behaviortree_build, for backup or round-trip editing.

        nodes is the root-level list; each entry has class_name/class_path, properties,
        blackboard_keys, decorators, services, and children. Composite decorators use a
        composite object with name, show_operations, inner nodes (logic modes and decorator
        classes) and links by node id and pin index, so build can recreate them exactly.
        Disable include_properties/decorators/services to export a structural skeleton.
        Errors: AssetNotFound, NotBehaviorTree, GraphMissing.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_EXPORT,
                {
                    "path": path,
                    "include_properties": include_properties,
                    "include_decorators": include_decorators,
                    "include_services": include_services,
                },
            )
        )

    @mcp.tool()
    def behaviortree_set_node_properties_many(
        path: str,
        items: list[dict[str, Any]],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch properties on up to 50 nodes and compile the tree once.

        Each item is {guid, properties}; guid accepts a full guid or unique prefix and
        properties follows behaviortree_set_node_property. Successful items are applied
        even when others fail, but the asset is saved only when every item succeeds; a
        partial batch returns ok=false, partial=true, saved=false, and keeps the asset
        dirty. items rows carry index, ok, input, and either applied or error. The batch
        envelope also has total, count, failed, failed_count, and succeeded.
        Errors: InvalidRequest, TooManyItems, EditorInPlay, CheckoutFailed.
        """
        precheck = _batch_precheck(items, 50, "items")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(items, ("guid", "properties"))
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_NODE_PROPERTIES_MANY,
                {"path": path, "items": items, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_set_node_blackboard_keys_many(
        path: str,
        items: list[dict[str, Any]],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Point up to 50 node selectors at blackboard keys and compile the tree once.

        Each item is {guid, field, key}; an empty key clears the selector. Successful
        items are applied even when others fail, but the asset is saved only when every
        item succeeds; a partial batch returns ok=false, partial=true, saved=false, and
        keeps the asset dirty. Items rows carry index, ok, input, and either the resolved
        selector fields or error. Duplicate (guid, field) pairs are rejected.
        Errors: InvalidRequest, TooManyItems, EditorInPlay, CheckoutFailed; items may
        return NodeNotFound, AmbiguousGuid, InjectedNode, SelectorNotFound, NoBlackboard,
        BlackboardKeyNotFound, KeyTypeMismatch.
        """
        precheck = _batch_precheck(items, 50, "items")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(items, ("guid", "field", "key"))
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_NODE_BLACKBOARD_KEYS_MANY,
                {"path": path, "items": items, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def behaviortree_set_runtime_blackboard(
        key: str,
        value: Any = None,
        tree: str = "",
        owner: str = "",
        class_name: str = "",
        clear: bool = False,
        max_components: int = 200,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Write one blackboard key on a running Behavior Tree component in PIE.

        Filters narrow the target by tree asset path/name, actor name/class/path, and
        actor class. Exactly one component must match; otherwise TargetNotFound or
        AmbiguousTarget lists candidates. value is typed by the key: bool, number for
        int/float, string for string/name, {x,y,z} for vector, {pitch,yaw,roll} for
        rotator, an object path for object, a class path for class, and a number or enum
        value name for enum. clear=true clears the value. A wrong shape returns
        KeyTypeMismatch with expected, got, and allowed. The write is memory-only: it
        does not dirty or save any package (persisted=false). The result also reports
        scanned_actors, truncated, total_exact, stopped_reason, and elapsed_ms.
        Errors: NotPlaying, TargetNotFound, AmbiguousTarget, NoBlackboard, KeyNotFound,
        KeyTypeMismatch, InvalidRequest.
        """
        return _unwrap(
            client.call(
                messages.BEHAVIORTREE_SET_RUNTIME_BLACKBOARD,
                with_optionals(
                    {
                        "key": key,
                        "tree": tree,
                        "owner": owner,
                        "class_name": class_name,
                        "clear": clear,
                        "max_components": max_components,
                        "max_seconds": max_seconds,
                    },
                    value=value,
                ),
            )
        )
