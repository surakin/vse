# Vendored KWSys regular expression

Upstream: https://gitlab.kitware.com/utils/kwsys (the copy in CMake's `Source/kwsys`, https://github.com/Kitware/CMake).
Pinned: CMake **v3.30.0** (`Source/kwsys/RegularExpression.cxx`, `RegularExpression.hxx.in`, `Copyright.txt`), fetched 2026-12-02.
License: `LICENSE` (BSD 3-clause, KWSys's `Copyright.txt`), unmodified.

Why: `vsebuild test` must read `-L`/`-LE` and the output rules (`pass_regex`, `fail_regex`, `skip_regex`) exactly as ctest does, and ctest
uses this class (a Henry Spencer-style matcher: `^ $ . [] [^] * + ? | ()`, `\`). The engine has no regular-expression facility, `std::regex`
is not allowed, and a hand-written matcher is a copy of this one (the user, 2026-12-02: do not reinvent it). Used only by
`tools/vsebuild/test/regex.cpp`; no engine or game target links it.

Upstream sha256: `RegularExpression.cxx` (before the changes below) `e9384373fb803ba4907ce74561dff8acba17783ac8a961753560a5ce688e6656`,
`RegularExpression.hxx.in` `db368ccc29f5f76fbdddc592e24d23a763ec6a679afdcbd719c1d6fc9b6acdff`,
`Copyright.txt` `7aa92ae0b86f73f81947d177639556fe7f8ea42a74762ecdf563e3daf7106a40`.

Changes to upstream (all in this directory, none to the matching code):

- `RegularExpression.hxx` is `RegularExpression.hxx.in` with `@KWSYS_NAMESPACE@` replaced by `kwsys_regex`, the `Configure.h`/`Configure.hxx`
  includes and the export macro removed, and `RegularExpressionError()` declared.
- `RegularExpression.cpp` (upstream `RegularExpression.cxx`, renamed for the scan's source extensions): the `kwsysPrivate.h` include replaced by `RegularExpression.hxx`, the namespace renamed, the dependency-scanning
  work-around dropped, and the 16 `printf("RegularExpression::compile(): ...")` calls of `compile()` replaced by an assignment to a
  per-thread message that `RegularExpressionError()` returns, so a bad pattern is an error value and prints nothing. The four `printf`s
  of `find()` (internal "corrupted pointers" errors that cannot happen on a compiled program) are kept.

Limits: matching backtracks, so a pattern written to blow up can take long on a long text; patterns come from developers (a marker line, `-L`),
not from tests' output. The program is limited to 65535 bytes (`compile` reports "Expression too big").
