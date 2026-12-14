from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import call_many as _call_many, error_response as _error, unwrap as _unwrap, with_optionals as _with_optionals, WRITE_TIMEOUT_SHORT as _WRITE_TIMEOUT


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def curve_create(
        path: str,
        type: str,
        channels: Optional[dict[str, Any]] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Create a CurveFloat, CurveVector, or CurveLinearColor.

        path: /Game/Folder/C_Asset or /Game/Folder/C_Asset.C_Asset
        type: float, vector, or linear_color.
        channels is optional and is written before save. Each channel object requires keys.
        Float uses value. Vector uses x, y, and z. Linear color uses r, g, b, and a.
        A new linear color curve with no channels keeps the editor default black-to-white keys.
        New assets are saved and then marked for add. save=false leaves the package dirty.
        AssetExists means the package already exists.
        InvalidRequest, DuplicateTime, CreateFailed, and SaveFailed are returned on failure.
        """
        params: dict[str, Any] = {"path": path, "type": type, "save": save}
        return _unwrap(
            client.call(
                messages.CURVE_CREATE,
                _with_optionals(params, channels=channels),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curve_get_info(path: str) -> dict[str, Any]:
        """Get a curve's type, channel key counts, and time and value range.

        path: /Game/Folder/C_Asset or /Game/Folder/C_Asset.C_Asset
        A float curve includes is_event.
        A linear color curve includes adjust_hue, adjust_saturation, adjust_brightness,
        adjust_brightness_curve, adjust_vibrance, adjust_min_alpha, and adjust_max_alpha.
        NotCurve means the asset is not a CurveFloat, CurveVector, or CurveLinearColor.
        AssetNotFound means the path is missing.
        """
        return _unwrap(client.call(messages.CURVE_GET_INFO, {"path": path}))

    @mcp.tool()
    def curve_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 curve info payloads.

        Each path matches curve_get_info. The envelope has ok, total, count, failed, and items with
        index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.CURVE_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    def curve_get_keys(
        path: str,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Get every channel on a curve.

        Each channel has pre, post, default, and keys.
        default is null when the curve has no default value.
        Key fields are time, value, interp, tangent_mode, arrive_tangent, leave_tangent,
        tangent_weight, arrive_weight, and leave_weight.
        offset/limit page the keys of every channel (limit 0 = all, max 2000); each channel
        also reports total, offset, limit, count, and truncated. The payload also reports
        channels_total, keys_total, keys_count, and truncated across all channels.
        NotCurve means the asset is not a CurveFloat, CurveVector, or CurveLinearColor.
        """
        return _unwrap(
            client.call(
                messages.CURVE_GET_KEYS,
                {"path": path, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def curve_set_keys(
        path: str,
        channels: dict[str, Any],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Replace one or more channels on a curve.

        Each channel requires keys; an empty array removes that channel's keys. Omitted channels, pre, post, and
        default stay unchanged; default null clears it. interp is linear, constant, or cubic (default cubic);
        tangent_mode is auto, user, or break; tangent_weight is none, arrive, leave, or both. pre/post are
        constant, linear, cycle, cycle_with_offset, oscillate, or none. Duplicate times within 0.0001 return
        DuplicateTime. An unchanged write is not checked out. Each channel accepts at most 2000 keys;
        more returns TooManyItems and writes nothing.
        """
        for channel_name, spec in (channels or {}).items():
            keys = spec.get("keys") if isinstance(spec, dict) else None
            if isinstance(keys, list) and len(keys) > 2000:
                return _error(
                    "TooManyItems",
                    f"channel '{channel_name}' has {len(keys)} keys; the limit is 2000",
                )
        return _unwrap(
            client.call(
                messages.CURVE_SET_KEYS,
                {"path": path, "channels": channels, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def curve_eval(path: str, time: float) -> dict[str, Any]:
        """Evaluate a curve at one time.

        A float curve returns value from GetFloatValue.
        A vector curve returns x, y, and z from GetVectorValue.
        A linear color curve returns r, g, b, and a from GetLinearColorValue, including color adjustments.
        NotCurve means the asset is not a CurveFloat, CurveVector, or CurveLinearColor.
        """
        return _unwrap(client.call(messages.CURVE_EVAL, {"path": path, "time": time}))

    @mcp.tool()
    def curve_set_settings(
        path: str,
        is_event: Optional[bool] = None,
        adjust_hue: Optional[float] = None,
        adjust_saturation: Optional[float] = None,
        adjust_brightness: Optional[float] = None,
        adjust_brightness_curve: Optional[float] = None,
        adjust_vibrance: Optional[float] = None,
        adjust_min_alpha: Optional[float] = None,
        adjust_max_alpha: Optional[float] = None,
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Update float event flag or linear color adjustments.

        At least one setting is required. Omitted settings stay unchanged.
        is_event applies only to a float curve.
        adjust_hue is from 0 to 359. The other adjust fields are from 0 to 1.
        Those fields apply only to a linear color curve.
        A vector curve returns InvalidRequest.
        An unchanged result does not check out.
        InvalidRequest, NotCurve, AssetNotFound, CheckoutFailed, and SaveFailed are returned on failure.
                
        """
        params: dict[str, Any] = {"path": path, "save": save}
        return _unwrap(
            client.call(
                messages.CURVE_SET_SETTINGS,
                _with_optionals(
                    params,
                    is_event=is_event,
                    adjust_hue=adjust_hue,
                    adjust_saturation=adjust_saturation,
                    adjust_brightness=adjust_brightness,
                    adjust_brightness_curve=adjust_brightness_curve,
                    adjust_vibrance=adjust_vibrance,
                    adjust_min_alpha=adjust_min_alpha,
                    adjust_max_alpha=adjust_max_alpha,
                ),
                timeout=timeout,
            )
        )
