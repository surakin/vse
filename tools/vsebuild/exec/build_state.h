#pragma once
// What the last builds of a tree ran: one record per command (its hash, the files it read with their sizes and times,
// how long it took), kept in `.vsebuild/state` with a journal beside it (`state.journal`) that each finished command
// appends its record to, so a build that is killed keeps what finished. The format is the tool's own: a header line,
// then each record's lines with a checksum line that ends it; a record is trusted only whole, and anything damaged
// discards the state, so the build reruns everything.
#include "common.h"

#include "containers/hash_map.h"
#include "io/file.h"
#include "sync/mutex.h"

namespace vsebuild
{

/// A file as a record saw it.
struct StampedFile
{
    Text path = MakeText("");
    vse::u64 size = 0;
    vse::i64 modified_ns = 0;
    bool header = false;  ///< Reported by the compiler (not a listed input).
};

/// What one command's last successful run saw.
struct NodeRecord
{
    Text key = MakeText("");  ///< The node's first output.
    vse::u64 hash_low = 0;    ///< The command's 128-bit hash.
    vse::u64 hash_high = 0;
    vse::u64 duration_ms = 0;  ///< How long the command ran.
    List<StampedFile> files;   ///< Its inputs and the headers it read.
};

/// The state of one build tree.
///
/// - Thread-safety: `Find` and `Append` from any thread between `Open` and `Compact`: `Find` reads only the records
///   `Open` loaded, which nothing changes until `Compact`; `Append` locks.
class BuildState
{
public:
    BuildState() = default;
    ~BuildState();
    BuildState(const BuildState&) = delete;
    BuildState& operator=(const BuildState&) = delete;

    /// Reads `<dir>/state` and then `<dir>/state.journal` (a later record replaces an earlier one of the same key) and
    /// opens the journal for appending. State written by another tool version is dropped (`note` says so); damage
    /// (a wrong header, a record cut short, a checksum that does not match) drops all of it, and `note` says what,
    /// except a journal whose last record was cut short (a build killed while writing it): that record alone is
    /// dropped. A dropped state is replaced on disk at once, so a build stopped before `Compact` keeps its journal.
    ///
    /// - Returns: false with `error` when the directory or the journal cannot be made.
    bool Open(vse::StringView dir, vse::StringView tool_version, Text* note, Text* error);

    /// The record a node's first output had when the state was opened (records added since are not seen), or null.
    const NodeRecord* Find(vse::StringView key) const;

    /// Adds a record and appends it to the journal (one write, then a flush).
    ///
    /// - Returns: false when the journal write failed (the record is kept in memory).
    bool Append(NodeRecord record);

    /// Folds the records added since `Open` into the loaded ones, writes them all to `state` (through a temporary file,
    /// replaced atomically) and removes the journal.
    ///
    /// - Returns: false with `error` when it could not.
    bool Compact(Text* error);

    /// Drops the records whose key is not in `keep` (outputs the tree can no longer produce); the next `Compact` writes
    /// what is left. Call between `Open` and `Compact`, with nothing appending.
    void Retain(const vse::HashMap<Text, bool, vse::HeapAllocator>& keep);

    /// The number of records loaded (and, after `Compact`, folded in).
    vse::usize Size() const { return records_.Size(); }

private:
    Text dir_ = MakeText("");
    Text tool_version_ = MakeText("");
    List<NodeRecord> records_;
    vse::HashMap<Text, vse::usize, vse::HeapAllocator> index_{vse::HeapAllocator::Default()};
    vse::Mutex mutex_;        // guards added_ and journal_
    List<NodeRecord> added_;  // records appended since Open, folded in by Compact
    bool dirty_ = false;      // what is on disk in `state` differs from the records: Compact writes it only then
    vse::io::FilePtr journal_;
};

/// Writes one record in the state format (its lines and the checksum line).
void WriteNodeRecord(const NodeRecord& record, Text* out);

/// Reads records from state text: `text` without its header line.
///
/// - Returns: false with `error` (the line and what is wrong) for anything damaged; `out` then holds the records
/// before.
///
/// - Returns: false with `error` at the first damaged record (the whole records before it are in `out`); `cut_short`
///   (when given) says whether the damage was only that the text ended inside the last record.
bool ReadNodeRecords(vse::StringView text, List<NodeRecord>* out, Text* error, bool* cut_short = nullptr);

}  // namespace vsebuild
