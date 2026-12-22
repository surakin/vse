# Asset MCP Server

An [MCP](https://modelcontextprotocol.io) server that lets an LLM read, write,
mint, and deploy Visual Storm Engine asset sources, with hot-reload into a
running editor.

## Architecture

```
LLM ←→ MCP server (this tool) ←→ C++ minters (asset_mint) ←→ blob directory
                                                                    │
                                          FilesystemBackend::Watch() │
                                                                    ▼
                             ResourceManager::PollChanges() → hot-reload
```

The **C++ minters are the security boundary**. The MCP server never writes blob
bytes directly — every deploy goes through a minter that validates magic,
version, checksums, and hostile-input limits. The engine runtime is untouched.

## Tools

| Tool | Description |
|------|-------------|
| `list_sources` | Enumerate asset source files |
| `read_source` | Read a source file (path-validated) |
| `write_source` | Write a source file (extension allowlist, size cap) |
| `import_image` | Convert PNG/JPEG to RAW1 + .tex.src for the texture pipeline |
| `mint` | Run the minter to validate a source (no deploy) |
| `deploy` | Mint + atomically write blob to the backend directory |
| `server_status` | Report configuration and minter availability |

## Image Import

The `import_image` tool bridges the gap between image generation (Work mode)
and the engine's texture pipeline (which only accepts RAW1 binary):

```
Work mode generates PNG → saves to import root
  → MCP import_image() → PIL decodes → RAW1 binary + .tex.src
  → mint/deploy → texture blob → hot-reload
```

Requires `--import-root` and PIL/Pillow (`pip install Pillow`).

## Security

- **Path validation**: all paths must resolve inside the configured roots; no
  `..`, no absolute paths, no symlink escapes.
- **Extension allowlist**: only asset source extensions are writable
  (`.particles.src`, `.nav`, `.slang`, `.material.src`, `.lua`, ...). Engine
  source (`.cpp`, `.h`), build files, and generated outputs are always refused.
- **Size caps**: 1 MB source files, 64 MB blobs.
- **Atomic deploy**: blobs are written to a temp file and renamed, so the
  editor's `Watch()` only ever sees complete files.
- **Minter gate**: a source that fails minting is never deployed.
- **Atomic reload**: the engine's `PollChanges()` keeps the old version loaded
  if the new blob fails validation.

## Usage

```bash
python3 -m tools.asset_mcp.server \
    --source-root assets/src \
    --blob-root build/vse-linux/assets \
    --build-dir build/vse-linux
```

MCP client configuration:

```json
{
  "mcpServers": {
    "vse-assets": {
      "command": "python3",
      "args": [
        "-m", "tools.asset_mcp.server",
        "--source-root", "assets/src",
        "--blob-root", "build/vse-linux/assets",
        "--build-dir", "build/vse-linux"
      ],
      "cwd": "/path/to/vse/checkout"
    }
  }
}
```

## Requirements

- Python 3.10+
- `mcp` SDK 2.x (`pip install mcp`)
- The engine's `asset_mint` binary (built by `vsebuild build`)

## Status

Prototype. The MCP server is a thin orchestration layer — path validation,
minter invocation, atomic deploy. The security-critical validation lives in
the C++ minters, exactly as it does for human-authored assets.
