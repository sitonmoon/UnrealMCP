"""Blueprint asset lifecycle, compilation, settings, overrides, and interfaces."""

from __future__ import annotations

from typing import Any, Optional
from mcp.server.mcpserver import MCPServer
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, page_matches as _page_matches, unwrap as _unwrap, validate_item_keys as _validate_item_keys, write_batch_result as _write_batch_result

from unrealmcp.tools.blueprint._shared import (
    _params,
)

def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def blueprint_create(
        path: str,
        parent_class: str = "/Script/Engine.Actor",
        blueprint_type: str = "normal",
        compile: bool = True,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Create a normal Actor/Object Blueprint.

        path: /Game/Blueprints/BP_Example
        parent_class: e.g. /Script/Engine.Actor or /Script/MyGame.MyCharacter
        blueprint_type: normal, const, interface, function_library
        save: when true (default), write the uasset and then mark it for add. false leaves it dirty in memory.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_CREATE,
                {
                    "path": path,
                    "parent_class": parent_class,
                    "blueprint_type": blueprint_type,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blueprint_get_info(path: str) -> dict[str, Any]:
        """Get Blueprint parent class, generated class, variables, components, functions, and graphs.

        path: a Blueprint asset, or a level loaded in the current editor world
        (/Game/Maps/Foo or /Game/Maps/Foo.Foo). A previous result path is also accepted.
        A level Blueprint includes level (the map package) and blueprint_type level_script.
        A read does not create a missing level Blueprint (LevelBlueprintNotFound).
        An unloaded map returns LevelNotLoaded. variables_total, components_total,
        functions_total, and graphs_total report the full sizes of the bounded arrays.
        """
        return _unwrap(client.call(messages.BLUEPRINT_GET_INFO, {"path": path}))

    @mcp.tool()
    def blueprint_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get parent class, variables, functions, and graphs for 1 to 20 Blueprints.

        Each path matches blueprint_get_info. Each entry loads a Blueprint, so keep batches small.
        items keeps the input order; every entry has ok, input, and either result or error.
        failed is the number of entries that returned an error.
        """
        return _call_many(client, messages.BLUEPRINT_GET_INFO, [{"path": path} for path in paths], max_items=20)

    @mcp.tool()
    def blueprint_compile(
        path: str, save: bool = True, strict: bool = False, timeout: float = 180.0
    ) -> dict[str, Any]:
        """Compile a Blueprint and return success/failure plus compiler messages.

        Works for normal, widget, and anim Blueprints. timeout: seconds to wait. Compilation
        runs on the editor game thread. save=true checks out and writes the package; save=false
        leaves it dirty. strict=true turns a failed compile into a CompileFailed error with
        details {path, compile, saved, dirty}; the default false returns the payload with
        compile.success so the caller can decide.
        """
        result = _unwrap(
            client.call(
                messages.BLUEPRINT_COMPILE,
                {"path": path, "save": save},
                timeout=timeout,
            )
        )
        if strict and isinstance(result, dict):
            compile_info = result.get("compile")
            if isinstance(compile_info, dict) and not compile_info.get("success"):
                return _error(
                    "CompileFailed",
                    "Blueprint failed to compile",
                    {
                        "path": result.get("path", ""),
                        "compile": compile_info,
                        "saved": result.get("saved", False),
                        "dirty": result.get("dirty", False),
                    },
                )
        return result

    @mcp.tool()
    def blueprint_list_overrides(
        path: str,
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
    ) -> dict[str, Any]:
        """List parent functions and events this Blueprint can still override.

        Each item has name, class, category, as_event, parameters, and returns.
        Anim Blueprint graph functions are omitted. Already implemented overrides are omitted.
        offset/limit: page the rows; limit defaults to 100, max 1000; pass 0 for all.
        overrides_total, offset, count, and truncated describe the full list.
        fields: default is compact: name, class, category, as_event.
        Pass ["*"] for parameters and returns.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_LIST_OVERRIDES,
                {
                    "path": path,
                    "offset": offset,
                    "limit": limit,
                    "fields": ["name", "class", "category", "as_event"] if fields is None else fields,
                },
            )
        )

    @mcp.tool()
    def blueprint_add_override(
        path: str,
        name: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add an override for a parent function or event.

        name comes from blueprint_list_overrides. When as_event is true, the node is placed on
        graph (default: the first event graph). Omit x and y to let the editor choose a position.
        Otherwise a function graph is created and its signature stays locked.
        Remove an event override with blueprint_remove_node, or a function override with blueprint_remove_function.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_OVERRIDE,
                _params(path, compile, save, name=name, graph=graph or None, x=x, y=y),
            )
        )

    @mcp.tool()
    def blueprint_list_interfaces(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List interfaces implemented by this Blueprint and inherited from its parents.

        Each item has name, class, inherited, and functions. functions are graph names on this Blueprint.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_INTERFACES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_add_interface(
        path: str,
        class_name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Implement an interface on this Blueprint.

        class_name is an interface class path or an interface Blueprint path.
        Macro libraries and function libraries are rejected. This does not open a class picker.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_INTERFACE,
                _params(path, compile, save, **{"class": class_name}),
            )
        )

    @mcp.tool()
    def blueprint_remove_interface(
        path: str,
        class_name: str,
        preserve: bool = False,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove an interface implemented by this Blueprint.

        Inherited interfaces cannot be removed here. preserve keeps the interface functions as normal functions.
        This does not open a confirmation dialog.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_REMOVE_INTERFACE,
                _params(path, compile, save, preserve=preserve, **{"class": class_name}),
            )
        )

    @mcp.tool()
    def blueprint_list_callables(
        path: str,
        name: str = "",
        class_name: str = "",
        offset: int = 0,
        limit: int = 50,
        fields: list[str] | None = None,
    ) -> dict[str, Any]:
        """List BlueprintCallable and BlueprintPure functions on this Blueprint, its parents, and interfaces.

        Each item has name, class, spec, parameters, returns, pure, const, static, inherited, and category. spec
        is passed to blueprint_add_node as function; local functions use self:Name. name is a case-insensitive
        substring and class_name limits the owner. Delegate signatures, ubergraph functions, and
        BlueprintInternalUseOnly functions are omitted. offset/limit default to 50 (max 1000, 0 = all); fields defaults
        to name, class, spec, inherited.
        """
        params: dict[str, Any] = {
            "path": path,
            "offset": offset,
            "limit": limit,
            "fields": ["name", "class", "spec", "inherited"] if fields is None else fields,
        }
        if name:
            params["name"] = name
        if class_name:
            params["class"] = class_name
        return _unwrap(client.call(messages.BLUEPRINT_LIST_CALLABLES, params))

    @mcp.tool()
    def blueprint_list_component_events(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List BlueprintAssignable multicast delegates on this Blueprint's components.

        Includes components from this Blueprint, parent Blueprints, and native parent classes.
        Each item has component, delegate, class, parameters, bound, and guid.
        guid is empty when the event is not bound. A Blueprint with no components returns an empty list.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_COMPONENT_EVENTS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_get_class_settings(path: str) -> dict[str, Any]:
        """Read this Blueprint's class settings.

        Returns parent_class, description, category, display_name, namespace, hide_categories,
        abstract, deprecated, const_class, and compile_mode.
        compile_mode is default, development, or final.
        hide_categories are the categories added on this Blueprint, not categories inherited from the parent.
        """
        return _unwrap(client.call(messages.BLUEPRINT_GET_CLASS_SETTINGS, {"path": path}))

    @mcp.tool()
    def blueprint_set_class_settings(
        path: str,
        parent_class: Optional[str] = None,
        description: Optional[str] = None,
        category: Optional[str] = None,
        display_name: Optional[str] = None,
        namespace: Optional[str] = None,
        hide_categories: Optional[list[str]] = None,
        abstract: Optional[bool] = None,
        deprecated: Optional[bool] = None,
        const_class: Optional[bool] = None,
        compile_mode: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change class settings; omitted fields stay unchanged and at least one field is required.

        An empty description, category, display_name, or namespace clears it. hide_categories replaces the list;
        it contains categories added on this Blueprint. compile_mode is default, development, or final.
        parent_class reparents without a picker. Interfaces, macro libraries, function libraries, level
        Blueprints, and Anim Blueprints cannot reparent; a Widget parent must be a UserWidget subclass.
        ParentCycle and ParentImplementsInterface are reported. Reparenting can drop component overrides.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_CLASS_SETTINGS,
                _params(
                    path,
                    compile,
                    save,
                    parent_class=parent_class,
                    description=description,
                    category=category,
                    display_name=display_name,
                    namespace=namespace,
                    hide_categories=hide_categories,
                    abstract=abstract,
                    deprecated=deprecated,
                    const_class=const_class,
                    compile_mode=compile_mode or None,
                ),
            )
        )

    @mcp.tool()
    def blueprint_list_actor_events(
        name: str,
        level: str = "",
        offset: int = 0,
        limit: int = 0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List BlueprintAssignable delegates on a loaded level actor.

        name and level match level_search_actors. Each event has delegate, class, parameters, bound, and guid.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        fields projects event keys (["*"] is accepted).
        """
        params: dict[str, Any] = {"name": name}
        if level:
            params["level"] = level
        params["offset"] = offset
        params["limit"] = limit
        result = _unwrap(client.call(messages.BLUEPRINT_LIST_ACTOR_EVENTS, params))
        field_error = _apply_row_fields(
            result, "events", fields, ("delegate", "class", "parameters", "bound", "guid")
        )
        return field_error if field_error is not None else result

    @mcp.tool()
    def blueprint_list_input_keys() -> dict[str, Any]:
        """List keyboard, mouse, and gamepad keys that can be bound in a Blueprint.

        Analog axes are omitted. The names match blueprint_add_input_key.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_INPUT_KEYS, {}))

    @mcp.tool()
    def blueprint_add_input_key(
        path: str,
        key: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        control: Optional[bool] = None,
        alt: Optional[bool] = None,
        shift: Optional[bool] = None,
        command: Optional[bool] = None,
        consume_input: Optional[bool] = None,
        execute_when_paused: Optional[bool] = None,
        override_parent_binding: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place an Input Key node on an Actor Blueprint event graph.

        key comes from blueprint_list_input_keys, such as SpaceBar or LeftMouseButton.
        Omitted modifiers are false. Omitted consume_input and override_parent_binding stay true.
        execute_when_paused stays false. The same key and modifiers already placed return EventAlreadyBound.
        A non-Actor Blueprint returns InputNotSupported. An unknown key returns InputNotFound.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_INPUT_KEY,
                _params(
                    path,
                    compile,
                    save,
                    key=key,
                    graph=graph or None,
                    x=x,
                    y=y,
                    control=control,
                    alt=alt,
                    shift=shift,
                    command=command,
                    consume_input=consume_input,
                    execute_when_paused=execute_when_paused,
                    override_parent_binding=override_parent_binding,
                ),
            )
        )
