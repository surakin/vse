# Phase 35 / Day 648 — Minting from a Project

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 647.
**Checkpoint:** Projects.

`asset_mint` and the editor share one project code.

## Tasks

- [ ] Move `tools/asset_mint/project.*` and the commands over it (mint, copy, rename, move, delete, refs, import) into a module both link.
- [ ] `asset_mint` takes the project file; `assets.project` files still work or are converted by a command.
- [ ] Minted output is byte-identical to before (the determinism tests).

**Done:** The minter's tests pass and `game/` mints the same pak through the new module.

## Post-implementation code review

(To be filled in when the day is done.)
