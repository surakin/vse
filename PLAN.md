# PLAN.md — Master Plan (Visual Storm Engine, VSE)

## Mission

**Build a general-purpose, AAA-capable game engine from scratch** that
matches and then surpasses the established commercial engines on
capability, performance and platform reach, until choosing it is the
obvious call.

Studios have long treated certain things as the cost of doing business:
stutter that ships because nobody could afford to fix it, shader
compilation that happens on the player's machine, licensing terms that
change under a shipped product. Here they are treated as defects. Shaders
are compiled offline and never at runtime, assets are minted rather than
cooked, and frame-time predictability is a design requirement, not a
post-launch patch.

This is an insanely ambitious goal, and it will probably not be fully
achieved. That is not a valid reason for not even trying: every system
built along the way is worth having on its own, and the attempt is the
point.

The approach: no third-party convenience libraries, hand-written core
systems, built directly on the OS/distro's own system libraries and the
compiler.

## Headline objectives

1. **From scratch, on core system libraries.** Zero third-party
   *convenience* dependencies — no SDL/GLFW/Boost/C++ STL/etc. What's
   external to this project is the compiler, and the OS/vendor boundary:
   raw syscalls, libc, the reference Wayland/X11 client libraries
   (`libwayland-client`, `libX11`/`libxcb`), Win32, Cocoa, and GPU driver
   entry points. Foundation-layer code (allocators, containers, string,
   math) is still hand-written rather than reached for from libc, for
   control/performance/learning — but linking libc itself is not banned.
2. **Multi-platform, multi-API.** Windows, Linux, macOS, Android, iOS, Xbox,
   PS5. RHI abstraction over Vulkan, DX12, and Metal as first-class backends.
   Linux + Vulkan is the lead platform during core development.
