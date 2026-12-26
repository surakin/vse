# Visual scripting project / Day 30 — Windows: the Two Targets (the user's PC)

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 29.
**Checkpoint:** C++ target.

Before the editor work starts: do the targets agree with MSVC and clang-cl. The spikes ran on Linux only.

## Tasks

- [ ] Everything so far builds with `windows-msvc` and `windows-clang-cl`, both unity modes; the generated C++ is warning-clean under `/W4 /WX`.
- [ ] The floating-point options the agreement needs on MSVC (no contraction, no fast math) are confirmed in the tool's option table, or added with their reason.
- [ ] The agreement suite, plain and asan: Lua against C++ on Windows. Hashes **between** Windows and Linux are compared for graphs that use `+ - * /` and `sqrt` only (libm functions differ across machines: the scripting guide says so already) and the result is recorded.
- [ ] C++20 coroutines under MSVC: frame sizes and the partition allocator.
- [ ] `KNOWN-ISSUES.md`: the Windows line of the spikes' waiting runs removed.

**Done:** The suite passes on Windows with both compilers; the day file quotes the final lines.

## Post-implementation code review

(To be filled in when the day is done.)
