# Phase 34 / Day 633 — First-Person View and the Switch

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 632.

The same game from the player's eyes, switchable while playing.

## Tasks

- [x] First-person camera and controls with mouse look; the body hidden, a weapon model shown.
- [x] A key and a setting switch views at run time: `CutHistory`, the pointer lock follows the view. (The audio listener moves to Day 635: the game has no sound yet.)
- [x] The simulation does not know which view is active: the same input script gives the same world hash in both.
- [x] Tests: the hash test; screenshots of both views and of a switch.

**Done:** Switching works repeatedly in a running game and the simulation is unaffected.

## What was built

- `game/view.{h,cpp}`: what each view makes of the keys, the pointer and the mouse, and its camera. The world is given movement and a facing (`PlayerControls::turning`), so it cannot tell the views apart.
- The setting `game.view` chooses the view; V sets it. A change cuts the renderer's history and takes or gives up mouse look.
- First person hides the body and shows the rifle (`game/assets/prefabs/viewmodel.prefab.src`), placed before the camera each frame.
- `game.switch_every` changes the view every so many ticks, for the tests.

## Post-implementation code review

`/code-review high`: two findings, both fixed.

1. **The held rifle was snapped every frame**, which the renderer takes as a teleport: it had no motion of its own, so temporal anti-aliasing would have smeared it. Fixed: `scene::TransformHistory::Unblend` (no blend, motion kept), with a test.
2. A run that started in first person reported one change of view. Fixed; the screenshot test now expects none.

Also fixed, found by the user: `--affected` ran every test whenever `game/build.conf` had a line edited (the exemption matched only build files in folders under `game/`, `demos/` and `benches/`). Fixed in `tools/vsebuild`, with a test.

Tests (Linux): `ran 957 of 5741 tests (phases: 3 5 6 12 17 18 29 34; flavors: plain; display: excluded; crash tests: excluded; soak: excluded)`, 955 passed, 2 skipped; asan `ran 838 of 4762`, 837 passed, 1 skipped; the game's tests by name (display included) 20 passed, asan 16; docs 13 passed.
