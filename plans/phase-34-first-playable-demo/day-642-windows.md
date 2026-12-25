# Phase 34 / Day 642 — Windows: the Game (the user's PC)

**Phase:** [Phase 34 — First Playable Demo](../phase-34-first-playable-demo.md)
**Depends on:** Day 641.

The game on the second required platform.

## Tasks

- [x] The game builds from a plain PowerShell with MSVC and clang-cl, unity on and off.
- [x] The game plays on Direct3D 12 and Vulkan; the save and the pak are the ones Linux made.
- [x] Fixes to shared code are rebuilt on Linux.

**Done:** The game is played through on the Windows PC.

**Done 2026-12-25.** The user: "the game runs everywhere just fine". Shared fix from the machine: `8b413aa8` (three hidden names stopped the MSVC test build), rebuilt and tested on Linux. Which backends, compilers and unity modes were tried, and whether the Linux save was loaded there, is not recorded.

## Post-implementation code review

The changes made on the machine are reviewed with their Linux rerun; no separate review was run.
