# Phase 34 / Day 627 — Engine: UI in an Application

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 626.

A game can put a HUD and menus over its scene without wiring the UI module by hand.

## Tasks

- [x] `app::Application` offers an optional UI layer: a `ui::Surface` driven by the window adapter, drawn after the scene with `renderer::UiRenderer`, scaled by the content scale, rebuilt on a device reset.
- [x] Input: what the UI takes (a menu is open, a button is under the pointer) does not reach the game.
- [x] A screenshot includes the UI; headless runs work without it.
- [x] Tests (scripted input, offscreen): a button click, input not leaking to the game, a reset, resource counts; `///` docs and `docs/guide/application.md`.
- [x] UI bugs found here are fixed with a test in `tests/ui`. (None found in `ui`. A widget added to the plain root gets no size: the layer offers an anchored `Root()` instead. Input judged before the first layout was fixed in the layer, tested in `tests/app/application_ui_test.cpp`.)

**Done:** A test program draws a menu over a scene through the application's UI layer and clicks it.

## Post-implementation code review

**Built:** `app::Layer` (in `app`) and `app::UiLayer` (new module `engine/app_ui`, so a program without a UI links neither it nor the fonts), `Graphics::SetOverlay`, `WindowAdapter::PostInput`; guide `docs/guide/application.md`, reference `app_ui`.

**Run (Linux, plain, 2026-12-22):** `ran 5704 of 5704 tests (phases: all; flavors: plain; display: included; crash tests: included; soak: included)`, two failures, both known flaky and passing alone (X11 clipboard; scene spike 1). Windows and macOS not run. A real window with the layer has not been tried by hand.

`/code-review high` (2026-12-22): 10 findings, 9 fixed with a test that failed before the fix where it is code: a button the program held made the layer take the others; a focused button's keys, and a used key's auto-repeat, reached the program; a taken wheel turn still showed in `state.scroll_dx/dy`; `Stop` from a listener crashed; scroll bars and other unfocusable controls let presses through (the layer now asks `ui::Surface::HandledCount`, new, whether something handled the event); held keys were lost when the layer was started during play; a resized screenshot target was not followed; `engine/app_ui` mapped to a phase its test is not in (now 32, with the app tests). Scroll bars and window frames are covered by the handled count, not by a test of their own. The tenth, sanitizers not run: `ran 985 of 4735 tests (phases: 3 5 6 12 15 29 32 34; flavors: asan; ...)` and `ran 750 of 4304 tests (... flavors: tsan; ...)`, both clean.

The commit's security review then found that `Stop` from a listener reached while the window's event is posted (a drag entering) still freed the surface in use. Reproduced as a segfault in a window test, fixed with a depth counter.
