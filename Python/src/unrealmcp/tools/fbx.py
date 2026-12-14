from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.tools._common import unwrap as _unwrap
from unrealmcp.transport.editor_client import EditorClient


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def fbx_import(
        file: str,
        path: str,
        kind: str = "static_mesh",
        skeleton: str = "",
        animations: bool = False,
        animation_name: str = "",
        combine_meshes: bool = False,
        generate_lightmap_uvs: bool = True,
        import_materials: bool = True,
        import_textures: bool = True,
        lods: int = 0,
        auto_collision: bool = False,
        replace: bool = False,
        save: bool = True,
        timeout: float = 300.0,
    ) -> dict[str, Any]:
        """Import one .fbx as a StaticMesh, SkeletalMesh, or AnimSequence.

        kind: static_mesh, skeletal_mesh, or animation.
        path: destination asset path. For animation, path is the sequence name;
        additional takes are written as <path>_<AnimStack> in the same folder.
        skeleton: Skeleton asset path. Required for animation; optional for skeletal_mesh.
        animations: skeletal_mesh only; also import animation takes.
        animation_name: animation only; overrides the sequence base name.
        combine_meshes, generate_lightmap_uvs, auto_collision, lods: static mesh options.
        import_materials/import_textures: import embedded materials and textures.
        replace: default false; an existing target returns AssetExists unless true.
        save: true saves imported assets (including skeleton/animations) and marks new files for add.
        Returns imported object paths, primary, class, created/replaced counts, and source_file.
        Errors: UnsupportedFile, SkeletonRequired, NotSkeleton, AssetExists, WrongClass, ImportFailed.
        """
        params: dict[str, Any] = {
            "file": file,
            "path": path,
            "kind": kind,
            "animations": animations,
            "combine_meshes": combine_meshes,
            "generate_lightmap_uvs": generate_lightmap_uvs,
            "import_materials": import_materials,
            "import_textures": import_textures,
            "lods": lods,
            "auto_collision": auto_collision,
            "replace": replace,
            "save": save,
        }
        if skeleton:
            params["skeleton"] = skeleton
        if animation_name:
            params["animation_name"] = animation_name
        return _unwrap(client.call(messages.FBX_IMPORT, params, timeout=timeout))
