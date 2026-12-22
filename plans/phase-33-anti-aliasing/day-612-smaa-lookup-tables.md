# Phase 33 / Day 612 — SMAA Lookup Tables

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 611.

SMAA reads two tables: area (160x560, RG8) and search (64x16, R8). Our mint computes them.

## Tasks

- [ ] Read the published SMAA paper and its table generator; record in the day file what was read and its licence, and add the attribution where the licence asks for it.
- [ ] `tools/smaa_mint`: writes both tables as one committed include file under `engine/renderer/`; options through `os::CommandLine`; registered in `tests/module_map.txt`, `ARCHITECTURE.md`, `modules.txt`.
- [ ] The same bytes on every run and compiler: integer or fixed-step arithmetic where `libm` could differ.
- [ ] Tests: sizes exactly 179200 and 1024 bytes; two runs equal; the committed file equals a fresh mint; the no-crossing pattern is zero; the area table is symmetric where the patterns mirror.

**Done:** The tables are committed, deterministic and checked by a test.

## Post-implementation code review

(To be filled in when the day is done.)
