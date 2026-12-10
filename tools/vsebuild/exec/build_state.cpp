#include "exec/build_state.h"

#include "exec/files.h"
#include "text_fields.h"

#include "containers/hash.h"
#include "io/path.h"
#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

const StringView kStateHeader = "vsebuild-state";
const StringView kStateFormat = "2";

vse::u64 Checksum(StringView text)
{
    return vse::Fnv1a64Builder().AddText(text).Value();
}

void AppendDecimal(Text* out, vse::u64 value)
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.AppendUInt(value);
    out->Append(b.View());
}

void AppendSigned(Text* out, vse::i64 value)
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.AppendInt(value);
    out->Append(b.View());
}

void HeaderLine(StringView tool_version, Text* out)
{
    out->Append(kStateHeader);
    AppendTabField(out, kStateFormat);
    AppendTabField(out, tool_version);
    out->Append('\n');
}

// Splits text into its first line (without the line break) and the rest; false when there is no complete line.
bool FirstLine(StringView text, StringView* line, StringView* rest)
{
    const usize end = text.IndexOf('\n');
    if (end == text.Length())
    {
        return false;
    }
    *line = text.Substring(0, end);
    *rest = text.Substring(end + 1);
    return true;
}

bool FileUrl(StringView dir, StringView name, Text* out)
{
    *out = MakeText(dir);
    if (out->Length() > 0 && !out->View().EndsWith("/"))
    {
        out->Append('/');
    }
    out->Append(name);
    return true;
}

}  // namespace

vse::usize PathTable::Find(StringView path) const
{
    const usize* at = index_.Find(MakeText(path));
    return at == nullptr ? names_.Size() : *at;
}

vse::usize PathTable::Add(StringView path)
{
    const usize number = names_.Size();
    names_.Push(MakeText(path));
    index_.Insert(MakeText(path), number);
    return number;
}

void PathTable::Clear()
{
    names_.Clear();
    index_.Clear();
}

void WriteNodeRecord(const NodeRecord& record, PathTable* paths, Text* out)
{
    // The numbers of the files' paths; a path the table lacks is added, and written after the record's first line.
    List<usize> numbers;
    List<usize> fresh;
    for (const StampedFile& f : record.files)
    {
        usize number = paths->Find(f.path);
        if (number == paths->Size())
        {
            number = paths->Add(f.path);
            fresh.Push(number);
        }
        numbers.Push(number);
    }
    Text body = MakeText("r");
    AppendTabField(&body, record.key);
    Text hash = MakeText("");
    AppendHex64(&hash, record.hash_high);
    AppendHex64(&hash, record.hash_low);
    AppendTabField(&body, hash);
    Text number = MakeText("");
    AppendDecimal(&number, record.duration_ms);
    AppendTabField(&body, number);
    number.Clear();
    AppendDecimal(&number, record.files.Size());
    AppendTabField(&body, number);
    number.Clear();
    AppendDecimal(&number, fresh.Size());
    AppendTabField(&body, number);
    body.Append('\n');
    for (const usize n : fresh)
    {
        body.Append('p');
        AppendTabField(&body, paths->At(n));
        body.Append('\n');
    }
    for (usize i = 0; i < record.files.Size(); ++i)
    {
        const StampedFile& f = record.files[i];
        body.Append(f.header ? "h" : "i");  // the kind is the line's first field: no tab-separated field for it
        number.Clear();
        AppendDecimal(&number, numbers[i]);
        body.Append('\t');
        body.Append(number);
        body.Append('\t');
        number.Clear();
        AppendDecimal(&number, f.size);
        body.Append(number);
        body.Append('\t');
        number.Clear();
        AppendSigned(&number, f.modified_ns);
        body.Append(number);
        body.Append('\n');
    }
    out->Append(body);
    out->Append('e');
    Text sum = MakeText("");
    AppendHex64(&sum, Checksum(body));
    AppendTabField(out, sum);
    out->Append('\n');
}

