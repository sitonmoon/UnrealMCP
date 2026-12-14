from __future__ import annotations

from typing import Any, Optional

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.transport.editor_client import EditorClient
from unrealmcp.tools._common import unwrap as _unwrap


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def stringtable_get_info(path: str) -> dict[str, Any]:
        """Get a String Table's namespace, id, and entry count."""
        return _unwrap(client.call(messages.STRINGTABLE_GET_INFO, {"path": path}))

    @mcp.tool()
    def stringtable_get_entry(path: str, key: str) -> dict[str, Any]:
        """Get one String Table entry: key, source, and metadata."""
        return _unwrap(client.call(messages.STRINGTABLE_GET_ENTRY, {"path": path, "key": key}))

    @mcp.tool()
    def stringtable_set_namespace(path: str, namespace: str, save: bool = True) -> dict[str, Any]:
        """Set the namespace shared by every entry in a String Table.

        Requires Unreal Editor running; checks out the asset via Perforce when source control is enabled.
        The result reports save_requested, saved, and dirty; an unchanged namespace reports saved=false
        without checking out the asset.
        """
        return _unwrap(
            client.call(
                messages.STRINGTABLE_SET_NAMESPACE,
                {"path": path, "namespace": namespace, "save": save},
            )
        )

    @mcp.tool()
    def stringtable_set_entries(
        path: str,
        entries: list[dict[str, Any]],
        save: bool = True,
        overwrite: bool = False,
    ) -> dict[str, Any]:
        """Create or overwrite many String Table entries in one checkout/save.

        At most 1000 entries per call; more returns TooManyItems.

        entries: [{ "key": "Id", "source": "Text", "metadata": { "Comment": "..." } }, ...]
        metadata is optional per entry. Omit it to keep that key's metadata.
        overwrite: default false. When false, any existing key fails the whole request and nothing
        is written; pass true to replace existing entries.
        Any validation error leaves the table unchanged.
        The result reports ok, total, succeeded, partial, save_requested, saved, and dirty.
        """
        return _unwrap(
            client.call(
                messages.STRINGTABLE_SET_ENTRIES,
                {"path": path, "entries": entries, "save": save, "overwrite": overwrite},
            )
        )

    @mcp.tool()
    def stringtable_remove_entries(
        path: str,
        keys: list[str],
        save: bool = True,
        missing: str = "skip",
    ) -> dict[str, Any]:
        """Remove many String Table entries in one checkout/save.

        At most 1000 keys per call; more returns TooManyItems.

        missing: 'skip' (default) ignores keys that are already absent; 'error' fails the whole request.
        Any validation error leaves the table unchanged.
        The result reports ok (nothing skipped), total, succeeded, partial, save_requested, saved,
        and dirty.
        """
        return _unwrap(
            client.call(
                messages.STRINGTABLE_REMOVE_ENTRIES,
                {"path": path, "keys": keys, "save": save, "missing": missing},
            )
        )

    @mcp.tool()
    def stringtable_rename_entry(path: str, key: str, new_key: str, save: bool = True) -> dict[str, Any]:
        """Rename one entry. Copies the source string and metadata, then removes the old key.

        An existing new_key fails and leaves the table unchanged.
        """
        return _unwrap(
            client.call(
                messages.STRINGTABLE_RENAME_ENTRY,
                {"path": path, "key": key, "new_key": new_key, "save": save},
            )
        )

    @mcp.tool()
    def stringtable_find_entries(
        path: str,
        query: str = "",
        scope: str = "all",
        match: str = "contains",
        case_sensitive: bool = False,
        include_metadata: bool = False,
        offset: int = 0,
        limit: int = 50,
        max_entries: int = 10000,
        max_seconds: float = 10.0,
    ) -> dict[str, Any]:
        """Find String Table entries whose key or source matches query, or list them when empty.

        A query matches with the scan envelope below. An empty query lists every entry through
        the same scan, or, with include_metadata=true, through the legacy list shape whose rows
        add each entry's metadata and which reports total_exact=true and scanned_entries=total
        without a truncation budget. scope is all (default), key, or source.
        match is contains (default), eq, or regex; matching is case-insensitive unless
        case_sensitive is true. offset/limit page the matches (default 50, max 500).
        max_entries (default 10000) and max_seconds (default 10) bound the scan. Each match
        has key and source; the scan result includes total, total_exact, offset, limit, count,
        truncated, scanned_entries, max_entries, scan_truncated, stopped_reason, and
        elapsed_ms. total is an observed lower bound when scan_truncated is true.
        """
        if not query and include_metadata:
            listed = _unwrap(
                client.call(
                    messages.STRINGTABLE_LIST_ENTRIES,
                    {
                        "path": path,
                        "include_source": True,
                        "include_metadata": True,
                        "offset": offset,
                        "limit": limit,
                    },
                )
            )
            listed.setdefault("total_exact", True)
            listed.setdefault("scanned_entries", listed.get("total", 0))
            listed.setdefault("scan_truncated", False)
            listed.setdefault("stopped_reason", "")
            listed.setdefault("elapsed_ms", 0)
            return listed
        return _unwrap(
            client.call(
                messages.STRINGTABLE_FIND_ENTRIES,
                {
                    "path": path,
                    "query": query,
                    "scope": scope,
                    "match": match,
                    "case_sensitive": case_sensitive,
                    "offset": offset,
                    "limit": limit,
                    "max_entries": max_entries,
                    "max_seconds": max_seconds,
                },
            )
        )

    @mcp.tool()
    def stringtable_create(path: str, namespace: Optional[str] = None, save: bool = True) -> dict[str, Any]:
        """Create a String Table asset.

        path: destination such as /Game/UI/ST_Example.
        namespace: defaults to the asset name. Keys and the namespace follow String Table editor name rules.
        save: when true (default), write the uasset and then mark it for add. false leaves it dirty in memory.
        """
        params: dict[str, Any] = {"path": path, "save": save}
        if namespace is not None:
            params["namespace"] = namespace
        return _unwrap(client.call(messages.STRINGTABLE_CREATE, params))
