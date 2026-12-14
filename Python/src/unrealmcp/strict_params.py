from __future__ import annotations

import difflib
import json
import os
import types
import typing
from typing import Any

from mcp.server.mcpserver import MCPServer
from mcp_types import CallToolResult, TextContent

from unrealmcp.tools._validation import check_rules

# Old or generic names mapped to the canonical parameter. A tool only offers candidates
# that it actually accepts, so "asset" points at a different name in each namespace.
_PARAM_ALIASES: dict[str, tuple[str, ...]] = {
    "class": ("class_name",),
    "asset_class": ("class_name",),
    "asset_path": ("path",),
    "file_path": ("file",),
    "max_results": ("limit",),
    "actor": ("name",),
    "actor_name": ("name",),
    "names": ("actors",),
    "property_name": ("property",),
    "max_matches": ("limit",),
    "max_count": ("limit",),
    "asset": ("template_asset", "expression_asset", "input_asset", "spawnable_asset"),
    "offset": ("copy_offset", "pivot_offset"),
    "enabled": ("collision_enabled",),
}

_DISABLED_VALUES = {"0", "false", "off", "no"}


def _enabled() -> bool:
    return os.environ.get("UNREALMCP_STRICT_PARAMS", "1").strip().lower() not in _DISABLED_VALUES


def _allowed_names(tool: Any) -> list[str]:
    properties = tool.parameters.get("properties") if isinstance(tool.parameters, dict) else None
    if isinstance(properties, dict) and properties:
        return list(properties)
    fields = getattr(getattr(tool, "fn_metadata", None), "arg_model", None)
    if fields is None:
        return []
    return [field.alias or name for name, field in fields.model_fields.items()]


def _suggestions(key: str, allowed: list[str]) -> list[str]:
    matches: list[str] = []
    for alias in _PARAM_ALIASES.get(key, ()):
        if alias in allowed and alias not in matches:
            matches.append(alias)
    for match in difflib.get_close_matches(key, allowed, n=3, cutoff=0.6):
        if match not in matches:
            matches.append(match)
    return matches[:3]


def _is_name_list(annotation: Any) -> bool:
    if annotation is None:
        return False
    if typing.get_origin(annotation) is list:
        args = typing.get_args(annotation)
        return len(args) == 1 and args[0] is str
    if typing.get_origin(annotation) in (typing.Union, types.UnionType):
        args = [item for item in typing.get_args(annotation) if item is not type(None)]
        return len(args) == 1 and _is_name_list(args[0])
    return False


def _projection_params(tool: Any) -> set[str] | None:
    """Return parameters that take a field-name list, or None when the signature is unknown."""
    arg_model = getattr(getattr(tool, "fn_metadata", None), "arg_model", None)
    if arg_model is None:
        return None
    params: set[str] = set()
    for name, field in arg_model.model_fields.items():
        key = field.alias or name
        if key != "fields" and not key.endswith("fields"):
            continue
        annotation = getattr(field, "annotation", None)
        if annotation is None:
            return None
        if _is_name_list(annotation):
            params.add(key)
    return params


def _field_selection_error(
    arguments: dict[str, Any], projection: set[str] | None = None
) -> dict[str, Any] | None:
    for key, fields in arguments.items():
        if projection is not None:
            if key not in projection:
                continue
        elif key != "fields" and not key.endswith("fields"):
            continue
        if fields is None:
            return {
                "ok": False,
                "error": {
                    "code": "InvalidRequest",
                    "message": f"{key} must not be null",
                    "details": {"parameter": key},
                },
            }
        if not isinstance(fields, list):
            continue
        if not fields or any(not isinstance(item, str) or not item for item in fields):
            return {
                "ok": False,
                "error": {
                    "code": "InvalidRequest",
                    "message": f"{key} must be a non-empty list of names; omit it for the default projection",
                    "details": {"parameter": key, "hint": 'pass ["*"] for every field'},
                },
            }
    return None


def check_arguments(tool: Any, arguments: dict[str, Any]) -> dict[str, Any] | None:
    allowed = _allowed_names(tool)
    allowed_set = set(allowed)
    unknown = [key for key in arguments if key not in allowed_set]
    if not unknown:
        field_error = _field_selection_error(arguments, _projection_params(tool))
        if field_error is not None:
            return field_error
        defaults: dict[str, Any] = {}
        arg_model = getattr(getattr(tool, "fn_metadata", None), "arg_model", None)
        if arg_model is not None:
            for name, field in arg_model.model_fields.items():
                defaults[field.alias or name] = getattr(field, "default", None)
        return check_rules(tool.name, arguments, defaults)

    suggested = {key: _suggestions(key, allowed) for key in unknown}
    first = unknown[0]
    if suggested[first]:
        message = f"{tool.name} does not accept '{first}'. Did you mean '{suggested[first][0]}'?"
    else:
        message = f"{tool.name} does not accept '{first}'."
    return {
        "ok": False,
        "error": {
            "code": "UnknownParameter",
            "message": message,
            "details": {
                "tool": tool.name,
                "unknown": unknown,
                "suggestions": suggested,
                "allowed": allowed,
            },
        },
    }


def install_strict_parameters(mcp: MCPServer) -> None:
    """Reject unknown tool arguments before the SDK silently drops them.

    The SDK validates arguments with a pydantic model whose default extra policy is
    ignore, so a misspelled parameter disappears before the tool body runs. The check
    lives here rather than in additionalProperties=false because some clients then
    reject the call themselves with a generic message and never see the suggestion.
    """
    if not _enabled():
        return

    manager = mcp._tool_manager
    original = manager.call_tool

    async def guarded(
        name: str,
        arguments: dict[str, Any],
        context: Any,
        convert_result: bool = False,
    ) -> Any:
        tool = manager.get_tool(name)
        if tool is not None:
            envelope = check_arguments(tool, arguments or {})
            if envelope is not None:
                if not convert_result:
                    return envelope
                return CallToolResult(
                    content=[TextContent(type="text", text=json.dumps(envelope, ensure_ascii=False))],
                    structured_content=envelope,
                    is_error=True,
                )
        return await original(name, arguments, context, convert_result=convert_result)

    manager.call_tool = guarded
