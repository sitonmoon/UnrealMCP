from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.tools._common import unwrap as _unwrap
from unrealmcp.transport.editor_client import EditorClient


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def particle_get_info(
        path: str, max_emitters: int = 200, max_modules: int = 50
    ) -> dict[str, Any]:
        """Get a Cascade Particle System: emitters, LOD levels, modules, and renderer types.

        path must be exact. Returns name, path, emitter_count, lod_count, lod_distances,
        warmup_time, update_time_fps, and emitters. Each emitter row has index, name, class,
        collapsed, lod_levels, and for the first LOD level: enabled, type_data (renderer module
        class such as ParticleModuleTypeDataSprite), duration, loops (0 = infinite), delay,
        material, and modules (module class names; modules_total/modules_truncated describe the
        full list). max_emitters bounds the emitter rows (default 200) and max_modules bounds
        each module list (default 50). emitters_truncated is true when the system has more.
        NotParticleSystem means the asset is not a Cascade system; use niagara_get_info for
        Niagara systems.
        """
        return _unwrap(
            client.call(
                messages.PARTICLE_GET_INFO,
                {"path": path, "max_emitters": max_emitters, "max_modules": max_modules},
            )
        )
