from __future__ import annotations

import math
import time
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.capture import save_capture
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import batch_precheck as _batch_precheck, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, with_instance_params as _with_instance_params, with_optionals as _with_optionals
from unrealmcp.tools._validation import Enum, IntRange, ListOf, NumberRange, ObjectKeys, param_rules

PIE_COMPACT_FIELDS = ["name", "label", "class", "level", "location"]


def _steps_error(value: Any, index: Optional[int] = None) -> Optional[dict[str, Any]]:
    """Reject a drag step count the C++ layer rejects too: an integer from 1 to 32."""
    valid = not isinstance(value, bool) and isinstance(value, (int, float)) and float(value).is_integer()
    if not valid:
        details: dict[str, Any] = {"parameter": "steps", "allowed": [1, 32], "got": value}
        if index is not None:
            details["index"] = index
        return _error("InvalidRequest", "steps must be an integer from 1 to 32", details)
    if not 1 <= int(value) <= 32:
        details = {"parameter": "steps", "min": 1, "max": 32, "got": int(value)}
        if index is not None:
            details["index"] = index
        return _error("InvalidRequest", "steps must be from 1 to 32", details)
    return None


def _number_error(
    parameter: str,
    value: Any,
    minimum: Optional[float] = None,
    maximum: Optional[float] = None,
) -> Optional[dict[str, Any]]:
    """Reject a non-numeric or out-of-range number the C++ layer rejects too."""
    valid = (
        not isinstance(value, bool)
        and isinstance(value, (int, float))
        and math.isfinite(float(value))
    )
    if valid and minimum is not None and float(value) < minimum:
        valid = False
    if valid and maximum is not None and float(value) > maximum:
        valid = False
    if valid:
        return None
    details: dict[str, Any] = {"parameter": parameter, "got": value}
    if minimum is not None:
        details["min"] = minimum
    if maximum is not None:
        details["max"] = maximum
    bound = ""
    if minimum is not None and maximum is not None:
        bound = f" from {minimum} to {maximum}"
    elif minimum is not None:
        bound = f" >= {minimum}"
    elif maximum is not None:
        bound = f" <= {maximum}"
    return _error("InvalidRequest", f"{parameter} must be a finite number{bound}", details)


def _vector2_error(parameter: str, value: Any) -> Optional[dict[str, Any]]:
    """Reject a vector2 that is not an object with numeric x and y."""
    if (
        not isinstance(value, dict)
        or set(value) - {"x", "y"}
        or not all(
            not isinstance(value.get(axis), bool)
            and isinstance(value.get(axis), (int, float))
            and math.isfinite(float(value[axis]))
            for axis in ("x", "y")
        )
    ):
        return _error(
            "InvalidRequest",
            f"{parameter} must be an object with numeric x and y",
            {"parameter": parameter, "allowed": ["x", "y"], "got": value},
        )
    return None


def _color_error(parameter: str, value: Any) -> Optional[dict[str, Any]]:
    """Reject a color that is not an object with r, g, b and an optional a, each 0-1."""
    if not isinstance(value, dict) or set(value) - {"r", "g", "b", "a"}:
        return _error(
            "InvalidRequest",
            f"{parameter} must be an object with r, g, b, and an optional a",
            {"parameter": parameter, "allowed": ["r", "g", "b", "a"], "got": value},
        )
    for key in ("r", "g", "b"):
        if key not in value:
            return _error(
                "InvalidRequest",
                f"{parameter}.{key} is required",
                {"parameter": parameter, "field": key, "got": value},
            )
    for key in ("r", "g", "b", "a"):
        if key not in value:
            continue
        error = _number_error(f"{parameter}.{key}", value[key], 0.0, 1.0)
        if error is not None:
            return error
    return None


