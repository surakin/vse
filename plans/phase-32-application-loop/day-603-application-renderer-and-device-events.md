# Phase 32 / Day 603 — `Application`: Renderer, Resize and Device Events

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 602.

The drawing side and the events every program handles today by hand.

## Tasks

- [ ] Device, swapchain and renderer ownership; the render hook, several viewports.
- [ ] Resize, minimise, the modal-loop callback, device loss and reset, the backend and adapter settings.
- [ ] A program may ask for less: a window with no device, or a device and swapchain with no `Renderer`.
- [ ] `--screenshot`; rendering goes on while the clock is paused.
- [ ] GPU owners keep their CPU source and survive a reset (`docs/guide/renderer.md`).
- [ ] Tests: offscreen and reset tests on Vulkan.

**Done:** A derived program renders, survives a reset and takes a screenshot with no device code of its own.

## Post-implementation code review

(To be filled in when the day is done.)
