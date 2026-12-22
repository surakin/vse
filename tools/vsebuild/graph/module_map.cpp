#include "graph/module_map.h"

#include "containers/array.h"
#include "cstr/format.h"
#include "io/directory.h"
#include "lang/limits.h"

namespace vsebuild
{
namespace
{

bool IsBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

vse::StringView Trim(vse::StringView text)
{
    vse::usize begin = 0;
    vse::usize end = text.Length();
    while (begin < end && IsBlank(text[begin]))
    {
        ++begin;
    }
    while (end > begin && IsBlank(text[end - 1]))
    {
        --end;
    }
    return text.Substring(begin, end - begin);
}

bool MatchesAny(const List<Text>& wildcards, vse::StringView text)
{
    for (const Text& wildcard : wildcards)
    {
        if (vse::io::MatchesWildcard(wildcard.View(), text))
        {
            return true;
        }
    }
    return false;
}

bool HasPair(const List<ModulePair>& pairs, vse::StringView from, vse::StringView to)
{
    for (const ModulePair& pair : pairs)
    {
        if (pair.from == from && pair.to == to)
        {
            return true;
        }
    }
    return false;
}

}  // namespace

void SplitWords(vse::StringView line, List<vse::StringView>* out)
{
    out->Clear();
    vse::usize i = 0;
    while (i < line.Length())
    {
        while (i < line.Length() && IsBlank(line[i]))
        {
            ++i;
        }
        const vse::usize start = i;
        while (i < line.Length() && !IsBlank(line[i]))
        {
            ++i;
        }
        if (i > start)
        {
            out->Push(line.Substring(start, i - start));
        }
    }
}

bool ParseLayer(vse::StringView text, Layer* out)
{
    vse::usize i = 0;
    bool negative = false;
    if (i < text.Length() && text[i] == '-')
    {
        negative = true;
        ++i;
    }
    if (i == text.Length())
    {
        return false;
    }
    vse::u64 value = 0;
    for (; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c < '0' || c > '9')
        {
            return false;
        }
        const vse::u64 digit = static_cast<vse::u64>(c - '0');
        if (value > (static_cast<vse::u64>(vse::Limits<Layer>::Max()) - digit) / 10)
        {
            return false;
        }
        value = value * 10 + digit;
    }
    *out = negative ? -static_cast<Layer>(value) : static_cast<Layer>(value);
    return true;
}

void ModuleMap::Parse(vse::StringView text, vse::StringView file_name)
{
    List<vse::StringView> words;
    vse::usize line_start = 0;
    vse::u32 line_number = 0;
    while (line_start <= text.Length())
    {
        vse::usize line_end = line_start;
        while (line_end < text.Length() && text[line_end] != '\n')
        {
            ++line_end;
        }
        ++line_number;
        vse::StringView line = text.Substring(line_start, line_end - line_start);
        line_start = line_end + 1;
        for (vse::usize i = 0; i < line.Length(); ++i)
        {
            if (line[i] == '#')
            {
                line = line.Substring(0, i);
                break;
            }
        }
        line = Trim(line);
        if (line.Length() == 0)
        {
            continue;
        }
        SplitWords(line, &words);
        const vse::StringView directive = words[0];
        const vse::usize n = words.Size();
        Layer layer = 0;
        bool ok = true;
        if (directive == "scan" && n == 2)
        {
            scan_dirs.Push(MakeText(words[1]));
        }
        else if (directive == "exclude" && n == 2)
        {
            excludes.Push(MakeText(words[1]));
        }
        else if (directive == "include-dir" && n == 2)
        {
            include_dirs.Push(MakeText(words[1]));
        }
        else if (directive == "system-include" && n == 2)
        {
            system_includes.Push(MakeText(words[1]));
        }
        else if (directive == "module" && n == 4 && ParseLayer(words[3], &layer))
        {
            modules.Push(ModuleRule{MakeText(words[1]), MakeText(words[2]), layer});
            layers_.Push(LayerLine{MakeText(words[2]), layer});
        }
        else if (directive == "layer" && n == 3 && ParseLayer(words[2], &layer))
        {
            layers_.Push(LayerLine{MakeText(words[1]), layer});
        }
        else if (directive == "same-layer-ok" && n == 2 && ParseLayer(words[1], &layer))
        {
            same_layer_ok.Push(layer);
        }
        else if (directive == "allow" && n == 3)
        {
            allows.Push(ModulePair{MakeText(words[1]), MakeText(words[2])});
        }
        else if (directive == "forbid" && n == 3)
        {
            forbids.Push(ModulePair{MakeText(words[1]), MakeText(words[2])});
        }
        else if (directive == "platform-dir" && n == 3)
        {
            PlatformDir dir{MakeText(words[1]), List<Text>()};
            const vse::StringView owners = words[2];
            vse::usize start = 0;
            for (vse::usize i = 0; i <= owners.Length(); ++i)
            {
                if (i == owners.Length() || owners[i] == ',')
                {
                    if (i > start)
                    {
                        dir.owners.Push(MakeText(owners.Substring(start, i - start)));
                    }
                    start = i + 1;
                }
            }
            platform_dirs.Push(vse::Move(dir));
        }
        else if (directive == "syslib" && n == 3)
        {
            syslibs.Push(OwnedName{MakeText(words[1]), MakeText(words[2])});
        }
        else if (directive == "platform-header" && n == 2)
        {
            platform_headers.Push(MakeText(words[1]));
        }
        else
        {
            ok = false;
        }
        if (!ok)
        {
            Text message = MakeText(file_name);
            vse::Array<char, 16> number;
            vse::FormatTo(number.Data(), number.Size(), ":%u: ", line_number);
            message.Append(number.Data());
            message.Append("cannot read line: ");
            message.Append(line);
            errors_.Push(vse::Move(message));
        }
    }
}

