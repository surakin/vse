# Visual scripting project / Day 14 — Minting a Graph and the Line Map

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 13.
**Checkpoint:** Lua target.

A graph becomes a script asset by the path every script takes.

## Tasks

- [ ] `asset_mint mint-graph SRC OUT`: check, lower, emit Lua, then the existing `mint-script` path to a `SCRP` asset; a library graph mints to a script others require. The behaviors and dependencies the blob lists come out as for hand-written Lua.
- [ ] The **line map** (decision 17): Lua line to node id (and pin, for temporaries), written beside the minted script and with `--dev-out`; its format and a reader in `script_graph`.
- [ ] Deterministic: the same graph, catalogue and tool version give the same bytes of Lua, blob and map; tested as for every minter. The tool version is part of the output where the other minters put theirs.
- [ ] A graph that fails the checker mints nothing and reports as `check-graph` does.
- [ ] `game/` and the demos are untouched: nothing depends on graphs yet.

**Done:** The three reference graphs mint to script assets and line maps, twice with identical bytes.

## Post-implementation code review

(To be filled in when the day is done.)
