# Phase 35 / Day 663 — Contact Hardening (optional)

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 662.

Softer with distance, on `high` only. **Optional:** the user decides on the day whether it is built; if not, this file records it and the phase goes on.

## Tasks

- [ ] The two-step filter in `ShadowFilter`: search for what blocks the light, estimate the width, filter with that width; rotated taps that change per pixel, and per frame only under temporal anti-aliasing.
- [ ] A size for the light: `Light::source_radius`, with a default; stored with a new version of `light_source` only if the day is built.
- [ ] Test: the edge gets wider with the distance between caster and floor, within a bound of the exact width; acne and gap bounds of Day 652 still hold.
- [ ] Cost on `high` against the 5x5 tent, and pictures side by side for the user.
- [ ] If it is not worth its cost it is left out, with the numbers.

**Done:** It is built, measured and accepted, or its omission is recorded with the reason.
