"""Generate and verify the UnrealMCP tool index.

The tool list is parsed statically from ``src/unrealmcp/tools/*.py`` so this script does not
import the MCP runtime and works offline.

Usage:
    python tool_index.py --write   # regenerate TOOL_INDEX.md
    python tool_index.py --check   # exit 1 when the index is stale or README names a retired tool
"""

from __future__ import annotations

import argparse
import ast
import re
import sys
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent
TOOLS_DIR = ROOT / "src" / "unrealmcp" / "tools"
INDEX_PATH = ROOT / "TOOL_INDEX.md"
README_PATH = ROOT.parent / "README.md"

# Names that appeared in older docs and must not be referenced any more.
RETIRED_TOOL_NAMES = {
    "level_list_components": "level_get_actor include_components",
    "widget_duplicate": "widget_copy with target omitted",
    "widget_duplicate_animation": "widget_copy_animation with target omitted",
    "python_exec": "console_python_exec",
    "unrealmcp_stats": "stats_summary",
    "mpc_get_info": "mpc_list_parameters",
    "asset_list": "asset_search include_folders",
    "asset_get_references": "asset_get_reference_report",
    "blueprint_list_nodes": "blueprint_find_nodes",
    "level_list_actors": "level_search_actors",
    "material_list_parameters": "material_search_parameters",
    "niagara_list_parameters": "niagara_search_parameters",
    "datatable_list_rows": "datatable_find_rows",
    "stringtable_list_entries": "stringtable_find_entries",
    "blueprint_list_nodes_many": "blueprint_find_nodes_many",
    "anim_mesh_get_info": "skeletalmesh_get_info",
    "anim_mesh_get_info_many": "skeletalmesh_get_info_many",
    "anim_mesh_list_sockets": "skeletalmesh_list_sockets",
    "pie_get_actor": "level_get_actor world=pie",
    "pie_get_property": "level_get_property world=pie",
    "pie_set_property": "level_set_properties world=pie",
    "pie_set_transform": "level_set_transform world=pie",
    "pie_get_selection": "level_get_selection world=pie",
    "pie_get_transform_report": "level_get_transform_report world=pie",
    "pie_list_components": "level_get_actor world=pie include_components",
    "pie_list_functions": "level_list_functions world=pie",
    "pie_call_function": "level_call_function world=pie",
    "pie_call_function_many": "level_call_function_many world=pie",
    "pie_search_actors_by_property": "level_search_actors_by_property world=pie",
    "pie_capture": "level_capture world=pie",
    "pie_console": "console_exec target=pie",
    "pie_list_actors": "level_search_actors world=pie",
    "asset_get_tags": "asset_get_info include_tags=true",
    "widget_compile": "blueprint_compile save=false strict=true",
    "widget_delete": "asset_delete",
    "material_list_function_inputs": "material_get_function_info",
    "dataasset_get": "asset_get_properties",
    "dataasset_get_many": "asset_get_properties",
    "dataasset_get_property": "asset_get_properties",
    "dataasset_set_properties": "asset_set_properties",
    "dataasset_set_properties_many": "asset_set_properties",
    "dataasset_create": "asset_create",
    "dataasset_delete": "asset_delete",
    "texture2d_get_info": "texture_get_info",
    "texture2d_get_info_many": "texture_get_info_many",
    "texture2d_set_settings": "asset_set_properties",
    "texture2d_set_settings_many": "asset_set_properties",
    "texture2d_import": "texture_import",
    "texture2d_import_many": "texture_import_many",
    "texture2d_reimport": "texture_reimport",
    "texture2darray_get_info": "texture_get_info",
    "texture2darray_set_settings": "asset_set_properties",
    "texture2darray_set_sources": "texture_set_sources",
    "texture2darray_import": "texture_import",
    "texture2darray_reimport": "texture_reimport",
    "texturecube_get_info": "texture_get_info",
    "texturecube_set_settings": "asset_set_properties",
    "texturecube_import": "texture_import",
    "texturecube_reimport": "texture_reimport",
    "texturelightprofile_get_info": "texture_get_info",
    "texturelightprofile_set_settings": "asset_set_properties",
    "texturelightprofile_import": "texture_import",
    "texturelightprofile_reimport": "texture_reimport",
    "volumetexture_create": "texture_create",
    "volumetexture_get_info": "texture_get_info",
    "volumetexture_set_settings": "asset_set_properties",
    "volumetexture_set_source": "texture_set_source",
    "rendertarget2d_create": "texture_create",
    "rendertarget2d_get_info": "texture_get_info",
    "rendertarget2d_set_settings": "asset_set_properties",
    "rendertargetcube_create": "texture_create",
    "rendertargetcube_get_info": "texture_get_info",
    "rendertargetcube_set_settings": "asset_set_properties",
    "blueprint_delete": "asset_delete",
    "datatable_delete": "asset_delete",
    "stringtable_delete": "asset_delete",
    "enum_delete": "asset_delete",
    "struct_delete": "asset_delete",
    "animblueprint_compile": "blueprint_compile",
    "widget_list_variables": "blueprint_list_variables",
    "widget_add_variable": "blueprint_add_variable",
    "blueprint_list_input_actions": "input_list_actions",
    "blueprint_list_input_axes": "input_list_axes",
    "anim_skeleton_add_curve": "anim_skeleton_add_curves",
    "anim_sequence_add_notify": "anim_sequence_add_notifies",
    "staticmesh_set_material": "staticmesh_set_materials",
    "skeletalmesh_set_material": "skeletalmesh_set_materials",
    "niagara_set_module_input": "niagara_set_module_inputs",
    "mpc_set_parameter": "mpc_set_parameters_many",
    "datatable_set_row": "datatable_set_rows",
    "datatable_update_row": "datatable_update_rows",
    "datatable_remove_row": "datatable_remove_rows",
    "stringtable_set_entry": "stringtable_set_entries",
    "stringtable_remove_entry": "stringtable_remove_entries",
    "curvetable_set_row": "curvetable_set_rows",
    "curvetable_remove_row": "curvetable_remove_rows",
    "input_add_action": "input_add_actions_many",
    "input_remove_action": "input_remove_actions_many",
    "material_set_scalar": "material_set_parameters",
    "material_set_vector": "material_set_parameters",
    "material_set_texture": "material_set_parameters",
    "material_set_static_switch": "material_set_parameters",
    "material_set_static_component_mask": "material_set_parameters",
    "material_set_font": "material_set_parameters",
    "material_set_runtime_virtual_texture": "material_set_parameters",
    "sequencer_get_fade_keys": "sequencer_get_float_keys",
    "sequencer_get_slomo_keys": "sequencer_get_float_keys",
    "sequencer_set_fade_keys": "sequencer_set_float_keys",
    "sequencer_set_slomo_keys": "sequencer_set_float_keys",
    "sequencer_get_visibility_keys": "sequencer_get_bool_keys",
    "sequencer_get_spawn_keys": "sequencer_get_bool_keys",
    "sequencer_set_visibility_keys": "sequencer_set_bool_keys",
    "sequencer_set_spawn_keys": "sequencer_set_bool_keys",
    "level_select_folder": "level_select folder=",
    "level_select_tag": "level_select tag=",
    "asset_rename": "asset_move new_name=",
    "asset_rename_folder": "asset_move_folder new_name=",
    "anim_sequence_offset_bone_rotation": "anim_sequence_offset_bone",
    "anim_sequence_offset_bone_translation": "anim_sequence_offset_bone",
    "pie_trace": "level_trace world=pie",
    "pie_list_bones": "level_get_transform_report world=pie",
    "pie_get_anim_info": "level_get_transform_report include_anim=true world=pie",
    "pie_get_bone_transform": "level_get_transform_report bones= world=pie",
    "pie_focus_actor": "level_focus_actors world=pie",
}

