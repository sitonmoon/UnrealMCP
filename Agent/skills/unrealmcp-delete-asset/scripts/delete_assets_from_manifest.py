"""Delete assets listed by a CSV/manifest one by one through UnrealMCP.

Builds a delete manifest, runs read-only prechecks (PIE state, dirty baseline, delete plans)
and deletes every asset with asset.delete. Normal delete is attempted first; force is used
only when the remaining referencers are the directory PrimaryAssetLabel or assets in the
same delete set, with no open editors, no memory referencers and no truncated referencer list.
Results are appended to a JSONL file so an interrupted run can resume.

Force deletion skips reference protection. Read the unrealmcp-delete-asset skill and obtain the
user's explicit authorization before running this script without --precheck-only.
"""

from __future__ import annotations

import argparse
import csv
import json
import os
import sys
import time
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

DEFAULT_STATUSES = ("unused", "developer_reference_only", "developer_chain_only")
# Delete order hint by asset class (lower first). Empty by default: referencers are deleted first
# only when you list classes here; otherwise items are sorted by package name and blocked items are
# retried in later rounds.
CLASS_ORDER: dict[str, int] = {}
FATAL_CODES = {
    "AssetOpen",
    "PackageDirty",
    "LevelInUse",
    "EditorInPlay",
    "LightingBuildInProgress",
    "CheckoutFailed",
}


def call(client: EditorClient, method: str, params: dict | None = None, timeout: float = 180.0) -> dict:
    return client.call(method, params or {}, timeout=timeout)


def ok_result(response: dict) -> tuple[bool, dict]:
    if response.get("ok"):
        result = response.get("result")
        return True, result if isinstance(result, dict) else {"result": result}
    return False, response.get("error") or {}


def display_path(path: Path) -> str:
    resolved = path.resolve()
    if PROJECT_DIR is not None:
        try:
            return resolved.relative_to(PROJECT_DIR).as_posix()
        except ValueError:
            pass
    return str(resolved)


def asset_file(content_root: Path, package: str) -> Path | None:
    if not package.startswith("/Game/"):
        return None
    relative = package[len("/Game/"):]
    for ext in (".uasset", ".umap"):
        candidate = content_root / (relative + ext)
        if candidate.is_file():
            return candidate
    return None


def asset_class(client: EditorClient, package: str) -> str:
    try:
        info = call(client, "asset.get_info", {"path": package}, timeout=120)
        return info.get("class") or ""
    except Exception:
        return ""


def build_manifest(args: argparse.Namespace, client: EditorClient) -> list[dict]:
    content_root = Path(args.content_root)
    entries: list[dict] = []

    if args.manifest:
        for item in json.loads(Path(args.manifest).read_text(encoding="utf-8")):
            path = asset_file(content_root, item["package"])
            entries.append(
                {
                    "package": item["package"],
                    "class": item.get("class", ""),
                    "filesystem_path": str(path) if path else "",
                    "status": item.get("status", "manifest"),
                }
            )
    else:
        with Path(args.from_csv).open(newline="", encoding="utf-8-sig") as fh:
            for row in csv.DictReader(fh):
                if row["status"] not in args.status:
                    continue
                path = asset_file(content_root, row["package_name"])
                if not path:
                    print(f"WARN file not found, keep with empty path: {row['package_name']}", flush=True)
                entries.append(
                    {
                        "package": row["package_name"],
                        "class": row["class"],
                        "filesystem_path": str(path) if path else "",
                        "status": row["status"],
                    }
                )

    known = {entry["package"] for entry in entries}
    for package in args.extra_package:
        if package in known:
            continue
        path = asset_file(content_root, package)
        entries.append(
            {
                "package": package,
                "class": asset_class(client, package),
                "filesystem_path": str(path) if path else "",
                "status": "extra",
            }
        )
        known.add(package)

    packages = [entry["package"] for entry in entries]
    if len(packages) != len(set(packages)):
        raise SystemExit("duplicate packages in delete manifest")

    manifest_file = Path(args.out) / "delete_manifest.json"
    files_file = Path(args.out) / "delete_files.txt"
    manifest_file.write_text(json.dumps(entries, ensure_ascii=False, indent=2), encoding="utf-8")
    files = [display_path(Path(entry["filesystem_path"])) for entry in entries if entry["filesystem_path"]]
    files_file.write_text("\n".join(files) + ("\n" if files else ""), encoding="utf-8")

    print(f"MANIFEST={len(entries)}", flush=True)
    print("CLASSES=" + json.dumps(_count_by(entries, "class"), ensure_ascii=False), flush=True)
    print("STATUS=" + json.dumps(_count_by(entries, "status"), ensure_ascii=False), flush=True)
    print(f"FILES={len(files)}", flush=True)
    return entries


