#include "probe/pc_file.h"

#include "toolchain/toolchain.h"

#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

struct Variable
{
    Text name = MakeText("");
    Text value = MakeText("");
};

StringView TrimPcBlanks(StringView text)
{
    usize start = 0;
    usize end = text.Length();
    while (start < end && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r'))
    {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r'))
    {
        --end;
    }
    return text.Substring(start, end - start);
}

bool LineError(Text* error, vse::u32 line, StringView path, StringView what, StringView detail = StringView())
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.Append(path).Append(':').AppendUInt(line).Append(": ").Append(what).Append(detail);
    *error = MakeText(b.View());
    return false;
}

// Expands `${name}`; `$$` is a `$`.
bool Expand(StringView text, const List<Variable>& variables, Text* out, Text* missing)
{
    out->Clear();
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] == '$' && i + 1 < text.Length() && text[i + 1] == '$')
        {
            out->Append('$');
            ++i;
            continue;
        }
        if (text[i] == '$' && i + 1 < text.Length() && text[i + 1] == '{')
        {
            const usize close = text.Substring(i + 2).IndexOf('}');
            if (close == text.Length() - i - 2)
            {
                *missing = MakeText("an unterminated ${");
                return false;
            }
            const StringView name = text.Substring(i + 2, close);
            const Variable* found = nullptr;
            for (const Variable& v : variables)
            {
                if (v.name == name)
                {
                    found = &v;
                }
            }
            if (found == nullptr)
            {
                *missing = MakeText("an undefined variable ");
                missing->Append(name);
                return false;
            }
            out->Append(found->value);
            i += close + 2;
            continue;
        }
        out->Append(text[i]);
    }
    return true;
}

bool IsOperatorChar(char c)
{
    return c == '<' || c == '>' || c == '=' || c == '!';
}

// `a, b >= 1.2 c` -> a; b >= 1.2; c.
bool ParseRequirements(StringView text, List<PcRequirement>* out)
{
    usize i = 0;
    auto skip = [&]()
    {
        while (i < text.Length() && (text[i] == ' ' || text[i] == '\t' || text[i] == ','))
        {
            ++i;
        }
    };
    auto word = [&](bool operators) -> StringView
    {
        const usize start = i;
        while (i < text.Length() && text[i] != ' ' && text[i] != '\t' && text[i] != ',' &&
               IsOperatorChar(text[i]) == operators)
        {
            ++i;
        }
        return text.Substring(start, i - start);
    };
    for (;;)
    {
        skip();
        if (i >= text.Length())
        {
            return true;
        }
        PcRequirement r;
        r.name = MakeText(word(false));
        if (r.name.Length() == 0)
        {
            return false;
        }
        // An operator may follow, after blanks (not after a comma).
        usize look = i;
        while (look < text.Length() && (text[look] == ' ' || text[look] == '\t'))
        {
            ++look;
        }
        if (look < text.Length() && IsOperatorChar(text[look]))
        {
            i = look;
            const StringView op = word(true);
            if (!(op == StringView("=") || op == StringView("!=") || op == StringView("<") || op == StringView("<=") ||
                  op == StringView(">") || op == StringView(">=")))
            {
                return false;
            }
            r.op = MakeText(op);
            while (i < text.Length() && (text[i] == ' ' || text[i] == '\t'))
            {
                ++i;
            }
            r.version = MakeText(word(false));
            if (r.version.Length() == 0)
            {
                return false;
            }
        }
        out->Push(vse::Move(r));
    }
}

void AddOnce(List<Text>* list, StringView item)
{
    for (const Text& t : *list)
    {
        if (t == item)
        {
            return;
        }
    }
    list->Push(MakeText(item));
}

StringView DirectoryPart(StringView path)
{
    const usize slash = path.LastIndexOf('/');
    return slash == path.Length() ? StringView(".") : path.Substring(0, slash);
}

struct Resolver
{
    DiscoveryHost* host;
    const List<Text>* directories;
    struct Seen
    {
        Text name = MakeText("");
        Text version = MakeText("");
        bool public_libs = false;  // its Libs are in (one first reached privately is read again when reached publicly)
    };
    List<Seen> seen;        // packages already read (requirements are diamonds, and may cycle)
    List<Text> lib_dirs;    // -L directories, in the order read
    List<List<Text>> libs;  // each public package's other Libs, its requirements' before it (a post-order)
    PcPackage* out;
    Text* error;

