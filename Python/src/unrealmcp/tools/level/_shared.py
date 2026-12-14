"""Shared helpers for level tools; this module registers no tools."""

from __future__ import annotations

from typing import Any, Optional

from unrealmcp.protocol import messages
from unrealmcp.tools._common import error_response, unwrap

LEVEL_ASSET_FIELDS = (
    "package",
    "name",
    "object_path",
    "package_path",
    "class",
    "is_open",
    "is_current",
    "is_dirty",
    "is_loaded",
    "is_streaming",
)
LEVEL_ASSET_DEFAULT_FIELDS = ("package", "name", "is_open", "is_current")


def level_package(level: str) -> str:
    """Return the package path of a /Game level path or object path."""
    raw = level.strip()
    if not raw:
        return ""
    head, _, tail = raw.rpartition("/")
    if "." in tail:
        tail = tail.split(".", 1)[0]
    return f"{head}/{tail}" if head else tail


def current_level_payload(client: Any, timeout: float = 60.0) -> dict[str, Any]:
    """Read the open world without paging its levels or streaming references."""
    return unwrap(
        client.call(
            messages.LEVEL_GET_CURRENT,
            {
                "levels_offset": 0,
                "levels_limit": 0,
                "streaming_offset": 0,
                "streaming_limit": 0,
            },
            timeout=timeout,
        )
    )


def find_loaded_level(
    client: Any, level: str, timeout: float = 60.0
) -> tuple[Optional[dict[str, Any]], dict[str, Any]]:
    """Resolve one loaded level by package path or short name."""
    payload = current_level_payload(client, timeout=timeout)
    wanted = level_package(level)
    for row in payload.get("levels") or []:
        if not isinstance(row, dict):
            continue
        if wanted in (row.get("package"), row.get("name")):
            return row, payload
    return None, payload


def checkout_built_data(
    client: Any, package: str, timeout: float = 180.0
) -> dict[str, Any]:
    """Check out <package>_BuiltData when the companion asset exists."""
    built = f"{package}_BuiltData"
    exists = unwrap(client.call(messages.ASSET_EXISTS, {"path": built}, timeout=timeout))
    if not exists.get("exists"):
        return {"package": built, "exists": False, "checked_out": False}
    checkout = unwrap(
        client.call(
            messages.SOURCECONTROL_CHECKOUT,
            {"path": built, "add_if_new": True},
            timeout=timeout,
        )
    )
    return {
        "package": built,
        "exists": True,
        "checked_out": checkout.get("ok", False),
        "checkout": checkout,
    }


def reject_pie_params(world: str, **params: Any) -> Optional[dict[str, Any]]:
    """Reject editor-only parameters that a pie call must not silently drop."""
    if world != "pie":
        return None
    for name, value in params.items():
        if value is not None:
            return error_response(
                "InvalidRequest",
                f"{name} is editor-only and cannot be combined with world=\"pie\"",
                {"parameter": name, "world": "pie"},
            )
    return None
