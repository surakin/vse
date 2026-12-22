"""Image import — convert PNG/JPEG to the engine's RAW1 texture format.

The engine's texture minter only accepts RAW1 (RGBA8) and RAWH (RGBA16F)
binary files. This module decodes common image formats via PIL and writes
the RAW1 binary plus a .tex.src source file, so the existing minter can
process them without modification.

RAW1 header layout (24 bytes, from tools/asset_mint/texture_source.cpp):
  [0:4]   magic: 'R', 'A', 'W', '1'
  [4:8]   width  (u32, little-endian)
  [8:12]  height (u32, little-endian)
  [12:20] id     (u64, little-endian)
  [20:24] reserved (u32, zero)
  [24:]   pixel data: width * height * 4 bytes (RGBA8, row-major)
"""

from __future__ import annotations

import struct
from dataclasses import dataclass
from pathlib import Path

from PIL import Image

from .security import SecurityError, _resolve_inside, validate_source_path


def _validate_binary_output(source_root: Path, relative: str) -> Path:
    """Validate a binary output path (.raw files).

    Unlike validate_source_path, this doesn't check the extension allowlist
    since .raw is binary and written only by import_image.
    """
    if not relative or relative.startswith(("/", "\\")):
        raise SecurityError(f"absolute path denied: {relative}")
    if ".." in Path(relative).parts:
        raise SecurityError(f"traversal denied: {relative}")
    candidate = source_root / relative
    resolved = _resolve_inside(source_root, candidate)
    _resolve_inside(source_root, resolved.parent)
    return resolved

# Maximum texture dimension (matches the engine's kMaxTextureSize).
MAX_TEXTURE_SIZE = 16384

# Maximum import file size (32 MB — generous for source images).
MAX_IMPORT_BYTES = 32 * 1024 * 1024

# Supported input formats.
SUPPORTED_FORMATS = frozenset({".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tga"})


@dataclass
class ImportResult:
    ok: bool
    raw_path: Path | None
    src_path: Path | None
    width: int
    height: int
    error: str | None


def generate_texture_id(name: str) -> int:
    """Generate a deterministic 64-bit texture ID from a name.

    Uses FNV-1a 64-bit hash of the lowercase filename (without extension).
    The engine uses explicit ids in source files; this provides stable,
    collision-resistant ids for MCP-created textures.
    """
    h = 0xCBF29CE484222325
    for b in name.lower().encode("utf-8"):
        h ^= b
        h = (h * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    # Ensure the id is non-zero (zero is invalid in the engine).
    return h if h != 0 else 1


def write_raw1(path: Path, width: int, height: int, rgba: bytes, texture_id: int) -> None:
    """Write pixel data in the engine's RAW1 format."""
    if width <= 0 or height <= 0 or width > MAX_TEXTURE_SIZE or height > MAX_TEXTURE_SIZE:
        raise SecurityError(
            f"dimensions {width}x{height} outside 1..{MAX_TEXTURE_SIZE}"
        )
    expected = width * height * 4
    if len(rgba) != expected:
        raise SecurityError(
            f"pixel data size {len(rgba)} != {width}x{height}x4 = {expected}"
        )

    header = (
        b"RAW1"
        + struct.pack("<I", width)       # width at offset 4
        + struct.pack("<I", height)      # height at offset 8
        + struct.pack("<Q", texture_id)  # id at offset 12
        + struct.pack("<I", 0)           # reserved at offset 20
    )
    assert len(header) == 24, f"header is {len(header)} bytes, expected 24"

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + rgba)


def import_image(
    import_root: Path,
    source_root: Path,
    image_relative: str,
    output_relative: str,
    *,
    srgb: bool = True,
    mips: str = "full",
) -> ImportResult:
    """Import an image file and produce RAW1 + .tex.src for the engine.

    Args:
        import_root: Directory where source images (PNG/JPEG) are read from.
        source_root: Directory where .raw and .tex.src files are written.
        image_relative: Path to the image relative to import_root.
        output_relative: Base path for outputs relative to source_root
                         (e.g. "textures/brick" produces textures/brick.raw
                         and textures/brick.tex.src).
        srgb: Whether the texture is in sRGB space.
        mips: Mip generation mode ("full", "none", or a count).
    """
    # Validate the import path.
    if not image_relative or image_relative.startswith(("/", "\\")):
        return ImportResult(False, None, None, 0, 0, f"absolute path denied: {image_relative}")
    if ".." in Path(image_relative).parts:
        return ImportResult(False, None, None, 0, 0, f"traversal denied: {image_relative}")

    ext = Path(image_relative).suffix.lower()
    if ext not in SUPPORTED_FORMATS:
        return ImportResult(
            False, None, None, 0, 0,
            f"format {ext} not supported; allowed: {sorted(SUPPORTED_FORMATS)}",
        )

    image_path = (import_root / image_relative).resolve()
    try:
        image_path.relative_to(import_root.resolve())
    except ValueError:
        return ImportResult(False, None, None, 0, 0, "image path escapes import root")

    if not image_path.exists():
        return ImportResult(False, None, None, 0, 0, f"image not found: {image_relative}")

    if image_path.stat().st_size > MAX_IMPORT_BYTES:
        return ImportResult(False, None, None, 0, 0, "image file too large")

    # Validate output paths. .raw uses binary validation (no extension check),
    # .tex.src uses the standard source validation.
    try:
        raw_path = _validate_binary_output(source_root, output_relative + ".raw")
        src_path = validate_source_path(source_root, output_relative + ".tex.src", for_write=True)
    except SecurityError as e:
        return ImportResult(False, None, None, 0, 0, str(e))

    # Decode the image.
    try:
        img = Image.open(image_path)
        img = img.convert("RGBA")
    except Exception as e:
        return ImportResult(False, None, None, 0, 0, f"decode failed: {e}")

    width, height = img.size
    if width > MAX_TEXTURE_SIZE or height > MAX_TEXTURE_SIZE:
        return ImportResult(
            False, None, None, width, height,
            f"dimensions {width}x{height} exceed max {MAX_TEXTURE_SIZE}",
        )

    rgba = img.tobytes()

    # Generate a deterministic texture ID from the output name.
    texture_id = generate_texture_id(Path(output_relative).name)

    # Write RAW1 binary.
    try:
        write_raw1(raw_path, width, height, rgba, texture_id)
    except (SecurityError, OSError) as e:
        return ImportResult(False, None, None, width, height, f"RAW1 write failed: {e}")

    # Write .tex.src. The source filename is relative to the .tex.src location.
    raw_name = raw_path.name
    tex_src = (
        f"id {texture_id:016x}\n"
        f"source {raw_name}\n"
        f"format rgba8\n"
        f"srgb {'true' if srgb else 'false'}\n"
        f"mips {mips}\n"
    )
    try:
        src_path.parent.mkdir(parents=True, exist_ok=True)
        src_path.write_text(tex_src, encoding="utf-8")
    except OSError as e:
        return ImportResult(False, None, None, width, height, f"src write failed: {e}")

    return ImportResult(True, raw_path, src_path, width, height, None)
