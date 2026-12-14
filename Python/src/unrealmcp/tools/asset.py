from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import batch_precheck as _batch_precheck, call_many as _call_many, call_many_write as _call_many_write, error_response as _error, unwrap as _unwrap, validate_item_keys as _validate_item_keys, write_batch_result as _write_batch_result, WRITE_TIMEOUT as _WRITE_TIMEOUT

ASSET_COMPACT_FIELDS = ["object_path", "asset_name", "class"]
REFERENCE_COMPACT_FIELDS = ["package_name", "object_path", "class", "depth"]
REFERENCE_REPORT_COMPACT_FIELDS = ["object_path", "package_name", "class", "classification", "blocking"]
DELETE_PLAN_COMPACT_FIELDS = ["package_name", "class", "classification"]
FOLDER_REFERENCE_COMPACT_FIELDS = ["package_name", "count", "hard"]
PROPERTY_SEARCH_COMPACT_FIELDS = ["object_path", "class", "property", "value"]

_READER_BY_CLASS = {
    "WidgetBlueprint": "widget_get_info",
    "Blueprint": "blueprint_get_info",
    "AnimBlueprint": "animblueprint_get_info",
    "Material": "material_get_info",
    "MaterialInstanceConstant": "material_get_info",
    "MaterialFunction": "material_get_function_info",
    "MaterialParameterCollection": "mpc_list_parameters",
    "NiagaraSystem": "niagara_get_info",
    "NiagaraEmitter": "niagara_get_info",
    "NiagaraScript": "niagara_script_get_info",
    "SkeletalMesh": "skeletalmesh_get_info",
    "StaticMesh": "staticmesh_get_info",
    "Skeleton": "anim_skeleton_get_info",
    "AnimSequence": "anim_sequence_get_info",
    "AnimMontage": "anim_montage_get_info",
    "AnimComposite": "anim_composite_get_info",
    "BlendSpace": "anim_blendspace_get_info",
    "BlendSpace1D": "anim_blendspace_get_info",
    "LevelSequence": "sequencer_get_info",
    "DataTable": "datatable_find_rows",
    "CurveTable": "curvetable_list_rows",
    "StringTable": "stringtable_find_entries",
    "DataAsset": "dataasset_get_info",
    "PhysicsAsset": "physicsasset_get_info",
    "PoseAsset": "poseasset_get_info",
    "Texture2D": "texture_get_info",
    "Texture2DArray": "texture_get_info",
    "TextureCube": "texture_get_info",
    "VolumeTexture": "texture_get_info",
    "TextureLightProfile": "texture_get_info",
    "TextureRenderTarget2D": "texture_get_info",
    "TextureRenderTargetCube": "texture_get_info",
    "VectorFieldStatic": "vectorfield_get_info",
    "VectorFieldAnimated": "vectorfield_get_info",
    "CurveFloat": "curve_get_info",
    "CurveVector": "curve_get_info",
    "CurveLinearColor": "curve_get_info",
    "ParticleSystem": "particle_get_info",
    "SoundWave": "audio_get_info",
    "SoundCue": "audio_get_info",
    "SoundClass": "audio_get_info",
    "SoundAttenuation": "audio_get_info",
    "SoundSubmix": "audio_get_info",
    "SoundSubmixEffectChain": "audio_get_info",
    "SoundConcurrency": "audio_get_info",
    "SoundMix": "audio_get_info",
    "ReverbEffect": "audio_get_info",
    "DialogueWave": "audio_get_info",
    "DialogueVoice": "audio_get_info",
}


def _reader_for_class(class_name: str) -> str:
    if not class_name:
        return ""
    leaf = class_name.rsplit("/", 1)[-1].rsplit(".", 1)[-1]
    return _READER_BY_CLASS.get(class_name, "") or _READER_BY_CLASS.get(leaf, "")


def _add_reader(result: dict[str, Any]) -> dict[str, Any]:
    reader = _reader_for_class(str(result.get("class", "")))
    if not reader:
        reader = _reader_for_class(str(result.get("super_class", "")))
    result["reader"] = reader
    result["reader_kind"] = "dedicated" if reader else "generic"
    if not reader:
        result["reader_hint"] = "asset_get_properties"
    return result


