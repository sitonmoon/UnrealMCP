"""Read-only probe for PIE pointer interaction.

Prints the play viewport size, the Slate/UMG chain under a point, the world hit there, and the
UMG widgets that contain clickable buttons (with viewport geometry). Uses EditorClient directly
so it does not depend on the MCP tool cache.

The ``unrealmcp`` package is located in this order:
    1. the UNREALMCP_PYTHON_SRC environment variable (the ``Python/src`` directory);
    2. ``Plugins/UnrealMCP/Python/src`` found by walking up from the current directory;
    3. a directory containing ``Python/src/unrealmcp`` found by walking up from this script.

Examples:
    python pie_probe.py
    python pie_probe.py --x 276 --y 480
    python pie_probe.py --world -3519,4259,9250
    python pie_probe.py --buttons Button
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

SRC_ENV = "UNREALMCP_PYTHON_SRC"


def _find_python_src() -> Path:
    override = os.environ.get(SRC_ENV, "").strip()
    if override:
        candidate = Path(override).expanduser().resolve()
        if (candidate / "unrealmcp").is_dir():
            return candidate
        raise RuntimeError(f"{SRC_ENV}={override!r} does not contain an 'unrealmcp' package directory")

    cwd = Path.cwd().resolve()
    for parent in (cwd, *cwd.parents):
        candidate = parent / "Plugins" / "UnrealMCP" / "Python" / "src"
        if (candidate / "unrealmcp").is_dir():
            return candidate

    here = Path(__file__).resolve()
    for parent in here.parents:
        candidate = parent / "Python" / "src"
        if (candidate / "unrealmcp").is_dir():
            return candidate

    raise RuntimeError(
        "Cannot locate the unrealmcp Python package. Set "
        f"{SRC_ENV} to <plugin>/Python/src, run from the project directory, or keep this script "
        "inside the UnrealMCP plugin tree."
    )


try:
    sys.path.insert(0, str(_find_python_src()))
except RuntimeError as exc:
    print(f"error: {exc}", file=sys.stderr)
    raise SystemExit(2)

from unrealmcp.protocol import messages  # noqa: E402
from unrealmcp.transport.editor_client import EditorClient  # noqa: E402


def main() -> int:
    parser = argparse.ArgumentParser(description="Probe PIE pointer targets through UnrealMCP.")
    parser.add_argument("--x", type=float, default=None, help="viewport x (default: center)")
    parser.add_argument("--y", type=float, default=None, help="viewport y (default: center)")
    parser.add_argument("--world", default="", help="project a world point: x,y,z")
    parser.add_argument("--buttons", default="", help="only list widgets whose class contains this")
    parser.add_argument("--max-chain", type=int, default=10)
    args = parser.parse_args()

    client = EditorClient()

    def call(method: str, params: dict | None = None) -> dict:
        response = client.call(method, params or {}, timeout=120.0)
        if not response.get("ok"):
            return {"error": response.get("error")}
        result = response.get("result")
        return result if isinstance(result, dict) else {"result": result}

    status = call(messages.PIE_GET_STATUS)
    if not status.get("active"):
        print("PIE is not active. Start it with pie_start(destination=\"new_window\") first.")
        return 1

    probe = call(messages.PIE_POINTER, {"events": [{"type": "move", "x": 10.0, "y": 10.0}]})
    viewport_w = float(probe.get("viewport_x") or 0.0)
    viewport_h = float(probe.get("viewport_y") or 0.0)
    print(f"viewport: {viewport_w:.0f} x {viewport_h:.0f}")
    if viewport_w <= 0 or viewport_h <= 0:
        print("No play viewport (dedicated server?).")
        return 1

    x = viewport_w / 2.0 if args.x is None else args.x
    y = viewport_h / 2.0 if args.y is None else args.y

    if args.world:
        try:
            wx, wy, wz = (float(part) for part in args.world.split(","))
        except ValueError:
            print("--world expects x,y,z")
            return 2
        projected = call(messages.PIE_PROJECT, {"mode": "world_to_screen", "location": {"x": wx, "y": wy, "z": wz}})
        if "error" in projected:
            print("project failed:", projected["error"])
        else:
            print(
                f"world ({wx:.0f}, {wy:.0f}, {wz:.0f}) -> viewport "
                f"({float(projected.get('x', 0.0)):.0f}, {float(projected.get('y', 0.0)):.0f}) "
                f"projected={projected.get('projected')} on_screen={projected.get('on_screen')}"
            )

    hit = call(messages.PIE_HIT_TEST, {"x": x, "y": y, "max_chain": args.max_chain, "trace_channel": "visibility"})
    print(f"\nhit_test ({x:.0f}, {y:.0f}):")
    if "error" in hit:
        print("  error:", hit["error"])
    else:
        print("  is_game_viewport:", hit.get("is_game_viewport"))
        for row in hit.get("chain") or []:
            print(
                f"  [{row.get('depth', 0)}] {row.get('kind')} {row.get('name')} "
                f"({row.get('class')}) vis={row.get('visibility')} interactive={row.get('interactive')}"
            )
        world = hit.get("world") or {}
        if world.get("blocked"):
            print(
                f"  world hit: {world.get('actor')} ({world.get('actor_class')}) "
                f"component={world.get('component')} distance={world.get('distance')}"
            )
        else:
            print("  world hit: none")

    widgets = call(messages.PIE_LIST_WIDGETS, {"limit": 500, "fields": ["name", "class"]})
    filter_text = args.buttons.lower()
    rows = [
        row
        for row in (widgets.get("widgets") or [])
        if row.get("name") and (not filter_text or filter_text in str(row.get("class", "")).lower())
    ]
    print(f"\nwidgets with buttons ({len(rows)}):")
    for row in rows[:20]:
        geometry = call(messages.PIE_GET_WIDGET, {"name": row["name"], "include_geometry": True})
        rect = geometry.get("geometry") or {}
        print(
            f"  {row['name']} ({row.get('class')}) "
            f"x={rect.get('x')} y={rect.get('y')} w={rect.get('width')} h={rect.get('height')} "
            f"on_screen={rect.get('on_screen')}"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
