from __future__ import annotations

import base64
import os
import re
from datetime import datetime
from pathlib import Path
from typing import Any

from unrealmcp.paths import saved_dir

_DEFAULT_CAPTURE_ROOT = saved_dir() / "UnrealMCP" / "capture"
_CAPTURE_ROOT = Path(os.environ.get("UNREALMCP_CAPTURE_DIR") or _DEFAULT_CAPTURE_ROOT)
_SEQUENCE = 0
_STEM = re.compile(r"[^A-Za-z0-9_-]+")


def file_stem(source: str, fallback: str) -> str:
    name = source.replace("\\", "/").rstrip("/").split("/")[-1]
    name = name.split(".", 1)[0]
    safe = _STEM.sub("_", name).strip("_")
    return safe or fallback


def save_capture(response: dict[str, Any], stem: str) -> dict[str, Any]:
    """Write a capture PNG and drop png_base64 from the tool result."""
    if not response.get("ok"):
        return response
    result = response.get("result")
    if not isinstance(result, dict):
        return {
            "ok": False,
            "error": {"code": "CaptureFailed", "message": "Capture returned no image"},
        }
    encoded = result.pop("png_base64", None)
    if not isinstance(encoded, str) or encoded == "":
        return {
            "ok": False,
            "error": {"code": "CaptureFailed", "message": "Capture returned no image"},
        }
    try:
        data = base64.b64decode(encoded, validate=True)
    except (ValueError, TypeError):
        return {
            "ok": False,
            "error": {"code": "CaptureFailed", "message": "Capture image was not valid base64"},
        }
    if not data:
        return {
            "ok": False,
            "error": {"code": "CaptureFailed", "message": "Capture image was empty"},
        }

    global _SEQUENCE
    _SEQUENCE += 1
    safe_stem = file_stem(stem, "capture")
    now = datetime.now()
    stamp = now.strftime("%H%M%S")
    day_dir = _CAPTURE_ROOT / now.strftime("%Y%m%d")
    day_dir.mkdir(parents=True, exist_ok=True)
    path = day_dir / f"{safe_stem}-{stamp}-{_SEQUENCE:03d}.png"
    path.write_bytes(data)
    result["path"] = str(path)
    return result
