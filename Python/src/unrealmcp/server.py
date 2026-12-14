from __future__ import annotations

import inspect
import os
from typing import Any

from mcp.server.caching import CacheHint
from mcp.server.mcpserver import MCPServer
from mcp_types import ToolAnnotations

from unrealmcp import exec_log
from unrealmcp.strict_params import install_strict_parameters
from unrealmcp.tools import (
    anim,
    animblueprint,
    asset,
    audio,
    behaviortree,
    blackboard,
    blueprint,
    console,
    curve,
    curvetable,
    dataasset,
    datatable,
    editor,
    fbx,
    gas,
    input,
    level,
    logs,
    material,
    messagelog,
    mpc,
    niagara,
    particle,
    perf,
    physicsasset,
    pie,
    poseasset,
    project,
    sequencer,
    skeletalmesh,
    sourcecontrol,
    staticmesh,
    stats,
    stringtable,
    struct,
    texture,
    userenum,
    vectorfield,
    widget,
)
from unrealmcp.transport.editor_client import EditorClient

_TOOLSET_ENV = "UNREALMCP_TOOLSET"

# (namespace, module, needs_editor_client); the namespace is the UNREALMCP_TOOLSET token.
_REGISTRARS = [
    ("asset", asset, True),
    ("audio", audio, True),
    ("behaviortree", behaviortree, True),
    ("blackboard", blackboard, True),
    ("fbx", fbx, True),
    ("editor", editor, True),
    ("logs", logs, False),
    ("project", project, False),
    ("stats", stats, False),
    ("datatable", datatable, True),
    ("stringtable", stringtable, True),
    ("dataasset", dataasset, True),
    ("blueprint", blueprint, True),
    ("input", input, True),
    ("sourcecontrol", sourcecontrol, True),
    ("struct", struct, True),
    ("enum", userenum, True),
    ("gas", gas, True),
    ("level", level, True),
    ("pie", pie, True),
    ("physicsasset", physicsasset, True),
    ("poseasset", poseasset, True),
    ("perf", perf, True),
    ("console", console, True),
    ("messagelog", messagelog, True),
    ("widget", widget, True),
    ("anim", anim, True),
    ("animblueprint", animblueprint, True),
    ("material", material, True),
    ("mpc", mpc, True),
    ("niagara", niagara, True),
    ("particle", particle, True),
    ("vectorfield", vectorfield, True),
    ("staticmesh", staticmesh, True),
    ("skeletalmesh", skeletalmesh, True),
    ("texture", texture, True),
    ("curve", curve, True),
    ("curvetable", curvetable, True),
    ("sequencer", sequencer, True),
]


# Named namespace bundles for UNREALMCP_TOOLSET. A token without "@" still selects a
# single namespace; "@name" expands to the preset below and can be combined with others.
TOOLSET_PRESETS: dict[str, tuple[str, ...]] = {
    "core": ("asset", "editor", "logs", "project", "stats", "console"),
    "content": (
        "asset", "fbx", "audio", "texture", "staticmesh", "skeletalmesh",
        "material", "mpc", "niagara", "particle", "vectorfield", "editor", "logs", "stats",
    ),
    "level": ("level", "pie", "asset", "editor", "logs", "stats", "console"),
    "perf": ("perf", "level", "pie", "console", "editor", "logs", "stats"),
    "anim": (
        "anim", "animblueprint", "skeletalmesh", "blueprint", "asset", "level",
        "editor", "logs", "stats",
    ),
    "ui": ("widget", "blueprint", "asset", "level", "pie", "editor", "logs", "stats"),
}

_INSTRUCTIONS = (
    "Unreal Editor 4.27 automation. Start with asset_search for discovery, "
    "level_* for the open world, and the type-specific namespace for deeper reads. "
    "Prefer the *_many batch tools; check *_get_info before writing. "
    "The editor must be running first. Set UNREALMCP_TOOLSET to narrow the tool list "
    "(@core, @level, @ui, @anim, @content, @perf)."
)

