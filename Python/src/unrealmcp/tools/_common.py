from __future__ import annotations

import difflib
import math
import re
import time
from datetime import datetime
from typing import Any, Optional

from unrealmcp.error_details import promote_error_details

WRITE_TIMEOUT = 180.0
WRITE_TIMEOUT_SHORT = 60.0

UE_LOG_TIME_RE = re.compile(r"^\[(\d{4})\.(\d{2})\.(\d{2})-(\d{2})\.(\d{2})\.(\d{2}):(\d{3})\]")


def parse_ue_log_time(text: str) -> Optional[datetime]:
    """Parse the local timestamp prefix of a UE log line, or return None."""
    match = UE_LOG_TIME_RE.match(text)
    if not match:
        return None
    year, month, day, hour, minute, second, millis = (int(group) for group in match.groups())
    try:
        return datetime(year, month, day, hour, minute, second, millis * 1000)
    except ValueError:
        return None


def parse_time_arg(value: str) -> Optional[datetime]:
    """Parse a UE log prefix, ISO date/time, or epoch number into a local datetime."""
    raw = value.strip()
    if not raw:
        return None
    if raw.endswith(("Z", "z")):
        # Older engine output labels local-time components with a trailing Z.
        raw = raw[:-1]
    if re.fullmatch(r"\d{10,13}", raw):
        stamp = int(raw) / (1000.0 if len(raw) >= 13 else 1.0)
        return datetime.fromtimestamp(stamp)
    parsed = parse_ue_log_time(raw)
    if parsed is not None:
        return parsed
    normalized = raw.replace("T", " ")
    for fmt in ("%Y-%m-%d %H:%M:%S.%f", "%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M", "%Y-%m-%d"):
        try:
            return datetime.strptime(normalized, fmt)
        except ValueError:
            continue
    raise ValueError(f"Unrecognized time: {value}")


def percentile(sorted_values: list[float], percent: float) -> float:
    """Nearest-rank percentile of an already sorted sequence."""
    rank = max(1, math.ceil(percent / 100.0 * len(sorted_values)))
    return sorted_values[min(rank, len(sorted_values)) - 1]


def unwrap(response: dict[str, Any]) -> dict[str, Any]:
    if response.get("ok"):
        result = response.get("result")
        return result if isinstance(result, dict) else {"result": result}
    return response


def error_response(code: str, message: str, details: dict[str, Any] | None = None) -> dict[str, Any]:
    """Build the standard error envelope shared by local and editor-backed tools."""
    error: dict[str, Any] = {"code": code, "message": message}
    promoted = dict(details) if details is not None else {}
    promote_error_details(message, promoted)
    if promoted:
        error["details"] = promoted
    return {"ok": False, "error": error}


def batch_precheck(
    items: list[Any], max_items: int, label: str
) -> dict[str, Any] | None:
    """Reject an empty or oversized batch with the standard error envelope."""
    if not items:
        return error_response("InvalidRequest", f"{label} must not be empty")
    if len(items) > max_items:
        return error_response(
            "TooManyItems",
            f"{label} has more than {max_items} entries",
            {"max_items": max_items, "got": len(items)},
        )
    return None


def page_error(
    offset: int,
    limit: int,
    max_limit: int,
    *,
    offset_key: str = "offset",
    limit_key: str = "limit",
) -> dict[str, Any] | None:
    """Reject a negative page argument or a limit above the tool's hard cap."""
    if offset < 0:
        return error_response(
            "InvalidRequest",
            f"{offset_key} must be >= 0",
            {"parameter": offset_key, "min": 0, "got": offset},
        )
    if limit < 0:
        return error_response(
            "InvalidRequest",
            f"{limit_key} must be >= 0",
            {"parameter": limit_key, "min": 0, "got": limit},
        )
    if limit > max_limit:
        return error_response(
            "InvalidRequest",
            f"{limit_key} must be <= {max_limit}",
            {"parameter": limit_key, "min": 0, "max": max_limit, "got": limit},
        )
    return None


def page_window(offset: int, limit: int, max_limit: int) -> tuple[int, int]:
    """Resolve a validated page: limit 0 means the hard cap."""
    return max(0, offset), max_limit if limit == 0 else limit


def asset_search_rows(
    search: dict[str, Any],
) -> tuple[list[dict[str, Any]] | None, dict[str, Any] | None]:
    """Split an asset_search payload into rows or a loud error.

    Returning an empty list for a payload without an 'assets' array silently hides protocol
    drift, so callers must propagate the error instead of scanning nothing.
    """
    if "error" in search:
        return None, search
    rows = search.get("assets")
    if not isinstance(rows, list):
        return None, error_response(
            "UnexpectedResponse",
            "asset_search returned no assets array",
            {
                "hint": (
                    "The editor response does not match the tool contract; reconnect the MCP "
                    "server or restart the editor before retrying."
                )
            },
        )
    return rows, None