def _count_by(entries: list[dict], key: str) -> dict:
    counts: dict[str, int] = {}
    for entry in entries:
        value = entry.get(key) or ""
        counts[value] = counts.get(value, 0) + 1
    return counts


def pie_ok(client: EditorClient) -> tuple[bool, dict]:
    ok, status = ok_result(call(client, "pie.get_status", {}, 30))
    if not ok:
        return False, status
    if any(status.get(key) for key in ("playing", "queued", "active", "end_requested")):
        return False, status
    return True, status


def dirty_packages(client: EditorClient) -> list[str] | None:
    rows: list[str] = []
    offset = 0
    while True:
        ok, result = ok_result(
            call(
                client,
                "asset.list_dirty",
                {"offset": offset, "limit": 1000, "fields": ["package"]},
                60,
            )
        )
        if not ok:
            return None
        page = result.get("packages") or []
        rows.extend(row.get("package", "") for row in page)
        offset += len(page)
        if not page or not result.get("truncated"):
            break
    return sorted(rows)


def run_precheck(client: EditorClient, entries: list[dict], args: argparse.Namespace) -> dict:
    alive, status = pie_ok(client)
    if not alive:
        raise SystemExit(f"ABORT PIE/Simulate state: {json.dumps(status, ensure_ascii=False)[:300]}")
    baseline = dirty_packages(client)
    if baseline is None:
        raise SystemExit("ABORT asset.list_dirty failed")

    allowed = set(args.label_package) | {entry["package"] for entry in entries}
    plans: dict[str, dict] = {}
    started = time.time()
    for index, entry in enumerate(entries):
        package = entry["package"]
        response = call(
            client,
            "asset.get_delete_plan",
            {
                "path": package,
                "max_depth": 1,
                "ignore_labels": True,
                "offset": 0,
                "limit": 1000,
                "fields": ["*"],
                "max_seconds": 10,
                "max_nodes": 20000,
            },
        )
        if not response.get("ok"):
            code = (response.get("error") or {}).get("code", "?")
            plans[package] = {
                "exists": code != "AssetNotFound",
                "allowed": False,
                "error": code,
                "blockers": [],
                "bad_blockers": [],
            }
        else:
            result = response.get("result") or {}
            blockers: list[str] = []
            for key in ("blocking", "non_blocking"):
                for row in result.get(key) or []:
                    blocker = row.get("package_name", "")
                    if not blocker:
                        continue
                    if row.get("class") == "PrimaryAssetLabel" or row.get("classification") == "label_only":
                        continue
                    if blocker in allowed:
                        continue
                    blockers.append(blocker)
            bad = blockers
            plans[package] = {
                "exists": bool(result.get("exists", True)),
                "allowed": not bad,
                "blockers": blockers,
                "bad_blockers": bad,
            }
            if not entry.get("class") and result.get("class"):
                entry["class"] = result["class"]
        if index % 50 == 0:
            print(f"PRECHECK {index + 1}/{len(entries)} elapsed={int(time.time() - started)}s", flush=True)

    payload = {"baseline_dirty": baseline, "plans": plans}
    (Path(args.out) / "precheck.json").write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    blocked = [package for package, plan in plans.items() if plan.get("bad_blockers")]
    missing = [package for package, plan in plans.items() if not plan.get("exists")]
    print(f"PRECHECK_DONE blocked={len(blocked)} missing={len(missing)} total={len(plans)}", flush=True)
    for package in blocked[:20]:
        print("BLOCKED", package, plans[package]["bad_blockers"], flush=True)
    for package in missing[:20]:
        print("MISSING", package, plans[package].get("error", ""), flush=True)
    return payload


def _delete_call(client: EditorClient, package: str, force: bool) -> dict:
    return call(
        client,
        "asset.delete",
        {
            "path": package,
            "force": force,
            "retries": 0 if force else 2,
            "retry_delay": 1,
            "max_retry_seconds": 4,
            "ignore_missing": False,
        },
    )


