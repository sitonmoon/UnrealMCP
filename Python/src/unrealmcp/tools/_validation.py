"""Declarative tool-parameter rules applied by strict_params before the tool body runs.

Rules are registered per tool name with @param_rules and evaluated centrally so every
tool reports the same InvalidRequest/UnknownParameter details as the C++ protocol layer.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Any, Callable, Iterable, Optional


class Rule:
    """Base rule. validate returns an error envelope or None."""

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        raise NotImplementedError


def _location(key: str, path: str) -> str:
    return path or key


def _envelope(code: str, message: str, details: dict[str, Any]) -> dict[str, Any]:
    return {"ok": False, "error": {"code": code, "message": message, "details": details}}


def _type_error(key: str, value: Any, expected: str, path: str) -> dict[str, Any]:
    location = _location(key, path)
    return _envelope(
        "InvalidRequest",
        f"{location} must be {expected}",
        {"parameter": key, "path": location, "expected": expected},
    )


def _range_error(
    key: str,
    value: Any,
    minimum: Optional[float],
    maximum: Optional[float],
    path: str,
    label: str = "from",
) -> dict[str, Any]:
    location = _location(key, path)
    details: dict[str, Any] = {"parameter": key, "path": location, "got": value}
    if minimum is not None:
        details["min"] = minimum
    if maximum is not None:
        details["max"] = maximum
    if minimum is not None and maximum is not None:
        message = f"{location} must be {label} {minimum} to {maximum}"
    elif minimum is not None:
        message = f"{location} must be >= {minimum}"
    else:
        message = f"{location} must be <= {maximum}"
    return _envelope("InvalidRequest", message, details)


def _required_error(key: str, path: str, expected: str = "a value") -> dict[str, Any]:
    location = _location(key, path)
    return _envelope(
        "InvalidRequest",
        f"{location} is required",
        {"parameter": key, "path": location, "expected": expected},
    )


@dataclass(frozen=True)
class IntRange(Rule):
    minimum: Optional[int] = None
    maximum: Optional[int] = None

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if isinstance(value, bool) or not isinstance(value, int):
            return _type_error(key, value, "an integer", path)
        if (self.minimum is not None and value < self.minimum) or (
            self.maximum is not None and value > self.maximum
        ):
            return _range_error(key, value, self.minimum, self.maximum, path)
        return None


@dataclass(frozen=True)
class NumberRange(Rule):
    minimum: Optional[float] = None
    maximum: Optional[float] = None

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            return _type_error(key, value, "a number", path)
        if not math.isfinite(float(value)):
            return _type_error(key, value, "a finite number", path)
        if (self.minimum is not None and value < self.minimum) or (
            self.maximum is not None and value > self.maximum
        ):
            return _range_error(key, value, self.minimum, self.maximum, path)
        return None


@dataclass(frozen=True)
class NonEmptyString(Rule):
    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if not isinstance(value, str):
            return _type_error(key, value, "a string", path)
        if not value:
            return _required_error(key, path, "a non-empty string")
        return None


@dataclass(frozen=True)
class Bool(Rule):
    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if not isinstance(value, bool):
            return _type_error(key, value, "a bool", path)
        return None


@dataclass(frozen=True)
class Enum(Rule):
    values: tuple[str, ...]
    case_sensitive: bool = False

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if not isinstance(value, str):
            return _type_error(key, value, "a string", path)
        wanted = value if self.case_sensitive else value.lower()
        allowed = self.values if self.case_sensitive else tuple(item.lower() for item in self.values)
        if wanted in allowed:
            return None
        location = _location(key, path)
        if len(self.values) == 1:
            joined = self.values[0]
        elif len(self.values) == 2:
            joined = f"{self.values[0]} or {self.values[1]}"
        else:
            joined = ", ".join(self.values[:-1]) + f", or {self.values[-1]}"
        return _envelope(
            "InvalidRequest",
            f"{location} must be {joined}",
            {"parameter": key, "path": location, "unknown": value, "allowed": list(self.values)},
        )


@dataclass(frozen=True)
class Nullable(Rule):
    inner: Rule

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        if value is None:
            return None
        return self.inner.validate(key, value, path)


@dataclass(frozen=True)
class Required(Rule):
    inner: Rule

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        return self.inner.validate(key, value, path)


@dataclass(frozen=True)
class ObjectKeys(Rule):
    allowed: tuple[str, ...]
    required: tuple[str, ...] = ()
    fields: dict[str, Rule] = field(default_factory=dict)

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        location = _location(key, path)
        if not isinstance(value, dict):
            return _type_error(key, value, "an object", path)
        for name in self.required:
            if name not in value:
                return _envelope(
                    "InvalidRequest",
                    f"{location}.{name} is required",
                    {"parameter": name, "path": location, "expected": "a value"},
                )
        allowed = set(self.allowed)
        for name in value:
            if name not in allowed:
                return _envelope(
                    "UnknownParameter",
                    f"{location} has unknown parameter '{name}'",
                    {
                        "parameter": name,
                        "path": location,
                        "allowed": list(self.allowed),
                    },
                )
        for name, rule in self.fields.items():
            if name not in value:
                continue
            error = rule.validate(name, value[name], f"{location}.{name}")
            if error:
                return error
        return None


@dataclass(frozen=True)
class ListOf(Rule):
    item: Rule
    min_items: int = 0
    max_items: Optional[int] = None

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        location = _location(key, path)
        if not isinstance(value, list):
            return _type_error(key, value, "an array", path)
        if len(value) < self.min_items or (
            self.max_items is not None and len(value) > self.max_items
        ):
            details: dict[str, Any] = {"parameter": key, "path": location, "got": len(value)}
            if self.min_items:
                details["min"] = self.min_items
            if self.max_items is not None:
                details["max"] = self.max_items
            if self.min_items and self.max_items is not None:
                message = f"{location} must have from {self.min_items} to {self.max_items} entries"
            elif self.min_items:
                message = f"{location} must have at least {self.min_items} entries"
            else:
                message = f"{location} must have at most {self.max_items} entries"
            return _envelope("InvalidRequest", message, details)
        for index, item in enumerate(value):
            error = self.item.validate(key, item, f"{location}[{index}]")
            if error:
                error["error"]["details"].setdefault("index", index)
                return error
        return None


@dataclass(frozen=True)
class Custom(Rule):
    check: Callable[[str, Any, str], Optional[dict[str, Any]]]

    def validate(self, key: str, value: Any, path: str = "") -> Optional[dict[str, Any]]:
        return self.check(key, value, path)


_RULES: dict[str, dict[str, Rule]] = {}

# Fallbacks for names whose meaning is universal across namespaces. Tools can still
# override them with @param_rules; these only cover callers that never declared a rule.
_GENERIC_RULES: dict[str, Rule] = {
    "offset": IntRange(0),
    "limit": IntRange(0),
    "timeout": NumberRange(0),
    "max_seconds": NumberRange(0),
}

_GENERIC_NAMES = {
    "count",
    "depth",
    "fps",
    "height",
    "index",
    "tolerance",
    "width",
}


def _generic_rule(key: str, value: Any, default: Any) -> Optional[Rule]:
    if key in _GENERIC_RULES:
        return _GENERIC_RULES[key]
    if isinstance(value, bool):
        return None
    if key == "index":
        lower = -1 if default == -1 else 0
        return IntRange(lower)
    if key.startswith(("max_", "min_")) or key in _GENERIC_NAMES:
        if isinstance(value, int):
            return IntRange(0)
        if isinstance(value, float):
            return NumberRange(0)
    return None


def param_rules(**rules: Rule) -> Callable[[Any], Any]:
    """Attach rules to a tool function; the registry is keyed by the tool name."""

    def decorate(function: Any) -> Any:
        _RULES.setdefault(function.__name__, {}).update(rules)
        return function

    return decorate


def register_rules(tool_name: str, rules: dict[str, Rule]) -> None:
    _RULES[tool_name] = dict(rules)


def rules_for(tool_name: str) -> dict[str, Rule]:
    return _RULES.get(tool_name, {})


def check_rules(
    tool_name: str,
    arguments: dict[str, Any],
    defaults: Optional[dict[str, Any]] = None,
) -> Optional[dict[str, Any]]:
    """Validate provided arguments against the registered rules."""
    rules = _RULES.get(tool_name) or {}
    defaults = defaults or {}
    for key, value in arguments.items():
        if key in rules or value is None:
            continue
        generic = _generic_rule(key, value, defaults.get(key))
        if generic is None:
            continue
        error = generic.validate(key, value)
        if error:
            return error
    for key, rule in rules.items():
        present = key in arguments
        if not present:
            if isinstance(rule, Required):
                return _required_error(key, "", "a value")
            continue
        value = arguments[key]
        if value is None and not isinstance(rule, Required):
            continue
        error = rule.validate(key, value)
        if error:
            return error
    return None


def clear_rules() -> None:
    _RULES.clear()


def rule_names() -> Iterable[str]:
    return tuple(_RULES)