    bool Read(StringView name, PcFile* file, Text* path)
    {
        for (const Text& dir : *directories)
        {
            Text candidate = JoinPath(dir, name);
            candidate.Append(".pc");
            Text text = MakeText("");
            if (host->ReadTextFile(candidate, &text))
            {
                *path = vse::Move(candidate);
                return ParsePcFile(text, *path, file, error);
            }
        }
        *error = MakeText("no ");
        error->Append(name);
        error->Append(".pc in ");
        for (usize i = 0; i < directories->Size(); ++i)
        {
            error->Append(i > 0 ? ", " : "");
            error->Append((*directories)[i]);
        }
        if (directories->Size() == 0)
        {
            error->Append("any directory (none exists; set PKG_CONFIG_PATH)");
        }
        return false;
    }

    // `public_libs`: whether this package's Libs reach the result (the package itself and its public requirements).
    bool Visit(StringView name, StringView op, StringView required, bool public_libs, StringView wanted_by)
    {
        for (Seen& s : seen)
        {
            if (s.name == name)
            {
                // Every requirement's version is checked, also one on a package an earlier requirement read.
                if (op.Length() > 0 && !PcVersionMeets(s.version, op, required))
                {
                    return VersionError(name, s.version, MakeText("an earlier requirement"), op, required, wanted_by);
                }
                if (s.public_libs || !public_libs)
                {
                    return true;
                }
                s.public_libs = true;  // read again for its Libs
            }
        }
        if (!AnySeen(name))
        {
            Seen s;
            s.name = MakeText(name);
            s.public_libs = public_libs;
            seen.Push(vse::Move(s));
        }
        PcFile file;
        Text path = MakeText("");
        if (!Read(name, &file, &path))
        {
            if (wanted_by.Length() > 0)
            {
                Text prefix = MakeText(wanted_by);
                prefix.Append(" requires ");
                prefix.Append(*error);
                *error = vse::Move(prefix);
            }
            return false;
        }
        for (Seen& s : seen)
        {
            if (s.name == name)
            {
                s.version = MakeText(file.version);
            }
        }
        if (op.Length() > 0 && !PcVersionMeets(file.version, op, required))
        {
            return VersionError(name, file.version, path, op, required, wanted_by);
        }
        if (out->version.Length() == 0)
        {
            out->version = MakeText(file.version);
        }
        for (const Text& flag : file.cflags)
        {
            if (flag.View().StartsWith("-I"))
            {
                AddOnce(&out->include_dirs, flag.View().Substring(2));
            }
            else
            {
                AddOnce(&out->other_cflags, flag);
            }
        }
        List<Text> own_libs;
        if (public_libs)
        {
            for (const Text& flag : file.libs)
            {
                if (flag.View().StartsWith("-L"))
                {
                    AddOnce(&lib_dirs, flag.View().Substring(2));
                }
                else
                {
                    own_libs.Push(MakeText(flag));
                }
            }
        }
        for (const PcRequirement& r : file.requirements)
        {
            if (!Visit(r.name, r.op, r.version, public_libs, name))
            {
                return false;
            }
        }
        for (const PcRequirement& r : file.requirements_private)
        {
            if (!Visit(r.name, r.op, r.version, false, name))
            {
                return false;
            }
        }
        if (public_libs)
        {
            libs.Push(vse::Move(own_libs));  // after its requirements: reversed, a package comes before what it uses
        }
        return true;
    }

    bool AnySeen(StringView name) const
    {
        for (const Seen& s : seen)
        {
            if (s.name == name)
            {
                return true;
            }
        }
        return false;
    }

    bool VersionError(StringView name, StringView version, const Text& where, StringView op, StringView required,
                      StringView wanted_by)
    {
        vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
        b.Append(name).Append(' ').Append(version).Append(" (").Append(where).Append(") does not meet ");
        if (wanted_by.Length() > 0)
        {
            b.Append(wanted_by).Append("'s ");
        }
        b.Append("requirement ").Append(op).Append(' ').Append(required);
        *error = MakeText(b.View());
        return false;
    }
};

}  // namespace