def _referencer_verdict(details: dict, allowed: set[str]) -> tuple[bool, list[str], list, list, bool]:
    external: list[str] = []
    for row in details.get("referencers") or []:
        ref = row.get("package_name") or ""
        cls = row.get("class") or ""
        classification = row.get("classification") or ""
        if cls == "PrimaryAssetLabel" or classification == "label_only" or ref in allowed:
            continue
        external.append(ref)
    memory = details.get("memory_referencers") or []
    open_editors = details.get("open_editors") or []
    truncated = bool(details.get("truncated"))
    safe = not external and not memory and not open_editors and not truncated
    return safe, external, memory, open_editors, truncated


def delete_one(client: EditorClient, entry: dict, allowed: set[str]) -> dict:
    package = entry["package"]
    record = {"package": package, "class": entry.get("class", ""), "time": time.strftime("%Y-%m-%dT%H:%M:%S")}
    response = _delete_call(client, package, False)
    if response.get("ok"):
        record.update(status="deleted", force_used=False, result=response.get("result"))
        return record

    error = response.get("error") or {}
    code = error.get("code", "?")
    details = error.get("details") or {}
    record.update(code=code, details=details)

    if code == "AssetNotFound":
        record["status"] = "missing"
        return record

    if code in ("Timeout", "EditorUnavailable"):
        request_id = details.get("request_id")
        record["request_id"] = request_id
        if request_id:
            ok, recovered = ok_result(
                call(client, "editor.request_result", {"request_id": request_id}, timeout=30)
            )
            if ok and recovered.get("ok"):
                record.update(status="deleted", force_used=False)
                return record
            if ok and (recovered.get("error") or {}).get("code") == "AssetNotFound":
                record["status"] = "missing"
                return record
        record["status"] = "timeout_unresolved"
        return record

    if code == "DeleteFailed":
        safe, external, memory, open_editors, truncated = _referencer_verdict(details, allowed)
        if memory or open_editors or external or truncated:
            record["status"] = "fatal" if (memory or open_editors) else "blocked"
            if external:
                record["bad_blockers"] = external
            elif truncated:
                record["bad_blockers"] = ["<referencer list truncated>"]
            return record

        forced = _delete_call(client, package, True)
        if forced.get("ok"):
            record.update(status="deleted", force_used=True, result=forced.get("result"))
            return record
        forced_error = forced.get("error") or {}
        forced_code = forced_error.get("code", "?")
        record.update(
            status="fatal" if forced_code in FATAL_CODES or forced_code == "ForceUnsafe" else "deferred",
            code=forced_code,
            force_used=True,
            details=forced_error.get("details") or {},
        )
        return record

    record["status"] = "fatal" if code in FATAL_CODES else "deferred"
    return record


