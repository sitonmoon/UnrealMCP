"""Blueprint tools: asset lifecycle, members, graph authoring, and node search."""

from __future__ import annotations

from mcp.server.mcpserver import MCPServer

from unrealmcp.transport.editor_client import EditorClient

from unrealmcp.tools.blueprint import asset, graph, members, search


def register(mcp: MCPServer, client: EditorClient) -> None:
    asset.register(mcp, client)
    graph.register(mcp, client)
    members.register(mcp, client)
    search.register(mcp, client)
