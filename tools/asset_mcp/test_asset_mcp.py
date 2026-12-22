#!/usr/bin/env python3
"""Tests for the asset MCP server's security and deploy modules.

Run from the repo root: python3 tools/asset_mcp/test_asset_mcp.py
"""

from __future__ import annotations

import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent))

from asset_mcp.security import (
    SecurityError,
    validate_source_path,
    validate_blob_path,
    check_content_size,
    MAX_SOURCE_BYTES,
)
from asset_mcp.deploy import atomic_deploy, compute_hash
from asset_mcp.minter import minter_for_source
from asset_mcp.server import _blob_name_for_source


def test_security():
    """Path validation: traversal, absolute paths, extensions, symlinks."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "src"
        root.mkdir()
        (root / "effects").mkdir()
        (root / "effects" / "fire.particles.src").write_text("test")
        (root / "evil.cpp").write_text("hack")

        # Valid source path accepted.
        p = validate_source_path(root, "effects/fire.particles.src", for_write=True)
        assert p.name == "fire.particles.src"

        # Path traversal blocked.
        for bad in ["../../../etc/passwd", "effects/../../evil", "..", "a/../b"]:
            try:
                validate_source_path(root, bad, for_write=False)
                raise AssertionError(f"traversal accepted: {bad}")
            except SecurityError:
                pass

        # Absolute paths blocked.
        for bad in ["/etc/passwd", "\\etc\\passwd"]:
            try:
                validate_source_path(root, bad, for_write=False)
                raise AssertionError(f"absolute path accepted: {bad}")
            except SecurityError:
                pass

        # Denied extensions blocked for write.
        for bad in ["evil.cpp", "evil.h", "build.conf", "script.py", "output.spv"]:
            try:
                validate_source_path(root, bad, for_write=True)
                raise AssertionError(f"denied extension accepted: {bad}")
            except SecurityError:
                pass

        # Unknown extensions blocked for write.
        try:
            validate_source_path(root, "random.xyz", for_write=True)
            raise AssertionError("unknown extension accepted")
        except SecurityError:
            pass

        # Symlink escape blocked.
        outside = Path(tmp) / "outside"
        outside.mkdir()
        (outside / "secret.txt").write_text("secret")
        link = root / "link"
        try:
            link.symlink_to(outside)
            try:
                validate_source_path(root, "link/secret.txt", for_write=False)
                raise AssertionError("symlink escape accepted")
            except SecurityError:
                pass
        except OSError:
            pass  # Symlinks not supported on this platform.

        # Size cap enforced.
        try:
            check_content_size(b"x" * (MAX_SOURCE_BYTES + 1))
            raise AssertionError("oversized content accepted")
        except SecurityError:
            pass

    print("PASS: security")


def test_deploy():
    """Atomic deploy: write, replace, traversal block, no temp files, hash."""
    with tempfile.TemporaryDirectory() as tmp:
        blob_root = Path(tmp) / "blobs"
        blob_root.mkdir()

        # Normal deploy.
        data = b"FAKE_BLOB_DATA"
        r = atomic_deploy(blob_root, "effects/fire.particles", data)
        assert r.ok, r.error
        assert r.blob_path.read_bytes() == data

        # Replace.
        data2 = b"NEW_DATA"
        r2 = atomic_deploy(blob_root, "effects/fire.particles", data2)
        assert r2.ok, r2.error
        assert r2.blob_path.read_bytes() == data2

        # Traversal blocked.
        r3 = atomic_deploy(blob_root, "../../../etc/evil", b"evil")
        assert not r3.ok

        # No temp files left.
        temps = list(blob_root.rglob("*.tmp"))
        assert len(temps) == 0, f"temp files: {temps}"

    print("PASS: deploy")


def test_hash_vectors():
    """SHA-256 truncated to 128 bits, matching the engine's test vectors."""
    vectors = [
        (b"", "e3b0c44298fc1c149afbf4c8996fb924"),
        (b"abc", "ba7816bf8f01cfea414140de5dae2223"),
        (b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039"),
        (b"a" * 1_000_000, "cdc76e5c9914fb9281a1c7e284d73e67"),
    ]
    for data, expected in vectors:
        got = compute_hash(data)
        assert got == expected, f"hash mismatch: {got} != {expected}"

    print("PASS: hash vectors (match engine)")


def test_blob_names():
    """Source path → blob path mapping."""
    cases = [
        ("effects/fire.particles.src", "effects/fire.particles"),
        ("levels/main.nav.src", "levels/main.nav"),
        ("shaders/particle.slang", "shaders/particle.spv"),
        ("materials/brick.mat.src", "materials/brick.mat"),
        ("meshes/rock.mesh.src", "meshes/rock.mesh"),
        ("textures/wall.tex.src", "textures/wall.tex"),
        ("scripts/ai.lua", "scripts/ai.lua"),
        ("fire.particles.src", "fire.particles"),
    ]
    for src, expected in cases:
        got = _blob_name_for_source(src)
        assert got == expected, f"{src}: got {got}, expected {expected}"

    print("PASS: blob names")


def test_minter_mapping():
    """Source extension → minter subcommand (verified against asset_mint --help)."""
    cases = [
        ("fire.particles.src", "bake-particles"),
        ("main.nav.src", "bake-nav"),
        ("rock.mesh.src", "mint-mesh"),
        ("brick.mat.src", "mint-material"),
        ("wall.tex.src", "mint-texture"),
        ("sound.audio.src", "mint-audio"),
        ("level.level.src", "mint-level"),
        ("character.skel.src", "mint-skeleton"),
        ("collider.hull.src", "mint-hull"),
        ("anim.anim.src", "mint-clip"),
        ("terrain.hgt.src", "mint-heightmap"),
        ("script.script.src", "mint-script"),
        ("instances.inst.src", "mint-instances"),
        ("tree.itree.src", "mint-instance-tree"),
        ("collision.mcol.src", "mint-mcol"),
    ]
    for name, expected in cases:
        got = minter_for_source(Path(name))
        assert got == expected, f"{name}: got {got}, expected {expected}"

    print("PASS: minter mapping")


if __name__ == "__main__":
    test_security()
    test_deploy()
    test_hash_vectors()
    test_blob_names()
    test_minter_mapping()
    print("\nAll tests passed.")
