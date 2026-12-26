# Future project — Our Own Build Types, Including Shipping

**Status: a future project, not scheduled (the user, 2026-12-26: "a future plan for our own build types, including shipping").** Written from the build tool's
sources and the guides on 2026-12-26; nothing was built. It takes the next phase number and the next free day numbers when it is scheduled, and `PLAN.md`'s roadmap
and the references to it are updated then. No code is written until the decisions below are taken and the outline is expanded into day files (`CLAUDE.md`, planning
policy).

**Depends on:** Phase 29 (the build tool). The replication project (`plans/future/replication.md`) needs its "shipping" type: the check that compares replicated
values is forbidden in a shipped game.
**Goal:** the build types are the engine's own, each defined by what it is for and by a set of named properties, with a shipping type that holds no development
code; code asks about the properties through one header, never about a compiler macro or a type's name.
**Definition of done:** `vsebuild configure --build-type <ours>` on every platform; a shipping build of the game runs, and a gate proves that what is marked
development-only is absent from it; no source tests `NDEBUG`; the four inherited names are gone or are documented aliases (decision 6).

## What exists (checked 2026-12-26)

- **Four types inherited from CMake** (`docs/superpowers/specs/2026-11-29-build-tool-inventory.md`, row 5): `debug` (the default), `release`, `relwithdebinfo`,
  `minsizerel`. They are optimisation presets (`tools/vsebuild/rules/commands.cpp`): `-g`; `-O3 -DNDEBUG`; `-O2 -g -DNDEBUG`; `-Os -DNDEBUG` (and the `/O`, `/Ob`,
  `/MD` forms on MSVC and clang-cl). None means "shipped".
- **What a type decides today, beyond flags:** `NDEBUG`; the define `ENGINE_BUILD_CONFIG` (the type's name, read by the crash set-up);
  `ENGINE_CRASH_HANDLER_DEFAULT` (0 for `release` and `minsizerel`, 1 otherwise); `.dSYM` bundles on macOS (`debug` and `relwithdebinfo`); tests that exist only in
  some types (`build_types=release,relwithdebinfo` in a `build.conf`).
- **What reads `NDEBUG` in our code:** `log/assert.h` (the defaults of `ENGINE_DEBUG_CHECKS` and `ENGINE_SLOW_CHECKS`, which switch `ENGINE_VERIFY`,
  `ENGINE_UNREACHABLE` and `ENGINE_CHECK_SLOW`; `ENGINE_ASSERT` and `ENGINE_ENSURE` check in every build), `debug/program_setup.cpp` (the crash handler's default,
  the build's name, traces on error lines), `rhi/vulkan/vk_instance.cpp` and `rhi/dx12/dx12_device.cpp` (a `kDebugBuild` constant), one tool and one test.
- **Separate from the type and staying so:** the flavors (plain, asan, tsan), unity on or off, static or shared, the compiler, `--force-debug-checks`.
- **One type per tree:** a tree `build/vse-<configuration>` is configured with one build type. `scripts/package-game.sh` packages from a `Release` tree.
- **No rule yet** forbids testing `NDEBUG` directly: `build_defs.h` and the `platform_neutral_check` gate cover platform, compiler, processor and sanitizer only.

## Proposed shape (a starting point for the design, not decided)

A type is a row of properties; the names of the types are decision 1.

| Property | What it switches |
|---|---|
| optimisation | none, speed, size |
| debug information | in the binaries, in separate files, none |
| debug checks | `ENGINE_VERIFY`, `ENGINE_UNREACHABLE`, slow checks |
| development code | consoles and commands, hot reload, debug drawing, validation defaults, verifiers (replication's comparison check), test hooks, the editor's hooks |
| logging | the lowest level compiled in |
| crash handling | the handler's default, what a report holds |
| link | whole-program optimisation, stripped symbols |

Candidate types, by purpose: one for working on the engine (no optimisation, everything on), one for working on a game (optimised, checks and development code on),
one for measuring (optimised as shipped, counters and profiling on), and **shipping** (optimised, no development code, symbols kept apart). `minsizerel` has no
purpose of its own in this list.

Code asks one header (proposed: `build_defs.h`, as for platform and compiler) with `#if ENGINE_BUILD_<PROPERTY>`, and a gate fails on a raw `NDEBUG` and on a
test of a type's name, as rule 6 of `platform_neutral_check` does for platform macros.

## Decisions for the user, before day files

1. **The types and their names.** How many, and what each is for. The list above has four; shipping is the only one the user has named.
2. **What shipping removes.** Each line of "development code" above is a choice: is there a console in a shipped game, is `ENGINE_ASSERT` still checked (it is in
   every build today), does the crash handler stay on, which log levels remain.
3. **Properties or types in the code.** Code asks about a property (`development code`, proposed) or about the type (`shipping`). Properties let a type change
   without touching code.
4. **How absence is proved.** A marker around development-only code and a gate that searches the shipping binaries for its symbols or strings; or only the
   compile-time switch and trust.
5. **Per target or per tree.** One type for a whole tree (today), or tools and minters built optimised while the engine is built for debugging.
6. **The inherited names:** removed, or kept as aliases of the new types for a time. `build_types=` in the `build.conf` files and `ENGINE_BUILD_CONFIG` follow.
7. **`NDEBUG`.** Still defined for the C library's `assert` in third-party code (proposed: yes, set from the debug-checks property, and never read by our code).
8. **What the tests run.** The closing runs use the default type today. Whether a phase's closing run also builds and runs a shipping tree, on which machines.
9. **Whole-program optimisation and stripping** in shipping: wanted, and measured first (build time, size, speed).
10. **The default type** of `vsebuild configure` (`debug` today).

## Outline (to be expanded into day files, not before)

1. **Design.** A spec under `docs/superpowers/specs/`; the inventory of every place a type or `NDEBUG` is read (the list above, and the third-party build files).
2. **The tool.** The types and their property table in `vsebuild` (`configurations.*`, `rules/commands.cpp`), on the three compiler families; `build_types=` and
   `ENGINE_BUILD_CONFIG` renamed; the bootstrap scripts; `vsebuild explain` says which properties a tree has.
3. **The header and the gate.** The properties in `build_defs.h`; our uses of `NDEBUG` moved to them; the gate against raw `NDEBUG` and type names, with fixtures.
4. **Development code.** The marker, the first things put behind it (decision 2), and the absence check on a shipping tree (decision 4).
5. **Shipping builds of the game.** Symbols kept apart for the crash tools (the `.dSYM`, PDB and split-debug paths), link options of decision 9,
   `scripts/package-game.sh` on the shipping type, the game run and its tests in a shipping tree.
6. **Windows and macOS.** The same on MSVC, clang-cl and Apple clang.
7. **Closing.** `BUILD.md`, the guide pages (`build-tool.md`, `building-and-testing.md`, `foundation-logging-and-assert.md`), `CLAUDE.md`'s commands, the
   full-suite run in the types of decision 8 and the phase review.

## Not in this project

Installers, signing and notarisation, store packaging, patching, per-platform shipping requirements of consoles and phones, and profile-guided optimisation.

## Notes / open questions

- A shipping build changes floating-point code generation only if its flags do; the bit-exact rules (physics, navigation: no FMA contraction, no fast-math) hold in
  every type and the state-hash tests must pass in a shipping tree.
- The vendored libraries keep their own flags (`third_party/` is outside the warning rules); which of them read the build type is part of the inventory.
- Budgeted script worlds run interpreter-only and trusted ones may JIT (`script.jit`); that is a setting, not a build type, and stays one.