def _row_fields(fields: list[str] | None, compact: list[str]) -> list[str]:
    return list(compact) if fields is None else list(fields)


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def asset_search(
        path: str = "/Game",
        class_name: str = "",
        name: str = "",
        query: str = "",
        recursive: bool = True,
        include_folders: bool = False,
        redirector: bool | None = None,
        offset: int = 0,
        limit: int = 50,
        folder_offset: int = 0,
        folder_limit: int = 0,
        tags: dict[str, str] | None = None,
        fields: list[str] | None = None,
        max_seconds: float = 10.0,
        timeout: float = 60.0,
    ) -> dict[str, Any]:
        """Search uasset records in the Asset Registry.

        path: content prefix such as /Game or /Game/Characters. class_name filters the class. name matches the
        asset name; query matches the asset name or package path; both accept * and ? wildcards. tags requires
        every tag to match exactly. redirector true keeps only ObjectRedirector records; false excludes them;
        omit it to keep both. fields defaults to object_path, asset_name, class; pass ["*"] to add
        package_name, package_path, and filesystem_path (one disk lookup per row).
        offset/limit: page the rows; limit defaults to 50, max 500, and 0 clamps to 1.
        max_seconds (default 10, 0.1-30) bounds the name and query filter pass after the registry
        query; editor_cancel_request also stops it. Rows are sorted by object_path before paging.
        The result includes total, offset, limit, count, truncated, scanned_assets, scan_truncated,
        total_exact, stopped_reason (time, cancelled, or empty), and elapsed_ms. When the filter pass
        stops early, total is a lower bound and total_exact is false.
        include_folders lists the direct subfolders plus the assets in one folder (the old asset_list
        behavior) and ignores recursive; it accepts only path, offset, limit, folder_offset,
        folder_limit, and fields. folder_offset/folder_limit page the subfolder list (folder_limit 0
        returns every subfolder) and the payload reports folders_total, folders_offset,
        folders_limit, folder_count, and folders_truncated.
        timeout: seconds to wait (default 60).
        """
        if include_folders:
            if class_name or name or query or tags is not None or redirector is not None:
                return _error(
                    "InvalidRequest",
                    "include_folders accepts only path, offset, limit, and fields",
                )
            return _unwrap(
                client.call(
                    messages.ASSET_LIST,
                    {
                        "path": path,
                        "offset": offset,
                        "limit": limit,
                        "folder_offset": folder_offset,
                        "folder_limit": folder_limit,
                        "fields": _row_fields(fields, ASSET_COMPACT_FIELDS),
                    },
                    timeout=timeout,
                )
            )
        params: dict[str, Any] = {
            "path": path,
            "class": class_name,
            "name": name,
            "query": query,
            "recursive": recursive,
            "offset": offset,
            "limit": limit,
            "fields": _row_fields(fields, ASSET_COMPACT_FIELDS),
            "max_seconds": max_seconds,
        }
        if redirector is not None:
            params["redirector"] = redirector
        if tags is not None:
            params["tags"] = tags
        return _unwrap(client.call(messages.ASSET_SEARCH, params, timeout=timeout))

    @mcp.tool()
    def asset_search_by_property(
        class_name: str,
        property: str = "",
        value: Any = None,
        properties: Optional[dict[str, Any]] = None,
        match: str = "eq",
        fields: Optional[list[str]] = None,
        path: str = "/Game",
        query: str = "",
        max_assets: int = 100,
        offset: int = 0,
        limit: int = 20,
        case_sensitive: bool = False,
        max_seconds: float = 30.0,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Find assets whose editable property matches a value.

        class_name is the Asset Registry class. Pass property plus value, or properties as a
        {name: value} object for an AND match. match is eq (default), contains, or regex;
        contains and regex require string values. String values also match soft object paths
        with or without the trailing .Object suffix. path limits the scan and query filters
        the object path. Up to max_assets (1-500) assets are loaded and each is serialized
        through the same editable-property reader as the level tools. max_seconds (default 30)
        bounds the wall time; stopped_reason is limit, time, assets, or empty.
        Each match has object_path, class, property, and value; values (all matched properties)
        is omitted by default because it repeats every match. fields projects row keys and
        defaults to the compact set; pass ["*"] to include values.
        The result includes total, offset, limit, count, truncated, scanned_assets, max_assets,
        scan_truncated, total_exact, load_failures, and elapsed_ms. Missing properties are skipped. This
        loads assets; keep max_assets bounded.
        """
        if match not in ("eq", "contains", "regex"):
            return _error("InvalidRequest", "match must be eq, contains, or regex")
        if properties:
            if property:
                return _error("InvalidRequest", "pass either property/value or properties, not both")
        else:
            if not property:
                return _error("InvalidRequest", "property or properties is required")
            if value is None:
                return _error("InvalidRequest", "value must be a string, number, or bool")
        params: dict[str, Any] = {
            "class": class_name,
            "match": match,
            "path": path,
            "max_assets": max_assets,
            "offset": offset,
            "limit": limit,
            "case_sensitive": case_sensitive,
            "max_seconds": max_seconds,
        }
        params["fields"] = PROPERTY_SEARCH_COMPACT_FIELDS if fields is None else fields
        if properties:
            params["properties"] = properties
        else:
            params["property"] = property
            params["value"] = value
        if query:
            params["query"] = query
        return _unwrap(client.call(messages.ASSET_SEARCH_BY_PROPERTY, params, timeout=timeout))

    @mcp.tool()
    def asset_get_info(path: str, include_tags: bool = False) -> dict[str, Any]:
        """Get type, package path, filesystem path, native class, and redirector state for a uasset.

        path: /Game/Folder/Asset or /Game/Folder/Asset.Asset. An exact object path such as
        Package.Object is resolved first; a class path ending in _C falls back to its asset when the
        registry has no exact object.
        include_tags: default false; pass true to add the Asset Registry tags object plus
        tags_count and tags_truncated (at most 256 tags).
        reader names the type-specific get_info tool for this class, or is empty when unmapped;
        reader_kind is dedicated or generic, and an unmapped class gets
        reader_hint="asset_get_properties".
        """
        result = _unwrap(
            client.call(messages.ASSET_GET_INFO, {"path": path, "include_tags": include_tags})
        )
        return _add_reader(result) if "error" not in result else result

    @mcp.tool()
    def asset_get_info_many(paths: list[str], include_tags: bool = False) -> dict[str, Any]:
        """Get type, package path, filesystem path, native class, and redirector state for 1 to 20 uassets.

        Each path matches asset_get_info. include_tags adds the Asset Registry tags object (default false).
        items keeps the input order; every entry has index, ok, input, and either result or error, so one
        missing asset does not fail the batch. failed is the number of entries that returned an error.
        """
        result = _call_many(
            client,
            messages.ASSET_GET_INFO,
            [{"path": path, "include_tags": include_tags} for path in paths],
            max_items=20,
        )
        for item in result.get("items", []):
            payload = item.get("result")
            if item.get("ok") and isinstance(payload, dict):
                _add_reader(payload)
        return result

    @mcp.tool()
    def asset_exists(path: str) -> dict[str, Any]:
        """Check whether one /Game asset exists without raising AssetNotFound.

        path: /Game/Folder/Asset or /Game/Folder/Asset.Asset. Returned object_path is the exact
        registry object when present; a class path ending in _C falls back to its asset.
        Returns exists, object_path, package_name, and class (empty when the asset is missing).
        The Asset Registry is used first, then the package file on disk. Missing assets are not an error.
        """
        return _unwrap(client.call(messages.ASSET_EXISTS, {"path": path}))

    @mcp.tool()
    def asset_import(
        file: str,
        path: str,
        replace: bool = False,
        save: bool = True,
        timeout: float = 300.0,
    ) -> dict[str, Any]:
        """Import any editor-supported file into one asset.

        file: existing source file (absolute, or relative to the project directory).
        path: destination asset path such as /Game/Folder/Asset. The destination folder must exist.
        replace: default false. When the target exists the call returns AssetExists; true overwrites
        it and requires a successful source-control checkout.
        save: true writes the uasset and marks new files for add; false leaves packages dirty in memory.
        The result reports save_requested, saved, and dirty.
        imported lists every object the importer created (animation imports can add sibling packages).
        primary is the main asset, class is its class, and created/replaced count imported objects.
        Errors: UnsupportedFile, AssetExists, WrongClass, ImportFailed, CheckoutFailed, SaveFailed.
        """
        return _unwrap(
            client.call(
                messages.ASSET_IMPORT,
                {"file": file, "path": path, "replace": replace, "save": save},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_import_many(items: list[dict[str, Any]]) -> dict[str, Any]:
        """Run asset_import for 1 to 20 parameter sets.

        Each item uses the same keys as asset_import: file, path, replace, and optional save.
        items keeps the input order; every entry has ok, input, and either result or error.
        failed counts the errors, succeeded counts the successes, saved is true only when every
        item was written, and saved_count counts items whose result reports saved=true.
        partial is true when some items succeeded and some failed.
        Imports are committed per item and are not rolled back when a later item fails.
        """
        return _call_many_write(
            client,
            messages.ASSET_IMPORT,
            items,
            max_items=20,
            timeout=300.0,
            item_keys=("file", "path", "replace", "save"),
        )

    @mcp.tool()
    def asset_reimport(path: str, file: str = "", save: bool = True, timeout: float = 180.0) -> dict[str, Any]:
        """Reimport an asset from its recorded source file, or from file when set.

        Works for StaticMesh, SkeletalMesh, AnimSequence, and SoundWave, or any asset with import data.
        file: optional replacement source file; it must exist.
        The asset's stored import options are reused; to change options, use the type-specific importer.
        Checkout runs before the reimport. The result includes save_requested, saved (= save), and dirty.
        Errors: AssetNotFound, SourceFileMissing, CheckoutFailed, ImportFailed, SaveFailed.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        if file:
            params["file"] = file
        return _unwrap(client.call(messages.ASSET_REIMPORT, params, timeout=timeout))

    @mcp.tool()
    def asset_locate(path: str, open_editor: bool = False) -> dict[str, Any]:
        """Sync the Content Browser to a uasset and optionally open its editor."""
        return _unwrap(client.call(messages.ASSET_LOCATE, {"path": path, "open_editor": open_editor}))

    @mcp.tool()
    def asset_get_references_many(items: list[dict[str, Any]], timeout: float = 180.0) -> dict[str, Any]:
        """Run asset_get_reference_report for 1 to 20 parameter sets.

        Each item uses the same keys as asset_get_reference_report; direction may also be both
        and kind may be hard or soft. items keeps the input order; every entry has ok, input, and
        either result or error. failed is the number of entries that returned an error.
        """
        return _call_many(
            client,
            messages.ASSET_GET_REFERENCES,
            items,
            max_items=20,
            timeout=timeout,
            item_keys=(
                "path",
                "direction",
                "kind",
                "max_depth",
                "ignore_labels",
                "offset",
                "limit",
                "blocking_offset",
                "blocking_limit",
                "fields",
                "max_seconds",
                "max_nodes",
            ),
        )

    @mcp.tool()
    def asset_get_reference_report(
        path: str,
        direction: str = "referencers",
        kind: str = "all",
        max_depth: int = 1,
        ignore_labels: bool = True,
        limit: int = 100,
        offset: int = 0,
        blocking_offset: int = 0,
        blocking_limit: int = 50,
        fields: list[str] | None = None,
        max_seconds: float = 5.0,
        max_nodes: int = 20000,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Classify the references to or from one asset (read-only, Asset Registry based).

        direction: referencers or dependencies. max_depth: 1-3.
        direction=both or kind=hard|soft uses the reference-walk shape instead of the classification
        report: it returns referencers_* and dependencies_* pages with hard/soft edge filtering,
        matching the old asset_get_references tool.
        ignore_labels: when true, a directory PrimaryAssetLabel is classified label_only and not blocking.
        limit/offset: page the rows (limit defaults to 100, 0 is treated as 1); the summary always
        covers every reference.
        blocking_offset/blocking_limit: page blocking_packages (default 50, max 500).
        max_seconds (0.1-30, default 5) and max_nodes (1-200000, default 20000) bound the
        graph walk; scanned_packages, scan_truncated, stopped_reason, total_exact, and
        elapsed_ms describe it, and total_exact false means summary.total is a lower bound.
        fields: row fields. Default is compact: object_path, package_name, class,
        classification, blocking. Pass ["*"] for depth, hard, soft, game, scope, and label fields.
        classification is hard, soft, label_only, redirector, or editor_only.
        blocking is advisory. The editor's in-memory reference check may still return DeleteFailed,
        so never use this result to authorize force delete. timeout bounds the editor call
        (default 180 seconds).
        """
        if direction == "both" or kind != "all":
            return _unwrap(
                client.call(
                    messages.ASSET_GET_REFERENCES,
                    {
                        "path": path,
                        "direction": direction,
                        "kind": kind,
                        "max_depth": max_depth,
                        "offset": offset,
                        "limit": limit,
                        "fields": _row_fields(fields, REFERENCE_COMPACT_FIELDS),
                        "max_seconds": max_seconds,
                        "max_nodes": max_nodes,
                    },
                    timeout=timeout,
                )
            )
        params: dict[str, Any] = {
            "path": path,
            "direction": direction,
            "max_depth": max_depth,
            "ignore_labels": ignore_labels,
            "limit": limit,
            "offset": offset,
            "blocking_offset": blocking_offset,
            "blocking_limit": blocking_limit,
            "fields": _row_fields(fields, REFERENCE_REPORT_COMPACT_FIELDS),
            "max_seconds": max_seconds,
            "max_nodes": max_nodes,
        }
        return _unwrap(
            client.call(messages.ASSET_GET_REFERENCE_REPORT, params, timeout=timeout)
        )

    @mcp.tool()
    def asset_get_delete_plan(
        path: str,
        max_depth: int = 1,
        ignore_labels: bool = True,
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
        blocking_offset: int = -1,
        blocking_limit: int = 0,
        non_blocking_offset: int = -1,
        non_blocking_limit: int = 0,
        max_seconds: float = 5.0,
        max_nodes: int = 20000,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Predict whether one asset can be deleted without force (read-only).

        Uses the Asset Registry only. It never loads, checks out, or deletes the asset.
        is_level reports whether the asset is a World. level_in_use reports whether that World
        is open or loaded as a streaming level.
        can_delete_without_force is advisory: the editor may still return DeleteFailed.
        offset/limit page both lists; blocking_offset/blocking_limit and non_blocking_offset/
        non_blocking_limit page them independently (a negative offset or 0 limit falls back to
        offset/limit). limit defaults to 100, max 1000, and 0 means all (capped at 1000).
        max_seconds (0.1-30, default 5) and max_nodes (1-200000, default 20000) bound the
        reference walk; scanned_packages, scan_truncated, total_exact, stopped_reason, and
        elapsed_ms describe it, and total_exact false means summary.total is a lower bound.
        summary always counts every scanned referencer. timeout bounds the editor call
        (default 180 seconds).
        fields defaults to package_name, class, classification; pass ["*"] to add hard.
        """
        params: dict[str, Any] = {
            "path": path,
            "max_depth": max_depth,
            "ignore_labels": ignore_labels,
            "offset": offset,
            "limit": limit,
            "fields": _row_fields(fields, DELETE_PLAN_COMPACT_FIELDS),
            "max_seconds": max_seconds,
            "max_nodes": max_nodes,
        }
        if blocking_offset >= 0:
            params["blocking_offset"] = blocking_offset
        if blocking_limit > 0:
            params["blocking_limit"] = blocking_limit
        if non_blocking_offset >= 0:
            params["non_blocking_offset"] = non_blocking_offset
        if non_blocking_limit > 0:
            params["non_blocking_limit"] = non_blocking_limit
        return _unwrap(
            client.call(messages.ASSET_GET_DELETE_PLAN, params, timeout=timeout)
        )

    @mcp.tool()
    def asset_move(
        path: str,
        destination: str = "",
        new_name: str = "",
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Move one /Game asset to a new package path, or rename it in its current folder.

        Provide destination or new_name, not both.
        path: /Game/Folder/Asset or /Game/Folder/Asset.Asset
        destination: /Game/NewFolder/Asset or /Game/NewFolder/NewName.NewName
        new_name: asset name only, renamed in its current folder.
        timeout: seconds to wait. Referencers are loaded and saved on the editor game thread.
        Checks out the asset and referencers through source control. Submitted files keep Perforce history.
        A redirector is left when a referencer cannot be updated. The result field redirector is empty when none is left.
        """
        if bool(destination) == bool(new_name):
            return _error(
                "InvalidRequest",
                "provide destination or new_name, not both",
                {"parameter": "destination/new_name", "allowed": ["destination", "new_name"]},
            )
        if new_name:
            return _unwrap(
                client.call(
                    messages.ASSET_RENAME,
                    {"path": path, "new_name": new_name},
                    timeout=timeout,
                )
            )
        return _unwrap(
            client.call(
                messages.ASSET_MOVE,
                {"path": path, "destination": destination},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_duplicate(path: str, destination: str, timeout: float = 180.0) -> dict[str, Any]:
        """Copy one /Game asset to a new package path. The source asset is not changed.

        destination: /Game/Folder/Copy or /Game/Folder/Copy.Copy. The destination must not already exist.

        When source control is available, the new file is saved and branches history from the source.
                
        """
        return _unwrap(
            client.call(
                messages.ASSET_DUPLICATE,
                {"path": path, "destination": destination},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_duplicate_many(duplicates: list[dict[str, str]], timeout: float = 180.0) -> dict[str, Any]:
        """Copy 1 to 20 /Game assets. duplicates is [{path, destination}]. The sources are not changed.

        destination is a full asset path, as in asset_duplicate.
        An empty list, more than 20 entries, a duplicate source or destination, or a destination that is
        another asset in this batch returns InvalidRequest or TooManyItems and copies nothing.
        DestinationExists and DestinationDeleted also copy nothing.
        duplicated entries have source and destination. failed lists sources that were not copied.
        A failure after some copies does not roll those copies back and does not change the sources.
        The envelope has ok (all copies succeeded), total and count (input entries), succeeded,
        failed_count, partial, save_requested=true, saved (true only when every copy was written),
        saved_count, and dirty. None copied returns ok with an empty duplicated list and a message.
        """
        invalid = _validate_item_keys(duplicates, ("path", "destination"))
        if invalid is not None:
            return invalid
        return _unwrap(client.call(messages.ASSET_DUPLICATE_MANY, {"duplicates": duplicates}, timeout=timeout))

    @mcp.tool()
    def asset_duplicate_folder(path: str, destination: str, timeout: float = 180.0) -> dict[str, Any]:
        """Copy one /Game folder to a new folder path. The source folder and its assets stay in place.

        destination is the new folder path, such as /Game/Other/Copy. Relative paths are preserved.
        At most 100 assets. /Game cannot be copied. A destination inside the source, an existing
        destination folder, or an existing destination package copies nothing.
        Missing parent folders are created only after validation succeeds. An empty folder creates
        the destination folder only.
        duplicated, failed, and the batch envelope match asset_duplicate_many. Copies that succeed
        are not rolled back.
        """
        return _unwrap(
            client.call(
                messages.ASSET_DUPLICATE_FOLDER,
                {"path": path, "destination": destination},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_delete(
        path: str,
        force: bool = False,
        retries: int = 0,
        retry_delay: float = 1.0,
        max_retry_seconds: float = 2.0,
        ignore_missing: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Delete one exact /Game asset. This is the default delete tool; call it once per asset.

        Use asset_delete_many only for assets that reference each other. The file is checked out and no dialog
        is shown. The open level returns LevelInUse. A reference from another asset returns DeleteFailed unless
        force is true; force matches the editor Force Delete.
        retries: 0-5 automatic retries after DeleteFailed; retry_delay: seconds between attempts (0-5).
        max_retry_seconds (default 2, max 10) caps the total game-thread wait between attempts.
        Error details list blocking referencers.
        ignore_missing: when true, a path that no longer exists returns ok with missing true instead of
        AssetNotFound. The default false keeps a mistyped path visible.
        """
        return _unwrap(
            client.call(
                messages.ASSET_DELETE,
                {
                    "path": path,
                    "force": force,
                    "retries": retries,
                    "retry_delay": retry_delay,
                    "max_retry_seconds": max_retry_seconds,
                    "ignore_missing": ignore_missing,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_delete_many(
        paths: list[str],
        force: bool = False,
        retries: int = 0,
        retry_delay: float = 1.0,
        max_retry_seconds: float = 2.0,
        ignore_missing: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Delete up to 10 /Game assets that reference each other. Paths must be exact.

        Use only when the assets reference one another; otherwise use asset_delete. Duplicate packages are
        deleted once. Outside references return DeleteFailed and delete none unless force is true. Every file
        is checked out first and no dialog is shown. The open level returns LevelInUse; a validation or
        checkout error deletes nothing.
        retries: 0-5 automatic retries after DeleteFailed; retry_delay: seconds between attempts (0-5).
        max_retry_seconds (default 2, max 10) caps the total game-thread wait between attempts.
        ignore_missing: default false, so a mistyped path fails the whole batch. Pass true to collect
        paths that no longer exist in missing and still delete the rest.
        The result reports ok (nothing missing), total and count (input paths), succeeded (deleted
        packages), failed_count, missing_count, and partial; save_requested=false, saved=false, and
        dirty=false because deletion does not save. A partial DeleteFailed puts the same counts plus
        deleted/failed/missing in error.details.
        Error details list blocking referencers.
        """
        return _unwrap(
            client.call(
                messages.ASSET_DELETE_MANY,
                {
                    "paths": paths,
                    "force": force,
                    "retries": retries,
                    "retry_delay": retry_delay,
                    "max_retry_seconds": max_retry_seconds,
                    "ignore_missing": ignore_missing,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_save_dirty(timeout: float = 180.0) -> dict[str, Any]:
        """Save every dirty package the editor would include in Save All.

        Skips PIE copies, transient packages, and read-only roots. Files on disk are checked out then saved; a
        new content package is saved and marked for add. Untitled levels appear in failed with LevelNotOnDisk
        and never open Save As. No save or checkout dialog is shown. saved_packages lists written packages;
        failed entries have package, code, and message. saved is true only when every package was written;
        the envelope also reports ok, total, count, succeeded, failed_count, partial, save_requested=true,
        and dirty. EditorInPlay and LightingBuildInProgress are reported. level_save still saves only
        loaded levels.
        """
        return _unwrap(client.call(messages.ASSET_SAVE_DIRTY, timeout=timeout))

    @mcp.tool()
    def asset_fixup_redirectors(
        path: str,
        recursive: bool = True,
        dry_run: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Fix up redirectors in a /Game folder or on one redirector asset, like the Content Browser command.

        dry_run defaults to true: it only collects and returns redirectors with path and destination plus
        packages_modified; nothing is checked out, saved, or deleted. Pass dry_run=false to run the fixup:
        referencers are checked out and saved without a dialog, and the result reports packages_modified,
        saved, and dirty. Redirectors whose referencers were all updated are deleted; the rest stay in
        remaining with path and destination, and the Message Log records why. redirectors_total,
        deleted_total, and remaining_total report the full list sizes in both modes. path may be /Game, a folder,
        or a redirector; recursive defaults to true. InvalidPath, NotRedirector, EditorInPlay,
        LightingBuildInProgress, and FixupInProgress are reported.
        """
        return _unwrap(
            client.call(
                messages.ASSET_FIXUP_REDIRECTORS,
                {"path": path, "recursive": recursive, "dry_run": dry_run},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_create_folder(path: str, exist_ok: bool = True) -> dict[str, Any]:
        """Create an empty /Game folder. Missing parent folders are created too.

        path: full folder path such as /Game/Folder/New. /Game itself returns InvalidPath.
        exist_ok: default true. An existing folder returns ok with created false and existed true;
        pass false to get FolderExists instead. DestinationExists still means a path segment is
        already an asset. An empty folder is not marked for add in source control.
        """
        return _unwrap(
            client.call(messages.ASSET_CREATE_FOLDER, {"path": path, "exist_ok": exist_ok})
        )

    @mcp.tool()
    def asset_move_folder(
        path: str,
        destination: str = "",
        new_name: str = "",
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Move one /Game folder to a new folder path, or rename it in its current parent.

        Provide destination or new_name, not both.
        path: source folder, not /Game.
        destination: full folder path such as /Game/Other/NewName, not a parent plus a separate name.
        new_name: folder name only, renamed in its current parent. Assets keep their relative paths.
        The same limits apply to both forms: at most 100 assets, CDOReference, and DestinationExists
        move nothing. A destination inside the source folder returns InvalidPath.
        Missing parent folders are created only after validation succeeds.
        moved, redirectors, and failed rows use the batch envelope
        (ok, total, count, succeeded, failed_count, partial) and saved=false on dirty moved assets.
        The source folder is removed only when every asset moved and nothing remains there.
        An empty folder renames or moves its directory only.
        """
        if bool(destination) == bool(new_name):
            return _error(
                "InvalidRequest",
                "provide destination or new_name, not both",
                {"parameter": "destination/new_name", "allowed": ["destination", "new_name"]},
            )
        if new_name:
            return _unwrap(
                client.call(
                    messages.ASSET_RENAME_FOLDER,
                    {"path": path, "new_name": new_name},
                    timeout=timeout,
                )
            )
        return _unwrap(
            client.call(
                messages.ASSET_MOVE_FOLDER,
                {"path": path, "destination": destination},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_move_many(
        moves: list[dict[str, str]], on_missing: str = "error", timeout: float = 180.0
    ) -> dict[str, Any]:
        """Move 1 to 20 /Game assets in one call. moves is [{path, destination}].

        destination is a full asset path, as in asset_move.
        An empty list, more than 20 entries, a duplicate source or destination package, or a destination
        that is another asset in this batch returns InvalidRequest or TooManyItems and moves nothing.
        A validation error on any entry, including CDOReference and DestinationExists, moves nothing.
        on_missing is error (default) or skip; skip records missing sources in missing and continues.
        After validation, one rename runs. moved entries have source and destination.
        redirectors lists redirectors that were left. failed lists sources that did not move.
        If the editor moves only some of them, those moves are not rolled back.
        The envelope has ok (every entry moved and none missing), total and count (input entries),
        succeeded (moved), failed_count, missing_count, partial, save_requested=false, and saved=false;
        moved assets stay dirty, so dirty reports whether any moved package is still unsaved.
        Message is set when the editor moved some or all entries unsuccessfully.
        """
        invalid = _validate_item_keys(moves, ("path", "destination"))
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.ASSET_MOVE_MANY, {"moves": moves, "on_missing": on_missing}, timeout=timeout
            )
        )

    @mcp.tool()
    def asset_rename_many(
        renames: list[dict[str, str]], on_missing: str = "error", timeout: float = 180.0
    ) -> dict[str, Any]:
        """Rename 1 to 20 /Game assets in their current folders. renames is [{path, new_name}].

        new_name is the asset name only.
        Validation matches asset_move_many: any error moves nothing, and the batch limit is 20.
        on_missing is error (default) or skip; skip records missing sources in missing and continues.
        moved, redirectors, missing, failed, and the batch envelope match asset_move_many.
        """
        invalid = _validate_item_keys(renames, ("path", "new_name"))
        if invalid is not None:
            return invalid
        return _unwrap(
            client.call(
                messages.ASSET_RENAME_MANY,
                {"renames": renames, "on_missing": on_missing},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_list_editors(offset: int = 0, limit: int = 0) -> dict[str, Any]:
        """List assets that currently have an editor open.

        Each item has object_path, package_name, class, and editors (editor names).
        offset/limit page the assets (limit 0 = all, max 2000); count is the page size and
        total is the full count. This does not open or close editors.
        """
        return _unwrap(
            client.call(
                messages.ASSET_LIST_EDITORS, {"offset": offset, "limit": limit}
            )
        )

    @mcp.tool()
    def asset_close_editors(
        paths: list[str] | None = None,
        all: bool = False,
    ) -> dict[str, Any]:
        """Close asset editors. Pass paths, or all=true, but not both.

        paths closes those /Game assets. A missing asset returns AssetNotFound.
        An asset without an open editor returns NotOpen. The level open in the editor returns LevelInUse.
        A dirty package returns PackageDirty. Any of those errors closes nothing, so no save dialog is shown.
        all=true closes every open asset editor after the same checks.
        PIE or Simulate returns EditorInPlay.
        closed lists the object paths whose editors were closed.
        """
        if all and paths is not None:
            return _error(
                "InvalidRequest", "pass paths or all=true, not both"
            )
        if all:
            params: dict[str, Any] = {"all": True}
        elif paths is not None:
            params = {"paths": paths}
        else:
            params = {}
        return _unwrap(client.call(messages.ASSET_CLOSE_EDITORS, params))

    @mcp.tool()
    def asset_delete_folder(
        path: str,
        force: bool = False,
        ignore_missing: bool = False,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Delete one /Game folder and everything inside it, including subfolders.

        Cannot delete /Game. More than 100 assets returns TooManyAssets and deletes nothing. A reference from
        outside the folder returns DeleteFailed and deletes nothing unless force is true. An open editor level
        returns LevelInUse. Checkout runs only after those checks; a checkout failure deletes nothing. deleted
        lists removed object paths; folder_removed is false when non-asset files remain, and a folder with only
        loose files returns FolderNotEmpty. On a partial DeleteFailed, error.details adds deleted, failed
        (path + code), missing, and partial alongside the blocking referencers. ignore_missing: when true,
        a folder that no longer exists returns ok with missing true instead of FolderNotFound.
        """
        return _unwrap(
            client.call(
                messages.ASSET_DELETE_FOLDER,
                {"path": path, "force": force, "ignore_missing": ignore_missing},
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_save(path: str, timeout: float = 180.0) -> dict[str, Any]:
        """Save one loaded /Game package.

        A package that is not dirty returns saved false and is not checked out.
        A package that exists on disk but is not loaded is not dirty, so saved is false.
        AssetNotFound means the path is not a package. PIE or Simulate returns EditorInPlay.
        A lighting or editor build returns LightingBuildInProgress.
        """
        return _unwrap(client.call(messages.ASSET_SAVE, {"path": path}, timeout=timeout))

    @mcp.tool()
    def asset_list_dirty(
        offset: int = 0,
        limit: int = 100,
        fields: list[str] | None = None,
    ) -> dict[str, Any]:
        """List dirty packages that asset_save_dirty would try to save.

        Does not check out or save. Each package has package, class, is_map, and filesystem_path.
        Packages are sorted by package name; offset/limit page them (limit default 100, max 1000;
        0 = all). The result includes total, offset, limit, count, and truncated.
        fields selects row keys and defaults to all four; pass ["*"] for all.
        An empty editor returns packages [] and count 0.
        """
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if fields is not None:
            params["fields"] = fields
        return _unwrap(client.call(messages.ASSET_LIST_DIRTY, params))

    @mcp.tool()
    def asset_reload(path: str, timeout: float = 180.0) -> dict[str, Any]:
        """Reload one loaded /Game package from disk.

        NotLoaded means the package is not in memory. PackageDirty means it has unsaved
        changes; those changes are kept. NotOnDisk means it has never been saved.
        The level open in the editor returns LevelInUse and is not reloaded.
        PIE or Simulate returns EditorInPlay. A lighting or editor build returns
        LightingBuildInProgress. The result reloaded is true when the package was reloaded.
        """
        return _unwrap(client.call(messages.ASSET_RELOAD, {"path": path}, timeout=timeout))

    @mcp.tool()
    def asset_list_collections(
        share: str = "", offset: int = 0, limit: int = 0
    ) -> dict[str, Any]:
        """List Content Browser collections.

        share: local, private, or shared. Omit it to list all three. System collections are not listed.
        Each item has name, share, storage (static or dynamic), and parent. parent is empty at the root.
        offset/limit page the collections (limit 0 = all, max 2000); the result includes total, offset,
        limit, count, and truncated.
        """
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if share:
            params["share"] = share
        return _unwrap(client.call(messages.ASSET_LIST_COLLECTIONS, params))

    @mcp.tool()
    def asset_list_collection_assets(
        name: str,
        share: str,
        offset: int = 0,
        limit: int = 50,
    ) -> dict[str, Any]:
        """List object paths in one static collection. Paging matches asset_search.

        Object paths are sorted by name. The result includes total, offset, limit, count, and truncated.
        share is local, private, or shared. CollectionNotFound means that name and share do not exist.
        NotStatic means the collection is dynamic and has no stored asset list.
        """
        return _unwrap(
            client.call(
                messages.ASSET_LIST_COLLECTION_ASSETS,
                {"name": name, "share": share, "offset": offset, "limit": limit},
            )
        )

    @mcp.tool()
    def asset_create_collection(name: str, share: str = "local", storage: str = "static") -> dict[str, Any]:
        """Create a Content Browser collection.

        share is local, private, or shared. storage is static or dynamic. Both default as named.
        CollectionExists means that name and share already exist. InvalidName means the name is not allowed.
        The collection file is written by the editor collection manager.
        """
        return _unwrap(
            client.call(
                messages.ASSET_CREATE_COLLECTION,
                {"name": name, "share": share, "storage": storage},
            )
        )

    @mcp.tool()
    def asset_collection_add(name: str, share: str, paths: list[str]) -> dict[str, Any]:
        """Add /Game assets to a static collection. paths has 1 to 100 exact asset paths.

        A missing asset adds nothing. A dynamic collection returns NotStatic.
        changed lists object paths that were added. skipped lists paths already in the collection.
        The envelope reports ok, total and count (input paths), succeeded (changed), skipped_count,
        failed_count, partial=false, save_requested=false, saved=false, and dirty=false because
        collections are not packages.
        """
        return _unwrap(
            client.call(
                messages.ASSET_COLLECTION_ADD,
                {"name": name, "share": share, "paths": paths},
            )
        )

    @mcp.tool()
    def asset_collection_remove(name: str, share: str, paths: list[str]) -> dict[str, Any]:
        """Remove /Game assets from a static collection. paths has 1 to 100 exact asset paths.

        A missing asset removes nothing. A dynamic collection returns NotStatic.
        changed lists object paths that were removed. skipped lists paths that were not members.
        The envelope matches asset_collection_add and always reports saved=false and dirty=false.
        """
        return _unwrap(
            client.call(
                messages.ASSET_COLLECTION_REMOVE,
                {"name": name, "share": share, "paths": paths},
            )
        )

    @mcp.tool()
    def asset_rename_collection(
        name: str,
        share: str,
        new_name: str,
        new_share: str | None = None,
    ) -> dict[str, Any]:
        """Rename a collection. new_share defaults to the current share.

        share and new_share are local, private, or shared.
        CollectionNotFound means the source is missing. InvalidName means the new name is rejected.
        CollectionExists means the new name and share already exist.
        The same name and share returns InvalidRequest.
        """
        params: dict[str, Any] = {"name": name, "share": share, "new_name": new_name}
        if new_share is not None:
            params["new_share"] = new_share
        return _unwrap(client.call(messages.ASSET_RENAME_COLLECTION, params))

    @mcp.tool()
    def asset_delete_collection(name: str, share: str) -> dict[str, Any]:
        """Delete one collection. share is local, private, or shared.

        CollectionNotFound means it does not exist. DeleteFailed means the manager refused,
        including when the collection still has child collections. The collection is kept in that case.
        """
        return _unwrap(client.call(messages.ASSET_DELETE_COLLECTION, {"name": name, "share": share}))

    @mcp.tool()
    def asset_reparent_collection(
        name: str,
        share: str,
        parent: str,
        parent_share: str | None = None,
    ) -> dict[str, Any]:
        """Move a collection under another collection, or to the root when parent is empty.

        parent_share is required when parent is not empty. A missing parent returns CollectionNotFound.
        Using the collection itself or one of its children as the parent returns InvalidParent.
        """
        params: dict[str, Any] = {"name": name, "share": share, "parent": parent}
        if parent_share is not None:
            params["parent_share"] = parent_share
        return _unwrap(client.call(messages.ASSET_REPARENT_COLLECTION, params))

    @mcp.tool()
    def asset_set_tags(path: str, tags: dict[str, str], timeout: float = 180.0) -> dict[str, Any]:
        """Write Asset Registry tags that are editable AssetRegistrySearchable properties.

        tags is an object of tag name to string. An empty object returns InvalidRequest.
        TagNotWritable means a name is not an editable searchable property. TagValueInvalid means
        a value cannot be imported. Either error leaves the asset unchanged and does not check it out.
        applied lists the tag names that were saved. PIE or Simulate returns EditorInPlay.
        A lighting or editor build returns LightingBuildInProgress.
        """
        return _unwrap(client.call(messages.ASSET_SET_TAGS, {"path": path, "tags": tags}, timeout=timeout))

    @mcp.tool()
    def asset_get_folder_references(
        path: str = "/Game",
        recursive: bool = True,
        offset: int = 0,
        limit: int = 50,
        fields: list[str] | None = None,
        max_seconds: float = 10.0,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Summarize packages outside a folder that reference assets inside it.

        path is /Game or /Game/Folder; recursive defaults to true and references inside the set are omitted. The
        Asset Registry is used and assets are not loaded. More than 500 assets returns TooManyAssets. fields
        defaults to package_name, count, hard; pass ["*"] for object_path and class. external is paged by
        offset/limit; the result includes total, offset, limit, count, truncated, total_exact,
        stopped_reason, scanned_packages, packages_total, and elapsed_ms, and external_total and asset_count
        describe the full result. max_seconds (default 10) bounds the referencer scan; timeout
        bounds the editor call (default 180 seconds).
        """
        return _unwrap(
            client.call(
                messages.ASSET_GET_FOLDER_REFERENCES,
                {
                    "path": path,
                    "recursive": recursive,
                    "offset": offset,
                    "limit": limit,
                    "fields": _row_fields(fields, FOLDER_REFERENCE_COMPACT_FIELDS),
                    "max_seconds": max_seconds,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def asset_resave(paths: list[str], timeout: float = 180.0) -> dict[str, Any]:
        """Resave 1 to 20 existing /Game assets without changing their properties.

        An invalid path or a missing asset saves nothing. Files are checked out before the saves.
        A checkout failure saves nothing. One save failing does not stop the others.
        A level that has never been saved is listed in failed with LevelNotOnDisk and does not open Save As.
        saved_packages lists package names that were written. failed entries have package, code, and message.
        saved is true only when every package was written; the envelope also reports ok, total, count,
        succeeded, failed_count, partial, save_requested=true, and dirty.
        PIE or Simulate returns EditorInPlay. A lighting or editor build returns LightingBuildInProgress.
        """
        return _unwrap(client.call(messages.ASSET_RESAVE, {"paths": paths}, timeout=timeout))

    @mcp.tool()
    def asset_get_properties(
        path: str,
        fields: Optional[list[str]] = None,
        offset: int = 0,
        limit: int = 0,
    ) -> dict[str, Any]:
        """Read editable reflected properties of any /Game asset as JSON.

        Use this for asset classes that have no dedicated namespace (PhysicalMaterial, Font,
        SoundAttenuation, SoundClass, Decal material defaults, and so on). Structs, arrays, maps,
        and sets come back as JSON values; object references are soft paths.
        fields projects top-level property names; omit it for every property and pass ["*"] for all.
        fields narrows the page domain first, so offset/limit and properties_total apply to the
        selected keys. Property keys are sorted before paging; offset/limit page them (limit
        default 0 = all, max 5000). The result reports name, path, class, property_count (this
        page), properties_total (selected keys), offset, limit, count, truncated, and properties.
        """
        params: dict[str, Any] = {"path": path}
        if fields is not None:
            params["fields"] = fields
        if offset:
            params["offset"] = offset
        if limit:
            params["limit"] = limit
        return _unwrap(client.call(messages.ASSET_GET_PROPERTIES, params))

    @mcp.tool()
    def asset_get_properties_many(
        items: list[dict[str, Any]],
    ) -> dict[str, Any]:
        """Read editable properties for 1 to 20 assets of any class.

        Each item has path plus optional fields, offset, and limit, matching asset_get_properties.
        ok is true only when every item succeeded; items keeps the input order and every entry
        has index, ok, input, and either result or error.
        """
        return _call_many(
            client,
            messages.ASSET_GET_PROPERTIES,
            items,
            max_items=20,
            item_keys=("path", "fields", "offset", "limit"),
        )

    @mcp.tool()
    def asset_set_properties(
        path: str,
        values: Optional[dict[str, Any]] = None,
        property: str = "",
        value: Any = None,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Patch editable reflected properties on any /Game asset.

        Pair with asset_get_properties. Pass values={...}, or a single property plus value.
        Unknown or non-editable property names fail the request and leave the asset unchanged.
        Nested structs merge; arrays, maps, and sets replace the whole container. Object references
        must be soft paths like /Game/Foo.Foo. The JSON is validated on a temporary object first.
        Blueprint, Widget Blueprint, DataTable, struct, enum, and level assets are rejected with
        UseDedicatedTool because they have dedicated tools.
        save defaults to true and checks out via Perforce when source control is available.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        if values is not None:
            params["values"] = values
        else:
            params["property"] = property
            params["value"] = value
        return _unwrap(client.call(messages.ASSET_SET_PROPERTIES, params, timeout=timeout))

    @mcp.tool()
    def asset_set_properties_many(
        items: list[dict[str, Any]],
        save: bool = True,
        timeout: float = _WRITE_TIMEOUT,
    ) -> dict[str, Any]:
        """Patch editable properties on 1 to 20 assets of any class.

        Each item has path plus either values or property and value, matching
        asset_set_properties. Items are applied with save disabled, then every touched asset is
        saved once when all items succeeded and save is true.
        Every entry has index, ok, input, and either result or error. Every path is resolved first,
        so a missing path returns AssetNotFound and checks nothing out; a property error still
        leaves earlier items checked out. Any failure leaves saved false; save_errors lists assets
        whose final save failed.
        """
        precheck = _batch_precheck(items, 20, "items")
        if precheck is not None:
            return precheck
        invalid = _validate_item_keys(items, ("path", "values", "property", "value"))
        if invalid is not None:
            return invalid

        missing: list[dict[str, Any]] = []
        for index, item in enumerate(items):
            asset_path = str(item.get("path", ""))
            if not asset_path:
                return _error("InvalidRequest", f"items[{index}].path is required")
            exists = _unwrap(client.call(messages.ASSET_EXISTS, {"path": asset_path}, timeout=timeout))
            if "error" in exists:
                return exists
            if not exists.get("exists"):
                missing.append({"index": index, "path": asset_path})
        if missing:
            return _error(
                "AssetNotFound",
                "Some paths do not resolve; nothing was checked out",
                {"items": missing},
            )

        results: list[dict[str, Any]] = []
        failed = 0
        touched: list[str] = []
        for index, item in enumerate(items):
            asset_path = item.get("path", "")
            params: dict[str, Any] = {"path": asset_path, "save": False}
            if "values" in item:
                params["values"] = item["values"]
            else:
                params["property"] = item.get("property", "")
                params["value"] = item.get("value")
            response = client.call(messages.ASSET_SET_PROPERTIES, params, timeout=timeout)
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
                if asset_path and asset_path not in touched:
                    touched.append(asset_path)
            else:
                failed += 1
                results.append(
                    {"index": index, "ok": False, "input": item, "error": response.get("error")}
                )

        saved = False
        save_errors: list[dict[str, Any]] = []
        if failed == 0 and save:
            saved = True
            for asset_path in touched:
                response = client.call(messages.ASSET_SAVE, {"path": asset_path}, timeout=timeout)
                if not response.get("ok"):
                    saved = False
                    save_errors.append({"path": asset_path, "error": response.get("error")})

        return _write_batch_result(
            results,
            failed,
            saved=saved,
            save_requested=save,
            extra={"items": results, "save_errors": save_errors},
        )

    @mcp.tool()
    def asset_create(
        class_name: str,
        path: str,
        values: Optional[dict[str, Any]] = None,
        save: bool = True,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Create an asset of any class at an exact /Game package path.

        class_name is a native or scripted UClass reachable from the editor (for example
        SoundAttenuation, PhysicalMaterial, Font). The editor factory for the class is used when
        one exists; otherwise a plain object is created in the package and registered.
        values optionally patches editable properties before the first save.
        Classes with dedicated tools are rejected with UseDedicatedTool: World (level_create),
        Blueprint and Widget Blueprint (blueprint_create / widget_create), DataTable
        (datatable_create), user structs/enums (struct_create / enum_create).
        The result reports name, path, class, factory, save_requested, saved, and dirty.
        """
        params: dict[str, Any] = {"class": class_name, "path": path, "save": save}
        if values is not None:
            params["values"] = values
        return _unwrap(client.call(messages.ASSET_CREATE, params, timeout=timeout))
