from __future__ import annotations

import re
import time
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, batch_precheck as _batch_precheck, call_many as _call_many, error_response as _error, page_matches as _page_matches, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_optionals as _with_optionals, write_batch_result as _write_batch_result, WRITE_TIMEOUT as _WRITE_TIMEOUT
from unrealmcp.tools._validation import IntRange, NumberRange, param_rules

_MATERIAL_PARAMETER_SETTERS = {
    "scalar": messages.MATERIAL_SET_SCALAR,
    "vector": messages.MATERIAL_SET_VECTOR,
    "texture": messages.MATERIAL_SET_TEXTURE,
    "static_switch": messages.MATERIAL_SET_STATIC_SWITCH,
    "static_component_mask": messages.MATERIAL_SET_STATIC_COMPONENT_MASK,
    "runtime_virtual_texture": messages.MATERIAL_SET_RUNTIME_VIRTUAL_TEXTURE,
}


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def material_create(path: str, compile: bool = True, save: bool = True, timeout: float = _WRITE_TIMEOUT) -> dict[str, Any]:
        """Create an empty Material asset.

        path: /Game/Materials/M_Example
        compile and save default to true. save marks the new asset for add after it is written.
        compile=false, save=false leaves the package dirty in memory.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CREATE,
                {"path": path, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_create_instance(
        path: str,
        parent: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Material Instance Constant from a parent Material or Material Instance.

        path: /Game/Materials/MI_Example
        parent: /Game/Materials/M_Example
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CREATE_INSTANCE,
                {"path": path, "parent": parent, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_create_function(
        path: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create an empty Material Function asset.

        path: /Game/Materials/MF_Example
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CREATE_FUNCTION,
                {"path": path, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_get_info(path: str) -> dict[str, Any]:
        """Get a Material, Material Instance Constant, or Material Function.

        type is material, instance, or function. Materials include domain, blend_mode, shading_model, two_sided,
        opacity mask, usages, physical material, subsurface profile, lightmass, decal, translucency, refraction,
        stencil, shading rate, and post-process settings. Instances add parent, effective values, base_overrides
        (null means inherited), and lightmass override flags. Functions add description, expose_to_library,
        library_categories, and prefix_parameter_names.
        """
        return _unwrap(client.call(messages.MATERIAL_GET_INFO, {"path": path}))

    @mcp.tool()
    def material_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Material info payloads.

        Each path matches material_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.MATERIAL_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def material_set_settings(
        path: str,
        domain: Optional[str] = None,
        blend_mode: Optional[str] = None,
        shading_model: Optional[str] = None,
        two_sided: Optional[bool] = None,
        opacity_mask_clip_value: Optional[float] = None,
        usages: Optional[list[str]] = None,
        phys_material: Optional[str] = None,
        phys_material_mask: Optional[str] = None,
        physical_material_map: Optional[dict[str, str]] = None,
        decal_blend_mode: Optional[str] = None,
        decal_response: Optional[str] = None,
        translucency_lighting_mode: Optional[str] = None,
        screen_space_reflections: Optional[bool] = None,
        contact_shadows: Optional[bool] = None,
        disable_depth_test: Optional[bool] = None,
        output_translucent_velocity: Optional[bool] = None,
        cast_dynamic_shadow_as_masked: Optional[bool] = None,
        dithered_lod_transition: Optional[bool] = None,
        tangent_space_normal: Optional[bool] = None,
        use_material_attributes: Optional[bool] = None,
        num_customized_uvs: Optional[int] = None,
        refraction_mode: Optional[str] = None,
        refraction_depth_bias: Optional[float] = None,
        blendable_location: Optional[str] = None,
        blendable_priority: Optional[int] = None,
        is_blendable: Optional[bool] = None,
        blendable_output_alpha: Optional[bool] = None,
        subsurface_profile: Optional[str] = None,
        lightmass: Optional[dict[str, Any]] = None,
        clear_overrides: Optional[list[str]] = None,
        separate_translucency: Optional[bool] = None,
        responsive_aa: Optional[bool] = None,
        dither_opacity_mask: Optional[bool] = None,
        allow_negative_emissive_color: Optional[bool] = None,
        mobile_separate_translucency: Optional[bool] = None,
        write_only_alpha: Optional[bool] = None,
        generate_spherical_particle_normals: Optional[bool] = None,
        emissive_dynamic_area_lighting: Optional[bool] = None,
        block_gi: Optional[bool] = None,
        automatically_set_usage: Optional[bool] = None,
        fully_rough: Optional[bool] = None,
        use_full_precision: Optional[bool] = None,
        use_lightmap_directionality: Optional[bool] = None,
        use_alpha_to_coverage: Optional[bool] = None,
        preintegrated_gf: Optional[bool] = None,
        hq_forward_reflections: Optional[bool] = None,
        blend_sky_light_cubemaps: Optional[bool] = None,
        planar_forward_reflections: Optional[bool] = None,
        normal_curvature_to_roughness: Optional[bool] = None,
        allow_translucent_custom_depth_writes: Optional[bool] = None,
        wireframe: Optional[bool] = None,
        write_depth_to_translucent_material: Optional[bool] = None,
        cast_ray_traced_shadows: Optional[bool] = None,
        apply_fogging: Optional[bool] = None,
        apply_cloud_fogging: Optional[bool] = None,
        is_sky: Optional[bool] = None,
        compute_fog_per_pixel: Optional[bool] = None,
        enable_stencil_test: Optional[bool] = None,
        stencil_compare: Optional[str] = None,
        stencil_ref: Optional[int] = None,
        shading_rate: Optional[str] = None,
        translucency_directional_lighting_intensity: Optional[float] = None,
        translucent_shadow_density_scale: Optional[float] = None,
        translucent_self_shadow_density_scale: Optional[float] = None,
        translucent_self_shadow_second_density_scale: Optional[float] = None,
        translucent_self_shadow_second_opacity: Optional[float] = None,
        translucent_backscattering_exponent: Optional[float] = None,
        translucent_shadow_start_offset: Optional[float] = None,
        translucent_multiple_scattering_extinction: Optional[dict[str, float]] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch settings on a Material or Material Instance Constant.

        Pass only fields to change; omitted fields stay unchanged. An instance accepts physical material
        fields, subsurface_profile, lightmass, and six base overrides; other fields return InvalidRequest.
        clear_overrides disables overrides. A value and a clear for the same field conflict.
        Other asset types return NotMaterial. Allowed values and per-field rules: README `material_set_settings`.
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_SET_SETTINGS,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    domain=domain,
                    blend_mode=blend_mode,
                    shading_model=shading_model,
                    two_sided=two_sided,
                    opacity_mask_clip_value=opacity_mask_clip_value,
                    usages=usages,
                    phys_material=phys_material,
                    phys_material_mask=phys_material_mask,
                    physical_material_map=physical_material_map,
                    decal_blend_mode=decal_blend_mode,
                    decal_response=decal_response,
                    translucency_lighting_mode=translucency_lighting_mode,
                    screen_space_reflections=screen_space_reflections,
                    contact_shadows=contact_shadows,
                    disable_depth_test=disable_depth_test,
                    output_translucent_velocity=output_translucent_velocity,
                    cast_dynamic_shadow_as_masked=cast_dynamic_shadow_as_masked,
                    dithered_lod_transition=dithered_lod_transition,
                    tangent_space_normal=tangent_space_normal,
                    use_material_attributes=use_material_attributes,
                    num_customized_uvs=num_customized_uvs,
                    refraction_mode=refraction_mode,
                    refraction_depth_bias=refraction_depth_bias,
                    blendable_location=blendable_location,
                    blendable_priority=blendable_priority,
                    is_blendable=is_blendable,
                    blendable_output_alpha=blendable_output_alpha,
                    subsurface_profile=subsurface_profile,
                    lightmass=lightmass,
                    clear_overrides=clear_overrides,
                    separate_translucency=separate_translucency,
                    responsive_aa=responsive_aa,
                    dither_opacity_mask=dither_opacity_mask,
                    allow_negative_emissive_color=allow_negative_emissive_color,
                    mobile_separate_translucency=mobile_separate_translucency,
                    write_only_alpha=write_only_alpha,
                    generate_spherical_particle_normals=generate_spherical_particle_normals,
                    emissive_dynamic_area_lighting=emissive_dynamic_area_lighting,
                    block_gi=block_gi,
                    automatically_set_usage=automatically_set_usage,
                    fully_rough=fully_rough,
                    use_full_precision=use_full_precision,
                    use_lightmap_directionality=use_lightmap_directionality,
                    use_alpha_to_coverage=use_alpha_to_coverage,
                    preintegrated_gf=preintegrated_gf,
                    hq_forward_reflections=hq_forward_reflections,
                    blend_sky_light_cubemaps=blend_sky_light_cubemaps,
                    planar_forward_reflections=planar_forward_reflections,
                    normal_curvature_to_roughness=normal_curvature_to_roughness,
                    allow_translucent_custom_depth_writes=allow_translucent_custom_depth_writes,
                    wireframe=wireframe,
                    write_depth_to_translucent_material=write_depth_to_translucent_material,
                    cast_ray_traced_shadows=cast_ray_traced_shadows,
                    apply_fogging=apply_fogging,
                    apply_cloud_fogging=apply_cloud_fogging,
                    is_sky=is_sky,
                    compute_fog_per_pixel=compute_fog_per_pixel,
                    enable_stencil_test=enable_stencil_test,
                    stencil_compare=stencil_compare,
                    stencil_ref=stencil_ref,
                    shading_rate=shading_rate,
                    translucency_directional_lighting_intensity=translucency_directional_lighting_intensity,
                    translucent_shadow_density_scale=translucent_shadow_density_scale,
                    translucent_self_shadow_density_scale=translucent_self_shadow_density_scale,
                    translucent_self_shadow_second_density_scale=translucent_self_shadow_second_density_scale,
                    translucent_self_shadow_second_opacity=translucent_self_shadow_second_opacity,
                    translucent_backscattering_exponent=translucent_backscattering_exponent,
                    translucent_shadow_start_offset=translucent_shadow_start_offset,
                    translucent_multiple_scattering_extinction=translucent_multiple_scattering_extinction,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_set_function_settings(
        path: str,
        description: Optional[str] = None,
        expose_to_library: Optional[bool] = None,
        library_categories: Optional[list[str]] = None,
        prefix_parameter_names: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch description and library exposure on a Material Function.

        library_categories replaces the whole category list. An empty list clears it.
        Other asset types return NotMaterialFunction. Omitted fields stay unchanged.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_SET_FUNCTION_SETTINGS,
                _with_optionals(
                    {"path": path, "compile": compile, "save": save},
                    description=description,
                    expose_to_library=expose_to_library,
                    library_categories=library_categories,
                    prefix_parameter_names=prefix_parameter_names,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_recompile(path: str, save: bool = True, timeout: float = _WRITE_TIMEOUT) -> dict[str, Any]:
        """Recompile a Material, Material Instance Constant, or Material Function.

        Materials call RecompileMaterial. Functions call UpdateMaterialFunction.
        Instances call UpdateMaterialInstance. The result has changed, save_requested,
        saved (true only when a changed asset was persisted), and dirty.
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_RECOMPILE,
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
    def material_search_parameters(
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
        """Find materials or instances that expose a parameter name or value.

        Read-only. At least one of name or value is required. name_match is contains (default),
        eq, or regex. match is eq (default), contains, or regex; contains and regex require a
        string value. value compares numbers with a small tolerance and strings/bools exactly
        in eq mode. path, name_query, and max_assets (1-200) select candidate MaterialInterface
        assets; max_seconds (default 30) bounds the wall time and stopped_reason is limit, time,
        assets, or empty. offset/limit page the accumulated matches (limit 0-500, default 100;
        0 = all rows); max_matches (default 500, max 2000) caps the scan, which
        stops between assets once the page is filled; each asset contributes at most 200 parameters
        and assets that were cut are counted in per_asset_truncated; rows are sorted by asset and
        parameter name before paging; total is
        observed and total_exact is false when the scan stopped early.
        Each match has asset, name, type, value, overridden, and source. The result includes
        assets_scanned, assets_matched, total, total_exact, offset, count, limit, scan_truncated,
        stopped_reason, elapsed_ms, truncated, and errors.
        This loads assets; keep max_assets bounded.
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
            "class": "MaterialInterface",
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
                messages.MATERIAL_LIST_PARAMETERS,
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
                        "overridden": param.get("overridden"),
                        "source": param.get("source"),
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
    def material_set_parameters(
        path: str,
        parameters: list[dict[str, Any]],
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set 1 to 20 global material parameters in one call.

        Each item has type, name, and value. type is scalar, vector, texture, static_switch,
        static_component_mask, or runtime_virtual_texture; font items use font and optional page
        instead of value. Items are applied in order with compile and save disabled. When compile
        is true, material_recompile runs once and the result carries compile; when compile is
        false and save is true, the asset is saved without recompiling.
        Every entry has index, ok, input, and either result or error. failed counts errors;
        ok is true only when every item succeeded. Any failure leaves saved false and the asset
        dirty, so no partial result is written to disk.
        """
        precheck = _batch_precheck(parameters, 20, "parameters")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(
            parameters, ("type", "name", "value", "font", "page")
        )
        if invalid is not None:
            return invalid

        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(parameters):
            kind = str(item.get("type", "")).lower()
            params: dict[str, Any] = {
                "path": path,
                "name": str(item.get("name", "")),
                "compile": False,
                "save": False,
            }
            if kind == "font":
                method = messages.MATERIAL_SET_FONT
                params["font"] = item.get("font", "")
                params["page"] = int(item.get("page", 0))
            else:
                method = _MATERIAL_PARAMETER_SETTERS.get(kind)
                if method is None:
                    failed += 1
                    results.append(
                        {
                            "index": index,
                            "ok": False,
                            "input": item,
                            "error": {
                                "code": "InvalidRequest",
                                "message": "type must be scalar, vector, texture, static_switch, "
                                "static_component_mask, font, or runtime_virtual_texture",
                            },
                        }
                    )
                    continue
                params["value"] = item.get("value")

            response = client.call(method, params, timeout=timeout)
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

        compile_result: dict[str, Any] | None = None
        save_error: dict[str, Any] | None = None
        saved = False
        if failed == 0 and compile:
            response = client.call(
                messages.MATERIAL_RECOMPILE,
                {"path": path, "save": save},
                timeout=timeout,
            )
            if response.get("ok"):
                compile_result = response.get("result")
                result = compile_result if isinstance(compile_result, dict) else {}
                saved = bool(result["saved"]) if "saved" in result else bool(save)
            else:
                save_error = response.get("error")
                compile_result = {"ok": False, "error": save_error}
        elif failed == 0 and save:
            response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout)
            if response.get("ok"):
                result = response.get("result")
                saved = bool(result.get("saved")) if isinstance(result, dict) else False
            else:
                save_error = response.get("error")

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
    def material_get_statistics(path: str, timeout: float = _WRITE_TIMEOUT) -> dict[str, Any]:
        """Get shader statistics, used textures, and current material graph compile errors.

        Waits for the current feature level shader compilation. This does not save the asset.
        vertex_shader_instructions and pixel_shader_instructions are the most expensive representative shaders.
        textures are asset paths. compile_errors are material translator errors.
        A Material Function returns NotMaterialInterface.
                
        """
        return _unwrap(client.call(messages.MATERIAL_GET_STATISTICS, {"path": path}, timeout=timeout))

    @mcp.tool()
    def material_clear_parameter(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Clear one global parameter override on a Material Instance Constant.

        Includes static component mask, font, and runtime virtual texture overrides.
        A Material returns NotMaterialInstance.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CLEAR_PARAMETER,
                {"path": path, "name": name, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_clear_parameters(
        path: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Clear every parameter override on a Material Instance Constant.

        Includes scalar, vector, texture, font, runtime virtual texture, static switch, and static component mask overrides.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CLEAR_PARAMETERS,
                {"path": path, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_set_parent(
        path: str,
        parent: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Set the parent of a Material Instance Constant.

        parent is a Material or Material Instance Constant. A parent chain that includes
        this instance returns CircularParent.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_SET_PARENT,
                {"path": path, "parent": parent, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_list_expressions(
        path: str,
        offset: int = 0,
        limit: int = 200,
    ) -> dict[str, Any]:
        """List expressions on a Material or Material Function.

        id is MaterialExpressionGuid. name is the object name.
        class is the short class name, such as Add for MaterialExpressionAdd.
        inputs include name, expression_id, and output_index. An empty expression_id is disconnected.
        Rows stay in authoring order. offset/limit page them (limit default 200, max 2000; 0 = all);
        the result includes total, offset, limit, count, and truncated.
        A Material Instance returns GraphNotSupported. Comment boxes are omitted.
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_LIST_EXPRESSIONS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def material_get_expression(path: str, expression: str) -> dict[str, Any]:
        """Get one expression, its connections, and editable properties.

        expression is the guid from material_list_expressions, or the object name.
        properties omit expression inputs, Material, Function, and GraphNode.
        Struct property values are Unreal export text.
        """
        return _unwrap(client.call(messages.MATERIAL_GET_EXPRESSION, {"path": path, "expression": expression}))

    @mcp.tool()
    def material_list_property_inputs(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List a Material's property inputs and the expression connected to each.

        A Material Function or Material Instance returns NotMaterial.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.MATERIAL_LIST_PROPERTY_INPUTS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def material_get_function_info(
        path: str, offset: int = 0, limit: int = 100, fields: Optional[list[str]] = None
    ) -> dict[str, Any]:
        """Get a Material Function's description, interface, expressions, and dependencies.

        Returns name, path, description, usage (default, material_layer, material_layer_blend),
        expose_to_library, library_categories, inputs, outputs, dependent_functions, and the
        expression list. Each expression row has name, class, description, x, and y; offset/limit
        page it (limit 0 = all, max 500) and expression_count/expressions_* describe the page.
        inputs rows have name, type, sort_priority, use_preview_value_as_default, and
        preview_value {x, y, z, w}; inputs_total/inputs_truncated describe the bounded list
        (max 2000). outputs rows have name, sort_priority, and description; outputs_total is the
        full count. dependent_functions lists up to 50 referenced Material Function paths
        (dependent_functions_total is the full count). fields projects the expressions, inputs,
        and outputs rows (["*"] is accepted).
        NotMaterialFunction means the asset is not a Material Function.
        """
        result = _unwrap(
            client.call(
                messages.MATERIAL_GET_FUNCTION_INFO,
                {"path": path, "offset": offset, "limit": limit},
            )
        )
        for key in ("expressions", "inputs", "outputs"):
            field_error = _apply_row_fields(result, key, fields)
            if field_error is not None:
                return field_error
        return result

    @mcp.tool()
    def material_add_expression(
        path: str,
        class_name: str,
        x: int = 0,
        y: int = 0,
        expression_asset: str = "",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Add an expression to a Material or Material Function.

        class_name: Add, MaterialExpressionAdd, or /Script/Engine.MaterialExpressionAdd.
        expression_asset assigns a Texture, Material Function, or Material Parameter Collection when the class uses one.
        Comment boxes return InvalidClass.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_ADD_EXPRESSION,
                {
                    "path": path,
                    "class": class_name,
                    "x": x,
                    "y": y,
                    "asset": expression_asset,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_remove_expression(
        path: str,
        expression: str,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Remove one expression and break links to it.

        expression is a guid or object name.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_REMOVE_EXPRESSION,
                {"path": path, "expression": expression, "compile": compile, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_set_expression(
        path: str,
        expression: str,
        x: Optional[int] = None,
        y: Optional[int] = None,
        desc: Optional[str] = None,
        properties: Optional[dict[str, Any]] = None,
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch an expression's position, description, or reflected properties.

        Unknown property names fail. Expression inputs are rejected; use material_connect.
        Struct values are Unreal export text. Numbers and bools are accepted.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_SET_EXPRESSION,
                _with_optionals(
                    {"path": path, "expression": expression, "compile": compile, "save": save},
                    x=x,
                    y=y,
                    desc=desc,
                    properties=properties,
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_connect(
        path: str,
        from_expression: str,
        to_expression: str,
        from_output: str = "",
        to_input: str = "",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Connect one expression output to another expression input.

        An empty from_output or to_input uses the first pin.
        Output names such as R, G, B, and A match mask outputs.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CONNECT,
                {
                    "path": path,
                    "from_expression": from_expression,
                    "to_expression": to_expression,
                    "from_output": from_output,
                    "to_input": to_input,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_connect_property(
        path: str,
        expression: str,
        property: str,
        output: str = "",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Connect an expression output to a Material property input.

        property: base_color, metallic, specular, roughness, anisotropy, normal, tangent, emissive,
        opacity, opacity_mask, world_position_offset, world_displacement, tessellation_multiplier,
        subsurface, clear_coat, clear_coat_roughness, ambient_occlusion, refraction,
        pixel_depth_offset, shading_model, material_attributes, customized_uv0
        through customized_uv7. custom_data0 and custom_data1 are aliases of clear_coat and
        clear_coat_roughness. An empty output uses the first pin.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_CONNECT_PROPERTY,
                {
                    "path": path,
                    "expression": expression,
                    "property": property,
                    "output": output,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def material_disconnect(
        path: str,
        expression: str = "",
        input: str = "",
        property: str = "",
        compile: bool = True,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Disconnect an expression input, or a Material property input.

        Pass expression and input, or property, not both.
        An empty input disconnects the first input.
                
        """
        return _unwrap(
            client.call(
                messages.MATERIAL_DISCONNECT,
                {
                    "path": path,
                    "expression": expression,
                    "input": input,
                    "property": property,
                    "compile": compile,
                    "save": save,
                },
                timeout=timeout,
            )
        )
