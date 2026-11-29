# Phase 29 / Day 518 — LuaJIT: Host Steps and Generated Sources

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 517.

LuaJIT builds and runs two programs of its own before its library can be compiled; this is the case the `[step]` sections and the host toolchain exist for.

## Tasks

- [ ] `third_party/luajit/build.conf`: `[step.minilua]` (built with the host toolchain), `[step.buildvm_arch]` (minilua running DynASM over `vm_x64.dasc` or `vm_arm64.dasc` with the flags of the target: `-D JIT`, `-D FFI`, `-D P64`, ...), `[step.buildvm]` (built with the host toolchain from the generated header), and the `buildvm` runs that write `lj_vm.S`/`lj_vm.o` (`elfasm`, `machasm`, `peobj`), `lj_bcdef.h`, `lj_ffdef.h`, `lj_libdef.h`, `lj_recdef.h`, `lj_folddef.h`, and `luajit.h` from its template (`vmdef.lua` is not generated today and stays so); then the library from its sources; `luajit_relver.txt` read as today.
- [ ] The host toolchain is a separate `Toolchain` of the configuration (the same compiler on a native build; a different one when cross-compiling): the first real use of the cross-compiling shape, written so the macOS x86-64 build on the arm64 Mac (Day 534) needs only its configuration.
- [ ] `--jit=off` (the `linux-nojit` configuration, `ENGINE_LUAJIT_JIT`) selects the interpreter-only build as today.
- [ ] The comparison clean for LuaJIT's compile commands; the generated files are byte-identical to the CMake build's (compared by hash; recorded).
- [ ] `engine/script/luajit` builds under `vsebuild` in every flavor; `luajit_boundary_check` still passes.
- [ ] Steps are rebuilt when their program, their inputs or their arguments change, and not otherwise (a test with a fake step in tests/vsebuild).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake, and the parts `vsebuild` already builds under `vsebuild` too. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** LuaJIT builds under `vsebuild` through its host steps, with generated files identical to CMake's, JIT on and off.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
