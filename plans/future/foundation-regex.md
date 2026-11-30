# Future project: a regular-expression module in the foundation

Not scheduled and not a numbered phase (whole-number phases only; when the user schedules it, it takes the next number, or a day of the phase
that needs it, and `PLAN.md` gets the entry). Nothing here is started, and no code is written until the plan is expanded into day files
(`CLAUDE.md`, planning policy). Written on 2026-11-29 (Phase 29 Day 508) at the user's request ("Write down the regex future foundation
module"), when porting `module_deps_check` from CMake to C++ met the map's two regex directives.

## Why

The engine has no regular expressions: `std::regex` is off limits (the standard library is used only inside wrapper modules, and `std::regex`
reports a bad pattern by throwing, with exceptions disabled), and the only pattern matcher is `io::MatchesWildcard` (`*`, `?`, `\`). The CMake
build used CMake's regexes everywhere: the 22 gates under `tools/*/check.cmake` and about 60 test scripts match code with them. Phase 29 moves
all of those to C++ (Days 527-530), and some of them may be clearer with a regex than with hand-written token tests.

For now the build tool does without one: the module map's `system-include` and `platform-header` lines became wildcard patterns (Day 508), and
each gate's port decides whether direct C++ (prefix, token and character-class tests) is enough. If a port needs real regexes, this module is
scheduled first, as the house rule asks ("if a facility has no wrapper yet, add the wrapper to the module of its category first").

## Goal

A small, safe regular-expression engine of the engine's own, in the foundation (`engine/foundation/string/regex.h`, beside the UTF-8 and
grapheme code), usable by tools, gates, tests and, if ever wanted, run-time code on untrusted input.

## Shape (to be settled when scheduled)

- **Syntax:** POSIX extended (ERE) as CMake uses it: literals, `.`, bracket classes with ranges and negation, `^`, `$`, groups, `|`, `*`, `+`,
  `?`, `{m,n}`, backslash escapes; byte-oriented first, UTF-8 classes later if needed. No backreferences.
- **Linear time:** compiled to an automaton and run without backtracking (Thompson NFA simulation, optionally a lazily built DFA), so a hostile
  pattern or input cannot take exponential time. Limits on pattern size and automaton states, reported as errors.
- **API:** `Regex::Compile(StringView pattern, Regex* out, RegexError* error)` (errors by value with a position, never an abort);
  `Search(StringView text, Match* match)`, `MatchWhole(StringView)`; capture group spans; no allocation while matching.
- **Tests:** a table of patterns against an oracle test (the allow list's oracle exception, comparing with `std::regex` in the test only), the
  hostile cases (nested quantifiers on long inputs) under a time bound, fuzzing of the compiler.
- **Docs:** `///` comments, the foundation-strings guide, a `docgen lint` at zero.

## Open questions

- Is it needed at all? Decide on Phase 29 Day 527, after porting the first gates without it.
- Full ERE or the subset the gates use?
- Run-time use (settings validation, scripts) or tools and tests only?
