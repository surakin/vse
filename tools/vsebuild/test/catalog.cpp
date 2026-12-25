#include "test/catalog.h"
#include "test/regex.h"
#include "algorithm.h"
#include "exec/files.h"
#include "test/process_run.h"
#include "toolchain/host.h"
#include "text_fields.h"

namespace vsebuild
{

namespace
{

Text DecodeEntities(vse::StringView s)
{
    Text out = MakeText("");
    for (vse::usize i = 0; i < s.Length(); ++i)
    {
        if (s[i] != '&')
        {
            out.Append(s[i]);
            continue;
        }
        const vse::usize semi = s.Substring(i).IndexOf(';');
        if (semi == s.Length() - i)
        {
            out.Append(s[i]);
            continue;
        }
        const vse::StringView entity = s.Substring(i + 1, semi - 1);
        if (entity == vse::StringView("amp"))
        {
            out.Append('&');
        }
        else if (entity == vse::StringView("lt"))
        {
            out.Append('<');
        }
        else if (entity == vse::StringView("gt"))
        {
            out.Append('>');
        }
        else if (entity == vse::StringView("quot"))
        {
            out.Append('"');
        }
        else if (entity == vse::StringView("apos"))
        {
            out.Append('\'');
        }
        else if (entity.Length() > 1 && entity[0] == '#')
        {
            vse::u64 code = 0;
            const bool hex = entity[1] == 'x';
            for (vse::usize k = hex ? 2 : 1; k < entity.Length(); ++k)
            {
                const char c = entity[k];
                const vse::u64 digit = c >= '0' && c <= '9'   ? static_cast<vse::u64>(c - '0')
                                       : c >= 'a' && c <= 'f' ? static_cast<vse::u64>(c - 'a' + 10)
                                       : c >= 'A' && c <= 'F' ? static_cast<vse::u64>(c - 'A' + 10)
                                                              : 0;
                code = code * (hex ? 16 : 10) + digit;
            }
            if (code < 0x80)
            {
                out.Append(static_cast<char>(code));
            }
            else if (code < 0x800)
            {
                out.Append(static_cast<char>(0xC0 | (code >> 6)));
                out.Append(static_cast<char>(0x80 | (code & 0x3F)));
            }
            else if (code < 0x10000)
            {
                out.Append(static_cast<char>(0xE0 | (code >> 12)));
                out.Append(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.Append(static_cast<char>(0x80 | (code & 0x3F)));
            }
            else
            {
                out.Append(static_cast<char>(0xF0 | ((code >> 18) & 0x07)));
                out.Append(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
                out.Append(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                out.Append(static_cast<char>(0x80 | (code & 0x3F)));
            }
        }
        else
        {
            out.Append(s.Substring(i, semi + 1));
        }
        i += semi;
    }
    return out;
}

// The text between `<tag>` and `</tag>` in `block`, or false when the element is missing (`<tag/>` is empty text).
bool Element(vse::StringView block, vse::StringView tag, Text* value)
{
    const Text open = Concat({"<", tag, ">"});
    const Text close = Concat({"</", tag, ">"});
    const vse::usize a = block.Find(open.View());
    if (a == block.Length())
    {
        const Text empty = Concat({"<", tag, "/>"});
        if (block.Find(empty.View()) != block.Length())
        {
            *value = MakeText("");
            return true;
        }
        return false;
    }
    const vse::usize from = a + open.Length();
    const vse::usize b = block.Substring(from).Find(close.View());
    if (b == block.Length() - from)
    {
        return false;
    }
    *value = DecodeEntities(block.Substring(from, b));
    return true;
}

bool ParseUnsigned(vse::StringView s, vse::u32* out)
{
    vse::u64 value = 0;
    if (!ParseDecimalField(s, &value) || value > 0xFFFFFFFFULL)
    {
        return false;
    }
    *out = static_cast<vse::u32>(value);
    return true;
}

vse::StringView Basename(vse::StringView path)
{
    const vse::usize slash = path.LastIndexOf('/');
    return slash == path.Length() ? path : path.Substring(slash + 1);
}

vse::StringView DirectoryName(vse::StringView path)
{
    const vse::usize slash = path.LastIndexOf('/');
    return slash == path.Length() ? vse::StringView("") : path.Substring(0, slash);
}

void AddLabel(List<Text>* labels, vse::StringView label)
{
    for (const Text& l : *labels)
    {
        if (l.View() == label)
        {
            return;
        }
    }
    labels->Push(MakeText(label));
}

// The flavor's file of an executable, from the list the build wrote: `<flavor>|<name>|<file>` lines.
bool FindProgram(const Text& listing, vse::StringView flavor, vse::StringView name, Text* file)
{
    vse::usize start = 0;
    while (start < listing.Length())
    {
        vse::usize end = start;
        while (end < listing.Length() && listing.View()[end] != '\n')
        {
            ++end;
        }
        const vse::StringView line = listing.View().Substring(start, end - start);
        start = end + 1;
        const vse::usize a = line.IndexOf('|');
        if (a == line.Length() || line.Substring(0, a) != flavor)
        {
            continue;
        }
        const vse::StringView rest = line.Substring(a + 1);
        const vse::usize b = rest.IndexOf('|');
        if (b == rest.Length() || rest.Substring(0, b) != name)
        {
            continue;
        }
        *file = MakeText(rest.Substring(b + 1));
        return true;
    }
    return false;
}

bool IsTestDeclaration(vse::StringView line)
{
    while (line.Length() > 0 && (line[0] == ' ' || line[0] == '\t'))
    {
        line = line.Substring(1);
    }
    const vse::usize paren = line.IndexOf('(');
    const vse::StringView word = line.Substring(0, paren);
    return word.Contains("TEST_CASE") || word.Contains("SCENARIO");
}

// The marker items that apply to a case, from the markers of its file: a group of marker lines directly above a test
// declaration belongs to the case that starts there; the others belong to every case of the file.
void MarkersOfCase(const List<Marker>& markers, vse::StringView file, vse::StringView source, vse::u32 case_line,
                   List<Text>* items)
{
    // The source's lines, to see what follows a group.
    List<vse::StringView> lines;
    vse::usize start = 0;
    while (start <= source.Length())
    {
        vse::usize end = start;
        while (end < source.Length() && source[end] != '\n')
        {
            ++end;
        }
        lines.Push(source.Substring(start, end - start));
        start = end + 1;
    }
    for (vse::usize m = 0; m < markers.Size(); ++m)
    {
        const Marker& marker = markers[m];
        if (marker.file.View() != file)
        {
            continue;
        }
        // Last line of the group this marker is in.
        vse::u32 last = marker.line;
        for (vse::usize k = m + 1; k < markers.Size() && markers[k].file.View() == file && markers[k].line == last + 1;
             ++k)
        {
            last = markers[k].line;
        }
        const bool above_a_case = last < lines.Size() && IsTestDeclaration(lines[last]);  // lines[last] = line last+1
        // A declaration spread over lines may report a later line than the one it starts on.
        const bool applies = !above_a_case || (case_line >= last + 1 && case_line <= last + 4);
        if (applies)
        {
            for (const Text& item : marker.items)
            {
                items->Push(MakeText(item.View()));
            }
        }
    }
}

}  // namespace

Text DecimalText(vse::u64 value)
{
    char buffer[24];
    vse::usize n = 0;
    do
    {
        buffer[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value > 0);
    Text out = MakeText("");
    while (n > 0)
    {
        out.Append(buffer[--n]);
    }
    return out;
}

bool ParseCatchList(vse::StringView xml, List<ListedCase>* out, Text* error)
{
    if (xml.Find("<MatchingTests") == xml.Length())
    {
        *error = MakeText("not a Catch2 listing (no <MatchingTests>)");
        return false;
    }
    vse::usize pos = 0;
    for (;;)
    {
        const vse::usize a = xml.Substring(pos).Find("<TestCase>");
        if (a == xml.Length() - pos)
        {
            break;
        }
        const vse::usize from = pos + a;
        const vse::usize b = xml.Substring(from).Find("</TestCase>");
        if (b == xml.Length() - from)
        {
            *error = MakeText("a <TestCase> is not closed");
            return false;
        }
        const vse::StringView block = xml.Substring(from, b);
        pos = from + b + 1;
        ListedCase c;
        Text tags = MakeText("");
        Text line = MakeText("");
        if (!Element(block, "Name", &c.name) || !Element(block, "File", &c.file) || !Element(block, "Line", &line) ||
            !ParseUnsigned(line.View(), &c.line))
        {
            *error = MakeText("a <TestCase> lacks its name or its source location");
            return false;
        }
        Element(block, "Tags", &tags);
        const vse::StringView t = tags.View();
        for (vse::usize i = 0; i < t.Length();)
        {
            if (t[i] != '[')
            {
                ++i;
                continue;
            }
            const vse::usize close = t.Substring(i).IndexOf(']');
            if (close == t.Length() - i)
            {
                break;
            }
            c.tags.Push(MakeText(t.Substring(i + 1, close - 1)));
            i += close + 1;
        }
        out->Push(vse::Move(c));
    }
    return true;
}

Text CatchSpecEscape(vse::StringView name)
{
    Text out = MakeText("");
    for (const char c : name)
    {
        if (c == '\\' || c == ',' || c == '[' || c == ']' || c == ';')
        {
            out.Append('\\');
        }
        out.Append(c);
    }
    return out;
}

namespace
{

List<Text> CopyTestTexts(const List<Text>& from)
{
    List<Text> to;
    for (const Text& t : from)
    {
        to.Push(MakeText(t.View()));
    }
    return to;
}

// A test is not copyable (its texts are owned); the soak form starts as a copy of the short one.
TestItem CopyItem(const TestItem& from)
{
    TestItem to;
    to.name = MakeText(from.name.View());
    to.target = MakeText(from.target.View());
    to.flavor = from.flavor;
    to.program = MakeText(from.program.View());
    to.arguments = CopyTestTexts(from.arguments);
    to.working_directory = MakeText(from.working_directory.View());
    to.labels = CopyTestTexts(from.labels);
    to.environment = CopyTestTexts(from.environment);
    to.timeout_seconds = from.timeout_seconds;
    to.lock = MakeText(from.lock.View());
    to.will_fail = from.will_fail;
    to.serial = from.serial;
    to.skip_return_code = from.skip_return_code;
    to.pass_regex = MakeText(from.pass_regex.View());
    to.fail_regex = MakeText(from.fail_regex.View());
    to.skip_regex = MakeText(from.skip_regex.View());
    to.stub = MakeText(from.stub.View());
    to.soak_form = from.soak_form;
    to.soak_every_flavor = from.soak_every_flavor;
    to.soak_labels = CopyTestTexts(from.soak_labels);
    to.file = MakeText(from.file.View());
    to.line = from.line;
    to.phase = from.phase;
    return to;
}

}  // namespace

bool ApplyMarkerItems(const List<Text>& items, TestItem* test, Text* error)
{
    for (const Text& item : items)
    {
        const vse::StringView view = item.View();
        const vse::usize eq = view.IndexOf('=');
        const vse::StringView name = view.Substring(0, eq);
        const vse::StringView value = eq == view.Length() ? vse::StringView("") : view.Substring(eq + 1);
        if (name == vse::StringView("soak") || name == vse::StringView("display") || name == vse::StringView("crash") ||
            name == vse::StringView("docs"))
        {
            AddLabel(&test->labels, name);
        }
        else if (name == vse::StringView("test_name"))
        {
            // The test's name, when the section's own name is too long for a key (31 characters).
            test->name = MakeText(value);
        }
        else if (name == vse::StringView("test_soak_name"))
        {
            // The name of a soak form of a program test: `<value> [soak]`.
            test->name = Concat({value, " [soak]"});
        }
        else if (name == vse::StringView("timeout"))
        {
            if (!ParseUnsigned(value, &test->timeout_seconds))
            {
                *error = Concat({"timeout takes a number of seconds, not '", value, "'"});
                return false;
            }
        }
        else if (name == vse::StringView("env"))
        {
            if (value.IndexOf('=') == value.Length() || value.IndexOf('=') == 0)
            {
                *error = Concat({"env takes NAME=value, not '", value, "'"});
                return false;
            }
            test->environment.Push(MakeText(value));
        }
        else if (name == vse::StringView("lock"))
        {
            test->lock = MakeText(value);
        }
        else if (name == vse::StringView("pass_regex") || name == vse::StringView("fail_regex") ||
                 name == vse::StringView("skip_regex") || name == vse::StringView("stub"))
        {
            // A quoted value keeps its blanks; the quotes are not part of it.
            vse::StringView text = value;
            if (text.Length() >= 2 && text[0] == '"' && text[text.Length() - 1] == '"')
            {
                text = text.Substring(1, text.Length() - 2);
            }
            if (name != vse::StringView("stub"))
            {
                Regex check;
                Text why = MakeText("");
                if (!check.Compile(text, &why))
                {
                    *error = Concat({name, " is not a valid pattern: ", why.View()});
                    return false;
                }
            }
            Text* field = name == vse::StringView("pass_regex")   ? &test->pass_regex
                          : name == vse::StringView("fail_regex") ? &test->fail_regex
                          : name == vse::StringView("skip_regex") ? &test->skip_regex
                                                                  : &test->stub;
            if (text.Length() == 0 && name == vse::StringView("stub"))
            {
                *error = MakeText("stub needs a reason");
                return false;
            }
            *field = MakeText(text);
        }
        else if (name == vse::StringView("no_dir_label"))
        {
            // Read where the labels of a program test are made: its directory gives it no label.
        }
        else if (name == vse::StringView("build_types"))
        {
            // Read by the build, not by the runner.
        }
        else if (name == vse::StringView("soak_form") || name == vse::StringView("soak_form_all"))
        {
            test->soak_form = true;
            test->soak_every_flavor = name == vse::StringView("soak_form_all");
        }
        else if (name == vse::StringView("soak_label"))
        {
            test->soak_labels.Push(MakeText(value));
        }
        else if (name == vse::StringView("will_fail"))
        {
            test->will_fail = true;
        }
        else if (name == vse::StringView("serial"))
        {
            test->serial = true;
        }
        else if (name == vse::StringView("skip_return_code"))
        {
            vse::u32 code = 0;
            if (!ParseUnsigned(value, &code))
            {
                *error = Concat({"skip_return_code takes a number, not '", value, "'"});
                return false;
            }
            test->skip_return_code = static_cast<vse::i32>(code);
        }
        else
        {
            *error = Concat({"unknown item '", name, "'"});
            return false;
        }
    }
    return true;
}

namespace
{

// Reads the listing of an executable from its cache or by running it; `spec` is the exclusion spec.
bool Listing(const CatalogRequest& request, const Text& program, const Text& working_directory, const Text& cache_name,
             const Text& spec, Text* xml, Text* error)
{
    vse::u64 size = 0;
    vse::i64 modified = 0;
    if (!StatFile(program.View(), &size, &modified))
    {
        *error = Concat({program.View(), " cannot be read"});
        return false;
    }
    Text key = DecimalText(size);
    key.Append(' ');
    key.Append(modified < 0 ? vse::StringView("-") : DecimalText(static_cast<vse::u64>(modified)).View());
    key.Append(' ');
    key.Append(spec.View());
    const Text cache_dir = JoinPath(request.build_dir, ".vsebuild/discovery");
    const Text cache_file = JoinPath(cache_dir, cache_name.View());
    Text cached = MakeText("");
    if (ReadWholeFile(cache_file.View(), &cached))
    {
        const vse::usize nl = cached.View().IndexOf('\n');
        if (nl != cached.Length() && cached.View().Substring(0, nl) == key.View())
        {
            *xml = MakeText(cached.View().Substring(nl + 1));
            return true;
        }
    }
    ProgramRun run;
    run.program = MakeText(program.View());
    if (spec.Length() > 0)
    {
        run.arguments.Push(MakeText(spec.View()));
    }
    run.arguments.Push(MakeText("--list-tests"));
    run.arguments.Push(MakeText("--reporter"));
    run.arguments.Push(MakeText("xml"));
    run.working_directory = MakeText(working_directory.View());
    run.output_file = Concat({request.build_dir.View(), "/.vsebuild/discovery-", cache_name.View(), ".tmp"});
    run.timeout_seconds = 120;
    if (!MakeParentDirectories(run.output_file.View()))
    {
        *error = Concat({"cannot make the directory of ", run.output_file.View()});
        return false;
    }
    const ProgramResult result = RunProgram(run);
    Text text = MakeText("");
    ReadWholeFile(run.output_file.View(), &text);
    RemoveFile(run.output_file.View());
    if (!result.started || result.timed_out || !result.exit.Succeeded())
    {
        *error = Concat({program.View(), " --list-tests failed: ", result.why.View(), "\n", text.View()});
        return false;
    }
    Text file = Concat({key.View(), "\n", text.View()});
    if (!MakeParentDirectories(cache_file.View()) || !WriteFileReplacing(cache_file.View(), file.View()))
    {
        *error = Concat({"cannot write ", cache_file.View()});
        return false;
    }
    *xml = vse::Move(text);
    return true;
}

}  // namespace

namespace
{

// The flavor an executable's name says (`debug_tests_asan` is the asan flavor's).
const char* FlavorOfName(vse::StringView name)
{
    return name.EndsWith("_asan") ? "asan" : name.EndsWith("_tsan") ? "tsan" : "plain";
}

// `${source}`, `${build}`, `${tree}`, `${dir}` and `${cc}` of a test's argument, and `${exe:<target>}`, the file of
// that executable (in the flavor its name gives); `missing` receives the name of an executable that is not built.
Text SubstitutedArgument(const CatalogRequest& request, const Text& listing, const TestSpec& spec, vse::StringView text,
                         Text* missing)
{
    const Text build = JoinPath(request.build_dir, spec.dir.View());
    const Text dir = JoinPath(request.root, spec.dir.View());
    Text out = MakeText("");
    vse::usize i = 0;
    while (i < text.Length())
    {
        const vse::StringView rest = text.Substring(i);
        if (rest.StartsWith("${source}"))
        {
            out.Append(request.root.View());
            i += 9;
        }
        else if (rest.StartsWith("${build}"))
        {
            out.Append(build.View());
            i += 8;
        }
        else if (rest.StartsWith("${tree}"))
        {
            out.Append(request.build_dir.View());  // the build tree's root
            i += 7;
        }
        else if (rest.StartsWith("${dir}"))
        {
            out.Append(dir.View());
            i += 6;
        }
        else if (rest.StartsWith("${cc}"))
        {
            out.Append(request.c_compiler.View());  // the tree's C compiler
            i += 5;
        }
        else if (rest.StartsWith("${cxx}"))
        {
            out.Append(request.cxx_compiler.View());  // the tree's C++ compiler
            i += 6;
        }
        else if (rest.StartsWith("${exe:"))
        {
            vse::usize end = 6;
            while (end < rest.Length() && rest[end] != '}')
            {
                ++end;
            }
            const vse::StringView name = rest.Substring(6, end - 6);
            Text file = MakeText("");
            if (end >= rest.Length())
            {
                *missing = Concat({"(malformed ${exe: in ", spec.name.View(), ")"});
            }
            else if (!FindProgram(listing, FlavorOfName(name), name, &file) || !PathExists(file.View()))
            {
                *missing = MakeText(name);
            }
            out.Append(file.View());
            i += end + 1;
        }
        else
        {
            out.Append(text[i]);
            ++i;
        }
    }
    return out;
}

// The tests that are programs run with arguments (`[test.<name>]` sections): the plain flavor's executable, or the
// flavor the program name's suffix gives (`host_c_asan`).
bool AddProgramTests(const CatalogRequest& request, const Text& listing, Catalog* out, Text* error)
{
    for (const TestSpec& spec : request.set->tests)
    {
        Text program = MakeText(spec.program_path.View());
        bool stubbed = false;
        for (const Text& item : spec.items)
        {
            stubbed = stubbed || (item.View().StartsWith("stub=") && item.Length() > 5);
        }
        // A program named with its flavor's suffix (`host_c_asan`) is that flavor's executable.
        const char* flavor = spec.program.View().EndsWith("_asan")   ? "asan"
                             : spec.program.View().EndsWith("_tsan") ? "tsan"
                                                                     : "plain";
        // Only the flavors asked for are built, so a program of another one is not run as it was last left.
        bool asked = false;
        for (const Flavor f : request.flavors)
        {
            asked = asked || vse::StringView(FlavorName(f)) == vse::StringView(flavor);
        }
        if (!asked)
        {
            continue;
        }
        // `stub_unbuilt=<reason>`: a test whose program the tree does not build (the shared library's hosts in a static
        // tree) is listed and skipped with the reason, as a stub is, instead of being left out.
        List<Text> items;
        Text stub_reason = MakeText("");
        for (const Text& item : spec.items)
        {
            if (item.View().StartsWith("stub_unbuilt="))
            {
                // Only a tree that is not shared lacks these programs by design; elsewhere a missing one is a note.
                stub_reason = request.shared ? MakeText("") : MakeText(item.View().Substring(13));
            }
            else
            {
                items.Push(MakeText(item.View()));
            }
        }
        if (!stubbed && spec.program_path.Length() == 0 &&
            (!FindProgram(listing, flavor, spec.program.View(), &program) || !PathExists(program.View())))
        {
            if (stub_reason.Length() == 0)
            {
                out->notes.Push(Concat({spec.program.View(), " is not built"}));
                continue;
            }
            items.Push(Concat({"stub=", stub_reason.View()}));
            stubbed = true;
        }
        bool in_build_type = true;  // `build_types=release,relwithdebinfo`: only a tree of those types has the test
        for (const Text& marker : spec.items)
        {
            if (marker.View().StartsWith("build_types="))
            {
                const vse::StringView types = marker.View().Substring(12);
                in_build_type = false;
                for (vse::usize at = 0; at <= types.Length();)
                {
                    vse::usize end = at;
                    while (end < types.Length() && types[end] != ',')
                    {
                        ++end;
                    }
                    in_build_type = in_build_type || types.Substring(at, end - at) == request.build_type.View();
                    at = end + 1;
                }
            }
        }
        if (!in_build_type)
        {
            continue;
        }
        TestItem item;
        item.name = MakeText(spec.name.View());
        item.target = MakeText(spec.program.View());
        item.program = MakeText(program.View());
        item.flavor = vse::StringView(flavor) == vse::StringView("asan")   ? Flavor::Asan
                      : vse::StringView(flavor) == vse::StringView("tsan") ? Flavor::Tsan
                                                                           : Flavor::Plain;
        Text missing_executable = MakeText("");
        for (const Text& a : spec.arguments)
        {
            item.arguments.Push(SubstitutedArgument(request, listing, spec, a.View(), &missing_executable));
        }
        if (missing_executable.Length() > 0)
        {
            if (stub_reason.Length() == 0)
            {
                out->notes.Push(Concat({missing_executable.View(), " is not built"}));
                continue;
            }
            // An executable named by an argument is not built: a stub, as a program that is not built is.
            items.Push(Concat({"stub=", stub_reason.View()}));
            missing_executable = MakeText("");
        }
        item.working_directory = spec.program_path.Length() > 0 ? MakeText(request.build_dir.View())
                                                                : MakeText(DirectoryName(program.View()));
        item.skip_return_code = -1;  // only Catch2 skips with 4
        Text why = MakeText("");
        if (!ApplyMarkerItems(items, &item, &why))
        {
            *error = Concat({spec.dir.View(), "/build.conf: [test.", spec.name.View(), "]: ", why.View()});
            return false;
        }
        // `env=NAME=value` may name `${source}`, `${build}`, `${tree}`, `${dir}` and `${exe:<target>}` like an
        // argument.
        for (Text& e : item.environment)
        {
            e = SubstitutedArgument(request, listing, spec, e.View(), &missing_executable);
        }
        if (missing_executable.Length() > 0)
        {
            out->notes.Push(Concat({missing_executable.View(), " is not built"}));
            continue;
        }
        if (request.phases != nullptr)
        {
            vse::u32 phase = 0;
            if (request.phases->LookupTest(item.name.View(), &phase) != PhaseLookup::Found)
            {
                *error = Concat({"tests/phases.txt gives the test '", item.name.View(), "' no phase, or two"});
                return false;
            }
            item.phase = phase;
            AddLabel(&item.labels, Concat({"phase", DecimalText(phase).View()}).View());
        }
        bool dir_label = true;
        for (const Text& marker : spec.items)
        {
            dir_label = dir_label && marker.View() != vse::StringView("no_dir_label");
        }
        const vse::StringView base = Basename(spec.dir.View());
        if (dir_label && base.Length() > 0)
        {
            AddLabel(&item.labels, base);
        }
        for (const Text& l : spec.labels)
        {
            AddLabel(&item.labels, l.View());
        }
        vse::Sort(vse::Span<Text>(item.labels.Data(), item.labels.Size()),
                  [](const Text& a, const Text& b) { return a.View() < b.View(); });
        out->tests.Push(vse::Move(item));
    }
    return true;
}

}  // namespace

bool BuildCatalog(const CatalogRequest& request, Catalog* out, Text* error)
{
    for (const Text& n : request.targets)
    {
        const Target* named = request.set->Find(n.View());
        if (named == nullptr || named->kind != TargetKind::Test)
        {
            *error = Concat({n.View(), " is not a test target"});
            return false;
        }
    }
    Text listing = MakeText("");
    ReadWholeFile(JoinPath(request.build_dir, "flavor_targets.txt").View(), &listing);
    for (const Target& t : request.set->targets)
    {
        if (t.kind != TargetKind::Test)
        {
            continue;
        }
        if (request.targets.Size() > 0)
        {
            bool named = false;
            for (const Text& n : request.targets)
            {
                named = named || n.View() == t.name.View();
            }
            if (!named)
            {
                continue;
            }
        }
        for (const Flavor flavor : request.flavors)
        {
            bool has = false;
            for (const Text& f : t.flavors)
            {
                has = has || f.View() == vse::StringView(FlavorName(flavor));
            }
            if (!has)
            {
                continue;
            }
            const Text flavored = flavor == Flavor::Plain ? MakeText(t.name.View())
                                                          : Concat({t.name.View(), "_", FlavorName(flavor)});
            Text program = MakeText("");
            if (!FindProgram(listing, FlavorName(flavor), flavored.View(), &program) || !PathExists(program.View()))
            {
                out->notes.Push(Concat({flavored.View(), " is not built"}));
                continue;
            }
            const Text working_directory = MakeText(DirectoryName(program.View()));
            // The tags that are not tests of this executable, in this flavor.
            Text spec = MakeText("");
            auto exclude = [&spec](const Text& tag)
            {
                if (tag.Length() > 0 && tag.View()[0] == '[')
                {
                    spec.Append("~");
                    spec.Append(tag.View());
                }
                else
                {
                    spec.Append("~[");
                    spec.Append(tag.View());
                    spec.Append(']');
                }
            };
            for (const Text& tag : t.test_exclude_tags)
            {
                exclude(tag);
            }
            for (const FlavorValues& fv : t.flavor_values)
            {
                if (fv.flavor.View() == vse::StringView(FlavorName(flavor)))
                {
                    for (const Text& tag : fv.test_exclude_tags)
                    {
                        exclude(tag);
                    }
                }
            }
            Text xml = MakeText("");
            Text why = MakeText("");
            if (!Listing(request, program, working_directory, flavored, spec, &xml, &why))
            {
                *error = vse::Move(why);
                return false;
            }
            List<ListedCase> cases;
            if (!ParseCatchList(xml.View(), &cases, &why))
            {
                *error = Concat({flavored.View(), ": ", why.View()});
                return false;
            }
            // The base label of the plain flavor: the directory's name, what the build file says, or none.
            Text base_label = MakeText("");
            if (t.test_label.Length() > 0)
            {
                base_label = t.test_label.View() == vse::StringView("none") ? MakeText("")
                                                                            : MakeText(t.test_label.View());
            }
            else
            {
                base_label = MakeText(Basename(t.dir.View()));
            }
            // The executable's `test_env`: `{build}` is the build tree, `{label}` the flavor's label of its tests and
            // `{soak}` is `-soak` in a soak form (which then has its own directories) and empty in the ordinary test.
            auto apply_test_env = [&](TestItem* test, vse::StringView soak)
            {
                const Text label = flavor == Flavor::Plain ? MakeText(base_label.View()) : MakeText(FlavorName(flavor));
                for (const Text& e : t.test_env)
                {
                    Text value = MakeText("");
                    const vse::StringView text = e.View();
                    for (vse::usize i = 0; i < text.Length();)
                    {
                        const vse::StringView rest = text.Substring(i);
                        const bool is_build = rest.StartsWith("{build}");
                        const bool is_label = rest.StartsWith("{label}");
                        const bool is_soak = rest.StartsWith("{soak}");
                        if (is_build || is_label || is_soak)
                        {
                            value.Append(is_build ? request.build_dir.View() : is_label ? label.View() : soak);
                            i += is_soak ? 6 : 7;
                        }
                        else
                        {
                            value.Append(text[i]);
                            ++i;
                        }
                    }
                    test->environment.Push(vse::Move(value));
                }
            };
            Text source_name = MakeText("");
            Text source_text = MakeText("");
            for (const ListedCase& c : cases)
            {
                TestItem item;
                // The case's file, relative to the root.
                vse::StringView file = c.file.View();
                const Text prefix = Concat({request.root.View(), "/"});
                if (file.StartsWith(prefix.View()))
                {
                    file = file.Substring(prefix.Length());
                }
                item.file = MakeText(file);
                item.line = c.line;
                item.name = MakeText(c.name.View());
                if (t.test_suffix.Length() > 0)
                {
                    item.name.Append(' ');
                    item.name.Append(t.test_suffix.View());
                }
                if (flavor != Flavor::Plain)
                {
                    item.name.Append(" [");
                    item.name.Append(FlavorName(flavor));
                    item.name.Append(']');
                }
                item.target = MakeText(flavored.View());
                item.flavor = flavor;
                item.program = MakeText(program.View());
                item.arguments.Push(CatchSpecEscape(c.name.View()));
                item.working_directory = MakeText(working_directory.View());
                if (request.phases != nullptr)
                {
                    vse::u32 phase = 0;
                    const PhaseLookup found = request.phases->LookupFile(file, &phase);
                    if (found != PhaseLookup::Found)
                    {
                        *error = Concat(
                            {"tests/phases.txt gives '", file,
                             found == PhaseLookup::Missing ? "' no phase (the test '" : "' two phases (the test '",
                             c.name.View(), "')"});
                        return false;
                    }
                    item.phase = phase;
                    AddLabel(&item.labels, Concat({"phase", DecimalText(phase).View()}).View());
                }
                if (flavor == Flavor::Plain)
                {
                    if (base_label.Length() > 0)
                    {
                        AddLabel(&item.labels, base_label.View());
                    }
                }
                else
                {
                    AddLabel(&item.labels, FlavorName(flavor));
                }
                for (const Text& l : t.test_labels)
                {
                    AddLabel(&item.labels, l.View());
                }
                // A case that opens a window shares the desktop's input focus: labelled `display`, one at a time.
                for (const Text& tag : c.tags)
                {
                    for (const Text& d : t.display_tags)
                    {
                        if (tag == d.View())
                        {
                            AddLabel(&item.labels, "display");
                            // Appended, not assigned: GCC at -O1 reports an assigned literal as out of bounds.
                            item.lock.Clear();
                            item.lock.Append("display");
                        }
                    }
                }
                // The marker lines of the case's file.
                bool any = false;
                for (const Marker& m : t.markers)
                {
                    any = any || m.file.View() == file;
                }
                if (any)
                {
                    if (source_name.View() != file)
                    {
                        source_name = MakeText(file);
                        source_text = MakeText("");
                        ReadWholeFile(JoinPath(request.root, file).View(), &source_text);
                    }
                    List<Text> items;
                    MarkersOfCase(t.markers, file, source_text.View(), c.line, &items);
                    if (!ApplyMarkerItems(items, &item, &why))
                    {
                        *error = Concat({item.file.View(), ":", DecimalText(c.line).View(), ": ", why.View()});
                        return false;
                    }
                }
                if (item.soak_form && flavor != Flavor::Plain && !item.soak_every_flavor)
                {
                    item.soak_form = false;  // a sanitized build runs the short form either way
                }
                if (item.soak_form)
                {
                    // The same case again, run with the long settings, beside the short form: labelled with its phase
                    // and `soak` only (not with its directory's name).
                    TestItem soak = CopyItem(item);
                    soak.soak_form = false;
                    soak.name.Append(" [soak]");
                    soak.environment.Push(MakeText("ENGINE_TEST_SOAK=1"));
                    apply_test_env(&soak, "-soak");
                    List<Text> kept;
                    for (const Text& l : soak.labels)
                    {
                        if (l.View() != base_label.View())
                        {
                            kept.Push(MakeText(l.View()));
                        }
                    }
                    soak.labels = vse::Move(kept);
                    AddLabel(&soak.labels, "soak");
                    for (const Text& l : item.soak_labels)
                    {
                        if (flavor == Flavor::Plain)  // the sanitized soak forms carry the flavor's label alone
                        {
                            AddLabel(&soak.labels, l.View());
                        }
                    }
                    vse::Sort(vse::Span<Text>(soak.labels.Data(), soak.labels.Size()),
                              [](const Text& a, const Text& b) { return a.View() < b.View(); });
                    item.soak_form = false;
                    apply_test_env(&item, "");
                    vse::Sort(vse::Span<Text>(item.labels.Data(), item.labels.Size()),
                              [](const Text& a, const Text& b) { return a.View() < b.View(); });
                    out->tests.Push(vse::Move(item));
                    out->tests.Push(vse::Move(soak));
                    continue;
                }
                apply_test_env(&item, "");
                vse::Sort(vse::Span<Text>(item.labels.Data(), item.labels.Size()),
                          [](const Text& a, const Text& b) { return a.View() < b.View(); });
                out->tests.Push(vse::Move(item));
            }
        }
    }
    if (request.targets.Size() == 0 && !AddProgramTests(request, listing, out, error))
    {
        return false;
    }
    return true;
}

}  // namespace vsebuild
