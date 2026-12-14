from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import (
    batch_precheck as _batch_precheck,
    error_response as _error,
    unwrap as _unwrap,
    validate_item_keys as _validate_item_keys,
    with_optionals as _with_optionals,
    WRITE_TIMEOUT as _WRITE_TIMEOUT,
)
from unrealmcp.tools import _validation as _v

# kind: (class path, short class name)
_KIND_CLASSES: dict[str, tuple[str, str]] = {
    "texture2d": ("/Script/Engine.Texture2D", "Texture2D"),
    "texture2darray": ("/Script/Engine.Texture2DArray", "Texture2DArray"),
    "texturecube": ("/Script/Engine.TextureCube", "TextureCube"),
    "volumetexture": ("/Script/Engine.VolumeTexture", "VolumeTexture"),
    "texturelightprofile": ("/Script/Engine.TextureLightProfile", "TextureLightProfile"),
    "rendertarget2d": ("/Script/Engine.TextureRenderTarget2D", "TextureRenderTarget2D"),
    "rendertargetcube": ("/Script/Engine.TextureRenderTargetCube", "TextureRenderTargetCube"),
}

_INFO_METHODS = {
    "texture2d": messages.TEXTURE2D_GET_INFO,
    "texture2darray": messages.TEXTURE2DARRAY_GET_INFO,
    "texturecube": messages.TEXTURECUBE_GET_INFO,
    "volumetexture": messages.VOLUMETEXTURE_GET_INFO,
    "texturelightprofile": messages.TEXTURELIGHTPROFILE_GET_INFO,
    "rendertarget2d": messages.RENDERTARGET2D_GET_INFO,
    "rendertargetcube": messages.RENDERTARGETCUBE_GET_INFO,
}

_IMPORT_METHODS = {
    "texture2d": messages.TEXTURE2D_IMPORT,
    "texture2darray": messages.TEXTURE2DARRAY_IMPORT,
    "texturecube": messages.TEXTURECUBE_IMPORT,
    "texturelightprofile": messages.TEXTURELIGHTPROFILE_IMPORT,
}

_REIMPORT_METHODS = {
    "texture2d": messages.TEXTURE2D_REIMPORT,
    "texture2darray": messages.TEXTURE2DARRAY_REIMPORT,
    "texturecube": messages.TEXTURECUBE_REIMPORT,
    "texturelightprofile": messages.TEXTURELIGHTPROFILE_REIMPORT,
}

_IMPORT_ITEM_KEYS = ("file", "path", "kind", "color_space", "replace", "save")


def _kind_for_class(class_name: str) -> Optional[str]:
    if not class_name:
        return None
    normalized = class_name.strip().lower()
    short_name = normalized.rsplit(".", 1)[-1]
    for kind, (class_path, short) in _KIND_CLASSES.items():
        if normalized == class_path.lower() or short_name == short.lower():
            return kind
    return None


def _asset_class(client: EditorClient, path: str) -> tuple[str, Optional[dict[str, Any]]]:
    """Return the asset class path, or an error envelope when the asset is missing."""
    info = client.call(messages.ASSET_GET_INFO, {"path": path})
    if not info.get("ok"):
        return "", info
    row = info.get("result")
    if not isinstance(row, dict):
        return "", _error("UnexpectedResponse", "asset.get_info returned no payload")
    class_name = row.get("resolved_class") if row.get("redirector") else row.get("native_class")
    return str(class_name or ""), None