3. **Unreal project import.** Able to load a real, unmodified Unreal Engine
   project's content — meshes, textures, materials, levels, and eventually
   Blueprint gameplay logic — directly into this engine, without Epic's
   editor tools. The offline import tool links a DLL built from Unreal's
   own source to do the parsing (assumption #6) — scoped to that tool,
   never shipped in the engine/game runtime. This is a headline
   differentiator, not an afterthought. Its work is not scheduled: it is a future project since 2026-12-26 (below).

This is a solo, AI-assisted effort with no fixed calendar — progress happens
in whatever increments of time/credits are available. The plan is written
as small, resumable, independently-verifiable units of work.

**This plan is a living document, not a spec to freeze.** A project this
size cannot be fully planned up front — scope, architecture decisions
(e.g. the dependency policy in assumption #1), even phase boundaries will
keep changing as implementation reveals what the earlier planning got
wrong. "Settled," as used in `CLAUDE.md`'s "don't write code until the
plan is settled" rule, means *Phase 0 is detailed enough to start* — not
that every later phase is final or that the plan stops changing once
coding begins. Expect ongoing edits throughout the project's life, not
just during this initial planning pass.

## How this plan is organized

- **This file (PLAN.md)** is the index: mission, principles, architecture,
  the phase roadmap, and a running progress log. It does not contain
  day-by-day tasks.
- **Each phase has its own index file under `/plans`**
  (`plans/phase-NN-name.md`): Depends-on/Goal/Definition-of-done, links to
  that phase's day files in order, and Notes/open questions. It does not
  contain the day tasks inline.
- **Each day-sized task has its own file**, under
  `plans/phase-NN-name/day-NN-slug.md`, broken into specific,
  individually checkable sub-tasks — not one paragraph for the whole day.
  Near-term phases (00, 01, 02 so far) are the ones expected to have
  these; Phases 0-2 are all written this way. Later phases are scoped at
  the goal/deliverable level and get expanded into day files once the
  prior phase completes and reality has had a chance to correct the plan
  — but that expansion, and its commit to the repo, has to happen
  *before* the phase's work starts, not alongside it. No phase is
  startable while it's still at goal/deliverable level, or while its
  days are still undifferentiated paragraphs rather than files of
  specific sub-tasks.
- Every task has a **Done condition** — something concrete and checkable.
  If a task can't be checked, it isn't finished.
- Check off tasks (`[x]`) in the day files as they complete. Don't reorder
  or delete finished work — it's the project's history.
- When a task turns out wrong-sized or based on a bad assumption, stop and
  edit the plan before continuing rather than silently drifting from it.

## Assumptions & scope notes (please correct if wrong)

Taken to an absolute literal extreme, "zero dependencies" is an infinite
regress (you'd have to fabricate your own transistors). These
interpretations keep it buildable — flag any that don't match intent:

1. **The OS/vendor contract, including core system libraries, is not a
   dependency.** Raw syscalls, the ELF/PE dynamic loader, libc, the
   reference Wayland client library (`libwayland-client`) and X11 client
   library (`libX11`/`libxcb`), Win32, Cocoa, and the Vulkan/DX12/Metal
   driver entry points are all in scope — they ship with the OS/distro
   itself, the same unavoidable boundary as a syscall. What's still out of
   scope is third-party *convenience/abstraction* libraries built on top
   of that boundary for game-dev ergonomics — SDL, GLFW, Boost, the C++
   STL, etc. The line: "part of the base OS/distro" is fine, "a library
   that wraps a core system library for convenience" is not.
2. **libc is allowed, but the foundation layer still hand-rolls its own
   allocators, containers, and string handling** — for control,
   performance, and as a learning/portability exercise, not because
   linking libc is forbidden. Where calling libc directly is simpler and
   doesn't duplicate something the foundation layer already owns (e.g.
   wrapping a raw syscall, calling an OS API), that's fine. On Windows the C library is the Universal C Runtime (UCRT), linked dynamically
   like libc on Linux (Phase 13; the phase file's earlier "no CRT" wording was wrong). **Amendment 2026-11-07 (Phase 10):** the C++ standard library's
   containers, strings, smart pointers, `std::function`, algorithms and streams are not used in `engine/`, `game/`, `tools/` or tests; the
   engine's `String`, `Vector`, `HashMap`, `UniquePtr`, `Span`, `Sort` and the `byte`/`u8`..`u128` vocabulary replace them, and the
   `std_container_check` gate (replaced by `std_usage_check` in Phase 16, assumption #23, which extends the rule to the whole standard and C library) enforces it (exceptions: the nlohmann/json boundary of `tools/shader_mint`, the aliases in `types.h`,
   Catch2's printers, and the older test directories, allow-listed with counts). **Amendment 2026-11-03:** `memcpy`/`memset`/`memmove`/`strlen`
   are no longer hand-rolled — the Phase 0 Day 3 `mem/mem.cpp` overrides of
   libc's own symbols were removed in favor of `<cstring>`, since they
   silently replaced libc's optimized versions for every linked library
   (libwayland/libX11/libxkbcommon) and conflicted with standard headers.
   `-fno-builtin` was dropped with them. **Scalar math
   functions** (`sqrt`/`sin`/`cos`/`acos`/`atan2`/etc.) call `<cmath>`
   directly rather than being hand-rolled — these are well-understood,
   already-optimal solved problems where a from-scratch version buys none
   of the control/performance/learning upside that justifies hand-rolling
   allocators or containers, and a subtly-wrong hand-rolled version is a
   correctness risk with no offsetting benefit. Vector/matrix/quaternion
   *types* (`Vec3`, `Mat4`, `Quaternion`, etc.) are still hand-rolled —
   it's their scalar building blocks that come from `<cmath>`, not the
   types themselves. **Concurrency primitives are the same category as
   scalar math, used directly rather than hand-rolled or wrapped in a
   custom engine type:** `std::thread`, `std::mutex`,
   `std::condition_variable`, `std::atomic`, and C++20 coroutines
   (`std::coroutine_handle`, `co_await`/`co_yield`) come straight from
   the standard library. Unlike Vulkan/DX12/Metal or Wayland/X11 —
   genuinely different platform-native APIs an RHI/window seam has to
   paper over — `std::thread`'s family is already the portable
   abstraction across every target platform this engine ships to, so a
   custom wrapper layer would just be re-solving a problem the standard
   library already solves correctly, the same trap as hand-rolled trig.
   `std::thread`'s constructor can throw `std::system_error` on failed
   thread creation; under this project's `-fno-exceptions`, that
   surfaces as `std::terminate` (an abort) rather than a catchable
   error — acceptable, since failed thread creation is an unrecoverable
   resource-exhaustion condition regardless of who calls into the OS
   for it. STL containers/algorithms remain unused regardless — this
   carve-out is for `<thread>`/`<mutex>`/`<atomic>`/`<coroutine>`
   specifically, not blanket STL approval. Exceptions and RTTI remain
   unused/disabled project-wide, independent of the libc question. **Resolved:** Phase 0 links libc normally from Day 1 — no
   `-nostdlib`/`-ffreestanding` — and its OS-interaction layer (Day 2)
   wraps libc functions directly (`write`, `read`, `open`, `close`,
   `mmap`, `munmap`, `mprotect`, `exit`) behind engine-named functions,
   rather than hand-rolling raw syscalls via inline assembly. This was
   previously left open pending Phase 1's `libwayland-client` linkage
   forcing the question anyway; no reason to defer it that long once the
   policy above already settled it. The wrapper layer still earns its
   keep as the seam later OS ports (Windows/macOS) implement against with
   their own native calls, same pattern as every other backend
   abstraction in this plan (RHI, window, resource, scripting).
3. **Linux window/input targets Wayland as the primary protocol, X11 as a
   fallback backend — both via their reference client libraries
   (`libwayland-client`, `libX11`/`libxcb`)**, not a hand-rolled
   wire-protocol client. Wayland is where the Linux desktop is heading and
   X11 is progressively being phased out by distributions, so Wayland gets
   built first; the X11 backend exists so the engine still runs on
   systems/WMs that haven't moved. Both backends conform to one internal
   window/input interface so upper layers never know which one is active.
   This resolves what was previously an open risk: Vulkan's WSI
   surface-creation extensions (`VK_KHR_wayland_surface`,
   `VK_KHR_xcb_surface`) take `libwayland-client`/`libxcb` object types
   directly, which is now simply "the type we already have," not a
   narrow driver-contract exception.
   **Phase 15 Day 186 adds `libXcursor` and `libXi`** to the X11 backend: both are X.org client libraries of `libX11`'s own family, installed with
   it on every X11 system, used for the cursor theme and ARGB cursors (`libXcursor`) and for XInput 2 raw motion while the pointer is locked
   (`libXi`); the Wayland side uses only protocol bindings generated from `wayland-protocols` (cursor shape, pointer constraints, relative
   pointer), committed like xdg-shell, and does not use `libwayland-cursor`.
   **Day 187 adds `libXfixes`** (same family; selection-owner notifications, so a clipboard change by another program is seen) and the Wayland
   `primary-selection-unstable-v1` bindings, generated and committed the same way; the clipboard itself uses `wl_data_device` and the X11 selections.
4. **Images/assets start custom; shaders use an existing offline
   compiler (see #18).** A general PNG/JPEG importer is its own large
   project, so early phases use custom binary asset formats from our own
   offline tools. Writing our own GLSL/HLSL compiler is likewise out of
   scope for now, but that does not mean hand-writing SPIR-V: shaders are
   authored in a high-level language and compiled offline by an existing
   dev-time tool (assumption #18). GPU-native compressed texture formats (BCn/ASTC) are
   treated as hardware formats (same boundary as the GPU driver), so
   decoding them ourselves is in scope without counting as "a library."
   **Amendment (2026-11-14, the user): glTF 2.0 import is in scope, as an in-memory importer library** (`engine/asset_import`, Phase 22 Days 335-338; the offline `asset_mint import-gltf` is a thin command over it): the runtime libraries still read only the engine's own formats and never depend on the importer; an application that imports at run time (the host: `.glb` bytes in, blobs into a `HostMemoryBackend`) links it. It parses glTF with a vendored JSON library (chosen by a spike at the start of Day 335, yyjson by default; the input may be hostile, so no exceptions and no abort; the user did not want a hand-written parser) and decodes PNG and JPEG images with vendored decoders (assumptions #17 and #19).
5. **Unreal import targets uncooked editor-format projects**, i.e. a real
   `Content/` folder from an Unreal *project*, not a shipped/cooked game's
   IoStore chunks — importing a project's authored content is the stated
   objective; reverse-engineering a shipped game's obfuscated runtime
   format is a different (and out of scope) problem.
6. **Unreal asset parsing links Unreal Engine's own code (built as a DLL),
   not a from-scratch reverse-engineered parser.** Superseded: the earlier
   plan to reimplement the `.uasset`/`.umap` container format from
   community reverse-engineering docs (UAssetAPI/FModel/CUE4Parse) as a
   from-scratch parser. Instead, the offline Unreal-import tool (Phases
   24-25) links a DLL built from Unreal Engine's own source and drives its
   real `UObject`/package-loading system to load a project's content —
   correctness comes from the source, not RE guesswork, and it's far less
   work than reimplementing UE's serialization format by hand. This
   dependency is scoped to the offline import tool only, the same
   "dev-time, not runtime" category as CMake (assumption #8): the shipped
   engine/game binary never links or ships the Unreal DLL.
   **Open risk, not yet resolved:** Unreal Engine's source/binaries are
   governed by Epic's UE EULA, which is source-available under specific
   license terms, not permissively-licensed open source, and has its own
   rules about how UE code can be used and redistributed. Given this
   project's stated mission is to build a competing engine, the EULA
   terms need an actual review before the Unreal asset import project work starts — don't assume
   this is fine by default.
7. **First target CPU/ABI: x86-64 Linux, System V ABI.** Since Phase 13 also **Windows x64** (the Microsoft x64 calling convention,
   MSVC and `clang-cl` with the MSVC ABI). ARM64 is handled when a platform phase needs it (no Windows ARM64 build yet). **First target Unreal version: UE 5.3+** (property serialization
   has been relatively stable since unversioned properties landed in 4.25).
8. **Build tooling is a dev-time dependency, not a runtime one — our own tool, `vsebuild` (built in Phase 29, 2026-11-29 to 2026-12-15; CMake deleted on Day 539).**
   "Zero third-party dependencies" governs what ships inside the engine/game binaries, not the tool that invokes the compiler to produce them (same
   boundary category as the compiler itself). Phases 0-28 ran on CMake so early work was not blocked reinventing a build system; the user then
   decided ("I don't want to rely on cmake shenanigans for the future of the project", 2026-11-29) and Phase 29 replaced it. **As built:**
   `tools/vsebuild`, bootstrapped by `bootstrap.sh` or `bootstrap.ps1` in one compiler command, **scans** `engine/`, `game/`, `tools/` and `tests/`
   and decides the targets by itself (a module of `tools/module_deps_check/modules.txt` is a library, an entry point a program, a directory under
   `tests/` a Catch2 executable; links follow the includes); it runs the build itself (no Ninja or Make) with a recorded state, runs the tests
   (`vsebuild test`, with `scripts/test-phase.sh` as its wrapper) with the phase selection, the labels and the markers the CMake build had, and
   writes `compile_commands.json`, the installed engine and the editor files. **A `build.conf` is optional**: it exists only where the scan is wrong
   or a fact cannot be read from the files (a define, a system library, a generated step, a test that runs a program, every vendored library),
   and it starts with the reason; `no_cmake_check` fails on any CMake file in the tree. **Not built:** building for another operating system from
   one machine (a configuration refuses it), and IDE project generators (below, "Future projects"). Guide: `docs/guide/build-tool.md`; tutorial:
   `docs/tutorials/build-the-engine-with-vsebuild.md`; design: `docs/superpowers/specs/2026-11-29-build-tool-design.md`.
9. **The engine is named Visual Storm Engine (VSE) (decided 2026-11-20).** The C++ namespace is `vse` (lowercase, one sub-namespace per module) and
   the CMake project is `vse`. The `ENGINE_*` macros, the `engine_c` C API (`engine_c.h`, the ABI snapshot) and `libengine` keep their names on purpose,
   so the C ABI did not change. Until then a placeholder name (`engine_placeholder`) was used everywhere a name was needed.
10. **Logging must not repeat Unreal's log-spam problem.** The Phase 0
    logging system (Day 9) is designed from the start with named
    channels/categories, independent per-channel verbosity and
    enable/disable, and per-user configuration (overridable at startup
    without recompiling) — not bolted on after the fact once every
    subsystem is already logging unconditionally. Channels default to a
    conservative verbosity rather than "log everything."
11. **Every target platform — desktop, mobile, and console — is considered
    in interface design from day one, even though only Linux is
    implemented before Phase 13.** Implementation still follows the
    roadmap order (Linux → Windows/macOS → Android/iOS → consoles), but
    that's a build-order decision, not a design-scope one: the
    platform-layer and engine-facing interfaces (window, input, threads,
    files, time — see architecture layers below; windows and input are `engine/platform/`) must be shaped so that
    *no* later platform backend (Phases 13 and 21 and the future mobile and console ports) ever forces a redesign of
    already-built engine layers, mobile/console included. Concretely,
    this means anticipating things Linux/desktop alone wouldn't surface
    even before those backends are implemented: touch/gamepad input
    alongside keyboard/mouse in the input model, app-lifecycle
    suspend/resume/low-memory events alongside open/resize/close in the
    window model, sandboxed/permissioned file I/O, and not assuming a
    keyboard/mouse or a traditional filesystem are always present.
    Interface shapes also shouldn't bake in Linux/Wayland-only concepts
    (e.g. compositor-specific semantics) where any other platform
    obviously needs to fit the same seam. When a later phase's concrete
    constraints (a specific console SDK, an NDA'd requirement) genuinely
    couldn't have been anticipated, that's a real exception to flag and
    fix explicitly — not something to design around casually.
    **Order (changed 2026-11-05):** the Windows and macOS ports (Phases
    12 and 13) now come right after the renderer core, so the RHI and the
    platform seams are tested against a second and third backend while
    they are still small. **Open, not decided:** how Phases 14-31 (text,
    UI, ECS, physics, audio, assets, scripting) keep the Windows and
    macOS builds working — a closing day in each phase that ports its
    platform-dependent parts, or a periodic catch-up phase. Decide when
    Phase 21 completes; record the answer here.
    **Proposed on Phase 21 Day 312 (2026-11-13), waiting for the user's
    confirmation:** every later phase gets a macOS day, as it has a
    Windows PC day (its platform-dependent parts ported and its suites run
    on the Mac in three flavors, with the arm64 compile check), and the
    closing full run of every phase includes the Mac beside the Linux
    machine and the PC. Phase 21 showed the cost of the alternative: Days
    310, 324, 326 and 327 caught up with modules the main line had built
    meanwhile (the CPU modules, text and UI, networking), each finding
    platform behavior the main line's tests had assumed (an `accept` that
    drops the connection, loopback that frees room late, a `float3` that
    is 16 bytes).
12. **The resource system (Phase 22) has pluggable storage backends and
    versioned per-type binary formats.** Resources are loaded through a
    backend abstraction — pak-file (packed archive), filesystem (loose
    files, for fast dev iteration without repacking), and network
    (streamed from a remote source) — so upper layers never know which
    one served a given resource, same pattern as the RHI and the
    Wayland/X11 window backends. Every resource type (mesh, texture,
    material, level, ...) owns its own binary format with an explicit
    version header. **Amended 2026-11-13 (the user): loading performance is
    paramount, load-time conversions are discouraged, and upgrades are
    enforced offline** — the runtime loads the current version of every
    format only and refuses an older one (naming `asset_mint remint`); the
    upgrade chains live in the tool, not in the game; blobs are laid out
    for direct GPU upload (aligned, GPU-native formats, mips pre-generated,
    references resolved) so a load is one read and one upload, and a
    counter of load-time conversions must stay zero. This replaces the
    earlier wording that the runtime loader supports old versions, and
    resolves the versioning/migration question Phase 22 flagged as open. **Also amended 2026-11-13 (the user): a resource dependency can
    never be broken** — stable ids with the path as an alias, typed references
    resolved at mint time, a standard dependency section in every blob, atomic
    closure loading and no silent fallback (`plans/phase-22-asset-pipeline.md`). Binary is the default and required format
    engine-wide; a parallel text format is optional per type, added only
    where it earns its keep (chiefly where hand-editing or VCS-friendly
    merging matters, e.g. levels/scenes) — the offline mint converts
    between the two, and the binary form stays what ships.
13. **Gameplay scripting embeds real, well-known languages instead of a
    custom bytecode VM — starting with Lua via LuaJIT.** Deliberate
    exception to the "no third-party convenience dependencies" line
    (assumption #1): reimplementing a competitive language runtime plus
    JIT compiler from scratch is a categorically different, highly
    specialized undertaking from the OS-facing plumbing (windowing, RHI)
    this project otherwise reimplements — it's decades of compiler
    engineering with no engine-differentiating value in redoing it,
    unlike SDL/GLFW (thin convenience wrappers over things we're already
    building ourselves, where reimplementing *is* the point). LuaJIT
    ships inside the runtime engine/game binary — unlike CMake or the
    Unreal DLL, which are dev-time/import-tool-only — but its license
    (MIT) imposes no meaningful restriction, unlike the Unreal EULA
    question in assumption #6. Phase 27's scripting subsystem is designed
    with a pluggable language-backend seam (matching the pattern already
    used for the RHI, resource, and window backends) so more "well-known
    languages" can be added later as additive backends, not a redesign.
    the Unreal Blueprint importer targets this scripting subsystem
    (transpiling Blueprint graphs into Lua) instead of a custom VM.
    **Open note, not yet resolved:** LuaJIT's JIT (runtime code
    generation) is disallowed on iOS App Store builds and typically on
    console certification; LuaJIT has an interpreter-only fallback mode
    for those. Phase 27's embedding should keep JIT-vs-interpreter a
    platform-config choice, not an API change (ties to assumption #11) —
    exact handling is deferred to Phases 21/31.
    **Amendment (2026-11-17, the user): scripted gameplay is multithreaded.**
    Users are not limited to single-threaded script execution as in
    Unreal. Scripts run in `P` partitions (a setting, default 64,
    independent of the thread count), each owning one Lua state used by one
    job at a time; Lua objects never cross states; scripts read the world
    as of the tick start and change it through per-partition command
    buffers merged in a fixed order at sync points, so the world state is
    identical for any thread count; parallel pure work is started from
    scripts through task states (`task.run`, `task.parallel_for`); there
    are no synchronous cross-entity calls and no shared mutable script
    state. Details in `plans/phase-27-scripting.md` (Days 444-477).
    **Final design (Day 477):** built as described, see assumption #31 for the model, its limits and the measured cost.
14. **Unreal import is sequenced after multiplatform
    support (Phases 13 and 21 and the future mobile and console ports), not immediately after the asset pipeline
    (Phase 22).** Originally Phases 13 and 14 in an earlier draft's
    numbering (superseded by this reordering itself, not part of the
    current roadmap); moved so the engine reaches
    Linux+Windows+macOS/iOS+Android+console viability first, with Unreal
    import — the largest, most self-contained body of work in the plan —
    layered on afterward rather than gating or getting entangled with
    porting work. Assumption #11's "no platform ever forces a redesign"
    guarantee already meant this reordering needed no interface changes
    to the phases that existed then; it's a pure roadmap-order change.
    (The Windows and macOS ports were later pulled forward to Phases 13 and 14, and on 2026-11-08 the macOS port was postponed to Phase 21,
    right after the renderer core — see the 2026-11-05 progress-log
    entry; Android, iOS and consoles stay after Scripting, with Unreal
    import after them.)
15. **The job system (Phase 2) is its own layer above Platform, and jobs
    are C++20 coroutines — not stackful fibers.** The engine is heavily
    multithreaded by design, so every later multithreaded subsystem (ECS
    parallel system scheduling, renderer command recording, physics,
    audio, asset streaming) needs a shared, portable way to fan out and
    join work rather than each hand-rolling its own thread pool. Phase 1
    Day 15 owns worker-thread creation using `std::thread`/`std::mutex`/
    `std::condition_variable` directly (assumption #2 — these are
    already portable, not OS-specific, so there's no per-platform piece
    to isolate here the way Vulkan/Wayland need one); the work-stealing
    scheduler built on top of those primitives is a portable algorithm,
    so it gets its own layer between Platform and RHI — the same
    relationship RHI already has to Platform's raw Vulkan driver-loading
    (Day 17).
    Stackful fibers were considered for job suspension (letting a worker
    thread pick up other work while a job waits on a dependency) but
    rejected: fiber context-switching requires manipulating raw
    register/stack state at some level, which is either hand-written
    per-ABI assembly (contrary to this phase's whole point — being
    portable) or a wrapped OS-native facility (`ucontext` on POSIX, Win32
    Fibers on Windows, with macOS/iOS support unresolved) — a new
    per-platform dependency to track for every future port. Instead, jobs
    are authored as C++20 coroutines: waiting on a dependency is
    `co_await` on a `Counter` awaitable, which suspends the coroutine and
    returns control to the scheduler without blocking the OS thread. This
    is pure standard C++ — nothing OS- or ABI-specific anywhere in this
    phase — and the same mechanism doubles as the async-I/O primitive
    (Phase 22's asset streaming), rather than needing a second suspension
    mechanism alongside fibers. Coroutine-frame allocation is routed
    through a Foundation pool allocator (via `promise_type::operator
    new/delete`) rather than the global default `new`, keeping the
    no-malloc-by-default rule intact.
16. **Test tooling is a dev-time dependency, not a runtime one — Catch2
    v3 for the test harness.** Superseded: Phase 0's test harness day
    (Day 15 as of the Unicode string support insertion; Day 12 when this
    assumption was first written) originally planned a hand-rolled,
    framework-free test runner, on the theory
    that "zero third-party dependencies" applied to test tooling the
    same as everything else. Reconsidered: test binaries are dev/CI
    artifacts that never link into the shipped engine/game binary — the
    same "dev-time, not runtime" category as CMake (assumption #8), and
    an even cleaner case than Lua/LuaJIT (assumption #13, which does
    ship at runtime). Reimplementing a test framework's discovery/
    assertion/reporting machinery has no engine-differentiating value,
    unlike the OS-facing systems (allocators, containers, RHI) this
    project exists to hand-roll. Catch2 is vendored into the repo under
    `third_party/catch2` (a pinned release's source tree, not a
    submodule) rather than fetched via CMake `FetchContent`, for fully
    offline/reproducible builds — the tradeoff being repo size and
    manual updates instead of a floating/network dependency at
    configure time. v3 (compiled library, actively developed) was
    chosen over v2 (single-header, maintenance-mode) despite v3 being
    the more involved vendoring story.
    **Technical note:** Catch2's `REQUIRE`/`CHECK` macros are
    exception-based; since the engine/game runtime libraries build with
    `-fno-exceptions` project-wide (Day 1), exceptions are enabled only
    for the test executable target(s), not the `foundation` (or any
    later engine) library target itself — production code under test
    still compiles and runs exception-free. Whether `-fno-rtti` also
    needs a test-target carve-out is unverified until Day 15 actually
    builds against Catch2 — flagged there, not assumed here.
17. **Font rendering (Phase 14) is backed by FreeType — a deliberate,
    individually-justified third-party dependency exception, the same
    category as Lua/LuaJIT (assumption #13), not Catch2 (assumption
    #16, dev-time only).** FreeType ships inside the runtime engine/
    game binary: it parses font files (TrueType/OpenType/Type1/etc, a
    genuinely complex format family with decades of hinting-algorithm
    and rendering-edge-case history behind it) and rasterizes glyph
    outlines to bitmaps. Reimplementing a font rasterizer from scratch
    has the same "solved problem, no engine-differentiating value"
    profile the Lua and Catch2 decisions were made on — unlike the
    OS-facing systems (allocators, containers, RHI, the job scheduler)
    this project exists to hand-roll.
    Vendored as source under `third_party/freetype/` (a pinned release,
    built from source alongside the engine — same pattern as Catch2,
    assumption #16), not linked against a distro-provided
    `libfreetype.so`: unlike `libwayland-client`/`libX11` (assumption
    #3, the reference client libraries *for the OS's own display
    protocol*, guaranteed present on every Linux desktop this engine
    targets), FreeType is a portable third-party library that happens
    to often be preinstalled on desktop Linux, but isn't guaranteed
    present the same way on every platform in this project's roadmap
    (Android, iOS, consoles — the future mobile and console ports) — the same reasoning that
    put LuaJIT under vendored/embedded rather than system-linked.
    **Amendment (2026-11-10, the user's decision): libpng and zlib are vendored with FreeType by the future 3D text project (`plans/future/3d-text-and-color-glyphs.md`, its libpng day)** (source under `third_party/libpng/` and `third_party/zlib/`, pinned by version and SHA-256 on that day, portable C only), used only by FreeType (`FT_CONFIG_OPTION_USE_PNG`) so the PNG strikes of `CBDT`/`sbix` colored-glyph fonts decode; nothing else in the engine includes their headers. Same justification as FreeType (a solved problem with a long security history); any other use needs its own entry: **Phase 22's glTF importer (2026-11-14, the user) is that entry: the same pinned zlib and libpng sources are vendored on Phase 22 Day 338, ahead of the 3D text project, and linked into `asset_mint` only (assumption #19); the 3D text project Day 353 then enables PNG in FreeType from the same sources.**
    **Pinned (Phase 14 Day 175): FreeType 2.15.0** (`freetype-2.15.0.tar.xz`, SHA-256 `93cd47eb719c325107f2d3cf087d06299e944c3b48a40b55537302304dea1dd5`),
    used under the **FreeType License (FTL, BSD-style with a credit clause; the license text is `third_party/freetype/docs/FTL.TXT`; the credit line goes into the notices file a first release adds, filed in `KNOWN-ISSUES.md`)**, not the GPLv2
    alternative. The engine builds TrueType and OpenType/CFF outlines, the smooth rasterizer and the auto-hinter only (no Type 1, PCF, BDF, SVG, WOFF/zlib,
    PNG, HarfBuzz); every block FreeType allocates comes from the engine's heap through a counting `FT_Memory`; and one file, `engine/text/font_freetype.cpp`,
    names FreeType (the `platform_neutral_check` library boundary). The font the engine ships is Liberation Sans Regular (SIL OFL 1.1, `assets/fonts/`).
    **Scope for Phase 14:** font parsing, glyph rasterization/hinting,
    and glyph-atlas packing (uploaded through the Phase 4 RHI as a
    texture) are FreeType's job. Text *shaping* for complex scripts
    (Arabic/Indic joining and reordering, contextual ligatures) is
    explicitly out of scope for Phase 14 — that's HarfBuzz's problem
    domain, a separate library this plan does not commit to yet.
    Phase 14 targets Latin-script-family text correctly (the common
    case for this project's near-term game/editor UI needs) using
    FreeType's per-glyph advance-width metrics directly; cursor
    placement, line-break candidates, and multi-codepoint clusters
    (combining marks, emoji ZWJ sequences) reuse the foundation
    string module's existing grapheme-clustering support (Days 10-12)
    rather than duplicating that logic. Revisit HarfBuzz if/when a
    real complex-script requirement shows up (flagged, not assumed
    needed).

18. **Shader toolchain: Slang via `slangc` (GLSL retired on Phase 5 Day 70).** Shaders are never compiled at runtime in a shipped
    build: the engine loads precompiled bytecode (SPIR-V, and DXIL since Phase 13; AIR `.metallib` in Phase 21), so no shader compiler is linked
    into the engine/game binary. **Phase 13:** `slangc` mints DXIL from the same sources (with `dxc`'s `dxcompiler.dll` and `dxil.dll` from
    the Windows SDK), committed as `*.dxil.inc` beside `*.spv.inc`; shaders carry one blob per format (`rhi::ShaderBlobSet`) and a device
    takes the one its `DeviceCaps::shader_format` names; the D3D12 build of each shader negates clip-space Y (`ENGINE_CLIP`), and D3D12
    reads the object index from an instance-rate stream (no base instance). **Phase 21 Day 299:** the third format, an AIR-only
    executable `.metallib` per shader and permutation key, committed as `*.metallib.inc` with the exported entry name (`main_0`), minted
    on a Mac by `tools/metal_mint` from `slangc -target metal` through the driver's compiler (the interim, pending route of Day 282); the
    Metal build shares D3D12's clip-space flip and object index stream, `register()` is emitted for D3D12 only (`ENGINE_REGISTER`), and
    each binding's Metal slot is in the reflection. **Day 302:** each `.metallib.inc` carries its slot table (`rhi::ShaderSlotTable`), so
    the Metal backend binds by the minter's slots, not by reflection at run time. **Day 309:** `shader_mint` refuses a block whose
    field offsets differ between the SPIR-V and Metal builds (a `float3` is 16 bytes in Metal; `shaders/README.md`).
    The compiler is a dev-time tool in the same boundary category as
    CMake and the C++ compiler (assumption #8) and Catch2 (#16).
    - **Phase 4 (historical, retired):** shaders were GLSL 4.50 sources
      (`*.vert`, `*.frag`, `*.comp`) under `shaders/`, compiled by
      `glslc` (distro `shaderc`) and checked with `spirv-val`,
      then embedded by our own `spv_embed` tool (folded into `shader_mint` on Phase 5 Day 71) into committed
      `*.spv.inc` word arrays. The tools are optional: a checkout without
      them builds from the committed arrays, and a ctest recompiles and
      compares only when they are present. Hand-written SPIR-V assembly
      was never used.
    - **Settled 2026-11-04 (for Phase 5 on): Slang.** The long-term source
      language is Slang, compiled offline by `slangc` to SPIR-V now and to
      DXIL/HLSL and MSL when Phases 13 and 21 need them, with Slang's reflection
      and specialization feeding the material system. Chosen for
      platform portability: one source for Vulkan, D3D12/Xbox, Metal and
      Android, with HLSL/GLSL output for console vendor compilers, built-in
      reflection and permutations. Rejected: GLSL + SPIRV-Cross (weakest
      source language on every non-Vulkan target, lossy cross-compilation),
      HLSL + dxc (runner-up; safest on consoles but no built-in
      permutations and MSL still goes through SPIRV-Cross), a custom
      front-end (a compiler is its own project). Slang stays an offline dev
      tool in the same boundary category as CMake and `glslc` were (#8,
      #16): nothing is linked into the runtime, and compiled outputs
      (`*.spv.inc` plus reflection) stay committed so a checkout without
      `slangc` still builds. **Done:** the Phase 4 GLSL shaders were ported on
      Phase 5 Days 69-70 (`slangc` v2026.18.2, flags and pitfalls in
      `shaders/README.md`); the Slang output reproduced every golden image
      unchanged, and the GLSL sources and the `glslc` path were removed on
      Day 70. Open items for Phases 13 and 21: Metal renames an entry point
      called `main`, and no Slang flag flips clip-space Y for HLSL/Metal
      (see `shaders/README.md`, "Other targets"). How the Metal output becomes precompiled `.metallib` files: **Interim, pending (the user's decision, 2026-11-10, Phase 21 Day 282): `.metallib` files are minted on the Mac through the driver's own compiler with the undocumented `-[MTLLibrary serializeToURL:error:]`, until the user has a new Mac;** then the route is decided again (Xcode's `metal`/`metallib`, or Apple's Metal Developer Tools for Windows). The documented driver route (`MTLDynamicLibrary`) was rejected by the spike: a dynamic library's entry points cannot be used as pipeline functions. The interim route's limits: the API is
      private and may change with any macOS update; each file records the minting macOS's compiler version and target (`air64-apple-macosx15.8.0`
      on the developer's Mac), so bytes are reproducible only on the same macOS build, and loading on older macOS versions and Apple silicon is
      unverified (`plans/phase-21-macos-metal/day-282-spike-metallib-without-xcode.md`, `KNOWN-ISSUES.md`).
    - The RHI already takes bytecode (`ShaderDesc` holds SPIR-V words); the
      Day 67 portability review (section 3) found that a per-backend blob
      would add a format tag to `ShaderDesc`, and that any translator must
      flip clip-space Y for D3D12/Metal. Neither blocks Phase 5.

19. **Offline tools may use a vetted third-party library where the job is
    solved and has no engine-differentiating value - starting with
    nlohmann/json in `tools/shader_mint` (decided 2026-11-05).** The Day 71
    shader mint tool must read `slangc -reflection-json` output. Writing a
    JSON parser is not what this project exists to hand-roll, so the tool
    uses nlohmann/json v3.12.0 (MIT, single header), vendored as source under
    `third_party/nlohmann_json/` (same pattern as Catch2, #16: pinned
    release, no submodule, no `FetchContent`). Scope, which is what makes
    this an exception and not a loophole: the library is linked into
    **offline tools only** (today `shader_mint`), never into the engine, a
    game, the renderer or any engine test target (the tool's own tests link it), and the tool's output (the
    committed `*.spv.inc` / `*.refl.inc`) is what the engine consumes, so
    a checkout still builds without `slangc` and the engine binary
    contains no JSON code. The tool is built exception-free like the rest
    (`-fno-exceptions`; the library then aborts only on programmer errors,
    which the tool avoids by checking types and using `value()`/`contains()`
    accessors and `parse(..., allow_exceptions=false)`). Because that library
    is built on `std::string` and the standard containers, the offline tool
    (and only the tool and its tests) also uses `std::string`, `std::vector`
    and `<algorithm>`; the rule against the STL applies to the engine's
    runtime libraries, which stay on the foundation containers. Any further
    third-party library in a tool or in the engine still needs its own
    justified entry here.
    **Amendment (2026-11-14, Phase 22 Day 335, the user: no hand-written JSON parser): yyjson 0.13.0 for the glTF importer.** The in-memory
    importer (`engine/asset_import`) reads files that may be hostile and untrusted, and exceptions are disabled, so nlohmann/json (which throws or
    aborts on a wrong type and needs `std` types) is not used there. A spike on Day 335 chose **yyjson** (MIT, C99, one `.c` and one `.h`,
    `third_party/yyjson/`, pinned by commit and SHA-256 in `VENDORED.md`): strict RFC 8259 by default, an iterative reader with a configured depth limit
    (128), errors by return value with a position, a pool allocator so a parse can use only the memory computed from the input's length, no file or
    `malloc` use as built (`YYJSON_DISABLE_FILE`), and 5,000 mutated documents under asan and ubsan without a finding. It is included only by
    `engine/asset_import/json_view.cpp` (gate `json_boundary_check`) and reaches the rest of the importer through the typed `JsonValue`; a repeated
    object key, which it accepts, is refused by the wrapper. nlohmann/json stays in `tools/shader_mint`. The record of the spike is in
    `docs/superpowers/specs/2026-11-13-asset-pipeline-design.md` ("The JSON library").

20. **Debugging facilities (Phase 7) are built on existing libraries, not hand-rolled — a deliberate, individually
    justified exception to the zero-third-party-dependencies rule (decided 2026-11-06, libraries chosen by spike on
    Phase 7 Day 91; see `docs/superpowers/specs/2026-11-06-debugging-design.md`).** Crash handling is subtle
    (async-signal safety, unwinding through code without frame pointers, dumping every thread, surviving a corrupted
    heap) and the engine does not differentiate on it, so it uses two vetted libraries, each vendored as source under
    `third_party/` with a pinned version, a `VENDORED.md` and its license (same pattern as Catch2, #16: no submodule, no
    `FetchContent`, builds offline): **libbacktrace** (BSD-3-Clause, commit `0b9b49cf4a`; stack unwinding, symbol names and
    file:line, ELF/Mach-O/PE with DWARF; documented async-signal-safe, measured at zero allocations in a handler) and
    **sentry-native 0.17.6** (MIT; CMake, C API) used only for crash capture and minidumps, with its **Breakpad** backend
    and the `none` transport (Breakpad: BSD-3-Clause). The Crashpad backend was rejected by the spike: on Linux it
    requires libcurl at build time and its handler executable needs libcurl and about 25 shared libraries at run time.
    Scope, which is what makes this an exception and not a loophole: both libraries link into the runtime programs that
    install the crash handler (the demos, the benches, games) and the Phase 7 tests, behind a facade in
    `engine/foundation/debug/`: only the two implementation files include the libraries' headers (`backtrace.h`,
    `sentry.h`; a gate enforces it, like the RHI boundary), both libraries have C interfaces so no STL type reaches
    engine code, and they are built with their own flags like Catch2. **Nothing is ever uploaded:** the transport is
    `none` (the facade gives the library a transport that only copies envelopes into a local `saved/` folder, because the null
    transport would delete a crash's dump on the next start), our options have no URL or DSN field, dumps stay on the
    developer's disk, and a test fails if a binary links libcurl, a TLS library or winhttp. What stays hand-written because it is engine-specific or small: the
    assert/ensure/verify family, the crash context and recent-log ring buffer, the death-test helper (Catch2 has none), the
    core-dump setup and scripts, and a small dev tool that extracts the minidump from sentry's envelope. Windows and macOS
    (Phases 13 and 21) reuse sentry-native with Breakpad. **Phase 13 decided the symbol gap:** libbacktrace reads DWARF only, so on
    Windows the facade resolves names and lines with **DbgHelp** from the PDBs (the operating system's own symbol library, not a third-party
    one; Day 154), and libbacktrace is not built there; the minidump scripts are PowerShell and read only a local symbol store. Any further third-party library
    still needs its own justified entry here.

21. **All file and directory access goes through one layer (Phase 9): `io::Path`, `io::File`, `io::Directory`.** `File` is an interface with
    synchronous and asynchronous read and write, so a file can later be backed by the network (the resource system's storage backends,
    assumption #12, are `File` implementations); only local files are implemented in Phase 9. `Path` is a value type with no syscalls and a
    `PathStyle`, so Windows path rules are tested on Linux. Errors are values (`io::Error`), not exceptions or `errno`. The foundation defines
    completion-callback async operations and an `IoExecutor` seam; the job system (above the foundation) supplies the executor and the `co_await`
    adapters. Documented exceptions, enforced by the `file_access_check` gate (an allow list with a reason per entry; a stale entry fails): the signal-safe
    crash-report writer and console output keep raw descriptors, the backend itself, `memfd` shared memory, tests that plant raw file-system shapes on
    purpose, and third-party code. Built in Phase 9 (Days 115-124); a new platform implements `engine/foundation/io/BACKEND.md`. The settings system
    (Phase 11) is built on this layer.

22. **Anything a user can configure is a setting in one registry (Phase 11).** `settings::Registry` (foundation) holds every setting's type, default, range, enum names, apply
    class, label, group, environment variable and flag; values are read through `Setting<T>` handles (relaxed atomic reads) or `Settings` snapshots. Where values live is a
    `ConfigStore` interface (file store with a comment-preserving text format and atomic saves is the only one built; the Windows registry, `NSUserDefaults`, `SharedPreferences` and
    save-data stores follow the checklist `engine/foundation/settings/BACKEND.md`), combined by a `LayerStack` (system, user, project, custom, environment, command line) with
    provenance; changes go through `Settings::Apply` with rollback and notify listeners; files carry schema versions and migrations. The renderer's settings are clients of it. The
    `config_access_check` gate keeps new `getenv` and `--flag` parsing out of `engine/` and `game/` except where an allow-list entry gives a reason (bootstrap variables read before
    any `Settings` exists, the death-test protocol, launch-only options of demos and benchmarks). Built in Phase 11 (Days 130-139).

23. **The C++ and C standard library are used only through wrapper modules, one per category (Phase 16).** Amends assumption #2, which let concurrency primitives, `<cmath>`, `<chrono>`, `<type_traits>`, `<utility>`
    and the C library through `std::` be used directly. From Phase 16, `engine/`, `game/`, `tools/` and `tests/` include no standard header and spell no `std::` name (or unqualified C-library name); the facilities are wrapped by
    inline zero-cost engine types in the module of their category: `lang` (traits, `Move`, `Limits`, `Ordering`, scalar math), `sync` (`Atomic<T>`, `Mutex`, `LockGuard`, `ConditionVariable`, `Thread`), `cstr` (raw memory, C strings, formatting,
    number parsing; layer 0 like `lang` and `sync`, because `types.h` needs them), `os` (console output, `abort`/`exit`, environment, error number, signals, clocks), `jobs` (`CoroutineHandle`), and the Phase 10 containers. Several modules include the standard library, each its own category; the gate `std_usage_check` lists the
    headers each may include. Names the compiler requires (`std::coroutine_traits`, `std::initializer_list`, `std::strong_ordering`, `std::align_val_t`) stay in the wrapper modules; `third_party/`, the Catch2 printers and the nlohmann/json boundary
    of `shader_mint` are the other exceptions. **Standing policy (the user, 2026-11-09): code always uses the wrapped types, never `std`, from now on** - a new module that needs a facility with no wrapper adds the wrapper to the module of its category first, and `std_usage_check` (allow list `path|headers|reason`, a stale entry fails) keeps it so. Decided with the user on 2026-11-09 (everything, tests included; wrappers by category). Design: `docs/superpowers/specs/2026-11-09-std-wrappers-design.md`; plan: `plans/phase-16-std-wrappers.md`.

24. **Spatial partitioning is one module that every system shares (Phase 18, `engine/spatial`).** Physics' broad phase, the renderer's culling, audio emitter lookup, gameplay proximity and ray queries, and tools all use the same structures and the same query vocabulary instead of private ones. Two tiers: generic structures over a `u64` key (a static BVH built with the surface-area heuristic, an incrementally updated dynamic BVH with fat margins, a hash grid only if measured to win) that know nothing of the ECS; and an ECS tier (bounds components, named spatial sets for render, physics, audio and gameplay, a sync system that costs what moved, entity-facing queries that join with ECS queries). Shapes (`Aabb`, `Sphere`, `Ray`, `Frustum`) live in `foundation/math` below both the renderer and the module. Builds and queries are deterministic and reads are thread-safe; the narrow phase and collision shapes stay Phase 25's. Design, experiments and the benchmark pass condition: `docs/superpowers/specs/2026-11-10-spatial-design.md` (Day 237): the grid is kept for same-size crowds, the loose octree is rejected, the dynamic BVH gets a bulk rebuild and `Optimize` because an insert-built tree queries 1.8x to 3.3x slower, the fat margin is a fraction of the item size (default 0.25).
25. **Entity persistence goes through one storage interface, on a database interface whose first implementation is SQLite (Phase 19).** The user asked for a generic storage interface that saves and loads entities, an initial SQL-based implementation, and a database interface in between whose first implementation is SQLite. Layers: a component serialization registry (stable names and ids, versions, upgrade chains, entity keys instead of entity ids), `storage::Store` (save, load, incremental saves from the ECS change stamps, transactional), `database::` (connections, prepared statements, transactions, typed values, errors as values) with SQLite behind it (no second database backend: the user decided on 2026-11-11 against a SQL parser; the in-memory store is `storage::MemoryStore`), and `storage::SqlStore` on top. **SQLite is a deliberate, individually justified exception to the third-party-dependency line (confirmed by the user, 2026-11-10)** (same category as FreeType, assumption #17, and LuaJIT, #13): a correct, crash-safe transactional SQL engine is not engine-differentiating work. It is public domain, vendored as source under `third_party/sqlite/` (the amalgamation, pinned by version and hash, built without extension loading or the shell), ships inside programs that use storage, and only its implementation file includes its header (a boundary gate like the debugging facade's); its file access goes through the file layer (assumption #21) or a documented allow-list entry. Storage is mutable runtime state; assets (Phase 22) are minted, immutable and versioned per type, and the two share the serialization registry, not the formats. Plan: `plans/phase-19-storage.md`; design and spikes: `docs/superpowers/specs/2026-11-11-storage-design.md`. **SQLite uses its own unix and Windows file systems, not the file layer (the user, 2026-12-25):** its locks and shared memory are what let several processes use one database, and that is not reimplemented; the engine's VFS only passes calls through, for fault injection.
26. **Networking is one socket and transport layer for the whole engine (Phase 20); sockets are the operating system's API, QUIC, TLS and encryption are deferred (the user, 2026-11-12).** TCP and UDP (IPv4 and IPv6, non-blocking, readiness through the job system's I/O, errors as values) from the first day, behind a `Transport` interface with reliable and unreliable channels, implemented on TCP, on UDP with a reliability layer written here, and on an in-process simulated transport that every higher layer's tests use. Raw socket calls live only in per-OS backend directories (a gate enforces it, like the file layer's). **QUIC is decided by a spike at the start of the phase and the decision is the user's:** it needs TLS 1.3, which means a vendored library (ngtcp2, quiche, msquic or similar) as an individually justified exception, the operating system's own (Windows ships MsQuic; Linux has none), TLS on the TCP transport instead, or deferral; whichever is chosen adds its entry here. Encryption and authentication are decided with it; custom cryptography is never written. Out of scope: replication and prediction, matchmaking, NAT traversal, HTTP and WebSocket. Plan: `plans/phase-20-networking.md`; design, spikes and the recommendation put to the user (authenticated encryption on an audited primitive over the UDP transport, QUIC and TLS deferred with a trigger; **the user's decision is pending, needed before Day 280**): `docs/superpowers/specs/2026-11-11-networking-design.md`.
27. **The engine can be built as a loadable library behind a versioned flat C ABI (Phase 23, built 2026-11-15, the user's request).** The same sources build as static libraries (the default, for games) or as one shared library (`ENGINE_BUILD_SHARED`: `.so`, `.dll`, `.dylib`) with symbols hidden by default and an explicit, gate-checked export list. A host sees only a C API (opaque handles, sized structs, version negotiation, no C++ type, no exception) loaded at run time through a header-only loader that resolves one function table; the engine inside stays C++ with no RTTI and no exceptions. Foundation singletons (log, settings, scheduler, allocator, crash handler) exist once across the boundary. Plan: `plans/phase-23-engine-as-library.md` (day files Days 342-357); design and spike results: `docs/superpowers/specs/2026-11-16-engine-library-design.md` (Day 342: the version script is the export list, not visibility alone; one engine library and plugins that link only the C API; no thread-local destructors on host threads so the library can unload). iOS and consoles stay static. **Built:** `include/engine/` holds the public headers and the SDK install (`find_package(Engine)`); the library is `libengine.so.1`, `engine.dll`, `libengine.1.dylib`; hosts embed into an X11/Wayland window, an `HWND` or an `NSView`; shared GPU textures and plugin hot reload were not built (spec, Day 356).
28. **A host's scene is a world of entities drawn on a surface through the C API (Phase 24, built 2026-11-15).** The C API exposes the engine's ECS in the host's terms, not new classes: a world, entities with components (transform, mesh reference, camera, light, visibility, skeleton instance, animation player, label), per-slot material overrides (a resource texture or a host texture), a glTF scene spawned as a level. A surface owns the device side (frame object, resident content, device textures of host textures, text atlas) and remakes it from what the engine keeps when the host rebinds the window; the host recreates nothing. Content crosses the boundary as bytes or ids, never as engine pointers; host textures are RGBA8 with a CPU copy kept (latest update wins, one upload per device that draws it). Labels are the text renderer's 2D path projected from a world point (no depth test). Plan: `plans/phase-24-c-api-scenes-for-hosts.md`; spec: `docs/superpowers/specs/2026-11-16-c-api-scenes-design.md`. **Addendum (planned 2026-11-17, Days 373-384, the user's decision):** an off-screen surface kind with a per-frame RGBA8 picture path (a toolkit host draws the engine view as an image in its own UI, as the host's canvas does for native text fields) and multi-material meshes (the renderer draws index ranges, `MeshRenderer` and levels carry a material per slot, the C API names slots and overrides one slot of one entity).
29. **Physics is one module over Phase 18's pair feed, deterministic to the bit across machines (Phase 25, planned 2026-11-16, the user's decisions).** `engine/physics` sits above `spatial`, `ecs` and `jobs`: rigid bodies and colliders as ECS components, a `PhysicsWorld` resource, a fixed step, and no third-party physics library. The broad phase is not rebuilt: it is `spatial::DynamicBvh` and `StaticBvh` with the `PairTracker`'s sorted begin/end events, a layer matrix and group/mask words. Shapes are sphere, box, capsule (analytic and SAT), convex hull (minted, GJK/EPA), static triangle mesh (minted, BVH) and compound; the solver is sequential impulse with warm starting, shared by contacts and joints (ball, distance, fixed, hinge with limits and motors); islands sleep and solve as parallel jobs; CCD by conservative advancement; queries (ray, shape cast, overlap); a kinematic character controller; snapshots through the storage interface. **Determinism is a requirement:** fixed step, FMA contraction and fast-math off, ordered merges, no float reductions in thread order, the step limited to `+ - * / Sqrt`; **libm is used as is through the engine's wrappers and no math is reimplemented (the user)**, so a libm-only difference (the hinge angle) is recorded rather than worked around; reference scenes carry state hashes compared on Linux, Windows and macOS x86-64 (arm64 only compiles). The C API gets rigid-body, collider, joint and controller components, force and query functions, polled events and snapshots (Days 408-409), honouring the struct-size growth rule. The Day 385 spikes confirmed the choices (sequential impulse with warm starting, a 4-point manifold with feature ids, 60 Hz with 10 iterations, the `StaticBvh` with a pair margin of 0.1; `docs/superpowers/specs/2026-11-16-physics-design.md`), and fixed the state hash (FNV-1a 64 over the bit patterns of every body in id order, -0.0 written as +0.0) and the rule that the world rebuilds the static tree after a static change. Not built: soft bodies, cloth, fluids, vehicles, ragdoll authoring, GPU physics, one-way platforms.
30. **Audio is one module with one device seam, deterministic in its mixing (Phase 26, planned 2026-11-17, the user's decisions).** `engine/audio` sits above `jobs`, `ecs` and `spatial` and reaches `physics` only through an occlusion interface; no third-party audio convenience library (**libogg and libvorbis are the deliberate, individually justified exception, vendored decode-only under `third_party/` behind one facade file, the user's decision of 2026-11-17, same category as FreeType, SQLite and LuaJIT; their output may differ in the last bits across machines (libm), accepted**). The mixer pulls interleaved `f32` frames from a device render callback; the per-platform code is only the backend (Linux: raw ALSA or PipeWire's native protocol, **decided by the Day 414 spike and recommended to the user first**; Windows WASAPI shared event-driven; macOS CoreAudio), with Null and WAV-file devices everywhere for tests and offline renders. **Repeatability, not cross-machine bit-equality (the user, 2026-11-17):** one build renders the same bits run to run whatever the thread timing or callback size (fixed internal block, commands stamped with block numbers through a lock-free ring, fixed voice and bus order); across compilers and machines output is compared with committed per-block tables within a tolerance set on Day 414 (plan: max abs error 1e-4); audio code may use libm and default floating-point flags. The audio thread never allocates, locks or does I/O. Scope: WAV and Ogg Vorbis through the vendored libraries (hostile-input limits and a fuzz around them, small committed fixtures), minted clips, voices with resampling and click-free ramps, buses with sends, ducking and a limiter, biquad filters, delay and reverb, ECS `AudioSource`/`AudioListener` with spatial lookup through Phase 18, panning to stereo/quad/5.1/7.1, Doppler, air absorption, occlusion by physics ray casts, streamed music with cross-fades, layers, stingers and playlists, a run-time device switch and loss recovery (like the RHI reset), snapshots, `audio.*` settings, and a C API with a host-driven mode (`audio_render`). Reference scenes carry a same-build hash and a comparison table, checked on Linux, Windows and macOS x86-64 within the tolerance (Days 440-441). Not built: HRTF, ambisonics, MIDI, synthesis, voice chat and capture, MP3, middleware banks, exclusive-mode WASAPI. Mobile and consoles stay in the future mobile and console ports.
31. **Scripting is a partitioned, deterministic, multithreaded runtime behind a language interface (Phase 27, built on Linux 2026-11-19, the user's decisions of 2026-11-17 and 2026-11-18).** `engine/script` (layer 13) holds the language-neutral `Backend`/`State`/`Value` interface, the world of `P` partitions (default 64; `script.partitions`, 1 to 1,024), the binding registry with thread marks, the command buffers and ordered merge, the event bus, latent waits, the task pool, minted script assets, hot reload, debugging, persistence and replay; `engine/script/luajit` is the only code that includes LuaJIT (pin `63c8f1a9`, vendored, gated), `engine/script_physics` and `engine/script_media` add the physics, audio and input bindings through service slots, and `engine_c` exposes `script_load`, `script_call`, host functions, the script component, events and tasks. Rules that hold: one holder per state; Lua objects never cross states; reads see the tick start, writes are recorded and merged in `(partition, entity id, sequence)` order, so the world is identical at any thread count (hashes compared at 1 to 16 threads in the tests, the demo and the C sample); events take one tick; tasks are pure; no synchronous cross-entity call and no shared mutable script state; budgeted states are interpreter-only, trusted ones may JIT (`ENGINE_LUAJIT_JIT=OFF` builds the interpreter only). Measured (Linux, 32 hardware threads, Release): C++ to Lua call 446 ns, a 100,000-entity tick 796 ms on 1 thread and 125 ms on 16, a million entities 1.4 s on 16 threads and 2 GB, a state 107 KB. A second backend (the tiny test language) proves the seam; the Windows and macOS runs (Days 473-474) are the user's. Blueprint mapping notes are in `plans/future/unreal-blueprint-import.md`. Not built: other real languages, an external debugger adapter, script-visible threads or locks (never), a visual editor.
32. **The sky is a pass over a cube texture, lit by prefiltering done at minting (Phase 28, planned 2026-11-23, the user's decisions).** `rhi::TextureDimension::Cube` becomes real (six faces, sampled only; no binding-layout change, the dimension belongs to the texture); a cube map is a minted asset (six faces or one equirectangular image, `RGBA16_Float` for HDR, `RGBA8_UNorm` sRGB for LDR) that loads as a reset-safe `GpuTexture`; the sky pass draws after lighting where depth is at the far plane, procedural gradient by default and the cube map when assigned; reflections and ambient light read the sky, from a roughness chain and 9-coefficient spherical-harmonic irradiance stored in an `environment` cube at minting (deterministic, no GPU prefilter). The engine reads no PNG, JPEG or HDR file at run time. Design: `docs/superpowers/specs/2026-11-23-sky-box-design.md`.
33. **Terrain and the height-field collider are one data set (Phase 28, built 2026-11-24, the user's decisions).** A height map is a minted `HGHT` blob (16-bit samples, a metre range, mips and a pyramid of block minima and maxima); the renderer's `TerrainSource` (height texture and tile quadtree), the physics `HeightField` (static bodies, centred on its body, deterministic, no overhangs) and the C API's `terrain_height` and scripts' `terrain.raycast` all read the same samples, so what is seen is what is stood on. Tiles are a fixed 32 by 32 grid chosen by distance from a quadtree with geomorphing; the surface is up to four layers, a splat map, a slope rule and a distance fade; a terrain is placed by a translation and a turn about y only. No second height representation, no runtime-generated terrain, and no terrain editing in this phase. Guide: `docs/guide/terrain.md`.
34. **Instances are chunked sets and packed trees, never one entity each (Phase 28, built 2026-11-24, the user's decisions; design `docs/superpowers/specs/2026-11-23-instancing-design.md`).** The entity path costs 30.7 ms to prepare 100,000 visible objects, so many copies of a mesh are an `InstanceSet` (records in chunks of 256 with a box each, positions `f64` with `f32` offsets per chunk, culled by chunk then by instance into runs, one instanced draw per set) and a thing made of parts is an `InstanceTree` (a depth-first packed array whose `subtree_size` lets a cull skip or accept a whole subtree with one jump; per-node levels of detail, stand-ins and hysteresis; only dirty subtrees recompose). Both cull on the job scheduler with a fixed merge order, so results are equal at every thread count. They reach the scene as the `InstancedMesh` and `InstanceHierarchy` components, the C API (`instance_set_*`, `instance_tree_*`) and scripts (`instances.*`); a host's scene holds instances through these, never as one entity each. Guide: `docs/guide/instancing.md`; the costs are measured by `render_features_bench` and shown by `render_features_demo` (`docs/guide/render-features-demo.md`).
35. **Navigation is one module over a tiled mesh baked offline, our own code, deterministic (Phase 30, built on Linux 2026-12-18, planned 2026-12-16; the user decided on 2026-12-16 that it is built without a library).** `engine/navigation` (layer 13; `docs/superpowers/specs/2026-12-16-navigation-design.md`): a Recast-style baker (voxelize, compact field, erode, regions, contours, convex polygons, detail mesh) writes a versioned `NAVM` blob that is checked on load as untrusted input; the runtime mesh links tiles, answers nearest-point and height queries and searches with A\* over polygons (a funnel for the straight path); a crowd follows paths with ORCA avoidance; a tile cache rebuilds the tiles an obstacle touches; a grid variant serves 2D. Recast and Detour are the reference for the structure, not a dependency (not even for the baker). It follows the physics determinism rule (integer voxel stages, `+ - * / Sqrt` elsewhere, fixed orders, ordered merges, no FMA contraction), so the blob bytes and the paths are equal at any thread count and on Linux, Windows and macOS x86-64. Queries are jobs published at the sync point in ticket order; a generational reference (`PolyRef`) fails as `Stale` after its tile is replaced. Nothing here uses the GPU. No game writes a private A\* or "walk to" scan. **As built:** the baker, the blob, the runtime mesh and its queries (sliced, as tickets, over the job scheduler), off-mesh links, the follower, ORCA avoidance, the crowd, the tile cache, tile streaming with a coarse graph for long routes, the ECS components and system, 2D grids (A\*, jump points, flow fields), the script and C API bindings, debug draw, the benchmarks and `game/navigation_demo` (a window, an offscreen picture, or headless with one hash at any thread count) are in; the tutorials are `docs/tutorials/making-a-level-walkable.md`, `a-crowd-that-does-not-collide.md` and `doors-and-moving-crates.md`. Not built: per-area costs in the ECS system's crowd, a mouse in the demo, compressed kept tile layers (`KNOWN-ISSUES.md`).
36. **Particles are one emitter description with a GPU simulator by default and a CPU reference (Phase 31, built 2026-12-19 to 2026-12-22, the user's decision: the GPU preferred, the CPU as the fallback).** `engine/particles`, `particles_physics`, `particles_render` (`docs/superpowers/specs/2026-12-19-particles-design.md`): an emitter is an asset (a `PRTC` blob, checked on load as untrusted input); a particle is a pure function of the description, a seed, its spawn index and the time (a counter-based 32-bit integer generator, equal bits in C++ and Slang), so a reset or a simulator switch replays the emitter instead of saving particles. The CPU simulator is the reference, the fallback (the null device, headless, no compute, a failed allocation, an emitter that needs the physics world) and the only one with a state hash (equal at any thread count); the GPU simulator keeps a ring buffer per emitter fed by a spawn record, needs no read-back for ordinary work, is bit-equal to the CPU for `+ - *` scenes with the shaders minted `-fp-mode precise` and within a tolerance otherwise (spikes of Day 569: 58 times faster than one CPU thread at a million particles). One pass between the lighting and the tonemap draws both. No third path and no private particle loop.
37. **Anti-aliasing is one setting with one method at a time (Phase 33, planned 2026-12-22; the user's choices).** `renderer.antialiasing` = off, SMAA, temporal (the default) or 2x/4x/8x multisampling; the render scale works with any of them; no temporal upscaler. The engine resolves in its own shaders (the RHI has no hardware resolve), multisampled lighting runs on every sample, and SMAA's lookup tables are generated by our own mint. Design `docs/superpowers/specs/2026-12-22-anti-aliasing-design.md`.
38. **Shadows are one setting and one path (Phase 35, the user's choices of 2026-12-25).** `renderer.shadows` = off, low, medium (the default) or high, for the sun, spot and point lights alike. The maps are tiles in plain 2D depth textures, read by one shader function (`shaders/shadow_common.slang`) with a CPU twin. Every light casts unless it says no; every solid object casts unless it says no. No module keeps a shadow map of its own.

## Guiding principles

- **RHI-first rendering.** Gameplay/renderer code never calls Vulkan, DX12,
  or Metal directly — always through a common Render Hardware Interface.
- **Data-oriented ECS**, not an OOP scene graph.
- **Linux first, portable by design to every target platform.** Every
  system is built and proven on Linux before porting, but interfaces are
  shaped from day one so later ports — desktop, mobile, and console alike
  — are additive, never a redesign (see assumption #11).
- **Engine core before editor.** A game running from hand-written code is a
  real milestone; a WYSIWYG editor is a separate, later project.
- **Small, testable subsystems.** Each layer only depends on layers below it
  and exposes a narrow interface.
- **Breadth before depth on Unreal import.** Cover the common cases (common
  material nodes, common Blueprint nodes) and flag unsupported long-tail
  cases explicitly, rather than blocking on 100% fidelity.
- **Test by phase; close a phase with the full suite.** The suite is large (1800+ tests in three sanitizer flavors) and
  most of it cannot be affected by today's work, so day-to-day runs cover the current phase plus the modules a change
  touched (`scripts/test-phase.sh`), and every phase ends with the whole suite in every flavor. Every test belongs to
  exactly one phase (`tests/phases.txt`), and a reduced run always says how much it left out.
- **Minting, not cooking, and minting is deterministic.** Our offline asset
  and shader processing is called *minting* (tools are "mints" or
  "minters", outputs are "minted"); "cook" is used only to describe
  Unreal's own pipeline (uncooked projects, cooked games). The name is the
  requirement: a mint stamps out identical coins, so the same inputs and
  the same tool version must produce byte-identical outputs, with no
  timestamps, absolute paths, hash-map iteration order or thread-timing
  dependence in the result. `shaders_check` already enforces this for
  shaders by recompiling and comparing bytes; every Phase 22 minter gets
  an equivalent determinism test.
 A day that adds or changes public API
  (headers named by `docs/reference/modules.txt`) ships its `///` comments,
  the regenerated `docs/reference/`, and the updated guide page in the same
  commit; `docgen lint`, link, sample and staleness checks (`ctest -L docs`)
  enforce it. Rule text: `CLAUDE.md`; tooling: Phase 3.
- **Owning arrays are foundation containers, never raw `new[]`/`delete[]`.**
  Hand-paired `new T[n]` / `delete[] p` is correct but error-prone (leaks
  on early-return paths, mismatched delete forms). The foundation has two
  array types and nothing else is needed: `Array<T, N>` is `std::array`-like
  (compile-time size, inline storage, so an object holding one is its
  members plus the array), and `Vector<T>` is every other case (runtime
  size or growth; it owns heap storage by default and frees it). `Vector`
  is what Phase 0 Day 6 called `Array`, renamed in Phase 5 Day 80a. Raw
  array `new` is allowed only inside the foundation allocators themselves.
  Enforced by a `ctest` source scan (Day 80a); applies to every later phase.
  Single objects follow the same rule (decided 2026-11-05, Phase 5 Day 80b):
  `UniquePtr<T, Deleter>` owns them, and raw `new`/`delete` is banned in
  `engine/` and `game/` outside the foundation allocators (placement `new`
  into container-owned storage is the only other form).
- **Quiet by default.** Logging is channel-based with per-channel verbosity
  and per-user configuration from day one — no Unreal-style log spam.

## Architecture layers (dependency flows downward only)

The long-term diagram. The modules that exist, their layers, allowed dependencies and the measured graph (including the cycle inside the
foundation, found 2026-11-07) are in `ARCHITECTURE.md`, which is the source of truth for dependencies.

```
Game / Demo content
Editor tooling                 --> built on the UI system (and Viewport widget)
Unreal Blueprint import        --> targets Scripting (Lua/LuaJIT)
Scripting (Lua/LuaJIT first, pluggable language backends)
Unreal asset & level import    --> targets Asset pipeline / ECS / Renderer
Physics | Audio | Asset Pipeline
ECS
UI system (retained widgets, layout, input routing, Viewport widget
          hosting a rendered 3D world) --> consumes Text + Renderer render targets
Text (FreeType-backed glyph rasterization/atlasing, built on Renderer/RHI)
Renderer core
RHI  (Vulkan | DX12 | Metal)
Job System (work-stealing scheduler, jobs-as-coroutines)
Platform layer (window, input, threads, files, time)
Foundation (allocators, containers, string, math, assert)
libc / raw syscalls / OS ABI
```

## Repository layout

```
/engine
  /foundation   - one library per layer (Phase 12): foundation_base (types,
                  os/ primitives and services, allocators, assert and log,
                  containers, string, math), foundation_io (Path, File,
                  Directory: the file layer, Phase 9), foundation_debug
                  (Phase 7), foundation_settings (Phase 11)
  /platform     - windows and input (window.h, input.h, window_host.h) and
                  their per-OS backends: linux/ (Wayland, X11), later
                  windows/, macos/, android/, ios/; the library `platform`,
                  the only one that links the display libraries
  /jobs         - work-stealing job scheduler, coroutine-based Job/Task
                  type and Counter/await primitives, async I/O helpers
  /rhi          - backend-agnostic interface + vulkan/, dx12/, metal/
  /renderer     - render graph, materials, passes (built on rhi)
  /text         - FreeType-backed font loading/glyph rasterization,
                  glyph atlas packing, text layout (line breaking,
                  cursor/selection positions) built on the foundation
                  string module's grapheme clustering (Days 10-12)
  /ui           - retained widget toolkit built on rhi/renderer/text:
                  layout, input routing, run-time-swappable theming,
                  menus/buttons/comboboxes/scrollbars/labels/text
                  fields, the Viewport widget that hosts a rendered 3D
                  world, and UI surfaces that render a widget tree into
                  a texture (in-world screens)
  /ecs          - entity/component/system core
  /physics
  /audio
  /asset        - resource system (pak/filesystem/network backends),
                  per-type versioned binary formats, offline tools
  /unreal_import - Unreal DLL embedding, mesh/texture/material/level
                   exporters, blueprint importer — builds as a separate
                   offline tool binary; the Unreal DLL dependency and
                   this module never link into the runtime engine library
  /scripting    - language-backend interface + lua/ (LuaJIT embedding,
                  first backend), engine API bindings
  /editor
/game            - demo/dogfood content, grows into the first playable slice
/tools           - offline asset minters, the build tool (`vsebuild`), the gates
/tests           - per-layer test harnesses using Catch2 v3 (vendored,
                  see assumption #16), run by `vsebuild test`
/third_party     - vendored third-party source (Catch2 v3 under catch2/)
/plans           - per-phase index files (this index links to each);
                  phase-NN-name/day-NN-slug.md holds each day's tasks
PLAN.md
```

## Phased roadmap

| # | Phase | Platforms | Plan file | Definition of done |
|---|-------|-----------|-----------|---------------------|
| 0 | Foundation layer | none (freestanding) | [plans/phase-00-foundation.md](plans/phase-00-foundation.md) | Custom allocators/containers/string/math pass the custom test harness |
| 1 | Linux platform layer | Linux | [plans/phase-01-linux-platform.md](plans/phase-01-linux-platform.md) | Window opens via libwayland-client (X11 fallback backend also working), handles input/resize/close, stable frame timing |
| 2 | Job System & Coroutines | none (portable) | [plans/phase-02-job-system.md](plans/phase-02-job-system.md) | Work-stealing scheduler runs thousands of dependency-chained jobs race-free under sanitizers; throughput scales with core count |
| 3 | **Documentation tooling (`docgen`)** | none (dev tool) | [plans/phase-03-docs-tooling.md](plans/phase-03-docs-tooling.md) | Own C++ tool generates the API reference from `///` comments, checks links, compiles doc samples and lints coverage; wired into ctest |
| 4 | Vulkan RHI | Linux | [plans/phase-04-vulkan-rhi.md](plans/phase-04-vulkan-rhi.md) | RHI renders a lit, textured cube through Vulkan; no Vulkan calls leak outside `/engine/rhi/vulkan` |
| 5 | Renderer core (complete) | Linux | [plans/phase-05-renderer-core.md](plans/phase-05-renderer-core.md) | Render graph draws multiple objects, basic materials/lighting, depth buffering |
| 6 | **Test scoping** (complete) | none (dev tooling) | [plans/phase-06-test-scoping.md](plans/phase-06-test-scoping.md) | Every test belongs to a phase; day-to-day work re-runs only the current phase's tests (plus the modules a change touches), and the full suite, in all sanitizer flavors, runs when a phase completes |
| 7 | **Debugging facilities** (complete) | Linux first (Windows/macOS designed in) | [plans/phase-07-debugging-facilities.md](plans/phase-07-debugging-facilities.md) | Stack traces with symbols, a crash handler that writes core dumps and minidumps, and assert/ensure/verify macros with a pluggable handler; a crashing test process yields a readable report |
| 8 | **RHI reset** (complete) | Linux | [plans/phase-08-rhi-reset.md](plans/phase-08-rhi-reset.md) | Any rendering setting (GPU, present mode, resolution, validation, quality, ...) changes at run time by re-initializing the RHI and recreating device resources, without restarting the app; device loss recovers through the same path |
| 9 | **File handling** (`Path`, `File`, `Directory`) | Linux first (Windows/macOS designed in) | [plans/phase-09-file-handling.md](plans/phase-09-file-handling.md) | One file and path layer for the whole engine: a `Path` value type, a `File` interface with synchronous and asynchronous read and write (only local files implemented; the interface fits network-backed files), a `Directory` class; every existing file-access site ported and a gate keeps new code from bypassing the layer |
| 10 | **Standard types and container hygiene** (complete 2026-11-07) | Linux first | [plans/phase-10-types-and-containers.md](plans/phase-10-types-and-containers.md) | `byte`, portable `i128`/`u128`, `Span`/`ByteSpan`; byte buffers and integer spellings standardized; `game/`, the Phase 9 test helpers and `tools/shader_mint` (outside its JSON boundary) moved onto the engine's containers; a `std_container_check` gate keeps `std::` containers out of `engine/`, `game/` and `tools/` |
| 11 | **Settings system** | Linux first | [plans/phase-11-settings-system.md](plans/phase-11-settings-system.md) | One engine-wide settings registry, config-file classes (text format with comments, atomic saves), layered sources and precedence, change notification, versioning; the rendering settings of Phase 8 migrate onto it; the demos get `--settings`, `--save-settings` and `--set` |
| 12 | **Module layering** (complete, Days 140-146) | none (shared code, run on Linux) | [plans/phase-12-module-layering.md](plans/phase-12-module-layering.md) | No dependency cycle: the foundation is one library per layer, windows and input are their own `platform` library under `engine/platform/`, no program includes a per-platform header, and a `module_deps_check` gate keeps it that way (`ARCHITECTURE.md`) |
| 13 | Windows port + DX12 backend (Days 147-174; complete) | Windows | [plans/phase-13-windows-dx12.md](plans/phase-13-windows-dx12.md) | Everything built so far running on Windows; the Phase 4 golden images and Phase 5 scene tests pass through DX12 and Vulkan with validation silent; DX12 passes the lifecycle suite; the backend is chosen at start (no run-time switch); Linux still passes |
| 14 | **Font & text rendering** | Linux | [plans/phase-14-font-text-rendering.md](plans/phase-14-font-text-rendering.md) | Arbitrary UTF-8 text (via FreeType-rasterized glyphs, Day 10-12 grapheme clustering for cursor/line-break correctness) renders on screen through the RHI at an interactive frame rate, and the same layout can be built as an extruded 3D mesh from the vector outlines (color emoji via `COLR` v0 and bitmap glyphs) |
| 15 | **UI system (widgets & viewport)** | Linux | [plans/phase-15-ui-system.md](plans/phase-15-ui-system.md) | Retained widget toolkit (menus, buttons, comboboxes, scrollbars, labels, text fields...) on the RHI and Phase 14 text, with run-time-swappable themes, a viewport widget that renders the 3D world inside a resizable panel and routes input correctly, and UI surfaces that render into a texture (in-world screens) |
| 16 | **Standard-library wrappers** | Linux, Windows | [plans/phase-16-std-wrappers.md](plans/phase-16-std-wrappers.md) | Every use of the C++ standard library (and the C library) sits inside one wrapper module per category; a gate fails any other file that includes a standard header |
| 17 | ECS | Linux, Windows | [plans/phase-17-ecs.md](plans/phase-17-ecs.md) | Thousands of entities updated per frame, benchmarked vs. naive OOP baseline |
| 18 | **Spatial partitioning** | Linux, Windows | [plans/phase-18-spatial-partitioning.md](plans/phase-18-spatial-partitioning.md) | One ECS-based spatial system (static and dynamic BVH, queries, pair feed) that physics, the renderer, audio and gameplay share; renderer culling through it matches the flat scan and beats it on large scenes |
| 19 | **Storage (entity persistence, SQL database interface)** | Linux, Windows | [plans/phase-19-storage.md](plans/phase-19-storage.md) | A generic storage interface saves and loads entities (round trip exact, versioned, incremental); a database interface with a SQLite first implementation backs a SQL storage implementation |
| 20 | **Networking (TCP, UDP)** | Linux, Windows | [plans/phase-20-networking.md](plans/phase-20-networking.md) | One socket layer with TCP and UDP (QUIC, TLS and encryption deferred by the user, 2026-11-12) behind a transport interface, tested for loss, reordering and partial I/O on loopback |
| 21 | macOS port + Metal backend (planned 2026-11-10, Days 282-312; runs on the side of the main line, the user's request; complete on the Mac 2026-11-13; the closing test runs on the Mac, Linux and the PC left to the user) | macOS | [plans/phase-21-macos-metal.md](plans/phase-21-macos-metal.md) | Everything that runs on Linux and Windows runs on macOS (x86-64): foundation, jobs, debugging, settings, the CPU modules, a Cocoa window and input, and a Metal RHI backend that passes the golden images, scene, text and UI suites and the lifecycle conformance suite; no Vulkan on macOS |
| 22 | Asset pipeline & resource system (**complete on Linux 2026-11-15**, Days 313-341) | Linux | [plans/phase-22-asset-pipeline.md](plans/phase-22-asset-pipeline.md) | Offline mint → versioned per-type binary formats (meshes, textures, materials, levels, skeletons, animation clips; glTF 2.0 imports through the in-memory `asset_import` library and the offline tool over it, Days 335-338), loaded at runtime through pak/filesystem resource backends; animation runtime and GPU skinning |
| 23 | **Engine as a loadable library** | Linux, Windows, macOS | [plans/phase-23-engine-as-library.md](plans/phase-23-engine-as-library.md) | The engine builds as a shared library (`.so`, `.dll`, `.dylib`) with hidden symbols by default, a versioned flat C ABI at the boundary, and a loader that a host program uses at run time; static linking stays the default for games |
| 24 | **Scenes for hosts through the C API** (**built on Linux 2026-11-15**, Days 358-372; addendum, off-screen surfaces and multi-material meshes, Days 373-384, built on Linux 2026-11-17; Day 381 done on the Windows PC, Day 382 partly on the Mac) | Linux, Windows, macOS | [plans/phase-24-c-api-scenes-for-hosts.md](plans/phase-24-c-api-scenes-for-hosts.md) | A host that loads the engine as a library shows a lit, animated 3D scene in its own window through the C API alone: a world on a surface, cameras, lights, skinned animated models, a glTF scene as a level, textures the host updates every frame, text labels; the host call-room scene is the acceptance test |
| 25 | Physics (**complete 2026-11-16**, Days 385-413) | Linux (Windows and macOS days check the hashes) | [plans/phase-25-physics.md](plans/phase-25-physics.md) | Rigid bodies: boxes, spheres, capsules, hulls, static meshes, compounds; joints, sleeping, CCD, character controller, queries; bit-identical on three machines; C API (Days 385-413) |
| 26 | Audio (**complete on Linux 2026-11-18**, Days 414-443; the Windows and Mac closing runs are the user's) | Linux, Windows, macOS (mobile in the future Android and iOS port) | [plans/phase-26-audio.md](plans/phase-26-audio.md) | Custom mixer (voices, buses, effects), WAV and Ogg Vorbis (vendored libvorbis), positional 3D with Doppler and occlusion, streamed music, C API, renders matching within a tolerance on three machines (planned: Days 414-443) |
| 27 | **Scripting (Lua/LuaJIT), multithreaded** (**complete on Linux 2026-11-19**, Days 444-477; the Windows and Mac days 473-474 are the user's) | Linux, Windows, macOS | [plans/phase-27-scripting.md](plans/phase-27-scripting.md) | Gameplay scripts in LuaJIT run on every core (partitioned states, command buffers, ordered merge: bit-identical state at any thread count) behind a pluggable backend seam; latent waits, events, parallel tasks, physics/audio/input bindings, minted assets, hot reload, sandbox, persistence and replay, C API; a second backend proves the seam |
| 28 | **Extra rendering features** | Linux, Windows, macOS | [plans/phase-28-extra-rendering-features.md](plans/phase-28-extra-rendering-features.md) | Height maps (terrain), instanced meshes, hierarchical instanced meshes, sky box rendering; Days 478-505, day files written 2026-11-23; **complete on Linux 2026-11-24** (the Windows and Mac days 502-503 were run by the user) |
| 29 | **Our own build tool (`vsebuild`)** (**complete on Linux 2026-12-15**, Days 506-540; the PC and Mac plain runs after the CMake deletion are the user's, `KNOWN-ISSUES.md`) | Linux, Windows, macOS | [plans/phase-29-build-tool.md](plans/phase-29-build-tool.md) | CMake (and Ninja) are gone from the repository: a bootstrap script compiles `tools/vsebuild` in one command, the tool scans the tree and builds every configuration, flavor and test the CMake build did (an optional `build.conf` where the layout cannot say it), and runs the tests with `test-phase.sh`'s selection; it matched the CMake build on all three machines before CMake was deleted |
| 30 | **Pathfinding and navigation** (**complete on Linux 2026-12-18**, Days 541-568; the Windows run, Day 566, is the user's; added 2026-12-09, moved to 30 on 2026-12-16) | Linux first, then Windows and macOS | [plans/phase-30-pathfinding.md](plans/phase-30-pathfinding.md) | A navigation mesh (or grid) minted from level geometry and terrain, path queries and following with local avoidance, dynamic obstacles, all on the job system and reachable from scripts and the C API |
| 31 | **Particle system** (**complete 2026-12-22**, Days 569-597; GPU simulation preferred, CPU fallback; Direct3D 12 and Metal) | Linux first | [plans/phase-31-particle-system.md](plans/phase-31-particle-system.md) | Emitters as data, simulated on the GPU when the device can and on the job system otherwise (the CPU simulator is the reference), drawn as a few instanced billboard, mesh or ribbon draws; set from the ECS, the C API and scripts |
| 32 | **Application loop** (complete 2026-12-22, Days 598-608) | Linux first, then Windows and macOS | [plans/phase-32-application-loop.md](plans/phase-32-application-loop.md) | Every demo runs on `Application`, with no loop of its own and one system order |
| 33 | **Anti-aliasing** (added 2026-12-22, the user's request; Days 609-624) | Linux first, then Windows and macOS | [plans/phase-33-anti-aliasing.md](plans/phase-33-anti-aliasing.md) | Post-process filter, supersampling through the render scale, temporal and multisample anti-aliasing on every backend, switchable at run time |
| 34 | First playable demo | Linux, Windows | [plans/phase-34-first-playable-demo.md](plans/phase-34-first-playable-demo.md) | A small real game built with the engine, dogfooding every system |
| 35 | **Shadows** (added 2026-12-25, the user's request; Days 645-666) | Linux first, then Windows and macOS | [plans/phase-35-shadows.md](plans/phase-35-shadows.md) | Sun, spot and point lights cast shadows on every backend, on by default, with stable edges, a bounded and measured cost, and the game's rooms lit only by their own lamps |

## Future projects (not scheduled, not phases)

- [Android and iOS ports](plans/future/android-ios.md): Android reuses the Vulkan backend, iOS the Metal backend from Phase 21; touch input and app-lifecycle platform layers. Moved out of the roadmap 2026-11-23 (the user); phases 33-35 became 31-33.
- [Console ports](plans/future/consoles.md) (Xbox, PS5): gated on dev kit and NDA access; same RHI, new platform layer. Moved out of the roadmap 2026-11-23 (the user).
- [A regular-expression module in the foundation](plans/future/foundation-regex.md): a linear-time ERE engine for tools, gates and tests; written down 2026-11-29 (Phase 29 Day 508, the user), decided on Phase 29 Day 527 if the gates' ports need it.
- **IDE project generators** (Visual Studio solutions, Xcode projects): the user, 2026-11-29: "we will need IDE project generators at the end. But we can live with compile_commands.json for now." Not scheduled; `vsebuild compdb` and `vsebuild vscode` cover editors today.
- [WebAssembly and WebGPU port](plans/future/webgpu-wasm.md): evaluated 2026-11-22, feasible, needs two spikes and three decisions from the user first.
- [Video playback](plans/future/video-playback.md): video assets and a decoder in the engine, and a video player in the editor; written down 2026-12-25 (the user), not part of the editor project's first version.
- [The editor](plans/future/editor.md): projects outside the engine, a shell of applets, a reloadable game library, text, asset, scene and character editing; designed, spiked on Linux and broken into 57 day files. Moved out of the roadmap 2026-12-25 (the user).
- [Visual scripting](plans/future/visual-scripting.md): gameplay logic drawn as graphs in the editor, transpiled to Lua and to C++ under the scripting model (no new virtual machine); comes after the editor. Written down 2026-12-26 (the user); the design is approved and its three spikes are done on Linux and its day files are written (46 days).
- [Unreal asset and level import](plans/future/unreal-asset-import.md): a real UE 5.3+ project's meshes, textures, materials and levels; the EULA review comes first. Moved out of the roadmap 2026-12-26 (the user), with the two below.
- [Unreal Blueprint import](plans/future/unreal-blueprint-import.md): Blueprint logic transpiled to Lua; needs the asset import.
- [Feature-parity push](plans/future/feature-parity.md): advanced rendering, world streaming, prediction and matchmaking; scoped against real priorities when scheduled.
- [Dedicated server mode](plans/future/dedicated-server.md): a game world run with no window, graphics device or sound, accepting remote clients; the same server role inside a player's game, for peer-to-peer play. Written down 2026-12-26 (the user); 10 decisions open, no day files.
- [Our own build types, including shipping](plans/future/build-types.md): the four types inherited from CMake replaced by types defined by purpose and named properties, with a shipping type that holds no development code and a gate that proves it. Written down 2026-12-26 (the user); 10 decisions open, no day files.
- [Replication](plans/future/replication.md): a world's state sent to each viewer inside a byte budget, prioritized by distance, with rules per kind of data (existence, fast state, slow state, events, calls, large data), and a study of seven modes of shared authority for peer-to-peer play; changes are told by their writers, comparing values to find them is forbidden in a shipped game (the user). Written down 2026-12-26 (the user); 8 decisions open, no day files.

## Progress log

_(Append dated entries here as phases/milestones complete, noting anything
that changed from the plan and why.)_

- **2026-11-03 — Phase 2 plan revised after verification.** Added Day 27
  (jobs library, TSan target, thread-safe frame pool); former Days 27-34
  are now 28-35. Settled worker model A (main helps while waiting),
  logical-CPU participant count with `ENGINE_JOB_THREADS` override, job
  ownership/completion rules, injection queue, counter protocol, and I/O
  thread design — see `plans/phase-02-job-system.md` "Design decisions".
  Also this day: removed the hand-rolled libc `mem*`/`strlen` overrides
  (assumption #2 amendment).
- **2026-11-03 — Phase 2 (Job System) implemented, Days 27-35.** Worker
  model A as planned (N-1 pinned workers + main helping in `HelpUntil`).
  One deviation from the day files, recorded in Day 32: `Counter` uses a
  single packed atomic word (waiter bit + count) instead of a separate
  slot exchanged on both sides — the original sketch let the awaiter
  destroy the Counter while a decrementer still touched it. Each day ended
  with a `/code-review high` whose findings are recorded in the day files.
  `FramePool` size classes were confirmed with real frame sizes (all fit
  <=240 B). Phase 4 needs its day files before it can start.
- **2026-11-03 — Phase 3 (documentation tooling) added.** Own docs tool
  in C++ on the foundation (no Doxygen/libclang), planned as Days 36-44
  between Phase 2 and Phase 4; skeleton end-user docs exist under `docs/`.

- **2026-11-03 — UI system added as a new Phase 7.** Found at the desk:
  no phase owned a GUI (only one bullet inside the last-but-one Editor
  phase). Inserted "UI system (widgets & viewport)" after Font & Text —
  retained widget toolkit (menus, buttons, comboboxes, scrollbars, labels,
  ...) plus a viewport widget hosting the rendered 3D world — and
  renumbered the old Phases 7-25 to 8-25 (files renamed, all cross-
  references updated; historical dated design docs under
  `docs/superpowers/specs/` keep their original numbers). The Editor is
  now Phase 27 and builds on Phase 7.

- **2026-11-04 — Phase 4 (Vulkan RHI) broken into Days 45-67.** 23 day
  files under `plans/phase-04-vulkan-rhi/`: design spec and build
  skeleton, core types, null backend, native-window seam, Vulkan
  loader/instance/device/allocator, buffers/textures/swapchain, frame loop,
  SPIR-V workflow, pipelines, bind groups, triangle/compute/cube/lit-cube
  milestones, boundary gate, portability review. Settled calls: Vulkan 1.3
  loaded at runtime, explicit resource-state barriers, dynamic rendering,
  GLSL shaders compiled offline by glslc (assumption #18), GPU tests
  skip without a device.

- **2026-11-04 — Shader toolchain decision.** Hand-written SPIR-V assembly
  dropped: Phase 4 shaders are GLSL compiled offline by `glslc`
  (assumption #18). The long-term source language and DX12/Metal
  cross-compilation path (GLSL+SPIRV-Cross, HLSL+dxc, Slang or our own)
  is recorded as an open decision to settle before Phase 5's material
  system and no later than Phase 17.
- **2026-11-04 - Phase 4 visual milestone (Day 65).** A lit, textured, depth-tested
  cube renders through the Vulkan RHI on Wayland and on X11 (`game/rhi_demo`), with the
  validation layer and synchronization validation reporting nothing over 1000 frames on
  each backend. Measured on an NVIDIA GeForce RTX 3060 (driver 615.78.08) on a 240 Hz
  display: 4.1-4.2 ms/frame (vsync-bound), resident memory +0.4 MiB between frame 100
  and frame 1000. The offscreen golden-image tests (`tests/rhi/golden/`) cover the
  triangle, cube, textured cube and lit cube, each with analytic pixel checks that do not
  depend on the goldens. Changes from the plan along the way: shaders are GLSL compiled by
  `glslc` (assumption #18, decided Day 58); front faces are `CounterClockwise` with the
  Y-flipped projection (found by test on Day 63). The grep gate, hardening and the
  portability review remain (Days 66-67).
- **2026-11-04 - Phase 4 complete (Days 66-67).** The Vulkan boundary is enforced
  by the `rhi_boundary_check` ctest (comment-aware scan, reasoned allow-list, planted-
  violation fixtures); it found two real leaks of the boundary on its first run. Failure
  injection (`FaultInjection`: device loss at a frame, allocation failure) and a 200-resize
  storm are tested; sanitizers are green with a reasoned `lsan.supp`. The portability review
  walked every RHI concept against Direct3D 12 and Metal: one interface change (buffer-to-
  texture copy alignment is now a device cap, 512/256 by default), the rest are backend
  shims filed in the Phase 17/17 notes; the shader format and a mandatory clip-space Y flip in
  any shader translator are recorded as inputs to the open shader-toolchain decision.
  Baseline (RTX 3060, Release): ~0.5-0.6 us per draw recorded, 0.15-0.2 us per barrier,
  14-18 GiB/s uploads, cube pipeline 3.6-5.8 ms. Phase 5 still needs its day files.
- **2026-11-04 - Phase 5 shader toolchain decided: Slang.** Chosen for platform
  portability over GLSL+SPIRV-Cross and HLSL+dxc (assumption #18). Phase 5 is split
  into Days 68-84 under `plans/phase-05-renderer-core/`: deferred lighting (no
  MSAA in the RHI), a generic render graph on top of the RHI, and none of the
  deferred RHI extras (bindless, indirect draws, async compute).

- **2026-11-05 - Phase 5 complete (Days 68-84).** A render graph that owns every barrier and
  records passes in parallel, a material system on Slang reflection and permutations, a deferred
  pipeline (G-buffer, directional/ambient and point-light-volume lighting, ACES tonemap), the
  `renderer_demo` (540 objects, 300 lights, golden image, depth tests), failure injection at every
  stage of a frame, and `renderer_bench` (0.08 us per object, 16 draws for 10000 objects, 99% transient
  pool hit rate). Every shader compiles to HLSL and Metal (`shaders_portability`); the portability
  review lists 4 shims and no interface redesign. Windows (DX12) is next as Phase 6 and needs its day
  files first.

- **2026-11-05 - Three phases inserted before the Windows port: 5 Test scoping, 6 Debugging
  facilities, 7 RHI reset.** The user asked for (a) a way to re-run only the current phase's
  tests during development, with the full suite on phase completion (the suite has grown to
  about 1800 tests), (b) debugging facilities (stack traces, core dumps, minidumps,
  assert/ensure macros) and (c) a hard requirement that any rendering setting can change at run
  time by re-initializing the RHI, which also makes device loss recoverable. Test scoping goes
  first so the other two benefit from it. Everything from the old Phase 6 shifted by 3 (8 Windows,
  9 macOS, 10 Font, 11 UI, 12 ECS, 13 Physics, 14 Audio, 15 Assets, 16 Scripting, 17 Android + iOS,
  18 Consoles, 19-20 Unreal import, 21 Editor, 22 First playable demo, 23+ Feature parity); plan files
  were renamed and cross-references updated, while earlier log entries and dated specs keep the
  numbers they were written with. The three new phases are at goal level and need their day files
  before they start.

- **2026-11-06 - Phase 6 complete (Days 85-90).** Every one of the 1874 tests carries one `phaseN` label from
  `tests/phases.txt` (enforced by `test_phase_labels`); `scripts/test-phase.sh` runs the current phase (default), the
  current phase plus the modules a change touched (`--affected`), one phase, or everything, and always reports
  `ran X of Y tests`. Measured on the development machine: the whole suite in three flavors takes 66 s at `-j16` and
  341 s at `-j1`; a day that touches only the renderer and RHI selects 638 tests (26 s), a day in `engine/foundation`
  selects 871 (38 s), and a new phase's own tests run in about a second. Planted regressions confirmed the design: a
  foundation allocator break is caught by `--affected`; a break in the RHI is missed by `--current` and caught by
  `--affected` and `--all`. CURRENT_PHASE is now 6; Phase 7 (Debugging facilities) needs day files first.

- **2026-11-05 — UI phase scope (then Phase 7, now Phase 13): theming and UI render-to-texture.**
  Theming is a required deliverable (run-time-swappable themes, per
  subtree and per surface, named widget variants), not a stretch. A new
  "UI surfaces" section adds rendering a widget tree into an offscreen
  texture so UIs can appear on world objects such as screens: widgets
  must not assume a window target, and input arrives as an abstract
  event stream a surface can be fed (from a window, or from a ray hit on
  a mesh). The UI phase's definition of done now includes both. Plan-only
  change; that phase still needs its day files before it can start.

- **2026-11-05 — Windows and macOS ports moved up to Phases 6 and 7.**
  The user wants both desktop ports right after the renderer core instead
  of after Scripting. Phases were reordered and renumbered (files renamed,
  cross-references updated; dated design docs from before 2026-11-04 and
  earlier log entries keep the numbers they were written with):
  old 5→7 Font, 6→8 UI, 7→9 ECS, 8→10 Physics, 9→11 Audio, 10→12 Assets,
  11→13 Scripting, 12→5 Windows+DX12, 13→6 macOS+Metal. The iOS platform
  layer left the macOS phase and joined Android in Phase 20 ("Android and
  iOS ports"). Phases 19-21 keep their numbers. Hardware: a Windows PC and
  a 2019 Intel MacBook Pro (Intel/AMD GPU; Apple Silicon behavior stays
  unverified, see `plans/phase-26-macos-metal.md`). Open: how Phases 8-19
  keep the Windows/macOS builds working (assumption #11). Plan-only
  change; Phases 6 and 7 still need day files before they can start.

- **2026-11-06 — Phase 7 (Debugging facilities) planned.** Twelve day files, Days 91-102, under
  `plans/phase-07-debugging-facilities/`: design and spikes, death-test helper, assert/ensure/verify family, stack capture,
  symbolization, crash report content, the crash handler, core dumps, an own Linux minidump writer (crashing thread only)
  and reader, subsystem integration, and the closing run. Planning only; no code. Day 91 settles the open questions with
  spikes.
- **2026-11-06 — Phase 7 scope: Linux implemented, Windows and macOS made ready.** The Phase 7 plan now has 13 days
  (91-103). Linux is the only backend written; a new Day 102 does everything for the Windows (Phase 13) and macOS (Phase 25)
  backends that can be built and tested on Linux (Mach-O and PE module readers with fixtures, a backend conformance
  suite, cross-target syntax checks, per-backend `BACKEND.md` checklists kept in step by a test, a porting guide), so
  those phases write only the OS-call layer. Death tests re-execute the test binary instead of calling `fork`, and a
  gate keeps platform types out of the neutral headers. Mobile and consoles are designed in only. Planning only.

- **2026-11-06 — Phase 7 rebuilt on existing libraries (assumption #20).** Decided: do not hand-write the crash
  machinery. libbacktrace provides stack traces and symbols; a vendored crash-reporting library (proposed sentry-native
  with the Crashpad backend, no upload) provides crash capture and minidumps. The plan drops the own stack walker, ELF
  symbol reader, minidump writer and reader, and the Mach-O/PE readers, and becomes 12 days (91-102). Day 91 selects the
  libraries by spike. Planning only.
- **2026-11-06 — Phase 7 Day 91 done: libraries chosen by spike.** libbacktrace (commit `0b9b49cf4a`) and sentry-native 0.17.6
  with the **Breakpad** backend and no transport. The proposed Crashpad backend was rejected: on Linux it requires libcurl and
  its handler executable needs libcurl plus about 25 shared libraries. Assumption #20 and `CLAUDE.md` name the final choice;
  the spec is `docs/superpowers/specs/2026-11-06-debugging-design.md`.
- **2026-11-06 — Phase 7 (Debugging facilities) complete (Days 91-102).** Linux is implemented; Windows and macOS are ready (audit,
  `BACKEND.md` checklists kept in step with the headers by a test, conformance list, cross-target syntax checks, porting guide).
  Two deviations from the plan, both recorded in the day files: the report is written by a small signal recorder placed in front
  of Breakpad's handler on Linux (the library's `on_crash` hook gets no signal information there and runs on a helper thread);
  and the log ring needed a single-writer slot claim. Closing run: `ran 2371 of 2371 tests (phases: all; flavors: all; display:
  included)`, all passing; planted regressions all caught; both demos 1000 frames clean on Wayland and X11. `CURRENT_PHASE` stays
  6 until Phase 8 has its day files and starts.

- **2026-11-06 — Phase 8 (RHI reset) planned: Days 103-114.** Day files written under `plans/phase-08-rhi-reset/`. Seven design calls recorded in the phase file for Day 103's spec to confirm: a reset destroys and re-creates the `Device` (owner `rhi::DeviceHost`); handle generations are seeded per device so stale handles are detected; owners rebuild from CPU-side sources through a tiered registry; `backend` is a setting (Null to Vulkan tested, Vulkan to DX12/Metal left to Phases 13 and 25); fullscreen needs a new window API (Wayland and X11); a failed reset rolls back; settings are an open registry with declared cost classes. Planning only; `CURRENT_PHASE` stays 6 until Day 103.

- **2026-11-06 — Phase 8 (RHI reset) complete (Days 103-114).** A running application changes any rendering setting through `Renderer::ApplySettings`, which performs the cheapest sufficient action (none, dynamic, swapchain reconfigure, pipeline rebuild, device replacement through `rhi::DeviceHost`), at a frame boundary, with rollback to the previous settings; a lost device or surface recovers through the same path under a retry policy. Every device-owning type keeps its CPU-side source and rebuilds through a tiered registry (`CLAUDE.md` states the rule); handles of a destroyed device are always detected. Verified: 100 resets on the null backend and on the real device leave counts, device memory and descriptors unchanged; the demo picture is byte-identical before and after a reset and matches the golden; six of seven planted regressions caught (the seventh is an equivalent mutant). Measured on one AMD machine: a device reset takes about 40 ms. Deliberately not done: a settings system (the demos have no settings file or `--set`; filed as needed), the backend switch beyond Null to Vulkan (needs a backend registry; Phase 13), HDR10 and cross-adapter checks. The lifecycle checklist for DX12 and Metal is `engine/rhi/BACKEND-LIFECYCLE.md`, kept in step by a test, with a conformance suite. `CURRENT_PHASE` stays 7 until Phase 13 has its day files and starts.

- **2026-11-06 — Phases 9 and 11 inserted; the roadmap renumbered.** The settings system the demos need cannot be built on the scattered file code the engine has
  (`fopen`, `open`, `opendir`, `stat`, `mkdir`, `rename`, string-pasted paths in the foundation, the RHI, the demos, the tools and the tests). Two new phases:
  **Phase 9, File handling** (`io::Path`, the `io::File` interface with sync and async operations, `io::Directory`; every existing access site ported; an access
  gate; Days 115-124 written) and **Phase 11, Settings system** (goal level; its days are written after Phase 9 completes). Every later phase moved up by two:
  Windows and macOS are now Phases 13 and 25, font and text 12, UI 13, ECS 14, physics 15, audio 16, asset pipeline 17, scripting 18, Android/iOS 19, consoles 20,
  Unreal import 21 and 22, editor 23, first playable demo 24, feature parity 25. All references in plans, docs, comments and `CLAUDE.md` were renumbered the same
  way (the phase files are `plans/phase-NN-*.md` with the new numbers). `CURRENT_PHASE` stays 7 until Phase 9 starts.

- **2026-11-07 — Phase 9 (File handling) complete (Days 115-124).** One file and path layer: `io::Path` (value type, `PathStyle` so Windows rules are tested on
  Linux), `io::Error`/`Status` (errors are values), file-system operations and special folders, `io::File` (interface, `LocalFile`, a scheme registry for other
  backends), asynchronous operations over a foundation `IoExecutor` (the job system's I/O thread implements it; `co_await` adapters in `jobs`), and
  `io::Directory`/`ListDirectory`/`WalkDirectory`. A network-like test double passes the same conformance suite as the local file. Every file-access site in the
  foundation, jobs, the RHI pipeline cache, the demos and the tools was ported; the `file_access_check` gate fails on new direct file calls outside a documented allow
  list (the backend, the signal-safe and assert-path descriptor code, `memfd`, tests that plant raw shapes). `engine/foundation/io/BACKEND.md` is the Windows/macOS/
  mobile/console checklist, kept in step by a test, and the neutral headers compile for the Windows and macOS targets. Measured: an asynchronous read through the
  `IoExecutor` seam costs 2.32 us against 2.28 us directly on the I/O thread. Closing run: `ran 2914 of 2914 tests (phases: all; flavors: all; display: included;
  crash tests: included)`, all passing; both demos 1000 frames with validation on Wayland and X11. Deliberately not done (filed in `KNOWN-ISSUES.md`): memory
  mapping, file watching, share modes and locks, the Windows/macOS/mobile/console backends, network and pak backends. `CURRENT_PHASE` stays 9 until Phase 10 (standard types) and Phase 11 (settings
  system) have their day files and start.

- **2026-11-07 — Phase 11 (Settings system) planned: Days 130-139.** Day files written under `plans/phase-11-settings-system/`. Eleven design calls recorded in the phase
  file for Day 130's spec to confirm: the system lives in the foundation (`engine/foundation/settings/`); dotted keys; one shared registry with the renderer as a client;
  `ConfigStore` as an abstract class proven by a non-file store before the file store is written; layers with provenance and a write layer; cheap reads through a published
  snapshot; a damaged file is never overwritten by accident; a hand-written format that preserves comments and order; versioning with migrations and verbatim unknown keys;
  listeners on the changing thread; a check that keeps ad hoc configuration from creeping back. Planning only; `CURRENT_PHASE` stays 9 until Day 125 starts Phase 10 and Day 130 starts this phase.

- **2026-11-07 — Phase 10 (Standard types and container hygiene) inserted and planned: Days 125-129; the settings system became Phase 11 (Days 130-139) and every later phase moved up by one.** Raised after Phase 9: the engine runtime was already free of `std::` containers, but `game/`, the test helpers Phase 9 added and
  `tools/shader_mint` (outside its JSON boundary) were not, there was no standard `byte` and no 128-bit integer. Decisions made with the user: `byte` is an alias of `u8` plus `Span`/`ByteSpan` views; `i128`/`u128` are portable structs (MSVC has no
  `__int128`), tested against `__int128` and a forced-portable build; the rule is enforced in `engine/`, `game/` and `tools/` by a gate, and the older tests (about 1000 uses) are a filed deferral. Phase 11 (Days 130-139) follows it unchanged. Planning only;
  `CURRENT_PHASE` stays 9 until Day 125.

- **2026-11-07 — Rule: no decimal phases; renumber when the plan changes (twice).** The standard-types phase was first planned as "Phase 8.5" so the settings system would keep its number; the user rejected that, and then asked for the
  documentation tooling (the only other decimal, "Phase 2.5") to become Phase 3. Phases are whole numbers; an inserted phase renumbers everything after it, in plans, docs, code comments, tests and `CLAUDE.md`, in the same commit. Final
  numbering: 0 foundation, 1 Linux platform, 2 jobs, **3 documentation tooling**, 4 Vulkan RHI, 5 renderer core, 6 test scoping, 7 debugging, 8 RHI reset, 9 file handling, **10 standard types and container hygiene**, **11 settings system**, 12 Windows/DX12,
  13 macOS/Metal, 14 font and text, 15 UI, 16 ECS, 17 physics, 18 audio, 19 asset pipeline, 20 scripting, 21 Android/iOS, 22 consoles, 23 Unreal asset import, 24 Unreal Blueprint import, 25 editor, 26 first playable demo, 27 feature parity. The settings days are 130-139,
  the standard-types days 125-129. Test labels followed (`phase3` is the documentation tooling, `phase9` the file layer), `CURRENT_PHASE` is 9, and `tests/phases.txt`, `tests/module_map.txt` and the test-phase tooling only accept whole numbers.

- **2026-11-07 — Phase 10 (Standard types and container hygiene) implemented, Days 125-129.** `byte`, `isize`, portable-or-native `u128`/`i128` (checked against `__int128` on millions of random operations, native and forced-portable builds), `Span`/`ByteSpan`, `algorithm.h` (`Min`, `Max`, `Clamp`, `IndexOf`, `Sort` as introsort, `StableSort`), `Append`/`Assign`, and span overloads in the file layer; `engine/` and `game/` spell bytes `byte`/`u8`; `rhi::Span` became the foundation `Span<const T>`; `game/`, `tests/io`, the permutation tests and `tools/shader_mint` outside `reflect_json.cpp` use the engine's types; the `std_container_check` gate (with planted-violation self-tests and an allow list with reasons) keeps it that way, scanning every test directory and allow-listing the six older ones with counts. Not done: the older tests' conversion (a filed deferral), regenerating shaders with `slangc` (not installed here), building the portable 128-bit path with MSVC (Phase 13). Closing run `ran 3030 of 3030 tests (phases: all; flavors: all; display: included; crash tests: included)`, known X11 failure only. Phase 11 (settings) follows.

- **2026-11-07 — Phase 11 (Settings system) implemented, Days 130-139.** One registry (`settings::Registry`) that every module declares settings in, typed `Setting<T>` handles, the `ConfigStore` interface with memory, read-only and file stores (comment-preserving text format, atomic saves, `.bak`, damaged-file protection), a layer stack with provenance (system, user, project, custom, environment, command line), the `Settings` service (apply with rollback, listeners, snapshots, autosave, crash-state), schema versions with migrations and compatibility mode, the renderer's settings as a client, the engine and log settings, `--set`, `--settings`, `--save-settings`, `--list-settings` and generated `--help` in both demos, platform checklist `engine/foundation/settings/BACKEND.md` with a registry-shaped test store, and the `config_access_check` gate (assumption #22). The end-of-phase review (`--max-findings all`) found 18 issues: 14 groups fixed with tests, 4 filed. Closing run `ran 3441 of 3441 tests (phases: all; flavors: all; display: included; crash tests: included)`, known X11 failure only; both demos 1000 frames with validation on Wayland and X11. Not done (filed in `KNOWN-ISSUES.md`): file watching, a UI binding layer, the Windows/macOS/mobile/console stores, list-valued settings. `CURRENT_PHASE` stays 11 until Phase 13 has its day files and starts.

- **2026-11-07 — Phase 13 (Windows port + DX12) planned, Days 147-174.** Decided with the developer: MSVC is the primary Windows compiler with a `clang-cl` build kept compiling (PDBs, a DbgHelp resolver behind `ResolveStackTrace`; libbacktrace stays Linux-only); the CMake toolchain files locate MSVC, the Windows SDK and `clang-cl` themselves (`vswhere`, the Windows Kits registry key), so no Developer Command Prompt is needed; the existing Vulkan backend is ported to Windows before DX12 is written (it proves the window and renderer and gives the same-machine baseline); Linux stays verified on the separate Linux machine on every day that changes shared code; Windows runs the plain and ASan flavors (MSVC has no TSan/UBSan). Also settled while planning: the UCRT is allowed (assumption #2; the phase file's old "no CRT" wording was wrong), a backend registry and format-tagged shader blobs come before DX12, DXIL is minted by `slangc` and committed, the D3D12 baseline is feature level 12_0 / SM 6.0 / binding tier 2 / legacy barriers with no Agility SDK, golden images are never re-blessed for a platform, and line endings are pinned with `.gitattributes`. `CURRENT_PHASE` stays 11 until Day 147 starts.

- **2026-11-07 — Phase 12 (Module layering) inserted before the Windows port, Days 140-146; everything after it renumbered by one.** Measuring the code for `ARCHITECTURE.md` showed nine parts of the foundation in one dependency cycle (six upward includes: the assert failure path into debugging, the log's config file and the I/O thread's crash registration into the file layer and debugging, `os.h` into strings, the window code compiled into the foundation, a program in a library directory), which is why `foundation` is one library and why the Windows plan could not test a layer before all were ported. The developer chose to fix it in its own phase first. New Phase 12: a `module_deps_check` gate with today's violations allow-listed, hooks for the assert report and thread registration, `os.h` below strings, windows and input moved to `engine/platform/`, one library per layer. Renumbered in one pass: Windows/DX12 is now Phase 13 (Days 147-174), macOS 14, font 15, UI 16, ECS 17, physics 18, audio 19, assets 20, scripting 21, Android/iOS 22, consoles 23, Unreal assets 24, Blueprints 25, editor 26, first playable demo 27, feature parity 28; lines that record earlier renumberings were left as written. The Phase 13 days now depend on the layered libraries and test each layer when its backend is ported.
- **2026-11-07 — Phase 12 (Module layering) implemented, Days 140-146.** No include cycle and no upward edge (`module_deps_check`, 136 module edges, 0 problems); the only allow-list entries are the two RHI ones for Phase 13 Day 162. Assert reports and thread registration are hooks installed by `debug` (`log/diagnostics_hooks.h`); `StringView` is a base-layer type; `os::EnvironmentEntry` fills a caller buffer; `log::LoadConfig` is retired; `engine_main` moved to `game/hello_window/`; windows and input moved to `engine/platform/` (library `platform`, namespace still `os::`); the foundation builds as `foundation_base`, `foundation_io`, `foundation_debug` and `foundation_settings` with the `foundation` aggregate. Behavior is unchanged and build times are unchanged. `ARCHITECTURE.md` section 2 is the measured graph.

- **2026-11-08 — Phase 13 (Windows port + DX12 backend) complete, Days 147-174.** Windows x64 builds with MSVC and clang-cl and runs every test (plain and ASan), through Vulkan and Direct3D 12; the backend is chosen at start. The Linux machine's closing run: all four builds (Clang and GCC, unity on and off) clean, `ran 3606 of 3606 tests (phases: all; flavors: all; display: included; crash tests: included)`, docs 4492 of 4492 identical on both machines, both demos 1000 frames with validation on Wayland and X11. `CURRENT_PHASE` stays 13 until Phase 14 has its day files.

- **2026-11-08 — macOS + Metal port postponed (was Phase 14, now Phase 23, just before Android + iOS, which reuses its Metal backend); 3D text and colored glyphs split out of Phase 14 into a new Phase 16.** Final numbering after both changes: font and text 14, UI 15, 3D text and colored glyphs 16, ECS 17, physics 18, audio 19, asset pipeline 20, scripting 21, macOS 22, Android/iOS 23, consoles 24, Unreal asset import 25, Blueprint import 26, editor 27, first playable demo 28, feature parity 29. Plan files, `PLAN.md`, `CLAUDE.md`, `STATUS.md`, the memory notes, the docs and every comment that names a phase were renumbered in the same commits. macOS stays designed in (the RHI, platform and settings seams, the `BACKEND.md` checklists and the macOS cross-syntax checks keep running); nothing macOS-specific is built until Phase 23. Audio (Phase 20) is Linux and Windows until then. Phase 14 is cut to what "hello world" needs (FreeType, one font, atlas, layout, an overlay text pass, grapheme-aware cursor and hit-testing).

- **2026-11-09 — Phase 14 (Font & text rendering) complete on Linux, Days 175-183.** `engine/text` (FreeType 2.15.0 behind one file, `FontLibrary`/`Font`, glyph rasterization, shelf-packed atlas, layout with kerning and wrapping, grapheme-aware cursor and hit-testing) and, in the renderer, `GlyphAtlasTexture` and `TextRenderer` (text shaders in Slang, SPIR-V; a `text` pass after the tonemap; reset- and loss-safe), shown by `renderer_demo --text` (F11) with a golden. The Linux closing run: `ran 3789 of 3789 tests (phases: all; flavors: all; display: included; crash tests: included) in 143 s` (the known X11 window flake failed once), `ctest -L docs` 6 of 6, both demos 1000 frames with validation on Wayland and X11, clean. **Open: the Windows PC has to build and run everything and mint DXIL for the text shaders** (`KNOWN-ISSUES.md`). `CURRENT_PHASE` stays 14 until Phase 15 has its day files.

- **2026-11-10 — Phase 15 (UI system) broken into Days 184-206.** Twenty-three day files: design spec and spikes, a CPU-only `engine/ui` module beside the RHI, the platform input event stream, pointer lock, clipboard and drag and drop on Wayland and X11, the draw list and `renderer::UiRenderer`, themes, widget tree/layout/input routing, the widget set, popups and menus, the viewport widget, UI surfaces (render-to-texture), settings screen and debug overlay, `ui_demo`, one Windows-PC day (Win32 events, DXIL), and the closing day. Nothing started; `CURRENT_PHASE` stays 14.

- **2026-11-09 — Phase 15 (UI system) complete on Linux, Days 184-206 (Day 205 on the Windows PC).** `engine/ui` (CPU toolkit: surface, widget tree, layout, themes with subtree overrides, input routing, popups and modality, drag and drop, clipboard, every widget family, viewport widget with mouse look, UI surfaces rendered into textures with ray-cast input, settings screen, debug overlay), `engine/ui_window`, `renderer::UiRenderer` and the Slang UI shaders (SPIR-V and DXIL), the platform input event stream, pointer lock, cursor shapes, OS clipboard and drag and drop on Wayland, X11 and Win32, and `game/ui_demo` with six goldens. The Linux closing run: `ran 4952 of 4952 tests (phases: all; flavors: all; display: included; crash tests: included) in 147 s`, `ctest -L docs` 7 of 7, the three demos 1000 frames with validation on Wayland and X11, clean. The uncapped end-of-phase review (five area reviewers, about 66 candidates) fixed the real defects (an unbounded loop in `SettingsView::Rebuild`, unclamped `snprintf` lengths, a dangling tab reference, theme changes that missed style padding, Wayland and X11 input and clipboard state) and filed the rest. **Open:** no human has used the UI in a live window beyond the Windows DPI check, and the Windows PC has not run the closing suite after Day 206 (`KNOWN-ISSUES.md`). `CURRENT_PHASE` stays 15 until Phase 16 has its day files.

- **2026-11-09 — Phase 16 inserted: standard-library wrappers (Days 207-221).** On the user's request (an audit of every standard-library use, all wrapped so that only wrapper modules use `std::` directly) the plan gains a phase before 3D text: modules `lang`, `sync`, `cstr` (new) and wrappers in `mem`, `os`, `jobs`; a port of `engine/`, `game/`, `tools/` and `tests/`; a Windows-PC day; the `std_usage_check` gate replacing `std_container_check`. Phases 16-31 became 17-30 (plan files, roadmap, assumptions, STATUS, CLAUDE.md, BUILD.md, KNOWN-ISSUES, comments). Assumption #23 states the rule; the day files are written; nothing started, `CURRENT_PHASE` stays 15.
- **2026-11-10 — ECS moved ahead of 3D text; phases renumbered (user's decision).** ECS is now Phase 17 (`plans/phase-17-ecs.md`, Days 222-236, planned in full: archetype/chunk storage, queries, command buffers, change detection, systems with parallel scheduling through the job system, transforms and hierarchy, the `engine/scene` bridge to the unchanged `RenderScene`, demo port, benchmark against a fixed naive OOP baseline); 3D text, large 2D text and colored glyphs is now Phase 19 (Days 250-265, after the ECS, so its 3D text is an ECS component). Plan files, directories, day numbers, `PLAN.md`, `STATUS.md`, `CLAUDE.md`, the memory notes and the code comments that name them were renumbered in the same commit. Phases 20-31 keep their numbers.
- **2026-11-10 — Phase 19 broken into day files (Days 250-265).** Geometry first (flatten, cleanup, triangulate), large 2D text replaces the scaled-raster stand-in, extruded and beveled 3D text through the renderer, then colored glyphs: COLR v0 via FreeType, and `CBDT`/`sbix` via FreeType with vendored libpng and zlib (the user's decision, 2026-11-10; Day 261 vendors them and amends assumption #17). Nothing started; `CURRENT_PHASE` stays 16 until Day 250.
- **2026-11-10 — Phase 18 inserted: spatial partitioning (Days 237-249; the user's request).** A generic, ECS-based spatial system for physics, rendering and every other consumer: shared shapes in `math`, static and dynamic BVHs, one query vocabulary (overlap, ray, sweep, nearest, pairs, layers, filters), named spatial sets, a pair tracker for physics, ECS components with an incremental parallel sync, entity-facing and batched queries, renderer frustum culling through it behind the unchanged `RenderScene`, benchmarks against baselines fixed on Day 237, a demo. Assumption #24 states the design. 3D text and everything after moved down one: old Phases 18-30 are now 19-31, and the 3D text phase's days 237-252 are now 250-265 (plan files, directories, day numbers, `PLAN.md`, `STATUS.md`, `CLAUDE.md`, the memory notes and the comments that name them were renumbered in the same commit). Day files written; nothing started, `CURRENT_PHASE` stays 17.
- **2026-11-10 — Phase 16 (standard-library wrappers) complete, Days 207-221 (Day 219 on the Windows PC).** Every use of the C++ and C standard library in `engine/`, `game/`, `tools/` and `tests/` goes through a wrapper module of its category (`lang`, `sync`, `cstr`, `os`, `jobs/coroutine.h`, the Phase 10 types); `std_usage_check` enforces it with no Windows exception left. Closing runs: Linux `ran 5055 of 5055 tests`, Windows `ran 3477 of 3477 tests`. Next: Phase 19 (3D text and colored glyphs).
- **2026-11-11 — Phase 18 (spatial partitioning) complete on the Windows PC too.** The four Windows trees build clean and the closing run passes (`ran 3918 of 3918 tests`, the known timing flake aside); the Windows benchmark numbers are in the Day 249 file.
- **2026-11-10 — Phase 18 (spatial partitioning) complete on Linux, Days 237-249.** Shapes in `math`, static and dynamic BVHs, a hash grid, one query vocabulary, the spatial set, the pair tracker for physics, the ECS tier with an incremental parallel sync, entity-facing and batched queries, renderer culling through the tree (17x at 100,000 objects), statistics, debug lines, settings, a benchmark and a headless demo. Closing Linux run `ran 5719 of 5719 tests`. Open: the Windows PC run, and the missed pass conditions (100,000 all-moving agents 156 ms against 80 ms; the 40-unit overlap 2.7 us against 2 us; a quiet-scene sync not timed), for the user to decide. Next: Phase 19 (storage; its day files are not written yet).
- **2026-11-10 — Phase 17 (ECS) complete, Days 222-236 (the Windows half of Day 236 on the Windows PC).** Archetype and chunk storage, queries with change filters, command buffers, systems with sequential and parallel scheduling, transforms and hierarchy, the scene bridge into `RenderScene`, and `ecs_bench` against an object-oriented baseline. Closing runs: Linux `ran 5472 of 5472 tests`, Windows `ran 3755 of 3755 tests`. Next: Phase 18 (spatial partitioning).

- **2026-11-10 — Phases storage (19) and networking (20) added; asset pipeline moved before physics and audio; 3D text moved after scripting (the user's request).** New order from Phase 19: 19 storage (entity persistence: a generic storage interface, a database interface with SQLite as its first implementation, a SQL store; assumption #25), 20 networking (TCP, UDP, QUIC as a spike-gated decision; assumption #26), 21 asset pipeline (was 22), 22 physics (was 20), 23 audio (was 21), 24 scripting (was 23), 25 3D text, large 2D text and colored glyphs (was 19; its Days 250-265 keep their numbers until the phases before it are broken into days, when they shift), 26 macOS + Metal (was 24), 27 Android + iOS (was 25), 28 consoles (was 26), 29 Unreal asset and level import (was 27), 30 Unreal Blueprint import (was 28), 31 editor (was 29), 32 first playable demo (was 30), 33 feature parity (was 31). Plan files, directories, roadmap, assumptions, `CLAUDE.md`, the memory notes, docs and the code comments that name a phase were renumbered in the same commit; progress-log and `STATUS.md` entries written before this date keep the numbers they were written with. The asset pipeline now precedes physics and audio (they can load minted assets) and follows storage (it reuses the component serialization registry) and networking (its network backend sits on the transport layer). `CURRENT_PHASE` stays 18; both new phases are plan files only, not split into days.
- **2026-11-10 — Phase 21 (macOS port + Metal) planned in full: Days 266-347 (the user's request), to run on the Mac on the side of the main line.** Day files under `plans/phase-21-macos-metal/`: the `.metallib`-without-Xcode spike first, then setup and the spec, the foundation port layer by layer (Days 268-277: CMake and Objective-C++, `os`, test tooling and gates, the file layer, jobs, debugging, settings), the CPU modules, three Cocoa days, the null backend, the Metal shader path, six Metal backend days, the golden, renderer, text/UI and lifecycle suites, demos with an arm64 compile check, and the close on three machines. Planning decisions recorded for Day 267 to confirm: Objective-C++ with ARC (no raw `objc_msgSend`, no metal-cpp), no Vulkan on macOS (MoltenVK is third-party), direct slot binding instead of argument buffers, `ShaderFormat::Msl` becomes `MetalLib`. Proposed for the user: a side-phase rule (`SIDE_PHASES`) so `CURRENT_PHASE` stays with the main line, and a macOS day in every later phase as the answer to assumption #11. Hardware corrected: the MacBook's GPU is an integrated Iris Plus 645, the only adapter. Nothing started.
- **2026-11-11 — Phase 19 (storage) broken into day files (Days 250-265, the user's request).** Spec and four spikes first (SQLite VFS over `io::File`, storage layout, the in-memory database's statement set, the SQLite pin), then vendoring SQLite behind a boundary gate, the database interface with its conformance suite, the in-memory backend, the SQLite backend (VFS, then statements and concurrency), the component registry (fields and encoding; versions, upgrades and hostile input), stable identities, the record-level `Store` interface, full and incremental saves, the SQL store (blob schema; column layout, bulk paths, queries), settings, async saves and the demo, and the closing day. **Phase 27 (3D text) day numbers moved from 250-265 to 266-281 and Phase 21 (macOS) from 266-295 to 282-311**, in the same commit (plan files, directories, `CLAUDE.md`, memory notes, `BUILD.md`, `KNOWN-ISSUES.md` and docs; progress-log and `STATUS.md` entries written before this date keep the numbers they were written with). Nothing started; `CURRENT_PHASE` stays 18 until Day 250.
- **2026-11-11 — Phase 19: no in-memory database (the user's decision).** Day 253 was an in-memory `MemoryDatabase` that needed its own SQL parser; the user rejected that. Day 253 is now the SQLite backend's statements, transactions and error mapping on `:memory:` (with the minimal VFS), Day 254 files, locks and crash safety, Day 255 settings, the statement cache, concurrency and the benchmark. The in-memory store is `storage::MemoryStore` (Day 259), which uses no SQL. The portable SQL subset of the spec stays the contract of `SqlStore`. No day was renumbered.
- **2026-11-11 — Phase 19 (storage) complete on the Windows PC too.** The four Windows trees build clean and the closing run passes (`ran 4487 of 4487 tests`, two docs failures fixed: a tutorial sample and a stale reference page); the benchmark misses the 1-percent incremental target on Windows in both cases (neighbouring 381-392 ms, random 1.5 s), numbers in the Day 265 file.
- **2026-11-11 — Phase 19 (storage) complete on Linux, Days 250-265.** Component registry with versions and upgrades, stable identities, the record store, full and incremental saves, `SqlStore` on SQLite (blob and column layouts), settings, asynchronous saves and autosave, benchmarks and hostile-file tests. Closing Linux run `ran 6556 of 6556 tests`. Open: the Windows PC run, and one missed pass condition (random 1% incremental save at 1,000,000 entities) for the user. Next: Phase 20 (networking; day files not written yet).
- **2026-11-11 — Phase 20 (networking) broken into day files (Days 266-281, the user's request).** Design spec and three spikes first (readiness, UDP on loopback, QUIC/TLS/encryption with a recommendation for the user), then addresses and errors, the Linux socket backend with its access gate, the reactor and awaitables on the job system, resolver and listeners, TCP streams, message encoding, the Transport interface with the simulated transport and conformance suite, the three UDP days (handshake, channels and fragmentation, RTT and congestion), the TCP transport, the Windows backend (Windows PC), security and fuzzing, the QUIC/encryption outcome (conditional on the user's decision), and the closing day. **Phase 25 (3D text) day numbers moved from 266-281 to 282-297 and Phase 26 (macOS) from 282-311 to 298-327** in the same commit (the user chose to renumber everything): plan files and directories, `CLAUDE.md`, `BUILD.md`, memory notes, `KNOWN-ISSUES.md`, docs, tests and code comments that name them; progress-log and `STATUS.md` entries written before this date keep the numbers they were written with (Phase 26 entries that say Day 282-289 mean Days 298-305 now). Nothing started; `CURRENT_PHASE` stays 19 until Day 266.
- **2026-11-12 — Phase 15 (UI system) complete on the Windows PC too.** The Windows closing run after Day 206 passed on 2026-11-12 (four trees clean, `ran 4551 of 4551 tests` with every flavor Windows has, docs, the demos on DX12 and Vulkan) except twelve clipboard, drag-and-drop and Alt-key tests that cannot pass while the console session is locked; they passed later the same day on an unlocked desktop (26 of 26 with the rest of their group, plain and asan). `plans/phase-15-ui-system/day-206-docs-and-closing-run.md`.
- **2026-11-12 — Phase 20 (networking) complete on Linux, Days 266-279 and 281; Day 280 (QUIC/TLS/encryption) deferred by the user.** Addresses, sockets, reactor, resolver, TCP streams, codec, the Transport interface with a simulated transport, UDP and TCP transports, rate limits, fuzzing, settings, `net_probe`, `net_demo`, soak and benchmarks. Closing run `ran 7532 of 7532 tests`. Open: the Windows PC run of Days 277-281, unmeasured reactor pass conditions, and where the deferred encryption work lands (it would renumber the plan). Next: Phase 21 day files.
- **2026-11-12 — Phase 20 (networking) complete on the Windows PC too.** Day 278 built the Winsock backend (`select` poller, measured instead of the planned `WSAPoll`); the closing run after Days 277-281: four trees clean, `ran 5141 of 5141 tests (phases: all; flavors: all (plain and asan, no tsan on Windows); display: included; crash tests: included) in 379 s` (only the known flaky Win32 mouse test), docs 7 of 7, `net_demo` over UDP and TCP, the windowed demos on DX12 and Vulkan, the network benchmarks within a few microseconds of Linux (spec section 5). `plans/phase-20-networking/day-281-settings-tools-benchmarks-closing-run-and-review.md`.
- **2026-11-13 — Phase 21 (macOS port + Metal backend) complete on the Mac, Days 282-312; its closing test runs left to the user** (their decision:
  "Skip the tests. Finish this phase. I'll run them later."). The foundation, jobs, debugging, settings, the CPU modules, the Cocoa window and input,
  networking (kqueue), the RHI with a Metal backend (minted `.metallib` libraries with slot tables, direct binding, a binary-archive pipeline cache,
  device loss and resets) and every demo run on macOS; `docs/guide/macos.md`; an arm64 compile-only preset. The Mac's full run before the end-of-phase
  review's fixes: `ran 7414 of 7414 tests` with only known failures (the window tests skipped on a locked screen). Uncapped review: 17 findings, 9
  fixed, 8 declined. Open: the closing runs on the Mac (unlocked), the Linux machine and the PC (which re-minted the DXIL and ran Days 299-310); the user's word on assumption
  #11 (proposed) and the side-phase rule. `plans/phase-21-macos-metal/day-312-docs-and-closing-run.md`.
- **2026-11-13 — Phases renumbered (the user's request): the macOS port is Phase 21 (was 26, Days 282-312, was 298-328), and every phase after it moves up one: asset pipeline 22 (was 21), physics 23, audio 24, scripting 25, 3D text 26 (was 25; its days are 331-346, was 282-297 until the same day, then 313-328 for a few hours).** Plan files and directories, `PLAN.md`, `CLAUDE.md`, `STATUS.md`, `KNOWN-ISSUES.md`, `tests/phases.txt`, `SIDE_PHASES` (21), the `phaseNN` labels, the memory notes, the docs and the code comments were rewritten in the same commit. **Progress-log and `STATUS.md` entries dated before 2026-11-13 that say "Phase 21" to "Phase 26" or give Day 282-328 keep the numbers they were written with unless they are under "Known issues"; read them against this entry** (old 21-25 are now 22-26, old 26 is now 21; old Days 298-328 are now 282-312, old Days 282-297 are now 331-346). Windows PC and the Mac: `git pull --rebase` before the next commit; rebuild (the test labels changed).
- **2026-11-13 — Phase 22 (asset pipeline & resource system) broken into day files (Days 313-331, the user's request).** Design spec and four spikes first (pak layout, content hash, BC encoding, texture upload and the reset), then ids and the versioned blob container, the backend interface with the filesystem backend and mounts, the pak, the mesh, texture (with BC1/BC4/BC5 and a BC7 subset, own deterministic encoders), material and level formats with their minters (levels have the one text form), the resource manager, asynchronous loading with a streaming budget, the resource server and the read-only network backend with a content-hash cache, the `asset_mint` tool, settings, the no-tools-in-the-game gate and `asset_demo`, benchmarks and docs, and the closing runs on three machines. The user's answers: custom source formats only, an own BC encoder, a read-only TCP network backend. **Phase 27 (3D text) day numbers moved from 313-328 to 331-346.** Nothing started; `CURRENT_PHASE` stays 20 until Day 313.
- **2026-11-13 — Phase 22 principles added (the user): loading performance is paramount; load-time conversions are discouraged; asset upgrades are enforced offline whenever possible.** The runtime loads the current format version only (older ones are refused naming `asset_mint remint`; the upgrade chains live in `tools/asset_mint`), the packer and `verify --require-current` enforce it, and blobs are laid out for zero-copy upload with every mip and conversion done at mint time. Days 313-330 were amended (Day 313 gets a fifth spike on the zero-copy load path; Day 330 gets load-performance pass conditions); the day count and numbers are unchanged. Assumption #12 amended.
- **2026-11-13 — Phase 22 dependency principle (the user): a resource dependency can never be broken** (Unreal's broken asset dependencies are the model of what not to build). Stable ids with the path as an alias (no redirectors), typed references resolved at mint time, a standard dependency section in every blob, a tool that refuses to delete or orphan a referenced asset, `pack` refusing an incomplete closure, atomic closure loading at run time, and no silent fallback. Days 313, 314, 315, 316, 321, 322, 323, 327 and 328 amended; no day added. Assumption #12 amended.
- **2026-11-13 — Phase 23 (the engine as a loadable library) added at phase level (the user's request); every phase from the old 23 on moves up one: physics 24, audio 25, scripting 26, 3D text 27, Android/iOS 28, consoles 29, Unreal asset import 30, Blueprint import 31, editor 32, first playable demo 33, feature parity 34.** The new phase has no day files yet, so it cannot start; day numbers are unchanged (3D text stays Days 332-349). Plan files, `PLAN.md`, `CLAUDE.md`, `STATUS.md`, `KNOWN-ISSUES.md`, the memory notes, the docs and comments that name a phase from the old 23 on were rewritten in the same commit; log entries written before this date keep the numbers they had (old 23-33 are now 24-34).
- **2026-11-13 — Phase 22 amended (the user): skeletons, animation and GPU skinning are part of the asset phase; Days 317-322 added, later days renumbered +5 (Phase 22 now Days 313-338, 3D text Days 339-354).** Nothing in the plan or the renderer knew about skinning, the mesh format had no joint attributes, the RHI had no 8- or 16-bit integer or normalized vertex formats, and Phase 30's skeletal import had no format to write into. New days: 317 packed vertex formats in the RHI (all four backends), 318 skeleton format and minter, 319 mesh format (was 317; now with packed attributes, an optional skin stream and a skeleton reference), 320 animation clip format and minter (quantized keys with a measured, declared error bound), 321 the animation runtime (new module `engine/animation`: sampler, blending, additive, root motion, parallel deterministic system, joint palette), 322 GPU skinning from a per-frame joint palette. Decisions recorded in the day files: at most 4 influences and 256 joints per skeleton (v1), weights sum to exactly 255, no retargeting, no morph targets (`MORP` section reserved), nlerp, vertex-shader skinning (compute pre-skinning later), a palette over budget drops instances and counts them. Days 326-338 gained one task each for the skeletal types. Blend trees, state machines and IK remain Phase 34. Day-number references in plans, code comments, `CLAUDE.md`, memory and docs were renumbered; history paragraphs that name old numbers are left as written.
- **2026-11-14 — Phase 22 amended (the user): glTF import added as Days 335-338; later days +3 (Phase 22 now Days 313-341, 3D text Days 342-357).** `asset_mint import-gltf` reads `.gltf`/`.glb` (meshes, skins, animations, images, textures, PBR metallic-roughness materials, optionally the default scene as a level) into the engine formats of Days 318-327, ids kept in an import manifest because a glTF file has no id field; the user chose to vendor the image decoders (zlib, libpng and a JPEG decoder chosen by spike) for the tool only, to insert the days in Phase 22, and to cover meshes, skins, clips, materials and textures. Assumptions #4, #17 and #19 amended. Phase 27 Day 353 now only enables PNG in FreeType from the sources Day 338 vendors.
- **2026-11-14 — Phase 22 amended (the user): Day 328 split in two; later days +1 (Phase 22 now Days 313-341, 3D text Days 342-357; the earlier log entries above were renumbered with it).** The resource manager's day held the manager core, loaders for seven resource types (three of them GPU-backed and device-reset-safe), a level spawner that needs a new `scene -> asset` edge and a golden-image test: about three days of work. Day 328 keeps the manager core and the CPU-side loaders (skeleton, clip, level data, and the mesh, texture and material descriptions) with the closure, handle, stats, settings and change-record work; the new Day 329 builds the GPU-backed loaders (`GpuMesh` with the skin stream, `GpuTexture`, `MaterialId`), the level spawner and the animation adapter, the device-reset test and the golden image. Days 329-356 became 330-355 (plan files, `PLAN.md`, `STATUS.md`, `KNOWN-ISSUES.md`, the memory notes, the guides, the specs and the code comments that name them).
- **2026-11-14 — Phase 22 amended (the user): Day 333 split in two; later days +1 (Phase 22 is now Days 313-341, 3D text Days 342-357; the earlier log entries above were renumbered with it).** Day 333 is the tool's project file, `adopt`/`mint`/`pack`/`verify`/`list`/`check`, the incremental manifest, parallel minting and determinism; the new Day 334 is the reference-safe edits (`copy`, `reid`, `refs`, `rename`, `move`, `delete`), `remint`/`unmint`, `pack --target`, version enforcement and the level column-image question.
- **2026-11-14 — Phase 22 amended (the user): the glTF importer is an in-memory library for the host (option 1 of the user's choice); a Day inserted, later days +1 (Phase 22 is now Days 313-341, 3D text Days 342-357; the earlier log entries above were renumbered with it).** The first plan made the importer an offline tool no program could link; the user's use (the host fetches `.glb` files at run time and wants the imported resources in a `HostMemoryBackend` that the rest of the engine reads) needs bytes in and blobs out. New module `engine/asset_import` (a leaf: nothing in the engine depends on it), a vendored JSON library chosen by spike (yyjson by default) behind one wrapper instead of nlohmann/json (hostile input, no exceptions; the user rejected a hand-written parser), a `GltfSource` interface for external URIs, the import manifest as data, `ImportGltfAsync` on the job system, `ImportIntoBackend`; the image decoders are linked through it (decoders must fail by return value); Day 335 is the library, JSON reader, container and accessors, Day 336 meshes and the first in-memory loop (new), Day 337 skeletons and animation, Day 338 images, materials, the async entry and the command; the Day 339 gate now keeps the runtime libraries free of the importer and lets named programs link it. Assumptions #4, #17 and #19 amended; Phase 23's C API gains the import (below).
- **2026-11-14 — Phase 22 amended (the user): no hand-written JSON parser for the importer.** The same-day entry above proposed our own bounded reader; the user did not want to reinvent JSON parsing. Day 335 starts with a spike among vetted libraries (yyjson by default, RapidJSON, simdjson, jsmn; nlohmann/json is out for this module because it throws or aborts and needs `std` types) judged on hostile-input behavior without exceptions, one allocation cap, license and portability; the winner is vendored pinned under `third_party/`, included only by `engine/asset_import/json_view.*`, and gets its PLAN.md #19 entry that day.
- **2026-11-15 — Phase 22 (asset pipeline & resource system) complete on the Linux machine (Days 313-341).** The formats (skeleton, mesh, clip, texture with the BC encoders, material, level), the blob container with versions, the backends (memory, loose, pak, network) and the resource server, the manager with handles and the async loader, `asset_mint`, GPU skinning and the animation module, and the glTF importer (an in-memory library: JSON by yyjson, images by libpng over zlib and stb_image's JPEG decoder, `ImportGltf` and `ImportGltfAsync`, `asset_mint import-gltf`). Moved out and filed in `KNOWN-ISSUES.md`: a glTF scene as a level, the project registration of a glTF, the golden-image render of an imported model, the animated and three-backend demos, device reset and hot reload in the demo, the loading tutorial, several benchmark pass conditions. The closing runs on the Windows PC and the Mac are open. Phase 23 (physics) needs its day files before it starts.
- **2026-11-15 — Phase 23 (the engine as a loadable library) broken into day files (Days 342-357); Phase 27 (3D text) moves to Days 358-373 (+16).** Sixteen days: the spec and three spikes (342), the shared build on Linux (343), visibility, the export list and the `abi_check` gate (344), one of everything across the boundary (345), the C API core and the function table (346), the loader, the ABI snapshot and the C host (347), shutdown, unload and reload (348), the frame loop, worlds, jobs and crash handling in the C API (349), host-provided content through the memory backend (350), run-time glTF import for the host (351), rendering into a host-owned X11 and Wayland window with readback (352), host-owned input and the host-driven frame (353), the Windows DLL and `HWND` embedding (354, the PC), the macOS dylib and `NSView` embedding (355, the Mac), shared GPU textures, benchmarks and the whole suite against the shared build (356), docs, closing runs and the review (357). The forward references to Phase 27's days (libpng on Day 369, the 3D text spec on Day 358) were renumbered; the history entries above keep the numbers they had.
- **2026-11-15 — Phase 23 amended (the user, out of plan, after Day 353): the C API's public headers move to `include/engine/` and the engine gets an install.** `engine_c.h`, `engine_loader.h` and `engine_abi_version.h` live in `include/engine/` (`#include "engine/engine_c.h"`), so a host linking a pre-built engine needs that directory and no other; `cmake --install --component engine_sdk` installs them with `libengine.so.1` and the `Engine` CMake package (`find_package(Engine)`, `engine::engine`). No day was inserted: the work was done between Days 353 and 354; Windows and macOS packages follow with Days 354 and 355.
- **2026-11-16 — Phase 25 (physics) complete on Linux (Days 373-401).** Rigid bodies (sphere, box, capsule, hull, static mesh, compound), the contact solver with joints, islands and sleeping, the parallel step, CCD, queries, the character controller, events, snapshots with replay, and the C API, with state hashes equal on Linux, Windows and macOS x86-64 (Days 398-399). Day 400 added `game/physics_bench`, the stress tests and a fix of the pair tracker's per-class reach; Day 401 added the Release-only stress run (`physics_bench_large`: 50,000 bodies and a million steps), the closing runs and the uncapped review (five area reviews; confirmed bugs fixed with regression tests, the rest filed in `KNOWN-ISSUES.md`). The PC and Mac closing runs trail and are listed there.
- **2026-11-16 — Phase 25 (physics) broken into day files (Days 373-401, the user's request); Phase 28 (3D text) moves to Days 402-417 (+29).** Twenty-nine days: the spec and six spikes, the determinism foundation, shapes and mass, the world storage, the broad phase on Phase 18, the fixed step, narrow phase (primitives, boxes, hulls with GJK/EPA, static meshes, compounds), the contact solver and its stability, joints (ball/distance/fixed, hinge), sleeping and islands, the parallel step, CCD, queries, the character controller, events and debug draw, snapshots, the Linux hash baseline, the C API (two days), Windows (PC) and macOS (Mac) days that check the hashes, benchmarks, and the closing day. The user chose all shapes (primitives, hulls, mesh, compound), all solver extras (joints, controller, sleeping/islands, CCD), the C API and cross-platform determinism, and said to use libm and not reimplement math; and asked for the broad phase to be an explicit day. The Phase 28 day files, their index, `PLAN.md`, `CLAUDE.md` and the specs that named Days 373-388 were renumbered in the same commit (libpng is now Day 413). Entries dated before this one keep the numbers they were written with.
- **2026-11-17 — Phase 24 addendum built on the Linux machine, Days 373-380 and 383; Days 381-382 (Windows PC, Mac) left to those machines (the user).** Multi-material meshes (renderer index ranges, a material per slot in scenes and levels, `entity_set_mesh_slot_material`, `entity_set_mesh_slot_override`), off-screen surfaces with a per-frame picture ring (`surface_acquire_frame`), the host acceptance scene and `walk_around --offscreen`. The scene found that imported glTF meshes were in a layout the G-buffer cannot draw; the importer now writes the full layout. Details: `STATUS.md`, `KNOWN-ISSUES.md`.
- **2026-11-15 — Phase 24 (scenes for hosts through the C API) built on the Linux machine, Days 358-368, 371 and 372's records (the user: "go day by day until the end of this phase except the Windows and macOS days, but don't run tests until the end").** A world on a surface, cameras, lights and environment, hierarchy/material slots/visibility, skinned animation with cross-fades and joint attachment, a glTF scene as a level, host textures (create/update from any thread, per-surface upload ring, budget), labels, reset/rebind/many surfaces, the walk-around sample and tutorial. Every day was built and its tests written but **not run**; the closing pass (tests, goldens, the uncapped review) follows Day 372. Windows (369) and macOS (370) days are left to those machines. Assumption #28 states the scene rules.
- **2026-11-15 — Phase 24 added: scenes for hosts through the C API (the user's request: the drafted "Phase 23b" is Phase 24, every later phase moves up one).** Physics 25 (was 24), audio 26, scripting 27, 3D text 28 (Days 358-373, unchanged), Android + iOS 29, consoles 30, Unreal asset import 31, Blueprint import 32, editor 33, first playable demo 34, feature parity 35. The plan files and directories (`plans/phase-NN-*`), the roadmap table, the assumptions, `CLAUDE.md`, `BUILD.md`, `KNOWN-ISSUES.md`, the docs, the specs, the code comments and the memory notes were rewritten in the same commit. **Progress-log and `STATUS.md` entries dated before this one that say "Phase 24" or higher keep the numbers they were written with** (old 24-34 are now 25-35). Phase 24 has no day files yet, so it cannot start; Day 357 is still the end of Phase 23.
- **2026-11-15 — Phase 23 (the engine as a loadable library) complete (Days 342-357).** The shared build with hidden symbols and a one-symbol export list on Linux, Windows and macOS, the flat C API (`engine_get_api`, size-prefixed structs, generation handles, an ABI snapshot gate), host-provided content, run-time glTF import, rendering into host-owned windows with input and callbacks, the SDK install, benchmarks (a C call is 15-100 ns, the same through the library), and the tutorial `docs/tutorials/loading-the-engine.md`. Not built: shared GPU textures, plugin hot reload. Phase 24 (scenes for hosts) is next.
- **2026-11-15 — Phase 24 (scenes for hosts through the C API) broken into day files (Days 358-372, the user's request); Phase 28 (3D text) moves to Days 373-388 (+15).** Fifteen days: the spec and five spikes (a renderer on a surface's device, GPU residents per device, live texture upload, world-space labels, golden tolerances), a world on a surface, cameras, lights and environment, hierarchy/material slots/visibility, skinned animation, a glTF scene as a level (the importer's scene output moved out of Phase 22 Day 338), host textures (two days), labels, reset/rebind/many surfaces, Windows (PC) and macOS (Mac) days, the walk-around sample and the host acceptance scene, closing runs and the uncapped review. The plan files and the references to Days 358-373 (libpng on Day 384, the Phase 28 day files and their index) were renumbered in the same commit.
- **2026-11-17 — Phase 26 (audio) broken into day files (Days 402-431, the user's request); Phase 28 (3D text) moves to Days 432-447 (+30).** Thirty days: the spec and six spikes (Linux backend, bit-exact mixing, resampler, command queue, libvorbis vendoring, voice cost), determinism rules and the block hash, formats and the WAV parser, minted clips, the device interface with Null and WAV-file devices, the mixer in three steps (voices, control, buses), filters, delay and reverb, the Linux backend and the run-time device reset, listener and emitters on the ECS, panning to 5.1/7.1, Doppler, occlusion through physics, Ogg Vorbis through vendored libogg and libvorbis in three days, streaming, music, snapshots and the Linux hash baseline, the C API (two days, with a host-driven mode), Windows (WASAPI) and macOS (CoreAudio) days that check the hashes, benchmarks, and the closing day. The user chose all four extras (compressed formats, Doppler and occlusion, streaming music, buses and effects), the spike to decide the Linux backend, a C API plus PC and Mac days, and repeatable mixing with a cross-machine tolerance (relaxed from bit-exact the same day). Plan files, `PLAN.md` (assumption #30), `CLAUDE.md`, `STATUS.md`, the memory notes and the Phase 28 files (libpng is now Day 443) were renumbered in the same commit; entries dated before this one keep their numbers (Phase 28 entries that say Days 402-417 mean 432-447). Nothing started; `CURRENT_PHASE` stays 25 until Day 402. **Same day, two changes by the user: libogg and libvorbis are vendored instead of a hand-written Vorbis decoder, and audio output need not be byte-identical across machines (one build repeatable; other machines compared within a tolerance).**
- **2026-11-17 — Phase 26 (audio) Day 402 done: design spec and six spikes; `CURRENT_PHASE` is 26.** `docs/superpowers/specs/2026-11-17-audio-design.md`. The plan's defaults held; numbers fixed: 256-frame block, 32.32 positions, Hermite default, 256 mixed voices, command lead one block, tolerance 1e-5 / -100 dB (FMA moves the reference scene by 3.3e-7), libogg 1.3.6 and libvorbis 1.3.7 pinned (decode-only, 21 files, fuzz clean under ASan, UBSan off for the vendored files). The Linux backend is recommended as PipeWire (`libpipewire`) plus a raw ALSA fallback, awaiting the user. Occlusion's physics side is a separate target `audio_physics` (layering). Next: Day 403.
- **2026-11-17 — Off-screen surfaces and multi-material meshes folded into Phase 24 as Days 373-384 (the user, from a draft written in a host session; the draft file is gone).** Twelve days: spec and six spikes (373), renderer index ranges (374), per-slot materials in the scene bridge (375), levels and the importer (376), the C API for slots (377), off-screen surfaces in three days (378-380), the Windows PC (381) and the Mac (382), the host acceptance scene and the sample (383), closing and the uncapped review (384). **Everything after Phase 24 moved up 12 days in the same commit: Phase 25 (physics) is Days 385-413 (was 373-401), Phase 26 (audio) Days 414-443 (was 402-431), Phase 28 (3D text) Days 444-459 (was 432-447)**: plan files and directories, `PLAN.md` (roadmap, assumptions), `CLAUDE.md`, `KNOWN-ISSUES.md`, the docs, the code and test comments, the specs and the memory notes were rewritten; **progress-log entries and `STATUS.md` paragraphs written before this date keep the numbers they were written with** (read Phase 25 Days 373-401 as 385-413, Phase 26 Days 402-431 as 414-443, Phase 28 Days 432-447 as 444-459, in anything dated before 2026-11-17 evening). Phase 26 stays paused at Day 414 (done) with Day 415 next; the addendum runs first, and `CURRENT_PHASE` is 24 from Day 373 until Day 415 starts. Nothing of the addendum started.

- **2026-11-17 — Phase 27 (scripting) broken into day files (Days 444-477, the user's request); Phase 28 (3D text) moves from Days 444-459 to Days 478-493 (+34).** Thirty-four days: the spec and seven spikes (444), vendoring LuaJIT behind a boundary gate (445), the script module and the language-neutral backend interface (446), a second tiny backend and the conformance suite (447), the LuaJIT backend and its sandbox and budgets (448-449), value marshalling and the binding registry with thread marks (450), **the multithreading core: partitions, one-owner state checkout, the tick-start world view, command buffers and the ordered merge (451-452)**, math/log/time, settings and ECS bindings (453-456), the script component and a serial system (457), **the parallel script system on the job scheduler (458)**, events (459), latent waits (460), parallel tasks from Lua (461), minted script assets and their loading (462-463), hot reload (464), debugging (465), physics, audio and input bindings (466-468), persistence and replay across thread counts (469), the JIT-versus-interpreter seam (470), the C API (471-472), Windows (473), macOS (474), a scripted multi-core demo (475), benchmarks and stress (476), docs, closing runs and the phase review (477). The user's requirements: **scripted gameplay must run multithreaded; users are not limited to single-threaded scripts as in Unreal**; latent waits, hot reload, sandbox and limits, debugging aids; bindings for ECS, math, log, settings, physics, audio and input; the C API; minted script assets; a second backend to prove the seam. **Phase 28 (3D text) day numbers moved from 444-459 to 478-493** in the same commit (plan files, directories, `CLAUDE.md`, `PLAN.md`, the Phase 22, 26 and ECS spec references; progress-log and memory entries written before this date keep the numbers they were written with). Nothing started; `CURRENT_PHASE` stays 26 until Day 444, which sets it to 27.
- **2026-11-18 — Phase 26 (audio) complete on Linux (Days 442-443).** `audio_bench`, stress tests, "Cost and limits" in the guide (1,000 Hermite voices use 61 percent of a 5.33 ms block); closing run `ran 10353 of 10353 tests (phases: all; flavors: all; display: included; crash tests: included)`; the uncapped four-area review fixed the memory-safety and finiteness findings and recorded the rest in `KNOWN-ISSUES.md`. `CURRENT_PHASE` stays 26 until Phase 27 Day 444.
- **2026-11-18 — Phase 27 (scripting) started, Day 444.** Design spec and seven spikes (`docs/superpowers/specs/2026-11-18-scripting-design.md`): partitioned LuaJIT states on the job scheduler give identical state hashes at 1 to 16 threads; the plan's budget design was amended (an instruction hook cannot stop JIT-compiled code, so budgeted worlds run interpreter-only; `pcall`, `coroutine.resume` and the string pattern functions are replaced in the sandbox). `CURRENT_PHASE` is 27; the user's decisions on the pin, `P`, world access and budget versus JIT are pending.
- **2026-11-19 — Phase 27 (scripting) complete on Linux (Days 444-472, 475-477; Windows and macOS Days 473-474 are the user's).** Partitioned LuaJIT scripting on the job scheduler with identical state at any thread count, events, latent waits, pure tasks, hot reload, persistence and replay, physics/audio/input bindings, a C API, a second backend, the scripted demo (headless), benchmarks and a hostile-script suite; documented with a mental-model page and two tutorials. Closing run `ran 11208 of 11338 tests (phases: all; flavors: all; display: excluded; crash tests: included)`; the uncapped review fixed 8 findings and recorded the rest in `KNOWN-ISSUES.md`. `CURRENT_PHASE` stays 27 until Day 478.
- **2026-11-19: the container audit fixes are planned as a maintenance series (`plans/maintenance/container-audit.md`, 12 days).** The audit (`plans/maintenance/container-audit-2026-11-19.md`) found slow containers and algorithms that were chosen because the fast container lacked a feature, plus three correctness problems (a 256-owner cap in `DeviceResources`, path keys stored as a hash and never compared, and an unsorted "sorted" joint list in the physics step). The user chose a maintenance series over a new phase (no renumbering) and a benchmark day first. No phase or day number changes, and Phase 28 starts after the series.
- **2026-11-20: log devices (maintenance series, `plans/maintenance/log-devices.md`).** The user asked for a log device interface with stdout as the default; chosen: several devices at once, a maintenance series (no renumbering), a coloured TTY device that replaces stdout on a colour-capable terminal, and a file device with rotation. Built on Linux the same day; the Windows and macOS runs are the user's.
- **2026-11-23 — 3D text (Phase 28, Days 478-493) moved out of the roadmap into a future project (the user: "it's not that urgent").** `plans/future/3d-text-and-color-glyphs.md` and its 16 day files (renamed `day-01` to `day-16`) keep the plan; the roadmap loses the row and the later phases are renumbered: Android and iOS 29 to 28, consoles 30 to 29, Unreal asset import 31 to 30, Unreal Blueprint import 32 to 31, editor 33 to 32, first playable demo 34 to 33, feature parity 35 to 34 (plan files renamed `phase-28-*` to `phase-29-*`; references in plans, `CLAUDE.md`, `BUILD.md`, `KNOWN-ISSUES.md`, the specs and code comments updated; the dated entries of this log and `STATUS.md` keep the numbers of their day). Nothing built depends on it: text above the atlas's largest size keeps drawing from the largest raster, scaled up. The next phase is 28 (Android and iOS); it needs its day files before it starts. `CURRENT_PHASE` stays 27.
- **2026-11-23 — Phases reordered after 28 (the user).** The first playable demo and the editor now come before the ports: old Phase 34 is Phase 29, old 33 is 30, old 29 (Android + iOS) is 31, old 30 (consoles) is 32, old 31 (Unreal asset import) is 33, old 32 (Unreal Blueprint import) is 34; Phase 35 keeps its number. Plan files, `PLAN.md`, `STATUS.md`, `CLAUDE.md`, the docs, the comments and the memory notes that name them were renumbered in the same commit; log lines that describe earlier renumberings keep the numbers they had.
- **2026-11-23: double precision for world positions (maintenance series, `plans/maintenance/double-precision.md`, 11 days, after Phase 28).** The user: the engine needs Unreal-style large world coordinates, doubles wherever a world position lives, camera-relative `f32` on the GPU. Built on Linux 2026-11-23 (Days 1-11); the Windows and macOS confirmation runs are the user's (`KNOWN-ISSUES.md`).
- **2026-11-23 — Instancing design settled (Phase 28 Day 494; `docs/superpowers/specs/2026-11-23-instancing-design.md`).** Four spikes: the entity path costs 30.7 ms to prepare 100,000 visible objects (the cull 24 ms), so instance sets are separate from entities; a 40-byte record (position, quaternion, scale); chunks of 256 instances in Morton order (cull of 1,000,000 in 0.26 ms against 2.33 ms per instance); the hierarchy is a depth-first array with `subtree_size` and a parent index. Days 495-501 keep their scope. The user then required large-world precision: chunks and tree roots keep `f64` origins with `f32` offsets and the cull takes a render origin (zero until the renderer is camera-relative); the engine-wide move to double-precision positions (math types, physics, camera, C API) comes afterwards and is in KNOWN-ISSUES.md.
- **2026-11-23 — New Phase 28, extra rendering features (the user: height maps, instanced meshes, hierarchical instanced meshes, sky box rendering).** `plans/phase-28-extra-rendering-features.md` is at goal level; its day files must be written before it starts. The phases after it moved up by one again: Android + iOS 29, consoles 30, Unreal asset import 31, Unreal Blueprint import 32, editor 33, first playable demo 34, feature parity 35 (plan files renamed; references updated in plans, `CLAUDE.md`, `BUILD.md`, `KNOWN-ISSUES.md`, the specs, the docs and the code comments). `CURRENT_PHASE` stays 27.
- **2026-11-23 — Phases 31 and 32 (Android + iOS, consoles) moved to the future projects (the user).** `plans/future/android-ios.md` and `plans/future/consoles.md`; Unreal asset import is now Phase 31, Unreal Blueprint import 32, feature parity 33 (plan files renamed). Live references (CLAUDE.md, BUILD.md, backend notes, specs, plan files) follow; dated log and `STATUS.md` entries keep the numbers of their day. A future project gets its phase number when the user schedules it.
- **2026-11-24 — Phase 28 (extra rendering features) built.** Days 478-505: the cube texture and the sky pass, terrain (height maps, tiles, layers, the height-field collider), instance sets, instance hierarchies with levels of detail and wind, the C API and script surfaces for all of them, Direct3D 12 and Metal ports, and the render features demo and benchmark (a million instances culled in 0.2 ms on 16 threads, a 126-tile selection on an 8192 by 8192 map in 0.004 ms, 1% of a 100,000-node hierarchy recomposed in 0.18 ms). New assumptions #33 and #34 record the terrain and instancing decisions. Three tutorials close the phase (the sky, a landscape, a forest).
- **2026-11-24: known issues Linux can fix (maintenance series, `plans/maintenance/linux-known-issues.md`, 8 days, done on Linux 2026-11-24).** Phase 28's uncapped review recorded 29 findings it did not fix, and its days listed limits; with the failing and flaky Linux tests and a few Phase 25 to 27 leftovers they form eight days (terrain, the terrain C API, the height-field collider, instances, the sky and cube, test failures, audio and script leftovers, closing). Decisions: the ABI minor version was left as it is (2026-11-24); `audio.play` placement (`position`, `entity`) was built, a script-visible `AudioSource` was not; the level format change and `script_unload` stay open. The closing run and review are in Day 08's file.
- **2026-11-29 — New Phase 29, our own build tool (the user: "I don't want to rely on cmake shenanigans for the future of the project").** Design `docs/superpowers/specs/2026-11-29-build-tool-design.md` (approved by the user the same day); `plans/phase-29-build-tool.md` and its 32 day files (Days 506-537) written. CMake goes completely (the vendored libraries' CMake and the test layer included); bootstrap by script and a single compile; the tool scans the tree, an optional `build.conf` is used where present; migration layer by layer against CMake's compile commands; speed is measured, not a gate, and the user decides on the deletion day after seeing the numbers; IDE project generators later (VS Code works from `compile_commands.json`). The phases after it moved up by one: first playable demo 30, editor 31, Unreal asset import 32, Unreal Blueprint import 33, feature parity 34 (plan files renamed; live references in `CLAUDE.md`, `KNOWN-ISSUES.md`, the plans, specs and a code comment follow; dated log and `STATUS.md` entries keep the numbers of their day).
- **2026-11-29 — Phase 29 Day 506 done (Linux): the CMake inventory, the design details and the Linux baseline.** The inventory (`docs/superpowers/specs/2026-11-29-build-tool-inventory.md`) found the test layer about twice the size assumed: the test runner is two days and the phase is Days 506-538 (Days 520-537 renumbered to 521-538). Design corrections are in the spec ("Changes from the inventory"). `CURRENT_PHASE` is 29.
- **2026-12-09 — New Phase 35, pathfinding and navigation (the user's request; no day plans yet).** `plans/phase-35-pathfinding.md` is at goal level with the open questions (own implementation or a library, the determinism rule, 2D and 3D, large worlds); it is last in the roadmap so nothing was renumbered. Moving it before the first playable demo (Phase 30) means renumbering Phases 30 to 34 in one commit. It cannot start before every day has its own file (CLAUDE.md, "Planning policy").
- **2026-12-16 — Pathfinding and navigation is Phase 30; Days 541-568 planned (the user: "move pathfinding to 30 and plan the days").** Renumbered in one commit: the first playable demo is Phase 31, the editor 32, Unreal asset import 33, Unreal Blueprint import 34, feature parity 35 (`plans/phase-NN-*` files renamed; the roadmap, `CLAUDE.md`, the phase files and the specs that name them updated; done day files keep the numbers they were written with). `plans/phase-30-pathfinding/` has 28 day files: design and spikes (541), vocabulary (542), the bake pipeline (543-549), the runtime mesh and queries (550-554), following, avoidance and the crowd (555-557), dynamic obstacles and streaming (558-559), the ECS, 2D grids, scripts, the C API (560-563), debug draw (564), demo and benchmarks (565), Windows and macOS (566-567, the user's), closing (568). The decisions in the phase file (own implementation, the physics determinism rule, tiled mesh plus a grid, tile cache, queries as jobs, streaming hooks) are Claude's proposals for the user to confirm or change; Day 541's spikes check them. `CURRENT_PHASE` stays 29 until Day 541.
- **2026-12-10 — Phase 29: a day of speed work inserted before CMake goes (the user, after the speed report).** Day 538 is new; deleting CMake is Day 539 and the closing Day 540.
- **2026-12-18 — Phase 30 (pathfinding and navigation) complete on Linux, Days 541-568.** Our own navigation module, no library: bake, blob, mesh, queries, links, crowd, tile cache, streaming, ECS, grids, scripts, C API, debug draw, demo and benchmarks; three tutorials, the glossary terms and the finished guide; the uncapped phase review and the closing runs are recorded in `plans/phase-30-pathfinding/day-568-docs-tutorials-closing-runs-and-review.md`. The Mac ran Day 567; the Windows PC (Day 566) is still the user's. `CURRENT_PHASE` stays 30 until Phase 31's first day.
- **2026-12-19 — New Phase 31, the particle system (the user: "the engine lacks a particle system"); everything after it renumbered +1.** `plans/phase-31-particle-system.md` is planned in full the same day (the user: "write the day files; GPU simulation should be preferred if possible, with a CPU fallback"), Days 569-597: emitters as data, one description and two simulators (the GPU by default, the CPU as the reference, the fallback and the only one with a state hash), instanced billboard/mesh/ribbon draws, ECS, C API and scripts. Renumbered in one commit: the first playable demo is Phase 32, the editor 33, Unreal asset import 34, Unreal Blueprint import 35, feature parity 36 (`plans/phase-NN-*` renamed, the roadmap, `CLAUDE.md`, `KNOWN-ISSUES.md`, the plan and spec files that name them); the older log entries keep the numbers they had. `CURRENT_PHASE` stays 30.
- **2026-12-19 — Phase 31 (the particle system) started, Day 569 done.** Design spec `docs/superpowers/specs/2026-12-19-particles-design.md` with seven spikes (the GPU step is 50 to 58 times faster than one CPU thread, atomics in an append cost nothing measurable, the random source is equal on both over 10 million draws, the GPU fuses multiply-adds unless minted `-fp-mode precise`, which makes it bit-equal to the CPU); assumption #36; `CURRENT_PHASE` is 31.
- **2026-12-22 — Phase 31 (particles) complete, Days 569-597.** One description on two simulators (CPU reference, GPU default) on Vulkan, Direct3D 12 and Metal; ECS, scripts, C API, minter, debug draw, demo, benchmarks and tutorials. What is not checked is in `KNOWN-ISSUES.md`.
- **2026-12-22 — New Phase 32, the application loop (the user), before the first playable demo; later phases renumbered +1.** The demo is Phase 33, the editor 34, Unreal asset import 35, Blueprint import 36, feature parity 37. `MainLoop`, one system tick shared with the C API, and `Application`; Days 598-606. Older phase references left stale by earlier renumberings were corrected where their meaning was clear; history entries keep the numbers of their day.
- **2026-12-22 — Phase 32 ports every demo (the user).** The one porting day became three (604 simulation demos, 605 rendering demos, 606 window-only and headless ones); Windows and macOS are Day 607, the closing day 608.
- **2026-12-22 — Phase 32 (the application loop) started, Day 598 done.** Design spec `docs/superpowers/specs/2026-12-22-application-loop-design.md`; one tick of fixed length does not give physics and particles one step at every rate, so the tick tells them to step; `CURRENT_PHASE` is 32.
- **2026-12-22 — Phase 32 (the application loop) complete, Days 598-608.** `engine/loop`, `engine/simulation` and `engine/app`; every demo derives from `app::Application`; one tick order, shared with the C API. The closing full runs on Windows and macOS are waiting.
- **2026-12-22 — Phase 33 planned, Days 609-624.** SMAA (not FXAA), temporal (the default), multisampling and supersampling through the render scale, one method at a time; no temporal upscaler. Design `docs/superpowers/specs/2026-12-22-anti-aliasing-design.md`.
- **2026-12-22 — Phase 33 started, Day 609 done.** Spikes: lighting every sample beats finding edge pixels; particles need a reactive mask under temporal anti-aliasing.
- **2026-12-22 — Phase 33 gains Day 610, GPU timestamp queries (the user); the later days renumbered +1, now 609-624.**
- **2026-12-22 — New Phase 33, anti-aliasing (the user; no day plans yet), after the application loop and before the first playable demo; later phases renumbered +1.** The renderer had none: multisampling was left out with deferred lighting (Phase 5) and the post-process filter meant to replace it was never planned. All four: post-process filter, render scale, temporal, multisampling. The demo is Phase 34, the editor 35, Unreal asset import 36, Blueprint import 37, feature parity 38.
- **2026-12-22 — Phase 33 (anti-aliasing) complete, Days 609-624.** SMAA, temporal anti-aliasing (the default), 2x, 4x and 8x multisampling and a render scale, on Vulkan, Direct3D 12 and Metal; GPU timestamp queries. The review's fixes wait for a build on Windows and macOS.
- **2026-12-22 — Phase 34 planned, Days 625-644.** One level, keyboard and mouse, C++ core with Lua AI, in `game/`; the demos and benchmarks move out of it first. Still before the editor.
- **2026-12-25 — Phase 34 done on Linux (Days 625-641 and 644).** The game, its guide and tutorial, the closing run in every flavor and the phase review. The user then ran it on Windows and macOS (Days 642 and 643): the phase is complete.
- **2026-12-25 — Phase 35 planned, Days 645-701.** The editor: projects outside the engine, a shell of applets, a reloadable C++ game library over an engine that exports only what it marks, a text editor, assets, scenes and a character editor. One phase with seven checkpoints (the user). Video playback and shadows added to the future projects.
- **2026-12-25 — The editor (Phase 35, Days 645-701) moved to the future projects (the user).** `plans/future/editor.md` and its 57 day files, renumbered 1 to 57 within the project; the design and the spike stay valid. No later phase moves: shadows take its number.
- **2026-12-25 — New Phase 35, shadows, planned, Days 645-666 (the user).** It was a future project for a few hours. Sun, spot and point lights (the game's level has 15 point lights and no sun), a fixed soft edge with contact hardening as an optional day, on by default with a switch on each light. Design `docs/superpowers/specs/2026-12-25-shadows-design.md`, approved (the user, 2026-12-25).
- **2026-12-25 — Phase 35 started; Day 645's spikes hold the design up.** All 90 lamp tiles of the game's level cost 0.61 ms of GPU (0.74 ms with 102 enemies) against a target of 2 ms; 16-bit depth is good enough; `DepthTexture2D` is the spelling that works for Metal.
- **2026-12-26 — Phases 36-38 moved to the future projects (the user):** Unreal asset import, Unreal Blueprint import and the feature-parity push. The roadmap now ends at Phase 35; no numbers move.
- **2026-12-26 — Visual scripting added to the future projects, after the editor (the user).** Graphs transpiled to Lua and to C++, under every constraint of the scripting model, with no new virtual machine. `plans/future/visual-scripting.md`; design `docs/superpowers/specs/2026-12-26-visual-scripting-design.md`, approved the same day (20 decisions). Its three spikes were done on Linux the same day, none failed (`docs/superpowers/specs/2026-12-26-visual-scripting-spikes.md`): the two targets agree to the bit once powers and math go through bindings and the runtime seeds resumed waits itself.
- **2026-12-26 — Visual scripting: the day files are written.** 46 days in seven checkpoints under `plans/future/visual-scripting/`: language and checker (1-11), Lua target (12-17), native behaviors in the script runtime (18-23), C++ target with the agreement suite and the first Windows and macOS runs (24-31), graph editor (32-39), debugging (40-42), closing (43-46). Days 1 to 31 need nothing of the editor. Still a future project, not scheduled.
- **2026-12-26 — Dedicated server mode and replication added to the future projects (the user).** `plans/future/dedicated-server.md`: a world with no window, device or sound, accepting remote clients, and the same server role inside a player's game for peer-to-peer play (the user, the same day). `plans/future/replication.md`: state sent per viewer, prioritized by distance, with rules per kind of data; it leaves the feature-parity push's list. Both are written from the guides and headers, with no spike; their decisions are open and neither has day files. Found while writing: `engine/app` links the renderer, the RHI and the window layer, and `game/game_world.h` includes renderer and RHI headers, so "no rendering" needs work in both.
- **2026-12-26 — Our own build types added to the future projects (the user).** `plans/future/build-types.md`: `debug`, `release`, `relwithdebinfo` and `minsizerel` came from CMake and are optimisation presets; none means a shipped game. The plan defines types by purpose and properties, adds shipping, moves our uses of `NDEBUG` behind `build_defs.h` and proves by a gate that development code is absent. Replication's rule (no comparison of values in a shipped game) rests on it. Decisions open, no day files.
