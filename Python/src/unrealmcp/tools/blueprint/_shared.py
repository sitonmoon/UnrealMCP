"""Helpers shared by the blueprint tool modules."""

from __future__ import annotations

def _params(path: str, compile: bool, save: bool, **fields: Any) -> dict[str, Any]:
    params: dict[str, Any] = {"path": path, "compile": compile, "save": save}
    for key, value in fields.items():
        if value is not None:
            params[key] = value
    return params
