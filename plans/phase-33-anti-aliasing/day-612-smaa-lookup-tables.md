# Phase 33 / Day 612 — SMAA Lookup Tables

**Phase:** [Phase 33 — Anti-Aliasing](../phase-33-anti-aliasing.md)
**Depends on:** Day 611.

SMAA reads two tables: area (160x560, RG8) and search (64x16, R8). Our mint computes them.

## Tasks

- [x] Read the published SMAA paper and its table generator; record in the day file what was read and its licence, and add the attribution where the licence asks for it.
- [x] `tools/smaa_mint`: writes both tables as one committed include file under `engine/renderer/`; options through `os::CommandLine`; registered in `tests/module_map.txt`, `ARCHITECTURE.md`, `modules.txt`.
- [x] The same bytes on every run and compiler: integer or fixed-step arithmetic where `libm` could differ.
- [x] Tests: sizes exactly 179200 and 1024 bytes; two runs equal; the committed file equals a fresh mint; the no-crossing pattern is zero; the area table is symmetric where the patterns mirror.

**Done:** The tables are committed, deterministic and checked by a test.

## Post-implementation code review

**Implemented (2026-12-22, Linux).** Read: `Scripts/AreaTex.py`, `Scripts/SearchTex.py` and `LICENSE.txt` of github.com/iryoku/smaa (MIT-style permission text, Copyright (C) 2013 Jimenez, Echevarria, Masia, Navarro, Gutierrez; binary distributions need not carry the notice). The generator is ours, written from that method; the copyright line is kept in the tool's header and in the generated file. Only the orthogonal patterns are computed (the diagonal part of the area table is zero, matching a shader without diagonal search). Areas are exact fractions; the one square root is IEEE-exact.

Tests are written and compile; they are run once after Day 620 (the user). Run 2026-12-22: see Day 620. **Code review (high, commit 532d667a):** 5 findings, fixed with Day 613. (1) the reset tests of Days 610 and 611 never gave the registry a device and would have aborted: they go through the observer calls. (2) `smaa_mint` without `--out` now reports the usage error. (3) its build file restated a default: removed. (4) the `ARCHITECTURE.md` paragraph moved under its own heading. (5) a duplicate include removed.