# Read-only annotation classification. A tool that contains any write verb is never marked
# read-only, even when its name also contains a read verb (for example perf_trace_start).
_READ_VERBS = {
    "get", "list", "search", "find", "read", "describe", "compare", "scan",
    "inspect", "exists", "eval", "sample", "locate", "validate", "trace",
    "tail", "summary", "status", "ping", "wait",
}
_WRITE_VERBS = {
    "set", "add", "remove", "delete", "create", "spawn", "move", "rename",
    "import", "reimport", "apply", "save", "open", "close", "play", "stop",
    "build", "compile", "generate", "reset", "clear", "assign", "update",
    "duplicate", "copy", "split", "recombine", "connect", "disconnect",
    "break", "wrap", "replace", "restore", "prune", "quit", "start", "sync",
    "submit", "revert", "checkout", "run", "exec", "call", "send", "focus",
    "select", "snap", "align", "group", "ungroup", "attach", "detach",
    "merge", "repoint", "record", "capture", "toggle", "enable", "disable",
    "register", "unregister", "begin", "end", "pause", "resume", "seek",
    "drag", "click", "gesture", "pointer", "hit", "project", "pan", "undo",
    "redo", "rebuild", "reload", "resave", "fixup", "patch", "paste", "swap",
    "blend",
}


def _read_toolset() -> set[str] | None:
    """Return the enabled namespace set, or None when every namespace is enabled.

    Tokens are namespace names; "@name" expands a preset. Unknown names (including unknown
    presets) are kept so create_server can report them in its unknown list.
    """
    raw = os.environ.get(_TOOLSET_ENV, "").strip().lower()
    if not raw or raw == "all":
        return None
    selected: set[str] = set()
    for part in (token.strip() for token in raw.split(",")):
        if not part:
            continue
        if part == "all":
            return None
        if part.startswith("@"):
            namespaces = TOOLSET_PRESETS.get(part[1:])
            if namespaces is None:
                selected.add(part)
            else:
                selected.update(namespaces)
            continue
        selected.add(part)
    return selected


def _strip_schema_titles(node: Any, name_keyed: bool = False) -> None:
    """Drop JSON-Schema ``title`` annotations, which duplicate the parameter name.

    ``properties``/``patternProperties``/``definitions`` are keyed by parameter name,
    so a parameter literally named ``title`` must survive at that level.
    """
    if isinstance(node, dict):
        if not name_keyed:
            node.pop("title", None)
        for key, value in node.items():
            _strip_schema_titles(value, key in ("properties", "patternProperties", "definitions", "$defs"))
    elif isinstance(node, list):
        for value in node:
            _strip_schema_titles(value)


def _is_read_only(tool: Any) -> bool:
    """Return True only for tools that cannot write and do not default to save/compile."""
    tokens = set(tool.name.split("_"))
    if not tokens & _READ_VERBS or tokens & _WRITE_VERBS:
        return False
    try:
        parameters = inspect.signature(tool.fn).parameters
    except (TypeError, ValueError):
        return False
    return not any(
        key in parameters and parameters[key].default is True
        for key in ("save", "compile", "rebuild")
    )


def _compact_tool_payloads(mcp: MCPServer) -> None:
    """Shrink tools/list and annotate read-only tools.

    ``title`` and ``output_schema`` are generated from the signature, so dropping them
    removes repeated text from every tools/list response without changing parameter names,
    types, defaults, or the structured content a tool returns.
    """
    for tool in mcp._tool_manager._tools.values():
        schema = getattr(tool, "parameters", None)
        if isinstance(schema, dict):
            _strip_schema_titles(schema)
        tool.output_schema = None
        if _is_read_only(tool):
            tool.annotations = ToolAnnotations(read_only_hint=True, idempotent_hint=True)


def create_server() -> MCPServer:
    client = EditorClient()
    mcp = MCPServer(
        "unrealmcp",
        instructions=_INSTRUCTIONS,
        # The tool surface is fixed for the lifetime of this server process.
        cache_hints={"tools/list": CacheHint(ttl_ms=600_000)},
    )
    mcp._unrealmcp_client = client  # lets tests record protocol calls made by tools
    toolset = _read_toolset()
    if toolset is not None:
        known = {name for name, _, _ in _REGISTRARS}
        exec_log.log_info(
            f"Toolset enabled={sorted(toolset)} unknown={sorted(toolset - known)}"
        )
    for name, module, needs_client in _REGISTRARS:
        if toolset is not None and name not in toolset:
            continue
        if needs_client:
            module.register(mcp, client)
        else:
            module.register(mcp)
    _compact_tool_payloads(mcp)
    install_strict_parameters(mcp)
    return mcp


def main() -> None:
    exec_log.log_info(f"Server start pid={os.getpid()}")
    create_server().run()


if __name__ == "__main__":
    main()
