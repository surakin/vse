# Spike: the engine as a C++ shared library and a reloaded game library (the editor project)

Done 2026-12-25 on Linux x86-64, in a throwaway clone (the shared build with hidden visibility and the version script turned off, every engine module whole-archived). No project code changed.

## Measured

| | |
|---|---|
| Exported symbols | 34,575 (29,712 in `vse::`); with only what the C API links, 33,770 |
| Library size | 55 MB |
| Unresolved `vse::` symbols | none |
| One state | yes: a game library and the host see one `HeapAllocator::Default()` and one `ecs::ComponentRegistry` |
| Load, change a component, rebuild, reload | works (Clang game library) |

Windows: not measured. A DLL exports at most 65,535 symbols; the count there, and loading and reloading, need the PC.

## Found

1. **The component table only grows.** Each load registers the library's components again (a new id each time); after 128 the table is full. The old entries keep function pointers (move, destroy, construct) into unloaded code, by reading `ecs/component.h`. The ECS needs to re-register or drop a component by name, and no world may hold a component of a library being unloaded.
2. **GCC keeps the library loaded.** Its inline statics are `STB_GNU_UNIQUE` symbols, which stop `dlclose` from unloading; with `-fno-gnu-unique` there are none and it unloads. Game libraries (and the shared engine) need that flag with GCC.
3. **The export list is all or nothing as tried.** Third-party symbols (FreeType, LuaJIT, SQLite, Vorbis, sentry, zlib and libpng) are exported too.

## Not tried

Settings, log channels, jobs, threads, thread-local destructors and other registrations left by a game library; a sanitizer build; macOS.

## Second round: hidden by default, only what is marked exported

Same clone, hidden visibility back on, no version script, a `VSE_EXPORT` macro on what the small game library needed. The library now creates entities with its own two components and `ecs::LocalTransform`, queries them, builds a string and logs.

| | |
|---|---|
| Marked for the game library to link | 7: `ComponentRegistry`, `World`, `EntityTable`, `Archetype`, `Log`, `LogCore`, `detail::AssertFailed` |
| Exports | 939, of which 62 `vse::`; the rest is third-party code, which the build does not compile hidden |
| Component ids, host and game library | the same, matched by a hash of the type's signature |
| 200 reloads | the table holds 3 types |

- **Only two engine components declare `kComponentName`**; the others were told apart only by order of first use. A hash of `__PRETTY_FUNCTION__` served here. It needs one compiler for engine and game, and two different types of the same name in anonymous namespaces would share it: the real change must refuse that or require names.
- **`HeapAllocator::Default()` is one object per module.** It has no data, so this is harmless.
- **A game library's `ENGINE_ENSURE` registers its call site in the engine's list** (`tools/shared_state_check/allowlist.txt`), which would point into unloaded code. Not tried; it has to be removed on unload.
- **Third-party symbols need hiding** in the shared build.
- Linking a game library does not fail on a missing export; loading it does. Link game libraries with `--no-undefined`.

Not tried in this round: a GCC-built library, Windows, macOS, class-wide export under MSVC (C4251).