namespace
{

// Splits a line of unescaped fields (kinds, numbers) at its tabs into `out` without copying; false past `capacity`.
bool TabViews(StringView line, StringView* out, usize capacity, usize* count)
{
    *count = 0;
    usize start = 0;
    for (usize i = 0; i <= line.Length(); ++i)
    {
        if (i != line.Length() && line[i] != '\t')
        {
            continue;
        }
        if (*count == capacity)
        {
            return false;
        }
        out[(*count)++] = line.Substring(start, i - start);
        start = i + 1;
    }
    return true;
}

}  // namespace

bool ReadNodeRecords(StringView text, List<NodeRecord>* out, PathTable* paths, Text* error, bool* cut_short)
{
    if (cut_short != nullptr)
    {
        *cut_short = false;
    }
    List<Text> fields;
    vse::u32 line_number = 1;  // the header was line 1
    StringView rest = text;
    auto damaged = [&](StringView what) -> bool
    {
        vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
        b.Append("line ").AppendUInt(line_number).Append(": ").Append(what);
        *error = MakeText(b.View());
        return false;
    };
    auto cut = [&]() -> bool
    {
        ++line_number;
        if (cut_short != nullptr)
        {
            *cut_short = true;
        }
        return damaged("a record cut short");
    };
    while (rest.Length() > 0)
    {
        const StringView record_start = rest;
        StringView line;
        if (!FirstLine(rest, &line, &rest))
        {
            return cut();
        }
        ++line_number;
        SplitTabFields(line, &fields);
        NodeRecord record;
        vse::u64 count = 0;
        vse::u64 fresh = 0;
        if (fields.Size() != 6 || !(fields[0] == StringView("r")) || fields[2].Length() != 32 ||
            !ParseHex64Field(fields[2].View().Substring(0, 16), &record.hash_high) ||
            !ParseHex64Field(fields[2].View().Substring(16), &record.hash_low) ||
            !ParseDecimalField(fields[3], &record.duration_ms) || !ParseDecimalField(fields[4], &count) ||
            !ParseDecimalField(fields[5], &fresh) || fresh > count)
        {
            return damaged("not the start of a record");
        }
        record.key = vse::Move(fields[1]);
        for (vse::u64 i = 0; i < fresh; ++i)
        {
            if (!FirstLine(rest, &line, &rest))
            {
                return cut();
            }
            ++line_number;
            SplitTabFields(line, &fields);
            if (fields.Size() != 2 || !(fields[0] == StringView("p")))
            {
                return damaged("not a path of a record");
            }
            paths->Add(fields[1].View());
        }
        record.files.Reserve(static_cast<usize>(count));
        for (vse::u64 i = 0; i < count; ++i)
        {
            if (!FirstLine(rest, &line, &rest))
            {
                return cut();
            }
            ++line_number;
            StringView part[4];
            usize parts = 0;
            StampedFile f;
            vse::u64 number = 0;
            if (!TabViews(line, part, 4, &parts) || parts != 4 ||
                !(part[0] == StringView("i") || part[0] == StringView("h")) || !ParseDecimalField(part[1], &number) ||
                number >= paths->Size() || !ParseDecimalField(part[2], &f.size) ||
                !ParseSignedField(part[3], &f.modified_ns))
            {
                return damaged("not a file of a record");
            }
            f.header = part[0] == StringView("h");
            f.path = MakeText(paths->At(static_cast<usize>(number)).View());
            record.files.Push(vse::Move(f));
        }
        const usize body_length = record_start.Length() - rest.Length();
        if (!FirstLine(rest, &line, &rest))
        {
            return cut();
        }
        ++line_number;
        SplitTabFields(line, &fields);
        vse::u64 sum = 0;
        if (fields.Size() != 2 || !(fields[0] == StringView("e")) || !ParseHex64Field(fields[1], &sum))
        {
            return damaged("a record without its end");
        }
        if (sum != Checksum(record_start.Substring(0, body_length)))
        {
            return damaged("a record whose checksum does not match");
        }
        out->Push(vse::Move(record));
    }
    return true;
}

BuildState::~BuildState()
{
    if (journal_)
    {
        journal_->Close();
    }
}

