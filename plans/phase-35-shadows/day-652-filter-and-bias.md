# Phase 35 / Day 652 — Soft Edges and Bias

**Phase:** [Phase 35 — Shadows](../phase-35-shadows.md)
**Depends on:** Day 651.

Make the edge good and keep it still.

## Tasks

- [ ] The three filters behind one function, `ShadowFilter(...)`: one bilinear comparison, a 3x3 tent, a 5x5 tent. Taps are clamped to the tile.
- [ ] The receiver moved along its normal by a texel-sized amount; the slope bias per preset; surfaces that face away skip the test.
- [ ] Test, no acne: a lit plane tilted from 0 to 85 degrees has no shadowed pixel, per preset and cascade.
- [ ] Test, no gap: at the foot of a wall the lit strip is at most a stated width, per preset. Both tests hold with the same constants.
- [ ] Test, stillness: the camera moves by fractions of a texel and turns, the origin moves; the pixels of a static shadow's edge stay within a bound (`off` for anti-aliasing).
- [ ] A debug view: cascades tinted, and the map shown in a corner, behind the G-buffer debug setting.
- [ ] Look at `renderer_demo` and `render_features_demo` in a window; write down what was tuned and why.

**Done:** Acne, gap and stillness bounds all pass together at every preset.
