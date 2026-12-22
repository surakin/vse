# Phase 32 / Day 607 — Windows and macOS (the user's machines)

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 606.

The window events differ most per platform: modal resize on Windows, the Cocoa run loop on macOS.

## Tasks

- [ ] Build with MSVC, clang-cl and both Apple architectures, unity on and off.
- [ ] Run the phase's tests on Direct3D 12, Vulkan and Metal; resize, minimise and a reset by hand on each.
- [ ] Build and run every ported demo on both, in each mode it has (window, `--screenshot`, `--headless`).
- [ ] Fix what differs; record the runs.

**Done:** The phase builds and passes on both, or what does not is in `KNOWN-ISSUES.md`.

## Post-implementation code review

(To be filled in when the day is done.)
