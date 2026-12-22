#!/usr/bin/env python3
"""Asset MCP server for Visual Storm Engine.

Exposes MCP tools for an LLM to read, write, mint, and deploy game asset
source files. The C++ minters remain the security boundary — no blob is
written without passing through a minter first.

Usage:
    python3 -m tools.asset_mcp.server \
        --source-root assets/src \
        --blob-root build/vse-linux/assets \
        --build-dir build/vse-linux

The server speaks MCP over stdio. Configure it in your MCP client:

    {
      "mcpServers": {
        "vse-assets": {
          "command": "python3",
          "args": ["-m", "tools.asset_mcp.server",
                   "--source-root", "assets/src",
                   "--blob-root", "build/vse-linux/assets",
                   "--build-dir", "build/vse-linux"]
        }
      }
    }
"""

from __future__ import annotations

import argparse
import asyncio
import json
import sys
import tempfile
from pathlib import Path

from mcp.server.mcpserver import MCPServer

from .security import (
    SecurityError,
    check_content_size,
    check_source_size,
    validate_source_path,
)
from .minter import find_asset_mint, run_minter, MintResult
from .deploy import atomic_deploy, deploy_minted_file, compute_hash
from .image_import import import_image as do_import_image, ImportResult


# ---------------------------------------------------------------------------
# Server state (configured at startup)
# ---------------------------------------------------------------------------

class Config:
    source_root: Path
    blob_root: Path
    build_dir: Path
    import_root: Path | None
    asset_mint: Path | None


config = Config()


def _init_config(source_root: Path, blob_root: Path, build_dir: Path, import_root: Path | None = None) -> None:
    config.source_root = source_root.resolve()
    config.blob_root = blob_root.resolve()
    config.build_dir = build_dir.resolve()
    config.import_root = import_root.resolve() if import_root else None
    try:
        config.asset_mint = find_asset_mint(config.build_dir)
    except SecurityError:
        config.asset_mint = None


# ---------------------------------------------------------------------------
# MCP server
# ---------------------------------------------------------------------------

server = MCPServer(
    name="vse-asset-mcp",
    title="VSE Asset Pipeline",
    description=(
        "Read, write, mint, and deploy Visual Storm Engine asset sources. "
        "All blobs are produced by the engine's own minters — the MCP server "
        "never writes blob bytes directly."
    ),
    version="0.1.0",
)


# ---------------------------------------------------------------------------
# Tools
# ---------------------------------------------------------------------------

@server.tool()
def list_sources(subdirectory: str = "") -> str:
    """List asset source files under the source root.

    Args:
        subdirectory: Optional subdirectory within the source root to list.
    """
    try:
        root = validate_source_path(config.source_root, subdirectory or ".", for_write=False)
    except SecurityError as e:
        return json.dumps({"error": str(e)})

    if not root.is_dir():
        return json.dumps({"error": f"not a directory: {subdirectory}"})

    entries = []
    for p in sorted(root.rglob("*")):
        if p.is_file():
            rel = p.relative_to(config.source_root)
            entries.append({
                "path": str(rel),
                "size": p.stat().st_size,
            })
    return json.dumps({"sources": entries, "count": len(entries)})


@server.tool()
def read_source(path: str) -> str:
    """Read an asset source file.

    Args:
        path: Path relative to the source root (e.g. "effects/fire.particles.src").
    """
    try:
        resolved = validate_source_path(config.source_root, path, for_write=False)
        check_source_size(resolved)
        content = resolved.read_text(encoding="utf-8")
    except SecurityError as e:
        return json.dumps({"error": str(e)})
    except OSError as e:
        return json.dumps({"error": f"read failed: {e}"})

    return json.dumps({
        "path": path,
        "content": content,
        "size": len(content.encode("utf-8")),
        "hash": compute_hash(content.encode("utf-8")),
    })


