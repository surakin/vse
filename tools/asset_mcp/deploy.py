"""Atomic blob deployment to the filesystem backend directory.

Writes go to a temp file in the same directory, then rename(2) onto the
target. The running editor's FilesystemBackend::Watch() rescans and only
ever sees complete files — a partial write is never visible.
"""

from __future__ import annotations

import hashlib
import os
import tempfile
from dataclasses import dataclass
from pathlib import Path

from .security import MAX_BLOB_BYTES, SecurityError, validate_blob_path


@dataclass
class DeployResult:
    ok: bool
    blob_path: Path | None
    content_hash: str | None
    size: int
    error: str | None


def compute_hash(data: bytes) -> str:
    """SHA-256 truncated to 16 bytes, matching the engine's ContentHash."""
    digest = hashlib.sha256(data).digest()
    return digest[:16].hex()


def atomic_deploy(
    blob_root: Path,
    relative_path: str,
    blob_data: bytes,
) -> DeployResult:
    """Atomically write a minted blob into the backend directory.

    The write goes to a temporary file in the same directory, then is
    renamed onto the target. FilesystemBackend::Watch() only ever sees
    the complete file.
    """
    if len(blob_data) > MAX_BLOB_BYTES:
        return DeployResult(
            ok=False,
            blob_path=None,
            content_hash=None,
            size=len(blob_data),
            error=f"blob too large: {len(blob_data)} > {MAX_BLOB_BYTES}",
        )

    try:
        target = validate_blob_path(blob_root, relative_path)
    except SecurityError as e:
        return DeployResult(
            ok=False, blob_path=None, content_hash=None,
            size=len(blob_data), error=str(e),
        )

    target.parent.mkdir(parents=True, exist_ok=True)
    content_hash = compute_hash(blob_data)

    # Write to a temp file in the same directory (same filesystem, so
    # rename is atomic), then rename onto the target.
    fd, tmp_path = tempfile.mkstemp(
        dir=str(target.parent),
        prefix=f".{target.name}.",
        suffix=".tmp",
    )
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(blob_data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_path, str(target))
    except OSError as e:
        try:
            os.unlink(tmp_path)
        except OSError:
            pass
        return DeployResult(
            ok=False, blob_path=None, content_hash=None,
            size=len(blob_data), error=f"deploy failed: {e}",
        )

    return DeployResult(
        ok=True,
        blob_path=target,
        content_hash=content_hash,
        size=len(blob_data),
        error=None,
    )


def deploy_minted_file(
    blob_root: Path,
    relative_path: str,
    minted_file: Path,
) -> DeployResult:
    """Deploy a file produced by a minter into the backend directory."""
    try:
        data = minted_file.read_bytes()
    except OSError as e:
        return DeployResult(
            ok=False, blob_path=None, content_hash=None,
            size=0, error=f"cannot read minted file: {e}",
        )
    return atomic_deploy(blob_root, relative_path, data)