bool BuildState::Open(StringView dir, StringView tool_version, Text* note, Text* error)
{
    dir_ = MakeText(dir);
    tool_version_ = MakeText(tool_version);
    note->Clear();
    records_.Clear();
    index_.Clear();
    added_.Clear();
    journal_paths_.Clear();
    if (!MakeDirectories(dir))
    {
        *error = MakeText("cannot make ");
        error->Append(dir);
        return false;
    }
    Text state_path = MakeText("");
    Text journal_path = MakeText("");
    FileUrl(dir, "state", &state_path);
    FileUrl(dir, "state.journal", &journal_path);

    // The state, then the journal of a build that did not finish (its records are newer).
    List<NodeRecord> loaded;
    dirty_ = false;
    bool journal_whole = false;  // the journal parsed to its end and can be appended to as it is
    usize journal_records = 0;
    Text expected_header = MakeText("");
    HeaderLine(tool_version, &expected_header);
    bool drop = false;
    for (const Text* path : {&state_path, &journal_path})
    {
        Text text = MakeText("");
        if (drop || !ReadWholeFile(*path, &text) || text.Length() == 0)
        {
            continue;
        }
        StringView header;
        StringView rest;
        List<Text> fields;
        if (!FirstLine(text, &header, &rest))
        {
            *note = MakeText("the build state was damaged (");
            note->Append(*path);
            note->Append(": no header); every command runs again");
            drop = true;
            continue;
        }
        SplitTabFields(header, &fields);
        if (fields.Size() != 3 || !(fields[0] == kStateHeader) || !(fields[1] == kStateFormat))
        {
            *note = MakeText("the build state was damaged (");
            note->Append(*path);
            note->Append(": not a state file); every command runs again");
            drop = true;
            continue;
        }
        if (!(fields[2] == tool_version))
        {
            *note = MakeText("the build state is from another version of the tool; every command runs again");
            drop = true;
            continue;
        }
        Text why = MakeText("");
        bool cut_short = false;
        const usize before = loaded.Size();
        PathTable state_table;  // each file has its own; the journal's is kept to append to it
        PathTable* table = path == &journal_path ? &journal_paths_ : &state_table;
        const bool read = ReadNodeRecords(rest, &loaded, table, &why, &cut_short);
        if (path == &journal_path)
        {
            journal_whole = read;
            journal_records = loaded.Size() - before;
        }
        if (!read && !(cut_short && path == &journal_path))
        {
            *note = MakeText("the build state was damaged (");
            note->Append(*path);
            note->Append(", ");
            note->Append(why);
            note->Append("); every command runs again");
            drop = true;
        }
    }
    if (drop)
    {
        journal_whole = false;
        loaded.Clear();
        // Replaced now, not at Compact: a build stopped before it would find the dropped state again next time and
        // drop the journal of what it finished with it.
        Text empty = MakeText("");
        HeaderLine(tool_version, &empty);
        if (!WriteFileReplacing(state_path, empty))
        {
            *error = MakeText("cannot write the build state ");
            error->Append(state_path);
            return false;
        }
    }
    for (NodeRecord& r : loaded)
    {
        usize* at = index_.Find(r.key);
        if (at != nullptr)
        {
            records_[*at] = vse::Move(r);
        }
        else
        {
            index_.Insert(MakeText(r.key), records_.Size());
            records_.Push(vse::Move(r));
        }
    }

    // The journal of a build that did not finish and read to its end is appended to as it is. Otherwise it starts again
    // from the records loaded, written whole (a cut-short last record must not stay in front of new ones), then
    // appended to; without a journal that is its header alone, because `state` holds the records.
    const bool fresh = !journal_whole && !PathExists(journal_path);
    if (journal_records > 0 || !journal_whole)
    {
        dirty_ = !fresh;  // records only the journal holds, or a journal that was damaged: `state` is written at
                          // Compact
    }
    if (!journal_whole)
    {
        Text journal_text = MakeText("");
        HeaderLine(tool_version, &journal_text);
        journal_paths_.Clear();
        if (!fresh)
        {
            for (const NodeRecord& r : records_)
            {
                WriteNodeRecord(r, &journal_paths_, &journal_text);
            }
        }
        // Not synced: a journal a crash damages is read as damaged and the commands run again, a sync waits for the
        // disk.
        if (!WriteGeneratedFile(journal_path, journal_text))
        {
            *error = MakeText("cannot write the build state's journal ");
            error->Append(journal_path);
            return false;
        }
    }
    vse::io::Path journal_native;
    if (!vse::io::Path::Parse(journal_path, vse::io::NativePathStyle(), &journal_native) ||
        !vse::io::File::Open(journal_native, vse::io::OpenMode::Append, 0, &journal_).Ok())
    {
        *error = MakeText("cannot write the build state's journal ");
        error->Append(journal_path);
        return false;
    }
    return true;
}

