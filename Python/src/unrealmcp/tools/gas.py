from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import (
    WRITE_TIMEOUT as _WRITE_TIMEOUT,
    apply_row_fields as _apply_row_fields,
    error_response as _error,
    instance_params as _instance_params,
    unwrap as _unwrap,
    validate_item_keys as _validate_item_keys,
    validate_world as _validate_world,
)

_COMPONENT_FIELDS = (
    "name",
    "class",
    "path",
    "owner",
    "owner_label",
    "owner_class",
    "owner_path",
    "attribute_sets",
    "abilities",
    "active_abilities",
    "effects",
    "tags",
)
_ABILITY_FIELDS = (
    "index",
    "handle",
    "ability",
    "ability_name",
    "level",
    "input_id",
    "source_object",
    "active_count",
    "is_active",
    "instancing",
    "net_execution",
    "dynamic_tags",
    "cooldown_remaining",
    "cooldown_duration",
    "can_activate",
    "activation_failure_tags",
)
_EFFECT_FIELDS = (
    "index",
    "handle",
    "effect",
    "effect_path",
    "stack_count",
    "level",
    "duration",
    "period",
    "remaining",
    "start_time",
    "end_time",
    "inhibited",
    "granted_tags",
    "modifiers",
)
_ATTRIBUTE_FIELDS = ("set", "set_class", "attribute", "base", "current", "delta", "modified")
_TAG_FIELDS = ("tag", "count")


def _precheck(world: str, pie_instance: Optional[int], level: str = "") -> dict[str, Any] | None:
    invalid = _validate_world(world, pie_instance)
    if invalid is not None:
        return invalid
    if level and world == "pie":
        return _error(
            "InvalidRequest", "level is not accepted with world=pie", {"parameter": "level"}
        )
    return None


def _params(
    target: str,
    property_path: str,
    level: str,
    world: str,
    pie_instance: Optional[int],
    **extra: Any,
) -> dict[str, Any]:
    params: dict[str, Any] = {"target": target, "world": world}
    if property_path:
        params["property_path"] = property_path
    if level and world == "editor":
        params["level"] = level
    params.update(extra)
    if world == "pie":
        params.update(_instance_params(pie_instance))
    return params


