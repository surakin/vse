# Maintenance: known issues that could be fixed on Linux (2026-12-09)

Asked by the user: check the known issues for anything that can be fixed.

## Tasks

- [x] The 100-reset soak's crash (`Resets in a loop on a real device ...`): the Vulkan loader unloads a driver with the last instance; NVIDIA's `libnvidia-tls` takes static TLS on each load and after about 25 instances no driver loads (checked: with the loader's unloading off, 100 resets pass). One bare instance is made with the first and never destroyed (Linux). Test: `VulkanInstance can be recreated many times in one process` (failed at instance 25 before).
- [x] The crash after a reset that left no device: the scene and the scene frame waited on the destroyed device. Test: `A reset that can make no device again leaves a rig that can be torn down` (SIGSEGV before).
- [x] The executor's stop test: its 1.2 s bound failed in a loaded run and did not tell a killed command from a waited-for one.
- [x] `plain_uses` of the demo programs in `tests/debug/build.conf`; the six crash-test cases that need them pass.
- [x] Day 535's CI task: run 48188317045 green on all three runners.

**Done condition:** the new tests pass, the 100-reset form passes, `--affected` passes in the three flavors, and the fixed entries are gone from `KNOWN-ISSUES.md`.

## Results

`--affected`: `ran 4859 of 5062` (plain), `ran 3997 of 4171` (asan), `ran 3626 of 3800` (tsan), phases all, display included, crash tests and soak excluded, 0 failed. GCC and `--unity=off` builds of the changed targets are clean. Not run on Windows or macOS here (CI covers their builds).

## Post-implementation code review

`/code-review high`, 5 findings, all fixed:

1. The new lost-device test included the Vulkan loader header unguarded, which would not have compiled on macOS: guarded with `ENGINE_RHI_HAVE_VULKAN`.
2. `SceneFrame::OpenLabelFont` still used the destroyed device after a lost reset: `CurrentDevice()` serves it and `Destroy`. No test (no caller does this).
3. The first version of the executor test's fix changed the command lines of the resumed build, hiding a killed command recorded as finished: the delay now comes from a file (`--sleep-ms-file`).
4. `KNOWN-ISSUES.md` still listed the six crash-test cases and a sighting of the executor flake: removed.
5. `DemoScene::Create` and `PhysicsScene::Create` skipped `Destroy` on a scene without a device: called always.
