"""Promote machine-readable parameter hints from human-readable error messages.

Handlers and local tools describe allowed values in prose ("scope must be all, name,
or class"). Callers should not have to parse that text, so this module fills
error.details with the parameter name and the allowed values when the message is
unambiguous. It only adds fields; messages and existing details are never changed.
"""

from __future__ import annotations

import re
from typing import Any

_COMPONENT_RE = re.compile(r"^(\w+) has unknown component\(s\) '([^']+)'")
_ALLOWED_COMPONENTS_RE = re.compile(r"allowed components are ([^.;]+)")
_ALLOWED_VALUES_RE = re.compile(
    r"^(?P<parameter>[a-z_][a-z0-9_]*)\s+must be\s+(?P<values>.+)$", re.IGNORECASE
)
_UNKNOWN_FIELD_RE = re.compile(
    r"^Unknown field '(?P<unknown>[^']+)'"
    r"(?:\s+in\s+(?P<parameter>[a-z_][a-z0-9_]*))?"
    r"\.\s+Allowed:\s+(?P<values>[^.]+)"
)
_SHAPE_RE = re.compile(
    r"^(?P<parameter>[a-z_][a-z0-9_]*)\s+must be an object with\s+(?P<fields>[a-zA-Z0-9_,\s]+)$",
    re.IGNORECASE,
)
_TYPE_RE = re.compile(
    r"^(?P<parameter>[a-z_][a-z0-9_]*)\s+must be a\s+(?P<type>[a-z_][a-z0-9_]*)$",
    re.IGNORECASE,
)
_ALLOWED_TOKEN_RE = re.compile(r"^[a-z][a-z0-9_]*$")
_MAX_ALLOWED = 12


def _split_values(raw: str) -> list[str]:
    text = raw.strip().rstrip(".").replace(" or ", ",")
    return [part.strip() for part in text.split(",") if part.strip()]


def promote_error_details(message: str, details: dict[str, Any]) -> bool:
    """Add parameter/unknown/allowed to details when the message states them.

    Returns True when details changed. Existing keys are preserved, so a handler that
    built its own structured details always wins.
    """
    if not isinstance(message, str) or "allowed" in details or "expected" in details:
        return False

    component_match = _COMPONENT_RE.match(message)
    allowed_match = _ALLOWED_COMPONENTS_RE.search(message)
    if component_match and allowed_match:
        allowed = [part.strip() for part in allowed_match.group(1).split(",") if part.strip()]
        if allowed:
            details.setdefault("parameter", component_match.group(1))
            details.setdefault("unknown", component_match.group(2))
            details["allowed"] = allowed[:_MAX_ALLOWED]
            return True
        return False

    field_match = _UNKNOWN_FIELD_RE.match(message.strip())
    if field_match:
        allowed = _split_values(field_match.group("values"))
        if not allowed:
            return False
        details.setdefault("unknown", field_match.group("unknown"))
        if field_match.group("parameter"):
            details.setdefault("parameter", field_match.group("parameter"))
        details["allowed"] = allowed[:_MAX_ALLOWED]
        return True

    shape_match = _SHAPE_RE.match(message.strip())
    if shape_match:
        fields = [part.strip() for part in shape_match.group("fields").split(",") if part.strip()]
        if 1 <= len(fields) <= _MAX_ALLOWED:
            details.setdefault("parameter", shape_match.group("parameter"))
            details["expected"] = fields
            return True
        return False

    type_match = _TYPE_RE.match(message.strip())
    if type_match:
        details.setdefault("parameter", type_match.group("parameter"))
        details["expected"] = type_match.group("type")
        return True

    values_match = _ALLOWED_VALUES_RE.match(message.strip())
    if not values_match:
        return False
    values = _split_values(values_match.group("values"))
    if not 2 <= len(values) <= _MAX_ALLOWED:
        return False
    if len(set(values)) != len(values) or not all(_ALLOWED_TOKEN_RE.match(v) for v in values):
        return False
    details["parameter"] = values_match.group("parameter")
    details["allowed"] = values
    return True
