# Phase 32 / Day 603 — `Application`: Renderer, Resize and Device Events

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 602.

The drawing side and the events every program handles today by hand.

## Tasks

- [x] Device, swapchain and renderer ownership; the render hook, several viewports.
- [x] Resize, minimise, the modal-loop callback, device loss and reset, the backend and adapter settings.
- [x] A program may ask for less: a window with no device, or a device and swapchain with no `Renderer`.
- [x] `--screenshot`; rendering goes on while the clock is paused.
- [x] GPU owners keep their CPU source and survive a reset (`docs/guide/renderer.md`).
- [x] Tests: offscreen and reset tests on Vulkan.

**Done:** A derived program renders, survives a reset and takes a screenshot with no device code of its own.

## Post-implementation code review

`/code-review high` reported nine findings; all were fixed.

1. Several views did not work with a window: the renderer ignored an offscreen target when it had a swapchain. A frame given a target now draws there and presents nothing (test in `renderer_fault_test.cpp`, seen failing).
2. A minimised window made the loop spin; it now sleeps. No test: no test opens a window.
3. A `Device`-level program could not recover a lost device; `Graphics::Recover` added.
4. `OnDeviceReset` also ran for changes that keep the device, and before the frame was rebound; it now follows the device's epoch, after the rebind.
5. A lost device with recovery off never ended the run; it now exits with the device-lost code.
6. A screenshot of nothing wrote an undefined texture; it now fails (`TargetDrawn` for a `Device`-level program).
7. The `OnRender` contract and 8. the `ARCHITECTURE.md` row were stale; updated.
9. The new GPU tests ran without Metal validation; `macos_test_env` added.

The tests for 4, 5 and 6 were seen failing with their fixes undone.

Scoped run: `ran 1660 of 14634 tests (phases: 3 4 5 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 1659 passed, 1 skipped; `-L docs` 13 of 13; GCC unity-off builds. Not built on Windows or macOS.