const NodeRecord* BuildState::Find(StringView key) const
{
    const Text k = MakeText(key);
    const usize* at = index_.Find(k);
    return at == nullptr ? nullptr : &records_[*at];
}

bool BuildState::Append(NodeRecord record)
{
    Text text = MakeText("");
    vse::LockGuard<vse::Mutex> lock(mutex_);
    WriteNodeRecord(record, &journal_paths_, &text);
    added_.Push(vse::Move(record));
    // One write, then a flush: a build killed after it keeps the record whole, one killed during it loses only it.
    if (journal_ && journal_->Write(text.CStr(), text.Length()).Ok() && journal_->Flush().Ok())
    {
        return true;
    }
    // The paths the record added to the table were not written: later records would name numbers the file never
    // defines. No more records go to the journal (they stay in memory, and Compact writes them all).
    if (journal_)
    {
        journal_->Close();
        journal_.Reset();
    }
    return false;
}

void BuildState::Retain(const vse::HashMap<Text, bool, vse::HeapAllocator>& keep)
{
    vse::LockGuard<vse::Mutex> lock(mutex_);
    List<NodeRecord> kept;
    for (NodeRecord& r : records_)
    {
        if (keep.Find(r.key) != nullptr)
        {
            kept.Push(vse::Move(r));
        }
    }
    List<NodeRecord> kept_added;
    for (NodeRecord& r : added_)
    {
        if (keep.Find(r.key) != nullptr)
        {
            kept_added.Push(vse::Move(r));
        }
    }
    dirty_ = dirty_ || kept.Size() != records_.Size() || kept_added.Size() != added_.Size();
    records_ = vse::Move(kept);
    added_ = vse::Move(kept_added);
    index_.Clear();
    for (usize i = 0; i < records_.Size(); ++i)
    {
        index_.Insert(MakeText(records_[i].key), i);
    }
}

bool BuildState::Compact(Text* error)
{
    vse::LockGuard<vse::Mutex> lock(mutex_);
    Text state_path = MakeText("");
    Text journal_path = MakeText("");
    FileUrl(dir_, "state", &state_path);
    FileUrl(dir_, "state.journal", &journal_path);
    if (!dirty_ && added_.Size() == 0 && PathExists(state_path))
    {
        // Nothing ran and nothing was dropped: `state` is what the records are; do not write its megabytes again.
        if (journal_)
        {
            journal_->Close();
            journal_.Reset();
        }
        RemoveFile(journal_path);
        return true;
    }
    for (NodeRecord& r : added_)
    {
        usize* at = index_.Find(r.key);
        if (at != nullptr)
        {
            records_[*at] = vse::Move(r);
        }
        else
        {
            index_.Insert(MakeText(r.key), records_.Size());
            records_.Push(vse::Move(r));
        }
    }
    added_.Clear();
    Text text = MakeText("");
    HeaderLine(tool_version_, &text);
    PathTable paths;
    for (const NodeRecord& r : records_)
    {
        WriteNodeRecord(r, &paths, &text);
    }
    if (!WriteFileReplacing(state_path, text))
    {
        *error = MakeText("cannot write the build state ");
        error->Append(state_path);
        return false;
    }
    if (journal_)
    {
        journal_->Close();
        journal_.Reset();
    }
    RemoveFile(journal_path);
    return true;
}

}  // namespace vsebuild
