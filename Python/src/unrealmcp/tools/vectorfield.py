from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def vectorfield_get_info(path: str) -> dict[str, Any]:
        """Read a Vector Field asset.

        Static fields report type=static with size_x, size_y, size_z, sample_count,
        allow_cpu_access, source_file, and source_files. Animated fields report type=animated
        with texture, construction_op, volume_size_x/y/z, sub_images_x/y, frame_count,
        frames_per_second, loop, and the noise field settings. Both report class, intensity,
        bounds {min,max}, and package_file_size in bytes (-1 when the file is missing).
        AssetNotFound means the path does not resolve; NotVectorField means another asset class.
        """
        return _unwrap(client.call(messages.VECTORFIELD_GET_INFO, {"path": path}))
