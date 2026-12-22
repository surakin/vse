"""Path validation and security guardrails for the asset MCP server.

All paths must resolve inside the configured source or blob directory.
No path traversal, no symlink escapes, extension allowlist enforced.
"""

from __future__ import annotations

import os
from pathlib import Path

# Asset source extensions the MCP server may read/write.
# Verified against asset_mint usage output.
# NOTE: .raw is deliberately excluded — it is binary and must only be
# written by import_image (which uses write_bytes), never by write_source
# (which writes UTF-8 text).
SOURCE_EXTENSIONS = frozenset({
    ".skel.src",
    ".hull.src",
    ".audio.src",
    ".mcol.src",
    ".script.src",
    ".mesh.src",
    ".anim.src",
    ".tex.src",
    ".hgt.src",
    ".nav.src",
    ".particles.src",
    ".inst.src",
    ".itree.src",
    ".mat.src",
    ".level.src",
    ".slang",
    ".lua",
})

# Extensions that must never be writable through MCP.
DENIED_EXTENSIONS = frozenset({
    ".cpp", ".h", ".hpp", ".c", ".cc",
    ".conf", ".cmake", ".txt", ".md",
    ".py", ".sh", ".ps1",
    ".spv", ".inc",  # generated/minted outputs
})

# Maximum source file size (1 MB — generous for text assets).
MAX_SOURCE_BYTES = 1024 * 1024

# Maximum blob size for deploy (64 MB).
MAX_BLOB_BYTES = 64 * 1024 * 1024


class SecurityError(Exception):
    """Raised when a path or operation violates a security rule."""


def _resolve_inside(root: Path, candidate: Path) -> Path:
    """Resolve *candidate* and verify it stays inside *root*.

    Handles symlinks: the resolved path must still be under root.
    """
    root_resolved = root.resolve()
    resolved = candidate.resolve()
    try:
        resolved.relative_to(root_resolved)
    except ValueError:
        raise SecurityError(
            f"path escapes root: {candidate} resolves outside {root}"
        )
    return resolved


def validate_source_path(root: Path, relative: str, *, for_write: bool) -> Path:
    """Validate a source file path relative to the source root.

    Returns the absolute resolved path. Raises SecurityError on violation.
    """
    if not relative or relative.startswith("/") or relative.startswith("\\"):
        raise SecurityError(f"absolute paths not allowed: {relative!r}")

    # Reject obvious traversal before resolution.
    parts = Path(relative).parts
    if ".." in parts:
        raise SecurityError(f"path traversal denied: {relative!r}")

    candidate = root / relative
    resolved = _resolve_inside(root, candidate)

    # Extension check.
    suffix = _full_suffix(resolved)
    if suffix in DENIED_EXTENSIONS:
        raise SecurityError(f"extension denied: {suffix}")
    if for_write and suffix not in SOURCE_EXTENSIONS:
        raise SecurityError(
            f"extension {suffix!r} not in source allowlist; "
            f"allowed: {sorted(SOURCE_EXTENSIONS)}"
        )

    # For writes, the parent directory must exist or be creatable inside root.
    if for_write:
        parent = resolved.parent
        _resolve_inside(root, parent)

    return resolved


def validate_blob_path(blob_root: Path, relative: str) -> Path:
    """Validate a minted blob output path relative to the blob directory."""
    if not relative or relative.startswith("/") or relative.startswith("\\"):
        raise SecurityError(f"absolute paths not allowed: {relative!r}")

    parts = Path(relative).parts
    if ".." in parts:
        raise SecurityError(f"path traversal denied: {relative!r}")

    candidate = blob_root / relative
    resolved = _resolve_inside(blob_root, candidate)
    _resolve_inside(blob_root, resolved.parent)
    return resolved


def _full_suffix(path: Path) -> str:
    """Return the full suffix, handling compound extensions like .particles.src."""
    name = path.name
    # Handle compound extensions: .particles.src, .material.src, etc.
    for ext in SOURCE_EXTENSIONS | DENIED_EXTENSIONS:
        if name.endswith(ext):
            return ext
    return path.suffix


def check_source_size(path: Path) -> None:
    """Refuse source files over the size cap."""
    if path.exists() and path.stat().st_size > MAX_SOURCE_BYTES:
        raise SecurityError(
            f"source file too large: {path.stat().st_size} > {MAX_SOURCE_BYTES}"
        )


def check_content_size(content: bytes) -> None:
    """Refuse content over the size cap before writing."""
    if len(content) > MAX_SOURCE_BYTES:
        raise SecurityError(
            f"content too large: {len(content)} > {MAX_SOURCE_BYTES}"
        )
