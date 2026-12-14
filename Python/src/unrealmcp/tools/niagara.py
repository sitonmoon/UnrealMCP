from __future__ import annotations

import re
import time
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import asset_search_rows as _asset_search_rows, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, page_matches as _page_matches, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result, WRITE_TIMEOUT as _WRITE_TIMEOUT
from unrealmcp.tools._validation import IntRange, NumberRange, param_rules


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def niagara_create_system(
        path: str,
        template: Optional[str] = None,
        emitters: Optional[list[str]] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Niagara System.

        path: /Game/Effects/NS_Example
        template duplicates an existing Niagara System. emitters adds existing Niagara Emitter assets.
        template and emitters cannot both be set. This does not open the new-system dialog.
        compile and save default to true. save marks the new asset for add after it is written.
        compile=false, save=false leaves the package dirty in memory.
        compile waits for the system compile.
        AlreadyExists, InvalidPath, InvalidRequest, NotNiagaraSystem, NotNiagaraEmitter,
        NotNiagaraAsset, AssetNotFound, CreateFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_CREATE_SYSTEM,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    template=template,
                    emitters=emitters,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_create_emitter(
        path: str,
        template: Optional[str] = None,
        inherit: bool = False,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Niagara Emitter.

        path: /Game/Effects/NE_Example
        template copies an existing Niagara Emitter. inherit=true requires template and parents the
        new emitter to it when that asset is not a template specification; a template specification
        is duplicated instead. With no template, the emitter is created with the editor factory's
        default sprite renderer and modules.
        compile is accepted and does not compile an Emitter asset. Its scripts compile when the
        emitter is added to a System. save defaults to true and marks the new asset for add.
        AlreadyExists, InvalidPath, InvalidRequest, NotNiagaraEmitter, NotNiagaraAsset,
        AssetNotFound, CreateFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_CREATE_EMITTER,
                _with_optionals(
                    {"path": path, "inherit": inherit, "compile": compile, "save": save},
                    template=template,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_get_info(path: str) -> dict[str, Any]:
        """Read a Niagara System or Niagara Emitter.

        A System returns type system, emitter_count, parameter_count, effect_type, valid, and ready.
        An Emitter returns type emitter, parent, sim_target (cpu or gpu), unique_name, and renderer_count.
        Other assets return NotNiagaraAsset. A missing asset returns AssetNotFound.
        """
        return _unwrap(client.call(messages.NIAGARA_GET_INFO, {"path": path}))

    @mcp.tool()
    def niagara_script_get_info(
        path: str, offset: int = 0, limit: int = 200
    ) -> dict[str, Any]:
        """Read a Niagara Script: usage, version, dependencies, compile state, and parameters.

        path must be exact. Returns name, path, usage (the ENiagaraScriptUsage name such as
        ParticleSpawnScript), usage_id, description, module_usage_bitmask, deprecated,
        deprecation_message, experimental, experimental_message, suggested, category, keywords,
        library_visibility, version_major/minor/guid, provided_dependencies,
        script_meta_data, and compile_status. Compile status is the last editor compile result.
        rapid_iteration_parameters lists override values stored on the script; parameters and
        internal_parameters list the compiled VM parameter sets, and attributes lists the
        particle attributes the script touches. Every row is {name, type}. offset/limit page
        rapid_iteration_parameters and parameters (limit 0 or negative returns the 1000-row cap,
        not every row); internal_parameters
        and attributes return the first limit rows. Every array reports `<field>_total` and
        `<field>_truncated`; top-level truncated is true when any array was cut.
        NotNiagaraScript means another class; AssetNotFound means the path does not resolve.
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SCRIPT_GET_INFO,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def niagara_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Niagara System info payloads.

        Each path matches niagara_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.NIAGARA_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def niagara_list_emitters(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List emitter handles on a Niagara System.

        Each emitter has id, name, enabled, and source. source is the parent Emitter asset path, or empty.
        An Emitter asset returns NotNiagaraSystem. Other assets return NotNiagaraAsset.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.NIAGARA_LIST_EMITTERS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def niagara_add_emitter(
        path: str,
        emitter: str,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Copy an Emitter asset into a Niagara System.

        emitter is an exact Emitter asset path. name sets the handle name. A name that is already
        used gets a numeric suffix. The source Emitter asset is not modified.
        compile and save default to true.
        NotNiagaraSystem, NotNiagaraEmitter, NotNiagaraAsset, AssetNotFound, InvalidRequest,
        CreateFailed, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_EMITTER,
                _with_optionals(
                    {"path": path, "emitter": emitter, "compile": compile, "save": save},
                    name=name,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_emitter(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one emitter handle from a Niagara System.

        Pass id, name, or both. id is the hyphenated guid from niagara_list_emitters.
        When both are set they must refer to the same handle. EmitterNotFound means it is missing.
        A duplicated name returns InvalidRequest.
        NotNiagaraSystem, CheckoutFailed, and SaveFailed can also be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_EMITTER,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    id=id,
                    name=name,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_emitter(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        new_name: Optional[str] = None,
        enabled: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rename an emitter handle or set whether it simulates.

        id or name selects the handle. new_name changes it. A colliding new_name gets a numeric suffix.
        enabled sets whether the emitter simulates. Pass new_name, enabled, or both.
        This does not edit the emitter stack.
        EmitterNotFound, InvalidRequest, NotNiagaraSystem, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_EMITTER,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    id=id,
                    name=name,
                    new_name=new_name,
                    enabled=enabled,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_compile(path: str, save: bool = True, timeout: float = _WRITE_TIMEOUT) -> dict[str, Any]:
        """Compile a Niagara System and optionally save it.

        The result includes valid and ready. An Emitter asset returns NotNiagaraSystem.
        Its scripts compile when the emitter is added to a System. save defaults to true. CheckoutFailed and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_COMPILE,
                {"path": path, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 200),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
        timeout=NumberRange(1, 1800),
    )
    def niagara_search_parameters(
        name: str = "",
        value: Any = None,
        match: str = "eq",
        name_match: str = "contains",
        path: str = "/Game",
        name_query: str = "",
        max_assets: int = 50,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        offset: int = 0,
        limit: int = 100,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Find Niagara Systems that expose a User Parameter name or value.

        Read-only. At least one of name or value is required. name_match is contains (default),
        eq, or regex. match is eq (default), contains, or regex; contains and regex require a
        string value. value compares numbers with a small tolerance and strings/bools exactly
        in eq mode. path, name_query, and max_assets (1-200) select candidate NiagaraSystem
        assets; max_seconds (default 30) bounds the wall time and stopped_reason is limit, time,
        assets, or empty. offset/limit page the accumulated matches (limit 0-500, default 100;
        0 = all rows); max_matches (default 500, max 2000) caps the scan, which
        stops between assets once the page is filled; each asset contributes at most 200 parameters
        and assets that were cut are counted in per_asset_truncated; rows are sorted by asset and
        parameter name before paging; total is
        observed and total_exact is false when the scan stopped early.
        Each match has asset, name, type, value, and supported. The result includes assets_scanned,
        assets_matched, total, total_exact, offset, count, limit, scan_truncated, stopped_reason,
        elapsed_ms, truncated, and errors. This loads assets; keep max_assets bounded.
        """
        if not name and value is None:
            return _error("InvalidRequest", "name or value is required")
        if match not in ("eq", "contains", "regex"):
            return _error("InvalidRequest", "match must be eq, contains, or regex")
        if name_match not in ("contains", "eq", "regex"):
            return _error("InvalidRequest", "name_match must be contains, eq, or regex")
        value_pattern = None
        if match == "regex":
            if not isinstance(value, str):
                return _error("InvalidRequest", "regex requires a string value")
            try:
                value_pattern = re.compile(value, re.IGNORECASE)
            except re.error as exc:
                return _error("InvalidPattern", str(exc))
        name_pattern = None
        if name and name_match == "regex":
            try:
                name_pattern = re.compile(name, re.IGNORECASE)
            except re.error as exc:
                return _error("InvalidPattern", str(exc))
        max_assets = int(max_assets)
        page_offset = int(offset)
        limit = int(limit)
        if limit == 0:
            limit = 500
        stop_at = min(int(max_matches), page_offset + limit)
        started = time.monotonic()
        deadline = started + float(max_seconds)

        def value_matches(actual: Any, expected: Any) -> bool:
            if match == "eq":
                if isinstance(expected, bool):
                    return actual is expected or actual == expected
                if isinstance(expected, (int, float)) and not isinstance(expected, bool):
                    return isinstance(actual, (int, float)) and abs(float(actual) - float(expected)) < 1e-4
                return str(actual).lower() == str(expected).lower()
            if not isinstance(expected, str):
                return False
            text = "" if actual is None else str(actual)
            if match == "contains":
                return expected.lower() in text.lower()
            return bool(value_pattern and value_pattern.search(text))

        def name_matches(param_name: str) -> bool:
            if not name:
                return True
            if name_match == "eq":
                return param_name.lower() == name.lower()
            if name_match == "contains":
                return name.lower() in param_name.lower()
            return bool(name_pattern and name_pattern.search(param_name))

        search_params: dict[str, Any] = {
            "path": path,
            "class": "NiagaraSystem",
            "limit": max_assets,
            "fields": ["object_path", "class"],
        }
        if name_query:
            search_params["query"] = name_query
        search = _unwrap(client.call(messages.ASSET_SEARCH, search_params, timeout=60.0))
        if "error" in search:
            return search

        matches: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        matched_assets: set[str] = set()
        scanned = 0
        per_asset_truncated = 0
        stopped = ""
        assets, search_error = _asset_search_rows(search)
        if search_error is not None:
            return search_error
        for asset in assets:
            if len(matches) >= stop_at:
                stopped = "limit"
                break
            if time.monotonic() > deadline:
                stopped = "time"
                break
            asset_path = asset.get("object_path") or ""
            if not asset_path:
                continue
            response = client.call(
                messages.NIAGARA_LIST_PARAMETERS,
                {"path": asset_path, "offset": 0, "limit": 200},
                timeout=min(timeout, 60.0),
            )
            scanned += 1
            if not response.get("ok"):
                errors.append({"asset": asset_path, "error": response.get("error")})
                continue
            result = response.get("result")
            rows = result.get("parameters", []) if isinstance(result, dict) else []
            if isinstance(result, dict) and result.get("truncated"):
                per_asset_truncated += 1
            for param in rows:
                param_name = str(param.get("name", ""))
                if not name_matches(param_name):
                    continue
                if value is not None and not value_matches(param.get("value"), value):
                    continue
                matches.append(
                    {
                        "asset": asset_path,
                        "name": param_name,
                        "type": param.get("type"),
                        "value": param.get("value"),
                        "supported": param.get("supported"),
                    }
                )
                matched_assets.add(asset_path)

        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "assets_scanned": scanned,
            "assets_matched": len(matched_assets),
            "per_asset_truncated": per_asset_truncated,
            "budget_exhausted": stopped == "time",
            "errors": errors,
        }
        matches.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("graph", "")),
                str(row.get("name", row.get("parameter", ""))),
                str(row.get("title", "")),
            )
        )
        payload.update(
            _page_matches(
                matches,
                page_offset,
                limit,
                started=started,
                stopped_reason=stopped or ("assets" if search.get("truncated") else ""),
                per_asset_truncated=per_asset_truncated,
                scan_truncated=bool(search.get("truncated")),
                field="matches",
            )
        )
        return payload

    @mcp.tool()
    def niagara_add_parameter(
        path: str,
        name: str,
        type: str,
        value: Any = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a User Parameter to a Niagara System.

        name is stored as User.<name>. A dotted name returns InvalidRequest.
        type is bool, int, float, vec2, vec3, vec4, color, quat, an enum asset path, or a
        data-interface type: vector_field, audio, a Niagara data-interface class name, or its
        class path. For a data-interface type, value is an asset path (or omitted to create an
        empty data interface); later changes go through niagara_set_data_interface_asset.
        bool value is true or false. int and float values are numbers. vec2 is {x, y}.
        vec3 is {x, y, z}. vec4 and quat are {x, y, z, w}. color is {r, g, b, a}; a defaults to 1.
        An enum value is an enumerator name or its integer value.
        Omitted value keeps the type default. Duplicate names return ParameterExists.
        Object references return UnsupportedType.
        ParameterExists, UnsupportedType, TypeMismatch, InvalidRequest, NotNiagaraSystem,
        AssetNotFound, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_PARAMETER,
                _with_optionals(
                    {"path": path, "name": name, "type": type, "compile": compile, "save": save},
                    value=value,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_parameter(
        path: str,
        name: str,
        value: Any,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set a User Parameter value on a Niagara System.

        name matches niagara_search_parameters and may include a User. prefix.
        value uses the same shapes as niagara_add_parameter. A missing name returns ParameterNotFound.
        A value whose JSON kind does not match the parameter returns TypeMismatch.
        Data interfaces and object references return UnsupportedType; write a data-interface
        asset with niagara_set_data_interface_asset.
        ParameterNotFound, UnsupportedType, TypeMismatch, InvalidRequest, NotNiagaraSystem,
        CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_PARAMETER,
                {"path": path, "name": name, "value": value, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_parameter(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove a User Parameter from a Niagara System.

        name matches niagara_search_parameters. A missing name returns ParameterNotFound.
        ParameterNotFound, InvalidRequest, NotNiagaraSystem, CheckoutFailed, and SaveFailed can be returned.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_PARAMETER,
                {"path": path, "name": name, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    def _emitter_selector(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        emitter_name: Optional[str] = None,
        **fields: Any,
    ) -> dict[str, Any]:
        params = {"path": path}
        for key, value in fields.items():
            if value is not None:
                params[key] = value
        effective_name = emitter_name if emitter_name is not None else name
        return _with_optionals(params, id=id, name=effective_name)

    @mcp.tool()
    def niagara_list_modules(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        emitter_name: Optional[str] = None,
        stage: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        max_modules: int = 500,
    ) -> dict[str, Any]:
        """List modules on emitter scripts.

        path is a Niagara System or Niagara Emitter. A System requires id or name to select an emitter
        handle. An Emitter asset rejects id and name. stage may be omitted, or one of emitter_spawn,
        emitter_update, particle_spawn, particle_update, event, or simulation_stage. Omitted stage
        lists the four emitter scripts. event requires event or event_id. simulation_stage requires
        simulation_stage or simulation_stage_id. Each module has index, name, script, and enabled.
        Each stage carries modules_total, modules_returned, and modules_truncated; max_modules
        (default 500, max 10000) caps the modules returned per stage and the payload also reports
        max_modules and a top-level modules_truncated.
        index is the position in that stage. Duplicate module names are allowed.
        A System result includes emitter_id and emitter_name.
        """
        params = _emitter_selector(
            path,
            id,
            name,
            emitter_name,
            stage=stage,
            event=event,
            event_id=event_id,
            simulation_stage=simulation_stage,
            simulation_stage_id=simulation_stage_id,
        )
        params["max_modules"] = max_modules
        return _unwrap(client.call(messages.NIAGARA_LIST_MODULES, params))

    @mcp.tool()
    def niagara_list_module_inputs(
        path: str,
        stage: str,
        index: int,
        id: Optional[str] = None,
        name: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List inputs on one module.

        stage is emitter_spawn, emitter_update, particle_spawn, particle_update, event, or simulation_stage;
        event and simulation_stage also take their id. index comes from niagara_list_modules. Each input has
        name, type, supported, and mode (local, linked, dynamic, or data). value is present only for supported
        local inputs; linked adds parameter; dynamic adds script and one level of inputs. Data interfaces add
        channels or asset. ModuleNotFound means index is missing.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        selector = _emitter_selector(
            path,
            id,
            name,
            emitter_name,
            stage=stage,
            index=index,
            event=event,
            event_id=event_id,
            simulation_stage=simulation_stage,
            simulation_stage_id=simulation_stage_id,
        )
        selector["offset"] = offset
        selector["limit"] = limit
        return _unwrap(client.call(messages.NIAGARA_LIST_MODULE_INPUTS, selector))

    @mcp.tool()
    def niagara_add_module(
        path: str,
        stage: str,
        script: str,
        index: Optional[int] = None,
        id: Optional[str] = None,
        name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a Niagara module script to one emitter stage.

        script must be a Niagara Script whose usage is Module. An omitted index appends.
        An index equal to the current count appends. A larger index returns InvalidRequest.
        NotNiagaraModule means script is not a module.
        compile on an Emitter asset does not compile that asset.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_MODULE,
                _emitter_selector(
                    path,
                    id,
                    name,
                    stage=stage,
                    script=script,
                    compile=compile,
                    save=save,
                    index=index,
                    event=event,
                    event_id=event_id,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_module(
        path: str,
        stage: str,
        index: int,
        id: Optional[str] = None,
        name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one module from an emitter stage.

        index is the module index from niagara_list_modules. ModuleNotFound means it is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_MODULE,
                _emitter_selector(
                    path,
                    id,
                    name,
                    stage=stage,
                    index=index,
                    compile=compile,
                    save=save,
                    event=event,
                    event_id=event_id,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_module(
        path: str,
        stage: str,
        index: int,
        enabled: bool,
        id: Optional[str] = None,
        name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Enable or disable one module.

        This does not edit module inputs.
        ModuleNotFound means index is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_MODULE,
                _emitter_selector(
                    path,
                    id,
                    name,
                    stage=stage,
                    index=index,
                    enabled=enabled,
                    compile=compile,
                    save=save,
                    event=event,
                    event_id=event_id,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_module_inputs(
        path: str,
        stage: str,
        index: int,
        inputs: list[dict[str, Any]],
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Write 1 to 20 static local values to module inputs in one call.

        Each item has name and value, using the same shapes as niagara_set_module_input.
        Items are applied in order with compile and save disabled, then niagara_compile runs
        once when compile or save is requested. Select the emitter with id or emitter_name.
        Every entry has index, ok, input, and either result or error. ok is true only when every
        item succeeded. Any failure leaves saved false and the system dirty, so nothing partial
        is written to disk.
        """
        precheck = _batch_precheck(inputs, 20, "inputs")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(inputs, ("name", "value"))
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for position, item in enumerate(inputs):
            params = _with_optionals(
                {
                    "path": path,
                    "stage": stage,
                    "index": index,
                    "name": str(item.get("name", "")),
                    "value": item.get("value"),
                    "compile": False,
                    "save": False,
                },
                id=id,
                emitter_name=emitter_name,
                event=event,
                event_id=event_id,
                simulation_stage=simulation_stage,
                simulation_stage_id=simulation_stage_id,
            )
            response = client.call(messages.NIAGARA_SET_MODULE_INPUT, params, timeout=timeout)
            if response.get("ok"):
                result = response.get("result")
                results.append(
                    {
                        "index": position,
                        "ok": True,
                        "input": item,
                        "result": result if isinstance(result, dict) else {"result": result},
                    }
                )
            else:
                failed += 1
                results.append(
                    {"index": position, "ok": False, "input": item, "error": response.get("error")}
                )

        compile_result: dict[str, Any] | None = None
        save_error: dict[str, Any] | None = None
        saved = False
        if failed == 0 and (compile or save):
            response = client.call(
                messages.NIAGARA_COMPILE, {"path": path, "save": save}, timeout=timeout
            )
            if response.get("ok"):
                compile_result = response.get("result")
                result = compile_result if isinstance(compile_result, dict) else {}
                saved = bool(result["saved"]) if "saved" in result else bool(save)
            else:
                save_error = response.get("error")
                compile_result = {"ok": False, "error": save_error}

        payload = _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results},
        )
        if save_error is not None:
            payload["save_error"] = save_error
        if compile_result is not None:
            payload["compile"] = compile_result
        return payload

    @mcp.tool()
    def niagara_list_renderers(path: str, id: Optional[str] = None, name: Optional[str] = None, emitter_name: Optional[str] = None, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List renderers on an emitter.

        type is sprite, mesh, ribbon, light, component, or other. Sprite, Mesh, and Ribbon include
        their common properties. Light, Component, and other return index and type only.
        Attribute bindings, cutout, mesh flipbook, and ribbon UV or tessellation settings are omitted.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        selector = _emitter_selector(path, id, name, emitter_name)
        selector["offset"] = offset
        selector["limit"] = limit
        return _unwrap(client.call(messages.NIAGARA_LIST_RENDERERS, selector))

    @mcp.tool()
    def niagara_add_renderer(
        path: str,
        type: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        material: Optional[str] = None,
        alignment: Optional[str] = None,
        facing_mode: Optional[str] = None,
        sort_mode: Optional[str] = None,
        sub_image_size: Any = None,
        sub_image_blend: Optional[bool] = None,
        pivot: Any = None,
        mesh: Optional[str] = None,
        scale: Any = None,
        shape: Optional[str] = None,
        draw_direction: Optional[str] = None,
        inverse_squared_falloff: Optional[bool] = None,
        affects_translucency: Optional[bool] = None,
        alpha_scales_brightness: Optional[bool] = None,
        radius_scale: Optional[float] = None,
        default_exponent: Optional[float] = None,
        color_add: Any = None,
        renderer_visibility: Optional[int] = None,
        component_class: Optional[str] = None,
        component_count_limit: Optional[int] = None,
        assign_on_particle_id: Optional[bool] = None,
        only_create_on_spawn: Optional[bool] = None,
        visualize_components: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a Sprite, Mesh, Ribbon, Light, or Component renderer.

        type is sprite, mesh, ribbon, light, or component. other returns UnsupportedRenderer.
        Optional properties match niagara_set_renderer. An empty material or mesh clears that
        reference. A property that does not belong to type returns InvalidRequest.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_RENDERER,
                _emitter_selector(
                    path,
                    id,
                    name,
                    type=type,
                    compile=compile,
                    save=save,
                    material=material,
                    alignment=alignment,
                    facing_mode=facing_mode,
                    sort_mode=sort_mode,
                    sub_image_size=sub_image_size,
                    sub_image_blend=sub_image_blend,
                    pivot=pivot,
                    mesh=mesh,
                    scale=scale,
                    shape=shape,
                    draw_direction=draw_direction,
                    inverse_squared_falloff=inverse_squared_falloff,
                    affects_translucency=affects_translucency,
                    alpha_scales_brightness=alpha_scales_brightness,
                    radius_scale=radius_scale,
                    default_exponent=default_exponent,
                    color_add=color_add,
                    renderer_visibility=renderer_visibility,
                    component_class=component_class,
                    component_count_limit=component_count_limit,
                    assign_on_particle_id=assign_on_particle_id,
                    only_create_on_spawn=only_create_on_spawn,
                    visualize_components=visualize_components,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_renderer(
        path: str,
        index: int,
        id: Optional[str] = None,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one renderer by index.

        RendererNotFound means index is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_RENDERER,
                _emitter_selector(path, id, name, index=index, compile=compile, save=save),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_renderer(
        path: str,
        index: int,
        id: Optional[str] = None,
        name: Optional[str] = None,
        material: Optional[str] = None,
        alignment: Optional[str] = None,
        facing_mode: Optional[str] = None,
        sort_mode: Optional[str] = None,
        sub_image_size: Any = None,
        sub_image_blend: Optional[bool] = None,
        pivot: Any = None,
        mesh: Optional[str] = None,
        scale: Any = None,
        shape: Optional[str] = None,
        draw_direction: Optional[str] = None,
        inverse_squared_falloff: Optional[bool] = None,
        affects_translucency: Optional[bool] = None,
        alpha_scales_brightness: Optional[bool] = None,
        radius_scale: Optional[float] = None,
        default_exponent: Optional[float] = None,
        color_add: Any = None,
        renderer_visibility: Optional[int] = None,
        component_class: Optional[str] = None,
        component_count_limit: Optional[int] = None,
        assign_on_particle_id: Optional[bool] = None,
        only_create_on_spawn: Optional[bool] = None,
        visualize_components: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch common properties on a Sprite, Mesh, Ribbon, Light, or Component renderer.

        At least one property is required. A property for a different renderer type returns InvalidRequest;
        other returns UnsupportedRenderer. Changing component_class rebuilds the template and clears component
        property bindings. Allowed fields per renderer: README `niagara_set_renderer`.
        NotMaterial and NotStaticMesh mean the asset has the wrong class.
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_RENDERER,
                _emitter_selector(
                    path,
                    id,
                    name,
                    index=index,
                    compile=compile,
                    save=save,
                    material=material,
                    alignment=alignment,
                    facing_mode=facing_mode,
                    sort_mode=sort_mode,
                    sub_image_size=sub_image_size,
                    sub_image_blend=sub_image_blend,
                    pivot=pivot,
                    mesh=mesh,
                    scale=scale,
                    shape=shape,
                    draw_direction=draw_direction,
                    inverse_squared_falloff=inverse_squared_falloff,
                    affects_translucency=affects_translucency,
                    alpha_scales_brightness=alpha_scales_brightness,
                    radius_scale=radius_scale,
                    default_exponent=default_exponent,
                    color_add=color_add,
                    renderer_visibility=renderer_visibility,
                    component_class=component_class,
                    component_count_limit=component_count_limit,
                    assign_on_particle_id=assign_on_particle_id,
                    only_create_on_spawn=only_create_on_spawn,
                    visualize_components=visualize_components,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_list_renderer_bindings(
        path: str,
        index: int,
        id: Optional[str] = None,
        name: Optional[str] = None,
        emitter_name: Optional[str] = None,
    ) -> dict[str, Any]:
        """List attribute bindings and material parameter bindings on one renderer.

        Each binding has name and attribute. attribute is the parameter-map name, such as
        Particles.Position. bindings_total and material_parameters_total report the full sizes;
        both lists are bounded by the renderer type and are not paged (the *_truncated flags are
        always false). Sprite, Mesh, and Ribbon include material parameters. Component property
        bindings use the component property name. other returns UnsupportedRenderer.
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_LIST_RENDERER_BINDINGS,
                _emitter_selector(path, id, name, emitter_name, index=index),
            )
        )

    @mcp.tool()
    def niagara_set_renderer_binding(
        path: str,
        index: int,
        binding: str,
        attribute: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set one renderer attribute binding.

        binding is a name from niagara_list_renderer_bindings. attribute is the full parameter name
        and must not be empty. On a Component renderer, a name that is not enabled or
        renderer_visibility is a template component property. InvalidRequest means the binding or
        property cannot be written.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_RENDERER_BINDING,
                _emitter_selector(
                    path,
                    id,
                    name,
                    index=index,
                    binding=binding,
                    attribute=attribute,
                    compile=compile,
                    save=save,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_material_binding(
        path: str,
        index: int,
        parameter: str,
        attribute: str,
        type: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add or replace one material parameter binding.

        Only Sprite, Mesh, and Ribbon renderers accept this. type is bool, int, float, vec2, vec3,
        vec4, or color. A duplicated parameter name returns InvalidRequest.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_MATERIAL_BINDING,
                _emitter_selector(
                    path,
                    id,
                    name,
                    index=index,
                    parameter=parameter,
                    attribute=attribute,
                    type=type,
                    compile=compile,
                    save=save,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_material_binding(
        path: str,
        index: int,
        parameter: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one material parameter binding.

        ParameterNotFound means that parameter is missing. A duplicated name returns InvalidRequest.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_MATERIAL_BINDING,
                _emitter_selector(
                    path,
                    id,
                    name,
                    index=index,
                    parameter=parameter,
                    compile=compile,
                    save=save,
                ),
                timeout=timeout,
            )
        )

    def _input_call(
        message: str,
        path: str,
        stage: str,
        index: int,
        name: str,
        id: Optional[str],
        emitter_name: Optional[str],
        event: Optional[int],
        event_id: Optional[str],
        simulation_stage: Optional[int],
        simulation_stage_id: Optional[str],
        compile: bool,
        save: bool,
        timeout: float,
        **fields: Any,
    ) -> dict[str, Any]:
        return _unwrap(
            client.call(
                message,
                _with_optionals(
                    {
                        "path": path,
                        "stage": stage,
                        "index": index,
                        "name": name,
                        "compile": compile,
                        "save": save,
                        **fields,
                    },
                    id=id,
                    emitter_name=emitter_name,
                    event=event,
                    event_id=event_id,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_link_module_input(
        path: str,
        stage: str,
        index: int,
        name: str,
        parameter: str,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Link one module input to a Niagara parameter.

        parameter must start with User., Particles., Emitter., System., or Engine.
        User.Name must already exist on the System and match the input type.
        The other namespaces are linked by name. name may be Input.Child for one dynamic-input input.
        On a System, select the emitter with id or emitter_name.
                
        """
        return _input_call(
            messages.NIAGARA_LINK_MODULE_INPUT,
            path, stage, index, name, id, emitter_name, event, event_id,
            simulation_stage, simulation_stage_id, compile, save, timeout,
            parameter=parameter,
        )

    @mcp.tool()
    def niagara_set_dynamic_input(
        path: str,
        stage: str,
        index: int,
        name: str,
        script: str,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set a dynamic input script on one module input.

        script must be a Niagara Script whose usage is DynamicInput, and its output type must match
        the input. NotNiagaraDynamicInput means the usage is wrong. TypeMismatch means the output
        does not match, and the graph is not changed.
                
        """
        return _input_call(
            messages.NIAGARA_SET_DYNAMIC_INPUT,
            path, stage, index, name, id, emitter_name, event, event_id,
            simulation_stage, simulation_stage_id, compile, save, timeout,
            script=script,
        )

    @mcp.tool()
    def niagara_set_module_curve(
        path: str,
        stage: str,
        index: int,
        name: str,
        channels: list[dict[str, Any]],
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace keys on a curve data interface input.

        The input type must be curve_float, curve_vec2, curve_vec3, curve_vec4, or curve_color.
        Each channel has name, keys, and optional pre and post. float uses value. Vectors use
        x, y, z, and w. Color uses r, g, b, and a. A listed channel replaces all of its keys.
        An empty keys array clears that channel. Omitted channels stay as they are.
        Key fields match the Curve tools.
                
        """
        return _input_call(
            messages.NIAGARA_SET_MODULE_CURVE,
            path, stage, index, name, id, emitter_name, event, event_id,
            simulation_stage, simulation_stage_id, compile, save, timeout,
            channels=channels,
        )

    @mcp.tool()
    def niagara_set_module_data(
        path: str,
        stage: str,
        index: int,
        name: str,
        input_asset: str,
        property: Optional[str] = None,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the asset on a static mesh, skeletal mesh, texture, vector field, or audio input.

        input_asset is the asset assigned to the data interface. An empty input_asset clears the
        reference. A static mesh writes DefaultMesh and PreviewMesh and samples that mesh directly.
        A skeletal mesh writes PreviewMesh. texture accepts Texture, Texture2DArray, TextureCube,
        and VolumeTexture data interfaces. vector_field writes the Vector Field Field property.
        audio writes the Audio Player SoundToPlay and accepts property sound, attenuation, or
        concurrency.
        NotStaticMesh, NotSkeletalMesh, NotTexture, NotVectorField, NotSound, NotSoundAttenuation,
        and NotSoundConcurrency mean the asset class is wrong.
                
        """
        extra: dict[str, Any] = {"asset": input_asset}
        if property is not None:
            extra["property"] = property
        return _input_call(
            messages.NIAGARA_SET_MODULE_DATA,
            path, stage, index, name, id, emitter_name, event, event_id,
            simulation_stage, simulation_stage_id, compile, save, timeout,
            **extra,
        )

    @mcp.tool()
    def niagara_list_events(path: str, id: Optional[str] = None, name: Optional[str] = None, emitter_name: Optional[str] = None, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List event handlers on an emitter.

        Each item has index, id, source_emitter, source_event, execution_mode, spawn_number,
        max_events_per_frame, random_spawn, and min_spawn_number. id is the script usage guid.
        source_emitter is empty when the handler listens to this emitter.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        selector = _emitter_selector(path, id, name, emitter_name)
        selector["offset"] = offset
        selector["limit"] = limit
        return _unwrap(client.call(messages.NIAGARA_LIST_EVENTS, selector))

    @mcp.tool()
    def niagara_add_event(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        source_emitter: Optional[str] = None,
        source_event: Optional[str] = None,
        execution_mode: Optional[str] = None,
        spawn_number: Optional[int] = None,
        max_events_per_frame: Optional[int] = None,
        random_spawn: Optional[bool] = None,
        min_spawn_number: Optional[int] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add an event handler script to an emitter.

        source_event defaults to Collision. execution_mode is every_particle or spawned_particles
        and defaults to every_particle. source_emitter is empty for this emitter, or a guid.
        On a System it may also be an emitter handle id or name.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_EVENT,
                _emitter_selector(
                    path,
                    id,
                    name,
                    compile=compile,
                    save=save,
                    source_emitter=source_emitter,
                    source_event=source_event,
                    execution_mode=execution_mode,
                    spawn_number=spawn_number,
                    max_events_per_frame=max_events_per_frame,
                    random_spawn=random_spawn,
                    min_spawn_number=min_spawn_number,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_event(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        source_emitter: Optional[str] = None,
        source_event: Optional[str] = None,
        execution_mode: Optional[str] = None,
        spawn_number: Optional[int] = None,
        max_events_per_frame: Optional[int] = None,
        random_spawn: Optional[bool] = None,
        min_spawn_number: Optional[int] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch one event handler.

        Select it with event, event_id, or both. At least one property is required.
        execution_mode does not accept the hidden single_particle mode.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_EVENT,
                _emitter_selector(
                    path,
                    id,
                    name,
                    compile=compile,
                    save=save,
                    event=event,
                    event_id=event_id,
                    source_emitter=source_emitter,
                    source_event=source_event,
                    execution_mode=execution_mode,
                    spawn_number=spawn_number,
                    max_events_per_frame=max_events_per_frame,
                    random_spawn=random_spawn,
                    min_spawn_number=min_spawn_number,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_event(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        event: Optional[int] = None,
        event_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one event handler and its script output chain.

        Select it with event, event_id, or both. EventNotFound means it is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_EVENT,
                _emitter_selector(path, id, name, compile=compile, save=save, event=event, event_id=event_id),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_list_simulation_stages(path: str, id: Optional[str] = None, name: Optional[str] = None, emitter_name: Optional[str] = None, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List simulation stages on an emitter.

        A generic stage has index, id, name, enabled, iteration_source, iterations, spawn_only,
        and data_interface. id is the merge id and the script usage id.
        iteration_source is particles or data_interface.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        selector = _emitter_selector(path, id, name, emitter_name)
        selector["offset"] = offset
        selector["limit"] = limit
        return _unwrap(client.call(messages.NIAGARA_LIST_SIMULATION_STAGES, selector))

    @mcp.tool()
    def niagara_add_simulation_stage(
        path: str,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        name: Optional[str] = None,
        enabled: Optional[bool] = None,
        iteration_source: Optional[str] = None,
        iterations: Optional[int] = None,
        spawn_only: Optional[bool] = None,
        data_interface: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add a generic simulation stage and its script.

        On a System, select the emitter with id or emitter_name. name is the stage name, not the
        emitter. iterations defaults to 1 and must be at least 1. iteration_source defaults to
        particles. data_interface is a data interface variable already on the emitter graph, and
        selecting it uses data_interface iteration. spawn_only is only valid for that iteration.
        Adding a stage enables simulation stages on the emitter.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_ADD_SIMULATION_STAGE,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    id=id,
                    emitter_name=emitter_name,
                    name=name,
                    enabled=enabled,
                    iteration_source=iteration_source,
                    iterations=iterations,
                    spawn_only=spawn_only,
                    data_interface=data_interface,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_set_simulation_stage(
        path: str,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        name: Optional[str] = None,
        enabled: Optional[bool] = None,
        iteration_source: Optional[str] = None,
        iterations: Optional[int] = None,
        spawn_only: Optional[bool] = None,
        data_interface: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch one simulation stage.

        On a System, select the emitter with id or emitter_name. name is the stage name.
        Select the stage with simulation_stage, simulation_stage_id, or both. At least one property
        is required. data_interface must already exist on the emitter graph. ParameterNotFound means
        that variable is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_SET_SIMULATION_STAGE,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    id=id,
                    emitter_name=emitter_name,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                    name=name,
                    enabled=enabled,
                    iteration_source=iteration_source,
                    iterations=iterations,
                    spawn_only=spawn_only,
                    data_interface=data_interface,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_remove_simulation_stage(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        simulation_stage: Optional[int] = None,
        simulation_stage_id: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one simulation stage and its script output chain.

        Select it with simulation_stage, simulation_stage_id, or both.
        SimulationStageNotFound means it is missing.
                
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REMOVE_SIMULATION_STAGE,
                _emitter_selector(
                    path,
                    id,
                    name,
                    compile=compile,
                    save=save,
                    simulation_stage=simulation_stage,
                    simulation_stage_id=simulation_stage_id,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def niagara_list_data_interfaces(
        path: str,
        id: Optional[str] = None,
        name: Optional[str] = None,
        emitter_name: Optional[str] = None,
        kind: str = "all",
        include_module_inputs: bool = True,
        max_seconds: float = 5.0,
        max_objects: int = 20000,
        offset: int = 0,
        limit: int = 200,
        fields: Optional[list[str]] = None,
        timeout: float = 120.0,
    ) -> dict[str, Any]:
        """List Niagara data interfaces and the asset each one references.

        path is a Niagara System or Niagara Emitter. A System without id or name covers every
        emitter. kind filters user_parameter, module_input, or package; a filtered kind also
        skips the unrelated scans. Package rows are data
        interfaces stored in the package that no named parameter reaches (orphans, graph input
        nodes, and compile copies); filter them with kind.
        Rows default to the compact fields name, type, kind, emitter_name, asset, assets, source,
        and supported. Pass fields=["*"] for parameter, di_class, scope, emitter_id, stage,
        module_index, module_name, input, outer, and asset_class.
        assets maps field, sound, attenuation, concurrency, mesh, and texture to asset paths.
        max_objects (1-200000) and max_seconds (0.001-30) bound the scan; the result reports
        scanned_objects, scan_truncated, total_exact, stopped_reason (objects, time, or empty),
        elapsed_ms, and emitters_scanned. When the scan stops early total is observed only.
        offset/limit page the rows (limit 0 = all, max 2000).
        InvalidRequest, NotNiagaraAsset, AssetNotFound, and EmitterNotFound can be returned.
        """
        params = _with_optionals(
            {
                "path": path,
                "kind": kind,
                "include_module_inputs": include_module_inputs,
                "max_seconds": max_seconds,
                "max_objects": max_objects,
                "offset": offset,
                "limit": limit,
            },
            id=id,
            name=emitter_name if emitter_name is not None else name,
        )
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.NIAGARA_LIST_DATA_INTERFACES, params, timeout=timeout))

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 1000),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
        timeout=NumberRange(1, 1800),
    )
    def niagara_search_data_interfaces(
        input_asset: str = "",
        name: str = "",
        di_class: str = "",
        path: str = "/Game",
        max_assets: int = 50,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        offset: int = 0,
        limit: int = 100,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Find Niagara assets whose data interfaces reference an asset or match a name or class.

        Read-only. At least one of input_asset, name, or di_class is required. input_asset matches
        any value in a row's assets map or the row asset, and accepts the package path or the
        object path (the package form is expanded to its object path). name and di_class are
        case-insensitive contains matches.
        Niagara Systems and Emitters are merged into one sorted candidate list before scanning, so
        max_assets (1-1000) is a total cap across both classes; cutting the list sets
        stopped_reason="assets". candidates_total, candidates_truncated, systems_candidates, and
        emitters_candidates describe that list. max_seconds bounds the wall time. offset/limit page
        the accumulated rows (limit 0-500, default 100; 0 = all rows). Each row
        repeats the owner asset plus the full data-interface fields. Each asset contributes at most
        200 rows and cut assets are counted in per_asset_truncated. total is observed; total_exact
        is false when the scan stopped early. Asset Registry referencers miss Niagara and emitter
        references, so use this tool instead of the referencer list to find candidates.
        InvalidRequest can be returned; per-asset failures go into errors.
        """
        if not input_asset and not name and not di_class:
            return _error("InvalidRequest", "input_asset, name, or di_class is required")
        max_assets = int(max_assets)
        started = time.monotonic()
        deadline = started + float(max_seconds)
        page_offset = int(offset)
        page_limit = int(limit)
        if page_limit == 0:
            page_limit = 500
        stop_at = min(int(max_matches), page_offset + page_limit)
        wanted_asset = input_asset.strip().lower()
        wanted_assets = {wanted_asset}
        if wanted_asset:
            leaf = wanted_asset.rsplit("/", 1)[-1]
            if "." in leaf:
                wanted_assets.add(wanted_asset.rsplit(".", 1)[0])
            else:
                wanted_assets.add(wanted_asset + "." + leaf)
        wanted_name = name.strip().lower()
        wanted_class = di_class.strip().lower()

        candidates: list[str] = []
        seen_assets: set[str] = set()
        candidates_by_class = {"NiagaraSystem": 0, "NiagaraEmitter": 0}
        for asset_class in ("NiagaraSystem", "NiagaraEmitter"):
            search = _unwrap(
                client.call(
                    messages.ASSET_SEARCH,
                    {
                        "path": path,
                        "class": asset_class,
                        "limit": max_assets,
                        "fields": ["object_path", "class"],
                    },
                    timeout=60.0,
                )
            )
            if "error" in search:
                return search
            assets, search_error = _asset_search_rows(search)
            if search_error is not None:
                return search_error
            for asset in assets:
                asset_path = asset.get("object_path") or ""
                if asset_path and asset_path not in seen_assets:
                    seen_assets.add(asset_path)
                    candidates.append(asset_path)
                    candidates_by_class[asset_class] += 1
        candidates_total = len(candidates)
        candidates.sort()
        candidates_truncated = candidates_total > max_assets
        candidates = candidates[:max_assets]

        matches: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        scanned = 0
        per_asset_truncated = 0
        stopped = ""
        for asset_path in candidates:
            if len(matches) >= stop_at:
                stopped = "limit"
                break
            if time.monotonic() > deadline:
                stopped = "time"
                break
            scanned += 1
            response = _unwrap(
                client.call(
                    messages.NIAGARA_LIST_DATA_INTERFACES,
                    {"path": asset_path, "kind": "all", "offset": 0, "limit": 0, "fields": ["*"]},
                    timeout=min(timeout, 60.0),
                )
            )
            if "error" in response:
                errors.append({"asset": asset_path, "error": response["error"]})
                continue
            if response.get("truncated") or response.get("scan_truncated"):
                per_asset_truncated += 1
            for row in response.get("data_interfaces", []) or []:
                if wanted_asset:
                    assets = row.get("assets") or {}
                    values = {str(value).lower() for value in assets.values()}
                    values.add(str(row.get("asset", "")).lower())
                    if not values & wanted_assets:
                        continue
                if wanted_name and wanted_name not in str(row.get("name", "")).lower():
                    continue
                if wanted_class:
                    di_class_text = str(row.get("di_class", "")).lower()
                    type_text = str(row.get("type", "")).lower()
                    if wanted_class not in di_class_text and wanted_class not in type_text:
                        continue
                matches.append({"owner": asset_path, **row})
        if not stopped and candidates_truncated:
            stopped = "assets"

        matches.sort(
            key=lambda item: (
                str(item.get("owner", "")),
                str(item.get("kind", "")),
                str(item.get("name", "")),
            )
        )
        payload = _page_matches(
            matches,
            offset,
            limit,
            started=started,
            stopped_reason=stopped,
            per_asset_truncated=per_asset_truncated,
            scan_truncated=bool(stopped),
            field="data_interfaces",
        )
        payload["assets_scanned"] = scanned
        payload["candidates_total"] = candidates_total
        payload["candidates_truncated"] = candidates_truncated
        payload["systems_candidates"] = candidates_by_class["NiagaraSystem"]
        payload["emitters_candidates"] = candidates_by_class["NiagaraEmitter"]
        payload["errors"] = errors
        return payload

    @mcp.tool()
    def niagara_set_data_interface_asset(
        path: str,
        input_asset: str,
        name: Optional[str] = None,
        property: Optional[str] = None,
        id: Optional[str] = None,
        emitter_name: Optional[str] = None,
        stage: Optional[str] = None,
        index: Optional[int] = None,
        input: Optional[str] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the asset on a Niagara data-interface user parameter or module input.

        path is a Niagara System or Niagara Emitter. Without stage, name is required and is the
        user parameter name (short or User.<name>); every data-interface instance that reaches that
        parameter is updated. With stage, the call forwards to niagara_set_module_data and uses
        input (falling back to name) as the module input, so name is optional.
        input_asset is the vector field, sound, attenuation, concurrency, mesh, or texture; an
        empty string clears the reference. property picks one asset property on a multi-asset data
        interface: field, sound, attenuation, concurrency, mesh, or texture. It defaults to the
        data interface primary property.
        NotVectorField, NotSound, NotSoundAttenuation, NotSoundConcurrency, NotStaticMesh,
        NotSkeletalMesh, NotTexture, NotDataInterface, UnsupportedType, ParameterNotFound,
        AssetNotFound, NotNiagaraAsset, CheckoutFailed, and SaveFailed can be returned.
        Emitter assets have no synchronous compile; they report compiled=false and
        compile_skipped and still save.
        """
        if stage is not None:
            forwarded = _with_optionals(
                {"path": path, "asset": input_asset, "compile": compile, "save": save},
                name=input if input is not None else name,
                property=property,
                id=id,
                emitter_name=emitter_name,
                stage=stage,
                index=index,
            )
            return _unwrap(client.call(messages.NIAGARA_SET_MODULE_DATA, forwarded, timeout=timeout))
        if not name:
            return _error("InvalidRequest", "name is required without stage")
        params = _with_optionals(
            {"path": path, "name": name, "asset": input_asset, "compile": compile, "save": save},
            property=property,
            id=id,
            emitter_name=emitter_name,
        )
        return _unwrap(client.call(messages.NIAGARA_SET_DATA_INTERFACE_ASSET, params, timeout=timeout))

    @mcp.tool()
    def niagara_repoint_asset(
        path: str,
        source_asset: str,
        target_asset: str,
        dry_run: bool = True,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Repoint every matching data-interface asset reference inside one Niagara asset.

        path is a Niagara System or Niagara Emitter. The tool scans every data interface instance
        stored in that asset package (module inputs, user-parameter defaults, graph input nodes,
        and orphans) and rewrites each vector field, sound, attenuation, concurrency, mesh, or
        texture property that points at source_asset to target_asset. source_asset may be a path
        that no longer loads (deleted or renamed); matching uses the recorded package or object
        path, so only target_asset must resolve. A data interface whose raw pointer was already
        cleared by the deletion has no observable path left; the tool then reports
        source_resolved=false with modified_total=0 instead of guessing. Emitter source assets live
        in another package and are not touched; call this per candidate asset.
        dry_run defaults to true and reports the rows without checking out, writing, compiling, or
        saving; pass dry_run=false to write. source_resolved reports whether source_asset still
        loads.
        modified rows have data_interface, outer, di_class, property, old_asset, and new_asset;
        remaining_source_references is the count left in this package after the call.
        Asset Registry referencers miss Niagara and emitter references, so find candidates with
        niagara_search_data_interfaces before calling this tool.
        NotNiagaraAsset, AssetNotFound, InvalidRequest, TypeMismatch, UnsupportedType,
        CheckoutFailed, and SaveFailed can be returned.
        """
        return _unwrap(
            client.call(
                messages.NIAGARA_REPOINT_ASSET,
                {
                    "path": path,
                    "source_asset": source_asset,
                    "target_asset": target_asset,
                    "dry_run": dry_run,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )
