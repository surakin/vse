# Phase 34 / Day 639 — HUD, Menus and Pause

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 638.

The game explains itself and can be left.

## Tasks

- [x] HUD: health, ammunition, objective; a reticle from above, a crosshair in first person.
- [x] Title menu, pause menu, win and lose screens, and a settings screen (view, keys, volume, anti-aliasing) from `ui::SettingsView`.
- [x] Menus work with the pointer and the keyboard, at 1x and 2x content scale.
- [x] UI bugs found are fixed with tests in `tests/ui`.

**Done:** A player can start, pause, change settings, finish and quit without the command line.

## What was built

- `game/game_ui.{h,cpp}`: the HUD (health, weapon and ammunition, objective, what E would do, a reticle under the pointer from above, a crosshair in first person) and the title, pause, settings, won and lost screens. The game is held still behind the title, the pause and the settings; a level's end is shown 1.5 s after it happens. `game.skip_title` (`--skip-title`) goes straight into the level. The HUD's pictures and the font are the ones the user chose.
- Escape pauses (it quit before); quitting is a button. The settings screen shows `game.*`, `renderer.antialiasing` and the keys, with readable names (`InputActions::Add` takes a label), and saves the user's file on Back and when the window is closed on it. `game.mouse_sensitivity` is now a factor (1 is what it was).
- Engine: `SceneFrame::SetFrameOverlay`, so an interface and a program's composition hooks do not replace each other; `UiLayer::SetImage`.

## UI bugs found and fixed

1. **The interface was not drawn in a program with composition hooks of its own** (the game's particles replaced the UI's hook). Test: "a program's own composition hooks do not take the interface off" (`tests/app`, where `UiLayer` is tested).
2. **A focused text field or spin box kept Escape**, so it did not close a `ui::Dialog` or leave a screen. Test: "Escape in a text field or a spin box of a dialog reaches the dialog" (`tests/ui`).

## Verification (Linux, 2026-12-23)

- Scoped runs: `ran 1236 of 5805 tests (phases: 3 4 5 6 15 32 34; flavors: plain ...)`, asan `ran 1093 of 4825` (1 skipped), tsan `ran 787 of 4393` (2 skipped), all others passed; the game's and `UiLayer`'s tests by name with windows: plain `ran 92`, asan `ran 87`, tsan `ran 84`, all passed; `-L docs` `ran 13 of 5805`, passed. Both unity modes built.
- Offscreen pictures of the title, the HUD from above and in first person, the settings and the lost screen, and a restart from it with Vulkan validation on.

## Post-implementation code review

`/code-review high`: eight findings, all verified.

1. Escape did nothing on the settings screen with a field or spin box focused: fixed in the toolkit (bug 2 above), test "Escape leaves the settings from whichever control has the focus".
2. Settings changed in the menu were lost if the window was closed on the settings screen: fixed, `OnShutdown` saves there. Not covered by a test (it is in the program's shutdown).
3. Up and Down change a focused control on the settings screen instead of moving: **declined**. It is what sliders, spin boxes and combo boxes do; Tab moves. The README had said otherwise and now says this.
4. `game.pak` and `game.scripts` showed no "restart required": fixed.
5. `UiLayer::SetImage`'s comment said it never fails: fixed (`Aborts:` for id 0).
6. The font is read from the source tree by an absolute path: **declined for this day**, recorded in `KNOWN-ISSUES.md` (the pak's path is the same; packaging is not part of the demo's days).
7. A window resized on the settings screen rebuilds it, losing scroll and focus: **declined**, recorded in `KNOWN-ISSUES.md`.
8. `main.cpp`'s header comment still said Escape quits: fixed.
