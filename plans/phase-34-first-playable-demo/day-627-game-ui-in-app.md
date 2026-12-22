# Phase 34 / Day 627 — Engine: UI in an Application

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 626.

A game can put a HUD and menus over its scene without wiring the UI module by hand.

## Tasks

- [ ] `app::Application` offers an optional UI layer: a `ui::Surface` driven by the window adapter, drawn after the scene with `renderer::UiRenderer`, scaled by the content scale, rebuilt on a device reset.
- [ ] Input: what the UI takes (a menu is open, a button is under the pointer) does not reach the game.
- [ ] A screenshot includes the UI; headless runs work without it.
- [ ] Tests (scripted input, offscreen): a button click, input not leaking to the game, a reset, resource counts; `///` docs and `docs/guide/application.md`.
- [ ] UI bugs found here are fixed with a test in `tests/ui`.

**Done:** A test program draws a menu over a scene through the application's UI layer and clicks it.

## Post-implementation code review

(To be filled in when the day is done.)
