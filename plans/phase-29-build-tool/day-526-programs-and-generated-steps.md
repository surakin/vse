# Phase 29 / Day 526 — Programs, Tools and the Generated Steps

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 525.

The tools, demos and the game, and every step that produces files: shaders, docs, the script API page, the Unicode tables, the demo's minted assets.

## Tasks

- [ ] Moved from Day 525: the 37 executables of `tests/engine_library` (the C hosts against `engine_c` in every flavor, `engine_c_tests`, `shared_link_probe`, the loaders and fake engines, the `noimport` host, the resource data minted by `asset_mint`) as programs and `[test.<name>]` sections listed equal to ctest's (stubs in a static tree), with the shared-library programs linking `engine` (rpath) and the library's version suffix, soname and symlinks.
- [x] Every program under `tools/` and `game/` built (console subsystem, the source's pragma picks GUI, as Day 509 says); the comparison clean for them.
- [x] Shaders (the SPIR-V and reflection includes; DXIL and Metal libraries stay with the PC and the Mac): the committed `*.spv.inc` used by default; with `slangc` found, the re-mint steps (`shaders/` sources to SPIR-V, DXIL on the PC, the reflection through `tools/shader_mint`) as `[step]`s, giving byte-identical outputs to the CMake re-mint (compared on this machine).
- [ ] Docs: `vsebuild build docs` runs `docgen` (reference generation, lint with the baseline, link checks), compiles and runs the tagged guide samples (`docs-samples`), and writes `docs/reference/` as the CMake `docs` target does; the `docs` label tests run under `vsebuild test -L docs` with the same results as `ctest -L docs`.
- [ ] `tools/script_api_doc` writing `docs/reference/script-api.md`, `tools/unicode_data_gen` (on demand), the script demo's minting step (`SCRIPT_DEMO_MINTED_DIR`), and any other custom command of the inventory: each a `[step]` or a built-in rule, rebuilt only when its inputs change.
- [x] `vsebuild build` with no target builds what the CMake `all` target builds; the counts of programs, libraries and tests equal (recorded).
- [x] The script demo's generated `demo_script.cpp` (it embeds `demo.lua`, written at configure time today) and the `mint_resources_data` step become `[step]`s; the five tests registered only in Release or RelWithDebInfo trees carry a `build_types` property (inventory tools E7, G-rows).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 540.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** Every program and generated file the CMake build makes is made by `vsebuild` with the same result, including the docs and the optional shader re-mint.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

## Result (2026-12-03, Linux): done in part

Done: every program of `tools/` and `game/` builds (plain, as CMake builds them) and the comparison against CMake is clean for them and for the
engine library's hosts (`compare_cmake_check.sh`: 3649 compiles, 195 links, no unlisted difference, no stale entry; Clang and GCC, unity and
not); `tools/shader_mint` and its tests, the script demo and its tests (steps with the new `tools/embed_text`), the 37 C hosts, the tutorial
program and the Catch2 target of `tests/engine_library` in every flavor; the `resource_data` blobs minted by steps (byte-identical to CMake's);
the program tests listed equal to ctest's (`test_runner_check.sh` now lists with no target named, so the program tests are compared: 11568
tests, 184 executables; `docs_samples` is the one ctest test of a covered program that vsebuild does not list); `vsebuild test -L
engine_library`: 112 passed, 0 failed, 3 skipped; `-L docs`: `docs_check`, `docs_links`, `docs_lint`, `docs_script_api` pass; the five
Release-only tests carry `build_types`; `vsebuild build` builds every program of CMake's `all`. Not done (shared-library test programs, shader
re-mint steps, the `docs` target and `docs_samples`, the CMake-script tests that Days 527 to 531 port): `KNOWN-ISSUES.md`.
Run: gates (228 tests) and `ctest -L docs` (13) pass; vsebuild unit tests 2333 assertions in 177 cases; no asan/tsan run of the tool's own code.

## Post-implementation code review

(First review, of the first commits of the day: `/code-review high` found 8 findings, 1 important, 7 nits.)
- Fixed: a `[test]` whose `program` carries `_asan`/`_tsan` is refused when the base target lacks that flavor; `embed_text` replaces every
  placeholder; `ARCHITECTURE.md` names `embed_text`; the catalog comment; this record.
- Declined: duplicate check on renamed test names (the runner check compares with ctest's names, so a duplicate shows there); `zone` order
  in a build file (no build file hits it); the hand-written program list in `test_runner_check.sh` (a missing test shows in the comparison).

Second review (the rest of the day: scan rules, catalog keys, runner check, comparison script): 6 findings, all nits.
- Fixed: a `[variant]` program of `game/` or `tools/` without `flavors` is plain too; `embed_text` accepts `--placeholder @NAME@` as `NAME`; the
  comparison script fails when `explain` finds no flavors for a target. That check found the script had listed none of the new programs (it
  called `explain` with an option it refuses); with it fixed the comparison covers 3649 compiles and 195 links and needed two more entries (the
  window tests of `engine_c_tests` in the sanitized flavors, the shader tests' include) and `flavors = plain` for `abi_snapshot_gen`; a unit
  test (`test_runner_test.cpp`) covers `build_types`, `no_dir_label` and `ctest_name`; the fixture tree covers a renaming variant and a dropped
  explicit link (it fails without the fix); this record.
- Declined: scoping the program-wide entries of `cmake_differences.txt` by target (the file's pattern has no target classes; an entry that
  matches nothing in the run is a stale entry, and the libraries are compared with the same file in the same run).

Third stretch (steps that run when asked): `[step]` takes `group = <name>` instead of `target` (`vsebuild build shaders` runs the group; a build of
everything leaves it out), step arguments name `${slangc}`, `${spirv_val}` and `${slangc_version}` (a missing program is refused with the reason),
`shader_mint --compile` runs slangc, spirv-val and the mint for one shader, and `shaders/build.conf` has a step per shader (35, four with a `.perm`
manifest): the 74 files minted under the build tree are byte-identical to the committed ones (`cmp`, this machine, slangc 2026.18.2). The renderer
demo's minter is now `renderer_demo_mint` (a variant of the library's directory), compared with CMake for the first time (two shared sources
compiled into it: a listed difference). Not done, and why: `docs_samples` and the `docs` target need the libraries' archive paths in link order and
write `docs/reference` in the source tree (the step model has neither); the shared-library test programs are about 25 executables with paths to
built libraries and plugins in their defines (own day); `shaders_check` is a CMake script (Days 527 to 531).
Run: `scripts/test-phase.sh --affected`: ran 4834 of 13031 tests (phases: all; flavors: plain; display: included; crash tests: excluded; soak: excluded) in 155 s, none failed; vsebuild unit tests 2357 assertions in 179 cases; the comparison clean (3650 compiles, 196 links; four CMake trees).

Third review (shader steps, `renderer_demo_mint`): 6 findings, 1 important, 5 nits.
- Fixed: `--compile` no longer takes `--metallib-out` (the steps passed the committed `.metallib.inc`, which the tool could overwrite with a
  placeholder; re-run after the fix: 74 files still equal, `git status` clean); `${slangc_version}` without a probed slangc is refused;
  `--slangc-version` without `--compile` is a usage error; the option count is `sizeof`; a group named like a target is a scan error;
  STATUS.md and this file carry the run line (the finding was raised before they were edited).
- Declined: a shader_mint unit test for `--compile` (the check is the byte comparison with the committed includes, repeated by hand; the
  tool's tests need slangc, which a checkout may lack; the rules test covers the step side); `${spirv_val}` stays optional by design (empty when
  not found, the tool treats an empty name as none).
