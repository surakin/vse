# Engine Documentation

End-user documentation for the engine. **New to the engine? Start with the
[guide](guide/README.md), which lists its pages in reading order.** Every
guide page and every tutorial is written. See [DOC-CONVENTIONS.md](DOC-CONVENTIONS.md) for how
pages are structured and when a day's work counts as documented. Per platform: [Linux](guide/linux.md), [Windows](guide/windows.md) and
[macOS](guide/macos.md).
Internal design history is for contributors, not engine users: the specs in
`docs/superpowers/specs/` —
[the build tool, vsebuild](superpowers/specs/2026-11-29-build-tool-design.md) with [its inventory of the build it replaced](superpowers/specs/2026-11-29-build-tool-inventory.md),
[scripts placing sound in the world (proposal)](superpowers/specs/2026-11-24-script-audio-placement.md),
[the sky box, cube textures and sky lighting](superpowers/specs/2026-11-23-sky-box-design.md),
[terrain](superpowers/specs/2026-11-23-terrain-design.md),
[instancing](superpowers/specs/2026-11-23-instancing-design.md),
[double precision](superpowers/specs/2026-11-23-double-precision-design.md),
[job system](superpowers/specs/2026-08-13-job-system-design.md),
[script physics in a C API world](superpowers/specs/2026-11-20-c-api-script-physics-design.md),
[colliders from an imported glTF](superpowers/specs/2026-11-20-gltf-colliders-design.md),
[off-screen surfaces and multi-material meshes](superpowers/specs/2026-11-17-offscreen-and-multimaterial-design.md),
[Unicode string support](superpowers/specs/2026-08-14-unicode-string-support-design.md),
[command-line wrapper](superpowers/specs/2026-08-16-command-line-wrapper-design.md),
[RHI design](superpowers/specs/2026-11-04-rhi-design.md),
[RHI portability review](superpowers/specs/2026-11-04-rhi-portability-review.md),
[renderer design](superpowers/specs/2026-11-04-renderer-design.md),
[renderer portability review](superpowers/specs/2026-11-04-renderer-portability-review.md),
[test scoping](superpowers/specs/2026-11-05-test-scoping-design.md),
[debugging facilities](superpowers/specs/2026-11-06-debugging-design.md),
[RHI reset](superpowers/specs/2026-11-06-rhi-reset-design.md),
[file layer](superpowers/specs/2026-11-06-file-layer-design.md),
[standard types and containers](superpowers/specs/2026-11-07-types-and-containers-design.md),
[settings system](superpowers/specs/2026-11-07-settings-design.md),
[module layering](superpowers/specs/2026-11-07-module-layering-design.md),
[Windows port and DX12](superpowers/specs/2026-11-07-windows-port-design.md),
[text](superpowers/specs/2026-11-08-text-design.md),
[UI toolkit](superpowers/specs/2026-11-10-ui-design.md),
[standard-library wrappers](superpowers/specs/2026-11-09-std-wrappers-design.md),
[ECS](superpowers/specs/2026-11-10-ecs-design.md),
[spatial partitioning](superpowers/specs/2026-11-10-spatial-design.md),
[navigation](superpowers/specs/2026-12-16-navigation-design.md),
[particles](superpowers/specs/2026-12-19-particles-design.md),
[application loop](superpowers/specs/2026-12-22-application-loop-design.md),
[anti-aliasing](superpowers/specs/2026-12-22-anti-aliasing-design.md),
[first playable demo](superpowers/specs/2026-12-22-first-demo-design.md),
[shadows](superpowers/specs/2026-12-25-shadows-design.md),
[the editor](superpowers/specs/2026-12-25-editor-design.md) and [its spike](superpowers/specs/2026-12-25-editor-spike.md),
[storage and database](superpowers/specs/2026-11-11-storage-design.md),
[networking](superpowers/specs/2026-11-11-networking-design.md),
[macOS port and Metal](superpowers/specs/2026-11-11-macos-port-design.md),
[asset pipeline and resources](superpowers/specs/2026-11-13-asset-pipeline-design.md),
[the engine as a loadable library](superpowers/specs/2026-11-16-engine-library-design.md),
[scenes for hosts through the C API](superpowers/specs/2026-11-16-c-api-scenes-design.md),
[physics](superpowers/specs/2026-11-16-physics-design.md),
[audio](superpowers/specs/2026-11-17-audio-design.md),
[scripting](superpowers/specs/2026-11-18-scripting-design.md) —
and the plans in `plans/`.

## Map

| Section | What it is | Pages |
|---|---|---|
| [guide/](guide/README.md) | Concept pages, one per subsystem — *how it works and how to use it* | 32 |
| [reference/](reference/README.md) | API reference, generated from header comments — *what every symbol does* | index + per-module stubs |
| [tutorials/](tutorials/README.md) | Task-oriented walkthroughs — *do this, get that* | 4 |

## Coverage by phase

| Phase | Status | Documented in |
|---|---|---|
| 0 — Foundation | implemented, docs skeleton | guide: memory, containers, strings, math, logging |
| 1 — Linux platform | implemented, docs skeleton | guide: platform-os, windowing-input |
| 2 — Job system | implemented, docs skeleton | guide: jobs; tutorials: parallel-jobs, async-file-io |
| 3 — Vulkan RHI | implemented, guide drafted | guide: rhi, rhi-shaders; tutorial: hello-rhi |
| 4 — Renderer core | implemented, guide drafted | guide: renderer, rhi-shaders; tutorial: hello-renderer; reviews: RHI and renderer portability |
| 5+ | not started | sections are added when each phase ships |
