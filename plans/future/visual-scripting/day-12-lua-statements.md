# Visual scripting project / Day 12 — The Lua Back End: Statements and Expressions

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 11.
**Checkpoint:** Lua target.

Readable Lua from the structured form.

## Tasks

- [ ] Expressions and statements: `+ - * /` and comparisons as operators, every other operation as its binding call; temporaries as locals with names made from the node (`n12_result`).
- [ ] Flow control: branch, sequence, switch, for, for-each (over an array with `ipairs`; **never `pairs`**), while.
- [ ] Variables as fields of `self`; constants written so that they read back to the same bits (a float that `%.14g` would shorten is written in full).
- [ ] A comment on each statement names its node; the layout is stable (the same form gives the same bytes).
- [ ] A test scans every emitted file for `^`, `%`, `math.`, `pairs(` and fails on any.

**Done:** The mover reference graph emits Lua that compiles, with committed expected text.

## Post-implementation code review

(To be filled in when the day is done.)
