from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap
from unrealmcp.tools import _validation as _v


def register(mcp: MCPServer, client: EditorClient) -> None:
    @_v.param_rules(fields=_v.ListOf(_v.ObjectKeys(("name", "type", "container", "value_type", "default_value"), required=("name", "type"))))
    @mcp.tool()
    def struct_create(
        path: str,
        fields: list[dict[str, Any]],
        save: bool = True,
    ) -> dict[str, Any]:
        """Create a User Defined Struct asset.

        fields is a list of {name, type, default_value}; type uses the same strings as blueprint_add_variable,
        and container is none, array, set, or map (maps require value_type). At least one field is required. The
        asset does not inherit FTableRowBase, but datatable_create still accepts it as a row struct. Friendly
        names are returned as name; internal property names carry a GUID suffix. save=true writes the uasset and
        marks it for add.
        """
        return _unwrap(
            client.call(
                messages.STRUCT_CREATE,
                {"path": path, "fields": fields, "save": save},
            )
        )

    @mcp.tool()
    def struct_get(path: str) -> dict[str, Any]:
        """Get a User Defined Struct: fields, friendly names, internal names, and compile status.

        fields_total and fields_count report the full field count; the bounded field list is
        not paged.
        """
        return _unwrap(client.call(messages.STRUCT_GET, {"path": path}))

    @mcp.tool()
    def struct_add_field(
        path: str,
        name: str,
        type: str,
        container: str = "none",
        value_type: str = "",
        default_value: Any = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a field to a User Defined Struct.

        type and container match struct_create. Maps require value_type.
        Omit default_value to leave the field default empty.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "type": type,
            "container": container,
            "value_type": value_type,
            "save": save,
        }
        if default_value is not None:
            params["default_value"] = default_value
        return _unwrap(client.call(messages.STRUCT_ADD_FIELD, params))

    @mcp.tool()
    def struct_remove_field(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Remove a field from a User Defined Struct.

        name: friendly name, internal name, or field guid.
        The last remaining field cannot be removed.
        """
        return _unwrap(
            client.call(
                messages.STRUCT_REMOVE_FIELD,
                {"path": path, "name": name, "save": save},
            )
        )

    @mcp.tool()
    def struct_set_field(
        path: str,
        name: str,
        new_name: str = "",
        type: str = "",
        container: str = "",
        value_type: str = "",
        default_value: Any = None,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename a User Defined Struct field, change its type, or set its default.

        name: current friendly name, internal name, or field guid.
        Pass type to replace the pin type. container defaults to none when type is set.
        Maps require value_type. Omit default_value to leave the current default unchanged.
        Pass default_value="" to clear it. Changing type clears the previous default.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "new_name": new_name,
            "type": type,
            "container": container,
            "value_type": value_type,
            "save": save,
        }
        if default_value is not None:
            params["default_value"] = default_value
        return _unwrap(client.call(messages.STRUCT_SET_FIELD, params))