BACKTICK_RE = re.compile(r"`([A-Za-z_][A-Za-z0-9_]*)(?:\([^`]*)?`")

NAMESPACE_PURPOSE = {
    "anim": "AnimSequence, Montage, Composite, BlendSpace, Skeleton",
    "animblueprint": "Animation Blueprint graph, state machines, variables",
    "asset": "Asset search, info, references, collections, import/save, move/rename/delete",
    "audio": "SoundWave import and audio asset info",
    "behaviortree": "Behavior Tree assets, graph nodes, and blackboard bindings",
    "blackboard": "Blackboard Data keys, parent chain, and key types",
    "particle": "Cascade particle systems: emitters, modules, and LODs",
    "blueprint": "Blueprint graphs, nodes, variables, functions, components",
    "console": "Editor console commands",
    "curve": "Curve assets and keys",
    "curvetable": "CurveTable rows and channels",
    "dataasset": "DataAsset schema and values",
    "datatable": "DataTable rows, CSV/JSON import and export",
    "editor": "Editor status, readiness, quit",
    "fbx": "FBX static/skeletal mesh and animation import",
    "gas": "Gameplay Ability System components, abilities, effects, attributes, tags",
    "input": "Action and axis mappings",
    "level": "Open world actors (spatial search), components, levels, streaming, selection",
    "logs": "Saved log files and text search",
    "material": "Material and instance parameters, expressions, settings",
    "messagelog": "Editor Message Log",
    "mpc": "Material Parameter Collections",
    "niagara": "Niagara systems, emitters, modules, renderers, data interfaces",
    "perf": "Frame timing, hitches, CSV/stat captures, memory snapshot",
    "physicsasset": "Physics Asset bodies, shapes, and constraints",
    "pie": "Play-In-Editor runtime actors, camera, world state, UMG, input gestures, and capture",
    "project": "Project-wide text reference scan",
    "poseasset": "Pose Asset poses and tracks",
    "sequencer": "Level Sequences, tracks, sections, keys",
    "skeletalmesh": "Skeletal Mesh info, materials, sockets, LODs",
    "sourcecontrol": "Perforce status, checkout, sync, history",
    "staticmesh": "Static Mesh info, materials, sockets, LODs",
    "stats": "UnrealMCP execution statistics",
    "stringtable": "String Table entries",
    "struct": "User Defined Struct fields",
    "texture": "Texture, render target, and volume texture info, import, and source rebuild",
    "enum": "User Defined Enum values",
    "vectorfield": "Vector Field assets",
    "widget": "Widget Blueprint tree, styles, bindings, animations, capture",
}


