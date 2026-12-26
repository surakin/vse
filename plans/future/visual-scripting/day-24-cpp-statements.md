# Visual scripting project / Day 24 — The C++ Back End: Statements and Expressions

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Days 10 and 23.
**Checkpoint:** C++ target.

C++ from the same structured form, in the engine's own rules.

## Tasks

- [ ] Expressions and statements with the Lua back end's meaning: a float is `f64`, an integer `i64` within the language's range, the same operations in the same order, one operation per node, no re-association; binding calls through Day 22's helpers.
- [ ] Flow control; variables as members of a generated instance struct; constants written to the same bits as the Lua back end writes.
- [ ] The generated code follows the rules of our own code: the wrapped types, no `std`, no exceptions, warnings as errors with Clang and GCC, both unity modes; formatted by the generator to `.clang-format`'s shape, with a comment naming each statement's node.
- [ ] A loop is emitted plainly: no budget (decision 6).
- [ ] Committed expected text for the mover reference graph; a test compiles every emitted fixture.

**Done:** The mover reference graph emits C++ that compiles clean in both unity modes with both compilers.

## Post-implementation code review

(To be filled in when the day is done.)
