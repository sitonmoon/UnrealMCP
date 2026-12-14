from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import batch_precheck as _batch_precheck, call_many as _call_many, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result, WRITE_TIMEOUT_SHORT as _WRITE_TIMEOUT


_RECOMPILE_TIMEOUT = 180.0


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def mpc_create(
        path: str,
        parameters: Optional[list[dict[str, Any]]] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Material Parameter Collection.

        parameters items have name, type (scalar or vector), and an optional value. Scalar default is 0; vector
        default is 0,0,0,0 and omitted a or w is 1. Names are shared across both types and compared
        case-insensitively; each type allows at most 1024 entries. The asset is saved and marked for add;
        save=false leaves it dirty. Adding parameters recompiles loaded materials that use the collection and
        leaves them dirty. AssetExists, ParameterExists, TooManyParameters, TypeMismatch, CreateFailed, and
        SaveFailed are reported.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                messages.MPC_CREATE,
                _with_optionals(params, parameters=parameters),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def mpc_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Material Parameter Collection info payloads.

        Each path matches the info fields of mpc_list_parameters. The envelope has ok, total,
        count, failed, and items with index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.MPC_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def mpc_list_parameters(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List scalar parameters, then vector parameters.

        Each item has name, type (scalar or vector), id, index, and value.
        id is a hyphenated guid. index is the index in that type's array.
        A scalar value is a number. A vector value is {r, g, b, a}.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset,
        limit, count, and truncated. The result also has path, scalar_count, vector_count, and
        state_id.
        NotMaterialParameterCollection means the asset is not a Material Parameter Collection.
        """
        return _unwrap(
            client.call(
                messages.MPC_LIST_PARAMETERS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def mpc_set_parameters_many(
        path: str,
        parameters: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set 1 to 20 default parameter values on one Material Parameter Collection.

        Each item has name and value, matching mpc_set_parameter. Items are applied with save
        disabled, then the collection is saved once when every item succeeded and save is true.
        Every entry has index, ok, input, and either result or error. Any failure leaves saved
        false and the collection dirty.
        """
        precheck = _batch_precheck(parameters, 20, "parameters")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(parameters, ("name", "value"))
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(parameters):
            response = client.call(
                messages.MPC_SET_PARAMETER,
                {
                    "path": path,
                    "name": item.get("name", ""),
                    "value": item.get("value"),
                    "save": False,
                },
                timeout=timeout,
            )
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
            response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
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
    def mpc_add_parameter(
        path: str,
        name: str,
        type: str,
        value: Optional[Any] = None,
        save: bool = True,
        timeout: float = _RECOMPILE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add one scalar or vector parameter.

        type is scalar or vector; names are shared across both types and compared case-insensitively. An omitted
        scalar value is 0 and an omitted vector value is 0,0,0,0 (omitted a/w is 1). The parameter is appended
        with a new guid. Loaded materials that use this collection are recompiled and left dirty; this tool does
        not save them. ParameterExists, TooManyParameters, TypeMismatch, NotMaterialParameterCollection,
        AssetNotFound, CheckoutFailed, and SaveFailed are reported.
        """
        params: dict[str, Any] = {"path": path, "name": name, "type": type, "save": save}
        return _unwrap(
            client.call(
                messages.MPC_ADD_PARAMETER,
                _with_optionals(params, value=value),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def mpc_rename_parameter(
        path: str,
        name: str,
        new_name: str,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename one parameter and keep its guid.

        Material Collection Parameter nodes that store the guid keep pointing at this parameter.
        Blueprint references that use the name do not follow the rename.
        new_name uses the same shared, case-insensitive name space. The same name returns InvalidRequest.
        ParameterExists means new_name is already used.
        Renaming does not change the parameter count, so referencing materials are not recompiled.
        InvalidRequest, ParameterNotFound, ParameterExists, NotMaterialParameterCollection, AssetNotFound, CheckoutFailed, and SaveFailed are returned on failure.
                
        """
        return _unwrap(
            client.call(
                messages.MPC_RENAME_PARAMETER,
                {"path": path, "name": name, "new_name": new_name, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def mpc_remove_parameter(
        path: str,
        name: str,
        save: bool = True,
        timeout: float = _RECOMPILE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one parameter by name.

        The result has path, name, and type.
        Removing a parameter recompiles loaded materials that reference this collection and marks those packages dirty. This tool does not save them.
        A name that exists as both a scalar and a vector returns InvalidRequest.
        InvalidRequest, ParameterNotFound, NotMaterialParameterCollection, AssetNotFound, CheckoutFailed, and SaveFailed are returned on failure.
                
        """
        return _unwrap(
            client.call(
                messages.MPC_REMOVE_PARAMETER,
                {"path": path, "name": name, "save": save},
                timeout=timeout,
            )
        )
