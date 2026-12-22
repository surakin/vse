"""Minter integration — shells out to the existing C++ asset minters.

The minters are the security boundary: they validate magic, version,
checksums, and hostile-input limits. The MCP server never writes blobs
without going through a minter first.
"""

from __future__ import annotations

import subprocess
from dataclasses import dataclass
from pathlib import Path

from .security import SecurityError


@dataclass
class MintResult:
    ok: bool
    blob_path: Path | None
    error: str | None
    stdout: str
    stderr: str


# Maps source extensions to the asset_mint subcommand.
# Verified against `asset_mint` usage output.
MINTER_COMMANDS = {
    ".skel.src": "mint-skeleton",
    ".hull.src": "mint-hull",
    ".audio.src": "mint-audio",
    ".mcol.src": "mint-mcol",
    ".script.src": "mint-script",
    ".mesh.src": "mint-mesh",
    ".anim.src": "mint-clip",
    ".tex.src": "mint-texture",
    ".hgt.src": "mint-heightmap",
    ".nav.src": "bake-nav",
    ".particles.src": "bake-particles",
    ".inst.src": "mint-instances",
    ".itree.src": "mint-instance-tree",
    ".mat.src": "mint-material",
    ".level.src": "mint-level",
}


def find_asset_mint(build_dir: Path) -> Path:
    """Locate the asset_mint binary in the build tree."""
    candidates = [
        build_dir / "tools" / "asset_mint" / "asset_mint",
        build_dir / "tools" / "asset_mint",
    ]
    for c in candidates:
        if c.exists():
            return c
    raise SecurityError(
        f"asset_mint not found in {build_dir}; build the tools first"
    )


def minter_for_source(source_path: Path) -> str:
    """Return the minter subcommand for a source file extension."""
    name = source_path.name
    for ext, cmd in MINTER_COMMANDS.items():
        if name.endswith(ext):
            return cmd
    raise SecurityError(
        f"no minter for {source_path.name}; "
        f"supported: {sorted(MINTER_COMMANDS)}"
    )


def run_minter(
    asset_mint: Path,
    source_path: Path,
    output_path: Path,
    *,
    timeout_seconds: int = 60,
) -> MintResult:
    """Run the appropriate minter on a source file.

    The minter writes to output_path only on success. On failure, nothing
    is written and the error is returned.
    """
    cmd_name = minter_for_source(source_path)
    output_path.parent.mkdir(parents=True, exist_ok=True)

    # asset_mint uses positional args: SUBCOMMAND SOURCE OUTPUT [--target=N]
    cmd = [
        str(asset_mint),
        cmd_name,
        str(source_path),
        str(output_path),
    ]

    try:
        proc = subprocess.run(
            cmd,
            capture_output=True,
            text=True,
            timeout=timeout_seconds,
        )
    except subprocess.TimeoutExpired:
        return MintResult(
            ok=False,
            blob_path=None,
            error=f"minter timed out after {timeout_seconds}s",
            stdout="",
            stderr="",
        )
    except OSError as e:
        return MintResult(
            ok=False,
            blob_path=None,
            error=f"failed to run minter: {e}",
            stdout="",
            stderr="",
        )

    if proc.returncode != 0:
        return MintResult(
            ok=False,
            blob_path=None,
            error=f"minter exited {proc.returncode}: {proc.stderr.strip()}",
            stdout=proc.stdout,
            stderr=proc.stderr,
        )

    if not output_path.exists():
        return MintResult(
            ok=False,
            blob_path=None,
            error="minter succeeded but produced no output file",
            stdout=proc.stdout,
            stderr=proc.stderr,
        )

    return MintResult(
        ok=True,
        blob_path=output_path,
        error=None,
        stdout=proc.stdout,
        stderr=proc.stderr,
    )
