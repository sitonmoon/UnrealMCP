"""Audit unused /Game assets under one folder through UnrealMCP (read-only).

For every asset in the folder this queries the Asset Registry referencers, then classifies
the asset as used / developer-reference-only / developer-chain-only / unused with a
folder-internal usage closure. Directory PrimaryAssetLabel soft references are ignored.

The Asset Registry does not see references stored in non-asset sources (Config, scripts,
spreadsheets, code). Treat "unused" as a candidate list and check those sources separately,
for example with the project_scan_references tool.
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import re
import sys
import time
from collections import Counter, defaultdict
from pathlib import Path


def _has_unrealmcp(src: Path) -> bool:
    return (src / "unrealmcp").is_dir()


def _find_python_src() -> Path:
    """UNREALMCP_PYTHON_SRC, then Plugins/UnrealMCP/Python/src above the cwd, then above this script."""
    override = os.environ.get("UNREALMCP_PYTHON_SRC", "").strip()
    if override:
        candidate = Path(override).expanduser().resolve()
        if _has_unrealmcp(candidate):
            return candidate
        raise SystemExit(f"UNREALMCP_PYTHON_SRC={override!r} does not contain an 'unrealmcp' package")
    for parent in [Path.cwd().resolve(), *Path.cwd().resolve().parents]:
        candidate = parent / "Plugins" / "UnrealMCP" / "Python" / "src"
        if _has_unrealmcp(candidate):
            return candidate
    for parent in Path(__file__).resolve().parents:
        candidate = parent / "Python" / "src"
        if _has_unrealmcp(candidate):
            return candidate
    raise SystemExit(
        "Cannot locate the UnrealMCP Python sources. Set UNREALMCP_PYTHON_SRC to <plugin>/Python/src, "
        "or run from inside the Unreal project (expects Plugins/UnrealMCP/Python/src)."
    )


def _find_project_dir() -> Path | None:
    """UNREALMCP_PROJECT_DIR, then the nearest directory with a .uproject above the cwd or this script."""
    override = os.environ.get("UNREALMCP_PROJECT_DIR", "").strip()
    if override:
        return Path(override).expanduser().resolve()
    for start in (Path.cwd().resolve(), Path(__file__).resolve()):
        for parent in [start, *start.parents]:
            try:
                if any(parent.glob("*.uproject")):
                    return parent
            except OSError:
                continue
    return None


sys.path.insert(0, str(_find_python_src()))

from unrealmcp.transport.editor_client import EditorClient  # noqa: E402

PROJECT_DIR = _find_project_dir()
DEVELOPER_PREFIX = "/Game/Developers/"


def call(client: EditorClient, method: str, params: dict, timeout: float = 180.0) -> dict:
    response = client.call(method, params, timeout=timeout)
    if not response.get("ok"):
        error = response.get("error") or {}
        raise RuntimeError(f"{method} failed: {error.get('code')} {error.get('message')}")
    result = response.get("result")
    return result if isinstance(result, dict) else {"result": result}


def slugify(path: str) -> str:
    return re.sub(r"[^A-Za-z0-9_]+", "_", path).strip("_")


def search_assets(client: EditorClient, folder: str) -> list[dict]:
    rows: list[dict] = []
    offset = 0
    while True:
        page = call(
            client,
            "asset.search",
            {
                "path": folder,
                "class": "",
                "name": "",
                "query": "",
                "recursive": True,
                "offset": offset,
                "limit": 500,
                "fields": ["*"],
                "max_seconds": 30,
            },
            timeout=300,
        )
        batch = page.get("assets") or []
        rows.extend(batch)
        offset += len(batch)
        if not batch or offset >= int(page.get("total") or 0):
            break
    return rows


def referencers(client: EditorClient, package: str) -> dict:
    rows: list[dict] = []
    summary: dict = {}
    offset = 0
    while True:
        report = call(
            client,
            "asset.get_reference_report",
            {
                "path": package,
                "direction": "referencers",
                "max_depth": 1,
                "ignore_labels": False,
                "limit": 500,
                "offset": offset,
                "blocking_offset": 0,
                "blocking_limit": 1,
                "fields": ["*"],
                "max_seconds": 10,
                "max_nodes": 20000,
            },
        )
        summary = report.get("summary") or summary
        page = report.get("referencers") or []
        rows.extend(page)
        offset += len(page)
        total = int((summary or {}).get("total") or 0)
        if not page or offset >= total:
            break
    return {"rows": rows, "summary": summary}


def is_label_ref(row: dict) -> bool:
    return row.get("class") == "PrimaryAssetLabel" or row.get("classification") == "label_only"


def close_usage(seeds: set[str], entries: dict[str, dict]) -> set[str]:
    used = set(seeds)
    changed = True
    while changed:
        changed = False
        for package, entry in entries.items():
            if package in used:
                continue
            if any((row.get("package_name") or "") in used for row in entry.get("rows") or []):
                used.add(package)
                changed = True
    return used


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--path", required=True, help="content folder such as /Game/Assets/UI")
    parser.add_argument(
        "--out",
        default=None,
        help="output directory (default: <project>/Saved/AssetAudit; required when no .uproject is found)",
    )
    parser.add_argument("--refresh", action="store_true", help="ignore the reference cache")
    parser.add_argument("--timeout", type=float, default=180.0)
    args = parser.parse_args()

    if args.out:
        out_dir = Path(args.out)
    elif PROJECT_DIR is not None:
        out_dir = PROJECT_DIR / "Saved" / "AssetAudit"
    else:
        parser.error("no .uproject found; pass --out explicitly or set UNREALMCP_PROJECT_DIR")

    folder = args.path.rstrip("/")
    out_dir.mkdir(parents=True, exist_ok=True)
    slug = slugify(folder)
    cache_file = out_dir / f"{slug}_referencers.json"
    assets_file = out_dir / f"{slug}_assets.json"
    csv_file = out_dir / f"{slug}_usage.csv"
    report_file = out_dir / f"{slug}_report.json"

    client = EditorClient()
    started = time.time()

    assets = search_assets(client, folder)
    assets_file.write_text(json.dumps(assets, ensure_ascii=False), encoding="utf-8")
    print(f"ASSETS={len(assets)}", flush=True)
    print("CLASSES=" + json.dumps(Counter(row["class"] for row in assets).most_common(), ensure_ascii=False), flush=True)

    cache: dict[str, dict] = {}
    if cache_file.is_file() and not args.refresh:
        try:
            cache = json.loads(cache_file.read_text(encoding="utf-8"))
        except json.JSONDecodeError:
            cache = {}

    for index, asset in enumerate(assets):
        package = asset["package_name"]
        if package in cache:
            continue
        try:
            cache[package] = referencers(client, package)
        except Exception as exc:  # keep going and report failed entries at the end
            cache[package] = {"error": str(exc)[:300], "rows": [], "summary": {}}
        if index % 20 == 0:
            cache_file.write_text(json.dumps(cache, ensure_ascii=False), encoding="utf-8")
            print(
                f"PROGRESS {index + 1}/{len(assets)} elapsed={int(time.time() - started)}s",
                flush=True,
            )
    cache_file.write_text(json.dumps(cache, ensure_ascii=False), encoding="utf-8")

    prod_seed: set[str] = set()
    dev_seed: set[str] = set()
    direct_refs: dict[str, list[str]] = {}
    label_assets: Counter = Counter()
    errors: list[dict] = []

    for package, entry in cache.items():
        if entry.get("error"):
            errors.append({"package": package, "error": entry["error"]})
        refs: set[str] = set()
        for row in entry.get("rows") or []:
            ref = row.get("package_name") or ""
            if not ref or ref == package:
                continue
            if is_label_ref(row):
                label_assets[ref] += 1
                continue
            if not ref.startswith(folder + "/"):
                refs.add(ref)
        if refs:
            direct_refs[package] = sorted(refs)
            if any(not ref.startswith(DEVELOPER_PREFIX) for ref in refs):
                prod_seed.add(package)
            else:
                dev_seed.add(package)

    prod_used = close_usage(prod_seed, cache)
    dev_used = close_usage(dev_seed, cache) - prod_used

    rows_out: list[dict] = []
    counts: Counter = Counter()
    for asset in sorted(assets, key=lambda item: item["package_name"]):
        package = asset["package_name"]
        if package in prod_used:
            status = "used"
        elif package in dev_seed:
            status = "developer_reference_only"
        elif package in dev_used:
            status = "developer_chain_only"
        else:
            status = "unused"
        counts[status] += 1
        rows_out.append(
            {
                "package_name": package,
                "class": asset["class"],
                "subfolder": package[len(folder) + 1:].rsplit("/", 1)[0] if "/" in package[len(folder) + 1:] else ".",
                "status": status,
                "referenced_by": ";".join(direct_refs.get(package, [])),
            }
        )

    with csv_file.open("w", newline="", encoding="utf-8-sig") as fh:
        writer = csv.DictWriter(fh, fieldnames=["package_name", "class", "subfolder", "status", "referenced_by"])
        writer.writeheader()
        writer.writerows(rows_out)

    folder_counts: dict[str, Counter] = defaultdict(Counter)
    for row in rows_out:
        folder_counts[row["subfolder"]][row["status"]] += 1

    report = {
        "folder": folder,
        "asset_count": len(assets),
        "status_counts": dict(counts),
        "class_counts": dict(Counter(row["class"] for row in assets)),
        "label_assets": label_assets.most_common(),
        "folder_breakdown": {key: dict(value) for key, value in sorted(folder_counts.items())},
        "errors": errors,
        "used": sorted(prod_used),
        "developer_direct": sorted(dev_seed - prod_used),
        "developer_chain": sorted(dev_used),
        "unused": [row["package_name"] for row in rows_out if row["status"] == "unused"],
    }
    report_file.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")

    print("DONE " + json.dumps(dict(counts), ensure_ascii=False), flush=True)
    print("OUTPUT " + json.dumps({"csv": str(csv_file), "report": str(report_file)}, ensure_ascii=False), flush=True)
    if errors:
        print(f"ERRORS={len(errors)} see report", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