const ModuleRule* ModuleMap::MapPath(vse::StringView path) const
{
    const ModuleRule* best = nullptr;
    vse::usize best_length = 0;
    for (const ModuleRule& rule : modules)
    {
        const vse::StringView p = rule.path.View();
        if (!path.StartsWith(p) || (best != nullptr && p.Length() <= best_length))
        {
            continue;
        }
        const bool is_dir = p.Length() > 0 && p[p.Length() - 1] == '/';
        if (is_dir || path == p)
        {
            best = &rule;
            best_length = p.Length();
        }
    }
    return best;
}

bool ModuleMap::LayerOf(vse::StringView module, Layer* out) const
{
    bool found = false;
    for (const LayerLine& line : layers_)
    {
        if (line.module == module)
        {
            *out = line.layer;
            found = true;
        }
    }
    return found;
}

bool ModuleMap::ModuleOfTarget(vse::StringView name, Text* out) const
{
    Layer layer = 0;
    if (name == "engine")
    {
        name = "engine_c";
    }
    if (LayerOf(name, &layer))
    {
        *out = MakeText(name);
        return true;
    }
    const vse::StringView stem = name.EndsWith("_lib") ? name.Substring(0, name.Length() - 4) : name;
    for (const LayerLine& line : layers_)
    {
        const vse::StringView module = line.module.View();
        Text joined = MakeText("");
        vse::usize last = 0;
        for (vse::usize i = 0; i < module.Length(); ++i)
        {
            joined.Append(module[i] == '/' ? '_' : module[i]);
            if (module[i] == '/')
            {
                last = i + 1;
            }
        }
        const bool program = module.StartsWith("game/") || module.StartsWith("demos/") ||
                             module.StartsWith("benches/") || module.StartsWith("tools/");
        const vse::StringView short_name = module.Substring(last);
        if (joined == name || joined == stem || (program && (short_name == name || short_name == stem)))
        {
            *out = MakeText(module);
            return true;
        }
    }
    return false;
}

bool ModuleMap::IsSystemInclude(vse::StringView include) const
{
    return MatchesAny(system_includes, include);
}

bool ModuleMap::IsPlatformHeader(vse::StringView include) const
{
    return MatchesAny(platform_headers, include);
}

bool ModuleMap::IsUnderPlatformDir(vse::StringView path) const
{
    for (const PlatformDir& dir : platform_dirs)
    {
        if (path.StartsWith(dir.dir.View()))
        {
            return true;
        }
    }
    return false;
}

bool ModuleMap::IsAllowed(vse::StringView from, vse::StringView to) const
{
    return HasPair(allows, from, to);
}

bool ModuleMap::IsForbidden(vse::StringView from, vse::StringView to) const
{
    return HasPair(forbids, from, to);
}

bool ModuleMap::IsSameLayerOk(Layer layer) const
{
    for (Layer ok : same_layer_ok)
    {
        if (ok == layer)
        {
            return true;
        }
    }
    return false;
}

}  // namespace vsebuild
