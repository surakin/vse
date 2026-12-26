# Visual scripting project / Day 11 — The Command Line and the Checkpoint

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 10.
**Checkpoint:** Language and checker.

Checkpoint 1 ends with something to try.

## Tasks

- [ ] `asset_mint check-graph FILE... [--events FILE]`: reads, checks and lowers; prints each message as `file:line: code: text (node N)`; exit status says whether anything failed. Arguments through `os::CommandLine`.
- [ ] `--dump-lowered` prints the structured form; `--catalogue` prints the node list.
- [ ] The guide page `docs/guide/visual-scripting.md` (reference style only): the source format, the node kinds, the checker's messages.
- [ ] The user tries it: writes or changes a graph as text and reads the errors. What that shows is recorded here and later days are adjusted.

**Done:** A graph written as text is checked from the command line; the checkpoint was tried and its notes are in this file.

## Post-implementation code review

(To be filled in when the day is done.)