@server.tool()
def write_source(path: str, content: str) -> str:
    """Write or modify an asset source file.

    The extension must be in the source allowlist (.particles.src, .nav,
    .slang, .material.src, .lua, etc.). Engine source files (.cpp, .h),
    build files, and generated outputs are always refused.

    Args:
        path: Path relative to the source root.
        content: The full file content (UTF-8 text).
    """
    try:
        resolved = validate_source_path(config.source_root, path, for_write=True)
        data = content.encode("utf-8")
        check_content_size(data)
    except SecurityError as e:
        return json.dumps({"error": str(e)})

    try:
        resolved.parent.mkdir(parents=True, exist_ok=True)
        resolved.write_bytes(data)
    except OSError as e:
        return json.dumps({"error": f"write failed: {e}"})

    return json.dumps({
        "ok": True,
        "path": path,
        "size": len(data),
        "hash": compute_hash(data),
    })


@server.tool()
def mint(path: str) -> str:
    """Run the appropriate minter on a source file and validate the result.

    The minter checks magic, version, checksums, and hostile-input limits.
    Nothing is deployed — this only validates that the source mints cleanly.

    Args:
        path: Source file path relative to the source root.
    """
    if config.asset_mint is None:
        return json.dumps({
            "error": "asset_mint binary not found; build the tools first",
        })

    try:
        resolved = validate_source_path(config.source_root, path, for_write=False)
    except SecurityError as e:
        return json.dumps({"error": str(e)})

    if not resolved.exists():
        return json.dumps({"error": f"source not found: {path}"})

    # Mint to a temp file — we only want to validate, not deploy.
    with tempfile.TemporaryDirectory() as tmpdir:
        out = Path(tmpdir) / "output.blob"
        result = run_minter(config.asset_mint, resolved, out)

        if not result.ok:
            return json.dumps({
                "ok": False,
                "path": path,
                "error": result.error,
                "stderr": result.stderr,
            })

        blob_size = out.stat().st_size if out.exists() else 0
        blob_hash = compute_hash(out.read_bytes()) if out.exists() else None

    return json.dumps({
        "ok": True,
        "path": path,
        "blob_size": blob_size,
        "blob_hash": blob_hash,
        "minter_stdout": result.stdout,
    })


@server.tool()
def deploy(path: str) -> str:
    """Mint a source file and atomically deploy the blob to the backend directory.

    The running editor's FilesystemBackend::Watch() detects the new blob on
    its next rescan, and ResourceManager::PollChanges() hot-reloads it.

    The write is atomic (temp file + rename), so the editor only ever sees
    complete blobs. If the minter rejects the source, nothing is deployed.

    Args:
        path: Source file path relative to the source root. The blob is
              deployed to the same relative path under the blob root,
              with the source extension stripped (e.g. "fire.particles.src"
              deploys to "fire.particles").
    """
    if config.asset_mint is None:
        return json.dumps({
            "error": "asset_mint binary not found; build the tools first",
        })

    try:
        resolved = validate_source_path(config.source_root, path, for_write=False)
    except SecurityError as e:
        return json.dumps({"error": str(e)})

    if not resolved.exists():
        return json.dumps({"error": f"source not found: {path}"})

    # Determine the blob output name: strip the source extension.
    blob_relative = _blob_name_for_source(path)

    with tempfile.TemporaryDirectory() as tmpdir:
        minted = Path(tmpdir) / "minted.blob"
        result = run_minter(config.asset_mint, resolved, minted)

        if not result.ok:
            return json.dumps({
                "ok": False,
                "path": path,
                "stage": "mint",
                "error": result.error,
                "stderr": result.stderr,
            })

        deploy_result = deploy_minted_file(config.blob_root, blob_relative, minted)

    if not deploy_result.ok:
        return json.dumps({
            "ok": False,
            "path": path,
            "stage": "deploy",
            "error": deploy_result.error,
        })

    return json.dumps({
        "ok": True,
        "source": path,
        "blob": blob_relative,
        "blob_hash": deploy_result.content_hash,
        "blob_size": deploy_result.size,
        "message": (
            "Deployed. The editor will hot-reload on its next PollChanges()."
        ),
    })


@server.tool()
def deploy_blob(path: str, blob_base64: str) -> str:
    """Deploy a pre-minted blob. WARNING: bypasses the minter.

    This tool is disabled by default. It exists for testing the hot-reload
    path without a minter round-trip. Do not expose it to untrusted LLMs.

    Args:
        path: Blob path relative to the blob root.
        blob_base64: Base64-encoded blob bytes.
    """
    return json.dumps({
        "error": "deploy_blob is disabled — all blobs must go through a minter",
    })


