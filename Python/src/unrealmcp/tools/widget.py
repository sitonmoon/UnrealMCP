from __future__ import annotations

import json
import math
import os
import re
import shutil
import time
from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.capture import file_stem, save_capture
from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import apply_row_fields as _apply_row_fields, asset_search_rows as _asset_search_rows, call_many as _call_many, page_matches as _page_matches, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys
from unrealmcp.tools._validation import Bool, Enum, IntRange, ListOf, NonEmptyString, NumberRange, ObjectKeys, param_rules

WIDGET_COMPACT_FIELDS = ["name", "class", "parent", "tree_path"]


def _int_range_error(
    parameter: str, value: Any, minimum: int, maximum: int
) -> Optional[dict[str, Any]]:
    """Reject a non-integer or out-of-range integer the C++ layer rejects too."""
    valid = (
        not isinstance(value, bool)
        and isinstance(value, (int, float))
        and math.isfinite(float(value))
        and float(value).is_integer()
        and minimum <= value <= maximum
    )
    if valid:
        return None
    return _error(
        "InvalidRequest",
        f"{parameter} must be an integer from {minimum} to {maximum}",
        {"parameter": parameter, "min": minimum, "max": maximum, "got": value},
    )


def _property_value_matches(actual: Any, expected: Any, match: str) -> bool:
    """Compare a JSON property leaf with the requested search value."""
    if match == "contains":
        return (
            isinstance(actual, str)
            and isinstance(expected, str)
            and expected.lower() in actual.lower()
        )
    if isinstance(actual, bool) or isinstance(expected, bool):
        return isinstance(actual, bool) and isinstance(expected, bool) and actual == expected
    if isinstance(actual, (int, float)) and isinstance(expected, (int, float)):
        return abs(float(actual) - float(expected)) <= 1e-4
    if isinstance(actual, str) and isinstance(expected, str):
        return actual == expected
    if actual is None or expected is None:
        return actual is None and expected is None
    return False


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def widget_create(
        path: str,
        parent_class: str = "/Script/UMG.UserWidget",
        root_class: str = "/Script/UMG.CanvasPanel",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create a Widget Blueprint and an optional root widget.

        path: /Game/UI/WBP_Example
        parent_class: a UUserWidget subclass. Default /Script/UMG.UserWidget.
        root_class: default /Script/UMG.CanvasPanel. Pass an empty string to leave the tree empty.
        Does not open a class picker. save marks the new asset for add after it is written.
        Returns root, root_class, root_class_path, and generated_class so callers do not need a
        follow-up list_widgets call.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_CREATE,
                {
                    "path": path,
                    "parent_class": parent_class,
                    "root_class": root_class,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_get_info(path: str) -> dict[str, Any]:
        """Get a Widget Blueprint's parent class, generated class, root widget, and widget count.

        widget_tree_owner is the asset whose tree is counted. parent_has_tree is true when this
        asset and a parent Widget Blueprint both have widgets.
        """
        return _unwrap(client.call(messages.WIDGET_GET_INFO, {"path": path}))

    @mcp.tool()
    def widget_get_info_many(paths: list[str]) -> dict[str, Any]:
        """Get 1 to 20 Widget Blueprint info payloads.

        Each path matches widget_get_info. ok is true only when every item succeeded. total is the input count, count the
        result count, and failed counts entries that returned an error. items keeps the input order
        and every entry has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.WIDGET_GET_INFO,
            [{"path": path} for path in paths],
            max_items=20,
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 1000), max_seconds=NumberRange(0.1, 120))
    def widget_list_widgets(
        path: str,
        expand_nested: bool = False,
        name: str = "",
        class_name: str = "",
        visibility: str = "",
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
        detail: bool = False,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """List widgets in this WidgetTree.

        Each item has name, class, parent, index, slot_class, slot_name, is_variable, is_root, inherited, owner,
        nested, and tree_path. index is the panel child index, or -1 for the root and named-slot content. An
        empty tree lists the first parent Widget Blueprint that has widgets. expand_nested walks nested Widget
        Blueprints (each expanded once, depth 8); nested items add owner and tree_path, and cycles set circular.
        parent_has_tree is set when a parent tree exists.
        fields defaults to name, class, parent, tree_path; pass ["*"] for every field.
        name and class_name filter case-insensitively by substring (name matches the widget name or
        tree_path, class_name the class name or class path); visibility filters exactly by visible,
        collapsed, hidden, hit_test_invisible, or self_hit_test_invisible. Filters apply before paging,
        so total and widget_count are the filtered counts.
        detail=true returns every structural field plus visibility and the panel slot's editable properties for
        each row; it cannot be combined with fields. visibility is visible, collapsed, hidden,
        hit_test_invisible, or self_hit_test_invisible.
        offset/limit page the rows; limit defaults to 100, max 1000; pass 0 for all. Only rows in the page are serialized;
        total, count, and truncated describe the full list. max_seconds (0.1-120, default 10)
        bounds the nested-tree walk; when it stops early, scan_truncated is true, stopped_reason
        is time, total_exact is false, and total is an observed lower bound.
        """
        if detail and fields is not None:
            return _error(
                "InvalidRequest",
                "fields cannot be combined with detail",
                {"parameter": "fields"},
            )
        params: dict[str, Any] = {
            "path": path,
            "expand_nested": expand_nested,
            "offset": offset,
            "limit": limit,
            "detail": detail,
            "max_seconds": max_seconds,
        }
        if name:
            params["name"] = name
        if class_name:
            params["class"] = class_name
        if visibility:
            params["visibility"] = visibility
        if not detail:
            params["fields"] = WIDGET_COMPACT_FIELDS if fields is None else fields
        return _unwrap(
            client.call(
                messages.WIDGET_LIST_WIDGETS,
                params,
            )
        )

    @mcp.tool()
    @param_rules(index=IntRange(0))
    def widget_build(
        path: str,
        root: dict[str, Any],
        replace: bool = False,
        parent: str = "",
        slot: str = "",
        index: Optional[int] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Build a whole WidgetTree from one nested spec in a single transaction.

        root is {class, name?, slot?, is_variable?, properties?, slot_properties?, children?}.
        class is a UWidget class path or Widget Blueprint path; name is optional. children is an
        ordered list of the same shape. The parent must be a panel or expose named slots; in the
        latter case a child sets slot. properties patches editable widget properties and
        slot_properties patches the panel slot after it is attached. Nesting is limited to 32
        levels and 500 nodes; unknown fields return UnknownParameter with the node path.
        parent appends the spec under an existing widget instead of replacing the tree (the tree
        may already have a root in that case); the parent must be a panel or a named-slot host.
        slot fills one named slot of the parent, and index inserts at that child index of a panel
        parent (index requires a panel parent and must be >= 0). replace cannot be combined with
        parent.
        replace=true detaches the current tree first; reusing a name still held by an old variable
        widget returns NameConflict, so clear the old tree or use new names. Any error rolls back
        the whole build and reports error.details.node. Returns root, parent, created,
        widget_count, replaced, and replace.
        """
        if replace and parent:
            return _error(
                "InvalidRequest", "parent cannot be combined with replace", {"parameter": "parent"}
            )
        if slot and not parent:
            return _error("InvalidRequest", "slot requires parent", {"parameter": "slot"})
        if index is not None:
            if not parent:
                return _error("InvalidRequest", "index requires parent", {"parameter": "index"})
            if index < 0:
                return _error(
                    "InvalidRequest", "index must be >= 0", {"parameter": "index", "min": 0}
                )
        params: dict[str, Any] = {
            "path": path,
            "root": root,
            "replace": replace,
            "compile": compile,
            "save": save,
        }
        if parent:
            params["parent"] = parent
        if slot:
            params["slot"] = slot
        if index is not None:
            params["index"] = index
        return _unwrap(client.call(messages.WIDGET_BUILD, params))

    @mcp.tool()
    def widget_clear(
        path: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove every widget in this WidgetTree and its bindings, variables, and animation tracks.

        An empty tree is a no-op that returns removed=[] and removed_count=0. This is the supported
        way to free old widget names before rebuilding with widget_build when the old tree has
        variable widgets. Returns path, removed, removed_count, save_requested, saved, and dirty.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_CLEAR,
                {"path": path, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def widget_get_widget(
        path: str,
        name: str,
        property_fields: list[str] | None = None,
        property_offset: int = 0,
        property_limit: int = 0,
    ) -> dict[str, Any]:
        """Get one widget and its editable properties, plus panel slot properties when it has a slot.

        name may be a tree_path such as Button/Label. An inherited widget is read from the parent
        asset. A nested widget is read from that Widget Blueprint and is not modified here.
        properties and slot_properties are structured JSON. slot_layout is the normalized panel slot
        layout: slot_class, keys (the parameters the slot accepts), and the applicable anchors,
        offsets, alignment, padding, row/column, size, wrap, SafeZone, or nudge fields.
        property_fields keeps only the named widget properties (["*"] for all); property_offset and
        property_limit page the sorted keys (limit 0 = all, max 5000). properties_count,
        properties_total, property_offset, property_limit, and properties_truncated report the page.
        Unknown property names return UnknownParameter with details.parameter/unknown/allowed.
        ListView, TileView, and TreeView widgets also return list_view (kind,
        entry_widget_class, entry_implements_user_list_entry, num_designer_preview_entries,
        num_items, selected_index, displayed_entries, entries_generated); DynamicEntryBox returns
        dynamic_entry_box (entry_widget_class, num_designer_preview_entries, num_entries).
        Class-specific semantic blocks are added when present: image (brush, color_and_opacity),
        border (background, padding, alignment, content color), combo (widget_style, item_style,
        options, selected_option, option_count), rich_text (text_style_set, decorator_classes,
        default font), editable (widget_style, is_read_only), input_key (widget_style, text_style,
        selected_key, allow_modifier_keys, allow_gamepad_keys, escape_keys), scroll_box
        (scroll_bar_visibility, always_show_scrollbar, scrollbar_thickness), retainer (phase,
        phase_count, render flags, effect_material), invalidation (can_cache), size_box
        (width_override, height_override, min/max sizes and aspect ratios), scale_box (stretch,
        stretch_direction, user_specified_scale, ignore_inherited_scale), safe_zone (pad_left/
        right/top/bottom), window_title_bar_area (padding, alignment, window flags),
        circular_throbber (number_of_pieces, period, radius), menu_anchor (placement,
        fit_in_window, menu_class, is_open), named_slot (slot_name, has_content, content,
        content_class), viewport (experimental, background_color, has_world, world_name), and
        native_widget_host (content_type, unsupported_reason), plus common_ui (family plus
        family-specific state for CommonUI button (selected, interaction_enabled, style_asset,
        input_action), rotator, tab list (tab_count, selected_tab_id, linked_switcher), activatable
        widget, activatable container, carousel, nav bar (linked_carousel, button_count), switcher,
        visibility (visibility_controls, show_for_gamepad/show_for_mouse_keyboard/show_for_touch),
        action (display_text, is_held, input_actions), video player (available, video, duration,
        playback_time, playing/paused/looping/muted), bound action bar, numeric text, date/time
        text, lazy image, lazy widget, and load guard; unknown CommonUI widgets fall back to
        family=common_widget).
        """
        if property_offset < 0 or property_limit < 0 or property_limit > 5000:
            return _error(
                "InvalidRequest",
                "property_offset must be >= 0 and property_limit must be from 0 to 5000",
                {"parameter": "property_limit", "min": 0, "max": 5000},
            )
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "property_offset": property_offset,
            "property_limit": property_limit,
        }
        if property_fields is not None:
            params["property_fields"] = property_fields
        return _unwrap(client.call(messages.WIDGET_GET_WIDGET, params))

    @mcp.tool()
    @param_rules(
        width=IntRange(1, 8192),
        height=IntRange(1, 8192),
        max_widgets=IntRange(1, 2000),
        sizes=ListOf(
            ObjectKeys(
                ("width", "height"),
                required=("width", "height"),
                fields={"width": IntRange(1, 8192), "height": IntRange(1, 8192)},
            ),
            min_items=1,
            max_items=8,
        ),
    )
    @param_rules(max_widgets=IntRange(1, 2000), max_nesting=IntRange(1, 8), offset=IntRange(0), limit=IntRange(0, 2000), entry_preview_count=IntRange(1, 20), max_seconds=NumberRange(0, 120))
    def widget_get_layout_report(
        path: str,
        width: int = 1280,
        height: int = 720,
        widget: str = "",
        max_widgets: int = 500,
        safe_area: Optional[dict[str, float]] = None,
        sizes: Optional[list[dict[str, Any]]] = None,
        expand_nested: bool = False,
        max_nesting: int = 1,
        include_list_entries: bool = False,
        include_entry_preview: bool = False,
        entry_preview_count: int = 3,
        include_class_histogram: bool = False,
        fields: Optional[list[str]] = None,
        offset: int = 0,
        limit: int = 0,
        max_seconds: float = 5.0,
    ) -> dict[str, Any]:
        """Report designer-time widget geometry, text, and overflow for a Widget Blueprint.

        Creates a transient designer instance, lays it out at width x height (default 1280x720),
        and returns rows for the tree: name, class, path, tree_path, parent, owner, nested, depth,
        is_enabled, visibility, position, desired_size, actual_size, overflow, geometry_source,
        text, hint, text_kind, text_overflow, slot_class, slot_layout, and list.
        widget accepts a widget name, an object path, or a tree_path such as Button/Label (nested
        Widget Blueprints included) and limits the report to that widget and its subtree.
        expand_nested (default false) follows placed UserWidget instances into their own trees;
        max_nesting (1-8) bounds how many nested Widget Blueprint levels are entered, and nested
        rows carry owner and nested=true. geometry_source is cached, desired, or none: nested or
        generated widgets without arranged geometry report desired_size only. text covers
        TextBlock, RichTextBlock, EditableText, EditableTextBox, MultiLineEditableTextBox, and
        MultiLineEditableText; hint holds editable hint text and text_kind is text or hint.
        list reports kind (list/tile/tree), entry_widget_class, entry_implements_user_list_entry,
        num_designer_preview_entries, num_items, and displayed_entries. include_list_entries also
        regenerates list entries and appends their rows with list_entry_of, list_entry_index, and
        list_item_index. include_entry_preview adds entry_preview entries for every list with an
        EntryWidgetClass: each reports list, entry_widget_class, template_found, entries_generated
        (false for design-time lists), position_source (template_only), preview_count, and
        templates, which are entry_preview_count (1-20, default 3) copies of the entry widget tree
        built from the entry Widget Blueprint (name, class, visibility, is_enabled, depth,
        preview_index, children). summary counts widgets, own/nested, hidden/collapsed, overflow,
        text_overflow, lists, and list_entries; include_class_histogram adds summary.classes.
        max_widgets (1-2000) bounds the walk; offset/limit page the collected rows (limit 0 = all,
        max 2000) and count is the page size while total/widgets_total are the full count.
        max_seconds (0-120, default 5) bounds each layout pass; 0 stops at the first widget and
        reports scan_truncated=true with stopped_reason=time.
        fields projects row keys (["*"] for all). safe_area {left,top,right,bottom} ratios (0-1)
        temporarily overrides the Slate safe-zone metrics for this call and is restored
        afterwards; the result echoes safe_area in pixels. A missing generated class is compiled
        first and may leave the package dirty. This is a design-time snapshot, not PIE runtime
        state; world-space WidgetComponents are not included.
        sizes reports several sizes in one call: [{width, height}] with 1-8 entries, each
        1-8192. The result keeps the single-size fields mirrored from the first entry and adds
        reports with one full report per requested size. Each report is a separate transient
        layout pass, so the cost is roughly the number of sizes times one call.
        """
        if sizes is not None:
            if not sizes or len(sizes) > 8:
                return _error(
                    "InvalidRequest",
                    "sizes must have from 1 to 8 entries",
                    {"parameter": "sizes", "min": 1, "max": 8, "got": len(sizes)},
                )
            for index, size in enumerate(sizes):
                if not isinstance(size, dict):
                    return _error(
                        "InvalidRequest",
                        f"sizes[{index}] must be an object",
                        {"parameter": "sizes", "index": index, "expected": "an object"},
                    )
                if set(size) - {"width", "height"}:
                    return _error(
                        "UnknownParameter",
                        f"sizes[{index}] has unknown parameters",
                        {
                            "parameter": "sizes",
                            "index": index,
                            "allowed": ["width", "height"],
                        },
                    )
                for key in ("width", "height"):
                    value = size.get(key)
                    if (
                        isinstance(value, bool)
                        or not isinstance(value, int)
                        or value < 1
                        or value > 8192
                    ):
                        return _error(
                            "InvalidRequest",
                            f"sizes[{index}].{key} must be an integer from 1 to 8192",
                            {
                                "parameter": "sizes",
                                "index": index,
                                "field": key,
                                "min": 1,
                                "max": 8192,
                                "got": value,
                            },
                        )
        base_params: dict[str, Any] = {
            "path": path,
            "width": width,
            "height": height,
            "max_widgets": max_widgets,
            "expand_nested": expand_nested,
            "max_nesting": max_nesting,
            "include_list_entries": include_list_entries,
            "include_entry_preview": include_entry_preview,
            "entry_preview_count": entry_preview_count,
            "include_class_histogram": include_class_histogram,
            "offset": offset,
            "limit": limit,
            "max_seconds": max_seconds,
        }
        if widget:
            base_params["widget"] = widget
        if safe_area is not None:
            base_params["safe_area"] = safe_area
        if fields is not None:
            base_params["fields"] = fields
        if sizes is None:
            return _unwrap(
                client.call(messages.WIDGET_GET_LAYOUT_REPORT, base_params)
            )
        reports: list[dict[str, Any]] = []
        for size in sizes:
            params = dict(base_params, width=size["width"], height=size["height"])
            report = _unwrap(client.call(messages.WIDGET_GET_LAYOUT_REPORT, params))
            if "error" in report:
                return report
            reports.append(report)
        result = dict(reports[0])
        result["reports"] = reports
        return result

    @mcp.tool()
    @param_rules(index=IntRange(0), is_variable=Bool())
    def widget_add_widget(
        path: str,
        class_name: str,
        name: str = "",
        parent: str = "",
        index: Optional[int] = None,
        slot: str = "",
        slot_properties: Optional[dict[str, Any]] = None,
        is_variable: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a widget to a Widget Blueprint.

        class_name: /Script/UMG.TextBlock, or a Widget Blueprint asset path.
        parent: empty only when the tree has no root; the new widget becomes the root.
        A panel parent uses AddChild. index inserts at that child index.
        A placed UserWidget parent requires slot and fills that named slot.
        A UNamedSlot widget in this tree is a panel: pass it as parent and omit slot.
        slot_properties patches the new panel slot in the same call (for example
        {anchors, offsets, padding}); the allowed keys depend on the parent slot class and are
        validated before the asset is checked out. applied_slot_fields echoes what was written.
        is_variable overrides the class default for bIsVariable.
        """
        params: dict[str, Any] = {
            "path": path,
            "class": class_name,
            "name": name,
            "parent": parent,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if index is not None:
            params["index"] = index
        if slot_properties is not None:
            params["slot_properties"] = slot_properties
        if is_variable is not None:
            params["is_variable"] = is_variable
        return _unwrap(client.call(messages.WIDGET_ADD_WIDGET, params))

    @mcp.tool()
    def widget_remove_widget(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a widget and its subtree. Removing the root clears the tree root.

        Property bindings, animation bindings, and tracks for the removed widgets are deleted.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_REMOVE_WIDGET,
                {"path": path, "name": name, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def widget_rename_widget(
        path: str,
        name: str,
        new_name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename a widget. Variable widgets update Blueprint references.

        Property binding ObjectName is synced. Animation bindings and possessable names are updated too.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_RENAME_WIDGET,
                {
                    "path": path,
                    "name": name,
                    "new_name": new_name,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    @param_rules(index=IntRange(0))
    def widget_set_parent(
        path: str,
        name: str,
        parent: str,
        index: Optional[int] = None,
        slot: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Move a widget under another panel or named slot. The root cannot be reparented."""
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "parent": parent,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if index is not None:
            params["index"] = index
        return _unwrap(client.call(messages.WIDGET_SET_PARENT, params))

    @mcp.tool()
    def widget_set_slot_layout(
        path: str,
        name: str,
        anchors: Optional[Any] = None,
        offsets: Optional[dict[str, float]] = None,
        alignment: Optional[dict[str, float]] = None,
        auto_size: Optional[bool] = None,
        z_order: Optional[int] = None,
        padding: Optional[dict[str, float]] = None,
        horizontal_alignment: Optional[str] = None,
        vertical_alignment: Optional[str] = None,
        row: Optional[int] = None,
        column: Optional[int] = None,
        row_span: Optional[int] = None,
        column_span: Optional[int] = None,
        size: Optional[dict[str, Any]] = None,
        fill_empty_space: Optional[bool] = None,
        fill_span_when_less_than: Optional[float] = None,
        layer: Optional[int] = None,
        title_safe: Optional[bool] = None,
        safe_area_scale: Optional[dict[str, float]] = None,
        nudge: Optional[dict[str, float]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Patch one widget's panel slot layout with friendly anchors and alignment.

        anchors is a preset name (fill, stretch_horizontal, stretch_vertical, top_left, top_center,
        top_right, middle_left, center, middle_right, bottom_left, bottom_center, bottom_right) or
        {min_x, min_y, max_x, max_y}. offsets is {left, top, right, bottom}; omitted sides keep their
        current value. alignment is {x, y}; omitted components keep their current value.
        auto_size and z_order apply to CanvasPanelSlot. padding, horizontal_alignment, and
        vertical_alignment apply to Canvas, Grid, box, Overlay, WidgetSwitcher, Button,
        ScrollBox, SizeBox, ScaleBox, Border, WrapBox, and SafeZone slots. UniformGridSlot
        accepts only row/column and alignment (it has no padding). row/column apply to Grid and
        UniformGrid slots; row_span/column_span, layer, and nudge {x,y} apply to GridSlot.
        size {value (0-1), rule (auto|automatic|fill)} applies to HorizontalBoxSlot and
        VerticalBoxSlot; 4.27 ScrollBoxSlot has no size. fill_empty_space and
        fill_span_when_less_than (>= 0) apply to WrapBoxSlot. title_safe (bool) and
        safe_area_scale {left,top,right,bottom} apply to SafeZoneSlot.
        horizontal_alignment is fill, left, center, or right; vertical_alignment is fill, top,
        center, or bottom.
        SlotNotFound means the widget has no panel slot (for example the root); InvalidRequest
        lists the fields the slot class accepts. Returns applied, slot_class, slot_layout, and
        slot_properties. SlotLayoutFailed means a write did not read back the requested value.
        """
        layer_valid = (
            not isinstance(layer, bool)
            and isinstance(layer, (int, float))
            and math.isfinite(float(layer))
            and float(layer).is_integer()
            and layer >= 0
        )
        if layer is not None and not layer_valid:
            return _error(
                "InvalidRequest",
                "layer must be an integer >= 0",
                {"parameter": "layer", "min": 0, "got": layer},
            )
        if fill_span_when_less_than is not None and (
            isinstance(fill_span_when_less_than, bool)
            or not isinstance(fill_span_when_less_than, (int, float))
            or not math.isfinite(float(fill_span_when_less_than))
            or fill_span_when_less_than < 0
        ):
            return _error(
                "InvalidRequest",
                "fill_span_when_less_than must be a finite number >= 0",
                {"parameter": "fill_span_when_less_than", "min": 0, "got": fill_span_when_less_than},
            )
        params: dict[str, Any] = {"path": path, "name": name, "compile": compile, "save": save}
        optional = {
            "anchors": anchors,
            "offsets": offsets,
            "alignment": alignment,
            "auto_size": auto_size,
            "z_order": z_order,
            "padding": padding,
            "horizontal_alignment": horizontal_alignment,
            "vertical_alignment": vertical_alignment,
            "row": row,
            "column": column,
            "row_span": row_span,
            "column_span": column_span,
            "size": size,
            "fill_empty_space": fill_empty_space,
            "fill_span_when_less_than": fill_span_when_less_than,
            "layer": layer,
            "title_safe": title_safe,
            "safe_area_scale": safe_area_scale,
            "nudge": nudge,
        }
        for key, value in optional.items():
            if value is not None:
                params[key] = value
        if len(params) == 4:
            return _error("InvalidRequest", "at least one layout field is required")
        return _unwrap(client.call(messages.WIDGET_SET_SLOT_LAYOUT, params))

    @mcp.tool()
    def widget_apply_layout(
        path: str,
        widgets: list[dict[str, Any]],
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Place CanvasPanel children by absolute pixel boxes.

        widgets is [{name, x, y, width, height, z_order?}] with 1-500 unique names. Each target
        must use a CanvasPanelSlot; anchors are reset to top-left and position/size are written in
        the WBP's design pixel space, with z_order preserving draw order. All items are validated
        before checkout; any missing/invalid item leaves the asset unchanged. Non-canvas slots
        return NotSupportedForWidget with slot_class; readback mismatches return SlotLayoutFailed.
        For anchors, stretch, padding, or non-canvas slots, use widget_set_slot_layout.
        Returns path, count, and widgets rows with position, size, z_order, and slot_layout.
        """
        if not isinstance(widgets, list) or not widgets or len(widgets) > 500:
            return _error(
                "InvalidRequest",
                "widgets must contain from 1 to 500 items",
                {"parameter": "widgets", "min_items": 1, "max_items": 500},
            )
        invalid = _validate_item_keys(
            widgets, ("name", "x", "y", "width", "height", "z_order")
        )
        if invalid is not None:
            return invalid
        for index, item in enumerate(widgets):
            if not isinstance(item, dict):
                return _error(
                    "InvalidRequest",
                    "each widgets item must be an object",
                    {"index": index},
                )
            name = item.get("name")
            if not isinstance(name, str) or not name:
                return _error(
                    "InvalidRequest",
                    "name is required for each layout item",
                    {"index": index, "parameter": "name"},
                )
            for field in ("x", "y", "width", "height"):
                value = item.get(field)
                if (
                    isinstance(value, bool)
                    or not isinstance(value, (int, float))
                    or not math.isfinite(float(value))
                ):
                    return _error(
                        "InvalidRequest",
                        f"{field} must be a finite number",
                        {"index": index, "parameter": field},
                    )
            if item["width"] < 0 or item["height"] < 0:
                return _error(
                    "InvalidRequest",
                    "width and height must be >= 0",
                    {"index": index, "parameter": "width"},
                )
        return _unwrap(
            client.call(
                messages.WIDGET_APPLY_LAYOUT,
                {"path": path, "widgets": widgets, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    @param_rules(min_desired_width=NumberRange(0))
    def widget_set_style(
        path: str,
        name: str,
        kind: str = "",
        texture: Optional[str] = None,
        material: Optional[str] = None,
        tint: Optional[dict[str, float]] = None,
        draw_as: Optional[str] = None,
        margin: Optional[dict[str, float]] = None,
        image_size: Optional[dict[str, float]] = None,
        state: Optional[str] = None,
        opacity: Optional[float] = None,
        color_and_opacity: Optional[dict[str, float]] = None,
        background_color: Optional[dict[str, float]] = None,
        fill_color: Optional[dict[str, float]] = None,
        background_texture: Optional[str] = None,
        fill_texture: Optional[str] = None,
        bar_fill_type: Optional[str] = None,
        border_padding: Optional[dict[str, float]] = None,
        is_marquee: Optional[bool] = None,
        font: Optional[str] = None,
        typeface: Optional[str] = None,
        font_size: Optional[int] = None,
        letter_spacing: Optional[int] = None,
        auto_wrap: Optional[bool] = None,
        wrap_text_at: Optional[float] = None,
        line_height_percentage: Optional[float] = None,
        min_desired_width: Optional[float] = None,
        text_transform_policy: str = "",
        strike_texture: Optional[str] = None,
        strike_color: Optional[dict[str, float]] = None,
        color: Optional[dict[str, float]] = None,
        shadow_color: Optional[dict[str, float]] = None,
        shadow_offset: Optional[dict[str, float]] = None,
        justification: Optional[str] = None,
        outline_color: Optional[dict[str, float]] = None,
        outline_size: Optional[int] = None,
        bar_color: Optional[dict[str, float]] = None,
        handle_color: Optional[dict[str, float]] = None,
        padding: Optional[dict[str, float]] = None,
        horizontal_alignment: Optional[str] = None,
        vertical_alignment: Optional[str] = None,
        target: str = "",
        border_color: Optional[dict[str, float]] = None,
        rollout_animation_seconds: Optional[float] = None,
        entry_widget_class: Optional[str] = None,
        num_designer_preview_entries: Optional[int] = None,
        selection_mode: Optional[str] = None,
        orientation: Optional[str] = None,
        entry_spacing: Optional[float] = None,
        entry_height: Optional[float] = None,
        entry_width: Optional[float] = None,
        tile_alignment: Optional[str] = None,
        style_asset: str = "",
        is_selectable: Optional[bool] = None,
        is_toggleable: Optional[bool] = None,
        is_interaction_enabled: Optional[bool] = None,
        selected: Optional[bool] = None,
        min_width: Optional[int] = None,
        min_height: Optional[int] = None,
        activated_visibility: Optional[str] = None,
        deactivated_visibility: Optional[str] = None,
        auto_activate: Optional[bool] = None,
        is_modal: Optional[bool] = None,
        width_override: Optional[float] = None,
        height_override: Optional[float] = None,
        stretch: Optional[str] = None,
        stretch_direction: Optional[str] = None,
        user_specified_scale: Optional[float] = None,
        ignore_inherited_scale: Optional[bool] = None,
        pad_left: Optional[bool] = None,
        pad_right: Optional[bool] = None,
        pad_top: Optional[bool] = None,
        pad_bottom: Optional[bool] = None,
        window_buttons_enabled: Optional[bool] = None,
        double_click_toggles_fullscreen: Optional[bool] = None,
        phase: Optional[int] = None,
        phase_count: Optional[int] = None,
        render_on_invalidation: Optional[bool] = None,
        render_on_phase: Optional[bool] = None,
        retain_rendering: Optional[bool] = None,
        effect_material: Optional[str] = None,
        texture_parameter: Optional[str] = None,
        can_cache: Optional[bool] = None,
        number_of_pieces: Optional[int] = None,
        period: Optional[float] = None,
        radius: Optional[float] = None,
        placement: Optional[str] = None,
        fit_in_window: Optional[bool] = None,
        menu_class: Optional[str] = None,
        content_padding: Optional[dict[str, float]] = None,
        max_list_height: Optional[float] = None,
        has_down_arrow: Optional[bool] = None,
        options_add: Optional[list[str]] = None,
        options_remove: Optional[list[str]] = None,
        options_clear: Optional[bool] = None,
        decorator_classes: Optional[list[str]] = None,
        blur_strength: Optional[float] = None,
        animate_horizontally: Optional[bool] = None,
        animate_vertically: Optional[bool] = None,
        animate_opacity: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set common styles on an Image, Button, TextBlock, ProgressBar, Border, Slider, text input, CheckBox, ComboBox, ScrollBox, ScrollBar, SpinBox, ExpandableArea, list view, or a UMG/CommonUI layout/state widget.

        kind is inferred from the widget class unless image, button, text, progress, border,
        slider, editable, rich_text, checkbox, combobox, scroll_box, scroll_bar, spin_box,
        expandable_area, list_view, size_box, scale_box, safe_zone, window_title_bar_area,
        retainer_box, invalidation_box, circular_throbber, menu_anchor, common_button, or
        common_activatable is given.
        CommonUI widgets also take style_asset (a concrete UCommonButtonStyle,
        UCommonTextStyle, or UCommonBorderStyle subclass); StyleAssetMismatch and
        StyleAssetAbstract report an incompatible or abstract class.
        size_box takes width_override/height_override (<=0 clears), scale_box takes
        stretch/stretch_direction/user_specified_scale/ignore_inherited_scale, safe_zone takes
        pad_left/pad_right/pad_top/pad_bottom, window_title_bar_area takes padding/alignment and
        window_buttons_enabled/double_click_toggles_fullscreen, retainer_box takes
        phase/phase_count/render_on_invalidation/render_on_phase/retain_rendering/effect_material/
        texture_parameter, invalidation_box takes can_cache, circular_throbber takes
        number_of_pieces/period/radius, and menu_anchor takes placement/fit_in_window/menu_class.
        common_button takes is_selectable/is_toggleable/is_interaction_enabled/min_width/
        min_height/selected; common_activatable takes activated_visibility/deactivated_visibility/
        auto_activate/is_modal.
        ListView, TileView, and TreeView take kind=list_view with entry_widget_class (a
        UserWidget subclass that must implement UserListEntry), num_designer_preview_entries
        (0-20), selection_mode (none, single, toggle, multi), orientation (horizontal, vertical),
        and entry_spacing (0-1000). TileView also takes entry_height/entry_width (1-4096) and
        tile_alignment (evenly_distributed, evenly_size, evenly_wide, left, right, center, fill).
        The result adds readback with the values actually stored on the widget; an entry class
        that does not implement UserListEntry returns InvalidRequest with required_interface.
        ScrollBox takes target (top_shadow, bottom_shadow, left_shadow, right_shadow, or the
        bar_horizontal_background/bar_vertical_background/bar_*_slot/bar_*_thumb variants for
        WidgetBarStyle) plus brush fields. ScrollBar takes target (horizontal_background,
        vertical_background, vertical_top_slot, horizontal_top_slot, vertical_bottom_slot,
        horizontal_bottom_slot, normal_thumb, hovered_thumb, dragged_thumb). SpinBox takes target
        (background, hovered_background, active_fill, inactive_fill, arrows). ExpandableArea takes
        target (collapsed_image, expanded_image, border), border_color, and
        rollout_animation_seconds. EditableText and EditableTextBox also accept target to replace
        one brush: selected_background, composing_background, caret for EditableText;
        background_normal, background_hovered, background_focused, background_readonly for the
        TextBox variants. Brush fields are texture or material (not both), tint, draw_as, margin,
        and image_size. The result includes target and style_property when target is set.
        Image and Button take texture or material (not both), tint {r,g,b,a}, draw_as (image,
        box, border, none), margin {left,top,right,bottom}, and image_size {x,y}; Button applies
        them to the normal, hovered, pressed, and disabled brushes; state selects one of all,
        normal, hovered, pressed, or disabled. Image also takes color_and_opacity and opacity
        (0-1); Button takes color_and_opacity and background_color. TextBlock takes font (a Font
        asset), typeface, font_size (1-1000), letter_spacing (-1000 to 10000), auto_wrap,
        wrap_text_at (0-1000000), line_height_percentage (0-10), min_desired_width (0-1000000),
        text_transform_policy (none, lower, upper), strike_texture, strike_color, color,
        shadow_color, shadow_offset {x,y}, justification (left, center, right), outline_color,
        and outline_size (0-1000). ProgressBar takes fill_color,
        background_texture, fill_texture, bar_fill_type (left_to_right, right_to_left,
        top_to_bottom, bottom_to_top), border_padding {x,y}, and is_marquee. Border takes texture
        or material (not both), tint, padding {left,top,right,bottom}, and
        horizontal_alignment/vertical_alignment. Slider takes bar_color and handle_color.
        EditableText, EditableTextBox, MultiLineEditableText, and MultiLineEditableTextBox take
        font, typeface, font_size, color_and_opacity, and justification; the multi-line widgets
        also take shadow_color, shadow_offset, outline_color, outline_size, strike_texture, and
        strike_color (single-line text inputs reject those with NotSupportedForWidget).
        RichTextBlock takes font, typeface, font_size, color_and_opacity, shadow_color,
        shadow_offset, outline_color, outline_size, strike_texture, strike_color, justification,
        text_style_set (a DataTable), and decorator_classes (up to 16 URichTextBlockDecorator
        subclass paths). CheckBox takes texture or material,
        tint, draw_as, margin, image_size, state (all, unchecked, checked, undetermined) applied
        to the normal/hovered/pressed brushes of that state group, color_and_opacity
        (ForegroundColor), and padding. ComboBoxString takes font, typeface, font_size,
        color_and_opacity, content_padding, max_list_height, has_down_arrow,
        options_add/options_remove (saved into DefaultOptions), options_clear, and target
        (combo_button_normal, combo_button_hovered, combo_button_pressed, combo_button_disabled,
        item_normal, item_hovered, item_selected). InputKeySelector takes key_selection_text,
        no_key_specified_text, margin, font, typeface, font_size, color_and_opacity,
        shadow_color, shadow_offset, and target (button_normal, button_hovered, button_pressed,
        button_disabled). BackgroundBlur takes blur_strength (0-100), padding, and
        horizontal_alignment/vertical_alignment; Throbber takes number_of_pieces and
        animate_horizontally/animate_vertically/animate_opacity; DynamicEntryBox takes
        entry_widget_class and num_designer_preview_entries. Colors are {r,g,b,a} in 0-1 with a
        defaulting to 1. Style structs are
        assigned directly; SynchronizeProperties is never called.
        NotSupportedForWidget means kind does not match the widget class; InvalidRequest lists
        the fields the kind accepts. Returns applied and widget_class.
        """
        params: dict[str, Any] = {"path": path, "name": name, "compile": compile, "save": save}
        optional = {
            "kind": kind,
            "texture": texture,
            "material": material,
            "tint": tint,
            "draw_as": draw_as,
            "margin": margin,
            "image_size": image_size,
            "state": state,
            "opacity": opacity,
            "color_and_opacity": color_and_opacity,
            "background_color": background_color,
            "fill_color": fill_color,
            "background_texture": background_texture,
            "fill_texture": fill_texture,
            "bar_fill_type": bar_fill_type,
            "border_padding": border_padding,
            "is_marquee": is_marquee,
            "font": font,
            "typeface": typeface,
            "font_size": font_size,
            "letter_spacing": letter_spacing,
            "auto_wrap": auto_wrap,
            "wrap_text_at": wrap_text_at,
            "line_height_percentage": line_height_percentage,
            "min_desired_width": min_desired_width,
            "text_transform_policy": text_transform_policy,
            "strike_texture": strike_texture,
            "strike_color": strike_color,
            "color": color,
            "shadow_color": shadow_color,
            "shadow_offset": shadow_offset,
            "justification": justification,
            "outline_color": outline_color,
            "outline_size": outline_size,
            "bar_color": bar_color,
            "handle_color": handle_color,
            "padding": padding,
            "horizontal_alignment": horizontal_alignment,
            "vertical_alignment": vertical_alignment,
            "target": target,
            "border_color": border_color,
            "rollout_animation_seconds": rollout_animation_seconds,
            "entry_widget_class": entry_widget_class,
            "num_designer_preview_entries": num_designer_preview_entries,
            "selection_mode": selection_mode,
            "orientation": orientation,
            "entry_spacing": entry_spacing,
            "entry_height": entry_height,
            "entry_width": entry_width,
            "tile_alignment": tile_alignment,
            "style_asset": style_asset,
            "is_selectable": is_selectable,
            "is_toggleable": is_toggleable,
            "is_interaction_enabled": is_interaction_enabled,
            "selected": selected,
            "min_width": min_width,
            "min_height": min_height,
            "activated_visibility": activated_visibility,
            "deactivated_visibility": deactivated_visibility,
            "auto_activate": auto_activate,
            "is_modal": is_modal,
            "width_override": width_override,
            "height_override": height_override,
            "stretch": stretch,
            "stretch_direction": stretch_direction,
            "user_specified_scale": user_specified_scale,
            "ignore_inherited_scale": ignore_inherited_scale,
            "pad_left": pad_left,
            "pad_right": pad_right,
            "pad_top": pad_top,
            "pad_bottom": pad_bottom,
            "window_buttons_enabled": window_buttons_enabled,
            "double_click_toggles_fullscreen": double_click_toggles_fullscreen,
            "phase": phase,
            "phase_count": phase_count,
            "render_on_invalidation": render_on_invalidation,
            "render_on_phase": render_on_phase,
            "retain_rendering": retain_rendering,
            "effect_material": effect_material,
            "texture_parameter": texture_parameter,
            "can_cache": can_cache,
            "number_of_pieces": number_of_pieces,
            "period": period,
            "radius": radius,
            "placement": placement,
            "fit_in_window": fit_in_window,
            "menu_class": menu_class,
            "content_padding": content_padding,
            "max_list_height": max_list_height,
            "has_down_arrow": has_down_arrow,
            "options_add": options_add,
            "options_remove": options_remove,
            "options_clear": options_clear,
            "decorator_classes": decorator_classes,
            "blur_strength": blur_strength,
            "animate_horizontally": animate_horizontally,
            "animate_vertically": animate_vertically,
            "animate_opacity": animate_opacity,
        }
        for key, value in optional.items():
            if value is not None and value != "":
                params[key] = value
        if len(params) == 4:
            return _error("InvalidRequest", "at least one style field is required")
        return _unwrap(client.call(messages.WIDGET_SET_STYLE, params))

    @mcp.tool()
    def widget_get_property(
        path: str,
        name: str,
        property: str = "",
        slot: bool = False,
    ) -> dict[str, Any]:
        """Get editable widget properties, or panel slot properties when slot is true.

        property: reflection name, authored name, or standardized JSON name. Omit it to dump every editable property.
        Structs are objects and arrays are arrays.
        name may be a tree_path. Inherited and nested widgets are read only.
        PropertyNotEditable means the property is not editable. PropertyNotFound means the name does not match.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_GET_PROPERTY,
                {"path": path, "name": name, "property": property, "slot": slot},
            )
        )

    @mcp.tool()
    def widget_set_properties(
        path: str,
        name: str,
        values: Optional[dict[str, Any]] = None,
        property: str = "",
        value: Any = None,
        slot: bool = False,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Patch editable widget or panel slot properties.

        Pass values, or property plus value. slot=true writes the panel slot, such as a CanvasPanelSlot.
        Structs are objects and arrays are arrays. null clears an object reference or a container.
        A string is still Unreal export text. PropertyNotEditable means the property is not editable.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if values is not None:
            params["values"] = values
        else:
            params["property"] = property
            params["value"] = value
        return _unwrap(client.call(messages.WIDGET_SET_PROPERTIES, params))

    @mcp.tool()
    def widget_set_properties_many(
        path: str,
        widgets: list[dict[str, Any]],
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Patch editable properties on 1 to 100 widgets in one transaction.

        widgets is [{name, slot?, values}]. Any error leaves every widget unchanged.
        The result has total, count, and failed plus items with index, input, name, slot, and ok;
        a failure also puts the processed items and the failing index in error.details.
        """
        invalid = _validate_item_keys(widgets, ("name", "slot", "values"))
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.WIDGET_SET_PROPERTIES_MANY,
                {"path": path, "widgets": widgets, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def widget_set_variable(
        path: str,
        name: str,
        is_variable: bool,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set bIsVariable. Compile adds or removes the generated Blueprint member variable."""
        return _unwrap(
            client.call(
                messages.WIDGET_SET_VARIABLE,
                {
                    "path": path,
                    "name": name,
                    "is_variable": is_variable,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_animations(path: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Widget Blueprint animations.

        Each item has name, display_name, start, end, fps, binding_count, and track_count.
        start and end are seconds. New animations use 20 fps.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.WIDGET_LIST_ANIMATIONS, {"path": path, "offset": offset, "limit": limit}))

    @mcp.tool()
    def widget_get_animation(path: str, animation: str) -> dict[str, Any]:
        """Read one Widget Blueprint animation.

        Returns name, display_name, start, end, fps, binding_count, track_count, and
        has_movie_scene. start and end are seconds. AnimationNotFound lists close names.
        """
        return _unwrap(
            client.call(messages.WIDGET_GET_ANIMATION, {"path": path, "animation": animation})
        )

    @mcp.tool()
    def widget_create_animation(
        path: str,
        name: str = "",
        start: float = 0.0,
        end: float = 5.0,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create a widget animation. name may be empty and becomes NewAnimation with a suffix if needed.

        start defaults to 0 and end defaults to 5 seconds. Display rate is 20 fps.
        The name must not collide with an animation, widget, or function.
        A parent BindWidgetAnim property may use that property's name.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_CREATE_ANIMATION,
                {
                    "path": path,
                    "name": name,
                    "start": start,
                    "end": end,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_rename_animation(
        path: str,
        name: str,
        new_name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Rename an animation's display label, object, and MovieScene.

        Blueprint references and animation event nodes follow new_name.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_RENAME_ANIMATION,
                {
                    "path": path,
                    "name": name,
                    "new_name": new_name,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_delete_animation(
        path: str,
        name: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Delete one widget animation and animation event nodes that pointed at it."""
        return _unwrap(
            client.call(
                messages.WIDGET_DELETE_ANIMATION,
                {"path": path, "name": name, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    def widget_set_animation_range(
        path: str,
        name: str,
        start: float,
        end: float,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set an animation playback range in seconds. end must be greater than start after tick snapping."""
        return _unwrap(
            client.call(
                messages.WIDGET_SET_ANIMATION_RANGE,
                {
                    "path": path,
                    "name": name,
                    "start": start,
                    "end": end,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 1000))
    def widget_list_tracks(
        path: str,
        animation: str = "",
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """List animation tracks. animation limits the list to one animation.

        Each track has animation, widget, slot, property, type, class, and key_count.
        type is float, bool, byte, color, transform, margin, vector, integer, string, object, transform3d, material, or other.
        A material item also has parameter and parameter_type (scalar, vector, color, or bool).
        An object track also has object_class.
        offset/limit page the rows in animation order (limit default 100, max 1000; 0 = all);
        the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_LIST_TRACKS,
                {"path": path, "animation": animation, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_get_keys(
        path: str,
        animation: str,
        widget: str,
        property: str,
        slot: bool = False,
        parameter: str = "",
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read keys for one widget or panel-slot property track. Times are seconds.

        parameter reads one brush material parameter instead of a property track.
        Float channels also return pre and post.
        offset/limit page the keys (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        """
        params: dict[str, Any] = {
            "path": path,
            "animation": animation,
            "widget": widget,
            "property": property,
            "slot": slot,
            "offset": offset,
            "limit": limit,
        }
        if parameter:
            params["parameter"] = parameter
        return _unwrap(client.call(messages.WIDGET_GET_KEYS, params))

    @mcp.tool()
    def widget_set_keys(
        path: str,
        animation: str,
        widget: str,
        property: str,
        keys: list[dict[str, Any]],
        slot: bool = False,
        interp: str = "",
        parameter: str = "",
        parameter_type: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace keys on one property track; a missing track is created and an empty list clears it.

        Times are seconds. interp is cubic, linear, or constant. Key shapes: {time, value} for scalar types,
        {time, x, y[, z, w]} for vector, {time, r, g, b, a} for color, {time, left, top, right, bottom} for
        margin, and transform/transform3d objects. object value is an object path or null. Omitted arrive and
        leave keep automatic tangents. Duplicate times return DuplicateTime; bool and FText return
        UnsupportedTrack. Full key rules: README `widget_set_keys`.
        """
        params: dict[str, Any] = {
            "path": path,
            "animation": animation,
            "widget": widget,
            "property": property,
            "keys": keys,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if interp:
            params["interp"] = interp
        if parameter:
            params["parameter"] = parameter
            params["parameter_type"] = parameter_type
        return _unwrap(client.call(messages.WIDGET_SET_KEYS, params))

    @mcp.tool()
    @param_rules(tolerance=NumberRange(0))
    def widget_set_key(
        path: str,
        animation: str,
        widget: str,
        property: str,
        key: Optional[dict[str, Any]] = None,
        time: Optional[float] = None,
        slot: bool = False,
        parameter: str = "",
        parameter_type: str = "",
        mode: str = "upsert",
        tolerance: float = 0.0,
        interp: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Insert, replace, or remove one animation key on a property or material track.

        mode is upsert (default) or remove. Upsert requires key, an object in the same shape as
        one widget_set_keys element, and uses key.time. Remove requires time. A key whose frame is
        within tolerance seconds (0 to 0.5, default 0) of the requested time is replaced or
        removed; otherwise upsert inserts it and remove returns KeyNotFound with time, tolerance,
        nearest_time, and keys_total. A missing property track is created for upsert. interp is
        cubic, linear, or constant; it defaults to the existing track interpolation, and non-cubic
        writes drop arrive/leave tangents. Material parameters also require parameter and
        parameter_type; bool material parameters are UnsupportedTrack.
        Returns action (inserted, replaced, or removed), key_count, the written key,
        replaced_time or removed_time, track identity, and saved/dirty/compile.
        """
        if mode not in ("upsert", "remove"):
            return _error(
                "InvalidRequest",
                "mode must be upsert or remove",
                {"parameter": "mode", "allowed": ["upsert", "remove"]},
            )
        if (
            isinstance(tolerance, bool)
            or not isinstance(tolerance, (int, float))
            or not math.isfinite(float(tolerance))
            or tolerance < 0
            or tolerance > 0.5
        ):
            return _error(
                "InvalidRequest",
                "tolerance must be from 0 to 0.5",
                {"parameter": "tolerance", "min": 0, "max": 0.5, "got": tolerance},
            )
        if time is not None and (
            isinstance(time, bool)
            or not isinstance(time, (int, float))
            or not math.isfinite(float(time))
            or time < 0
        ):
            return _error(
                "InvalidRequest",
                "time must be a finite number >= 0",
                {"parameter": "time", "min": 0, "got": time},
            )
        if mode == "upsert":
            if not isinstance(key, dict):
                return _error(
                    "InvalidRequest", "key must be an object for upsert", {"parameter": "key"}
                )
            key_time = key.get("time")
            if (
                isinstance(key_time, bool)
                or not isinstance(key_time, (int, float))
                or not math.isfinite(float(key_time))
                or key_time < 0
            ):
                return _error(
                    "InvalidRequest",
                    "key.time must be a finite number >= 0",
                    {"parameter": "key.time", "min": 0, "got": key_time},
                )
            if time is not None and abs(float(time) - float(key_time)) > 1e-4:
                return _error(
                    "InvalidRequest",
                    "time must match key.time when both are provided",
                    {"parameter": "time", "got": time},
                )
        elif time is None:
            return _error(
                "InvalidRequest", "time is required when mode=remove", {"parameter": "time"}
            )
        params: dict[str, Any] = {
            "path": path,
            "animation": animation,
            "widget": widget,
            "property": property,
            "slot": slot,
            "mode": mode,
            "tolerance": tolerance,
            "compile": compile,
            "save": save,
        }
        if key is not None:
            params["key"] = key
        if time is not None:
            params["time"] = time
        if interp:
            params["interp"] = interp
        if parameter:
            params["parameter"] = parameter
            params["parameter_type"] = parameter_type
        return _unwrap(client.call(messages.WIDGET_SET_KEY, params))

    @mcp.tool()
    def widget_set_tracks_many(
        path: str,
        tracks: list[dict[str, Any]],
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Write 1 to 100 animation property tracks in one call.

        tracks is [{animation, widget, property, keys, slot?, interp?, parameter?,
        parameter_type?}]. Each entry matches widget_set_keys. Items are pre-validated before any
        write; each track is then applied with compile=false and save=false. When every track
        succeeds, the Widget Blueprint is compiled with save (or saved when compile=false).
        A protocol failure leaves earlier tracks applied, returns saved=false and dirty=true, and
        reports the failing index; the call is not atomic. Returns ok, total, count, failed,
        failed_count, succeeded, partial, save_requested, saved, dirty, and items with index, ok,
        input, and result or error.
        """
        if not isinstance(tracks, list) or not tracks or len(tracks) > 100:
            return _error(
                "InvalidRequest",
                "tracks must contain from 1 to 100 items",
                {"parameter": "tracks", "min_items": 1, "max_items": 100, "got": len(tracks) if isinstance(tracks, list) else 0},
            )
        invalid = _validate_item_keys(
            tracks,
            ("animation", "widget", "property", "keys", "slot", "interp", "parameter", "parameter_type"),
        )
        if invalid is not None:
            return invalid
        for index, track in enumerate(tracks):
            for field in ("animation", "widget", "property"):
                if not isinstance(track.get(field), str) or not track.get(field):
                    return _error(
                        "InvalidRequest",
                        f"{field} is required",
                        {"index": index, "field": field},
                    )
            if not isinstance(track.get("keys"), list):
                return _error(
                    "InvalidRequest",
                    "keys must be an array",
                    {"index": index, "field": "keys"},
                )
        items: list[dict[str, Any]] = []
        failed = 0
        for index, track in enumerate(tracks):
            params = {
                "path": path,
                "animation": track["animation"],
                "widget": track["widget"],
                "property": track["property"],
                "keys": track["keys"],
                "slot": bool(track.get("slot", False)),
                "compile": False,
                "save": False,
            }
            for key in ("interp", "parameter", "parameter_type"):
                if track.get(key) is not None:
                    params[key] = track[key]
            response = client.call(messages.WIDGET_SET_KEYS, params, timeout=180.0)
            if response.get("ok"):
                items.append({"index": index, "ok": True, "input": track, "result": response.get("result")})
            else:
                failed += 1
                items.append(
                    {
                        "index": index,
                        "ok": False,
                        "input": track,
                        "error": response.get("error") or {"code": "error", "message": "widget.set_keys failed"},
                    }
                )
        saved = False
        dirty = True
        compile_info: dict[str, Any] = {}
        if failed == 0:
            if compile:
                response = client.call(
                    messages.BLUEPRINT_COMPILE, {"path": path, "save": save}, timeout=180.0
                )
                if response.get("ok"):
                    result = response.get("result") or {}
                    saved = bool(result.get("saved", False))
                    dirty = bool(result.get("dirty", not saved))
                    compile_info = result.get("compile") or {}
                else:
                    return _error(
                        "CompileFailed",
                        "blueprint.compile failed after applying the tracks",
                        {"path": path, "items": items, "saved": False, "dirty": True, "cause": response.get("error")},
                    )
            elif save:
                response = client.call(messages.ASSET_SAVE, {"path": path}, timeout=180.0)
                if response.get("ok"):
                    result = response.get("result") or {}
                    saved = bool(result.get("saved", False))
                    dirty = bool(result.get("dirty", not saved))
                else:
                    return _error(
                        "SaveFailed",
                        "asset.save failed after applying the tracks",
                        {"path": path, "items": items, "saved": False, "dirty": True, "cause": response.get("error")},
                    )
        succeeded = max(0, len(tracks) - failed)
        return {
            "ok": failed == 0,
            "total": len(tracks),
            "count": len(tracks),
            "failed": failed,
            "failed_count": failed,
            "succeeded": succeeded,
            "partial": 0 < succeeded < len(tracks),
            "save_requested": save,
            "saved": saved,
            "dirty": dirty,
            "compile": compile_info,
            "items": items,
        }

    @mcp.tool()
    def widget_remove_track(
        path: str,
        animation: str,
        widget: str,
        property: str,
        slot: bool = False,
        parameter: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove one property track. The possessable and animation binding are removed when no tracks remain.

        parameter removes one brush material parameter. The material track is removed when no parameters remain.
        """
        params: dict[str, Any] = {
            "path": path,
            "animation": animation,
            "widget": widget,
            "property": property,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if parameter:
            params["parameter"] = parameter
        return _unwrap(client.call(messages.WIDGET_REMOVE_TRACK, params))

    @mcp.tool()
    def widget_set_infinity(
        path: str,
        animation: str,
        widget: str,
        property: str,
        pre: str,
        post: str,
        slot: bool = False,
        parameter: str = "",
        parameter_type: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set pre and post infinity on every float channel of an existing track.

        pre and post are constant, linear, cycle, cycle_with_offset, oscillate, or none.
        parameter sets one brush material parameter. Keys are unchanged.
        Bool, byte, integer, string, and object tracks return UnsupportedTrack.
        """
        params: dict[str, Any] = {
            "path": path,
            "animation": animation,
            "widget": widget,
            "property": property,
            "pre": pre,
            "post": post,
            "slot": slot,
            "compile": compile,
            "save": save,
        }
        if parameter:
            params["parameter"] = parameter
            params["parameter_type"] = parameter_type
        return _unwrap(client.call(messages.WIDGET_SET_INFINITY, params))

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_bindings(
        path: str,
        name: str = "",
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """List property and event bindings on a Widget Blueprint.

        name filters to one widget. Omit it to list every binding in this asset.
        Each item has widget, property, kind (function or property), function, source_property,
        source_path, and display.
        offset/limit page the rows in authoring order (limit default 100, max 1000; 0 = all);
        the result includes total, offset, limit, count, and truncated.
        A missing name returns WidgetNotFound.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_LIST_BINDINGS,
                {"path": path, "name": name, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_bindable(path: str, name: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List properties and events that can be bound on one widget.

        name may be a tree_path. Each item has property, kind (property or event), and pure.
        Property bindings require a pure function. bindings_allowed is false when property bindings are disabled.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.WIDGET_LIST_BINDABLE, {"path": path, "name": name, "offset": offset, "limit": limit}))

    @mcp.tool()
    def widget_set_binding(
        path: str,
        name: str,
        property: str,
        function: str = "",
        source: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Bind a widget property or event to an existing function, or to a property path.

        Pass function or source, not both. function is a function on this Widget Blueprint.
        source is a dotted property path on this Widget Blueprint, such as Health or Stats.Health.
        property is the widget property, such as Text, or the event, such as OnClicked.
        Attribute bindings must be pure and return BindingsNotAllowed when the project disables them.
        SignatureMismatch, FunctionNotPure, PropertyNotBindable, PropertyNotFound, and BindingInvalid
        report a rejected binding. An existing binding for the same widget and property is replaced.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_SET_BINDING,
                {
                    "path": path,
                    "name": name,
                    "property": property,
                    "function": function,
                    "source": source,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_create_binding(
        path: str,
        name: str,
        property: str,
        function: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Create a binding function and bind a widget property or event to it.

        An empty function name becomes Get{Widget}{Property} for a property, or On{Widget}{Event}
        for an event, with a numeric suffix when that name is taken. Property bindings are pure.
        PropertyNotBindable, BindingsNotAllowed, and CreateBindingFailed report a rejected binding.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_CREATE_BINDING,
                {
                    "path": path,
                    "name": name,
                    "property": property,
                    "function": function,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_clear_binding(
        path: str,
        name: str,
        property: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove the binding for one widget property or event. BindingNotFound means there is none."""
        return _unwrap(
            client.call(
                messages.WIDGET_CLEAR_BINDING,
                {
                    "path": path,
                    "name": name,
                    "property": property,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_list_required(path: str) -> dict[str, Any]:
        """List BindWidget and BindWidgetAnim properties required by the parent class.

        widgets have index, name, class, optional, actual_class, and status (ok, missing, or
        type_mismatch). animations have index, name, class, optional, is_transient, and status
        (ok or missing). The lists are bounded by the parent class and are not paged.
        Inherited widgets that live only on a parent Widget Blueprint are not searched.
        """
        return _unwrap(client.call(messages.WIDGET_LIST_REQUIRED, {"path": path}))

    @mcp.tool()
    def widget_list_properties(
        path: str,
        properties: list[str],
        name: str = "",
        class_name: str = "",
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """Read projected editable properties for every widget in this Widget Blueprint.

        properties is ["*"] or 1 to 50 standardized JSON property names, the same names
        widget_get_property and widget_list_widgets report (engine property name with the first
        letter lowercased). A row carries only the requested keys that widget exposes. A name
        that no widget in the tree exposes returns UnknownParameter with details.parameter,
        details.unknown, and up to 20 details.allowed candidates.
        name filters by widget name or tree_path substring and class_name by class name or class
        path substring; both apply before paging. The effective tree is used (this tree, or the
        nearest parent tree when this tree is empty; rows then carry inherited and owner).
        offset/limit page the rows (limit 0 = all; max 500).
        Each row has name, class, parent, tree_path, and properties.
        Returns path, widget_tree_owner, inherited_tree, widgets, properties_requested, total,
        offset, limit, count, and truncated. Read-only.
        """
        if not isinstance(properties, list) or not properties:
            return _error(
                "InvalidRequest",
                "properties must contain from 1 to 50 names or [\"*\"]",
                {"parameter": "properties", "got": properties},
            )
        all_properties = properties == ["*"]
        if "*" in properties and not all_properties:
            return _error(
                "InvalidRequest",
                "properties must be [\"*\"] or named fields, not both",
                {"parameter": "properties"},
            )
        if not all_properties:
            if len(properties) > 50:
                return _error(
                    "InvalidRequest",
                    "properties must contain at most 50 names",
                    {"parameter": "properties", "max_items": 50, "got": len(properties)},
                )
            if any(not isinstance(item, str) or not item for item in properties):
                return _error(
                    "InvalidRequest",
                    "properties must contain non-empty strings",
                    {"parameter": "properties", "got": properties},
                )
        error = _int_range_error("offset", offset, 0, 2147483647)
        if error is not None:
            return error
        error = _int_range_error("limit", limit, 0, 500)
        if error is not None:
            return error
        params: dict[str, Any] = {
            "path": path,
            "properties": properties,
            "offset": offset,
            "limit": limit,
        }
        if name:
            params["name"] = name
        if class_name:
            params["class"] = class_name
        return _unwrap(client.call(messages.WIDGET_LIST_PROPERTIES, params))

    @mcp.tool()
    def widget_search_properties(
        property: str,
        value: Any = None,
        match: str = "eq",
        path: str = "/Game",
        name_query: str = "",
        class_name: str = "",
        max_assets: int = 50,
        offset: int = 0,
        limit: int = 100,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Search Widget Blueprints for widgets whose editable property matches a value.

        property is a dotted standardized JSON path such as text, font.size, or
        colorAndOpacity.specifiedColor.r. The first segment is read through widget_list_properties
        and the rest walks nested objects. Omit value to match every widget that exposes the path.
        match is eq (default; string equality, numbers within 1e-4, or bool) or contains
        (case-insensitive substring on strings). value may be a string, number, or bool.
        path and name_query select candidate Widget Blueprints; up to max_assets (1-200) are
        loaded and only each asset's own tree is scanned. max_seconds (1-60) bounds the wall
        time. max_matches (1-2000) caps the scan, which stops between assets once the page is
        filled. offset/limit page the matches (limit 0-500, default 100; 0 = all rows, capped at
        500); rows are sorted by asset, widget, and tree_path before paging.
        Each match has asset, widget, class, tree_path, and value. property_found is false when
        no scanned widget exposes the path. total_exact is false when the scan stopped early;
        stopped_reason is limit, time, or assets. Read-only.
        Returns property, value, match, assets_scanned, assets_matched, property_found, errors,
        matches, total, total_exact, offset, limit, count, truncated, scan_truncated,
        per_asset_truncated, stopped_reason, and elapsed_ms.
        """
        if not property:
            return _error("InvalidRequest", "property is required")
        if match not in ("eq", "contains"):
            return _error(
                "InvalidRequest",
                "match must be eq or contains",
                {"parameter": "match", "allowed": ["eq", "contains"]},
            )
        if isinstance(value, (dict, list)):
            return _error(
                "InvalidRequest",
                "value must be a string, number, bool, or null",
                {"parameter": "value", "got": value},
            )
        if match == "contains" and value is not None and not isinstance(value, str):
            return _error(
                "InvalidRequest",
                "contains requires a string value",
                {"parameter": "value", "got": value},
            )
        for field_name, field_value, minimum, maximum in (
            ("max_assets", max_assets, 1, 200),
            ("offset", offset, 0, 2147483647),
            ("limit", limit, 0, 500),
            ("max_matches", max_matches, 1, 2000),
        ):
            error = _int_range_error(field_name, field_value, minimum, maximum)
            if error is not None:
                return error
        if (
            isinstance(max_seconds, bool)
            or not isinstance(max_seconds, (int, float))
            or not math.isfinite(float(max_seconds))
            or max_seconds < 1.0
            or max_seconds > 60.0
        ):
            return _error(
                "InvalidRequest",
                "max_seconds must be a number from 1 to 60",
                {"parameter": "max_seconds", "min": 1, "max": 60, "got": max_seconds},
            )

        top_level, _, nested = property.partition(".")
        nested_segments = nested.split(".") if nested else []
        page_offset = int(offset)
        page_limit = int(limit)
        if page_limit == 0:
            page_limit = 500
        stop_at = min(int(max_matches), page_offset + page_limit)
        started = time.monotonic()
        deadline = started + float(max_seconds)

        search_params: dict[str, Any] = {
            "path": path,
            "class": "WidgetBlueprint",
            "limit": max_assets,
            "fields": ["object_path"],
        }
        if name_query:
            search_params["query"] = name_query
        search = _unwrap(client.call(messages.ASSET_SEARCH, search_params, timeout=60.0))
        if "error" in search:
            return search
        assets, search_error = _asset_search_rows(search)
        if search_error is not None:
            return search_error

        matches: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        matched_assets: set[str] = set()
        scanned = 0
        per_asset_truncated = 0
        property_found = False
        stopped = ""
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
            list_params: dict[str, Any] = {
                "path": asset_path,
                "properties": [top_level],
                "offset": 0,
                "limit": 0,
            }
            if class_name:
                list_params["class"] = class_name
            response = client.call(
                messages.WIDGET_LIST_PROPERTIES,
                list_params,
                timeout=min(timeout, 60.0),
            )
            scanned += 1
            if not response.get("ok"):
                error = response.get("error") or {}
                if error.get("code") != "UnknownParameter":
                    errors.append({"asset": asset_path, "error": error})
                continue
            result = response.get("result") or {}
            if result.get("inherited_tree"):
                continue
            if result.get("truncated"):
                per_asset_truncated += 1
            for row in result.get("widgets") or []:
                properties = row.get("properties") or {}
                if top_level not in properties:
                    continue
                leaf = properties[top_level]
                found = True
                for segment in nested_segments:
                    if isinstance(leaf, dict) and segment in leaf:
                        leaf = leaf[segment]
                    else:
                        found = False
                        break
                if not found:
                    continue
                property_found = True
                if value is not None and not _property_value_matches(leaf, value, match):
                    continue
                matches.append(
                    {
                        "asset": asset_path,
                        "widget": row.get("name"),
                        "class": row.get("class"),
                        "tree_path": row.get("tree_path"),
                        "value": leaf,
                    }
                )
                matched_assets.add(asset_path)

        matches.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("widget", "")),
                str(row.get("tree_path", "")),
            )
        )
        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "property": property,
            "value": value,
            "match": match,
            "assets_scanned": scanned,
            "assets_matched": len(matched_assets),
            "property_found": property_found,
            "errors": errors,
        }
        payload.update(
            _page_matches(
                matches,
                page_offset,
                page_limit,
                started=started,
                stopped_reason=stopped or ("assets" if search.get("truncated") else ""),
                per_asset_truncated=per_asset_truncated,
                scan_truncated=bool(search.get("truncated")),
                field="matches",
            )
        )
        return payload

    @mcp.tool()
    @param_rules(
        max_issues=IntRange(1, 5000),
        offset=IntRange(0),
        limit=IntRange(0, 2000),
        text_checks=Bool(),
        max_text_depth=IntRange(1, 4),
    )
    def widget_validate(
        path: str,
        max_issues: int = 500,
        offset: int = 0,
        limit: int = 100,
        text_checks: bool = False,
        max_text_depth: int = 1,
        list_checks: bool = False,
    ) -> dict[str, Any]:
        """Check one Widget Blueprint for structural and binding problems without writing it.

        Checks the effective tree (this tree, or the nearest parent tree when this tree is empty):
        an empty tree, parent BindWidget and BindWidgetAnim requirements, variable widgets missing from
        the generated class, property and event bindings whose target widget, delegate, source path,
        function, signature, or purity is wrong, and animation bindings whose widget or panel slot is
        missing. Each issue has severity (error, warning, info), code, optional widget, animation, and
        property, and message. Rows are ordered by severity, code, widget, then message.
        text_checks adds localization issues (off by default to keep existing issue lists stable):
        TextUnlocalized and EmptyText warnings, TextKeyNotFound and TextKeyConflict errors, and
        TextKeyShared info. max_text_depth (1-4, default 1) follows placed UserWidget instances into
        their own Widget Blueprints; issue rows carry owner, widget_path, text_namespace, text_key,
        string_table, and is_localized.
        list_checks (off by default) checks ListView, TileView, and TreeView entry classes:
        ListEntryClassMissing is a warning when no entry class is set, and ListEntryClassInvalid is
        an error when the class does not implement UserListEntry; the row carries
        entry_widget_class and required_interface. The effective tree and its named slots are
        checked; placed UserWidget internals are validated on their own asset.
        max_issues (1-5000, default 500) bounds collection; when it stops early, scan_truncated is true,
        stopped_reason is issues, total_exact is false, and issues_total is an observed lower bound.
        offset/limit page the issues (limit default 100, max 2000; 0 = all); truncated reports the page.
        Returns path, parent_class, generated_class, inherited_tree, widget_count, issues, issues_total,
        offset, limit, count, truncated, errors, warnings, infos, scan_truncated, total_exact, and
        stopped_reason. Read-only: it does not compile, check out, or save.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_VALIDATE,
                {
                    "path": path,
                    "max_issues": max_issues,
                    "offset": offset,
                    "limit": limit,
                    "text_checks": text_checks,
                    "max_text_depth": max_text_depth,
                    "list_checks": list_checks,
                },
            )
        )

    @mcp.tool()
    def widget_export(
        path: str,
        include_properties: bool = True,
        include_slot_properties: bool = True,
        include_designer: bool = False,
        include_bindings: bool = False,
        include_animations: bool = False,
        include_text_identity: bool = False,
    ) -> dict[str, Any]:
        """Export this Widget Blueprint's tree as a widget_build-compatible spec.

        The spec root is {class, name?, is_variable?, properties?, slot_properties?,
        children?}; children keep panel order and named-slot children carry slot. class is the
        widget class path, so native widgets and placed Widget Blueprints round-trip through
        widget_build. Nesting is limited to 32 levels and 500 widgets; a deeper or larger tree
        returns InvalidRequest. Only this asset's own tree is exported: InheritedTree means the
        tree comes from a parent Widget Blueprint, and InvalidRequest means the tree is empty.
        Read-only.
        include_properties (default true) adds each widget's importable editable properties;
        instanced, transient, text-export-transient, deprecated, and edit-const properties are
        omitted, and the panel slot object is represented by slot_properties instead. The values
        are the same JSON that widget_set_properties accepts. include_slot_properties (default
        true) adds each non-root widget's importable panel slot properties.
        include_designer adds a top-level designer snapshot (designer settings plus
        designer_flags with locked/hidden), include_bindings adds a top-level bindings list, and
        include_animations adds animation metadata with event rows. include_text_identity adds a
        top-level texts list carrying each TextBlock/RichTextBlock text with namespace, key,
        string_table, is_localized, and is_culture_invariant. These sidecars are top-level keys,
        never node keys, so the default export remains directly buildable.
        Returns path, root, widget_count, include_* flags, and the requested sidecars.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_EXPORT,
                {
                    "path": path,
                    "include_properties": include_properties,
                    "include_slot_properties": include_slot_properties,
                    "include_designer": include_designer,
                    "include_bindings": include_bindings,
                    "include_animations": include_animations,
                    "include_text_identity": include_text_identity,
                },
            )
        )

    @mcp.tool()
    def widget_wrap(
        path: str,
        name: str,
        class_name: str,
        new_name: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Wrap one widget in a new panel. The panel keeps that widget's existing slot.

        class_name must be a UPanelWidget subclass, such as /Script/UMG.SizeBox.
        new_name names the panel. An empty name lets the editor generate one.
        InvalidWidgetClass means the class is not an instantiable panel.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_WRAP,
                {
                    "path": path,
                    "name": name,
                    "class": class_name,
                    "new_name": new_name,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_replace(
        path: str,
        name: str,
        class_name: str,
        new_name: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Replace one widget with another class and keep its slot.

        Panel children move when the replacement can hold them. Named-slot content moves when the
        replacement has the same slot names. An empty new_name keeps a non-generated name.
        ChildrenRemain and SlotContentRemains mean the replacement cannot hold the existing content.
        CircularReference means the new UserWidget would cycle back to this asset.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_REPLACE,
                {
                    "path": path,
                    "name": name,
                    "class": class_name,
                    "new_name": new_name,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_replace_with_child(
        path: str,
        name: str,
        slot: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove a widget and put its only child in that widget's place.

        A panel must have exactly one child and no filled named slots.
        A named-slot host with one filled slot can omit slot. Pass slot to choose the content.
        ChildCount, SlotEmpty, SlotNotFound, and ChildrenRemain report a rejected replacement.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_REPLACE_WITH_CHILD,
                {
                    "path": path,
                    "name": name,
                    "slot": slot,
                    "compile": compile,
                    "save": save,
                },
            )
        )


    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 500), max_classes=IntRange(1, 20000), max_seconds=NumberRange(0.1, 120))
    def widget_list_classes(
        query: str = "",
        offset: int = 0,
        limit: int = 100,
        max_classes: int = 2000,
        max_seconds: float = 10.0,
        fields: Optional[list[str]] = None,
    ) -> dict[str, Any]:
        """List widget classes that can be placed.

        Each item has name, class, category, and kind (native or widget_blueprint).
        class is a path accepted by widget_add_widget. query matches name, class, or category.
        offset defaults to 0. limit defaults to 100 and must be from 0 to 500; 0 returns every class.
        max_classes (default 2000) and max_seconds (default 10) bound the palette build; when the
        scan stops early, scan_truncated is true, stopped_reason is classes, time, or cancelled,
        total is an observed lower bound, and total_exact is false; scanned_classes reports how
        many palette entries were collected. cached reports whether the 10 second palette cache
        was reused. fields projects row keys (["*"] is accepted).
        The result includes total, offset, limit, count, truncated, and elapsed_ms.
        InvalidRequest means offset or limit is out of range.
        """
        result = _unwrap(
            client.call(
                messages.WIDGET_LIST_CLASSES,
                {
                    "query": query,
                    "offset": offset,
                    "limit": limit,
                    "max_classes": max_classes,
                    "max_seconds": max_seconds,
                },
            )
        )
        field_error = _apply_row_fields(
            result, "classes", fields, ("name", "class", "category", "kind")
        )
        return field_error if field_error is not None else result

    @mcp.tool()
    @param_rules(
        offset=IntRange(0),
        limit=IntRange(0, 2000),
        match_field=Enum(("text", "key", "namespace")),
    )
    def widget_list_texts(
        path: str,
        query: str = "",
        offset: int = 0,
        limit: int = 0,
        include_inherited: bool = False,
        key_query: str = "",
        namespace_query: str = "",
        string_table: str = "",
        match_field: str = "text",
        include_editable: bool = False,
        include_hints: bool = True,
        include_nested: bool = False,
        max_nesting: int = 1,
    ) -> dict[str, Any]:
        """List TextBlock, RichTextBlock, and text-input widgets with their current text.

        query keeps rows whose text contains the substring (case-insensitive); match_field selects
        text (default), key, or namespace for that query. key_query, namespace_query, and
        string_table add case-insensitive substring filters on the FText identity.
        Each item has widget, class, text, owner (the Widget Blueprint that owns the tree), path,
        namespace, key, string_table, is_localized, is_culture_invariant, text_kind (text or hint),
        is_editable, and is_password.
        include_editable (default false) also reads EditableText, EditableTextBox,
        MultiLineEditableTextBox, and MultiLineEditableText; include_hints (default true, only with
        include_editable) adds HintText rows with text_kind=hint.
        include_inherited walks this asset and every parent Widget Blueprint; the default uses
        this asset's tree, or the nearest parent tree when this asset has none.
        include_nested (default false) follows placed UserWidget instances into their own Widget
        Blueprints; max_nesting (1-8) bounds the levels, and rows keep the placement path in path.
        offset/limit page the text-sorted rows (limit 0 = all, max 2000); the result includes total,
        offset, limit, count, and truncated.
        """
        params: dict[str, Any] = {
            "path": path,
            "offset": offset,
            "limit": limit,
            "include_inherited": include_inherited,
            "match_field": match_field,
            "include_editable": include_editable,
            "include_hints": include_hints,
            "include_nested": include_nested,
            "max_nesting": max_nesting,
        }
        if query:
            params["query"] = query
        if key_query:
            params["key_query"] = key_query
        if namespace_query:
            params["namespace_query"] = namespace_query
        if string_table:
            params["string_table"] = string_table
        return _unwrap(client.call(messages.WIDGET_LIST_TEXTS, params))

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 200),
        offset=IntRange(0),
        limit=IntRange(0, 500),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        timeout=NumberRange(1, 1800),
        match_field=Enum(("text", "key", "namespace")),
    )
    def widget_search_text(
        text: str,
        path: str = "/Game",
        name_query: str = "",
        max_assets: int = 50,
        offset: int = 0,
        limit: int = 100,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        include_inherited: bool = False,
        key_query: str = "",
        namespace_query: str = "",
        string_table: str = "",
        match_field: str = "text",
        include_editable: bool = False,
        include_hints: bool = True,
        include_nested: bool = False,
        max_nesting: int = 1,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Search Widget Blueprints for text content containing text.

        Read-only. path and name_query select candidate Widget Blueprints; up to max_assets (1-200)
        assets are loaded. max_seconds (default 30) bounds the wall time; stopped_reason is limit,
        time, assets, or empty. include_inherited also reads parent Widget Blueprints.
        include_editable reads text-input widgets (text and hint rows); include_nested follows
        placed UserWidget instances into their own assets with max_nesting (1-8) levels.
        offset/limit page the accumulated matches (limit 0-500, default 100; 0 = all rows);
        max_matches (default 500, max 2000) caps the scan, which stops between assets once the page
        is filled; rows are sorted by asset, widget, path, and text before paging; total is
        observed and total_exact is false when the scan stopped early.
        match_field selects text (default), key, or namespace for text, and key_query,
        namespace_query, and string_table add identity substring filters.
        Each match has asset, widget, class, text, owner, path, namespace, key, string_table,
        is_localized, and is_culture_invariant. Assets that fail to load are listed in errors and
        do not fail the batch. The result includes assets_scanned, assets_matched, total,
        total_exact, offset, count, limit, scan_truncated, per_asset_truncated, stopped_reason,
        elapsed_ms, and truncated.
        """
        if not text:
            return {
                "ok": False,
                "error": {"code": "InvalidRequest", "message": "text is required"},
            }
        max_assets = int(max_assets)
        page_offset = int(offset)
        limit = int(limit)
        if limit == 0:
            limit = 500
        stop_at = min(int(max_matches), page_offset + limit)
        started = time.monotonic()
        deadline = started + float(max_seconds)

        search_params: dict[str, Any] = {
            "path": path,
            "class": "WidgetBlueprint",
            "limit": max_assets,
            "fields": ["object_path"],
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
            text_params: dict[str, Any] = {
                "path": asset_path,
                "query": text,
                "offset": 0,
                "limit": 200,
                "include_inherited": include_inherited,
                "match_field": match_field,
                "include_editable": include_editable,
                "include_hints": include_hints,
                "include_nested": include_nested,
                "max_nesting": max_nesting,
            }
            if key_query:
                text_params["key_query"] = key_query
            if namespace_query:
                text_params["namespace_query"] = namespace_query
            if string_table:
                text_params["string_table"] = string_table
            response = client.call(
                messages.WIDGET_LIST_TEXTS,
                text_params,
                timeout=min(timeout, 60.0),
            )
            scanned += 1
            if not response.get("ok"):
                errors.append({"asset": asset_path, "error": response.get("error")})
                continue
            result = response.get("result")
            rows = result.get("texts", []) if isinstance(result, dict) else []
            if isinstance(result, dict) and result.get("truncated"):
                per_asset_truncated += 1
            for row in rows:
                matches.append({"asset": asset_path, **row})
                matched_assets.add(asset_path)

        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "query": text,
            "assets_scanned": scanned,
            "assets_matched": len(matched_assets),
            "budget_exhausted": stopped == "time",
            "errors": errors,
        }
        matches.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("widget", "")),
                str(row.get("path", "")),
                str(row.get("text", "")),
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
    def widget_get_category(path: str) -> dict[str, Any]:
        """Get the palette category stored on this Widget Blueprint."""
        return _unwrap(client.call(messages.WIDGET_GET_CATEGORY, {"path": path}))

    @mcp.tool()
    def widget_set_category(
        path: str,
        category: str,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set the palette category on this Widget Blueprint and its generated class defaults.

        category may be an empty string.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_SET_CATEGORY,
                {"path": path, "category": category, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_slots(path: str, name: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List named slots on one placed widget.

        Each slot has name and content. content is empty when the slot is empty.
        is_named_slot_host is false for widgets that have no named slots.
        WidgetNotFound means the widget is not in this tree.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.WIDGET_LIST_SLOTS, {"path": path, "name": name, "offset": offset, "limit": limit}))

    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_animatable(path: str, name: str, offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List properties whose keys can be edited on this widget.

        Each item has property, type, and slot.
        type is float, bool, byte, color, transform, margin, vector, integer, string, object, or transform3d.
        slot true means the property is on the panel slot. A byte property includes enum when it has one.
        An object property includes object_class. FText is omitted.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(client.call(messages.WIDGET_LIST_ANIMATABLE, {"path": path, "name": name, "offset": offset, "limit": limit}))

    @mcp.tool()
    def widget_add_animation_event(
        path: str,
        animation: str,
        action: str,
        tag: str = "",
        graph: str = "",
        x: float = 0.0,
        y: float = 0.0,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Add a Started or Finished animation event node to the widget event graph.

        action is started or finished. tag is the optional user tag. graph defaults to the first event graph.
        x and y are the node position. The result includes guid and function.
        AnimationNotFound, AnimationEventExists, and GraphNotFound report a rejected node.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_ADD_ANIMATION_EVENT,
                {
                    "path": path,
                    "animation": animation,
                    "action": action,
                    "tag": tag,
                    "graph": graph,
                    "x": x,
                    "y": y,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    def widget_get_designer(path: str) -> dict[str, Any]:
        """Read the Widget Blueprint designer preview size, background, and tick frequency.

        size_mode is fill_screen, custom, custom_on_screen, desired, or desired_on_screen.
        size is {x, y}. preview_background is a Texture2D path, or null.
        tick is never or auto. A missing generated class is compiled first.
        """
        return _unwrap(client.call(messages.WIDGET_GET_DESIGNER, {"path": path}))

    @mcp.tool()
    def widget_set_designer(
        path: str,
        size_mode: str = "",
        size: Optional[dict[str, float]] = None,
        preview_background: Optional[str] = None,
        tick: str = "",
        clear_preview_background: bool = False,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Patch designer preview settings. Pass only the fields to change.

        size_mode is fill_screen, custom, custom_on_screen, desired, or desired_on_screen.
        size is {x, y}. preview_background is a Texture2D path.
        clear_preview_background true stores null. tick is never or auto.
        """
        params: dict[str, Any] = {"path": path, "compile": compile, "save": save}
        if size_mode:
            params["size_mode"] = size_mode
        if size is not None:
            params["size"] = size
        if clear_preview_background:
            params["preview_background"] = None
        elif preview_background is not None:
            params["preview_background"] = preview_background
        if tick:
            params["tick"] = tick
        return _unwrap(client.call(messages.WIDGET_SET_DESIGNER, params))

    @mcp.tool()
    def widget_set_designer_flags(
        path: str,
        name: str,
        locked: Optional[bool] = None,
        hidden: Optional[bool] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set designer lock and hidden flags on one widget in this tree.

        Pass locked, hidden, or both. Inherited and nested widgets are rejected.
        """
        params: dict[str, Any] = {"path": path, "name": name, "compile": compile, "save": save}
        if locked is not None:
            params["locked"] = locked
        if hidden is not None:
            params["hidden"] = hidden
        return _unwrap(client.call(messages.WIDGET_SET_DESIGNER_FLAGS, params))


    @mcp.tool()
    @param_rules(offset=IntRange(0), limit=IntRange(0, 2000))
    def widget_list_animation_events(path: str, animation: str = "", offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List Started and Finished animation event nodes.

        Each item has animation, action, tag, graph, guid, and function.
        animation limits the list to one animation.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes total, offset, limit, count, and truncated.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_LIST_ANIMATION_EVENTS,
                {"path": path, "animation": animation, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def widget_remove_animation_event(
        path: str,
        animation: str,
        action: str,
        tag: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Remove one Started or Finished animation event node.

        action is started or finished. tag is the optional user tag.
        AnimationEventNotFound means that animation, action, and tag have no node.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_REMOVE_ANIMATION_EVENT,
                {
                    "path": path,
                    "animation": animation,
                    "action": action,
                    "tag": tag,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    @param_rules(
        offset=IntRange(0),
        limit=IntRange(0, 2000),
        source=Enum(("brush", "retainer_effect")),
    )
    def widget_list_material_parameters(
        path: str,
        name: str,
        property: str = "",
        source: str = "brush",
        include_texture: bool = True,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """List material parameters on one brush or a RetainerBox effect material.

        source=brush (default) reads property, a path such as Brush. source=retainer_effect
        reads URetainerBox::GetEffectMaterial(); property is ignored. Each item has name,
        type, value, association, and index. type is scalar, vector, or texture; vector is
        {r, g, b, a} and texture is {path, class}. include_texture (default true) adds texture
        rows. skipped_reason=no_material or no_effect_material means there is nothing to read.
        offset/limit page the rows (limit 0 = all, max 2000); the result includes
        parameters_total, total, offset, limit, count, and truncated.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "source": source,
            "include_texture": include_texture,
            "offset": offset,
            "limit": limit,
        }
        if property:
            params["property"] = property
        return _unwrap(
            client.call(messages.WIDGET_LIST_MATERIAL_PARAMETERS, params)
        )

    @mcp.tool()
    @param_rules(index=IntRange(0), animations=Bool())
    def widget_copy(
        path: str,
        name: str,
        target: str = "",
        parent: str = "",
        slot: str = "",
        index: Optional[int] = None,
        new_name: str = "",
        animations: bool = False,
        animation_names: Optional[list[str]] = None,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Copy a widget subtree within the same Widget Blueprint or onto another one.

        target defaults to path, which duplicates the subtree in place: an empty parent inserts
        the copy after the source in the same panel. Copying to another asset requires parent.
        Bindings on the copied widgets are copied and renamed; binding_count and bindings_skipped
        report the result. Only the target asset is checked out. Animations are not copied by
        default; animations=true also copies animations whose every track binds inside the copied
        subtree (remapped to the new widgets) and reports animations_copied/animations_skipped;
        animation_names limits the copy to those animation names. Animation event nodes are copied
        with their animations.
        ParentRequired, SlotOccupied, NameConflict, and CircularReference report a rejected copy.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "target": target or path,
            "parent": parent,
            "slot": slot,
            "new_name": new_name,
            "animations": animations,
            "compile": compile,
            "save": save,
        }
        if index is not None:
            params["index"] = index
        if animation_names is not None:
            params["animation_names"] = animation_names
        return _unwrap(client.call(messages.WIDGET_COPY, params))

    @mcp.tool()
    @param_rules(fps=IntRange(1, 240))
    def widget_set_animation_rate(
        path: str,
        name: str,
        fps: int,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set one animation's display rate. fps is an integer from 1 to 240.

        Keys stay on their existing frames, so times read back in seconds change.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_SET_ANIMATION_RATE,
                {"path": path, "name": name, "fps": fps, "compile": compile, "save": save},
            )
        )

    @mcp.tool()
    @param_rules(copy_events=Bool())
    def widget_copy_animation(
        path: str,
        name: str,
        target: str = "",
        new_name: str = "",
        remap: Optional[dict[str, str]] = None,
        copy_events: bool = False,
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Copy one animation within the same Widget Blueprint or onto another one.

        target defaults to path, which duplicates the animation in place. An empty new_name gets
        a unique suffix on the target. copy_events=true also copies the source animation's
        Started/Finished event nodes (event_nodes and events_skipped report the result; duplicate
        nodes are skipped). remap is {"OldButton": "NewButton"}; each target name must exist, or
        the copy returns WidgetNotFound. Names omitted from remap stay unchanged. Only the target
        asset is checked out.
        """
        params: dict[str, Any] = {
            "path": path,
            "name": name,
            "target": target or path,
            "new_name": new_name,
            "copy_events": copy_events,
            "compile": compile,
            "save": save,
        }
        if remap is not None:
            params["remap"] = remap
        return _unwrap(client.call(messages.WIDGET_COPY_ANIMATION, params))

    @mcp.tool()
    def widget_get_navigation(path: str, name: str) -> dict[str, Any]:
        """Read one widget's navigation rules.

        up, down, left, right, next, and previous each have rule and target.
        rule is escape, explicit, wrap, stop, custom, or custom_boundary.
        A missing navigation object means every direction is escape.
        """
        return _unwrap(client.call(messages.WIDGET_GET_NAVIGATION, {"path": path, "name": name}))

    @mcp.tool()
    def widget_set_navigation(
        path: str,
        name: str,
        direction: str,
        rule: str,
        target: str = "",
        compile: bool = True,
        save: bool = True,
    ) -> dict[str, Any]:
        """Set one navigation direction on a widget in this tree.

        direction is up, down, left, right, next, or previous.
        explicit target is a widget name. custom and custom_boundary target is a function name.
        Those three rules require target.
        """
        return _unwrap(
            client.call(
                messages.WIDGET_SET_NAVIGATION,
                {
                    "path": path,
                    "name": name,
                    "direction": direction,
                    "rule": rule,
                    "target": target,
                    "compile": compile,
                    "save": save,
                },
            )
        )

    @mcp.tool()
    @param_rules(
        width=IntRange(1, 8192),
        height=IntRange(1, 8192),
        max_edge=IntRange(1, 4096),
        padding=NumberRange(0, 1024),
        out_path=NonEmptyString(),
        overwrite=Bool(),
        times=ListOf(NumberRange(0), min_items=1, max_items=24),
    )
    def widget_capture(
        path: str,
        width: Optional[int] = None,
        height: Optional[int] = None,
        max_edge: Optional[int] = None,
        size_mode: str = "",
        animation: str = "",
        time: Optional[float] = None,
        widget: str = "",
        padding: Optional[float] = None,
        safe_area: Optional[dict[str, float]] = None,
        out_path: str = "",
        overwrite: bool = False,
        times: Optional[list[float]] = None,
    ) -> dict[str, Any]:
        """Render a Widget Blueprint off screen and save a PNG.

        size_mode follows the designer unless fill_screen, custom, custom_on_screen, desired, or
        desired_on_screen is given; the override applies to this capture only and does not change
        the asset defaults. fill_screen uses width and height (1280x720 when omitted), custom and
        desired use the design or desired size, and the *_on_screen modes place that size on a
        width/height screen. width and height must be passed together; max_edge defaults to 2048
        (max 4096). Without animation the image is animation time 0. animation optionally applies
        one Widget Blueprint animation before rendering; time selects a position inside the
        animation range (defaults to its start) and returns animation, animation_time,
        animation_duration, and animation_applied. time without animation is InvalidRequest;
        an unknown name is AnimationNotFound. widget renders that widget alone at its Canvas slot
        size (or desired size for other slots) plus padding (0-1024, default 8), returning widget,
        widget_class, widget_path, tree_path, owner, padding, source_width, and source_height.
        widget accepts a name, an object path, or a tree_path such as Button/Label, including
        controls inside placed UserWidget instances. This is an isolated
        subtree render, not a crop of the full WBP. safe_area {left,top,right,bottom} ratios (0-1)
        temporarily overrides the Slate safe-zone metrics for this call and is restored afterwards;
        the result echoes safe_area in pixels.
        out_path writes the PNG to that absolute path instead of the temp directory; parent
        directories are created, an existing file returns AlreadyExists unless overwrite=true,
        and path/source_path report the final and temp files. times captures several animation
        frames in one call: 1-24 finite times >= 0 (duplicates collapse), requires animation, and
        is mutually exclusive with time; frames is [{time, path, width, height}], with out_path
        writing <stem>_<index><ext> per frame and per-frame failures listed in errors.
        A missing generated class is compiled first and may leave the package dirty.
        ImageTooLarge means the PNG does not fit one response. Returns asset, size_mode, width,
        height, and the PNG (or frames).
        """
        if time is not None and not animation:
            return _error(
                "InvalidRequest",
                "time requires animation",
                {"parameter": "time"},
            )
        if time is not None and (
            isinstance(time, bool)
            or not isinstance(time, (int, float))
            or not math.isfinite(float(time))
            or time < 0
        ):
            return _error(
                "InvalidRequest",
                "time must be a finite number >= 0",
                {"parameter": "time", "min": 0, "got": time},
            )
        if times is not None and not animation:
            return _error(
                "InvalidRequest",
                "times requires animation",
                {"parameter": "times"},
            )
        if times is not None and time is not None:
            return _error(
                "InvalidRequest",
                "time and times are mutually exclusive",
                {"parameter": "times"},
            )
        if times is not None:
            if not times or len(times) > 24:
                return _error(
                    "InvalidRequest",
                    "times must have from 1 to 24 entries",
                    {"parameter": "times", "min": 1, "max": 24, "got": len(times)},
                )
            for index, value in enumerate(times):
                if (
                    isinstance(value, bool)
                    or not isinstance(value, (int, float))
                    or not math.isfinite(float(value))
                    or value < 0
                ):
                    return _error(
                        "InvalidRequest",
                        f"times[{index}] must be a finite number >= 0",
                        {"parameter": "times", "index": index, "min": 0, "got": value},
                    )
        if padding is not None and (widget == "" or (
            isinstance(padding, bool)
            or not isinstance(padding, (int, float))
            or not math.isfinite(float(padding))
            or padding < 0
            or padding > 1024
        )):
            return _error(
                "InvalidRequest",
                "padding requires widget and must be from 0 to 1024",
                {"parameter": "padding", "min": 0, "max": 1024, "got": padding},
            )
        if out_path:
            if not os.path.isabs(out_path):
                return _error(
                    "InvalidRequest",
                    "out_path must be an absolute path",
                    {"parameter": "out_path", "got": out_path},
                )
            parent = os.path.dirname(out_path)
            if parent:
                try:
                    os.makedirs(parent, exist_ok=True)
                except OSError as exc:
                    return _error(
                        "WriteFailed",
                        str(exc),
                        {"parameter": "out_path", "path": out_path},
                    )
            if os.path.exists(out_path) and not overwrite:
                return _error(
                    "AlreadyExists",
                    f"{out_path} already exists",
                    {"parameter": "out_path", "path": out_path},
                )

        base_params: dict[str, Any] = {"path": path}
        if width is not None:
            base_params["width"] = width
        if height is not None:
            base_params["height"] = height
        if max_edge is not None:
            base_params["max_edge"] = max_edge
        if size_mode:
            base_params["size_mode"] = size_mode
        if animation:
            base_params["animation"] = animation
        if widget:
            base_params["widget"] = widget
        if padding is not None:
            base_params["padding"] = padding
        if safe_area is not None:
            base_params["safe_area"] = safe_area

        def capture_to(
            target_path: Optional[str], capture_time: Optional[float]
        ) -> dict[str, Any]:
            params = dict(base_params)
            if capture_time is not None:
                params["time"] = capture_time
            result = save_capture(
                client.call(messages.WIDGET_CAPTURE, params, timeout=120),
                file_stem(path, "widget"),
            )
            if "error" in result or not target_path:
                return result
            source = result.get("path")
            if not source or not os.path.exists(source):
                return _error(
                    "WriteFailed",
                    "The captured image was not written",
                    {"parameter": "out_path"},
                )
            try:
                if os.path.exists(target_path) and not overwrite:
                    return _error(
                        "AlreadyExists",
                        f"{target_path} already exists",
                        {"parameter": "out_path", "path": target_path},
                    )
                shutil.copyfile(source, target_path)
            except OSError as exc:
                return _error(
                    "WriteFailed",
                    str(exc),
                    {"parameter": "out_path", "path": target_path},
                )
            result = dict(result)
            result["source_path"] = source
            result["path"] = target_path
            return result

        if times is not None:
            frame_times = sorted({float(item) for item in times})
            frames: list[dict[str, Any]] = []
            errors: list[dict[str, Any]] = []
            stem, extension = os.path.splitext(out_path) if out_path else ("", "")
            for index, frame_time in enumerate(frame_times):
                frame_path = (
                    f"{stem}_{index}{extension or '.png'}" if out_path else None
                )
                frame = capture_to(frame_path, frame_time)
                if "error" in frame:
                    errors.append({"time": frame_time, "error": frame["error"]})
                    continue
                frames.append(
                    {
                        "time": frame_time,
                        "path": frame.get("path"),
                        "width": frame.get("width"),
                        "height": frame.get("height"),
                    }
                )
            if not frames and errors:
                return {"ok": False, "error": errors[0]["error"]}
            return {"frames": frames, "errors": errors, "count": len(frames)}

        return capture_to(out_path or None, time)

    @mcp.tool()
    @param_rules(
        max_changes=IntRange(1, 5000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
    )
    def widget_diff(
        path_a: str,
        path_b: str,
        include_properties: bool = True,
        include_slot_properties: bool = True,
        include_text_identity: bool = True,
        include_bindings: bool = False,
        include_animations: bool = False,
        max_changes: int = 500,
        offset: int = 0,
        limit: int = 100,
    ) -> dict[str, Any]:
        """Compare two Widget Blueprints and return structural and property changes.

        path_a and path_b are Widget Blueprint assets. Read-only. The export tree is compared by
        widget path; change kinds are added, removed, moved, class_changed, property_changed,
        slot_property_changed, text_changed, binding_changed, and animation_changed. Each change
        carries path, optional field, old, and new (long values are truncated). summary reports
        added/removed/moved/changed counts independent of paging.
        include_properties (default true), include_slot_properties (default true), and
        include_text_identity (default true) compare those export sidecars; include_bindings and
        include_animations default false. widget.export caps a tree at 500 widgets / 32 levels, so
        larger assets return InvalidRequest with details.reason=export_cap.
        max_changes (1-5000, default 500) caps the retained changes; offset/limit page them
        (limit 0 = all, max 500). total_exact is false when the cap or an export cap truncated the
        result. Unknown paths return AssetNotFound.
        """
        started = time.monotonic()
        if path_a == path_b:
            return _error(
                "InvalidRequest",
                "path_a and path_b must be different assets",
                {"parameter": "path_b", "path": path_a},
            )

        def load(path: str) -> dict[str, Any]:
            response = client.call(
                messages.WIDGET_EXPORT,
                {
                    "path": path,
                    "include_properties": bool(include_properties),
                    "include_slot_properties": bool(include_slot_properties),
                    "include_designer": False,
                    "include_bindings": bool(include_bindings),
                    "include_animations": bool(include_animations),
                    "include_text_identity": bool(include_text_identity),
                },
                timeout=120.0,
            )
            return _unwrap(response)

        export_a = load(path_a)
        if "error" in export_a:
            error = export_a.get("error") or {}
            if isinstance(error, dict):
                message = str(error.get("message") or "")
                details = dict(error.get("details") or {})
                if error.get("code") == "InvalidRequest" and ("500" in message or "32" in message):
                    details["reason"] = "export_cap"
                if details:
                    error = {**error, "details": details}
                    export_a = {**export_a, "error": error}
            return export_a
        export_b = load(path_b)
        if "error" in export_b:
            error = export_b.get("error") or {}
            if isinstance(error, dict):
                message = str(error.get("message") or "")
                details = dict(error.get("details") or {})
                if error.get("code") == "InvalidRequest" and ("500" in message or "32" in message):
                    details["reason"] = "export_cap"
                if details:
                    error = {**error, "details": details}
                    export_b = {**export_b, "error": error}
            return export_b

        def flatten(spec: dict[str, Any]) -> dict[str, dict[str, Any]]:
            nodes: dict[str, dict[str, Any]] = {}

            def walk(node: Any, parent: str) -> None:
                if not isinstance(node, dict):
                    return
                raw_name = str(node.get("name") or "")
                if not raw_name:
                    raw_class = str(node.get("class") or "widget")
                    raw_name = raw_class.rsplit("/", 1)[-1].rsplit(".", 1)[-1] or "widget"
                path = f"{parent}/{raw_name}" if parent else raw_name
                nodes[path] = node
                for child in node.get("children") or []:
                    walk(child, path)

            walk(spec.get("root"), "")
            return nodes

        def stable(value: Any) -> str:
            return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(",", ":"))

        def brief(value: Any) -> Any:
            if isinstance(value, (dict, list, tuple)):
                value = stable(value)
            if isinstance(value, str) and len(value) > 200:
                return value[:200] + "..."
            return value

        nodes_a = flatten(export_a)
        nodes_b = flatten(export_b)
        changes: list[dict[str, Any]] = []

        def add_change(
            kind: str,
            path: str,
            field: str = "",
            old: Any = None,
            new: Any = None,
        ) -> None:
            row: dict[str, Any] = {"kind": kind, "path": path}
            if field:
                row["field"] = field
            if old is not None:
                row["old"] = brief(old)
            if new is not None:
                row["new"] = brief(new)
            changes.append(row)

        removed_paths: list[str] = []
        added_paths: list[str] = []
        common_paths: list[str] = []
        for path in sorted(set(nodes_a) | set(nodes_b)):
            if path not in nodes_b:
                removed_paths.append(path)
            elif path not in nodes_a:
                added_paths.append(path)
            else:
                common_paths.append(path)

        moved_removed: set[str] = set()
        moved_added: set[str] = set()
        for removed in removed_paths:
            node_a = nodes_a[removed]
            name_a = removed.rsplit("/", 1)[-1]
            class_a = str(node_a.get("class") or "")
            matches = [
                added
                for added in added_paths
                if added not in moved_added
                and added.rsplit("/", 1)[-1] == name_a
                and str(nodes_b[added].get("class") or "") == class_a
            ]
            if len(matches) == 1:
                moved_removed.add(removed)
                moved_added.add(matches[0])
                add_change("moved", removed, "path", removed, matches[0])
        for path in removed_paths:
            if path not in moved_removed:
                add_change("removed", path)
        for path in added_paths:
            if path not in moved_added:
                add_change("added", path)

        for path in common_paths:
            node_a = nodes_a[path]
            node_b = nodes_b[path]
            class_a = str(node_a.get("class") or "")
            class_b = str(node_b.get("class") or "")
            if class_a != class_b:
                add_change("class_changed", path, "class", class_a, class_b)
            if include_properties:
                props_a = node_a.get("properties") or {}
                props_b = node_b.get("properties") or {}
                if isinstance(props_a, dict) and isinstance(props_b, dict):
                    for key in sorted(set(props_a) | set(props_b)):
                        if stable(props_a.get(key)) != stable(props_b.get(key)):
                            add_change(
                                "property_changed",
                                path,
                                key,
                                props_a.get(key),
                                props_b.get(key),
                            )
            if include_slot_properties:
                slot_a = node_a.get("slot_properties") or {}
                slot_b = node_b.get("slot_properties") or {}
                if isinstance(slot_a, dict) and isinstance(slot_b, dict):
                    for key in sorted(set(slot_a) | set(slot_b)):
                        if stable(slot_a.get(key)) != stable(slot_b.get(key)):
                            add_change(
                                "slot_property_changed",
                                path,
                                key,
                                slot_a.get(key),
                                slot_b.get(key),
                            )

        if include_text_identity:
            texts_a = export_a.get("texts") or []
            texts_b = export_b.get("texts") or []

            def text_map(rows: Any) -> dict[str, dict[str, Any]]:
                result: dict[str, dict[str, Any]] = {}
                if isinstance(rows, list):
                    for row in rows:
                        if not isinstance(row, dict):
                            continue
                        key = str(row.get("path") or row.get("widget") or "")
                        if key:
                            result[key] = row
                return result

            map_a = text_map(texts_a)
            map_b = text_map(texts_b)
            for key in sorted(set(map_a) | set(map_b)):
                row_a = map_a.get(key) or {}
                row_b = map_b.get(key) or {}
                fields = ("text", "namespace", "key", "string_table")
                for field in fields:
                    if stable(row_a.get(field)) != stable(row_b.get(field)):
                        add_change(
                            "text_changed",
                            key,
                            field,
                            row_a.get(field),
                            row_b.get(field),
                        )

        if include_bindings:
            bindings_a = export_a.get("bindings") or []
            bindings_b = export_b.get("bindings") or []
            if stable(bindings_a) != stable(bindings_b):
                add_change(
                    "binding_changed",
                    "",
                    "bindings",
                    {"count": len(bindings_a) if isinstance(bindings_a, list) else None},
                    {"count": len(bindings_b) if isinstance(bindings_b, list) else None},
                )
        if include_animations:
            animations_a = export_a.get("animations") or []
            animations_b = export_b.get("animations") or []
            if stable(animations_a) != stable(animations_b):
                add_change(
                    "animation_changed",
                    "",
                    "animations",
                    {"count": len(animations_a) if isinstance(animations_a, list) else None},
                    {"count": len(animations_b) if isinstance(animations_b, list) else None},
                )

        summary = {
            "added": sum(1 for row in changes if row["kind"] == "added"),
            "removed": sum(1 for row in changes if row["kind"] == "removed"),
            "moved": sum(1 for row in changes if row["kind"] == "moved"),
            "changed": sum(
                1
                for row in changes
                if row["kind"] in {
                    "class_changed",
                    "property_changed",
                    "slot_property_changed",
                    "text_changed",
                    "binding_changed",
                    "animation_changed",
                }
            ),
        }
        capped = len(changes) > max_changes
        retained = changes[: int(max_changes)]
        page_offset = max(0, int(offset))
        page_limit = 500 if int(limit) <= 0 else min(int(limit), 500)
        page = retained[page_offset : page_offset + page_limit]
        total = len(retained)
        return {
            "path_a": export_a.get("path"),
            "path_b": export_b.get("path"),
            "widget_count_a": len(nodes_a),
            "widget_count_b": len(nodes_b),
            "summary": summary,
            "changes": page,
            "total": total,
            "total_exact": not capped,
            "offset": page_offset,
            "limit": page_limit,
            "count": len(page),
            "truncated": (page_offset + len(page) < total) or capped,
            "max_changes": int(max_changes),
            "elapsed_ms": int((time.monotonic() - started) * 1000),
        }

    @mcp.tool()
    @param_rules(
        max_assets=IntRange(1, 200),
        max_seconds=NumberRange(0.1, 600),
        max_matches=IntRange(1, 2000),
        offset=IntRange(0),
        limit=IntRange(0, 500),
    )
    def widget_audit_texts(
        path: str = "/Game",
        name_query: str = "",
        checks: Optional[list[str]] = None,
        max_assets: int = 50,
        max_seconds: float = 30.0,
        max_matches: int = 500,
        offset: int = 0,
        limit: int = 100,
        include_inherited: bool = False,
        include_editable: bool = False,
    ) -> dict[str, Any]:
        """Audit text identity and localization across Widget Blueprints.

        path selects a /Game folder or one Widget Blueprint; name_query filters asset names.
        Read-only. Up to max_assets (1-200) assets are scanned within max_seconds. checks
        defaults to every check: empty, duplicate_key, key_text_conflict, missing_table,
        missing_key, not_localized, invalid_identity.
        empty flags empty or whitespace text; not_localized flags a non-localized non-numeric
        literal; invalid_identity flags a string table without a key; missing_table checks the
        LOCTABLE table asset; missing_key checks StringTable entries (deduplicated, at most 200
        lookups); duplicate_key and key_text_conflict compare namespace/key groups across assets.
        Each finding has asset, widget, path, check, severity, message, namespace, key,
        string_table, text, and related_asset when applicable. The result includes
        assets_scanned, assets_matched, errors, summary.by_check, identity_checks,
        identity_checks_truncated, findings, total, total_exact, offset, limit, count,
        stopped_reason, elapsed_ms, and truncated. max_matches caps retained findings.
        """
        allowed_checks = {
            "empty",
            "duplicate_key",
            "key_text_conflict",
            "missing_table",
            "missing_key",
            "not_localized",
            "invalid_identity",
        }
        selected_checks = list(checks) if checks is not None else sorted(allowed_checks)
        unknown_checks = [item for item in selected_checks if item not in allowed_checks]
        if unknown_checks:
            return _error(
                "InvalidRequest",
                "checks contains unknown values",
                {"parameter": "checks", "unknown": unknown_checks, "allowed": sorted(allowed_checks)},
            )
        started = time.monotonic()
        deadline = started + float(max_seconds)
        single_exists = _unwrap(
            client.call(messages.ASSET_EXISTS, {"path": path}, timeout=30.0)
        )
        if single_exists.get("exists"):
            assets = [{"object_path": single_exists.get("object_path") or path}]
            search = {"truncated": False}
        else:
            search_params: dict[str, Any] = {
                "path": path,
                "class": "WidgetBlueprint",
                "limit": int(max_assets),
                "fields": ["object_path"],
            }
            if name_query:
                search_params["query"] = name_query
            search = _unwrap(client.call(messages.ASSET_SEARCH, search_params, timeout=60.0))
            if "error" in search:
                return search
            assets, search_error = _asset_search_rows(search)
            if search_error is not None:
                return search_error

        rows: list[dict[str, Any]] = []
        errors: list[dict[str, Any]] = []
        assets_scanned = 0
        assets_matched = 0
        per_asset_truncated = 0
        stopped = ""
        for asset in assets:
            if time.monotonic() > deadline:
                stopped = "time"
                break
            asset_path = asset.get("object_path") or ""
            if not asset_path:
                continue
            response = client.call(
                messages.WIDGET_LIST_TEXTS,
                {
                    "path": asset_path,
                    "offset": 0,
                    "limit": 200,
                    "include_inherited": include_inherited,
                    "include_editable": include_editable,
                    "include_hints": True,
                    "include_nested": False,
                },
                timeout=60.0,
            )
            assets_scanned += 1
            if not response.get("ok"):
                errors.append({"asset": asset_path, "error": response.get("error")})
                continue
            result = response.get("result")
            if not isinstance(result, dict):
                continue
            if result.get("truncated"):
                per_asset_truncated += 1
            asset_rows = result.get("texts") or []
            if asset_rows:
                assets_matched += 1
            for row in asset_rows:
                if isinstance(row, dict):
                    rows.append({"asset": asset_path, **row})

        findings: list[dict[str, Any]] = []

        def add_finding(
            row: dict[str, Any],
            check: str,
            severity: str,
            message: str,
            related_asset: str = "",
        ) -> None:
            if len(findings) >= int(max_matches):
                return
            finding: dict[str, Any] = {
                "asset": row.get("asset"),
                "widget": row.get("widget"),
                "path": row.get("path"),
                "check": check,
                "severity": severity,
                "message": message,
                "namespace": row.get("namespace"),
                "key": row.get("key"),
                "string_table": row.get("string_table"),
                "text": row.get("text"),
            }
            if related_asset:
                finding["related_asset"] = related_asset
            findings.append(finding)

        numeric_text = re.compile(r"^[\s\d.,:%+\-/]*$")
        placeholder_text = re.compile(r"^(\{[^}]*\}|%[sdif]|\$\{[^}]*\})+$")
        table_exists_cache: dict[str, bool] = {}
        entry_cache: dict[tuple[str, str], bool] = {}
        identity_checks = 0
        identity_truncated = False
        groups: dict[tuple[str, str], list[dict[str, Any]]] = {}
        for row in rows:
            text_value = str(row.get("text") or "")
            namespace = str(row.get("namespace") or "")
            key = str(row.get("key") or "")
            string_table = str(row.get("string_table") or "")
            is_localized = bool(row.get("is_localized"))
            is_culture_invariant = bool(row.get("is_culture_invariant"))
            if "empty" in selected_checks and not text_value.strip():
                add_finding(row, "empty", "warning", "text is empty")
            if (
                "not_localized" in selected_checks
                and text_value.strip()
                and not is_localized
                and not is_culture_invariant
                and not numeric_text.match(text_value)
                and not placeholder_text.match(text_value.strip())
            ):
                add_finding(
                    row,
                    "not_localized",
                    "info",
                    "text is not localized",
                )
            if "invalid_identity" in selected_checks and string_table and not key:
                add_finding(
                    row,
                    "invalid_identity",
                    "warning",
                    "string table has no key",
                )
            if "missing_table" in selected_checks and string_table:
                if string_table not in table_exists_cache:
                    exists = _unwrap(
                        client.call(messages.ASSET_EXISTS, {"path": string_table}, timeout=30.0)
                    )
                    table_exists_cache[string_table] = bool(exists.get("exists"))
                if not table_exists_cache[string_table]:
                    add_finding(
                        row,
                        "missing_table",
                        "error",
                        "string table asset was not found",
                    )
            if "missing_key" in selected_checks and string_table and key:
                if table_exists_cache.get(string_table, True):
                    cache_key = (string_table, key)
                    if cache_key not in entry_cache:
                        if identity_checks >= 200:
                            identity_truncated = True
                        else:
                            identity_checks += 1
                            entry = client.call(
                                messages.STRINGTABLE_GET_ENTRY,
                                {"path": string_table, "key": key},
                                timeout=30.0,
                            )
                            entry_cache[cache_key] = bool(entry.get("ok"))
                    if not entry_cache.get(cache_key, True):
                        add_finding(
                            row,
                            "missing_key",
                            "error",
                            "string table key was not found",
                        )
            if key and is_localized:
                groups.setdefault((namespace, key), []).append(row)

        for (namespace, key), group in groups.items():
            if len(group) < 2:
                continue
            texts = {str(item.get("text") or "") for item in group}
            assets_in_group = {str(item.get("asset") or "") for item in group}
            if len(texts) > 1 and "key_text_conflict" in selected_checks:
                first = group[0]
                add_finding(
                    first,
                    "key_text_conflict",
                    "error",
                    f"key {namespace}:{key} has different texts",
                    related_asset=", ".join(sorted(assets_in_group - {str(first.get('asset') or "")})),
                )
            elif len(texts) == 1 and len(assets_in_group) > 1 and "duplicate_key" in selected_checks:
                add_finding(
                    group[0],
                    "duplicate_key",
                    "warning",
                    f"key {namespace}:{key} is shared by multiple assets",
                    related_asset=", ".join(sorted(assets_in_group - {str(group[0].get('asset') or "")})),
                )

        if len(findings) >= int(max_matches):
            stopped = stopped or "matches"
        findings.sort(
            key=lambda row: (
                str(row.get("asset", "")),
                str(row.get("widget", "")),
                str(row.get("check", "")),
                str(row.get("key", "")),
            )
        )
        summary: dict[str, int] = {}
        for finding in findings:
            check = str(finding.get("check") or "")
            summary[check] = summary.get(check, 0) + 1
        payload: dict[str, Any] = {
            "ok": True,
            "path": path,
            "assets_scanned": assets_scanned,
            "assets_matched": assets_matched,
            "errors": errors,
            "summary": {"by_check": summary},
            "identity_checks": identity_checks,
            "identity_checks_truncated": identity_truncated,
        }
        payload.update(
            _page_matches(
                findings,
                offset,
                limit,
                started=started,
                stopped_reason=stopped or ("assets" if search.get("truncated") else ""),
                per_asset_truncated=per_asset_truncated,
                scan_truncated=bool(search.get("truncated")) or identity_truncated,
                field="findings",
            )
        )
        return payload

        
