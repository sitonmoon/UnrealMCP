"""Profiling tools: captures, memory reports, and generated reports."""

from __future__ import annotations

from mcp.server.mcpserver import MCPServer

from unrealmcp.transport.editor_client import EditorClient

from unrealmcp.tools.perf import capture, memory, misc, report


def register(mcp: MCPServer, client: EditorClient) -> None:
    capture.register(mcp, client)
    memory.register(mcp, client)
    misc.register(mcp, client)
    report.register(mcp, client)
