"""Opt-in behavioral coverage recording for the smoke suites.

The smoke scripts call this module to record which Python tools and protocol methods
really executed. ``coverage_report.py --behavior`` reads the manifests so behavioral
coverage is measured from actual calls instead of name references.
"""

from __future__ import annotations

import functools
import json
import os
import time
from pathlib import Path
from typing import Any

from unrealmcp.paths import saved_dir

_DEFAULT_DIR = saved_dir() / "UnrealMCP" / "behavior"

_tools: set[str] = set()
_protocol: set[str] = set()
_outcomes: dict[str, str] = {}
_skipped: dict[str, str] = {}


def directory() -> Path:
    return Path(os.environ.get("UNREALMCP_BEHAVIOR_DIR", _DEFAULT_DIR))


def reset() -> None:
    _tools.clear()
    _protocol.clear()
    _outcomes.clear()
    _skipped.clear()


def skip(tool: str, reason: str) -> None:
    """Record a tool that cannot be exercised automatically, with the reason."""
    _skipped[tool] = reason


def _code(result: Any) -> str:
    if not isinstance(result, dict):
        return "ok"
    error = result.get("error")
    if isinstance(error, dict):
        return str(error.get("code") or "error")
    return "ok"


def track_server(mcp: Any) -> None:
    """Wrap every registered tool so direct ``tool.fn(...)`` calls are recorded."""
    manager = getattr(mcp, "_tool_manager", None)
    if manager is not None:
        for tool in manager.list_tools():
            original = tool.fn
            if getattr(original, "_unrealmcp_behavior", False):
                continue
            name = tool.name

            @functools.wraps(original)
            def wrapper(*args, __name=name, __original=original, **kwargs):
                _tools.add(__name)
                result = __original(*args, **kwargs)
                _outcomes[__name] = _code(result)
                return result

            wrapper._unrealmcp_behavior = True
            tool.fn = wrapper
    client = getattr(mcp, "_unrealmcp_client", None)
    if client is not None:
        track_client(client)


def track_client(client: Any) -> None:
    """Wrap ``EditorClient.call`` so protocol methods are recorded."""
    original = client.call
    if getattr(original, "_unrealmcp_behavior", False):
        return

    @functools.wraps(original)
    def wrapper(method, params=None, timeout=None):
        _protocol.add(method)
        return original(method, params, timeout=timeout)

    wrapper._unrealmcp_behavior = True
    client.call = wrapper


def install(server_module: Any, client: Any = None) -> None:
    """Track every server the script creates, plus one protocol client."""
    original = getattr(server_module, "create_server", None)
    if original is not None and not getattr(original, "_unrealmcp_behavior", False):

        @functools.wraps(original)
        def create(*args, **kwargs):
            mcp = original(*args, **kwargs)
            track_server(mcp)
            return mcp

        create._unrealmcp_behavior = True
        server_module.create_server = create
    if client is not None:
        track_client(client)


def merge_manifest(path: Path) -> None:
    """Union an existing manifest into the in-memory sets before writing."""
    if not path.is_file():
        return
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return
    if not isinstance(data, dict):
        return
    _tools.update(str(value) for value in data.get("tools") or [])
    _protocol.update(str(value) for value in data.get("protocol") or [])
    for name, code in (data.get("outcomes") or {}).items():
        _outcomes.setdefault(str(name), str(code))
    for name, reason in (data.get("skipped") or {}).items():
        _skipped.setdefault(str(name), str(reason))


def write(script: str, path: Path | None = None) -> Path:
    target = path or directory() / f"{script}.json"
    merge_manifest(target)
    target.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "script": script,
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "tools": sorted(_tools),
        "protocol": sorted(_protocol),
        "outcomes": dict(sorted(_outcomes.items())),
        "skipped": dict(sorted(_skipped.items())),
    }
    target.write_text(json.dumps(payload, indent=2, sort_keys=True), encoding="utf-8")
    return target