@dataclass(frozen=True)
class ToolEntry:
    namespace: str
    name: str
    summary: str


# The userenum module registers under the UNREALMCP_TOOLSET token "enum" (server.py _REGISTRARS).
MODULE_NAMESPACES = {"userenum": "enum"}


def _is_tool_decorator(node: ast.expr) -> bool:
    if isinstance(node, ast.Call):
        node = node.func
    return (
        isinstance(node, ast.Attribute)
        and node.attr == "tool"
        and isinstance(node.value, ast.Name)
        and node.value.id == "mcp"
    )


def namespace_for(path: Path) -> str:
    """Map a tools module to its UNREALMCP_TOOLSET namespace.

    A package registers every submodule under the package name; flat modules keep their
    own stem, with MODULE_NAMESPACES overriding the historical userenum name.
    """
    relative = path.relative_to(TOOLS_DIR)
    if len(relative.parts) > 1:
        return relative.parts[0]
    return MODULE_NAMESPACES.get(path.stem, path.stem)


def parse_tools(path: Path) -> list[ToolEntry]:
    module = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
    entries: list[ToolEntry] = []
    for node in ast.walk(module):
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        if not any(_is_tool_decorator(decorator) for decorator in node.decorator_list):
            continue
        docstring = ast.get_docstring(node) or ""
        summary = docstring.strip().splitlines()[0].strip() if docstring.strip() else ""
        entries.append(ToolEntry(namespace_for(path), node.name, summary))
    return entries


