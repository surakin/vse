# Phase 33 / Day 623 — macOS: Metal (the user's Mac)

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 622.

The metallib files are minted here, and Metal gains sample counts.

## Tasks

- [x] Mint the Metal libraries of every new and changed shader (`scripts/mint-metallib.sh`); `shader_mint`'s layout check and `shaders_check` pass.
- [x] Metal: `supportsTextureSampleCount`, `MTLTextureType2DMultisample`, pipeline `rasterSampleCount`, `@autoreleasepool` in each entry point.
- [x] Metal timestamp queries (Day 610's interface): a counter sample buffer sampled at encoder boundaries, or a period of 0 on a GPU without it, recorded.
- [x] Both architectures, unity; the phase's tests and demos under all six methods (8x falls back where the GPU lacks it) with Metal validation on; no `script_demo`.
- [x] Metal reference images. None new: Metal matches the four Vulkan images within their tolerance (mean difference 0.0003 to 0.0005 against 0.003), checked by the new `particles_demo_{taa,smaa,msaa,msaa2x,msaa8x}_metal` tests.
- [x] Record the runs.

**Done:** The phase passes on the Mac, or what does not is in `KNOWN-ISSUES.md`.

## What was done (the Mac, 2026-12-22)

- **Libraries:** the 22 placeholder `.metallib.inc` files minted with the route of `scripts/mint-metallib.sh` (the work directory of `shaders_check --mode check --metal-mint`; `shaders_check` is the one that mints permuted shaders, too). `shader_metallib_test` lists every library now (28 shaders that were missing, among them `sky`, `terrain` and `mipgen`).
- **A shader fix:** Slang's Metal output for a multisampled texture does not compile (`read` with signed coordinates, `get_width(0)`). `shaders/target_common.slang` spells the two calls (`ENGINE_LOAD_MS`, `ENGINE_DIMENSIONS_MS`) with `__intrinsic_asm` on Metal only; the SPIR-V and DXIL outputs are unchanged byte for byte (`shaders_check` confirms), so the PC has nothing to re-mint.
- **RHI:** `sample_counts` from `supportsTextureSampleCount`; the multisampled-binding check of `CreateBindGroup`; query pools (`metal_device_queries.mm`): a counter sample buffer, `WriteTimestamp` as a blit encoder that fills a scratch buffer and samples at its end, the encoders of a list chained by fences from its first timestamp on, readable once the submission's fence is reached; `timestamp_period_ns` measured against the CPU clock (1.0 on the M6).
- **Renderer:** `HasAntiAliasingShaders` is true for Metal; `multisample_test.cpp` no longer includes the Vulkan header; the tests that skipped Metal run on it.

## Runs (2026-12-22, the Mac)

- Four trees (arm64 and x86-64, unity on and off): 0 failed.
- `--affected`, arm64: `ran 810 of 5407 tests (phases: 3 4 5 31 33; flavors: plain; display: excluded; crash tests: excluded; soak: excluded) in 46 s`: 804 passed, 0 failed, 6 skipped. x86-64: `ran 810 of 5406 tests (same) in 82 s`: 804 passed, 0 failed, 6 skipped (the Vulkan-only and Windows-only cases).
- `-L docs`: 12 of 12.
- Eight rendering demos (`renderer_demo`, `render_features_demo`, `ui_demo`, `rhi_demo`, `particles_demo`, `physics_demo`, `navigation_demo`, `script_demo`), `--screenshot` under all six methods with Metal validation on: 48 runs, no validation message. `renderer_demo` in a window with the method and the render scale switched while running, and two resets: clean.
- `renderer_bench --section antialiasing` on the M6, 1920x1080, 300 lights, validation off: off 0.86 ms, smaa 1.04, taa 1.19, msaa2x 2.08, msaa4x 4.68, msaa8x 13.2 (lighting 0.55 ms off, 11.3 ms at 8x), render scale 2 at 2.99; memory beside `off`: smaa +4.1 MiB, taa +42.5, msaa2x +64.5, msaa4x +193.5, msaa8x +451.5. The per-pass times are those of serialized encoders.

## Post-implementation code review

`/code-review high`: 4 findings.

1. **Fixed (important):** `particles_demo_{taa,smaa,msaa}_metal` were copied from the Direct3D 12 tests with `--rhi dx12`, so on the Mac they skipped and compared nothing. Now `--rhi metal`; all five Metal demo tests run (0 skipped) and match the Vulkan images within 0.003.
2. **Fixed:** two comments said the timestamp encoder samples at its start; it samples at its end.
3. **Fixed in part:** the period is cached per GPU (the 2 ms measurement ran at every device creation). **Declined:** converting the CPU clock with `mach_timebase_info`: the CPU timestamp was measured on the M6 against `mach_absolute_time` (26155292 ns wall, 26153750 CPU delta, 26153750 GPU delta), so it counts nanoseconds; an Intel or AMD GPU was not available to check (`KNOWN-ISSUES.md`).
4. **Fixed:** this day file, `STATUS.md` and `KNOWN-ISSUES.md`.
