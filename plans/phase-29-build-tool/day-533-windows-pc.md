# Phase 29 / Day 533 — Windows: `vsebuild` on the PC

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 532.

Build and run everything on the Windows PC with `vsebuild`; the Windows code is written and fixed there.

## Tasks

- [ ] Before switching anything: the CMake baseline numbers for `windows-msvc` (clean, no-change, one-file, foundation header; Ninja), recorded in the spec.
- [ ] `bootstrap.ps1` from PowerShell and `bootstrap.sh` from Git Bash produce the tool; the Windows discovery (vswhere, the registry, the SDK, clang-cl) finds what the toolchain files find; `os::Process` on Windows passes its tests (quoting, pipes, job objects).
- [ ] `windows-msvc` (plain, asan) and `windows-clang-cl` (plain), unity on and off: built; `/showIncludes` dependencies (with the PC's locale); windowed programs through their source pragma (console linked, as Day 509 says); PDBs; the D3D12 backend; Vulkan when the SDK is found (`--windows-vulkan`); DbgHelp in place of libbacktrace; the shared library's import library.
- [ ] `vsebuild compare-cmake` clean for both compilers (unity off), with Windows' intended differences listed; the test lists equal to ctest's; `vsebuild test --all --flavor all` results the same as the CMake run's; the Debug CRT dialog does not appear under the runner (Day 519).
- [ ] Windows details of the inventory: the ASan runtime DLLs copied beside every asan executable before discovery runs it, `engine.manifest` embedded with `mt.exe`, the filtered Vulkan SDK headers, the Developer Command Prompt check, `clang_rt.builtins-x86_64.lib`, `/STACK` and the runtime library (inventory engine #33, #36, #48, #57, #69; tests C21).
- [ ] Day 530's discovery tests on the real machine.
- [ ] Build clean with MSVC and clang-cl; the day's `ran X of Y` lines recorded for both systems; `/code-review high` on the PC-side diff; `STATUS.md` and `KNOWN-ISSUES.md` current; commit and push.

**Done:** On the PC, both compilers build everything under `vsebuild`, the comparison is clean, and the tests give the same results as under CMake.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
