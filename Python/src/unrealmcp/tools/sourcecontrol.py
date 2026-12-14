from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import error_response as _error, unwrap as _unwrap

SOURCECONTROL_TIMEOUT_SECONDS = 180.0


def _paths_params(
    path: str,
    paths: Optional[list[str]],
    extra: Optional[dict[str, Any]] = None,
) -> dict[str, Any]:
    params: dict[str, Any] = dict(extra or {})
    if path:
        params["path"] = path
    cleaned = [item for item in (paths or []) if item]
    if cleaned:
        params["paths"] = cleaned
    return params


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def sourcecontrol_get_provider() -> dict[str, Any]:
        """Get the editor Source Control provider name and whether it is enabled/available."""
        return _unwrap(client.call(messages.SOURCECONTROL_GET_PROVIDER))

    @mcp.tool()
    def sourcecontrol_get_status(
        path: str = "",
        paths: Optional[list[str]] = None,
        offset: int = 0,
        limit: int = 100,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Query Perforce/editor Source Control status for one or more files.

        path: /Game/Folder/Asset, /Game/Folder/Asset.Asset, an absolute path under the project, or a path relative to the project directory.
        paths: optional extra paths. Provide path, paths, or both.
        Paths outside the project, including Engine, return InvalidRequest.
        offset/limit page the resolved paths (limit default 100, max 1000; 0 = all); only rows in
        the page are queried. Resolved paths keep input order: paths entries first, then path.
        The result includes total, offset, limit, count, and truncated.
        timeout: seconds to wait; raise it for very large path lists.
        """
        params = _paths_params(path, paths)
        params["offset"] = offset
        params["limit"] = limit
        return _unwrap(client.call(messages.SOURCECONTROL_GET_STATUS, params, timeout=timeout))

    @mcp.tool()
    def sourcecontrol_get_opened(
        path: str = "",
        offset: int = 0,
        limit: int = 100,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """List files opened in Perforce under the project directory.

        path: optional /Game folder or asset, or a project file or directory. Empty lists every opened file under the project.
        Each file includes filename, package (empty when it is not a content package), summary, and action.
        summary is checked_out, added, or deleted. action is edit, add, or delete.
        move/add is reported as add, and move/delete is reported as delete.
        Files are sorted by filename; offset/limit page them (limit default 100, max 1000; 0 = all).
        The result includes total, offset, limit, count, and truncated.
        Covers edit, add, move/add, delete, and move/delete. Does not include shelved files or branch actions.
        """
        params: dict[str, Any] = {"offset": offset, "limit": limit}
        if path:
            params["path"] = path
        return _unwrap(client.call(messages.SOURCECONTROL_GET_OPENED, params, timeout=timeout))

    @mcp.tool()
    def sourcecontrol_checkout(
        path: str = "",
        paths: Optional[list[str]] = None,
        add_if_new: bool = True,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Check out specified project files. If add_if_new is true, new files are marked for add.

        Paths may be /Game assets, absolute paths under the project, or paths relative to the project directory.
        Two paths that name the same file are checked out once, and both paths are returned.
        A file that is behind head, and is not checked out, added, modified, conflicted, or checked out by someone else,
        is synced to head and then checked out. Those results include synced true, plus reloaded, unloaded, and reload_skipped.
        Checkout and add run in batches of 50. Does not accept directories.
        The result reports total/count, succeeded, skipped_count, failed_count, ok, and partial;
        save_requested and saved are false because checkout does not write file content.
        """
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_CHECKOUT,
                _paths_params(path, paths, {"add_if_new": add_if_new}),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sourcecontrol_revert(
        path: str = "",
        paths: Optional[list[str]] = None,
        unchanged_only: bool = False,
        dry_run: bool = False,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Revert project files, discarding local checkout or add. This loses unsaved local edits.

        dry_run lists what would be reverted in would_revert without touching Perforce; loaded_packages
        names packages still in memory, because reverting a loaded package does not change the editor
        copy and the next save writes it back.
        unchanged_only reverts only files without local modifications. Paths may be /Game assets, absolute paths
        under the project, or project-relative paths. Duplicate files are reverted once. Revert runs in batches
        of 50. Editors open on reverted packages are closed first (closed_editors). Loaded packages are
        detached, reloaded, or unloaded as needed; the open map is not reloaded. EditorInPlay is returned when
        PIE or Simulate is active and a file is an asset package. The result reports total/count,
        succeeded, skipped_count, failed_count, ok, and partial; save_requested and saved are false.
        """
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_REVERT,
                _paths_params(
                    path, paths, {"unchanged_only": unchanged_only, "dry_run": dry_run}
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sourcecontrol_sync(
        path: str = "",
        paths: Optional[list[str]] = None,
        changelist: int = 0,
        sync_dependencies: bool = False,
        max_seconds: float = 10.0,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Sync project files to head or to a submitted changelist.

        Provide path, paths, or both. changelist 0 (default) syncs to head. sync_dependencies also syncs up to
        50 out-of-date project dependencies; max_seconds (0.1-30, default 10) bounds the dependency walk and
        scanned_packages, stopped_reason, total_exact, and elapsed_ms describe it. dependencies_truncated reports
        more. Does not sync directories or the pending changelist and does not overwrite local edits. Sync runs
        in batches of 50. Loaded packages are detached, reloaded, or unloaded as needed; the open map is not
        reloaded.
        """
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_SYNC,
                _paths_params(
                    path,
                    paths,
                    {
                        "changelist": changelist,
                        "sync_dependencies": sync_dependencies,
                        "max_seconds": max_seconds,
                    },
                ),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sourcecontrol_sync_directory(
        path: str,
        changelist: int = 0,
        sync_dependencies: bool = False,
        max_seconds: float = 10.0,
        max_packages: int = 5000,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Sync one existing /Game directory recursively to head or to a submitted changelist.

        path is a content directory, not a single asset. changelist 0 syncs to head. max_packages (1-50000,
        default 5000) caps the directory listing and sets directory_truncated/total_exact. sync_dependencies also
        syncs up to 50 out-of-date package dependencies outside the directory; max_seconds (0.1-30, default 10)
        bounds the dependency walk and scanned_packages, stopped_reason, total_exact, and elapsed_ms describe it.
        Does not overwrite checked-out or locally modified files. updated and unchanged list written and current
        packages; skipped gives a reason. Each list has *_total/*_count/*_truncated. Loaded packages are reloaded
        and removed packages are unloaded; the open map is not reloaded. synced is false when Perforce reports an
        error.
        """
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_SYNC_DIRECTORY,
                {
                    "path": path,
                    "changelist": changelist,
                    "sync_dependencies": sync_dependencies,
                    "max_seconds": max_seconds,
                    "max_packages": max_packages,
                },
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sourcecontrol_submit(
        description: str,
        path: str = "",
        paths: Optional[list[str]] = None,
        save: bool = True,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Submit/check in specified project files with a changelist description.

        description: required Perforce changelist description.
        Paths may be /Game assets, absolute paths under the project, or paths relative to the project directory.
        save: if true (default), save dirty asset packages before submit. Non-asset files such as .cpp, .py, and .ini are not saved.
        Only the given files are submitted, not the whole pending changelist.
        The result changelist is the submitted number, or 0 when it could not be read. success_message is kept.
        The result also reports total/count, succeeded, skipped_count, failed_count, ok, partial,
        save_requested, and saved.
        """
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_SUBMIT,
                _paths_params(path, paths, {"description": description, "save": save}),
                timeout=timeout,
            )
        )

    @mcp.tool()
    def sourcecontrol_get_history(
        path: str,
        max_count: Optional[int] = None,
        offset: int = 0,
        limit: int = 20,
        timeout: float = SOURCECONTROL_TIMEOUT_SECONDS,
    ) -> dict[str, Any]:
        """Query Perforce revision history for one project file. Does not download file contents.

        path: /Game/Folder/Asset, /Game/Folder/Asset.Asset, an absolute path under the project, or a path relative to the project directory.
        max_count: legacy alias for limit; pass one of them. Both accept 1-100, newest first.
        Passing max_count together with a non-default limit returns AmbiguousLimit.
        offset/limit page the revisions (limit default 20, max 100, 1-based minimum); the result
        includes total (the full revision count), offset, limit, count, and truncated.
        Files with no submitted history return an empty revisions list.
        """
        if max_count is not None and int(limit) != 20:
            return _error("AmbiguousLimit", "pass either max_count or limit, not both")
        params: dict[str, Any] = {"path": path, "offset": offset}
        if max_count is not None:
            params["max_count"] = max_count
        else:
            params["limit"] = limit
        return _unwrap(
            client.call(
                messages.SOURCECONTROL_GET_HISTORY,
                params,
                timeout=timeout,
            )
        )
