from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import (
    WRITE_TIMEOUT,
    batch_precheck as _batch_precheck,
    unwrap as _unwrap,
    validate_item_keys as _validate_item_keys,
    with_optionals,
)

_BLACKBOARD_KEY_ITEM_KEYS = (
    "name",
    "key_type",
    "base_class",
    "enum_name",
    "enum_asset",
    "description",
    "category",
    "instance_synced",
)

_BLACKBOARD_BUILD_KEY_ITEM_KEYS = _BLACKBOARD_KEY_ITEM_KEYS + (
    "type",
    "type_class",
    "inherited",
)

_BLACKBOARD_SET_KEY_ITEM_KEYS = (
    "name",
    "new_name",
    "key_type",
    "base_class",
    "enum_name",
    "enum_asset",
    "description",
    "category",
    "instance_synced",
)


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def blackboard_create(
        path: str,
        keys: Optional[list[dict[str, Any]]] = None,
        parent: str = "",
        include_self: bool = True,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Blackboard Data asset with optional keys and a parent blackboard.

        path: package path such as /Game/AI/BB_Guard.
        keys: up to 100 entries; each is {name, key_type, base_class?, enum_name?,
        enum_asset?, description?, category?, instance_synced?}. key_type accepts the
        aliases bool, int, float, string, name, vector, rotator, object, class, enum,
        native_enum or a UBlackboardKeyType class path.
        include_self: when true (default) the engine-generated SelfActor key is kept;
        pass false to remove it.
        Errors: InvalidRequest, InvalidPath, AssetExists, AssetNotFound, NotBlackboard,
        UnknownKeyType, KeyExists, InheritedKeyExists, EditorInPlay, CreateFailed, SaveFailed.
        """
        params: dict[str, Any] = {
            "path": path,
            "parent": parent,
            "include_self": include_self,
            "save": save,
        }
        if keys is not None:
            precheck = _batch_precheck(keys, 100, "keys")
            if precheck is not None:
                return precheck
            invalid = _validate_item_keys(keys, _BLACKBOARD_KEY_ITEM_KEYS)
            if invalid is not None:
                return invalid
            params["keys"] = keys
        return _unwrap(client.call(messages.BLACKBOARD_CREATE, params, timeout=timeout))

    @mcp.tool()
    def blackboard_get_info(
        path: str,
        max_trees: int = 50,
        max_seconds: float = 1.0,
    ) -> dict[str, Any]:
        """Get a Blackboard Data asset's keys summary, parent, validity, issues, and referencing trees.

        Returns key_count, own_key_count, inherited_key_count, first_key_id, valid,
        synchronized, issues (missing_key_type, duplicate_key, invalid_key_enum,
        unknown_enum, parent_key_conflict; each with severity), and referenced_by (tree
        paths). max_trees (1-5000) and max_seconds (0.1-10) bound the loaded-tree scan;
        referenced_by_truncated / referenced_by_stopped_reason / referenced_by_scanned_trees
        / referenced_by_elapsed_ms describe it. Errors: AssetNotFound, NotBlackboard.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_GET_INFO,
                {"path": path, "max_trees": max_trees, "max_seconds": max_seconds},
            )
        )

    @mcp.tool()
    def blackboard_list_keys(
        path: str,
        include_inherited: bool = True,
        name_contains: str = "",
        offset: int = 0,
        limit: int = 100,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List blackboard keys with stable key ids, order, and type parameters.

        Each row has id, name, type, type_class, display_name, description, category,
        instance_synced, inherited, plus base_class / enum_name / enum_asset when the
        key type defines them. Rows are sorted by key id (parent keys first) and paged
        by offset/limit (limit 0 returns all, max 1000). fields projects the row keys.
        Errors: AssetNotFound, NotBlackboard, InvalidRequest.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_LIST_KEYS,
                with_optionals(
                    {
                        "path": path,
                        "include_inherited": include_inherited,
                        "name_contains": name_contains,
                        "offset": offset,
                        "limit": limit,
                    },
                    fields=fields,
                ),
            )
        )

    @mcp.tool()
    def blackboard_list_key_types(
        max_classes: int = 500, max_seconds: float = 2.0
    ) -> dict[str, Any]:
        """List instantiable Blackboard key type classes and the parameters each accepts.

        Each row has type (alias), class, display_name, deprecated, and params
        (base_class, enum_name, enum_asset). Use these aliases with blackboard_create
        and blackboard_add_key. max_classes (1-5000) and max_seconds (0-30, 0 stops on the
        first class check) bound the class-registry scan; stopped_reason, scan_truncated,
        total_exact, scanned_classes, and elapsed_ms describe the result.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_LIST_KEY_TYPES,
                {"max_classes": max_classes, "max_seconds": max_seconds},
            )
        )

    @mcp.tool()
    def blackboard_add_key(
        path: str,
        name: str,
        key_type: str,
        base_class: str = "",
        enum_name: str = "",
        enum_asset: str = "",
        description: str = "",
        category: str = "",
        instance_synced: bool = False,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add one key to a Blackboard Data asset and return the stored key row.

        base_class applies to object/class key types; enum_name applies to native_enum
        (C++ enum name); enum_asset applies to enum (UEnum asset path). Keys are appended,
        so existing key ids never move.
        Errors: AssetNotFound, NotBlackboard, KeyExists, InheritedKeyExists,
        UnknownKeyType, InvalidRequest, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_ADD_KEY,
                {
                    "path": path,
                    "name": name,
                    "key_type": key_type,
                    "base_class": base_class,
                    "enum_name": enum_name,
                    "enum_asset": enum_asset,
                    "description": description,
                    "category": category,
                    "instance_synced": instance_synced,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_set_key(
        path: str,
        name: str,
        new_name: str = "",
        key_type: str = "",
        base_class: str = "",
        enum_name: str = "",
        enum_asset: str = "",
        description: Optional[str] = None,
        category: Optional[str] = None,
        instance_synced: Optional[bool] = None,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Update a key's name, type, type parameters, description, category, or sync flag.

        Only own keys can be edited; inherited keys return InheritedKey. Renaming keeps
        the key id, so existing selectors keep pointing at the same entry. Changing the
        type replaces the UBlackboardKeyType instance and clears its old parameters
        unless new parameters are supplied.
        Errors: KeyNotFound, KeyExists, InheritedKey, UnknownKeyType, InvalidRequest,
        EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_SET_KEY,
                with_optionals(
                    {
                        "path": path,
                        "name": name,
                        "new_name": new_name,
                        "key_type": key_type,
                        "base_class": base_class,
                        "enum_name": enum_name,
                        "enum_asset": enum_asset,
                        "save": save,
                    },
                    description=description,
                    category=category,
                    instance_synced=instance_synced,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_remove_key(
        path: str,
        name: str,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove an own key from a Blackboard Data asset.

        Removing a key shifts the ids of later own keys; inherited keys cannot be removed.
        referenced_by lists trees that resolve to this blackboard so callers can re-run
        behavior tree validation afterwards.
        Errors: KeyNotFound, InheritedKey, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_REMOVE_KEY,
                {"path": path, "name": name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_set_parent(
        path: str,
        parent: str = "",
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set or clear the parent blackboard and report duplicate key names.

        Empty parent clears the parent. Cycles are rejected with ParentCycle. After a
        change, inherited key ids shift, so validate referencing trees.
        Errors: AssetNotFound, NotBlackboard, ParentCycle, EditorInPlay, CheckoutFailed,
        SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_SET_PARENT,
                {"path": path, "parent": parent, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_add_keys_many(
        path: str,
        keys: list[dict[str, Any]],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add up to 100 keys in one call and refresh key ids/propagation once.

        Each entry matches blackboard_add_key ({name, key_type, base_class?, enum_name?,
        enum_asset?, description?, category?, instance_synced?}). Successful entries are
        kept when others fail, but the asset is saved only when every entry succeeds; a
        partial batch returns ok=false, partial=true, saved=false, and stays dirty. items
        rows carry index, ok, input, and either key or error; the envelope also has total,
        count, failed, failed_count, succeeded, keys_added, and key_count.
        Errors: InvalidRequest, TooManyItems, EditorInPlay, CheckoutFailed.
        """
        precheck = _batch_precheck(keys, 100, "keys")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(keys, _BLACKBOARD_KEY_ITEM_KEYS)
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BLACKBOARD_ADD_KEYS_MANY,
                {"path": path, "keys": keys, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_export(
        path: str,
        include_inherited: bool = False,
        max_keys: int = 0,
    ) -> dict[str, Any]:
        """Export blackboard keys as the spec accepted by blackboard_build.

        Returns schema_version (1), parent, key_count, own_key_count, keys_total, count,
        truncated, and keys. Each key row has name, key_type (or type_class for custom key
        types), base_class?, enum_name?, enum_asset?, description, category,
        instance_synced, and inherited. By default only own keys are exported so the
        result round-trips through blackboard_build; include_inherited adds parent rows
        for inspection. max_keys limits the returned rows (0 = all, max 1000) and sets
        truncated when rows are omitted.
        Errors: AssetNotFound, NotBlackboard.
        """
        return _unwrap(
            client.call(
                messages.BLACKBOARD_EXPORT,
                {"path": path, "include_inherited": include_inherited, "max_keys": max_keys},
            )
        )

    @mcp.tool()
    def blackboard_build(
        path: str,
        keys: list[dict[str, Any]],
        parent: Optional[str] = None,
        replace: bool = False,
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Build or replace a blackboard's own keys from an exported key spec.

        keys is a non-empty list of {name, key_type (or type_class), base_class?,
        enum_name?, enum_asset?, description?, category?, instance_synced?}. At most 500
        keys. With replace=false existing key names are rejected; replace=true removes
        every own key first and keeps inherited keys. parent omitted keeps the current
        parent, an empty string clears it, and a path sets a new one. The whole spec is
        validated before checkout, so a bad key leaves the asset unchanged. Rows with
        inherited=true are rejected; export without include_inherited for a build spec.
        Errors: InvalidRequest, TooManyItems, AssetNotFound, NotBlackboard,
        UnknownKeyType, KeyExists, InheritedKeyExists, ParentCycle, EditorInPlay,
        CheckoutFailed, SaveFailed.
        """
        precheck = _batch_precheck(keys, 500, "keys")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(keys, _BLACKBOARD_BUILD_KEY_ITEM_KEYS)
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BLACKBOARD_BUILD,
                with_optionals(
                    {"path": path, "keys": keys, "replace": replace, "save": save},
                    parent=parent,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_set_keys_many(
        path: str,
        keys: list[dict[str, Any]],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Update up to 50 existing own keys in one call.

        Each entry is {name, new_name?, key_type?, base_class?, enum_name?, enum_asset?,
        description?, category?, instance_synced?}. Successful entries are applied even
        when others fail, but the asset is saved only when every entry succeeds; a partial
        batch returns ok=false, partial=true, saved=false, and keeps the asset dirty. Rows
        carry index, ok, input, and either key or error.
        Errors: InvalidRequest, TooManyItems, KeyNotFound, InheritedKey, KeyExists,
        UnknownKeyType, EditorInPlay, CheckoutFailed, SaveFailed.
        """
        precheck = _batch_precheck(keys, 50, "keys")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(keys, _BLACKBOARD_SET_KEY_ITEM_KEYS)
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.BLACKBOARD_SET_KEYS_MANY,
                {"path": path, "keys": keys, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def blackboard_remove_keys_many(
        path: str,
        names: list[str],
        save: bool = True,
        timeout: float = WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove up to 100 own keys in one checkout/save.

        Every name must exist and be an own key; any missing or inherited name removes
        nothing. Keys are deleted by descending id so remaining ids stay stable. The
        envelope reports ok, total, count, failed, failed_count, succeeded, partial,
        removed_count, key_count, own_key_count, and inherited_key_count; removed rows
        carry name and id in input order.
        Errors: InvalidRequest, TooManyItems, KeyNotFound, InheritedKey, EditorInPlay,
        CheckoutFailed, SaveFailed.
        """
        precheck = _batch_precheck(names, 100, "names")
        if precheck is not None:
            return precheck
        return _unwrap(
            client.call(
                messages.BLACKBOARD_REMOVE_KEYS_MANY,
                {"path": path, "names": names, "save": save},
                timeout=timeout,
            )
        )