bool SplitPcArguments(StringView text, List<Text>* out)
{
    out->Clear();
    usize i = 0;
    while (i < text.Length())
    {
        while (i < text.Length() && (text[i] == ' ' || text[i] == '\t'))
        {
            ++i;
        }
        if (i >= text.Length())
        {
            break;
        }
        Text arg = MakeText("");
        char quote = 0;
        while (i < text.Length() && (quote != 0 || (text[i] != ' ' && text[i] != '\t')))
        {
            const char c = text[i];
            if (quote != 0 && c == quote)
            {
                quote = 0;
            }
            else if (quote == 0 && (c == '"' || c == '\''))
            {
                quote = c;
            }
            else if (c == '\\' && quote != '\'' && i + 1 < text.Length())
            {
                arg.Append(text[++i]);
            }
            else
            {
                arg.Append(c);
            }
            ++i;
        }
        if (quote != 0)
        {
            return false;
        }
        out->Push(vse::Move(arg));
    }
    return true;
}

bool ParsePcFile(StringView text, StringView path, PcFile* out, Text* error)
{
    PcFile file;
    List<Variable> variables;
    Variable dir;
    dir.name = MakeText("pcfiledir");
    dir.value = MakeText(DirectoryPart(path));
    variables.Push(vse::Move(dir));
    Variable sysroot;
    sysroot.name = MakeText("pc_sysrootdir");
    variables.Push(vse::Move(sysroot));
    bool have_version = false;
    vse::u32 line_number = 0;
    usize start = 0;
    while (start < text.Length())
    {
        // A line that ends in `\` goes on on the next one (pkg-config joins them, the `\` and the line break dropped).
        Text joined = MakeText("");
        for (;;)
        {
            usize end = start;
            while (end < text.Length() && text[end] != '\n')
            {
                ++end;
            }
            StringView physical = text.Substring(start, end - start);
            start = end + 1;
            ++line_number;
            if (physical.Length() > 0 && physical[physical.Length() - 1] == '\r')
            {
                physical = physical.Substring(0, physical.Length() - 1);
            }
            if (physical.Length() > 0 && physical[physical.Length() - 1] == '\\' && start < text.Length())
            {
                joined.Append(physical.Substring(0, physical.Length() - 1));
                continue;
            }
            joined.Append(physical);
            break;
        }
        StringView line = joined.View();
        const usize hash = line.IndexOf('#');
        line = TrimPcBlanks(line.Substring(0, hash));
        if (line.Length() == 0)
        {
            continue;
        }
        usize sep = 0;
        while (sep < line.Length() && line[sep] != ':' && line[sep] != '=')
        {
            ++sep;
        }
        if (sep == line.Length() || sep == 0)
        {
            return LineError(error, line_number, path, "neither a variable (name=value) nor a field (Name: value)");
        }
        const StringView key = TrimPcBlanks(line.Substring(0, sep));
        Text value = MakeText("");
        Text missing = MakeText("");
        if (!Expand(TrimPcBlanks(line.Substring(sep + 1)), variables, &value, &missing))
        {
            return LineError(error, line_number, path, missing);
        }
        if (line[sep] == '=')
        {
            Variable v;
            v.name = MakeText(key);
            v.value = vse::Move(value);
            variables.Push(vse::Move(v));
            continue;
        }
        bool ok = true;
        if (key == StringView("Name"))
        {
            file.name = vse::Move(value);
        }
        else if (key == StringView("Version"))
        {
            file.version = vse::Move(value);
            have_version = true;
        }
        else if (key == StringView("Cflags") || key == StringView("CFlags"))
        {
            ok = SplitPcArguments(value, &file.cflags);
        }
        else if (key == StringView("Libs"))
        {
            ok = SplitPcArguments(value, &file.libs);
        }
        else if (key == StringView("Libs.private"))
        {
            ok = SplitPcArguments(value, &file.libs_private);
        }
        else if (key == StringView("Requires"))
        {
            ok = ParseRequirements(value, &file.requirements);
        }
        else if (key == StringView("Requires.private"))
        {
            ok = ParseRequirements(value, &file.requirements_private);
        }
        // Description, URL, Conflicts, Provides, Cflags.private: not used.
        if (!ok)
        {
            return LineError(error, line_number, path, "cannot read the value of ", key);
        }
    }
    if (!have_version)
    {
        return LineError(error, line_number, path, "no Version: field");
    }
    *out = vse::Move(file);
    return true;
}

bool PcVersionMeets(StringView version, StringView op, StringView required)
{
    const int c = CompareDottedVersions(version, required);
    if (op == StringView("="))
    {
        return c == 0;
    }
    if (op == StringView("!="))
    {
        return c != 0;
    }
    if (op == StringView("<"))
    {
        return c < 0;
    }
    if (op == StringView("<="))
    {
        return c <= 0;
    }
    if (op == StringView(">"))
    {
        return c > 0;
    }
    if (op == StringView(">="))
    {
        return c >= 0;
    }
    return op.Length() == 0;
}

