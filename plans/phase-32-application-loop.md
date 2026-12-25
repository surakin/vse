# Phase 32 — Application Loop

**Status: complete on Linux (2026-12-22, Days 598-608; added that day at the user's request). The closing full runs on Windows and macOS are waiting (`KNOWN-ISSUES.md`).** Design: `docs/superpowers/specs/2026-12-22-application-loop-design.md`.

**Depends on:** Phases 0-31.
**Goal:** one engine-level way to run a program, so that demos, the editor and the first playable demo do not each write a loop and their own order of systems.
**Definition of done:** every demo in `game/` (windowed and headless; not the benchmarks) derives from `Application` and has no frame loop of its own; there is one system tick order, shared with the C API; simulation results do not depend on the frame rate or the thread count.

## Shape

Three layers, each usable without the ones above it:

- **`MainLoop`:** time and order only. A fixed clock, `0..N` ticks per frame, a cap after a stall, the blend factor for drawing, pause and single step. It knows no window, renderer or simulation. Projects extend it.
- **The system tick:** one function that advances a world's systems by one tick in one order. The C API's `frame` calls it too.
- **`Application`:** wraps everything else (window, input, settings, command line, jobs, device, renderer). Demos and the editor derive from it, fill in hooks and add systems at named points; they do not replace the order.

## Decisions (the user, 2026-12-22; **the user may revisit them**)

1. Both an ordered step any host can call and a loop that owns the window: not one without the other.
2. One fixed clock for all simulation; drawing interpolates between ticks.
3. Simulate, then render, each parallel inside through jobs. Overlapping the two is not built; interfaces are not to rule it out.
4. The main loop is a narrow base class; `Application` wraps everything else.

## Days

598. [Design Spec, Spikes and Phase Setup](phase-32-application-loop/day-598-design-spec-spikes-and-phase-setup.md)
599. [`MainLoop` and the Fixed Clock](phase-32-application-loop/day-599-main-loop-and-fixed-clock.md)
600. [The System Tick: One Order](phase-32-application-loop/day-600-system-tick-one-order.md)
601. [Interpolation Between Ticks](phase-32-application-loop/day-601-render-interpolation.md)
602. [`Application`: Window, Input and Settings](phase-32-application-loop/day-602-application-window-input-and-settings.md)
603. [`Application`: Renderer, Resize and Device Events](phase-32-application-loop/day-603-application-renderer-and-device-events.md)
604. [Port the Simulation Demos](phase-32-application-loop/day-604-port-the-simulation-demos.md)
605. [Port the Rendering Demos](phase-32-application-loop/day-605-port-the-rendering-demos.md)
606. [Port the Remaining Demos](phase-32-application-loop/day-606-port-the-remaining-demos.md)
607. [Windows and macOS (the user's machines)](phase-32-application-loop/day-607-windows-and-macos.md)
608. [Documentation, Tutorial, Closing Runs and Review](phase-32-application-loop/day-608-docs-tutorial-closing-runs-and-review.md)

## Out of scope

Overlapped simulation and rendering; a fixed clock owned by the C API; networking roll-back; the editor itself (a future project).

## Open questions

Settled on Day 598 (the spec): the modules are `engine/loop`, `engine/simulation` and `engine/app`; `Application` derives from `MainLoop`. Open: what an editor needs beyond pause, step, several worlds and several viewports.
