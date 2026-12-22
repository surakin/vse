# Phase 33 / Day 610 — GPU Timestamp Queries

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 609.

The RHI reports `timestamp_period_ns` and cannot write a timestamp. Added on the user's decision (2026-12-22), so that the rest of the phase, and later ones, can see what each pass costs on the GPU. Vulkan and null here; Direct3D 12 and Metal on their days.

## Tasks

- [x] RHI: `QueryPoolHandle`, `QueryPoolDesc { u32 count; const char* debug_name; }`, `Device::CreateQueryPool`/`DestroyQueryPool`, `CommandList::ResetQueries(pool, first, count)`, `WriteTimestamp(pool, index)` and `ResolveQueries(pool, first, count)` (what Direct3D 12 needs), and `bool Device::ReadTimestamps(pool, first, count, u64* ticks)`, which never waits and returns false until the results are there.
- [x] Rules, checked on every backend: queries are reset before being written again; `WriteTimestamp` only outside a rendering pass (Metal can sample only between encoders); an index past the pool is refused; `timestamp_period_ns == 0` makes `CreateQueryPool` fail.
- [x] Vulkan and null backends; the null device returns ticks that rise by one per write. `ResourceCounts` counts pools. Direct3D 12 and Metal report a period of 0 until Days 622 and 623.
- [x] Render graph: an optional timing collector writes a timestamp before and after each pass (also with parallel recording), one pool per frame in flight, recreated on a device reset.
- [x] `Renderer::PassTimings()`: name and milliseconds of each pass of the newest finished frame; empty when off or unsupported.
- [x] Setting `renderer.gpu_timings` (bool, default off, cost `Dynamic`). `renderer_demo` prints the passes' times when it is on.
- [x] Tests: two writes around a large clear give a later second value (Vulkan, validation and synchronization validation clean); each refused use has its message (null and Vulkan); `PassTimings` names the graph's passes in order; results appear within `frames_in_flight + 1` frames; a device reset keeps resource counts.
- [x] `docs/guide/rhi.md`, `renderer.md`, `render-settings.md`; reference regenerated.

**Done:** With the setting on, Vulkan reports each pass's GPU time without stalling; with it off, no query is written.

## Post-implementation code review

**Implemented (2026-12-22, Linux).** `renderer_demo` with `gpu_timings` on, RTX 3060, validation and synchronization validation clean: gbuffer 0.17 ms, lighting 0.29 ms, tonemap 0.02 ms, text 0.005 ms.

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. **Code review (high, commit a8686c5d):** 8 findings, fixed with Day 611. (1) two tests still expected 18 settings: fixed. (2) Direct3D 12 reported a timestamp period with no query pools: it reports 0. (3) the DeviceHost leak message left out query pools (the count itself included them): fixed. (4) a wrapping GPU counter gave huge times: `DeviceCaps::timestamp_valid_bits` masks the difference. (5) the null device never freed destroyed pools: fixed. (6) Vulkan accepted a double write and unchecked resolves: refused now, as on null. (7) reading queries of an unsubmitted list: documented as a caller error. (8) no reset test of the timer: added; Vulkan death tests declined (`KNOWN-ISSUES.md`).
