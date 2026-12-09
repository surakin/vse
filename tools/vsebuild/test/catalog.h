#pragma once
// The tests of a tree: every case of every Catch2 test executable the scan knows, in every flavor asked, with its name,
// labels and properties as ctest shows them today.
//
// A case is found by running the built executable with `--list-tests --reporter xml` (the way `catch_discover_tests`
// does, with the excluded tags as the test spec); the listing is kept in `<build>/.vsebuild/discovery/` and read again
// while the executable's size and modification time are the same, so an edit of `tests/phases.txt` or of a marker line
// relabels the tests without a relink or another run of the program.
#include "configurations.h"
#include "scan/target.h"
#include "test/phase_map.h"

namespace vsebuild
{

/// One case of a Catch2 listing.
struct ListedCase
{
    Text name = MakeText("");
    List<Text> tags;  ///< Without the brackets.
    Text file = MakeText("");
    vse::u32 line = 0;
};

/// Reads the XML of `--list-tests --reporter xml`.
///
/// - Returns: false with `error` when the text is not a listing.
bool ParseCatchList(vse::StringView xml, List<ListedCase>* out, Text* error);

/// Returns a case name as a Catch2 test spec that selects that case only (the escapes of `catch_discover_tests`).
Text CatchSpecEscape(vse::StringView name);

/// One test: what is run, with what, and how its result is read.
struct TestItem
{
    Text name = MakeText("");    ///< As ctest shows it: the case's name, the target's suffix, the flavor's.
    Text target = MakeText("");  ///< The executable's target, flavor suffix included.
    Flavor flavor = Flavor::Plain;
    Text program = MakeText("");  ///< Absolute.
    List<Text> arguments;
    Text working_directory = MakeText("");  ///< The directory of the executable in the build tree.
    List<Text> labels;                ///< Sorted, without duplicates: `phase<N>`, the flavor or directory, markers.
    List<Text> environment;           ///< `NAME=value`.
    vse::u32 timeout_seconds = 1500;  ///< Killed after this long (ctest's default); 0: never.
    Text lock = MakeText("");         ///< Never two running tests with the same lock.
    bool will_fail = false;           ///< Passes when it fails.
    bool serial = false;              ///< Runs when nothing else runs.
    vse::i32 skip_return_code = 4;    ///< This exit code is a skip; negative: none.
    Text pass_regex = MakeText("");   ///< Not empty: passes when the output matches, whatever the exit code.
    Text fail_regex = MakeText("");   ///< Not empty: fails when the output matches, whatever the exit code.
    Text skip_regex = MakeText("");   ///< Not empty: a skip when the output matches.
    Text stub = MakeText("");         ///< Not empty: never run, reported as skipped with this reason.
    bool soak_form = false;           ///< Also registered as `"<name> [soak]"`; read by the catalog, not by the runner.
    bool soak_every_flavor = false;   ///< `soak_form_all`: the soak form in the sanitized flavors too.
    List<Text> soak_labels;           ///< `soak_label=<label>`: further labels of the soak form only.
    Text file = MakeText("");         ///< The case's source, relative to the root.
    vse::u32 line = 0;
    vse::u32 phase = 0;
};

/// What the catalog is made from.
struct CatalogRequest
{
    const TargetSet* set = nullptr;
    Text root = MakeText("");       ///< Absolute.
    Text build_dir = MakeText("");  ///< Absolute.
    List<Flavor> flavors;           ///< The flavors to list.
    const PhaseMap* phases = nullptr;
    List<Text> targets;  ///< Test targets to list (without a flavor suffix); empty: every one.
    /// The tree's build type (`debug`, `release`, ...): a program test whose `build_types` item names others is not
    /// listed.
    Text build_type = MakeText("");
    /// The tree's C compiler (the file itself, not a name a launcher on `PATH` may answer): `${cc}` in a test's
    /// arguments.
    bool shared = false;  ///< The tree is a shared-library tree (`stub_unbuilt` stubs only in a static one).
    Text c_compiler = MakeText("");
    Text cxx_compiler = MakeText("");
};

/// The tests found and what was said about the rest.
struct Catalog
{
    List<TestItem> tests;  ///< Sorted by executable, then by name.
    List<Text> notes;      ///< An executable that is not built, one line each.
};

/// Lists the tests.
///
/// - Returns: false with `error` when a listing cannot be read, a case has no phase, or a marker item cannot be
/// applied.
bool BuildCatalog(const CatalogRequest& request, Catalog* out, Text* error);

/// Applies the items of a marker line (`timeout=600`, `env=A=b`, `lock=display`, `will_fail`, `crash`, ...) to a test.
///
/// - Returns: false with `error` when an item's value cannot be read. Items that belong to the output rules and the
/// soak
///   forms are not applied here.
bool ApplyMarkerItems(const List<Text>& items, TestItem* test, Text* error);

/// Text for a number.
Text DecimalText(vse::u64 value);

}  // namespace vsebuild
