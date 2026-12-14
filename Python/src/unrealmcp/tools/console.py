from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def console_exec(
        command: str,
        target: str = "auto",
        pie_instance: Optional[int] = None,
        max_output_chars: int = 64000,
        timeout: float = 120.0,
    ) -> dict[str, Any]:
        """Run one console command the same way as the editor console.

        command: one command, including arguments.
        target: auto, editor, or pie. auto uses the play world when PIE or Simulate is
        running, and the editor world otherwise. editor always uses the editor world.
        pie requires a play world.
        pie_instance: optional world from pie_get_status. Only valid when target is pie.
        Omit it to use the primary play world.
        max_output_chars: cap on returned output (1000-1000000, default 64000).
        output_chars, output_total_chars, and output_truncated report the cut.
        timeout: seconds to wait (default 120).
        output is text written to the exec output device. It is not the full Unreal log.
        The result target is editor or pie; pie_instance is present for a PIE world.
        CommandNotFound means the command was not handled. quit and exit return CommandRejected.
        """
        params: dict[str, Any] = {
            "command": command,
            "target": target,
            "max_output_chars": max_output_chars,
        }
        if pie_instance is not None:
            params["pie_instance"] = pie_instance
        return _unwrap(client.call(messages.CONSOLE_EXEC, params, timeout=timeout))

    @mcp.tool()
    def console_python_exec(
        code: str,
        target: str = "auto",
        pie_instance: Optional[int] = None,
        max_output_chars: int = 64000,
        timeout: float = 120.0,
    ) -> dict[str, Any]:
        """Run Python code inside the Unreal Editor and return its captured output.

        code may contain multiple statements.
        target: auto (default), editor, or pie. auto uses the play world while PIE or Simulate
        runs, matching console_exec. It selects the world context while the script runs; the
        script can still reach every world through the unreal API.
        pie_instance: optional world from pie_get_status. Only valid when target is pie.
        The result target is editor or pie; pie_instance is present for a PIE world.
        succeeded is false when the script raised; result then holds the exception trace.
        log is a list of {type, output} entries (type is info, warning, or error).
        output joins the log lines with newlines. PythonUnavailable means the editor was
        started without Python scripting.
        max_output_chars caps output, log rows, and result together (1000-1000000, default
        64000). output_chars, output_total_chars, output_truncated, log_truncated,
        result_truncated, and result_total_chars report what was cut.
        """
        params: dict[str, Any] = {
            "code": code,
            "target": target,
            "max_output_chars": max_output_chars,
        }
        if pie_instance is not None:
            params["pie_instance"] = pie_instance
        return _unwrap(client.call(messages.CONSOLE_PYTHON_EXEC, params, timeout=timeout))
