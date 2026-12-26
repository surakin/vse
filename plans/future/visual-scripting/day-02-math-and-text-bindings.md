# Visual scripting project / Day 2 — Engine: Math and Text Bindings

**Phase:** [Visual Scripting](../visual-scripting.md)
**Depends on:** Day 1.
**Checkpoint:** Language and checker.

Spike 1: only `+ - * /` may be emitted as operators. Everything else a graph computes has to be a binding both targets call, and most of them do not exist.

## Tasks

- [ ] `num.*` gains what a graph needs and Lua's operators and `math` gave until now: `mod` (defined as `x - floor(x / y) * y`, Lua's `%`), `pow`, `floor`, `ceil`, `round`, `abs`, `min`, `max`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan2`, `exp`, `log`; all `pure`, all on `f64` through `lang/scalar.h`.
- [ ] Decide and record what the existing `f32` bindings (`num.clamp`, `num.lerp`, the vector functions) mean for a graph float: either `f64` forms are added, or the narrowing at the pin is part of the language. The agreement spike only read this, it did not measure it.
- [ ] Text bindings, `pure`: a number as text (the `%.14g` form `tostring` gives, checked equal in the spike), an integer as text, concatenation, length, comparison, a sub-range. Names in a namespace that is not one of Lua's libraries.
- [ ] Integer rules written down and tested at the binding level: whole numbers within ±2^53, what division, modulo and a result outside the range do.
- [ ] Tests for every new binding, with the cases that differ between `fmod` and `mod`; `docs/reference/script-api.md` regenerated; the guide's "Math, random, log and time" updated.

**Done:** Every operation the language's operator and math nodes need exists as a documented binding, and `scripts/test-phase.sh --all -L docs` passes.

## Post-implementation code review

(To be filled in when the day is done.)