def _handle_params(handle: Optional[int], index: Optional[int]) -> dict[str, Any] | None:
    if (handle is None) == (index is None):
        return _error(
            "InvalidRequest", "pass exactly one of handle or index", {"allowed": ["handle", "index"]}
        )
    return {"handle" if handle is not None else "index": handle if handle is not None else index}


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def gas_list_components(
        offset: int = 0,
        limit: int = 50,
        max_objects: int = 2000,
        max_seconds: float = 10.0,
        fields: list[str] | None = None,
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List GameplayAbilitySystem components loaded in a world.

        Requires the stock GameplayAbilities plugin objects (UAbilitySystemComponent); custom
        ability system implementations are not covered and return total=0. Each row
        has name, class, path, owner, owner_label, owner_class, owner_path, via, attribute_sets,
        active_abilities, effects, and tags. Rows are sorted by object path and paged by
        offset/limit (limit=0 returns the rest). max_objects and max_seconds stop the scan early
        and set scan_truncated plus stopped_reason (objects, time, cancelled); max_seconds=0 stops
        at the first component, which makes the time budget testable; total is a lower bound
        unless total_exact is true. scanned_objects and elapsed_ms describe the scan.
        world is editor (default) or pie; pie_instance selects one play world.
        """
        invalid = _precheck(world, pie_instance)
        if invalid is not None:
            return invalid
        params: dict[str, Any] = {
            "world": world,
            "offset": offset,
            "limit": limit,
            "max_objects": max_objects,
            "max_seconds": max_seconds,
        }
        if fields is not None:
            params["fields"] = fields
        if world == "pie":
            params.update(_instance_params(pie_instance))
        payload = _unwrap(client.call(messages.GAS_LIST_COMPONENTS, params))
        if isinstance(payload, dict) and "error" not in payload:
            invalid = _apply_row_fields(
                payload, "components", fields, allowed=_COMPONENT_FIELDS
            )
            if invalid is not None:
                return invalid
        return payload

    @mcp.tool()
    def gas_get_component(
        target: str,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Describe one ability system component reachable from an actor or object.

        target is an actor name/label or a full /Game object path. Without property_path the
        actor's IAbilitySystemInterface or its UAbilitySystemComponent component is used; with
        property_path the final object of the dotted path must be the component or expose the
        interface (for example AbilitySystemComponent). Returns the component identity, has_actor_info,
        actor_info (owner_actor, avatar_actor, is_authoritative), is_authoritative, attribute_sets
        (name, class, attribute_count), abilities, active_abilities, effects, and tags.
        Errors: ActorNotFound, ObjectNotFound, PathSegmentNotFound, AbilitySystemNotFound,
        NotAbilitySystemComponent. world is editor (default) or pie.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.GAS_GET_COMPONENT,
                _params(target, property_path, level, world, pie_instance),
            )
        )

    @mcp.tool()
    def gas_list_abilities(
        target: str,
        property_path: str = "",
        include_activation: bool = False,
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List the ability specs granted to a component.

        Rows carry index, handle, ability, ability_name, level, input_id, source_object,
        active_count, is_active, instancing, net_execution, dynamic_tags, cooldown_remaining, and
        cooldown_duration (both null until the component has an owner and avatar). include_activation
        adds can_activate and activation_failure_tags. handle is the engine's single-integer
        FGameplayAbilitySpecHandle; index is the position in the granted list, in component order.
        Rows are paged by offset/limit (limit=0 returns the rest) and support fields projection.
        Target selection matches gas_get_component.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            offset=offset,
            limit=limit,
            include_activation=include_activation,
        )
        if fields is not None:
            params["fields"] = fields
        payload = _unwrap(client.call(messages.GAS_LIST_ABILITIES, params))
        if isinstance(payload, dict) and "error" not in payload:
            invalid = _apply_row_fields(payload, "abilities", fields, allowed=_ABILITY_FIELDS)
            if invalid is not None:
                return invalid
        return payload

    @mcp.tool()
    def gas_give_ability(
        target: str,
        ability: str,
        ability_level: int = 1,
        input_id: int = -1,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Grant a GameplayAbility to a component (debug write).

        ability is a class path (/Script/GameplayAbilities.GameplayAbility or a Blueprint class).
        The class must be a non-abstract UGameplayAbility. Because GiveAbility contains an engine
        check(), the call returns NotAuthoritative instead of running on a simulated proxy, and
        EditorInPlay when world=editor while a play session is active. Returns granted, handle,
        the new ability row, and abilities_before/after.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        if not ability:
            return _error("InvalidRequest", "ability is required", {"parameter": "ability"})
        if ability_level < 1:
            return _error(
                "InvalidRequest", "ability_level must be at least 1", {"parameter": "ability_level"}
            )
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            ability=ability,
            ability_level=ability_level,
            input_id=input_id,
        )
        return _unwrap(client.call(messages.GAS_GIVE_ABILITY, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_clear_ability(
        target: str,
        handle: Optional[int] = None,
        index: Optional[int] = None,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Remove one granted ability by handle or index (debug write).

        Pass exactly one of handle or index. An active instance is ended as part of the removal.
        Returns cleared, the removed ability row, and abilities_before/after. Errors: InvalidRequest,
        AbilityNotFound, NotAuthoritative, EditorInPlay.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        selector = _handle_params(handle, index)
        if "error" in selector:
            return selector
        params = _params(target, property_path, level, world, pie_instance, **selector)
        return _unwrap(client.call(messages.GAS_CLEAR_ABILITY, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_clear_all_abilities(
        target: str,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Remove every granted ability from a component (debug write).

        Returns cleared_count and abilities_after. Errors: NotAuthoritative, EditorInPlay.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.GAS_CLEAR_ALL_ABILITIES,
                _params(target, property_path, level, world, pie_instance),
                timeout=_WRITE_TIMEOUT,
            )
        )

    @mcp.tool()
    def gas_activate_ability(
        target: str,
        handle: Optional[int] = None,
        index: Optional[int] = None,
        allow_remote: bool = False,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Activate a granted ability by handle or index (debug write).

        The component needs an owner and avatar; otherwise NotInitialized is returned with a hint
        to call gas_init_actor_info first. allow_remote mirrors TryActivateAbility's remote flag.
        Returns activated, active_count_before/after, and the ability row.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        selector = _handle_params(handle, index)
        if "error" in selector:
            return selector
        params = _params(
            target, property_path, level, world, pie_instance, allow_remote=allow_remote, **selector
        )
        return _unwrap(client.call(messages.GAS_ACTIVATE_ABILITY, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_cancel_ability(
        target: str,
        handle: Optional[int] = None,
        index: Optional[int] = None,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Cancel an active ability instance by handle or index (debug write).

        Returns was_active, cancelled, and the ability row after cancellation.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        selector = _handle_params(handle, index)
        if "error" in selector:
            return selector
        params = _params(target, property_path, level, world, pie_instance, **selector)
        return _unwrap(client.call(messages.GAS_CANCEL_ABILITY, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_list_effects(
        target: str,
        property_path: str = "",
        include_modifiers: bool = False,
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List the gameplay effects currently active on a component.

        Rows carry index, handle, effect, effect_path, stack_count, level, duration, period,
        remaining, start_time, end_time, inhibited, and granted_tags; include_modifiers adds the
        modifier list (attribute, op, magnitude). remaining is relative to the returned world_time.
        Instant effects never appear here. Rows are paged by offset/limit (limit=0 returns the
        rest) and support fields.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            offset=offset,
            limit=limit,
            include_modifiers=include_modifiers,
        )
        if fields is not None:
            params["fields"] = fields
        payload = _unwrap(client.call(messages.GAS_LIST_EFFECTS, params))
        if isinstance(payload, dict) and "error" not in payload:
            invalid = _apply_row_fields(payload, "effects", fields, allowed=_EFFECT_FIELDS)
            if invalid is not None:
                return invalid
        return payload

    @mcp.tool()
    def gas_apply_effect(
        target: str,
        effect: str,
        effect_level: float = 1.0,
        stacks: int = 1,
        duration: Optional[float] = None,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Apply a GameplayEffect to a component (debug write).

        effect is a class path; the class must derive from UGameplayEffect. An Instant effect runs
        and is not added to the active list (handle is null). duration > 0 applies a transient
        HasDuration definition built from the class CDO instead of the asset, so a temporary debug
        effect can be produced without authoring a GameplayEffect asset; transient_definition is
        true in that case and nothing is saved. Returns applied, instant, handle, effects_before/after,
        and the active effect row when the effect is ongoing.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        if not effect:
            return _error("InvalidRequest", "effect is required", {"parameter": "effect"})
        if stacks < 1:
            return _error("InvalidRequest", "stacks must be >= 1", {"parameter": "stacks"})
        if duration is not None and duration <= 0:
            return _error(
                "InvalidRequest", "duration must be greater than zero", {"parameter": "duration"}
            )
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            effect=effect,
            effect_level=effect_level,
            stacks=stacks,
        )
        if duration is not None:
            params["duration"] = duration
        return _unwrap(client.call(messages.GAS_APPLY_EFFECT, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_remove_effects(
        target: str,
        handle: Optional[int] = None,
        handles: Optional[list[int]] = None,
        effect: str = "",
        all: bool = False,
        stacks_to_remove: int = -1,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Remove active gameplay effects by handle, handle list, class, or everything.

        Pass exactly one selector: handle, handles, effect (class path, suffix match), or all=true.
        stacks_to_remove is forwarded to RemoveActiveGameplayEffect (-1 removes the effect).
        Returns removed, missing (handles that were not active), and effects_before/after.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        selectors = sum(
            (handle is not None, bool(handles), bool(effect), bool(all))
        )
        if selectors != 1:
            return _error(
                "InvalidRequest",
                "pass exactly one of handle, handles, effect, or all=true",
                {"allowed": ["handle", "handles", "effect", "all"]},
            )
        # The tool parameter "all" shadows the builtin, so validate handles with a loop.
        for item in handles or []:
            if not isinstance(item, int) or isinstance(item, bool):
                return _error(
                    "InvalidRequest", "handles entries must be integers", {"parameter": "handles"}
                )
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            stacks_to_remove=stacks_to_remove,
        )
        if handle is not None:
            params["handle"] = handle
        if handles:
            params["handles"] = handles
        if effect:
            params["effect"] = effect
        if all:
            params["all"] = True
        return _unwrap(client.call(messages.GAS_REMOVE_EFFECTS, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_get_attributes(
        target: str,
        attribute_set: str = "",
        attribute: str = "",
        offset: int = 0,
        limit: int = 200,
        fields: list[str] | None = None,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List the attributes of every attribute set spawned on a component.

        Rows carry set, set_class, attribute, base, current, delta (current - base), and modified.
        Both GameplayAttributeData attributes and plain float attributes are listed; filter with
        attribute_set and attribute (substring or wildcard). sets describes each set and its
        attribute count (a bounded list, not paged). Rows are paged by offset/limit (limit=0
        returns the rest) and support fields projection.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            offset=offset,
            limit=limit,
        )
        if attribute_set:
            params["attribute_set"] = attribute_set
        if attribute:
            params["attribute"] = attribute
        if fields is not None:
            params["fields"] = fields
        payload = _unwrap(client.call(messages.GAS_GET_ATTRIBUTES, params))
        if isinstance(payload, dict) and "error" not in payload:
            invalid = _apply_row_fields(payload, "attributes", fields, allowed=_ATTRIBUTE_FIELDS)
            if invalid is not None:
                return invalid
        return payload

    @mcp.tool()
    def gas_set_attribute(
        target: str,
        attribute: str,
        value: float,
        attribute_set: str = "",
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Set the base value of one attribute (debug write).

        attribute is a property name (Health) or a qualified set.attribute; attribute_set narrows
        the search when several sets declare the same name. Only the base value is written; the
        current value follows from active modifiers. Returns base_before/after,
        current_before/after, and the attribute row. Errors: AttributeNotFound,
        AttributeAmbiguous, InvalidRequest, EditorInPlay.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        if not attribute:
            return _error("InvalidRequest", "attribute is required", {"parameter": "attribute"})
        params = _params(
            target,
            property_path,
            level,
            world,
            pie_instance,
            attribute=attribute,
            value=value,
        )
        if attribute_set:
            params["attribute_set"] = attribute_set
        return _unwrap(client.call(messages.GAS_SET_ATTRIBUTE, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_get_tags(
        target: str,
        tag: str = "",
        offset: int = 0,
        limit: int = 200,
        fields: list[str] | None = None,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List the gameplay tags owned by a component with their counts.

        Rows carry tag and count. tag filters by substring or wildcard. Loose tags added through
        gas_set_tags are included. Rows are paged by offset/limit (limit=0 returns the rest) and
        support fields projection.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        params = _params(
            target, property_path, level, world, pie_instance, offset=offset, limit=limit
        )
        if tag:
            params["tag"] = tag
        if fields is not None:
            params["fields"] = fields
        payload = _unwrap(client.call(messages.GAS_GET_TAGS, params))
        if isinstance(payload, dict) and "error" not in payload:
            invalid = _apply_row_fields(payload, "tags", fields, allowed=_TAG_FIELDS)
            if invalid is not None:
                return invalid
        return payload

    @mcp.tool()
    def gas_set_tags(
        target: str,
        add: Optional[list[str]] = None,
        remove: Optional[list[str]] = None,
        counts: Optional[list[dict[str, Any]]] = None,
        count: int = 1,
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Add, remove, or force the loose gameplay tag counts of a component (debug write).

        add and remove take tag names with count (default 1). counts takes {tag, count} objects
        and sets the absolute count; those are applied first, then add, then remove. Every tag
        must already be registered or TagNotFound lists candidates. Returns applied rows
        (tag, action, count_before, count_after) and the full owned tag list afterwards.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        if not add and not remove and not counts:
            return _error(
                "InvalidRequest", "pass at least one of add, remove, or counts"
            )
        if count < 0:
            return _error(
                "InvalidRequest", "count must not be negative", {"parameter": "count"}
            )
        if counts:
            invalid = _validate_item_keys(counts, ["tag", "count"])
            if invalid is not None:
                return invalid
            for entry in counts:
                if not isinstance(entry.get("tag"), str) or not entry.get("tag"):
                    return _error(
                        "InvalidRequest",
                        "counts entries require a non-empty tag string",
                        {"parameter": "counts", "field": "tag"},
                    )
                amount = entry.get("count")
                if not isinstance(amount, (int, float)) or isinstance(amount, bool) or amount < 0:
                    return _error(
                        "InvalidRequest",
                        "counts entries require a non-negative numeric count",
                        {"parameter": "counts", "field": "count"},
                    )
        params = _params(
            target, property_path, level, world, pie_instance, count=count
        )
        if add:
            params["add"] = add
        if remove:
            params["remove"] = remove
        if counts:
            params["counts"] = counts
        return _unwrap(client.call(messages.GAS_SET_TAGS, params, timeout=_WRITE_TIMEOUT))

    @mcp.tool()
    def gas_init_actor_info(
        target: str,
        owner: str = "",
        avatar: str = "",
        property_path: str = "",
        level: str = "",
        world: str = "editor",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Re-run InitAbilityActorInfo for a component (debug write).

        owner and avatar are actor names/labels in the same world; omitted values keep the current
        owner/avatar, falling back to the component's owning actor. Components created as actor
        subobjects are already initialized, so this is for components whose owner or avatar is a
        different actor. Returns owner_actor, avatar_actor, previous_owner, previous_avatar,
        has_actor_info, and changed.
        """
        invalid = _precheck(world, pie_instance, level)
        if invalid is not None:
            return invalid
        params = _params(target, property_path, level, world, pie_instance)
        if owner:
            params["owner"] = owner
        if avatar:
            params["avatar"] = avatar
        return _unwrap(client.call(messages.GAS_INIT_ACTOR_INFO, params, timeout=_WRITE_TIMEOUT))
