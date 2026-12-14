"""Variables, components, properties, dispatchers, and timelines."""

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
    def blueprint_get_property_many(items: list[dict[str, Any]]) -> dict[str, Any]:
        """Run blueprint_get_property for 1 to 20 parameter sets.

        Each item uses the same keys as blueprint_get_property: path, target, and property.
        items keeps the input order; every entry has ok, input, and either result or error.
        failed is the number of entries that returned an error.
        """
        return _call_many(
            client,
            messages.BLUEPRINT_GET_PROPERTY,
            items,
            max_items=20,
            item_keys=("path", "target", "property"),
        )

    @mcp.tool()
    def blueprint_list_variables(
        path: str,
        offset: int = 0,
        limit: int = 200,
        fields: list[str] | None = None,
    ) -> dict[str, Any]:
        """List variables declared on this Blueprint (not inherited native properties).

        offset/limit: page the rows; limit defaults to 200, max 1000; pass 0 for all.
        variables_total, offset, count, and truncated describe the full list.
        fields: default is compact: name, type, container, default_value, category,
        instance_editable, blueprint_read_only. Pass ["*"] for tooltip, replication,
        rep_notify, inherited, value_type, and cdo_value. cdo_value needs a CDO lookup
        per variable, so request it only when the default value matters.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_LIST_VARIABLES,
                {
                    "path": path,
                    "offset": offset,
                    "limit": limit,
                    "fields": fields
                    if fields is not None
                    else [
                        "name",
                        "type",
                        "container",
                        "default_value",
                        "category",
                        "instance_editable",
                        "blueprint_read_only",
                    ],
                },
            )
        )

    @mcp.tool()
    def blueprint_add_variable(
        path: str,
        name: str,
        type: str,
        container: str = "none",
        value_type: str = "",
        default_value: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a Blueprint member variable.

        type: bool, int, float, string, name, text, FVector, FRotator, FTransform, or a UClass/USTRUCT/UEnum path.
        container: none, array, set, map. For map, value_type is the value pin type.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_VARIABLE,
                {
                    "path": path,
                    "name": name,
                    "type": type,
                    "container": container,
                    "value_type": value_type,
                    "default_value": default_value,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def blueprint_remove_variable(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a variable declared on this Blueprint. Inherited variables cannot be removed.

        Removing an event dispatcher also removes its signature graph and the nodes that call or bind it.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_REMOVE_VARIABLE,
                {"path": path, "name": name, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def blueprint_set_variable_default(
        path: str,
        name: str,
        value: Any,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set an editable Blueprint variable default on the CDO. The Blueprint should already be compiled.

        value may be a JSON object, array, number, bool, or null.
        null clears an object reference or a container. A string is still Unreal export text.
        PropertyNotEditable means the variable is not editable on the class default.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_VARIABLE_DEFAULT,
                {"path": path, "name": name, "value": value, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def blueprint_set_variable(
        path: str,
        name: str,
        new_name: str = "",
        type: str = "",
        container: str = "",
        value_type: str = "",
        default_value: Optional[str] = None,
        category: Optional[str] = None,
        tooltip: Optional[str] = None,
        instance_editable: Optional[bool] = None,
        blueprint_read_only: Optional[bool] = None,
        replication: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change a member variable declared on this Blueprint. Omitted fields stay unchanged.

        new_name renames it and updates variable nodes. type replaces the pin type.
        type and container match blueprint_add_variable. default_value is Unreal export text.
        An empty tooltip clears the description. An empty category uses the default category.
        replication: none, replicated, or rep_notify. rep_notify uses OnRep_<name>.
        Maps and sets cannot be replicated. Inherited variables cannot be changed.
        """
        fields: dict[str, Any] = {
            "name": name,
            "new_name": new_name or None,
            "default_value": default_value,
            "category": category,
            "tooltip": tooltip,
            "instance_editable": instance_editable,
            "blueprint_read_only": blueprint_read_only,
            "replication": replication or None,
        }
        if type:
            fields["type"] = type
            fields["container"] = container or "none"
            if value_type:
                fields["value_type"] = value_type
        return _unwrap(client.call(messages.BLUEPRINT_SET_VARIABLE, _params(path, compile, save, **fields)))

    @mcp.tool()
    def blueprint_list_components(
        path: str, offset: int = 0, limit: int = 0, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """List SCS components, including inherited parent Blueprint components marked inherited=true.

        Editable native components from the C++ parent class are included with native=true and inherited=true.
        SCS entries have native=false. Construction-script Add Component templates have construction=true.
        Each item has name, class, parent, inherited, native, construction, is_root, is_default_root, and socket.
        An Actor Blueprint with no generated class is compiled first. That read does not save, so the package may be dirty.
        CompileFailed means that compile failed. Widget, Anim, and Object Blueprints are not compiled by this call.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        fields projects component keys (["*"] is accepted).
        """
        result = _unwrap(
            client.call(messages.BLUEPRINT_LIST_COMPONENTS, {"path": path, "offset": offset, "limit": limit})
        )
        field_error = _apply_row_fields(result, "components", fields)
        return field_error if field_error is not None else result

    @mcp.tool()
    def blueprint_add_component(
        path: str,
        class_name: str = "",
        name: str = "",
        attach_to: str = "",
        template_asset: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add an ActorComponent to a Blueprint SCS.

        class_name: e.g. /Script/Engine.StaticMeshComponent. Optional when template_asset selects a primary component class.
        attach_to: optional existing component name.
        template_asset: optional asset assigned to the new template, such as a static mesh, particle system, or sound.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_COMPONENT,
                _params(
                    path,
                    compile,
                    save,
                    **{"class": class_name or None, "name": name or None, "attach_to": attach_to or None, "asset": template_asset or None},
                ),
            )
        )

    @mcp.tool()
    def blueprint_remove_component(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a component declared on this Blueprint. Inherited components cannot be deleted."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_REMOVE_COMPONENT,
                {"path": path, "name": name, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def blueprint_set_component(
        path: str,
        name: str,
        new_name: str = "",
        attach_to: str = "",
        socket: Optional[str] = None,
        make_root: bool = False,
        category: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename a component, attach it, set its parent socket or category, or make it the root.

        Pass at least one of new_name, attach_to, socket, make_root, and category. Inherited components cannot
        change. attach_to may be on this Blueprint, a parent Blueprint, or native; reparenting without socket
        clears the socket. make_root removes the default scene root and cannot combine with attach_to or socket.
        Changing only socket or category does not mark the Blueprint structurally modified.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_COMPONENT,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    new_name=new_name or None,
                    attach_to=attach_to or None,
                    socket=socket,
                    category=category,
                    make_root=True if make_root else None,
                ),
            )
        )

    @mcp.tool()
    def blueprint_list_component_sockets(path: str, name: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List sockets and bones on a scene component template.

        Static mesh sockets come from the mesh. A skeletal mesh also includes skeleton bone names.
        A non-scene component returns ComponentNotMovable.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_COMPONENT_SOCKETS, {"path": path, "name": name, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_duplicate_component(
        path: str,
        name: str,
        new_name: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Duplicate a component and its descendant components on this Blueprint.

        Descendants keep their parent and socket. new_name names only the root of the copy.
        An inherited component becomes new components on this Blueprint.
        Duplicating the scene root attaches the copied root to that root.
        At most 100 components. The result includes components.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_DUPLICATE_COMPONENT,
                _params(path, compile, save, name=name, new_name=new_name or None),
            )
        )

    @mcp.tool()
    def blueprint_copy_component(
        path: str,
        name: str,
        target: str,
        new_name: str = "",
        attach_to: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Copy a component and its descendants to another Actor Blueprint.

        Descendants keep their parent and socket. The same Blueprint returns InvalidRequest.
        attach_to is a scene component on the target for the copied root. Only the target package is checked out.
        At most 100 components. The result includes components.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_COPY_COMPONENT,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    target=target,
                    new_name=new_name or None,
                    attach_to=attach_to or None,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_construction_component(
        path: str,
        class_name: str = "",
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        template_asset: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place an Add Component node in the construction script and create its template.

        class_name must be a spawnable ActorComponent without Within markup.
        It may be omitted when template_asset selects a primary component class.
        template_asset is assigned to the template, such as a static mesh, particle system, or sound.
        An omitted graph uses the construction script. Any other graph returns GraphNotSupported.
        The result includes guid and template. Read or write the template with blueprint_get_property
        and blueprint_set_property. Remove the node with blueprint_remove_node.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_CONSTRUCTION_COMPONENT,
                _params(
                    path,
                    compile,
                    save,
                    **{"class": class_name or None, "graph": graph or None, "x": x, "y": y, "asset": template_asset or None},
                ),
            )
        )

    @mcp.tool()
    def blueprint_list_component_overrides(path: str, name: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List editable property names that differ from the parent template.

        name is an inherited SCS component or a native component. A component added on this
        Blueprint returns ComponentNotInherited. properties is empty when nothing is overridden.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_COMPONENT_OVERRIDES, {"path": path, "name": name, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_reset_component_override(
        path: str,
        name: str,
        property: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Restore inherited component overrides to the parent template.

        An omitted property restores every override. For a parent Blueprint SCS component that
        removes the override record and marks the Blueprint structurally modified.
        One property is copied back without a structural change, unless it was the last difference.
        The last difference also removes the override record. A property that is not overridden
        returns PropertyNotFound. A native component copies values back onto this Blueprint's template.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_RESET_COMPONENT_OVERRIDE,
                _params(path, compile, save, name=name, property=property or None),
            )
        )

    @mcp.tool()
    def blueprint_get_child_actor(path: str, component: str) -> dict[str, Any]:
        """Read a Child Actor component's class and the editable properties of its child template.

        component is the Child Actor component name. A different component returns ChildActorNotSupported.
        class is empty when no child class is set. values is omitted when there is no template.
        """
        return _unwrap(client.call(messages.BLUEPRINT_GET_CHILD_ACTOR, {"path": path, "component": component}))

    @mcp.tool()
    def blueprint_set_child_actor(
        path: str,
        component: str,
        class_name: Optional[str] = None,
        values: Optional[dict[str, Any]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set a Child Actor component's class or the editable properties of its child template.

        class_name empty clears the child class. values uses the same JSON as blueprint_set_property.
        A class that is not a placeable Actor returns InvalidClass. Changing the class marks the Blueprint
        structurally modified. Changing only values does not.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_CHILD_ACTOR,
                _params(path, compile, save, component=component, **{"class": class_name, "values": values}),
            )
        )

    @mcp.tool()
    def blueprint_get_collision(path: str, component: str) -> dict[str, Any]:
        """Read collision profile, enabled state, and channel responses on a component template.

        component is an SCS component, an inherited component, a native component, or a
        construction-script Add Component template. A non-primitive returns CollisionNotSupported.
        Responses use visibility, camera, world_static, world_dynamic, pawn, physics_body, vehicle,
        and destructible. Values are ignore, overlap, or block.
        """
        return _unwrap(client.call(messages.BLUEPRINT_GET_COLLISION, {"path": path, "component": component}))

    @mcp.tool()
    def blueprint_set_collision(
        path: str,
        component: str,
        profile: Optional[str] = None,
        collision_enabled: Optional[str] = None,
        responses: Optional[dict[str, str]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Write collision on a component template. At least one of profile, collision_enabled, or responses is required.

        collision_enabled is no_collision, query, physics, or query_and_physics.
        Writing an inherited component creates an override. This write is not structural.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_COLLISION,
                _params(
                    path,
                    compile,
                    save,
                    component=component,
                    profile=profile,
                    enabled=collision_enabled,
                    responses=responses,
                ),
            )
        )

    @mcp.tool()
    def blueprint_get_spline(path: str, component: str) -> dict[str, Any]:
        """Read spline points on a component template in local space.

        Each point has location, arrive, leave, and type. closed reports the loop.
        A non-spline returns SplineNotFound. Level spline tools use world space.
        """
        return _unwrap(client.call(messages.BLUEPRINT_GET_SPLINE, {"path": path, "component": component}))

    @mcp.tool()
    def blueprint_set_spline(
        path: str,
        component: str,
        points: Optional[list[dict[str, Any]]] = None,
        closed: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace spline points or set the closed loop on a component template.

        Points are in the component's local space, at most 200. type is linear, curve,
        curve_clamped, curve_custom, or constant. points or closed is required.
        Writing an inherited component creates an override. This write is not structural.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_SPLINE,
                _params(path, compile, save, component=component, points=points, closed=closed),
            )
        )

    @mcp.tool()
    def blueprint_get_property(
        path: str,
        target: str = "Default",
        property: str = "",
    ) -> dict[str, Any]:
        """Get editable CDO or component template properties as JSON.

        target is Default/CDO, an SCS or native component name, or a construction-script Add Component template
        name. Omit property to dump every editable property. Structs are objects and object references are asset
        path strings. A native component read uses the generated class template. An Actor Blueprint without a
        generated class is compiled first and not saved. ComponentNotEditable, PropertyNotEditable,
        PropertyNotFound, and CompileFailed are reported.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_GET_PROPERTY,
                {"path": path, "target": target, "property": property},
            )
        )

    @mcp.tool()
    def blueprint_set_property(
        path: str,
        target: str = "Default",
        values: Optional[dict[str, Any]] = None,
        property: str = "",
        value: Any = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set editable CDO or component properties from JSON.

        Names accept the reflection name, authored name, or standardized JSON name. Structs are objects, arrays
        are arrays, and a string is still accepted as Unreal export text. An inherited component writes an
        override; a native component writes this Blueprint's template only. An Actor Blueprint without a
        generated class is checked out and compiled first. This does not mark the Blueprint structurally
        modified. ComponentNotEditable and PropertyNotEditable are reported.
        """
        params: dict[str, Any] = {
            "path": path,
            "target": target,
            "compile": compile,
            "save": save,
        }
        if values is not None:
            params["values"] = values
        else:
            params["property"] = property
            params["value"] = value
        return _unwrap(client.call(messages.BLUEPRINT_SET_PROPERTY, params))

    @mcp.tool()
    def blueprint_set_properties_many(
        path: str,
        items: list[dict[str, Any]],
        compile: bool = True,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Patch 1 to 20 CDO or component property sets on one Blueprint.

        Each item matches blueprint_set_property: target is optional (default Default), and the
        item carries values or property plus value. Items are applied with compile and save
        disabled; when every item succeeds the Blueprint is compiled once (compile=true) or just
        saved (compile=false, save=true). Any failure leaves saved false and the Blueprint dirty.
        Every entry has index, ok, input, and either result or error. failed counts item failures
        and succeeded counts item successes. A final compile/save failure is reported in save_error
        with ok false while the items stay ok.
        """
        precheck = _batch_precheck(items, 20, "items")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(items, ("target", "values", "property", "value"))
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(items):
            params: dict[str, Any] = {
                "path": path,
                "target": item.get("target", "Default"),
                "compile": False,
                "save": False,
            }
            if "values" in item:
                params["values"] = item["values"]
            else:
                params["property"] = item.get("property", "")
                params["value"] = item.get("value")
            response = client.call(messages.BLUEPRINT_SET_PROPERTY, params, timeout=timeout)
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

        compile_result: dict[str, Any] | None = None
        save_error: dict[str, Any] | None = None
        saved = False
        if failed == 0 and (compile or save):
            if compile:
                response = client.call(
                    messages.BLUEPRINT_COMPILE, {"path": path, "save": save}, timeout=timeout
                )
            else:
                response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
            if response.get("ok"):
                compile_result = response.get("result")
                result = compile_result if isinstance(compile_result, dict) else {}
                saved = bool(result["saved"]) if "saved" in result else bool(save)
            else:
                save_error = response.get("error")
                compile_result = {"ok": False, "error": save_error}

        payload = _write_batch_result(
            results,
            failed,
            saved=saved and save_error is None,
            save_requested=save,
            extra={"items": results},
        )
        if save_error is not None:
            payload["save_error"] = save_error
        if compile_result is not None:
            payload["compile"] = compile_result
        return payload

    @mcp.tool()
    def blueprint_list_local_variables(path: str, function: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List local variables on a Blueprint function.

        Each entry has name, type, container, default_value, and guid.
        Maps also include value_type. Macros, event graphs, and interface Blueprints are rejected.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_LIST_LOCAL_VARIABLES,
                {"path": path, "function": function, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def blueprint_add_local_variable(
        path: str,
        function: str,
        name: str,
        type: str,
        container: str = "none",
        value_type: str = "",
        default_value: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a local variable to a Blueprint function.

        type and container match blueprint_add_variable. default_value is Unreal export text.
        The name cannot match a member, component, function, parameter, or another local in this function.
        UserConstructionScript and overrides can have locals. Interface Blueprints cannot.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_LOCAL_VARIABLE,
                _params(
                    path,
                    compile,
                    save,
                    function=function,
                    name=name,
                    type=type,
                    container=container,
                    value_type=value_type or None,
                    default_value=default_value,
                ),
            )
        )

    @mcp.tool()
    def blueprint_set_local_variable(
        path: str,
        function: str,
        name: str,
        new_name: str = "",
        type: str = "",
        container: str = "",
        value_type: str = "",
        default_value: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change a function local variable. Omitted fields stay unchanged.

        new_name renames it and updates nodes in the function. type replaces the pin type and clears
        the stored default unless default_value is also passed. default_value is Unreal export text.
        Rename and type change require the function on the skeleton class.
        """
        fields: dict[str, Any] = {
            "function": function,
            "name": name,
            "new_name": new_name or None,
            "default_value": default_value,
        }
        if type:
            fields["type"] = type
            fields["container"] = container or "none"
            if value_type:
                fields["value_type"] = value_type
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_LOCAL_VARIABLE,
                _params(path, compile, save, **fields),
            )
        )

    @mcp.tool()
    def blueprint_remove_local_variable(
        path: str,
        function: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a function local variable and variable nodes that reference it in that function."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_REMOVE_LOCAL_VARIABLE,
                _params(path, compile, save, function=function, name=name),
            )
        )

    @mcp.tool()
    def blueprint_list_dispatchers(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List event dispatchers declared on this Blueprint. Each item has name and parameters.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_DISPATCHERS, {"path": path, "offset": offset, "limit": limit}))

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_add_dispatcher(
        path: str,
        name: str,
        parameters: Optional[list[dict[str, Any]]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add an event dispatcher. parameters match blueprint_add_function and there is no return value.

        Interfaces, macro libraries, and function libraries are rejected.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_DISPATCHER,
                _params(path, compile, save, name=name, parameters=parameters),
            )
        )

    @mcp.tool()
    def blueprint_remove_dispatcher(path: str, name: str, compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Remove an event dispatcher, its signature graph, and nodes that call or bind it.

        Also cleans a leftover signature graph when the member variable is already gone.
        """
        return _unwrap(client.call(messages.BLUEPRINT_REMOVE_DISPATCHER, _params(path, compile, save, name=name)))

    @_v.param_rules(parameters=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))), returns=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value", "is_reference"), required=("name", "type"))))
    @mcp.tool()
    def blueprint_set_dispatcher(
        path: str,
        name: str,
        new_name: str = "",
        parameters: Optional[list[dict[str, Any]]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename an event dispatcher or replace its parameters. There is no return value.

        new_name also updates existing delegate nodes. An omitted parameters list is left unchanged.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_DISPATCHER,
                _params(path, compile, save, name=name, new_name=new_name or None, parameters=parameters),
            )
        )

    @mcp.tool()
    def blueprint_list_timelines(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List timelines on this Blueprint, including length, playback flags, node guid, and tracks.

        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.BLUEPRINT_LIST_TIMELINES, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def blueprint_add_timeline(
        path: str,
        name: str = "",
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        length: Optional[float] = None,
        length_mode: str = "",
        auto_play: Optional[bool] = None,
        loop: Optional[bool] = None,
        replicated: Optional[bool] = None,
        ignore_time_dilation: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a timeline node on an event graph and create its template.

        Only Actor Blueprints with an event graph are supported. length_mode is timeline or last_keyframe.
        Omit x and y to let the editor choose a position. An empty name keeps the generated name.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_TIMELINE,
                _params(
                    path,
                    compile,
                    save,
                    name=name or None,
                    graph=graph or None,
                    x=x,
                    y=y,
                    length=length,
                    length_mode=length_mode or None,
                    auto_play=auto_play,
                    loop=loop,
                    replicated=replicated,
                    ignore_time_dilation=ignore_time_dilation,
                ),
            )
        )

    @mcp.tool()
    def blueprint_remove_timeline(path: str, name: str, compile: bool = True, save: bool = True) -> dict[str, Any]:
        """Remove a timeline template and its node."""
        return _unwrap(client.call(messages.BLUEPRINT_REMOVE_TIMELINE, _params(path, compile, save, name=name)))

    @mcp.tool()
    def blueprint_set_timeline(
        path: str,
        name: str,
        new_name: str = "",
        length: Optional[float] = None,
        length_mode: str = "",
        auto_play: Optional[bool] = None,
        loop: Optional[bool] = None,
        replicated: Optional[bool] = None,
        ignore_time_dilation: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change a timeline name, length, length mode, or playback flags. At least one field is required."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_TIMELINE,
                _params(
                    path,
                    compile,
                    save,
                    name=name,
                    new_name=new_name or None,
                    length=length,
                    length_mode=length_mode or None,
                    auto_play=auto_play,
                    loop=loop,
                    replicated=replicated,
                    ignore_time_dilation=ignore_time_dilation,
                ),
            )
        )

    @mcp.tool()
    def blueprint_add_timeline_track(
        path: str,
        timeline: str,
        name: str,
        type: str,
        keys: Optional[list[dict[str, Any]]] = None,
        curve: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a timeline track.

        type is float, vector, linear_color, or event.
        float keys are {time, value}. vector keys are {time, x, y, z}.
        linear_color keys are {time, r, g, b, a}. event keys are {time}.
        Optional interp is constant, linear, or cubic. The default is linear.
        curve is an existing Curve asset. float and event use CurveFloat, vector uses CurveVector,
        and linear_color uses CurveLinearColor. curve and keys cannot both be set.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_TIMELINE_TRACK,
                _params(path, compile, save, timeline=timeline, name=name, type=type, keys=keys, curve=curve),
            )
        )

    @mcp.tool()
    def blueprint_remove_timeline_track(
        path: str,
        timeline: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove one timeline track by name."""
        return _unwrap(
            client.call(
                messages.BLUEPRINT_REMOVE_TIMELINE_TRACK,
                _params(path, compile, save, timeline=timeline, name=name),
            )
        )

    @mcp.tool()
    def blueprint_set_timeline_track(
        path: str,
        timeline: str,
        name: str,
        new_name: str = "",
        keys: Optional[list[dict[str, Any]]] = None,
        curve: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename a timeline track, replace its keys, or change its curve.

        keys uses the same shape as blueprint_add_timeline_track.
        curve is an existing Curve asset and makes the track external. An empty curve switches
        the track back to an internal copy of those keys. curve and keys cannot both be set
        when curve is an asset path. Writing keys on an external curve returns ExternalCurveNotSupported.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_SET_TIMELINE_TRACK,
                _params(path, compile, save, timeline=timeline, name=name, new_name=new_name or None, keys=keys, curve=curve),
            )
        )

    @mcp.tool()
    def blueprint_add_component_event(
        path: str,
        component: str,
        delegate: str,
        graph: str = "",
        x: Optional[float] = None,
        y: Optional[float] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a component bound event on an event graph.

        component and delegate come from blueprint_list_component_events.
        The same component and delegate cannot be bound twice. This does not open the Blueprint editor.
        Omit x and y to let the editor choose a position. Remove the node with blueprint_remove_node.
        """
        return _unwrap(
            client.call(
                messages.BLUEPRINT_ADD_COMPONENT_EVENT,
                _params(path, compile, save, component=component, delegate=delegate, graph=graph or None, x=x, y=y),
            )
        )