def collect_tools() -> list[ToolEntry]:
    entries: list[ToolEntry] = []
    for path in sorted(TOOLS_DIR.rglob("*.py")):
        if path.name == "__init__.py":
            continue
        entries.extend(parse_tools(path))
    return sorted(entries, key=lambda entry: (entry.namespace, entry.name))


def render(entries: list[ToolEntry]) -> str:
    lines = [
        "# UnrealMCP Tool Index",
        "",
        "<!-- BEGIN GENERATED: tool-index -->",
        (
            f"Generated from `src/unrealmcp/tools/` recursively by `tool_index.py --write`. "
            f"{len(entries)} tools. Do not edit by hand."
        ),
        "",
    ]
    namespaces = sorted({entry.namespace for entry in entries})
    lines.extend(
        [
            "## Namespaces",
            "",
            "`UNREALMCP_TOOLSET` filters by these names. Start with `asset` for discovery, "
            "`level` for the open world, and the type-specific namespace for deeper reads. "
            "Prefix a token with `@` to expand a preset (`@core`, `@level`, `@ui`, `@anim`, "
            "`@content`, `@perf`); the preset lists and tool counts are in `README.md`.",
            "",
            "| Namespace | Tools | Purpose |",
            "| --- | --- | --- |",
        ]
    )
    for namespace in namespaces:
        count = sum(1 for entry in entries if entry.namespace == namespace)
        purpose = NAMESPACE_PURPOSE.get(namespace, "").replace("|", "\\|")
        lines.append(f"| `{namespace}` | {count} | {purpose} |")
    lines.append("")
    for namespace in namespaces:
        lines.extend([f"## {namespace}", "", "| Tool | Summary |", "| --- | --- |"])
        for entry in entries:
            if entry.namespace != namespace:
                continue
            summary = entry.summary.replace("|", "\\|")
            lines.append(f"| `{entry.name}` | {summary} |")
        lines.append("")
    lines.append("<!-- END GENERATED: tool-index -->")
    lines.append("")
    return "\n".join(lines)


def check(entries: list[ToolEntry]) -> int:
    failures: list[str] = []
    if not INDEX_PATH.is_file():
        failures.append(f"{INDEX_PATH.name} is missing; run tool_index.py --write")
    else:
        current = INDEX_PATH.read_text(encoding="utf-8")
        if current != render(entries):
            failures.append(f"{INDEX_PATH.name} is stale; run tool_index.py --write")

    readme = README_PATH.read_text(encoding="utf-8") if README_PATH.is_file() else ""
    referenced = set(BACKTICK_RE.findall(readme))
    for retired, replacement in RETIRED_TOOL_NAMES.items():
        if retired in referenced:
            failures.append(f"README references retired tool `{retired}`; use `{replacement}`")

    registered = {entry.name for entry in entries}
    undocumented = sorted(registered - referenced)
    if undocumented:
        print(
            "warning: "
            f"{len(undocumented)} registered tools have no README mention; "
            f"see {INDEX_PATH.name}. Examples: {', '.join(undocumented[:5])}",
            file=sys.stderr,
        )

    for failure in failures:
        print(f"error: {failure}", file=sys.stderr)
    if not failures:
        print(f"ok: {len(entries)} tools, {INDEX_PATH.name} is current")
    return 1 if failures else 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true", help="regenerate TOOL_INDEX.md")
    group.add_argument("--check", action="store_true", help="verify TOOL_INDEX.md and README")
    args = parser.parse_args()

    entries = collect_tools()
    if args.write:
        INDEX_PATH.write_text(render(entries), encoding="utf-8", newline="\n")
        print(f"wrote {INDEX_PATH} ({len(entries)} tools)")
        return 0
    return check(entries)


if __name__ == "__main__":
    raise SystemExit(main())
