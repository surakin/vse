# Spike: the engine as a C++ shared library and a reloaded game library (Phase 35)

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