def _resolve_kind(
    client: EditorClient, path: str, requested: str = "", *, must_exist: bool = True
) -> tuple[Optional[str], Optional[dict[str, Any]]]:
    """Resolve the texture kind from the asset class, falling back to the requested kind."""
    class_name, error = _asset_class(client, path)
    if error is not None:
        code = error.get("error", {}).get("code") if isinstance(error.get("error"), dict) else ""
        if not must_exist and code == "AssetNotFound":
            if not requested:
                return None, _error(
                    "InvalidRequest",
                    "kind is required when the target asset does not exist",
                    {"path": path, "allowed": sorted(_IMPORT_METHODS)},
                )
            if requested not in _IMPORT_METHODS:
                return None, _error(
                    "InvalidRequest",
                    f"kind '{requested}' cannot be imported",
                    {"path": path, "allowed": sorted(_IMPORT_METHODS)},
                )
            return requested, None
        return None, error

    kind = _kind_for_class(class_name)
    if kind is None:
        return None, _error(
            "NotTexture",
            f"'{path}' is {class_name or 'not a texture'}; expected a texture asset",
            {"path": path, "class": class_name, "allowed": sorted(_KIND_CLASSES)},
        )
    if requested and requested != kind:
        return None, _error(
            "KindMismatch",
            f"'{path}' is {kind}, not {requested}",
            {"path": path, "class": class_name, "kind": kind, "requested": requested},
        )
    return kind, None


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def texture_get_info(path: str) -> dict[str, Any]:
        """Get one texture's settings: size, format, sampling, compression, and kind-specific fields.

        Dispatches on the asset class: Texture2D, Texture2DArray, TextureCube, VolumeTexture,
        TextureLightProfile, TextureRenderTarget2D, and TextureRenderTargetCube each report their
        own fields on top of the shared texture settings. NotTexture lists the supported classes.
        """
        kind, error = _resolve_kind(client, path)
        if error is not None:
            return error
        return _unwrap(client.call(_INFO_METHODS[kind], {"path": path}))

    @mcp.tool()
    def texture_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 texture info payloads of any kind.

        Each path matches texture_get_info. ok is true only when every item succeeded. total is
        the input count, count the result count, and failed counts entries that returned an error.
        succeeded, failed_count, and partial report the same counts as the other *_many reads.
        items keeps the input order and every entry has index, ok, input, and either result or error.
        """
        precheck = _batch_precheck(paths, 20, "paths")
        if precheck is not None:
            return precheck
        items: list[dict[str, Any]] = []
        failed = 0
        for index, path in enumerate(paths):
            params = {"path": path}
            kind, error = _resolve_kind(client, path)
            result = error if error is not None else _unwrap(client.call(_INFO_METHODS[kind], params))
            if "error" in result:
                failed += 1
                items.append({"index": index, "ok": False, "input": params, "error": result["error"]})
            else:
                items.append({"index": index, "ok": True, "input": params, "result": result})
        return {
            "ok": failed == 0,
            "total": len(paths),
            "count": len(paths),
            "failed": failed,
            "failed_count": failed,
            "succeeded": len(paths) - failed,
            "partial": 0 < len(paths) - failed < len(paths),
            "items": items,
        }

    @_v.param_rules(clear_color=_v.ObjectKeys(("r", "g", "b", "a")))
    @mcp.tool()
    def texture_create(
        path: str,
        kind: str,
        size_x: Optional[int] = None,
        size_y: Optional[int] = None,
        size: Optional[int] = None,
        format: str = "",
        hdr: bool = False,
        clear_color: Optional[dict[str, Any]] = None,
        source: Optional[str] = None,
        tile_size_x: Optional[int] = None,
        tile_size_y: Optional[int] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a Texture2D, Texture2DArray, VolumeTexture, or texture render target.

        kind is texture2d, texture2darray, volumetexture, rendertarget2d, or rendertargetcube.
        texture2d takes size_x/size_y (1-4096, default 4) and creates an empty BGRA8 texture.
        texture2darray creates an empty array; fill its slices with texture_set_sources.
        rendertarget2d needs size_x, size_y, and format (r8, rg8, rgba8, rgba8_srgb, r16f, rg16f,
        rgba16f, r32f, rg32f, rgba32f, rgb10a2). rendertargetcube needs size and hdr.
        volumetexture takes an optional Texture2D atlas in source plus tile_size_x and tile_size_y.
        Other texture kinds are created by texture_import. AssetExists means the package already exists.
        """
        creatable = (
            "texture2d",
            "texture2darray",
            "volumetexture",
            "rendertarget2d",
            "rendertargetcube",
        )
        if kind not in creatable:
            return _error(
                "InvalidRequest",
                f"kind '{kind}' cannot be created empty; use texture_import",
                {"kind": kind, "allowed": list(creatable)},
            )
        if kind in ("texture2d", "texture2darray"):
            params: dict[str, Any] = {"path": path, "save": save}
            if kind == "texture2d":
                if size_x is not None:
                    params["size_x"] = size_x
                if size_y is not None:
                    params["size_y"] = size_y
            return _unwrap(
                client.call(
                    messages.TEXTURE2D_CREATE
                    if kind == "texture2d"
                    else messages.TEXTURE2DARRAY_CREATE,
                    params,
                    timeout=timeout,
                )
            )
        if kind == "volumetexture":
            params: dict[str, Any] = {"path": path, "save": save}
            return _unwrap(
                client.call(
                    messages.VOLUMETEXTURE_CREATE,
                    _with_optionals(
                        params,
                        source=source,
                        tile_size_x=tile_size_x,
                        tile_size_y=tile_size_y,
                    ),
                    timeout=timeout,
                )
            )
        if kind == "rendertarget2d":
            if not size_x or not size_y or not format:
                return _error(
                    "InvalidRequest",
                    "rendertarget2d requires size_x, size_y, and format",
                )
            params = {"path": path, "size_x": size_x, "size_y": size_y, "format": format, "save": save}
            return _unwrap(
                client.call(
                    messages.RENDERTARGET2D_CREATE,
                    _with_optionals(params, clear_color=clear_color),
                    timeout=timeout,
                )
            )
        if not size:
            return _error("InvalidRequest", "rendertargetcube requires size")
        params = {"path": path, "size": size, "hdr": hdr, "save": save}
        return _unwrap(
            client.call(
                messages.RENDERTARGETCUBE_CREATE,
                _with_optionals(params, clear_color=clear_color),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def texture_import(
        file: str,
        path: str,
        kind: str = "",
        color_space: Optional[str] = None,
        replace: bool = False,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a texture by importing a file; the kind comes from the existing asset class.

        kind is only needed when path does not exist yet: texture2d, texture2darray, texturecube,
        or texturelightprofile. color_space is auto, linear, or srgb. replace is Texture2D only and
        reimports an existing Texture2D in place. Apply compression and sampling afterwards with
        asset_set_properties. A file that does not produce the requested kind is discarded.
        """
        resolved, error = _resolve_kind(client, path, kind, must_exist=False)
        if error is not None:
            return error
        method = _IMPORT_METHODS.get(resolved or "")
        if method is None:
            return _error(
                "InvalidRequest",
                f"kind '{resolved}' cannot be imported",
                {"kind": resolved, "allowed": sorted(_IMPORT_METHODS)},
            )
        if replace and resolved != "texture2d":
            return _error(
                "InvalidRequest",
                "replace is only supported for Texture2D; use texture_reimport for other kinds",
                {"kind": resolved},
            )
        params: dict[str, Any] = {"file": file, "path": path, "save": save}
        if resolved == "texture2d":
            params["replace"] = replace
        return _unwrap(
            client.call(
                method,
                _with_optionals(params, color_space=color_space),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def texture_import_many(items: list[dict[str, Any]]) -> dict[str, Any]:
        """Run texture_import for 1 to 20 parameter sets.

        Each item uses the same keys as texture_import: file, path, kind, color_space, replace,
        and save. Items are committed per item and are not rolled back when a later item fails.
        Every entry has index, ok, input, and either result or error; failed and failed_count
        count sent items that returned an error and saved is true only when every item saved.
        """
        precheck = _batch_precheck(items, 20, "items")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(items, _IMPORT_ITEM_KEYS)
        if invalid is not None:
            return invalid
        results: list[dict[str, Any]] = []
        failed = 0
        for index, item in enumerate(items):
            resolved, error = _resolve_kind(
                client, item.get("path", ""), item.get("kind", ""), must_exist=False
            )
            method = _IMPORT_METHODS.get(resolved or "")
            if error is not None or method is None:
                failed += 1
                failure = error or _error(
                    "InvalidRequest",
                    f"kind '{resolved}' cannot be imported",
                    {"kind": resolved, "allowed": sorted(_IMPORT_METHODS)},
                )
                results.append({"index": index, "ok": False, "input": item, "error": failure["error"]})
                continue
            params: dict[str, Any] = {
                "file": item.get("file", ""),
                "path": item.get("path", ""),
                "save": item.get("save", True),
            }
            if resolved == "texture2d":
                params["replace"] = bool(item.get("replace", False))
            if item.get("color_space") is not None:
                params["color_space"] = item["color_space"]
            response = client.call(method, params, timeout=_WRITE_TIMEOUT)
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
                results.append({"index": index, "ok": False, "input": item, "error": response.get("error")})

        save_requested = all(bool(item.get("save", True)) for item in items)
        saved_count = sum(
            1
            for entry in results
            if entry.get("ok") and isinstance(entry.get("result"), dict) and entry["result"].get("saved")
        )
        saved = failed == 0 and saved_count == len(items)
        return {
            "ok": failed == 0,
            "total": len(items),
            "count": len(items),
            "failed": failed,
            "failed_count": failed,
            "succeeded": len(items) - failed,
            "partial": 0 < len(items) - failed < len(items),
            "saved": saved,
            "save_requested": save_requested,
            "saved_count": saved_count,
            "items": results,
        }

    @mcp.tool()
    def texture_reimport(
        path: str,
        file: Optional[str] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Reimport a texture from its recorded source file, or from file when set.

        The kind is read from the asset class; Texture2D, Texture2DArray, TextureCube, and
        TextureLightProfile are supported. Omitted file uses the first recorded source file.
        Render targets and VolumeTexture are not reimported; rebuild those with texture_create
        or texture_set_source.
        """
        kind, error = _resolve_kind(client, path)
        if error is not None:
            return error
        method = _REIMPORT_METHODS.get(kind or "")
        if method is None:
            return _error(
                "NotReimportable",
                f"{kind} assets are not reimported",
                {"path": path, "kind": kind, "allowed": sorted(_REIMPORT_METHODS)},
            )
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                method,
                _with_optionals(params, file=file),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def texture_set_source(
        path: str,
        source: str,
        tile_size_x: int,
        tile_size_y: int,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Rebuild a VolumeTexture from a Texture2D atlas and explicit tile size.

        tile_size_x and tile_size_y are integers > 0. An unchanged source and tile size does
        not check out. Use texture_set_sources for Texture2DArray source lists.
        """
        kind, error = _resolve_kind(client, path)
        if error is not None:
            return error
        if kind != "volumetexture":
            return _error(
                "WrongTextureKind",
                f"'{path}' is {kind}; texture_set_source applies to VolumeTexture",
                {"path": path, "kind": kind, "allowed": ["volumetexture"]},
            )
        return _unwrap(
            client.call(
                messages.VOLUMETEXTURE_SET_SOURCE,
                {
                    "path": path,
                    "source": source,
                    "tile_size_x": tile_size_x,
                    "tile_size_y": tile_size_y,
                    "save": save,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def texture_set_sources(
        path: str,
        textures: list[str],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace a Texture2DArray source list and rebuild its slices.

        textures is a non-empty list of Texture2D asset paths, at most 512 entries. Every entry
        must be exactly a Texture2D and all slices must share a compatible size and format.
        Use texture_set_source for VolumeTexture atlases.
        """
        kind, error = _resolve_kind(client, path)
        if error is not None:
            return error
        if kind != "texture2darray":
            return _error(
                "WrongTextureKind",
                f"'{path}' is {kind}; texture_set_sources applies to Texture2DArray",
                {"path": path, "kind": kind, "allowed": ["texture2darray"]},
            )
        return _unwrap(
            client.call(
                messages.TEXTURE2DARRAY_SET_SOURCES,
                {"path": path, "textures": textures, "save": save},
                timeout=timeout,
            )
        )
