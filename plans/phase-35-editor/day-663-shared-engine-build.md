# Phase 35 / Day 663 — The Shared C++ Engine Build

**Phase:** [Phase 35 — Editor Tooling](../phase-35-editor.md)
**Depends on:** Day 662.
**Checkpoint:** Game library.

A second shared build beside the C API one.

## Tasks

- [ ] A `vsebuild` option that builds it; the C API library and its export list are unchanged (`abi_check`).
- [ ] Third-party code hidden; GCC gets `-fno-gnu-unique`; game libraries link with `--no-undefined`.
- [ ] Plain, asan and tsan flavors.

**Done:** Both compilers build it, and its export list holds only marked symbols.

## Post-implementation code review

(To be filled in when the day is done.)
