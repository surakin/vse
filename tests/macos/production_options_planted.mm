// Compiled by macos_checks (--mode production_planted) with the options of a production .mm (the compile line of
// production_options_probe.mm): with -fno-exceptions this `try` does not compile, which macos_production_options_planted expects. If it compiled, the engine's
// Objective-C++ would be built with exceptions on, against CLAUDE.md's "exceptions and RTTI remain disabled" (Phase 21 Day 284 review).
namespace vse::macos_production_options_planted {
int Planted() {
    try {
        throw 1;
    } catch (...) {
        return 1;
    }
    return 0;
}
} // namespace vse::macos_production_options_planted
