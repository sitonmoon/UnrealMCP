"""Level tools: actors, levels and streaming, editor viewport/selection, world building."""

from __future__ import annotations

from mcp.server.mcpserver import MCPServer

from unrealmcp.transport.editor_client import EditorClient

from unrealmcp.tools.level import actors, editor, levels, world


def register(mcp: MCPServer, client: EditorClient) -> None:
    actors.register(mcp, client)
    editor.register(mcp, client)
    levels.register(mcp, client)
    world.register(mcp, client)
