"""Locate the Unreal project that hosts this plugin.

The plugin normally lives in ``<Project>/Plugins/UnrealMCP``, so the project root is the
nearest ancestor directory that contains a ``*.uproject`` file. When the plugin is installed
somewhere else (for example ``Engine/Plugins``), set ``UNREALMCP_PROJECT_DIR`` to the project
directory that the editor has open.
"""

from __future__ import annotations

import os
from functools import lru_cache
from pathlib import Path

PROJECT_DIR_ENV = "UNREALMCP_PROJECT_DIR"


def _uproject_files(directory: Path) -> list[Path]:
    try:
        return sorted(directory.glob("*.uproject"))
    except OSError:
        return []


@lru_cache(maxsize=1)
def _resolve_project_dir() -> Path:
    override = os.environ.get(PROJECT_DIR_ENV, "").strip()
    if override:
        candidate = Path(override).expanduser().resolve()
        if _uproject_files(candidate):
            return candidate
        raise RuntimeError(
            f"{PROJECT_DIR_ENV}={override!r} does not contain a .uproject file"
        )

    start = Path(__file__).resolve()
    for parent in start.parents:
        if _uproject_files(parent):
            return parent
    raise RuntimeError(
        f"Unreal project not found above {start}. Install the plugin under "
        f"<Project>/Plugins/UnrealMCP or set {PROJECT_DIR_ENV} to the project directory."
    )


def project_dir() -> Path:
    """Directory that contains the ``.uproject`` file."""
    return _resolve_project_dir()


def project_name() -> str:
    """Project name, which is also the stem of the editor log file (``<Name>.log``)."""
    return _uproject_files(project_dir())[0].stem


def editor_log_name() -> str:
    return f"{project_name()}.log"


def saved_dir() -> Path:
    return project_dir() / "Saved"


def relative_to_saved(path: Path) -> str:
    """Render a path relative to Saved when it lives there, else keep it absolute."""
    try:
        return path.resolve().relative_to(saved_dir().resolve()).as_posix()
    except ValueError:
        return str(path)


def plugin_dir() -> Path:
    """Plugin root: ``Python/src/unrealmcp/paths.py`` is three levels below it."""
    return Path(__file__).resolve().parents[3]
