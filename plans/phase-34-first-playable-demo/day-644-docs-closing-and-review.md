# Phase 34 / Day 644 — Documentation, Tutorial, Closing Runs and Review

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 643.

Close the phase.

## Tasks

- [x] A guide page on how the game is put together (layout, assets, the engine pieces it uses) and a tutorial for them; glossary and indexes; `scripts/test-phase.sh --all -L docs`.
- [x] What the game taught about the engine goes into the plans it belongs to, above all `plans/phase-35-editor.md` (project template, asset manager, UI).
- [x] `scripts/test-phase.sh --all --flavor all`, with the final line recorded.
- [x] The uncapped end-of-phase review (`/code-review high --max-findings all`) over the phase's whole diff.
- [x] `PLAN.md`, the phase file, `STATUS.md` and `KNOWN-ISSUES.md` updated.

**Done:** The full run and the review are recorded.

Done on Linux on 2026-12-25, ahead of Days 642 (Windows) and 643 (macOS) at the user's request. Days 642 and 643 were done the same day, which completes the phase.

## What was done

- Guide page `docs/guide/game.md`, tutorial `docs/tutorials/a-game-with-two-views.md` (its program compiles in `docs_samples`), glossary, both indexes and find-your-way; `docs/guide/storage.md` for the keyed load.
- The lessons for the editor are in `plans/phase-35-editor.md`, "What the rest of the game showed".
- Closing run (Linux): `scripts/test-phase.sh --all --flavor all`: `ran 15278 of 15278 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included)`, 15083 passed, 193 skipped, 2 failed (`Spike 1: a renderer on a window's device ...` and `engine_c_scene`, window tests beside the others), both passing run again alone. `-L docs`: `ran 13 of 5819`, all passed. Windows and macOS: not run.
- Run again the same day with `8b413aa8` and `15401dad` (from the Windows PC and the Mac) in the tree: `ran 15278 of 15278`, 15081 passed, 193 skipped, 4 failed (window tests in plain and asan), all passing run again alone; `-L docs` 13 of 13.

## Post-implementation code review

`/code-review high --max-findings all` over `535b273d..HEAD`, the whole phase (2026-12-25): 8 findings. It read the code and ran nothing; the tests, the docs and the moved demos were not read line by line.

Fixed (the first three with tests that fail without the fix):

1. With `--scripts`, edited Lua stopped running after a restart or a load: a new world now applies the folder's texts.
2. A load of selected keys could mix two saves of another process: `Store::GetMany`, one read transaction in the SQL store.
3. A joint snapshot naming an entity or a joint twice left a joint nothing could remove: refused.
4. A restart in first person kept the old view direction.
5. F9 and F11 had conditions for menus that could never apply, since a menu takes the keys: they are plainly keys of play, and the README says so.
6. After a physics restore a new body could be reported as a removed character: the removed ones are forgotten.
7. The journal-mode error names both causes.

Declined, in `KNOWN-ISSUES.md`: 8, `UiLayer` runs a UI frame per input event (not measured).
