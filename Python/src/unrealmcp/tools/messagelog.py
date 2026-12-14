from __future__ import annotations

import difflib
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def messagelog_list_logs(offset: int = 0, limit: int = 50) -> dict[str, Any]:
        """List Message Log listings that already exist in the editor.

        This reads the editor Message Log, not the Output Log. It does not create a listing.
        Each log has name, label, shown, page_count, and message_count. message_count is the
        number of unfiltered messages on the newest page. shown is false when the listing is
        hidden from the Message Log window, such as a Blueprint compiler log.
        Names are sorted and paged by offset/limit (default 50, max 500; limit=0 returns all).
        total is the full listing count, count is this page, and truncated reports more rows.
        """
        return _unwrap(
            client.call(
                messages.MESSAGELOG_LIST_LOGS, {"offset": offset, "limit": limit}
            )
        )

    @mcp.tool()
    def messagelog_list(
        log: str,
        page: int = 0,
        severity: str = "",
        text: str = "",
        offset: int = 0,
        limit: int = 100,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """Read one page of an editor Message Log listing.

        log comes from messagelog_list_logs; page 0 is the newest. severity is critical_error, error,
        performance_warning, warning, or info, where warning includes more severe levels. text is a
        case-insensitive substring. offset defaults to 0 and limit to 100 (max 500). Each message has index,
        severity, message, and tokens; message is cut at 8192 characters. LogNotFound means the listing is
        missing and an out-of-range page returns InvalidRequest. The result also has page_count, total,
        matched, offset, limit, count, and truncated. fields projects message rows
        (["*"] is accepted).
        """
        params: dict[str, Any] = {"log": log, "page": page, "offset": offset, "limit": limit}
        if severity:
            params["severity"] = severity
        if text:
            params["text"] = text
        response = client.call(messages.MESSAGELOG_LIST, params)
        if not response.get("ok"):
            error = response.get("error")
            if isinstance(error, dict) and error.get("code") == "LogNotFound":
                details = dict(error.get("details") or {})
                if "candidates" not in details:
                    listing = client.call(messages.MESSAGELOG_LIST_LOGS)
                    logs = (listing.get("result") or {}).get("logs") or []
                    names = [row.get("name", "") for row in logs if isinstance(row, dict)]
                    details.setdefault("kind", "log")
                    details.setdefault("requested", log)
                    details["candidates"] = difflib.get_close_matches(
                        log, names, n=5, cutoff=0.4
                    )
                    error["details"] = details
            return response
        result = response.get("result")
        if isinstance(result, dict):
            result.setdefault("ok", True)
            field_error = _apply_row_fields(
                result, "messages", fields, ("index", "severity", "message", "tokens")
            )
            return field_error if field_error is not None else result
        return {"ok": True}
