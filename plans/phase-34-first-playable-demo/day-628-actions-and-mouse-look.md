# Phase 34 / Day 628 — Engine: Input Actions and Mouse Look

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 627.

The game names actions, not keys, and both views can aim.

## Tasks

- [ ] An action map for C++ programs: named actions and axes bound to keys and mouse buttons, read per tick from the input edges; the bindings are settings, so they can be rebound and saved.
- [ ] The script input map is fed from it, so Lua sees the same actions.
- [ ] Pointer lock and relative mouse motion for a first-person camera through the application; released when a menu opens or the window loses focus.
- [ ] Tests: bindings from settings, a press acting once, focus loss; docs.

**Done:** Actions rebound with `--set` drive a test program, and mouse look locks and releases.

## Post-implementation code review

(To be filled in when the day is done.)