def page_matches(
    rows: list[dict[str, Any]],
    offset: int,
    limit: int,
    *,
    started: float,
    stopped_reason: str = "",
    per_asset_truncated: int = 0,
    scan_truncated: bool = False,
    field: str = "matches",
) -> dict[str, Any]:
    """Page accumulated cross-asset matches and describe how complete the scan was.

    total is the observed match count. It is a lower bound whenever the scan stopped early
    (stopped_reason, scan_truncated, or per_asset_truncated), which total_exact reports.
    """
    page_offset = max(0, int(offset))
    page_limit = 500 if int(limit) <= 0 else min(int(limit), 500)
    total = len(rows)
    page = rows[page_offset : page_offset + page_limit]
    total_exact = not (stopped_reason or scan_truncated or per_asset_truncated)
    return {
        field: page,
        "total": total,
        "total_exact": total_exact,
        "offset": page_offset,
        "limit": page_limit,
        "count": len(page),
        "truncated": (page_offset + len(page) < total) or not total_exact,
        "scan_truncated": bool(scan_truncated),
        "per_asset_truncated": int(per_asset_truncated),
        "stopped_reason": stopped_reason,
        "elapsed_ms": int((time.monotonic() - started) * 1000),
    }


def apply_row_fields(
    payload: dict[str, Any],
    key: str,
    fields: list[str] | None,
    allowed: list[str] | tuple[str, ...] | None = None,
) -> dict[str, Any] | None:
    """Project payload[key] rows onto the requested keys.

    Returns an error envelope for a key that no row carries, or None after projecting in place.
    Without an allowed schema the allowed set comes from the rows themselves, so an empty page
    cannot be validated. Pass allowed when the tool has a fixed row schema to reject unknown
    fields even when the page is empty.
    """
    if not fields or fields == ["*"]:
        return None
    rows = payload.get(key)
    if allowed is not None:
        allowed_list = sorted(set(allowed))
    else:
        if not isinstance(rows, list) or not rows:
            return None
        allowed_set: set[str] = set()
        for row in rows:
            if isinstance(row, dict):
                allowed_set.update(row)
        allowed_list = sorted(allowed_set)
    unknown = [field for field in fields if field not in allowed_list]
    if unknown:
        return error_response(
            "UnknownParameter",
            f"{key} rows do not have {', '.join(unknown)}",
            {
                "parameter": fields,
                "unknown": unknown,
                "allowed": allowed_list,
                "suggestions": difflib.get_close_matches(str(unknown[0]), allowed_list, n=5),
            },
        )
    if not isinstance(rows, list):
        return None
    keep = set(fields)
    payload[key] = [
        {name: value for name, value in row.items() if name in keep}
        if isinstance(row, dict)
        else row
        for row in rows
    ]
    return None


def validate_item_keys(
    items: list[dict[str, Any]], allowed: list[str] | tuple[str, ...]
) -> dict[str, Any] | None:
    """Reject unknown keys inside a batch item and suggest close names."""
    allowed_list = list(allowed)
    allowed_set = set(allowed_list)
    for index, item in enumerate(items):
        if not isinstance(item, dict):
            return error_response(
                "InvalidRequest", f"items[{index}] must be an object"
            )
        for key in item:
            if key in allowed_set:
                continue
            suggestions = difflib.get_close_matches(str(key), allowed_list, n=5)
            return error_response(
                "UnknownParameter",
                f"items[{index}] has unknown parameter '{key}'",
                {
                    "index": index,
                    "parameter": key,
                    "suggestions": suggestions,
                    "allowed": allowed_list,
                },
            )
    return None


def with_optionals(params: dict[str, Any], **fields: Any) -> dict[str, Any]:
    for key, value in fields.items():
        if value is not None:
            params[key] = value
    return params


WORLD_EDITOR = "editor"
WORLD_PIE = "pie"


def validate_world(world: str, pie_instance: Optional[int]) -> dict[str, Any] | None:
    """Reject an unknown world, or a pie_instance supplied for the editor world."""
    if world not in (WORLD_EDITOR, WORLD_PIE):
        return error_response(
            "InvalidRequest",
            "world must be editor or pie",
            {"parameter": "world", "allowed": [WORLD_EDITOR, WORLD_PIE]},
        )
    if pie_instance is not None and world != WORLD_PIE:
        return error_response(
            "InvalidRequest", "pie_instance is only valid when world is pie"
        )
    return None


def instance_params(pie_instance: Optional[int]) -> dict[str, Any]:
    return {} if pie_instance is None else {"pie_instance": pie_instance}


def with_instance_params(params: dict[str, Any], pie_instance: Optional[int]) -> dict[str, Any]:
    """Return a copy of params with pie_instance added when one is supplied."""
    merged = dict(params)
    merged.update(instance_params(pie_instance))
    return merged