def _range_error(
    parameter: str,
    value: Any,
    minimum: int,
    maximum: Optional[int] = None,
    index: Optional[int] = None,
) -> Optional[dict[str, Any]]:
    """Reject a non-integer or out-of-range integer the C++ layer rejects too."""
    if isinstance(value, bool) or not isinstance(value, (int, float)) or float(value) != int(value):
        details: dict[str, Any] = {"parameter": parameter, "got": value}
        if index is not None:
            details["index"] = index
        bound = f">= {minimum}" if maximum is None else f"from {minimum} to {maximum}"
        return _error("InvalidRequest", f"{parameter} must be an integer {bound}", details)
    number = int(value)
    if number < minimum or (maximum is not None and number > maximum):
        details = {"parameter": parameter, "min": minimum, "got": number}
        if maximum is not None:
            details["max"] = maximum
        if index is not None:
            details["index"] = index
        bound = f">= {minimum}" if maximum is None else f"from {minimum} to {maximum}"
        return _error("InvalidRequest", f"{parameter} must be {bound}", details)
    return None


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def pie_get_status() -> dict[str, Any]:
        """Describe the current Play In Editor or Simulate session.

        playing is true when a session is queued or active. queued means the editor will start it
        on the next tick. active means a play world exists. paused is the editor pause on the
        primary play world. end_requested means stop has been requested and the session has not
        finished. worlds lists in-process PIE worlds. net_mode and num_clients come from the
        session, or from the editor Play settings when no session is queued.
        """
        return _unwrap(client.call(messages.PIE_GET_STATUS))

    @mcp.tool()
    @param_rules(timeout=NumberRange(1, 1800))
    def pie_start(
        mode: str = "play",
        destination: str = "viewport",
        spawn: str = "player_start",
        game_mode: str = "",
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Queue Play In Editor or Simulate on the open editor map.

        mode is play or simulate; simulate ignores spawn and rejects destination new_window. destination is
        viewport or new_window, falling back to a new window when no level viewport is visible. spawn is
        player_start or camera. game_mode overrides the class for this session only. The call returns after
        queueing; poll pie_get_status until active or begun_play. AlreadyPlaying, SessionEnding, NoViewport,
        NoEditorWorld, EditorCompiling, and LightingBuildInProgress are reported.
        """
        params: dict[str, Any] = {
            "mode": mode,
            "destination": destination,
            "spawn": spawn,
        }
        if game_mode:
            params["game_mode"] = game_mode
        return _unwrap(client.call(messages.PIE_START, params, timeout=timeout))

    @mcp.tool()
    @param_rules(timeout=NumberRange(1, 1800))
    def pie_stop(timeout: float = 180.0) -> dict[str, Any]:
        """Request the end of the current play session.

        An active session ends on the next editor tick. A session that is only queued is cancelled.
        The editor is polled for up to one second: stopped means the session is gone, pending means
        it is still tearing down, and waited_ms reports how long the check blocked.
        NotPlaying means nothing is queued, active, or already ending. timeout: seconds to wait.
        """
        return _unwrap(client.call(messages.PIE_STOP, timeout=timeout))

    @mcp.tool()
    def pie_pause() -> dict[str, Any]:
        """Pause every in-process PIE world.

        This is the editor pause, not a game pause set by a PlayerController.
        NotPlaying means the session has not created a play world yet. SessionEnding means stop
        was already requested. Pausing an already paused session returns the current status.
        """
        return _unwrap(client.call(messages.PIE_PAUSE))

    @mcp.tool()
    def pie_resume() -> dict[str, Any]:
        """Resume a paused in-process play session.

        NotPlaying means no play world exists. SessionEnding means stop was already requested.
        Resuming a session that is not paused returns the current status.
        """
        return _unwrap(client.call(messages.PIE_RESUME))

    @mcp.tool()
    def pie_get_player(
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read one local player in a running PIE world.

        Returns controller, pawn, and camera. pawn and camera are null when that object is absent.
        The pawn uses the same actor fields as pie_get_actor, including location and rotation.
        player_index starts at 0. Simulate often has no player and returns PlayerNotFound.
        pie_instance: optional world from pie_get_status. Omit it to use the primary play world.
        """
        return _unwrap(
            client.call(
                messages.PIE_GET_PLAYER,
                _with_instance_params({"player_index": player_index}, pie_instance),
            )
        )

    @mcp.tool()
    def pie_get_entity_info(
        name: str,
        level: str = "",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read game entity fields from a PIE NPC actor through its reflected getters.

        Returns name, class, parent, and whichever of these functions exist on the actor:
        GetNpcId, GetNpcCfgId, GetPlaceId, GetPlaceType, GetFunctionalBuildingNpcPlaceType,
        GetFunctionalBuildingNpcTransform, GetFunctionalBuildingNpcActivated, GetGameEntity,
        GetLockState, IsLocked, IsUnlocked, IsDead.
        pie_instance: optional world from pie_get_status. Omit it to use the primary play world.
        """
        return _unwrap(
            client.call(
                messages.PIE_GET_ENTITY_INFO,
                _with_instance_params({"name": name, "level": level}, pie_instance),
            )
        )

    @mcp.tool()
    @param_rules(
        offset=IntRange(0),
        limit=IntRange(0, 500),
        max_widgets=IntRange(1, 2000),
    )
    def pie_list_widgets(
        offset: int = 0,
        limit: int = 50,
        max_widgets: int = 500,
        fields: Optional[list[str]] = None,
        name: str = "",
        class_name: str = "",
        include_geometry: bool = False,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """List UMG widgets that exist in the running play world.

        Use this to assert UI state that a screenshot cannot express. Each row can carry name,
        class, class_path, path, root_widget, owner, visibility, is_enabled, render_opacity,
        in_viewport, widget_count, widget_component, and geometry. visibility is visible,
        collapsed, hidden, hit_test_invisible, or self_hit_test_invisible.
        name and class_name filter case-insensitively by substring before paging (name matches
        the widget name or full path, class_name the class name or class path), so total is the
        filtered count.
        include_geometry adds the same viewport geometry rows pie_get_widget reports, without a
        second call per widget.
        offset/limit page the rows (limit default 50, max 500, 0 = all); max_widgets bounds the
        enumeration and sets scan_truncated/total_exact. Read one widget with pie_get_widget.
        pie_instance: optional world from pie_get_status. Omit it to use the primary play world.
        """
        params: dict[str, Any] = {
            "offset": offset,
            "limit": limit,
            "max_widgets": max_widgets,
        }
        if fields is not None:
            params["fields"] = fields
        if name:
            params["name"] = name
        if class_name:
            params["class"] = class_name
        if include_geometry:
            params["include_geometry"] = include_geometry
        return _unwrap(client.call(messages.PIE_LIST_WIDGETS, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    @param_rules(
        scope=Enum(("root", "target")),
        max_depth=IntRange(1, 64),
        max_texts=IntRange(1, 1000),
        max_widgets=IntRange(1, 1000),
        max_controls=IntRange(1, 500),
        max_properties=IntRange(1, 500),
        property_offset=IntRange(0),
        entry_offset=IntRange(0),
        entry_limit=IntRange(0, 500),
        max_entries=IntRange(1, 1000),
        max_material_parameters=IntRange(1, 500),
    )
    def pie_get_widget(
        name: str,
        widget: str = "",
        scope: str = "root",
        max_depth: int = 16,
        include_tree: bool = False,
        include_geometry: bool = False,
        max_texts: int = 200,
        max_widgets: int = 300,
        include_controls: bool = False,
        max_controls: int = 200,
        include_properties: bool = False,
        max_properties: int = 100,
        property_fields: Optional[list[str]] = None,
        property_offset: int = 0,
        include_focus: bool = False,
        include_navigation: bool = False,
        include_entries: bool = False,
        entry_offset: int = 0,
        entry_limit: int = 100,
        max_entries: int = 200,
        include_common_ui: bool = False,
        include_material_parameters: bool = False,
        max_material_parameters: int = 100,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read one play-world UMG widget by object name or path.

        Returns name, class, class_path, path, visibility, is_enabled, render_opacity,
        render_scale {x,y}, render_angle, render_pivot {x,y}, in_viewport, owner, widget_count,
        and texts. texts lists every TextBlock/RichTextBlock with widget, class, text, path,
        and owner (the nested UserWidget instance); texts_total and texts_truncated report the
        bound. Nested UserWidget instances are traversed, so child Widget Blueprints inside this
        widget are included.
        scope selects what texts/tree/controls read: root (default) reads the whole widget tree,
        target reads the widget selected by widget. max_depth (1-64, default 16) bounds nesting.
        include_tree adds tree rows (name, class, parent, depth, path, owner, nested, visibility,
        is_enabled) bounded by max_widgets, with tree_truncated and tree_depth_truncated.
        include_geometry adds geometry of the selected target with viewport x/y (widget center),
        left/top/right/bottom, width, height, space (screen or world), and on_screen;
        geometry_target names that widget; when widget selects a descendant, root_geometry reports
        the root widget's geometry. tree rows also carry geometry.
        widget_component is present when the widget belongs to a WidgetComponent: name, class,
        owner, owner_label, space, geometry_mode, draw_size, pivot, draw_at_desired_size,
        two_sided, tick_when_offscreen, manually_redraw, redraw_time, widget_class, and
        world_transform.
        include_focus adds focus: has_keyboard_focus, has_focused_descendants, has_user_focus,
        has_user_focused_descendants, focused_widget, focused_widget_path, and focused_owner.
        include_navigation adds navigation with up/down/left/right/next/previous rows carrying
        rule, target, resolved_widget, and resolved_path.
        include_entries adds list_view when the selected target is a ListView/TileView/GridView:
        num_items, selected_index, selected_item, entries (index, item, item_class, entry_widget,
        entry_class, is_selected, optional geometry), entries_total/offset/count/truncated.
        entry_offset, entry_limit (0-500, 0 = all), and max_entries (1-1000) page and bound it.
        include_common_ui adds the selected target's CommonUI block: button/rotator/tab list/
        activatable/container/carousel/nav bar/switcher/visibility/video/action/bound action bar/
        lazy/load guard/numeric/date. Tab lists add tabs (id/index/button/content/content_class)
        and bound action bars add entries (name/class/is_visible/is_enabled/text).
        include_material_parameters adds material_parameters for an Image (GetDynamicMaterial) or
        RetainerBox (GetEffectMaterial): target, material, material_class, is_dynamic_material,
        parameters (name/type/value), parameters_total/count/truncated. max_material_parameters
        (1-500, default 100) bounds the rows.
        include_controls adds controls rows bounded by max_controls: index, name, class, kind
        (button, checkbox, slider, progress, listview, text, other, editabletext, combobox,
        scrollbox, switcher), visibility, is_enabled,
        render_opacity, plus checked for checkboxes, value/min_value/max_value for sliders,
        percent for progress bars,
        num_items/selected_item/selected_index for list views, active_index/widget_count/
        active_widget for widget switchers, and text for text blocks.
        It also adds animations with name, start_time, end_time, and is_playing, plus the
        *_total/*_truncated pairs for both arrays.
        include_properties adds editable reflected properties of the UUserWidget root, sorted by
        key and bounded by max_properties (1-500, default 100); properties_total and
        properties_truncated report the bound. property_fields keeps only the named properties
        (["*"] for all) and property_offset pages the sorted keys. widget selects a descendant by
        object name or path for those properties and reports it as property_target.
        WidgetNotFound lists close widget names; an ambiguous name returns WidgetAmbiguous with
        details.paths, and WidgetScanTruncated means the walk hit max_widgets/max_depth.
        pie_instance: optional world from pie_get_status.
        """
        params: dict[str, Any] = {
            "name": name,
            "scope": scope,
            "max_depth": max_depth,
            "include_tree": include_tree,
            "include_geometry": include_geometry,
            "include_controls": include_controls,
            "include_properties": include_properties,
            "include_focus": include_focus,
            "include_navigation": include_navigation,
            "include_entries": include_entries,
            "entry_offset": entry_offset,
            "entry_limit": entry_limit,
            "max_entries": max_entries,
            "include_common_ui": include_common_ui,
            "include_material_parameters": include_material_parameters,
            "max_material_parameters": max_material_parameters,
            "max_controls": max_controls,
            "max_properties": max_properties,
            "max_texts": max_texts,
            "max_widgets": max_widgets,
        }
        if widget:
            params["widget"] = widget
        if property_fields is not None:
            params["property_fields"] = property_fields
        params["property_offset"] = property_offset
        return _unwrap(client.call(messages.PIE_GET_WIDGET, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    @param_rules(
        border=ObjectKeys(
            ("texture", "material", "tint", "padding", "horizontal_alignment", "vertical_alignment")
        ),
        input_key=ObjectKeys(("key", "ctrl", "shift", "alt", "cmd"), required=("key",)),
        material_parameters=ObjectKeys(("scalar", "vector", "texture")),
    )
    def pie_set_widget(
        name: str,
        widget: str = "",
        text: Optional[str] = None,
        checked: Optional[bool] = None,
        value: Optional[float] = None,
        percent: Optional[float] = None,
        selected_index: Optional[int] = None,
        active_index: Optional[int] = None,
        visibility: Optional[str] = None,
        is_enabled: Optional[bool] = None,
        focus: Optional[bool] = None,
        selected_option: Optional[str] = None,
        scroll_offset: Optional[float] = None,
        scroll_into_view: Optional[bool] = None,
        scroll_index: Optional[int] = None,
        render_opacity: Optional[float] = None,
        render_scale: Optional[dict[str, float]] = None,
        render_angle: Optional[float] = None,
        render_pivot: Optional[dict[str, float]] = None,
        color_and_opacity: Optional[dict[str, float]] = None,
        image_texture: str = "",
        image_material: str = "",
        text_commit: Optional[bool] = None,
        value_commit: Optional[bool] = None,
        delta: Optional[float] = None,
        is_expanded: Optional[bool] = None,
        blur_strength: Optional[float] = None,
        is_open: Optional[bool] = None,
        text_style_set: str = "",
        tree_expand: Optional[list[dict[str, Any]]] = None,
        expand_all: Optional[bool] = None,
        collapse_all: Optional[bool] = None,
        create_entries: Optional[int] = None,
        reset_entries: Optional[bool] = None,
        slot: Optional[dict[str, Any]] = None,
        common_ui: Optional[dict[str, Any]] = None,
        layout: Optional[dict[str, Any]] = None,
        spin_min: Optional[float] = None,
        spin_max: Optional[float] = None,
        scroll_to: str = "",
        active_widget: str = "",
        border: Optional[dict[str, Any]] = None,
        input_key: Optional[dict[str, Any]] = None,
        style: Optional[dict[str, Any]] = None,
        material_parameters: Optional[dict[str, Any]] = None,
        material_target: Optional[str] = None,
        options_add: Optional[list[str]] = None,
        options_remove: Optional[list[str]] = None,
        options_clear: Optional[bool] = None,
        properties: Optional[dict[str, Any]] = None,
        broadcast: bool = True,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Write text, numeric, selection, visibility, state, or render state on a play-world widget.

        name is the UUserWidget name or path; widget selects a descendant by object name or a
        Panel/Text path, and empty targets the root widget. text sets a TextBlock,
        RichTextBlock, EditableText, EditableTextBox, MultiLineEditableTextBox, or
        MultiLineEditableText (NotTextWidget otherwise); text_commit broadcasts OnTextCommitted
        (OnEnter) with the current or just written text. checked toggles a CheckBox; value sets a
        Slider (clamped to MinValue/MaxValue) or a SpinBox (clamped by its own min/max and
        reported in clamped); value_commit also broadcasts the SpinBox OnValueCommitted (only
        valid with value on a SpinBox); delta sets a SpinBox step size. percent sets a ProgressBar
        (0-1); selected_index sets a ListView selection or a ComboBoxString index (negative clears
        a list selection); active_index switches a WidgetSwitcher through SetActiveWidgetIndex and
        reports active_widget; visibility is visible, collapsed, hidden, hit_test_invisible, or
        self_hit_test_invisible; is_enabled uses SetIsEnabled; focus=true calls SetKeyboardFocus
        on the target; selected_option sets a ComboBoxString selection; scroll_offset calls
        SetScrollOffset on a ScrollBox. scroll_into_view scrolls the nearest ScrollBox ancestor
        so the target is visible; scroll_index calls ListView::ScrollIndexIntoView; the two are
        mutually exclusive.
        is_expanded sets an ExpandableArea and broadcasts OnExpansionChanged; blur_strength
        (0-100) sets a BackgroundBlur; is_open opens or closes a MenuAnchor (MenuOpenFailed when
        the menu cannot open); text_style_set assigns a RichTextBlock TextStyleSet DataTable.
        tree_expand ([{item_index, expanded}], max 64) sets TreeView item expansion, and
        expand_all/collapse_all expand or collapse every TreeView item; the three are mutually
        exclusive. create_entries (0-100) and reset_entries create or reset DynamicEntryBox
        entry widgets.
        slot writes the target's panel slot through the slot setters: CanvasPanelSlot takes
        position/size/anchors/offsets/alignment/auto_size/z_order, GridSlot and UniformGridSlot
        take row/column/spans/layer/nudge plus alignment, Box/Wrap/Overlay/ScrollBox/Border/SizeBox
        slots take padding and alignment, BoxSlot also takes size {value, rule}, WrapBoxSlot takes
        fill_empty_space/fill_span_when_less_than, and SafeZoneSlot takes title_safe. layout writes
        SizeBox (width_override/height_override, <=0 clears), ScaleBox
        (stretch/user_specified_scale/ignore_inherited_scale), SafeZone (pad_left/right/top/bottom),
        BackgroundBlur (blur_strength/apply_alpha_to_blur plus padding and alignment),
        WindowTitleBarArea (padding and alignment), RetainerBox (phase/phase_count/
        render_on_invalidation/render_on_phase/retain_rendering/effect_material/texture_parameter
        and render_requested=true/render_refreshed=not_observable), InvalidationBox (can_cache), or ScrollBox
        (scroll_bar_visibility/always_show_scrollbar/scrollbar_thickness). spin_min/spin_max set a SpinBox range;
        scroll_to (start/end) calls ScrollToStart/ScrollToEnd; active_widget activates the named
        WidgetSwitcher child.
        border writes a Border brush (texture/material/tint/padding/horizontal_alignment/
        vertical_alignment); input_key sets an InputKeySelector selected_key {key, ctrl, shift, alt,
        cmd}; options_add/options_remove/options_clear edit ComboBoxString options (1-64 entries each).
        common_ui writes CommonUI state: CommonButtonBase selected/interaction_enabled/style_asset/
        is_selectable/is_toggleable/min_width/min_height/input_action {data_table,row};
        CommonRotator selected_index/shift_left/shift_right; CommonTabListWidgetBase select_tab/
        register_tab/remove_tab (+button_class for register_tab)/linked_switcher (a sibling
        CommonAnimatedSwitcher name); CommonActivatableWidget activate/deactivate;
        CommonActivatableWidgetContainerBase push_widget_class/pop_widget/clear_widgets;
        CommonWidgetCarousel page_index/next_page/previous_page/begin_auto_scroll/end_auto_scroll;
        CommonWidgetCarouselNavBar linked_carousel (a sibling CommonWidgetCarousel name);
        CommonVisibilityWidgetBase visibility_controls {platform: bool} and
        show_for_gamepad/show_for_mouse_keyboard/show_for_touch; CommonActionWidget input_action
        {data_table,row}/icon_rim_brush {texture|material,tint}; CommonVideoPlayer
        video/play/pause/play_from_start/seek/playback_rate/looping/muted;
        CommonBoundActionBar display_owning_player_actions_only; CommonLoadGuard is_loading/
        loading_text; CommonNumericTextBlock current_value/interpolate_value;
        CommonDateTimeTextBlock timespan_seconds; CommonLazyWidget lazy_content. Other CommonUI
        widgets return NotSupportedForWidget with the allowed families.
        render_opacity (0-1), render_scale {x,y}, render_angle (degrees), and render_pivot {x,y}
        go through the UWidget render setters so the Slate widget updates, unlike a properties patch.
        style writes a runtime style subset through engine setters: image (texture/material/tint/
        draw_as/margin/image_size/color_and_opacity/opacity), text (font/typeface/font_size/color/
        shadow_color/shadow_offset/justification/outline_color/outline_size/letter_spacing/
        strike_texture/strike_color/auto_wrap/min_desired_width), button (state all/normal/hovered/
        pressed/disabled + brush fields + color_and_opacity/background_color), progress (percent/
        fill_color/is_marquee/background_texture/fill_texture/bar_fill_type/border_padding), border
        (brush fields + padding/horizontal_alignment/vertical_alignment), slider (bar_color/
        handle_color), and scroll_box (scroll_bar_visibility/always_show_scrollbar/
        scrollbar_thickness). Unknown keys, kind mismatch, and missing resources are rejected before
        writing; style_readback reports the applied values. It is runtime-only and never saved.
        material_parameters writes {scalar:{name:number}, vector:{name:{r,g,b,a}}, texture:{name:path}}
        on an Image dynamic material or a RetainerBox effect material; material_target is auto (default),
        image, or retainer_effect. Parameter names and types are validated against the material;
        material_parameters_readback echoes the written values and RetainerBox reports
        render_requested=true.
        color_and_opacity {r,g,b,a} (0-1, a defaults to 1) tints an Image, TextBlock, or Button.
        image_texture or image_material (not both) replaces an Image brush through
        SetBrushFromTexture or SetBrushFromMaterial.
        properties patches other editable reflected properties (best effort).
        A field that the target widget does not support returns NotSupportedForWidget with the
        widget class and its allowed fields. broadcast=true also fires the CheckBox/Slider/SpinBox
        game callbacks so the game reacts like a user; broadcast=false only changes the widget
        state.
        Returns widget identity, the before/after value of every written field, applied,
        broadcasted, clamped, and a binding hint. Values may be refreshed by the game on the
        next tick when the widget is bound; the write is runtime-only and is never saved.
        WidgetNotFound lists close widget names; WidgetAmbiguous lists matching paths.
        """
        fields = {
            "text": text,
            "checked": checked,
            "value": value,
            "percent": percent,
            "selected_index": selected_index,
            "active_index": active_index,
            "visibility": visibility,
            "is_enabled": is_enabled,
            "focus": focus,
            "selected_option": selected_option,
            "scroll_offset": scroll_offset,
            "scroll_into_view": scroll_into_view,
            "scroll_index": scroll_index,
            "render_opacity": render_opacity,
            "render_scale": render_scale,
            "render_angle": render_angle,
            "render_pivot": render_pivot,
            "color_and_opacity": color_and_opacity,
            "image_texture": image_texture or None,
            "image_material": image_material or None,
            "text_commit": text_commit,
            "value_commit": value_commit,
            "delta": delta,
            "is_expanded": is_expanded,
            "blur_strength": blur_strength,
            "is_open": is_open,
            "text_style_set": text_style_set or None,
            "tree_expand": tree_expand,
            "expand_all": expand_all,
            "collapse_all": collapse_all,
            "create_entries": create_entries,
            "reset_entries": reset_entries,
            "slot": slot,
            "common_ui": common_ui,
            "layout": layout,
            "spin_min": spin_min,
            "spin_max": spin_max,
            "scroll_to": scroll_to or None,
            "active_widget": active_widget or None,
            "border": border,
            "input_key": input_key,
            "style": style,
            "material_parameters": material_parameters,
            "material_target": material_target,
            "options_add": options_add,
            "options_remove": options_remove,
            "options_clear": options_clear,
            "properties": properties,
        }
        if all(entry is None for entry in fields.values()):
            return _error(
                "InvalidRequest",
                "Provide text, checked, value, percent, selected_index, active_index, visibility, is_enabled, focus, selected_option, scroll_offset, scroll_into_view, scroll_index, render_opacity, render_scale, render_angle, render_pivot, color_and_opacity, image_texture, image_material, text_commit, value_commit, delta, is_expanded, blur_strength, is_open, text_style_set, tree_expand, expand_all, collapse_all, create_entries, reset_entries, slot, common_ui, layout, spin_min, spin_max, scroll_to, active_widget, border, input_key, style, material_parameters, material_target, options_add, options_remove, options_clear, or properties",
            )
        for field_name, value_to_check in (
            ("slot", slot),
            ("common_ui", common_ui),
            ("layout", layout),
            ("border", border),
            ("input_key", input_key),
        ):
            if value_to_check is not None and not isinstance(value_to_check, dict):
                return _error(
                    "InvalidRequest",
                    f"{field_name} must be an object",
                    {"parameter": field_name, "got": value_to_check},
                )
        if scroll_to and scroll_to not in ("start", "end"):
            return _error(
                "InvalidRequest",
                "scroll_to must be start or end",
                {"parameter": "scroll_to", "got": scroll_to},
            )
        for field_name, value_to_check in (("options_add", options_add), ("options_remove", options_remove)):
            if value_to_check is not None:
                if not isinstance(value_to_check, list) or not value_to_check or len(value_to_check) > 64:
                    return _error(
                        "InvalidRequest",
                        f"{field_name} must have from 1 to 64 entries",
                        {"parameter": field_name, "min": 1, "max": 64},
                    )
                for index, item in enumerate(value_to_check):
                    if not isinstance(item, str) or not item:
                        return _error(
                            "InvalidRequest",
                            f"{field_name}[{index}] must be a non-empty string",
                            {"parameter": field_name, "index": index},
                        )
        for field_name, value_to_check in (("spin_min", spin_min), ("spin_max", spin_max)):
            if value_to_check is not None:
                error = _number_error(field_name, value_to_check)
                if error is not None:
                    return error
        if value_commit is not None and value is None:
            return _error(
                "InvalidRequest",
                "value_commit requires value",
                {"parameter": "value_commit"},
            )
        if blur_strength is not None:
            error = _number_error("blur_strength", blur_strength, 0.0, 100.0)
            if error is not None:
                return error
        if delta is not None:
            error = _number_error("delta", delta, 0.0)
            if error is not None:
                return error
        if create_entries is not None:
            if isinstance(create_entries, bool) or not isinstance(create_entries, int):
                return _error(
                    "InvalidRequest",
                    "create_entries must be an integer",
                    {"parameter": "create_entries", "got": create_entries},
                )
            if create_entries < 0 or create_entries > 100:
                return _error(
                    "InvalidRequest",
                    "create_entries must be from 0 to 100",
                    {"parameter": "create_entries", "min": 0, "max": 100, "got": create_entries},
                )
        tree_modes = sum(
            1
            for value_to_check in (
                tree_expand is not None,
                expand_all is not None,
                collapse_all is not None,
            )
            if value_to_check
        )
        if tree_modes > 1:
            return _error(
                "InvalidRequest",
                "tree_expand, expand_all, and collapse_all are mutually exclusive",
                {"parameter": "tree_expand"},
            )
        if tree_expand is not None:
            if not isinstance(tree_expand, list) or not tree_expand or len(tree_expand) > 64:
                return _error(
                    "InvalidRequest",
                    "tree_expand must have from 1 to 64 entries",
                    {"parameter": "tree_expand", "min": 1, "max": 64},
                )
            for index, entry in enumerate(tree_expand):
                if not isinstance(entry, dict) or set(entry) - {"item_index", "expanded"}:
                    return _error(
                        "UnknownParameter",
                        f"tree_expand[{index}] has unknown parameters",
                        {
                            "parameter": "tree_expand",
                            "index": index,
                            "allowed": ["item_index", "expanded"],
                        },
                    )
                item_index = entry.get("item_index")
                if (
                    isinstance(item_index, bool)
                    or not isinstance(item_index, int)
                    or item_index < 0
                ):
                    return _error(
                        "InvalidRequest",
                        f"tree_expand[{index}].item_index must be an integer >= 0",
                        {"parameter": "tree_expand", "index": index, "field": "item_index"},
                    )
                if not isinstance(entry.get("expanded"), bool):
                    return _error(
                        "InvalidRequest",
                        f"tree_expand[{index}].expanded must be a bool",
                        {"parameter": "tree_expand", "index": index, "field": "expanded"},
                    )
        if scroll_into_view is not None and not isinstance(scroll_into_view, bool):
            return _error(
                "InvalidRequest",
                "scroll_into_view must be a bool",
                {"parameter": "scroll_into_view", "got": scroll_into_view},
            )
        if scroll_into_view is not None and scroll_index is not None:
            return _error(
                "InvalidRequest",
                "scroll_into_view and scroll_index are mutually exclusive",
                {"parameter": "scroll_index"},
            )
        if scroll_index is not None:
            if not isinstance(scroll_index, int) or isinstance(scroll_index, bool):
                return _error(
                    "InvalidRequest",
                    "scroll_index must be an integer",
                    {"parameter": "scroll_index", "got": scroll_index},
                )
            if scroll_index < 0:
                return _error(
                    "InvalidRequest",
                    "scroll_index must be >= 0",
                    {"parameter": "scroll_index", "min": 0},
                )
        if active_index is not None:
            active_error = _range_error("active_index", active_index, 0)
            if active_error is not None:
                return active_error
        if render_opacity is not None:
            error = _number_error("render_opacity", render_opacity, 0.0, 1.0)
            if error is not None:
                return error
        if render_angle is not None:
            error = _number_error("render_angle", render_angle)
            if error is not None:
                return error
        for field_name, value_to_check in (
            ("render_scale", render_scale),
            ("render_pivot", render_pivot),
        ):
            if value_to_check is None:
                continue
            error = _vector2_error(field_name, value_to_check)
            if error is not None:
                return error
        if color_and_opacity is not None:
            error = _color_error("color_and_opacity", color_and_opacity)
            if error is not None:
                return error
        if image_texture and image_material:
            return _error(
                "InvalidRequest",
                "image_texture and image_material cannot be combined",
                {"parameter": "image_material", "allowed": ["image_texture", "image_material"]},
            )
        for field_name, value_to_check in (
            ("image_texture", image_texture),
            ("image_material", image_material),
        ):
            if value_to_check and not value_to_check.startswith("/"):
                return _error(
                    "InvalidRequest",
                    f"{field_name} must be an asset path such as /Game/UI/T_Icon",
                    {"parameter": field_name, "got": value_to_check},
                )
        if text_commit is not None and not isinstance(text_commit, bool):
            return _error(
                "InvalidRequest",
                "text_commit must be a bool",
                {"parameter": "text_commit", "got": text_commit},
            )
        params: dict[str, Any] = {"name": name, "broadcast": broadcast}
        if widget:
            params["widget"] = widget
        for key, entry in fields.items():
            if entry is not None:
                params[key] = entry
        if color_and_opacity is not None:
            params["color_and_opacity"] = {
                "r": float(color_and_opacity["r"]),
                "g": float(color_and_opacity["g"]),
                "b": float(color_and_opacity["b"]),
                "a": float(color_and_opacity.get("a", 1.0)),
            }
        return _unwrap(client.call(messages.PIE_SET_WIDGET, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_widget_animation(
        name: str,
        animation: str,
        action: str = "play",
        start_at_time: float = 0.0,
        end_at_time: Optional[float] = None,
        loops: int = 1,
        play_mode: str = "forward",
        speed: float = 1.0,
        restore_state: bool = False,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Control a UMG animation on one play-world widget.

        name is the UUserWidget name or path and animation is the animation's object name.
        action is play, stop, pause, resume, reverse, or seek. play uses start_at_time (0 or
        greater) and play_mode forward/reverse; end_at_time plays only that time range; resume
        continues from the current time; reverse plays backwards; seek sets the current time to
        start_at_time. loops is 0 (infinite) to 10000, speed is 0.01 to 100, and restore_state
        restores the pre-animation state when the animation stops. Returns the widget identity,
        animation, action, is_playing_before/after, current_time_before/after, and the applied
        settings. AnimationNotFound lists close animation names; NotPlaying means no play world.
        """
        allowed_actions = ("play", "stop", "pause", "resume", "reverse", "seek")
        if action not in allowed_actions:
            return _error(
                "InvalidRequest",
                "action must be play, stop, pause, resume, reverse, or seek",
                {"parameter": "action", "allowed": list(allowed_actions)},
            )
        if play_mode not in ("forward", "reverse"):
            return _error(
                "InvalidRequest",
                "play_mode must be forward or reverse",
                {"parameter": "play_mode", "allowed": ["forward", "reverse"]},
            )
        start_error = None
        if isinstance(start_at_time, bool) or not isinstance(start_at_time, (int, float)) or start_at_time < 0:
            start_error = _error(
                "InvalidRequest",
                "start_at_time must be a number >= 0",
                {"parameter": "start_at_time", "min": 0, "got": start_at_time},
            )
        if start_error is not None:
            return start_error
        if end_at_time is not None:
            if action not in ("play", "resume"):
                return _error(
                    "InvalidRequest",
                    "end_at_time is only supported by play and resume",
                    {"parameter": "end_at_time"},
                )
            if not isinstance(end_at_time, (int, float)) or isinstance(end_at_time, bool):
                return _error(
                    "InvalidRequest",
                    "end_at_time must be a number",
                    {"parameter": "end_at_time", "got": end_at_time},
                )
            if end_at_time <= start_at_time:
                return _error(
                    "InvalidRequest",
                    "end_at_time must be greater than start_at_time",
                    {"parameter": "end_at_time", "got": end_at_time},
                )
        loops_error = _range_error("loops", loops, 0, 10000)
        if loops_error is not None:
            return loops_error
        speed_error = None
        if (
            isinstance(speed, bool)
            or not isinstance(speed, (int, float))
            or speed < 0.01
            or speed > 100.0
        ):
            speed_error = _error(
                "InvalidRequest",
                "speed must be a number from 0.01 to 100",
                {"parameter": "speed", "min": 0.01, "max": 100, "got": speed},
            )
        if speed_error is not None:
            return speed_error
        params: dict[str, Any] = {
            "name": name,
            "animation": animation,
            "action": action,
            "start_at_time": start_at_time,
            "loops": loops,
            "play_mode": play_mode,
            "speed": speed,
            "restore_state": restore_state,
        }
        if end_at_time is not None:
            params["end_at_time"] = end_at_time
        return _unwrap(client.call(messages.PIE_WIDGET_ANIMATION, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_get_camera(
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read the active player camera in a running PIE or Simulate world.

        Returns location, rotation, fov, aspect_ratio, the camera manager summary, and view_target
        (the actor the camera is following). player_index selects the local player.
        PlayerNotFound means that player has no controller; CameraNotFound means it has no camera
        manager yet. pie_instance: optional world from pie_get_status.
        """
        params: dict[str, Any] = {"player_index": player_index}
        return _unwrap(client.call(messages.PIE_GET_CAMERA, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_set_camera(
        target: str = "",
        mode: str = "actor",
        fov: Optional[float] = None,
        blend: float = 0.0,
        blend_function: str = "linear",
        restore: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Point the play-world player camera at an actor, the pawn, or restore the original.

        mode is actor (target is required), pawn, or restore. fov (5-170) changes the camera
        FOV; blend (0-10) and blend_function (linear, cubic, ease_in, ease_out, ease_in_out)
        control the transition. restore=true restores the view target and FOV captured before
        the first pie_set_camera call in this play world and reports restored=false when no
        snapshot exists. Returns player_index, mode, view_target, previous_view_target,
        fov_before, fov_after, blend, blend_function, restored, and the current camera.
        The game may override the view target or FOV on later frames; restore only restores
        the snapshot. PlayerNotFound, ActorNotFound (with candidates), and CameraNotFound
        describe unavailable input; the state is runtime-only and is never saved.
        """
        params: dict[str, Any] = {
            "mode": mode,
            "blend": blend,
            "blend_function": blend_function,
            "restore": restore,
            "player_index": player_index,
        }
        if target:
            params["target"] = target
        if fov is not None:
            params["fov"] = fov
        return _unwrap(client.call(messages.PIE_SET_CAMERA, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_get_world_state(pie_instance: Optional[int] = None) -> dict[str, Any]:
        """Read GameMode, GameState, GameInstance, players, and time state of a play world.

        Returns world (name, map, net_mode, time_seconds, time_dilation, game_paused,
        begun_play), game_mode/game_state/game_instance summaries, and players up to 16 rows
        with index, controller, pawn, and player_state (name, class, player_name, score,
        player_number, player_id). player_count and players_truncated bound the list.
        NotPlaying means no play world is active; WorldNotFound means pie_instance does not
        match a loaded play world.
        """
        return _unwrap(
            client.call(messages.PIE_GET_WORLD_STATE, _with_instance_params({}, pie_instance))
        )

    @mcp.tool()
    def pie_input_key(
        key: str,
        event: str = "tap",
        amount: float = 1.0,
        gamepad: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Press, release, or tap one key through the PIE player controller.

        key is an Unreal key name such as SpaceBar, LeftMouseButton, W, or
        Gamepad_FaceButton_Bottom. event is press, release, or tap (press then release).
        amount is from 0 to 1. gamepad routes the event through the gamepad path.
        Returns handled plus pressed/released flags for that controller. Input reaches bound
        actions and axis mappings; it does not type into text boxes or simulate Slate navigation.
        UnknownKey lists example names. pie_instance: optional world from pie_get_status.
        """
        params: dict[str, Any] = {
            "key": key,
            "event": event,
            "amount": amount,
            "gamepad": gamepad,
            "player_index": player_index,
        }
        return _unwrap(client.call(messages.PIE_INPUT_KEY, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_input_axis(
        axis: str,
        value: float,
        delta_time: float = 0.016,
        num_samples: int = 1,
        gamepad: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Feed one axis value through the PIE player controller.

        axis is an axis key such as MouseX, MouseY, Gamepad_LeftX, or Gamepad_LeftY. value is the
        axis delta; delta_time defaults to 0.016 and num_samples to 1. Returns handled for that
        controller. NotAxisKey means the key exists but is not an axis. pie_instance: optional
        world from pie_get_status.
        """
        params: dict[str, Any] = {
            "axis": axis,
            "value": value,
            "delta_time": delta_time,
            "num_samples": num_samples,
            "gamepad": gamepad,
            "player_index": player_index,
        }
        return _unwrap(client.call(messages.PIE_INPUT_AXIS, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_get_movement(
        name: str,
        level: str = "",
        component: str = "",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Read CharacterMovement state from a PIE pawn.

        component selects a movement component by object name or class; empty uses the first
        UCharacterMovementComponent on the actor. MovementNotFound means the actor has none and
        lists nearby component names. Returns movement_mode, custom_mode, is_falling, is_crouching,
        is_swimming, is_flying, is_moving_on_ground, velocity, speed, speed_2d, acceleration,
        max_walk_speed, max_fly_speed, max_swim_speed, gravity_scale, ground_friction,
        braking_deceleration_walking, jump_z_velocity, air_control, and floor {location, normal,
        actor, component, bone} when the pawn is standing on something. pie_instance: optional
        world from pie_get_status.
        """
        params: dict[str, Any] = {"name": name, "level": level, "component": component}
        return _unwrap(
            client.call(messages.PIE_GET_MOVEMENT, _with_instance_params(params, pie_instance))
        )

    @mcp.tool()
    @param_rules(
        events=ListOf(
            ObjectKeys(
                (
                    "type",
                    "x",
                    "y",
                    "button",
                    "to_x",
                    "to_y",
                    "steps",
                    "touch",
                    "touch_index",
                    "delta",
                ),
                required=("type",),
            ),
            max_items=32,
        ),
        steps=IntRange(1, 32),
        touch_index=IntRange(0, 9),
        interval_ms=IntRange(0, 1000),
        player_index=IntRange(0),
    )
    def pie_pointer(
        x: Optional[float] = None,
        y: Optional[float] = None,
        action: str = "click",
        button: str = "left",
        to_x: Optional[float] = None,
        to_y: Optional[float] = None,
        steps: int = 8,
        events: Optional[list[dict[str, Any]]] = None,
        touch: bool = False,
        touch_index: int = 0,
        interval_ms: int = 0,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Inject real Slate pointer events into the play viewport.

        Coordinates are viewport pixels with (0, 0) at the top-left, the same space as
        pie_hit_test and level_capture images. action is move, down, up, click (move + down +
        up) or drag (down, `steps` interpolated moves, up at to_x/to_y); steps is an integer
        from 1 to 32, and an out-of-range or non-integer value returns InvalidRequest. Events are routed
        through FSlateApplication, so they hit UMG buttons and the game viewport like a device
        pointer; pie_input_key only reaches key and axis mappings.
        events overrides the single-event arguments and sends rows in order (max 32), which
        lets a caller hold a button across calls (down now, up later). An event type of wheel
        takes delta (-10 to 10, default 1, 0 rejected) and routes a mouse-wheel event at x/y;
        wheel cannot be combined with touch. Rows echo delta.
        touch routes the events through FSlateApplication touch input (OnTouchStarted/Moved/
        Ended) instead of mouse; each event row may override it with its own touch field, and
        handled then means the touch pointer was accepted rather than a widget handled it.
        touch_index (0-9) selects the touch finger; each event row may override it with its own
        touch_index so a caller can hold two fingers down across calls. Rows echo touch_index.
        In addition to steps, touch_index, interval_ms, and player_index are rejected with
        InvalidRequest when they are out of range.
        interval_ms (0-1000) waits between steps of a batch, capped at 2000 ms per call; it
        runs on the game thread, so the engine does not tick while it waits.
        OutsideViewport means the point is outside the game viewport; NoWidgetPath means no
        Slate widget was found under it. Returns viewport_x, viewport_y, count, failed,
        pressed_buttons_remaining and per-event rows with handled, path_ok, steps and leaf.
        """
        for parameter, value, minimum, maximum in (
            ("player_index", player_index, 0, None),
            ("touch_index", touch_index, 0, 9),
            ("interval_ms", interval_ms, 0, 1000),
        ):
            range_error = _range_error(parameter, value, minimum, maximum)
            if range_error is not None:
                return range_error
        if events is not None:
            payload = [dict(item) for item in events]
            if not payload:
                return _error("InvalidRequest", "events must not be empty")
        else:
            if x is None or y is None:
                return _error("InvalidRequest", "x and y are required when events is omitted")
            item: dict[str, Any] = {"type": action, "x": x, "y": y, "button": button}
            if action == "drag":
                if to_x is None or to_y is None:
                    return _error("InvalidRequest", "drag needs to_x and to_y")
                item["to_x"] = to_x
                item["to_y"] = to_y
                item["steps"] = steps
            payload = [item]

        for index, row in enumerate(payload):
            if "touch_index" in row:
                touch_error = _range_error("touch_index", row["touch_index"], 0, 9, index)
                if touch_error is not None:
                    return touch_error
            if str(row.get("type", "click")).lower() == "drag" and "steps" in row:
                steps_error = _steps_error(row["steps"], index)
                if steps_error is not None:
                    return steps_error

        def _send(rows: list[dict[str, Any]]) -> dict[str, Any]:
            body: dict[str, Any] = {
                "events": rows,
                "touch": touch,
                "touch_index": touch_index,
                "interval_ms": interval_ms,
                "player_index": player_index,
            }
            return _unwrap(
                client.call(messages.PIE_POINTER, _with_instance_params(body, pie_instance), timeout=60.0)
            )

        last_type = str(payload[-1].get("type", "click")).lower()
        if touch and (last_type == "click" or (len(payload) > 1 and last_type == "up")):
            # A touch release is only useful in a later frame than the press; one protocol call
            # runs as a single game-thread task, so press and release go out separately.
            if last_type == "click":
                row = {key: value for key, value in payload[-1].items() if key != "type"}
                head = payload[:-1] + [dict(row, type="down")]
                tail = [dict(row, type="up")]
            else:
                head, tail = payload[:-1], payload[-1:]
            first = _send(head)
            if "error" in first:
                return first
            time.sleep(max(interval_ms, 50) / 1000.0)
            second = _send(tail)
            if "error" in second:
                first["error"] = second["error"]
                return first
            rows = [dict(row) for row in first.get("events", []) if isinstance(row, dict)]
            rows.extend(dict(row) for row in second.get("events", []) if isinstance(row, dict))
            for index, row in enumerate(rows):
                row["index"] = index
            merged = dict(second)
            merged["events"] = rows
            merged["count"] = len(rows)
            merged["failed"] = int(first.get("failed", 0)) + int(second.get("failed", 0))
            return merged
        return _send(payload)

    @mcp.tool()
    def pie_gesture(
        kind: str,
        x: float,
        y: float,
        to_x: Optional[float] = None,
        to_y: Optional[float] = None,
        second_x: Optional[float] = None,
        second_y: Optional[float] = None,
        second_to_x: Optional[float] = None,
        second_to_y: Optional[float] = None,
        steps: int = 8,
        duration_ms: int = 300,
        hold_ms: int = 600,
        touch: bool = True,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Run a swipe, pinch, or long press as real pointer events across frames.

        kind is swipe (x,y to to_x,to_y), pinch (first finger x,y to to_x,to_y and second
        finger second_x,second_y to second_to_x,second_to_y), or long_press (hold x,y for
        hold_ms). Coordinates are viewport pixels, the same space as pie_pointer.
        steps (1-32, out-of-range or non-integer returns InvalidRequest) and duration_ms (0-20000) shape
        the movement; hold_ms (0-10000) shapes the
        long press. Each phase is sent as its own pie_pointer request with a short pause so the
        game ticks between them, which is what makes held and two-finger gestures observable.
        touch defaults to true and uses touch_index 0 and 1. Returns ok (no failed event),
        kind, phases, events rows (phase, step, touch_index, x, y, handled), total, count,
        failed, failed_count, succeeded, partial, and elapsed_ms.
        InvalidRequest rejects a missing target or an unknown kind; protocol errors are
        returned as-is. Pointer injection is best effort: a widget or the game may consume or
        ignore a gesture, so check the handled rows.
        """
        allowed = {"swipe", "pinch", "long_press"}
        if kind not in allowed:
            return _error(
                "InvalidRequest",
                f"kind must be one of {', '.join(sorted(allowed))}",
                {"parameter": "kind", "allowed": sorted(allowed)},
            )
        player_error = _range_error("player_index", player_index, 0)
        if player_error is not None:
            return player_error
        if kind == "long_press":
            if hold_ms < 0 or hold_ms > 10000:
                return _error("InvalidRequest", "hold_ms must be from 0 to 10000")
        else:
            if to_x is None or to_y is None:
                return _error("InvalidRequest", f"{kind} needs to_x and to_y")
            if duration_ms < 0 or duration_ms > 20000:
                return _error("InvalidRequest", "duration_ms must be from 0 to 20000")
        if kind == "pinch" and (second_x is None or second_y is None
                                or second_to_x is None or second_to_y is None):
            return _error("InvalidRequest", "pinch needs second_x, second_y, second_to_x, second_to_y")
        steps_error = _steps_error(steps)
        if steps_error is not None:
            return steps_error
        steps = int(steps)
        step_pause = 0.0 if kind == "long_press" else max(0.01, min(duration_ms / 1000.0 / steps, 0.2))

        started = time.monotonic()
        phases: list[str] = []
        rows: list[dict[str, Any]] = []
        failed = 0

        def _send_one(event: dict[str, Any]) -> dict[str, Any]:
            body: dict[str, Any] = {
                "events": [event],
                "touch": touch,
                "touch_index": event.get("touch_index", 0),
                "player_index": player_index,
            }
            return _unwrap(client.call(messages.PIE_POINTER, _with_instance_params(body, pie_instance), timeout=60.0))

        def _dispatch(phase: str, event: dict[str, Any]) -> dict[str, Any] | None:
            nonlocal failed
            phases.append(phase)
            response = _send_one(event)
            if "error" in response:
                return response
            for row in response.get("events", []) or []:
                if isinstance(row, dict):
                    row = dict(row)
                    row["phase"] = phase
                    rows.append(row)
            failed += int(response.get("failed", 0) or 0)
            return None

        def _point(finger: int, px: float, py: float, event_type: str) -> dict[str, Any]:
            return {
                "type": event_type,
                "x": px,
                "y": py,
                "touch": touch,
                "touch_index": finger,
            }

        fingers = [
            (0, x, y, None if to_x is None else to_x, None if to_y is None else to_y),
        ]
        if kind == "pinch":
            fingers.append((1, second_x, second_y, second_to_x, second_to_y))

        error: dict[str, Any] | None = None
        for finger, sx, sy, _, _ in fingers:
            error = _dispatch("down", _point(finger, sx, sy, "down"))
            if error is not None:
                return error

        if kind == "long_press":
            time.sleep(max(0.0, hold_ms / 1000.0))
            error = _dispatch("up", _point(0, x, y, "up"))
            if error is not None:
                return error
        else:
            for step in range(1, steps + 1):
                alpha = step / steps
                for finger, sx, sy, tx, ty in fingers:
                    error = _dispatch(
                        "move",
                        _point(finger, sx + (tx - sx) * alpha, sy + (ty - sy) * alpha, "move"),
                    )
                    if error is not None:
                        return error
                    if step_pause:
                        time.sleep(step_pause)
            for finger, sx, sy, tx, ty in fingers:
                error = _dispatch("up", _point(finger, tx, ty, "up"))
                if error is not None:
                    return error

        return {
            "ok": failed == 0,
            "kind": kind,
            "phases": phases,
            "events": rows,
            "total": len(rows),
            "count": len(rows),
            "failed": failed,
            "failed_count": failed,
            "succeeded": len(rows) - failed,
            "partial": 0 < len(rows) - failed < len(rows),
            "elapsed_ms": int((time.monotonic() - started) * 1000),
        }

    @mcp.tool()
    def pie_hit_test(
        x: Optional[float] = None,
        y: Optional[float] = None,
        max_chain: int = 8,
        trace_channel: str = "visibility",
        player_index: int = 0,
        widget: str = "",
        widget_owner: str = "",
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Report what sits under one viewport point or at a widget's center.

        Pass x and y, or widget (and optional widget_owner for a descendant). widget tests the
        center of that widget and cannot be combined with x/y. Returns target (name, class, path,
        center {x,y}, on_screen) and hits_target when a widget selector is used, plus the Slate
        widget chain (leaf first) with name, class, path, visibility, is_enabled, interactive and
        kind (umg or slate), chain_total/chain_truncated, is_game_viewport for whether the leaf is
        the play viewport, and world: the result of a screen-position trace with trace_channel
        (visibility, camera, world_static, world_dynamic) as blocked, actor, component, bone,
        distance, location, normal, physical_material. Use it to tell a UMG hit from a clickable
        ground point before calling pie_pointer. OutsideViewport, NoWidgetPath, WidgetNotFound,
        WidgetAmbiguous, NotInViewport, and WidgetOffscreen describe unusable points or targets.
        """
        player_error = _range_error("player_index", player_index, 0)
        if player_error is not None:
            return player_error
        if widget:
            if x is not None or y is not None:
                return _error(
                    "InvalidRequest",
                    "widget cannot be combined with x and y",
                    {"parameter": "widget"},
                )
        elif x is None or y is None:
            return _error(
                "InvalidRequest",
                "x and y are required unless widget is set",
                {"parameter": "x" if x is None else "y"},
            )
        if widget_owner and not widget:
            return _error(
                "InvalidRequest",
                "widget_owner requires widget",
                {"parameter": "widget_owner"},
            )
        params: dict[str, Any] = {
            "max_chain": max_chain,
            "trace_channel": trace_channel,
            "player_index": player_index,
        }
        if widget:
            params["widget"] = widget
            if widget_owner:
                params["widget_owner"] = widget_owner
        else:
            params["x"] = x
            params["y"] = y
        return _unwrap(client.call(messages.PIE_HIT_TEST, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    def pie_click_widget(
        name: str,
        index: int = 0,
        method: str = "broadcast",
        control: str = "button",
        value: Optional[float] = None,
        direction: str = "",
        tab_id: str = "",
        entry_index: Optional[int] = None,
        max_buttons: int = 64,
        max_controls: int = 64,
        touch: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Click a control inside a play-world widget.

        name is the UUserWidget name or path (pie_list_widgets). control is button (default),
        auto, any, checkbox, slider, listview, treeview, spinbox, combobox, scrollbox,
        switcher, expandable_area, menu_anchor, background_blur, throbber, input_key_selector,
        multiline_text, dynamic_entry_box, common_button, common_rotator, common_tab_list,
        common_carousel, common_nav_bar, common_action, or common_switcher; auto covers
        buttons (including CommonButtonBase), checkboxes, sliders, and list views, while any
        also includes text and other widgets.
        Controls are collected in
        tree order, including nested user widgets, and index selects one; the response adds a
        control row with the same fields as pie_get_widget(include_controls=true).
        entry_index (listview/tile/tree only) selects a ListView item by index and clicks its
        displayed entry widget with method=pointer; an item that is not displayed returns
        EntryNotDisplayed with item_index, displayed_first, displayed_last, displayed_total, and
        item_count, and the response adds entry {entry_widget, entry_index, item_index, item_name}.
        method broadcast fires the bound delegate and reports bound: OnClicked for buttons,
        a toggle plus OnCheckStateChanged for checkboxes, and SetValue plus OnValueChanged for
        sliders (pass value). common_button broadcasts CommonButtonBase OnClicked; common_rotator
        shifts left/right by direction (left/previous or right/next, default right) and reports
        the shift path in click_path; common_carousel advances by direction (next/previous) or
        jumps to the integer page in value; common_switcher activates the integer page in value and
        reports SetActiveWidgetIndex; common_tab_list selects the tab named by tab_id and
        returns TabNotFound when it is not registered; menu_anchor toggles IsOpen and reports
        SetIsOpen (popup entries are not addressable, popup_entries_supported=false). List views and other widgets only support
        method pointer, which
        routes a real Slate down/up at the control center and also works when the control
        handles clicks itself; touch sends that down/up as touch.
        ButtonNotFound lists button-like descendants for control=button; ControlNotFound lists
        close control names for other kinds. WidgetNotFound lists close widget names.
        OutsideViewport means the control center is not inside the play viewport.
        """
        player_error = _range_error("player_index", player_index, 0)
        if player_error is not None:
            return player_error
        params: dict[str, Any] = {
            "name": name,
            "index": index,
            "method": method,
            "control": control,
            "max_buttons": max_buttons,
            "max_controls": max_controls,
            "touch": touch,
            "player_index": player_index,
        }
        if value is not None:
            params["value"] = value
        if direction:
            params["direction"] = direction
        if tab_id:
            params["tab_id"] = tab_id
        if entry_index is not None:
            params["entry_index"] = entry_index
        return _unwrap(client.call(messages.PIE_CLICK_WIDGET, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    @param_rules(
        steps=IntRange(2, 32),
        interval_ms=IntRange(0, 1000),
        user_index=IntRange(0, 9),
        touch_index=IntRange(0, 9),
        button=Enum(("left", "right", "middle")),
    )
    def pie_drag_widget(
        name: str,
        widget: str = "",
        to_widget: str = "",
        to_x: Optional[float] = None,
        to_y: Optional[float] = None,
        steps: int = 8,
        interval_ms: int = 0,
        button: str = "left",
        touch: bool = False,
        user_index: int = 0,
        touch_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Drag from one play-world widget to another and read the UMG drag operation.

        name is the host UUserWidget; widget is the drag source (empty = root). The destination is
        to_widget (a widget name/path) or viewport pixels to_x/to_y; the two forms are mutually
        exclusive. The pointer is pressed at the source center, moved through steps (2-32, default
        8), and released. The source must request DetectDrag from its mouse-down handler; otherwise
        the result is DragNotStarted with details.hint. PIE pointer writes are runtime-only.
        Returns drag_started, drop_completed, is_drag_dropping_after_release, handled,
        path_failures, source, target, steps (x/y/path_ok/handled/dragging), and operation
        (class/payload_class/payload_name/payload_path/default_drag_visual/pivot/offset_x/offset_y)
        when the drag operation is observable. interval_ms (0-1000) separates move events on the
        game thread; touch=true uses the touch channel.
        """
        if to_widget and (to_x is not None or to_y is not None):
            return _error(
                "InvalidRequest",
                "to_widget and to_x/to_y are mutually exclusive",
                {"parameter": "to_widget"},
            )
        if not to_widget and (to_x is None or to_y is None):
            return _error(
                "InvalidRequest",
                "to_widget or both to_x and to_y are required",
                {"parameter": "to_widget"},
            )
        params: dict[str, Any] = {
            "name": name,
            "steps": steps,
            "interval_ms": interval_ms,
            "button": button,
            "touch": touch,
            "user_index": user_index,
            "touch_index": touch_index,
        }
        if widget:
            params["widget"] = widget
        if to_widget:
            params["to_widget"] = to_widget
        else:
            params["to_x"] = to_x
            params["to_y"] = to_y
        return _unwrap(client.call(messages.PIE_DRAG_WIDGET, _with_instance_params(params, pie_instance)))

    @mcp.tool()
    @param_rules(
        locations=ListOf(
            ObjectKeys(("x", "y", "z"), required=("x", "y", "z")),
            max_items=256,
        )
    )
    def pie_project(
        mode: str = "world_to_screen",
        locations: Optional[list[dict[str, Any]]] = None,
        location: Optional[dict[str, Any]] = None,
        x: Optional[float] = None,
        y: Optional[float] = None,
        trace: bool = False,
        trace_channel: str = "visibility",
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Convert between world positions and viewport pixels.

        mode world_to_screen takes locations (array of {x, y, z}) or a single location and
        returns per point projected, x, y and on_screen. mode screen_to_world takes x and y
        and returns origin, direction, and with trace=true the world hit (blocked, actor,
        component, distance, location, normal) for trace_channel.
        Points are viewport pixels, matching pie_pointer and pie_hit_test. PlayerNotFound
        means the player has no controller; OutsideViewport rejects a screen point outside
        the viewport; ProjectionFailed means the point cannot be deprojected.
        """
        params: dict[str, Any] = {
            "mode": mode,
            "player_index": player_index,
            "trace": trace,
            "trace_channel": trace_channel,
        }
        if locations is not None:
            params["locations"] = locations
        if location is not None:
            params["location"] = location
        if x is not None:
            params["x"] = x
        if y is not None:
            params["y"] = y
        return _unwrap(client.call(messages.PIE_PROJECT, _with_instance_params(params, pie_instance)))

    def _click_viewport_point(
        screen_x: float,
        screen_y: float,
        button: str,
        player_index: int,
        pie_instance: Optional[int],
        touch: bool = False,
    ) -> dict[str, Any]:
        return pie_pointer(
            x=screen_x,
            y=screen_y,
            action="click",
            button=button,
            touch=touch,
            player_index=player_index,
            pie_instance=pie_instance,
        )

    @mcp.tool()
    def pie_click_ground(
        location: Optional[dict[str, Any]] = None,
        x: Optional[float] = None,
        y: Optional[float] = None,
        button: str = "left",
        touch: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Tap a ground point with a real pointer event, the click-to-move path.

        Pass location {x, y, z} to project a world point first, or viewport x/y directly.
        This is the same event a device tap produces: the game decides whether the hero
        walks, so blocked tiles, fog and UI occlusion behave exactly like a real click.
        touch sends FSlateApplication touch input instead of a mouse click; games whose
        gameplay binds InputTouch need touch=true, because Slate only converts
        mouse to touch on machines with a digitizer.
        Returns the pie.pointer payload. NotProjectable and OutsideViewport describe points
        that do not land inside the viewport.
        """
        if location is None and (x is None or y is None):
            return _error("InvalidRequest", "pass location or both x and y")
        screen_x = x
        screen_y = y
        if location is not None:
            projected = _unwrap(
                client.call(
                    messages.PIE_PROJECT,
                    _with_instance_params(
                        {"mode": "world_to_screen", "location": location, "player_index": player_index},
                        pie_instance,
                    ),
                )
            )
            if "error" in projected:
                return projected
            if not projected.get("projected"):
                return _error("NotProjectable", "location cannot be projected into the viewport")
            if not projected.get("on_screen"):
                return _error(
                    "OutsideViewport",
                    f"projected point ({projected.get('x')}, {projected.get('y')}) is outside the viewport",
                )
            screen_x = float(projected["x"])
            screen_y = float(projected["y"])
        return _click_viewport_point(float(screen_x), float(screen_y), button, player_index, pie_instance, touch)

    @mcp.tool()
    def pie_click_actor(
        name: str,
        level: str = "",
        button: str = "left",
        touch: bool = False,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Click a play-world actor at its current location with a real pointer event.

        Reads the actor location with pie.get_actor, projects it and taps that viewport point,
        so selection, visiting and lock-on follow the game's own click handling. touch sends
        touch input instead of a mouse click (see pie_click_ground). ActorNotFound lists close
        names; NotProjectable and OutsideViewport describe actors that are not on screen.
        Returns the pie.pointer payload.
        """
        actor = _unwrap(
            client.call(
                messages.PIE_GET_ACTOR,
                _with_instance_params({"name": name, "level": level}, pie_instance),
            )
        )
        if "error" in actor:
            return actor
        location = actor.get("location")
        if not isinstance(location, dict):
            return _error("UnexpectedResponse", "pie.get_actor returned no location")
        return pie_click_ground(
            location=location,
            button=button,
            touch=touch,
            player_index=player_index,
            pie_instance=pie_instance,
        )

    @mcp.tool()
    def pie_pan_camera(
        dx: float = 0.0,
        dy: float = 0.0,
        dz: float = 0.0,
        player_index: int = 0,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Shift the followed camera by a world-space delta, runtime only.

        Reads the active camera with pie.get_camera and moves its view_target actor, so the
        view pans without a pointer drag. Nothing is saved; the offset lasts until the play
        session ends or the game moves the camera again. CameraTargetNotFound means the
        camera does not follow an actor, so move it with level_set_transform instead.
        """
        camera = _unwrap(
            client.call(messages.PIE_GET_CAMERA, _with_instance_params({"player_index": player_index}, pie_instance))
        )
        if "error" in camera:
            return camera
        target = camera.get("view_target")
        target_name = target.get("name") if isinstance(target, dict) else None
        if not target_name:
            return _error("CameraTargetNotFound", "The active camera does not follow an actor")
        actor = _unwrap(
            client.call(messages.PIE_GET_ACTOR, _with_instance_params({"name": target_name}, pie_instance))
        )
        if "error" in actor:
            return actor
        location = actor.get("location")
        if not isinstance(location, dict):
            return _error("UnexpectedResponse", f"pie.get_actor returned no location for {target_name}")
        params: dict[str, Any] = {
            "name": target_name,
            "location": {
                "x": float(location.get("x", 0.0)) + dx,
                "y": float(location.get("y", 0.0)) + dy,
                "z": float(location.get("z", 0.0)) + dz,
            },
        }
        if pie_instance is not None:
            params["pie_instance"] = pie_instance
        return _unwrap(client.call(messages.PIE_SET_TRANSFORM, params))

    @mcp.tool()
    @param_rules(
        until=ObjectKeys(
            ("kind", "name", "level", "component", "property", "value", "tolerance"),
            required=("kind",),
        ),
        timeout=NumberRange(1, 600),
        poll=NumberRange(0.05, 1),
    )
    def pie_wait(
        condition: Optional[str] = None,
        world_seconds: Optional[float] = None,
        until: Optional[dict[str, Any]] = None,
        timeout: float = 30.0,
        poll: float = 0.25,
        pie_instance: Optional[int] = None,
    ) -> dict[str, Any]:
        """Poll the play session until a session state or an observation holds.

        condition is active (default), inactive, begun_play or paused; world_seconds instead
        waits until the play world clock reaches that value. until waits for an observation:
        {kind: actor_exists|actor_gone|widget_exists|property_equals, name, level?, component?,
        property?, value?, tolerance?}. until cannot be combined with condition or
        world_seconds. property_equals compares the property payload value, using tolerance
        (default 1e-4) for numbers. The call blocks up to timeout seconds (max 600) and polls
        every poll seconds (0.05 to 1). Returns the final pie_get_status payload plus
        condition or until and elapsed_ms, or WaitTimeout with the last observation.
        pie_instance selects the play world for until checks; status covers every play world.
        """

        def _check_until(spec: dict[str, Any], kind: str, tolerance: float, instance: Optional[int]):
            params: dict[str, Any] = {"name": spec.get("name", "")}
            if spec.get("level"):
                params["level"] = spec["level"]
            if spec.get("component"):
                params["component"] = spec["component"]
            if spec.get("property"):
                params["property"] = spec["property"]
            if kind in ("actor_exists", "actor_gone"):
                response = client.call(messages.PIE_GET_ACTOR, _with_instance_params(dict(params), instance))
            elif kind == "widget_exists":
                response = client.call(messages.PIE_GET_WIDGET, _with_instance_params({"name": params["name"]}, instance))
            else:
                response = client.call(messages.PIE_GET_PROPERTY, _with_instance_params(params, instance))
            if response.get("ok"):
                body = response.get("result") if isinstance(response.get("result"), dict) else {}
                if kind == "actor_gone":
                    return False, {"found": True}, None
                if kind == "property_equals":
                    observed = body.get("value")
                    expected = spec.get("value")
                    if isinstance(observed, (int, float)) and isinstance(expected, (int, float)):
                        reached = abs(float(observed) - float(expected)) <= tolerance
                    else:
                        reached = observed == expected
                    return reached, {"value": observed, "expected": expected}, None
                return True, {"found": True}, None
            code = (response.get("error") or {}).get("code")
            if code in ("NotPlaying", "WorldNotFound"):
                return False, {"error": code}, response
            if kind == "actor_gone":
                return code == "ActorNotFound", {"error": code}, None
            return False, {"error": code}, None

        if timeout > 600.0:
            return _error("InvalidRequest", "timeout must be at most 600 seconds")
        interval = max(0.05, min(poll, 1.0))
        started = time.monotonic()
        deadline = started + max(0.0, timeout)

        if until is not None:
            if condition is not None or world_seconds is not None:
                return _error(
                    "InvalidRequest",
                    "until cannot be combined with condition or world_seconds",
                    {"allowed": ["until"]},
                )
            if not isinstance(until, dict):
                return _error("InvalidRequest", "until must be an object")
            kind = str(until.get("kind", ""))
            allowed_until = {"actor_exists", "actor_gone", "widget_exists", "property_equals"}
            if kind not in allowed_until:
                return _error(
                    "InvalidRequest",
                    "until.kind must be one of the allowed values",
                    {"parameter": "until.kind", "allowed": sorted(allowed_until)},
                )
            if not until.get("name"):
                return _error("InvalidRequest", "until.name is required")
            if kind == "property_equals" and not until.get("property"):
                return _error("InvalidRequest", "until.property is required for property_equals")
            if kind == "property_equals" and "value" not in until:
                return _error("InvalidRequest", "until.value is required for property_equals")
            tolerance = float(until.get("tolerance", 1e-4))
            attempts = 0
            last_observation: dict[str, Any] = {}
            while True:
                attempts += 1
                reached, observation, hard_error = _check_until(until, kind, tolerance, pie_instance)
                last_observation = observation
                if hard_error is not None:
                    return hard_error
                if reached:
                    status = _unwrap(client.call(messages.PIE_GET_STATUS))
                    if "error" in status:
                        return status
                    status["until"] = {
                        "kind": kind,
                        "name": until.get("name"),
                        "attempts": attempts,
                        "observed": observation,
                    }
                    status["elapsed_ms"] = int((time.monotonic() - started) * 1000)
                    return status
                if time.monotonic() >= deadline:
                    return _error(
                        "WaitTimeout",
                        f"until {kind} '{until.get('name')}' was not reached within {timeout} s",
                        {"until": until, "attempts": attempts, "last_observation": last_observation},
                    )
                time.sleep(interval)

        if world_seconds is None:
            if condition is None:
                condition = "active"
            allowed = {"active", "inactive", "begun_play", "paused"}
            if condition not in allowed:
                return _error(
                    "InvalidRequest",
                    f"condition must be one of {', '.join(sorted(allowed))}",
                    {"allowed": sorted(allowed)},
                )
        label = f"world_seconds>={world_seconds}" if world_seconds is not None else condition
        last: dict[str, Any] = {}
        while True:
            status = _unwrap(client.call(messages.PIE_GET_STATUS))
            if "error" in status:
                return status
            last = status
            reached = False
            if world_seconds is not None:
                seconds = status.get("time_seconds")
                reached = isinstance(seconds, (int, float)) and float(seconds) >= float(world_seconds)
            else:
                reached = bool(status.get(condition))
            if reached:
                status["condition"] = label
                status["elapsed_ms"] = int((time.monotonic() - started) * 1000)
                return status
            if time.monotonic() >= deadline:
                return _error(
                    "WaitTimeout",
                    f"condition {label} was not reached within {timeout} s",
                    {"condition": label, "timeout": timeout, "last_status": last},
                )
            time.sleep(interval)
