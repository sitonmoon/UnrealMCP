from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def dataasset_get_info(path: str) -> dict[str, Any]:
        """Get identity for a Data Asset or Primary Data Asset.

        path: /Game/Folder/Asset or /Game/Folder/Asset.Asset
        is_primary is true when the asset is a UPrimaryDataAsset.
        primary_asset_type and primary_asset_name come from GetPrimaryAssetId() when is_primary is true, and are empty otherwise.
        NotDataAsset means the asset is not a Data Asset. AssetNotFound means the path is missing.
        Values are read and written with asset_get_properties and asset_set_properties.
        """
        return _unwrap(client.call(messages.DATAASSET_GET_INFO, {"path": path}))

    @mcp.tool()
    def dataasset_get_schema(path: str, offset: int = 0, limit: int = 50) -> dict[str, Any]:
        """List editable properties on a Data Asset or Primary Data Asset.

        Each field has name, authored_name, json_name, cpp_type, property_class, and container flags.
        Transient, deprecated, and non-edit properties are omitted. NativeClass and AssetBundleData are omitted.
        Field names accepted by asset_set_properties are name, authored_name, or json_name.
        Fields are sorted by name and paged by offset/limit (default 50, max 2000; limit=0 returns
        all). fields_total, offset, limit, count, and truncated describe the page.
        """
        return _unwrap(
            client.call(
                messages.DATAASSET_GET_SCHEMA,
                {"path": path, "offset": offset, "limit": limit},
            )
        )
