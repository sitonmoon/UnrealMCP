from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, write_batch_result as _write_batch_result

_INPUT_ITEM_KEYS = ("name", "key", "shift", "ctrl", "alt", "cmd")


def _validate_input_items(items: list[dict[str, Any]]) -> dict[str, Any] | None:
    invalid = _validate_item_keys(items, _INPUT_ITEM_KEYS)
    if invalid is not None:
        return invalid
    for index, item in enumerate(items):
        for flag in ("shift", "ctrl", "alt", "cmd"):
            if not isinstance(item.get(flag, False), bool):
                return _error(
                    "InvalidRequest",
                    f"items[{index}].{flag} must be a bool",
                    {"index": index, "parameter": flag, "allowed": ["true", "false"]},
                )
    return None


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def input_list_actions(offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List project Action Mappings from the input settings.

        Each action has name and mappings. A mapping has key, shift, ctrl, alt, and cmd.
        Speech mappings are omitted. offset/limit page the action names (limit 0 = all, max
        2000); count is the page size and total is the full action count. The nested mappings
        are not paged. Names compare as FName and are case-insensitive.
        Place an Input Action node with blueprint_add_input_action.
        """
        return _unwrap(
            client.call(
                messages.INPUT_LIST_ACTIONS, {"offset": offset, "limit": limit}
            )
        )

    @mcp.tool()
    def input_list_axes(offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List project Axis Mappings from the input settings.

        Each axis has name and mappings. A mapping has key and scale. offset/limit page the
        axis names (limit 0 = all, max 2000); count is the page size and total is the full
        axis count. The nested mappings are not paged.
        Place an Input Axis node with blueprint_add_input_axis.
        """
        return _unwrap(
            client.call(messages.INPUT_LIST_AXES, {"offset": offset, "limit": limit})
        )

    @mcp.tool()
    def input_save(timeout: float = 180.0) -> dict[str, Any]:
        """Save the current Action and Axis mappings to Config/DefaultInput.ini.

        Checks out the file when source control is available. Returns path and saved.
        CheckoutFailed and SaveFailed are reported.
        """
        return _unwrap(client.call(messages.INPUT_SAVE, timeout=timeout))

    @mcp.tool()
    def input_add_actions_many(
        items: list[dict[str, Any]],
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Add 1 to 20 Action Mapping chords and save once.

        Each item matches input_add_action (name, key, and optional shift/ctrl/alt/cmd). Items are
        applied with save disabled, then input_save runs once when every item succeeded and save is
        true. Every entry has index, ok, input, and either result or error. Any failure leaves
        saved false; successful items stay in the editor session until a later save.
        """
        if not items:
            return _error("InvalidRequest", "items must not be empty")
        if len(items) > 20:
            return _error(
                "TooManyItems",
                "items has more than 20 entries",
                {"max_items": 20, "got": len(items)},
            )
        invalid = _validate_input_items(items)
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(items):
            params: dict[str, Any] = {
                "name": item.get("name", ""),
                "key": item.get("key", ""),
                "shift": item.get("shift", False),
                "ctrl": item.get("ctrl", False),
                "alt": item.get("alt", False),
                "cmd": item.get("cmd", False),
                "save": False,
            }
            response = client.call(messages.INPUT_ADD_ACTION, params, timeout=timeout)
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
            else:
                failed += 1
                results.append(
                    {"index": index, "ok": False, "input": item, "error": response.get("error")}
                )

        saved = False
        save_error: dict[str, Any] | None = None
        if failed == 0 and save:
            response = client.call(messages.INPUT_SAVE, timeout=timeout)
            if response.get("ok"):
                saved = True
            else:
                save_error = response.get("error")

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results, "save_error": save_error},
        )

    @mcp.tool()
    def input_remove_actions_many(
        items: list[dict[str, Any]],
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Remove 1 to 20 Action Mapping chords and save once.

        Each item matches input_remove_action (name, key, and optional shift/ctrl/alt/cmd). Items
        are applied with save disabled, then input_save runs once when every item succeeded and save
        is true. Every entry has index, ok, input, and either result or error. Any failure leaves
        saved false; successful removals stay in the editor session until a later save.
        """
        if not items:
            return _error("InvalidRequest", "items must not be empty")
        if len(items) > 20:
            return _error(
                "TooManyItems",
                "items has more than 20 entries",
                {"max_items": 20, "got": len(items)},
            )
        invalid = _validate_input_items(items)
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(items):
            params: dict[str, Any] = {
                "name": item.get("name", ""),
                "key": item.get("key", ""),
                "shift": item.get("shift", False),
                "ctrl": item.get("ctrl", False),
                "alt": item.get("alt", False),
                "cmd": item.get("cmd", False),
                "save": False,
            }
            response = client.call(messages.INPUT_REMOVE_ACTION, params, timeout=timeout)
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
            else:
                failed += 1
                results.append(
                    {"index": index, "ok": False, "input": item, "error": response.get("error")}
                )

        saved = False
        save_error: dict[str, Any] | None = None
        if failed == 0 and save:
            response = client.call(messages.INPUT_SAVE, timeout=timeout)
            if response.get("ok"):
                saved = True
            else:
                save_error = response.get("error")

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results, "save_error": save_error},
        )

    @mcp.tool()
    def input_set_action(
        name: str,
        mappings: list[dict[str, Any]],
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace every key bound to one action.

        mappings is a list of {key, shift?, ctrl?, alt?, cmd?}. Omitted modifiers are false.
        An empty list removes the action's key mappings. A missing name with an empty list
        returns MappingNotFound. Duplicate chords return InvalidRequest.
        The whole list is validated before the settings change.
        """
        return _unwrap(
            client.call(
                messages.INPUT_SET_ACTION,
                {"name": name, "mappings": mappings, "save": save},
            )
        )

    @mcp.tool()
    def input_rename_action(name: str, new_name: str, save: bool = True) -> dict[str, Any]:
        """Rename an action's key mappings. Blueprint InputAction nodes are not updated.

        A missing name returns MappingNotFound. A new_name that already has key mappings
        returns MappingExists. The same name returns changed false and does not check out.
        """
        return _unwrap(
            client.call(
                messages.INPUT_RENAME_ACTION,
                {"name": name, "new_name": new_name, "save": save},
            )
        )

    @mcp.tool()
    def input_add_axis(
        name: str,
        key: str,
        scale: float = 1.0,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add one Axis Mapping. scale defaults to 1.

        key may be a bindable non-analog key, such as W, or a 1D analog key, such as MouseX
        or Gamepad_LeftY. Equality includes name, key, and scale. An identical mapping
        returns MappingExists.
        """
        return _unwrap(
            client.call(
                messages.INPUT_ADD_AXIS,
                {"name": name, "key": key, "scale": scale, "save": save},
            )
        )

    @mcp.tool()
    def input_remove_axis(
        name: str,
        key: str,
        scale: float = 1.0,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove one Axis Mapping. name, key, and scale must all match.

        A missing mapping returns MappingNotFound. Other scales on the same key are kept.
        """
        return _unwrap(
            client.call(
                messages.INPUT_REMOVE_AXIS,
                {"name": name, "key": key, "scale": scale, "save": save},
            )
        )

    @mcp.tool()
    def input_set_axis(
        name: str,
        mappings: list[dict[str, Any]],
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace every key bound to one axis.

        mappings is a list of {key, scale?}. Omitted scale is 1.
        An empty list removes the axis. A missing name with an empty list returns MappingNotFound.
        Duplicate name, key, and scale bindings return InvalidRequest.
        """
        return _unwrap(
            client.call(
                messages.INPUT_SET_AXIS,
                {"name": name, "mappings": mappings, "save": save},
            )
        )

    @mcp.tool()
    def input_rename_axis(name: str, new_name: str, save: bool = True) -> dict[str, Any]:
        """Rename an axis's mappings. Blueprint Input Axis nodes are not updated.

        A missing name returns MappingNotFound. A new_name that already has mappings
        returns MappingExists.
        """
        return _unwrap(
            client.call(
                messages.INPUT_RENAME_AXIS,
                {"name": name, "new_name": new_name, "save": save},
            )
        )
