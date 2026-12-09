# Phase 29 / Day 537 — `vsebuild clean`

**Phase:** [Phase 29 — Our Own Build Tool (`vsebuild`)](../phase-29-build-tool.md)
**Depends on:** Day 535 (the build state and the plan are final); inserted before the deletion by the user's request, 2026-12-09
("add as a new day. i want it."), after `vsebuild clean` was found to be a stub that prints "not yet available" (the registered
command of Day 507; no day built it; `rm -rf build/vse-<configuration>` was the only way).

`vsebuild clean` removes what a build made, so that the next build is a clean one, without deleting the tree's configuration.

## Tasks

- [ ] `vsebuild clean [--config C | --build-dir D] [--flavor plain|asan|tsan|all] [--dry-run] [target...]`: loads the tree
  as `build` does, makes the same plan, and deletes every file the plan's nodes name as an output (objects, unity files,
  archives, programs, libraries, generated files and step outputs, the `.d` files, the soname symlink a post-command makes, split
  debug files, dSYM directories on macOS, `.pdb`/`.ilk`/`.exp`/manifest files on Windows) for the chosen flavors, and the
  records of those outputs in the build state. With target names, only those targets' own outputs (not what they use). The
  default flavor is the one `build` takes; `all` is every flavor of the tree.
- [ ] What it keeps: the tree's choices file (`vsebuild.conf`), the probe results and the `compile_commands.json` of a
  configure; the test logs and `test-tmp/` stay unless `--tests` is given (it removes `Testing/` and `test-tmp/`). A file the
  plan does not name (a stray file, an older plan's output) is left alone; `--all-files` removes everything in the tree except
  the choices file (the old `rm -rf` plus a configure).
- [ ] Safety: refuses a directory that is not a build tree (no choices file) and never deletes a path outside the tree's
  directory (a symlink is removed, never followed); a failure to delete one file is reported with its path and the exit code
  is not zero, but the other files are still tried.
- [ ] Output: `vsebuild clean: removed N files (M MB) in K directories`; `--dry-run` lists what it would remove and removes
  nothing; a clean tree says `nothing to clean`.
- [ ] The next `build` after `clean` builds exactly what a build of a fresh tree builds (same command count), and `clean` after
  `clean` is a no-op.
- [ ] Tests (`tests/vsebuild`, unit and a `[test.*]` section on a small fixture tree): a built fixture, `clean` removes the plan's
  outputs and keeps the choices file; `--flavor asan` leaves plain's files; a target name leaves other targets' files; `--dry-run`
  removes nothing; a non-tree directory is refused; a symlink out of the tree is not followed; the rebuild count equals the fresh
  build's; the soname symlink and the `.d` files go too. Confirm each new test fails without the code.
- [ ] `docs/guide/build-tool.md`: the `clean` row says what it does (no longer "not yet available"), with its options and the
  line about what it keeps; `tools/vsebuild/cli.cpp`'s help text and the "not yet available" test updated.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected`
  at the end (plain); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a
  reduced run. Build clean (warnings are errors) with Clang and GCC, unity on and off. `scripts/test-phase.sh --all -L docs` (the
  guide page changed). The Windows and macOS file kinds are checked on the PC and the Mac no later than Day 539 (listed in
  `KNOWN-ISSUES.md` until then).
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a
  regression test shown to fail without the fix) or decline each finding with a reason; record the outcome below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push (standing permission).

**Done:** `vsebuild clean` removes a tree's build outputs for the chosen flavors and targets and keeps its configuration, the
tests above pass, the guide page says so, and the day review is recorded.

## Notes

- Where `rm -rf` is still the answer: a tree whose configuration should change (`configure` again) or a moved tree.
- The plan is the list of what to delete, so `clean` needs a tree that still configures; a tree whose build files no longer
  scan is removed by hand (the error says so).

## Post-implementation code review

(To be filled in when the day is done.)
