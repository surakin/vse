# Phase 34 / Day 628 — Engine: Input Actions and Mouse Look

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 627.

The game names actions, not keys, and both views can aim.

## Tasks

- [x] An action map for C++ programs: named actions and axes bound to keys and mouse buttons, read per tick from the input edges; the bindings are settings, so they can be rebound and saved.
- [x] The script input map is fed from it, so Lua sees the same actions.
- [x] Pointer lock and relative mouse motion for a first-person camera through the application; released when a menu opens or the window loses focus.
- [x] Tests: bindings from settings, a press acting once, focus loss; docs.

**Done:** Actions rebound with `--set` drive a test program, and mouse look locks and releases.

## Post-implementation code review

**Built:** `app::InputActions` (settings `input.<name>`), `Application::OnActions`/`Actions`/`SetMouseLook`/`MouseLook`, `app::Layer::Blocks`, `platform/input_binding.h` (key and button names, shared with the script bindings), `script_media::InputMap::Clear`; an unbound action is now allowed in an input map. The three `listsettings.golden` files gain the `input` log channel.

`/code-review high` (2026-12-23): 8 findings, all fixed: a pointer lock taken by other code was released each frame; on Wayland the cursor stayed visible under mouse look; a rebinding could be missed (snapshot compared by address, now by generation); an unbound action made a script's query raise; `script_media` linked the whole platform library; under mouse look the UI took clicks over a widget the frozen pointer lay on; duplicated doc comments; a setting that failed to register followed another's value.

**Run (Linux, 2026-12-23):** `ran 5719 of 5719 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included)`, no failures; `ran 1688 of 4744 tests (... flavors: asan; ...)` and `ran 1357 of 4313 tests (... flavors: tsan; ...)`, clean. Windows and macOS not run. Mouse look in a real window (the lock, the hidden cursor, a lock taken by other code) has no automated test and has not been tried by hand.
