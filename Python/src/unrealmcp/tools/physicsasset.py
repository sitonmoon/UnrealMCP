from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def physicsasset_get_info(
        path: str,
        max_bodies: int = 200,
        max_constraints: int = 200,
        max_shapes: int = 20,
    ) -> dict[str, Any]:
        """Read a Physics Asset: bodies, collision shapes, and joint constraints.

        skeleton and preview_mesh come from the preview mesh. Each body has name, bone, and
        shapes (type plus radius/length or size_x/y/z), and shape_count. Each constraint has
        name, bone1, and bone2. max_bodies, max_constraints, and max_shapes bound the arrays
        (1-2000 bodies/constraints, 1-200 shapes per body); bodies_count/constraints_count are
        the returned counts and truncated says whether anything was cut. NotPhysicsAsset means
        the asset is not a Physics Asset.
        """
        return _unwrap(
            client.call(
                messages.PHYSICSASSET_GET_INFO,
                {
                    "path": path,
                    "max_bodies": max_bodies,
                    "max_constraints": max_constraints,
                    "max_shapes": max_shapes,
                },
            )
        )