def run_delete(client: EditorClient, entries: list[dict], plans: dict, args: argparse.Namespace) -> int:
    allowed = set(args.label_package) | {entry["package"] for entry in entries}
    results_file = Path(args.out) / "delete_results.jsonl"
    summary_file = Path(args.out) / "delete_summary.json"

    completed: dict[str, dict] = {}
    if results_file.is_file():
        for line in results_file.read_text(encoding="utf-8").splitlines():
            try:
                record = json.loads(line)
            except json.JSONDecodeError:
                continue
            completed[record["package"]] = record

    queue = [
        entry
        for entry in entries
        if plans[entry["package"]].get("exists", True)
        and not plans[entry["package"]].get("bad_blockers")
        and completed.get(entry["package"], {}).get("status") not in ("deleted", "missing")
    ]
    queue.sort(key=lambda entry: (CLASS_ORDER.get(entry.get("class", ""), 9), entry["package"]))
    print(f"DELETE_QUEUE={len(queue)} already_done={len(completed)}", flush=True)

    def append(record: dict) -> None:
        completed[record["package"]] = record
        with results_file.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(record, ensure_ascii=False) + "\n")

    failures: list[dict] = []
    started = time.time()
    for index, entry in enumerate(queue):
        record = delete_one(client, entry, allowed)
        append(record)
        if record["status"] in ("deleted", "missing"):
            pass
        elif record["status"] == "deferred":
            failures.append(entry)
        else:
            print("STOP_ITEM", record["package"], record["status"], flush=True)
            if record["status"] in ("fatal", "timeout_unresolved"):
                summary_file.write_text(
                    json.dumps(
                        {"stopped": True, "at": record["package"], "last": record},
                        ensure_ascii=False,
                        indent=2,
                    ),
                    encoding="utf-8",
                )
                return 2
        if (index + 1) % args.health_every == 0:
            print(f"PROGRESS {index + 1}/{len(queue)} elapsed={int(time.time() - started)}s", flush=True)
            if not call(client, "editor.ping", {}, timeout=30).get("ok"):
                print("STOP editor.ping failed", flush=True)
                return 2

    retry_round = 0
    while failures and retry_round < args.max_rounds:
        retry_round += 1
        retry_items, failures = failures, []
        print(f"RETRY round={retry_round} items={len(retry_items)}", flush=True)
        for entry in retry_items:
            record = delete_one(client, entry, allowed)
            record["retry_round"] = retry_round
            append(record)
            if record["status"] == "deferred":
                failures.append(entry)
            elif record["status"] not in ("deleted", "missing"):
                print("STOP_ITEM", record["package"], record["status"], flush=True)
                if record["status"] == "fatal":
                    return 2

    counts: dict[str, int] = {}
    for record in completed.values():
        counts[record["status"]] = counts.get(record["status"], 0) + 1
    summary_file.write_text(
        json.dumps(
            {
                "stopped": False,
                "counts": counts,
                "remaining_failures": [entry["package"] for entry in failures],
                "elapsed_s": int(time.time() - started),
            },
            ensure_ascii=False,
            indent=2,
        ),
        encoding="utf-8",
    )
    print("DELETE_DONE " + json.dumps(counts, ensure_ascii=False), flush=True)
    return 0 if not failures else 1


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--from-csv", help="usage CSV produced by analyze_unused_assets.py")
    source.add_argument("--manifest", help="existing JSON manifest")
    parser.add_argument("--status", action="append", default=None, choices=DEFAULT_STATUSES)
    parser.add_argument("--extra-package", action="append", default=[], help="additional package to delete")
    parser.add_argument(
        "--out",
        default=None,
        help="output directory (default: <project>/Saved/AssetAudit; required when no .uproject is found)",
    )
    parser.add_argument(
        "--content-root",
        default=None,
        help="Content directory on disk (default: <project>/Content, inferred from the .uproject location)",
    )
    parser.add_argument(
        "--label-package",
        action="append",
        default=[],
        help="directory PrimaryAssetLabel package whose soft references are ignored (repeatable)",
    )
    parser.add_argument("--build-only", action="store_true")
    parser.add_argument("--precheck-only", action="store_true")
    parser.add_argument("--rebuild-manifest", action="store_true")
    parser.add_argument("--max-rounds", type=int, default=2)
    parser.add_argument("--health-every", type=int, default=25)
    args = parser.parse_args()

    if args.out is None:
        if PROJECT_DIR is None:
            parser.error("no .uproject found; pass --out explicitly or set UNREALMCP_PROJECT_DIR")
        args.out = str(PROJECT_DIR / "Saved" / "AssetAudit")
    if args.content_root is None:
        if PROJECT_DIR is None:
            parser.error("no .uproject found; pass --content-root explicitly or set UNREALMCP_PROJECT_DIR")
        args.content_root = str(PROJECT_DIR / "Content")

    if not args.from_csv and not args.manifest:
        manifest_exists = (Path(args.out) / "delete_manifest.json").is_file()
        if args.rebuild_manifest or not manifest_exists:
            parser.error("one of --from-csv / --manifest is required")

    args.status = args.status or list(DEFAULT_STATUSES)
    Path(args.out).mkdir(parents=True, exist_ok=True)
    manifest_file = Path(args.out) / "delete_manifest.json"

    client = EditorClient()
    if not args.rebuild_manifest and manifest_file.is_file() and not args.manifest:
        entries = json.loads(manifest_file.read_text(encoding="utf-8"))
        print(f"MANIFEST_REUSED={len(entries)} {manifest_file}", flush=True)
    else:
        entries = build_manifest(args, client)

    if args.build_only:
        return 0

    # Always precheck: plans must match the current manifest and the assets still on disk.
    precheck = run_precheck(client, entries, args)
    if args.precheck_only:
        return 0

    # Keep the manifest class values learned during precheck.
    manifest_file.write_text(json.dumps(entries, ensure_ascii=False, indent=2), encoding="utf-8")
    alive, status = pie_ok(client)
    if not alive:
        print(f"ABORT PIE/Simulate state: {json.dumps(status, ensure_ascii=False)[:300]}", flush=True)
        return 2
    return run_delete(client, entries, precheck["plans"], args)


if __name__ == "__main__":
    raise SystemExit(main())