def call_many_write(
    client: Any,
    method: str,
    items: list[dict[str, Any]],
    *,
    max_items: int,
    timeout: float | None = None,
    item_keys: list[str] | tuple[str, ...] | None = None,
) -> dict[str, Any]:
    """Run one writing call per item and report partial persistence.

    Unlike a read batch, each successful item is already committed; a later failure does not
    roll it back. saved is true only when every item was written, and saved_count counts the
    items whose result reports saved=true.
    """
    result = call_many(
        client,
        method,
        items,
        max_items=max_items,
        timeout=timeout,
        item_keys=item_keys,
    )
    rows = result.get("items") or []
    succeeded = sum(1 for row in rows if row.get("ok"))
    saved_count = sum(
        1
        for row in rows
        if row.get("ok")
        and isinstance(row.get("result"), dict)
        and row["result"].get("saved")
    )
    total = result.get("total", 0)
    result["succeeded"] = succeeded
    result["failed_count"] = result.get("failed", 0)
    result["saved_count"] = saved_count
    result["saved"] = total > 0 and saved_count == total
    result["partial"] = 0 < succeeded < total
    return result


def write_batch_result(
    items: list[dict[str, Any]],
    failed: int,
    *,
    saved: bool,
    save_requested: bool = True,
    extra: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Build the standard envelope for a batch that saves once after all items apply.

    ok is true only when every item applied and the requested save succeeded. saved is a
    bool here because these batches write a single shared package, unlike call_many_write
    where each item is persisted independently.
    """
    succeeded = len(items) - failed
    result: dict[str, Any] = {
        "ok": failed == 0 and (saved or not save_requested),
        "total": len(items),
        "count": len(items),
        "failed": failed,
        "failed_count": failed,
        "succeeded": succeeded,
        "partial": 0 < succeeded < len(items),
        "saved": saved,
        "save_requested": save_requested,
    }
    if extra:
        result.update(extra)
    return result


def call_many(
    client: Any,
    method: str,
    items: list[dict[str, Any]],
    *,
    max_items: int,
    timeout: float | None = None,
    item_keys: list[str] | tuple[str, ...] | None = None,
) -> dict[str, Any]:
    """Run one read-only call per item and keep per-item success or error.

    ok is true only when every item succeeded. total is the input count and count is the
    number of results; failed counts entries that returned an error. succeeded, failed_count,
    and partial describe the same counts for read batches. item_keys, when given,
    rejects unknown keys inside an item with UnknownParameter and candidate suggestions.
    A transport Timeout or EditorUnavailable stops the batch: the remaining items are marked
    skipped with SkippedAfterTimeout and the envelope reports stopped_reason.
    """
    if not items:
        envelope = error_response("InvalidRequest", "items must not be empty")
        envelope.update({"total": 0, "count": 0, "failed": 0, "failed_count": 0, "succeeded": 0, "partial": False})
        return envelope
    if len(items) > max_items:
        envelope = error_response(
            "TooManyItems",
            f"items has {len(items)} entries; the limit is {max_items}",
            {"max_items": max_items, "got": len(items)},
        )
        envelope.update({"total": len(items), "count": 0, "failed": 0, "failed_count": 0, "succeeded": 0, "partial": False})
        return envelope
    if item_keys is not None:
        invalid = validate_item_keys(items, item_keys)
        if invalid is not None:
            return invalid

    results: list[dict[str, Any]] = []
    failed = 0
    stopped_reason = ""
    for index, item in enumerate(items):
        response = client.call(method, item, timeout=timeout)
        if response.get("ok"):
            result = response.get("result")
            results.append(
                {
                    "index": index,
                    "ok": True,
                    "input": item,
                    "result": result if isinstance(result, dict) else {"result": result},
                }
            )
            continue
        failed += 1
        error = response.get("error")
        results.append({"index": index, "ok": False, "input": item, "error": error})
        code = error.get("code") if isinstance(error, dict) else ""
        if code in ("Timeout", "EditorUnavailable"):
            stopped_reason = "timeout" if code == "Timeout" else "disconnected"
            for skipped_index in range(index + 1, len(items)):
                results.append(
                    {
                        "index": skipped_index,
                        "ok": False,
                        "skipped": True,
                        "input": items[skipped_index],
                        "error": {
                            "code": "SkippedAfterTimeout",
                            "message": (
                                f"item {index} returned {code}; the remaining items were not sent"
                            ),
                        },
                    }
                )
            break
    envelope: dict[str, Any] = {
        "ok": failed == 0,
        "total": len(results),
        "count": len(results),
        "failed": failed,
        "failed_count": failed,
        "succeeded": len(results) - failed,
        "partial": 0 < len(results) - failed < len(results),
        "items": results,
    }
    if stopped_reason:
        envelope["skipped"] = sum(1 for row in results if row.get("skipped"))
        envelope["stopped_reason"] = stopped_reason
    return envelope