void PcSearchDirectories(const DiscoveryHost& host, List<Text>* out)
{
    out->Clear();
    auto add_variable = [&](StringView name) -> bool
    {
        Text value = MakeText("");
        if (!host.GetEnvironment(name, &value))
        {
            return false;
        }
        usize start = 0;
        const StringView all = value.View();
        while (start <= all.Length())
        {
            usize end = start;
            while (end < all.Length() && all[end] != ':')
            {
                ++end;
            }
            if (end > start)
            {
                AddOnce(out, View(NormalizePath(all.Substring(start, end - start))));
            }
            start = end + 1;
        }
        return true;
    };
    add_variable("PKG_CONFIG_PATH");
    add_variable("PKG_CONFIG_LIBDIR");
    // Set, even to nothing, PKG_CONFIG_LIBDIR replaces the system's directories (an empty one confines the search to
    // PKG_CONFIG_PATH, the usual way to keep a sysroot's packages apart from the machine's).
    if (host.HasEnvironment("PKG_CONFIG_LIBDIR"))
    {
        return;
    }
    // The distribution families' own directories (Arch, Debian and Ubuntu, Fedora), the /usr/local ones first.
    for (const StringView dir :
         {StringView("/usr/local/lib/pkgconfig"), StringView("/usr/local/lib64/pkgconfig"),
          StringView("/usr/local/share/pkgconfig"), StringView("/usr/lib/x86_64-linux-gnu/pkgconfig"),
          StringView("/usr/lib64/pkgconfig"), StringView("/usr/lib/pkgconfig"), StringView("/usr/share/pkgconfig")})
    {
        if (host.DirectoryExists(dir))
        {
            AddOnce(out, dir);
        }
    }
}

void SystemLibraryDirectories(const DiscoveryHost& host, List<Text>* out)
{
    out->Clear();
    for (const StringView dir :
         {StringView("/usr/local/lib64"), StringView("/usr/local/lib"), StringView("/usr/lib/x86_64-linux-gnu"),
          StringView("/lib/x86_64-linux-gnu"), StringView("/usr/lib64"), StringView("/lib64"), StringView("/usr/lib"),
          StringView("/lib")})
    {
        if (host.DirectoryExists(dir))
        {
            out->Push(MakeText(dir));
        }
    }
}

bool ResolvePcPackage(DiscoveryHost* host, const List<Text>& directories, StringView name, StringView minimum_version,
                      PcPackage* out, Text* error)
{
    PcPackage package;
    package.name = MakeText(name);
    Resolver resolver{host, &directories, {}, {}, {}, &package, error};
    if (!resolver.Visit(name, minimum_version.Length() > 0 ? StringView(">=") : StringView(), minimum_version, true,
                        StringView()))
    {
        return false;
    }
    // The link items: each -l name as the file CMake's find_library would take (the package's -L directories first,
    // then the system's; a shared library before a static one); a name found nowhere stays -l<name>. The packages come
    // in pkg-config's order, each before the packages it requires, and a duplicate keeps its last place, so a library
    // is always after the ones that use it (a static link needs that).
    List<Text> system_dirs;
    SystemLibraryDirectories(*host, &system_dirs);
    List<Text> items;
    List<Text> ordered;
    for (usize p = resolver.libs.Size(); p > 0; --p)
    {
        for (const Text& flag : resolver.libs[p - 1])
        {
            ordered.Push(MakeText(flag));
        }
    }
    for (const Text& flag : ordered)
    {
        Text item = MakeText(flag);
        if (flag.View().StartsWith("-l"))
        {
            const StringView lib = flag.View().Substring(2);
            bool found = false;
            for (const List<Text>* dirs : {&resolver.lib_dirs, &system_dirs})
            {
                for (const Text& dir : *dirs)
                {
                    for (const StringView extension : {StringView(".so"), StringView(".a")})
                    {
                        Text file = JoinPath(dir, "lib");
                        file.Append(lib);
                        file.Append(extension);
                        if (!found && host->FileExists(file))
                        {
                            item = vse::Move(file);
                            found = true;
                        }
                    }
                }
            }
        }
        for (usize i = 0; i < items.Size(); ++i)
        {
            if (items[i] == item.View())
            {
                items.Remove(i);
                break;
            }
        }
        items.Push(vse::Move(item));
    }
    package.link_items = vse::Move(items);
    *out = vse::Move(package);
    return true;
}

}  // namespace vsebuild