@server.tool()
def import_image(image_path: str, output_path: str, srgb: bool = True) -> str:
    """Import a PNG/JPEG image and convert it to the engine's RAW1 texture format.

    Reads an image from the import directory, decodes it to RGBA pixels,
    writes a .raw binary and .tex.src source file. Then optionally mint
    and deploy with the mint/deploy tools.

    Args:
        image_path: Image file path relative to the import root (e.g. "brick_wall.png").
        output_path: Output base path relative to the source root
                     (e.g. "textures/brick_wall" produces .raw and .tex.src).
        srgb: Whether the texture is in sRGB color space (default true).
    """
    if config.import_root is None:
        return json.dumps({
            "error": "no import root configured; start the server with --import-root",
        })

    result = do_import_image(
        config.import_root,
        config.source_root,
        image_path,
        output_path,
        srgb=srgb,
    )

    if not result.ok:
        return json.dumps({
            "ok": False,
            "error": result.error,
        })

    return json.dumps({
        "ok": True,
        "image": image_path,
        "raw": str(result.raw_path.relative_to(config.source_root)),
        "src": str(result.src_path.relative_to(config.source_root)),
        "width": result.width,
        "height": result.height,
        "message": "Imported. Use mint or deploy on the .tex.src to build the texture blob.",
    })


@server.tool()
def server_status() -> str:
    """Report the MCP server configuration and minter availability."""
    return json.dumps({
        "source_root": str(config.source_root),
        "blob_root": str(config.blob_root),
        "build_dir": str(config.build_dir),
        "import_root": str(config.import_root) if config.import_root else None,
        "asset_mint": str(config.asset_mint) if config.asset_mint else None,
        "asset_mint_available": config.asset_mint is not None,
    })


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _blob_name_for_source(source_relative: str) -> str:
    """Map a source path to its blob output path.

    "effects/fire.particles.src" → "effects/fire.particles"
    "levels/main.nav.src"        → "levels/main.nav"
    "shaders/particle.slang"     → "shaders/particle.spv"
    "meshes/rock.mesh.src"       → "meshes/rock.mesh"
    """
    p = Path(source_relative)
    name = p.name

    # Source extension → blob extension.
    # .slang is compiled by shader_mint (separate tool), not asset_mint.
    mapping = {
        ".skel.src": ".skel",
        ".hull.src": ".hull",
        ".audio.src": ".audio",
        ".mcol.src": ".mcol",
        ".script.src": ".script",
        ".mesh.src": ".mesh",
        ".anim.src": ".anim",
        ".tex.src": ".tex",
        ".hgt.src": ".hgt",
        ".nav.src": ".nav",
        ".particles.src": ".particles",
        ".inst.src": ".inst",
        ".itree.src": ".itree",
        ".mat.src": ".mat",
        ".level.src": ".level",
        ".slang": ".spv",
    }
    for src_ext, blob_ext in mapping.items():
        if name.endswith(src_ext):
            blob_name = name[: -len(src_ext)] + blob_ext
            return str(p.parent / blob_name) if str(p.parent) != "." else blob_name

    # .lua scripts are copied as-is (minted by mint-script with .script.src).
    return source_relative


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def main() -> None:
    parser = argparse.ArgumentParser(
        description="VSE Asset MCP Server",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    parser.add_argument(
        "--source-root",
        type=Path,
        required=True,
        help="Root directory for asset source files (read/write scope)",
    )
    parser.add_argument(
        "--blob-root",
        type=Path,
        required=True,
        help="Root directory the editor's FilesystemBackend watches for blobs",
    )
    parser.add_argument(
        "--build-dir",
        type=Path,
        required=True,
        help="Build tree containing the asset_mint binary",
    )
    parser.add_argument(
        "--import-root",
        type=Path,
        default=None,
        help="Directory to read source images (PNG/JPEG) from for import_image",
    )
    args = parser.parse_args()

    _init_config(args.source_root, args.blob_root, args.build_dir, args.import_root)

    # Sanity: source root must exist.
    if not config.source_root.is_dir():
        print(f"error: source root not a directory: {config.source_root}", file=sys.stderr)
        sys.exit(1)

    # Blob root is created on demand by deploy.
    config.blob_root.mkdir(parents=True, exist_ok=True)

    asyncio.run(server.run_stdio_async())


if __name__ == "__main__":
    main()
