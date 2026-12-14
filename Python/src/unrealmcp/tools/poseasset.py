from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def poseasset_get_info(path: str, max_names: int = 200) -> dict[str, Any]:
        """Read a Pose Asset: pose names, tracks, curve counts, and additive state.

        Returns pose_count, curve_count, track_count, additive, base_pose_index, poses
        ([{name}]), and tracks (bone names). max_names bounds each array (1-2000);
        poses_count/tracks_count are the returned counts and truncated says whether anything
        was cut. NotPoseAsset means the asset is not a Pose Asset.
        """
        return _unwrap(
            client.call(
                messages.POSEASSET_GET_INFO,
                {"path": path, "max_names": max_names},
            )
        )
