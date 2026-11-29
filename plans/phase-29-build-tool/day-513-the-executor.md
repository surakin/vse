# Phase 29 / Day 513 — The Executor: Job Graph, State and Incremental Builds

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 512.

Run a build graph on the job scheduler, rebuild exactly what changed, and never leave a half-written output behind.

## Tasks

- [ ] `tools/vsebuild/exec/`: `BuildGraph` (nodes: a command, its inputs, outputs, order-only inputs, the discovered headers; edges from outputs to inputs; a cycle is an error naming the nodes), `Executor::Run(graph, options) -> BuildResult` scheduling ready nodes as jobs on `engine/jobs` with at most `--jobs N` processes at once (default: the CPU count), the slow path first by recorded duration when known.
- [ ] Up-to-date check per node: the command hash (the command line, the tool version, the environment variables that matter), every input's and discovered header's size and modification time against the state file, every output present; any difference rebuilds the node and everything downstream; restat after a command (an output the command did not change stops the rebuild going further, as Ninja's `restat`).
- [ ] State file as Day 506 decided: journal appended after each finished node (so an interrupted build keeps what finished), compacted on exit, replaced atomically; a damaged file is a full rebuild with a warning.
- [ ] Outputs: written by the command to a temporary name and renamed when it succeeds, where the tool controls the name (archives, generated files); a failed command's outputs are deleted so the next build reruns it.
- [ ] Interruption: Ctrl-C (and `SIGTERM`) stops starting new commands, kills running children through `os::Process`, flushes the journal, exits non-zero; a second Ctrl-C exits at once.
- [ ] Output: each command's output buffered and printed whole when it ends (never interleaved), a one-line progress counter on a terminal, `--verbose` prints every command; a failed command prints its full command line; `--keep-going N`.
- [ ] Tests with a fake compiler (a test helper program that copies inputs to outputs, writes a depfile, sleeps or fails on request): no-change build runs nothing; touching a header rebuilds its users only; changing a flag rebuilds; deleting an output rebuilds it; an interrupted build (killed mid-way) resumes without redoing finished nodes and without a corrupt output; a damaged state file triggers a full rebuild; 10,000-node graphs schedule without quadratic cost (timed); determinism of the build order is not required but the results are.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` at the end (plain; asan and tsan as well: this day touches concurrency, lifetime or memory code); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off, under CMake. `ctest -L docs` when a guide or a public header changed.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its line in `tests/phases.txt` (phase 29); the tool is engine code: wrapped types only (no `std`), `os::CommandLine` for its arguments, the file layer for every file access, `build_defs.h` for platform questions, output through `out::Print`/the log; code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation:** `docs/guide/build-tool.md` (reference-style facts only) updated for what the day adds; a changed public header (`docs/reference/modules.txt`) gets `///` comments with its contract labels, `docgen lint` at zero and the regenerated `docs/reference/` committed; published pages name no phases or days; no tutorial before Day 538.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** The executor builds, rebuilds incrementally, survives interruption and refuses cycles, proven with the fake compiler in all three flavors.

## Notes

- Written 2026-11-29 with the phase plan; the user's decisions are in `plans/phase-29-build-tool.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
