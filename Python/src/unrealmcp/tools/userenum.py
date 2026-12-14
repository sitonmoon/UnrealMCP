from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def enum_create(
        path: str,
        values: list[str],
        bitflags: bool = False,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create a User Defined Enum asset.

        path: /Game/Enums/EExample
        values: display names, in order. Stored values are 0, 1, 2, ...
        bitflags: sets the Bitflags metadata only. Numeric values stay sequential.
        Internal names stay NewEnumeratorN. Use display_name from enum_get to refer to entries.
        The enum path can be used as a blueprint_add_variable or struct field type.
        save: when true (default), write the uasset and then mark it for add. false leaves it dirty in memory.
        """
        return _unwrap(
            client.call(
                messages.ENUM_CREATE,
                {"path": path, "values": values, "bitflags": bitflags, "save": save},
            )
        )

    @mcp.tool()
    def enum_get(path: str) -> dict[str, Any]:
        """Get a User Defined Enum: display names, internal names, values, and bitflags.

        values_total and values_count report the full enumerator count; the bounded value list
        is not paged.
        """
        return _unwrap(client.call(messages.ENUM_GET, {"path": path}))

    @mcp.tool()
    def enum_add_value(path: str, name: str, save: bool = True) -> dict[str, Any]:
        """Append an enumerator to a User Defined Enum. name is the display name."""
        return _unwrap(
            client.call(
                messages.ENUM_ADD_VALUE,
                {"path": path, "name": name, "save": save},
            )
        )

    @mcp.tool()
    def enum_remove_value(
        path: str,
        name: str = "",
        index: int = -1,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove an enumerator from a User Defined Enum.

        Match name to display_name, the NewEnumerator short name, or full_name.
        Or pass index from enum_get. index is used when it is >= 0.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        if index >= 0:
            params["index"] = index
        else:
            params["name"] = name
        return _unwrap(client.call(messages.ENUM_REMOVE_VALUE, params))

    @mcp.tool()
    def enum_rename_value(
        path: str,
        new_name: str,
        name: str = "",
        index: int = -1,
        save: bool = True,
    ) -> dict[str, Any]:
        """Change an enumerator's display name.

        Match the existing entry by name or by index (>= 0). new_name is the display name.
        """
        params: dict[str, Any] = {"path": path, "new_name": new_name, "save": save}
        if index >= 0:
            params["index"] = index
        else:
            params["name"] = name
        return _unwrap(client.call(messages.ENUM_RENAME_VALUE, params))

    @mcp.tool()
    def enum_set_bitflags(path: str, enabled: bool = True, save: bool = True) -> dict[str, Any]:
        """Set or clear Bitflags metadata on a User Defined Enum. Values stay 0, 1, 2, ..."""
        return _unwrap(
            client.call(
                messages.ENUM_SET_BITFLAGS,
                {"path": path, "enabled": enabled, "save": save},
            )
        )
