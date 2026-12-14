"""Functions, events, macros, nodes, pins, links, and comments."""

from __future__ import annotations

from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, page_matches as _page_matches, unwrap as _unwrap, validate_item_keys as _validate_item_keys, write_batch_result as _write_batch_result
from unrealmcp.tools import _validation as _v

from unrealmcp.tools.blueprint._shared import (
    _params,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def blueprint_list_functions(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Blueprint functions, custom events, and macros, including signatures.

        Function entries include local_variables.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_FUNCTIONS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_open_function(path: str, function: str) -> dict[str, Any]:
        """Open the Blueprint editor and focus a function, macro, or event.

        function: name from blueprint_list_functions.
        Function and macro graphs open that graph. Events focus the event node.
        Does not compile or save. AnimGraph and state machine graphs are not opened.
        """
        return _unwrap(client.call(messages.BLUEPRINT_OPEN_FUNCTION, {"path": path, "function": function}))

    @mcp.tool()
    def blueprint_list_graphs(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Blueprint graphs: event graphs, functions, macros (read-only).

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_GRAPHS, {"path": path, "offset": offset, "limit": limit}))

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_add_function(
        path: str,
        name: str,
        parameters: Optional[list[dict[str, Any]]] = None,
        returns: Optional[list[dict[str, Any]]] = None,
        pure: Optional[bool] = None,
        const: Optional[bool] = None,
        access: str = "",
        category: Optional[str] = None,
        tooltip: Optional[str] = None,
        call_in_editor: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a Blueprint function graph.

        parameters/returns: name, type, optional container, value_type, default_value, is_reference.
        type matches blueprint_add_variable. is_reference is only for parameters.
        access: public, protected, private. Omitted fields keep the engine defaults.
        tooltip is the Details panel Description. category is the function category.
        const blueprints and function libraries keep their automatic const/static flags unless set.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_FUNCTION,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    parameters=parameters,
                    returns=returns,
                    pure=pure,
                    const=const,
                    access=access or None,
                    category=category,
                    tooltip=tooltip,
                    call_in_editor=call_in_editor,
                ),
            )
        )

    @mcp.tool()
    def blueprint_remove_function(path: str, name: str, compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Remove a function graph from this Blueprint. UserConstructionScript cannot be removed."""
        return _unwrap(
            client.call(messages.BLUEPRINT_REMOVE_FUNCTION, _params(path, compile, save, name=name))
        )

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_set_function(
        path: str,
        name: str,
        new_name: str = "",
        parameters: Optional[list[dict[str, Any]]] = None,
        returns: Optional[list[dict[str, Any]]] = None,
        pure: Optional[bool] = None,
        const: Optional[bool] = None,
        access: str = "",
        category: Optional[str] = None,
        tooltip: Optional[str] = None,
        call_in_editor: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace a function signature and metadata. Omitted fields stay unchanged.

        parameters and returns, when passed, replace the whole list. tooltip is the Description.
        Parent overrides and interface functions return FunctionNotEditable.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_FUNCTION,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    new_name=new_name or None,
                    parameters=parameters,
                    returns=returns,
                    pure=pure,
                    const=const,
                    access=access or None,
                    category=category,
                    tooltip=tooltip,
                    call_in_editor=call_in_editor,
                ),
            )
        )

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_add_event(
        path: str,
        name: str,
        graph: str = "",
        x: float = 0,
        y: float = 0,
        parameters: Optional[list[dict[str, Any]]] = None,
        access: str = "",
        call_in_editor: Optional[bool] = None,
        net: str = "",
        reliable: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a custom event on an event graph. graph defaults to the first Ubergraph page.

        net: none, server, client, multicast. Built-in events such as BeginPlay are not created here.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_EVENT,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    graph=graph or None,
                    x=x,
                    y=y,
                    parameters=parameters,
                    access=access or None,
                    call_in_editor=call_in_editor,
                    net=net or None,
                    reliable=reliable,
                ),
            )
        )

    @mcp.tool()
    def blueprint_remove_event(path: str, name: str, compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Remove a custom event. Built-in events cannot be removed. Overrides can be removed."""
        return _unwrap(client.call(messages.BLUEPRINT_REMOVE_EVENT, _params(path, compile, save, name=name)))

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_set_event(
        path: str,
        name: str,
        new_name: str = "",
        parameters: Optional[list[dict[str, Any]]] = None,
        access: str = "",
        call_in_editor: Optional[bool] = None,
        net: str = "",
        reliable: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change a custom event name, parameters, access, replication, or call_in_editor.

        Override events return FunctionNotEditable. Omitted fields stay unchanged.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_EVENT,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    new_name=new_name or None,
                    parameters=parameters,
                    access=access or None,
                    call_in_editor=call_in_editor,
                    net=net or None,
                    reliable=reliable,
                ),
            )
        )

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_add_macro(
        path: str,
        name: str,
        parameters: Optional[list[dict[str, Any]]] = None,
        returns: Optional[list[dict[str, Any]]] = None,
        category: Optional[str] = None,
        tooltip: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a macro graph. parameters are inputs and returns are outputs."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_MACRO,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    parameters=parameters,
                    returns=returns,
                    category=category,
                    tooltip=tooltip,
                ),
            )
        )

    @mcp.tool()
    def blueprint_remove_macro(path: str, name: str, compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Remove a macro graph from this Blueprint."""
        return _unwrap(client.call(messages.BLUEPRINT_REMOVE_MACRO, _params(path, compile, save, name=name)))

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_set_macro(
        path: str,
        name: str,
        new_name: str = "",
        parameters: Optional[list[dict[str, Any]]] = None,
        returns: Optional[list[dict[str, Any]]] = None,
        category: Optional[str] = None,
        tooltip: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace a macro signature. Passed parameters and returns replace the whole list."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_MACRO,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    new_name=new_name or None,
                    parameters=parameters,
                    returns=returns,
                    category=category,
                    tooltip=tooltip,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_node(
        path: str,
        node_class: str,
        graph: str = "",
        x: float = 0,
        y: float = 0,
        function: str = "",
        variable: str = "",
        class_name: str = "",
        macro_path: str = "",
        macro_name: str = "",
        delegate: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a K2 node. node_class is a short name such as K2Node_IfThenElse or a /Script class path.

        K2Node_CallFunction requires function (ClassPath:FunctionName or self:FunctionName). VariableGet and
        VariableSet require variable and bind a matching local on function graphs. DynamicCast requires
        class_name. MacroInstance requires macro_path and macro_name. Delegate nodes require delegate from this
        Blueprint; CreateDelegate requires function. An empty graph selects the event graph. The result includes
        guid and pins.
        """
        params = _params(
            path,
            compile,
            save,
            graph=graph or None,
            node_class=node_class,
            x=x,
            y=y,
            function=function or None,
            variable=variable or None,
            macro_path=macro_path or None,
            macro_name=macro_name or None,
        )
        if class_name:
            params["class"] = class_name
        if delegate:
            params["delegate"] = delegate
        return _unwrap(client.call(messages.BLUEPRINT_ADD_NODE, params))

    @mcp.tool()
    def blueprint_remove_node(
        path: str,
        node: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a node by guid. Entry nodes, macro terminals, and built-in events return NodeNotDeletable."""
        return _unwrap(
            client.call(messages.BLUEPRINT_REMOVE_NODE, _params(path, compile, save, graph=graph or None, node=node))
        )

    @mcp.tool()
    def blueprint_connect_pins(
        path: str,
        from_node: str,
        from_pin: str,
        to_node: str,
        to_pin: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Connect two pins. Node arguments are guids from blueprint_find_nodes or blueprint_add_node."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_CONNECT_PINS,
                _params(
                    path,
                    compile,
                    save,
                    graph=graph or None,
                    from_node=from_node,
                    from_pin=from_pin,
                    to_node=to_node,
                    to_pin=to_pin,
                ),
            )
        )

    @mcp.tool()
    def blueprint_break_pin_links(
        path: str,
        node: str,
        pin: str,
        graph: str = "",
        to_node: str = "",
        to_pin: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Break every link on a pin, or only the link to to_node/to_pin when both are set."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_BREAK_PIN_LINKS,
                _params(
                    path,
                    compile,
                    save,
                    graph=graph or None,
                    node=node,
                    pin=pin,
                    to_node=to_node or None,
                    to_pin=to_pin or None,
                ),
            )
        )

    @mcp.tool()
    def blueprint_set_pin_default(
        path: str,
        node: str,
        pin: str,
        value: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set a pin default value. value is Unreal export text or an object path."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_PIN_DEFAULT,
                _params(path, compile, save, graph=graph or None, node=node, pin=pin, value=value),
            )
        )

    @mcp.tool()
    def blueprint_move_node(
        path: str,
        node: str,
        x: float,
        y: float,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Move a node to graph coordinates x, y."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_MOVE_NODE,
                _params(path, compile, save, graph=graph or None, node=node, x=x, y=y),
            )
        )

    @mcp.tool()
    def blueprint_add_comment(
        path: str,
        text: str = "",
        graph: str = "",
        x: float = 0,
        y: float = 0,
        width: float = 400,
        height: float = 200,
        color: Optional[dict[str, float]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a comment box. color is {r, g, b, a}. Move it later with blueprint_move_node."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_COMMENT,
                _params(path, compile, save, text=text, graph=graph or None, x=x, y=y, width=width, height=height, color=color),
            )
        )

    @mcp.tool()
    def blueprint_set_comment(
        path: str,
        node: str,
        graph: str = "",
        text: Optional[str] = None,
        width: Optional[float] = None,
        height: Optional[float] = None,
        color: Optional[dict[str, float]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change a comment box. node is its guid. At least one of text, width, height, or color is required."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_COMMENT,
                _params(
                    path,
                    compile,
                    save,
                    node=node,
                    graph=graph or None,
                    text=text,
                    width=width,
                    height=height,
                    color=color,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_pin(path: str, node: str, graph: str = "", compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Add one pin to a Sequence, Make Array/Set/Map, Select, Add/Multiply, or Switch node.

        A node that cannot grow returns PinNotExpandable.
        """
        return _unwrap(client.call(messages.BLUEPRINT_ADD_PIN, _params(path, compile, save, node=node, graph=graph or None)))

    @mcp.tool()
    def blueprint_remove_pin(
        path: str,
        node: str,
        pin: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove one expandable pin. pin is the pin name. PinNotRemovable means that pin must stay."""
        return _unwrap(
            client.call(messages.BLUEPRINT_REMOVE_PIN, _params(path, compile, save, node=node, pin=pin, graph=graph or None))
        )

    @mcp.tool()
    def blueprint_split_pin(
        path: str,
        node: str,
        pin: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Split a struct or vector pin into its member pins. PinNotSplittable means the pin cannot be split."""
        return _unwrap(
            client.call(messages.BLUEPRINT_SPLIT_PIN, _params(path, compile, save, node=node, pin=pin, graph=graph or None))
        )

    @mcp.tool()
    def blueprint_recombine_pin(
        path: str,
        node: str,
        pin: str,
        graph: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Recombine a split pin. pin may be the parent pin or one of its sub pins."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_RECOMBINE_PIN,
                _params(path, compile, save, node=node, pin=pin, graph=graph or None),
            )
        )

    @mcp.tool()
    def blueprint_add_input_action(
        path: str,
        name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        consume_input: Optional[bool] = None,
        execute_when_paused: Optional[bool] = None,
        override_parent_binding: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place an Input Action node on an Actor Blueprint event graph.

        name comes from blueprint_list_input_actions. The node has Pressed and Released exec pins.
        Omitted flags keep the node defaults: consume and override parent are true, execute when paused is false.
        A non-Actor Blueprint returns InputNotSupported. An unknown name returns InputNotFound.
        A node for the same action already on this Blueprint returns EventAlreadyBound.
        Omit x and y to let the editor choose a position. Remove it with blueprint_remove_node.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_INPUT_ACTION,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    graph=graph or None,
                    x=x,
                    y=y,
                    consume_input=consume_input,
                    execute_when_paused=execute_when_paused,
                    override_parent_binding=override_parent_binding,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_input_axis(
        path: str,
        name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        consume_input: Optional[bool] = None,
        execute_when_paused: Optional[bool] = None,
        override_parent_binding: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place an Input Axis event on an Actor Blueprint event graph.

        name comes from blueprint_list_input_axes. Flags and errors match blueprint_add_input_action.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_INPUT_AXIS,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    graph=graph or None,
                    x=x,
                    y=y,
                    consume_input=consume_input,
                    execute_when_paused=execute_when_paused,
                    override_parent_binding=override_parent_binding,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_actor_event(
        name: str,
        delegate: str,
        level: str = "",
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Bind one actor delegate on that actor's level Blueprint.

        name and level match level_search_actors. delegate comes from blueprint_list_actor_events.
        The node is placed on the level Blueprint event graph. A missing level Blueprint is created
        the same way the editor does. This does not open the Blueprint editor.
        EventAlreadyBound means this actor and delegate are already bound. DelegateNotFound means
        the actor has no such assignable delegate. Remove the node with blueprint_remove_node.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_ACTOR_EVENT,
                _params(
                    "",
                    compile,
                    save,
                    name=name,
                    delegate=delegate,
                    level=level or None,
                    graph=graph or None,
                    x=x,
                    y=y,
                ),
            )
        )

    @mcp.tool()
    def blueprint_set_node_comment(
        path: str,
        node: str,
        graph: str = "",
        text: Optional[str] = None,
        bubble: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set a node's comment. node is its guid. An empty text clears the comment.

        bubble shows the comment bubble. At least one of text or bubble is required.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_NODE_COMMENT,
                _params(path, compile, save, node=node, graph=graph or None, text=text, bubble=bubble),
            )
        )

    @mcp.tool()
    def blueprint_add_knot(
        path: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a reroute knot on a K2 graph. Connect its pins with blueprint_connect_pins."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_KNOT,
                _params(path, compile, save, graph=graph or None, x=x, y=y),
            )
        )

    @mcp.tool()
    def blueprint_copy_nodes(
        path: str,
        nodes: list[str],
        graph: str = "",
        dx: float = 200,
        dy: float = 0,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Copy nodes inside one graph. nodes are guids from blueprint_find_nodes.

        Links among the copies are kept. The copies are not linked back to the originals.
        dx and dy offset the copies from the original positions. The result nodes are the new guids.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_COPY_NODES,
                _params(path, compile, save, nodes=nodes, graph=graph or None, dx=dx, dy=dy),
            )
        )

    @mcp.tool()
    def blueprint_add_event_graph(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add an event graph. Interfaces, macro libraries, and function libraries return EventGraphNotSupported.

        A name already used by a graph, function, or variable returns FunctionExists.
        This does not open the Blueprint editor.
        """
        return _unwrap(client.call(messages.BLUEPRINT_ADD_EVENT_GRAPH, _params(path, compile, save, name=name)))

    @mcp.tool()
    def blueprint_rename_event_graph(
        path: str,
        name: str,
        new_name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename an event graph. new_name must not already be used."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_RENAME_EVENT_GRAPH,
                _params(path, compile, save, name=name, new_name=new_name),
            )
        )

    @mcp.tool()
    def blueprint_remove_event_graph(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Delete an event graph. The last event graph, and graphs that cannot be deleted, return GraphNotDeletable."""
        return _unwrap(client.call(messages.BLUEPRINT_REMOVE_EVENT_GRAPH, _params(path, compile, save, name=name)))

    @mcp.tool()
    def blueprint_add_input_touch(
        path: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        consume_input: Optional[bool] = None,
        execute_when_paused: Optional[bool] = None,
        override_parent_binding: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place one Input Touch node on an Actor Blueprint event graph.

        The node has Pressed, Released, Moved, and Location pins. A second touch node returns EventAlreadyBound.
        Flags match blueprint_add_input_key. A non-Actor Blueprint returns InputNotSupported.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_INPUT_TOUCH,
                _params(
                    path,
                    compile,
                    save,
                    graph=graph or None,
                    x=x,
                    y=y,
                    consume_input=consume_input,
                    execute_when_paused=execute_when_paused,
                    override_parent_binding=override_parent_binding,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_spawn_actor(
        path: str,
        class_name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place a Spawn Actor from Class node and bind its class.

        class_name must be an Actor subclass. Exposed spawn properties appear on the node.
        A non-K2 graph returns GraphNotSupported. An abstract or non-Actor class returns InvalidClass.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_SPAWN_ACTOR,
                _params(path, compile, save, graph=graph or None, x=x, y=y, **{"class": class_name}),
            )
        )

    @mcp.tool()
    def blueprint_add_create_widget(
        path: str,
        class_name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place a Create Widget node and bind its widget class.

        class_name must be a UserWidget subclass. InvalidClass means the class cannot be created.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_CREATE_WIDGET,
                _params(path, compile, save, graph=graph or None, x=x, y=y, **{"class": class_name}),
            )
        )

    @mcp.tool()
    def blueprint_add_get_subsystem(
        path: str,
        class_name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place a Get Subsystem node bound to class_name.

        Engine subsystems use the engine node. Game instance, world, and local player subsystems use the game node.
        Other classes return InvalidClass. The construction script returns GraphNotSupported.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_GET_SUBSYSTEM,
                _params(path, compile, save, graph=graph or None, x=x, y=y, **{"class": class_name}),
            )
        )
