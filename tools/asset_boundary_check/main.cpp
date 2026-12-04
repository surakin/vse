// asset_boundary_check: the asset boundary gate (Phase 22 Day 339). A C++ program since Phase 29 Day 528 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   asset_boundary_check --root <tree> [--allowlist <file>]
//
// The runtime never depends on the importer or the tools (PLAN.md assumptions #4 and #19, CLAUDE.md "glTF import is an
// in-memory library"):
// 1. A file under engine/ outside engine/asset_import/ may not include "asset_import/..." or a header of tools/, and no
//    CMake file under engine/ outside engine/asset_import/ may link `asset_import` or `asset_mint`.
// 2. A file under game/ or tools/ (tools/asset_mint excepted) may include "asset_import/..." or link it only through an
//    allow-list entry, which gives the reason (a demo's import mode, a host program).
// 3. The decoders (png.h, zlib.h, stb_image.h, and the png, zlib and stb_jpeg targets) are reached only from
//    engine/asset_import/image_decode.cpp, its C helper png_guard.c (libpng's setjmp, which MSVC refuses in C++) and
//    its CMake file, or an allow-list entry (FreeType's color bitmaps, the 3D text project).
// 4. The Ogg Vorbis libraries' headers (ogg/ogg.h, vorbis/codec.h, vorbis/vorbisfile.h, vorbis/vorbisenc.h) are
//    included only by engine/audio/vorbis.cpp, and the `ogg` and `vorbis` targets are linked only by
//    engine/audio/CMakeLists.txt: the audio module and, through its facade, asset_mint reach the codec; nothing else
//    does.
// Comments are not violations. A stale allow-list entry fails the gate, so the list only shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "name_boundary.h"

#include "cstr/format.h"
#include "log/output.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsBlankChar(char c)
{
    return c == ' ' || c == '\t';
}

// `^[ \t]*#[ \t]*(include|import)[ \t]*[<"]`: the text after the opening `<` or `"` of an include line, or false.
bool IncludeName(StringView l, StringView* after_open)
{
    usize i = 0;
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || l[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    const StringView rest = l.Substring(i);
    if (rest.StartsWith("include"))
    {
        i += 7;
    }
    else if (rest.StartsWith("import"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || (l[i] != '<' && l[i] != '"'))
    {
        return false;
    }
    *after_open = l.Substring(i + 1);
    return true;
}

// The text up to the first `>` or `"`, or false when there is none.
bool UpToCloser(StringView s, StringView* name)
{
    usize end = 0;
    while (end < s.Length() && s[end] != '>' && s[end] != '"')
    {
        ++end;
    }
    if (end >= s.Length())
    {
        return false;
    }
    *name = s.Substring(0, end);
    return true;
}

StringView Basename(StringView name)
{
    const usize slash = name.LastIndexOf('/');
    return slash == name.Length() ? name : name.Substring(slash + 1);
}

// `(png|pngconf|zlib|zconf|stb_image)\.h` after an optional directory, closed by `>` or `"`.
bool IsDecoderInclude(StringView l)
{
    StringView rest;
    StringView name;
    if (!IncludeName(l, &rest) || !UpToCloser(rest, &name))
    {
        return false;
    }
    const StringView base = Basename(name);
    return base == "png.h" || base == "pngconf.h" || base == "zlib.h" || base == "zconf.h" || base == "stb_image.h";
}

// `(ogg|vorbis)/[A-Za-z]+\.h` closed by `>` or `"`.
bool IsCodecInclude(StringView l)
{
    StringView rest;
    StringView name;
    if (!IncludeName(l, &rest) || !UpToCloser(rest, &name))
    {
        return false;
    }
    StringView tail;
    if (name.StartsWith("ogg/"))
    {
        tail = name.Substring(4);
    }
    else if (name.StartsWith("vorbis/"))
    {
        tail = name.Substring(7);
    }
    else
    {
        return false;
    }
    if (!tail.EndsWith(".h") || tail.Length() < 3)
    {
        return false;
    }
    for (usize i = 0; i + 2 < tail.Length(); ++i)
    {
        const char c = tail[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
        {
            return false;
        }
    }
    return true;
}

bool IncludesFrom(StringView l, StringView prefix)
{
    StringView rest;
    return IncludeName(l, &rest) && rest.StartsWith(prefix);
}

bool IsImporterLink(StringView token)
{
    return token == "asset_import" || token == "asset_mint";
}

bool WithSanitizerSuffix(StringView token, StringView base)
{
    return token == base || (token.StartsWith(base) &&
                             (token.Substring(base.Length()) == "_asan" || token.Substring(base.Length()) == "_tsan"));
}

bool IsDecoderLink(StringView token)
{
    return WithSanitizerSuffix(token, "png") || WithSanitizerSuffix(token, "zlib") ||
           WithSanitizerSuffix(token, "stb_jpeg");
}

bool IsCodecLink(StringView token)
{
    return WithSanitizerSuffix(token, "ogg") || WithSanitizerSuffix(token, "vorbis");
}

// Whether a maximal identifier run of `code` answers `fn`.
bool AnyToken(StringView code, bool (*fn)(StringView))
{
    usize i = 0;
    while (i < code.Length())
    {
        if (!gates::IsIdentifierChar(code[i]))
        {
            ++i;
            continue;
        }
        usize end = i;
        while (end < code.Length() && gates::IsIdentifierChar(code[end]))
        {
            ++end;
        }
        if (fn(code.Substring(i, end - i)))
        {
            return true;
        }
        i = end;
    }
    return false;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::BoundaryArguments args;
    int status = 0;
    if (!gates::ParseBoundaryArguments("asset_boundary_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(args.allowlist.View(), &report);

    List<Text> files;
    if (!gates::ListBoundaryFiles(args.root, &files))
    {
        vse::out::PrintError("asset_boundary_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        ++scanned;
        const int entry = allow.Find(f);
        const bool in_importer_dir = f.StartsWith("engine/asset_import/");
        const bool in_engine = f.StartsWith("engine/") && !in_importer_dir;
        const bool in_game_or_tools = f.StartsWith("game/") ||
                                      (f.StartsWith("tools/") && !f.StartsWith("tools/asset_mint/"));
        const bool decoder_home = f == "engine/asset_import/image_decode.cpp" ||
                                  f == "engine/asset_import/png_guard.c" || f == "engine/asset_import/CMakeLists.txt";
        const bool codec_home = f == "engine/audio/vorbis.cpp" || f == "engine/audio/CMakeLists.txt";
        const bool is_cmake = f.EndsWith("CMakeLists.txt");
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(args.root, f, &whole))
        {
            vse::out::PrintError("asset_boundary_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        bool in_link = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            const char* why = nullptr;
            if (is_cmake)
            {
                StringView code = l;
                const usize hash = code.IndexOf('#');
                if (hash != code.Length())
                {
                    code = code.Substring(0, hash);
                }
                if (code.Find("link_libraries") != code.Length())
                {
                    in_link = true;
                }
                if (in_link)
                {
                    if (AnyToken(code, &IsImporterLink) && (in_engine || in_game_or_tools))
                    {
                        why = "links the importer or the tool's library";
                    }
                    if (AnyToken(code, &IsDecoderLink) && !decoder_home && !f.StartsWith("third_party/"))
                    {
                        why = "links a decoder library";
                    }
                    if (AnyToken(code, &IsCodecLink) && !codec_home && !f.StartsWith("third_party/"))
                    {
                        why = "links the Ogg Vorbis libraries";
                    }
                }
                if (code.IndexOf(')') != code.Length())
                {
                    in_link = false;
                }
            }
            else
            {
                usize k = 0;
                while (k < l.Length() && IsBlankChar(l[k]))
                {
                    ++k;
                }
                if (l.Substring(k).StartsWith("//"))
                {
                    continue;
                }
                if (IncludesFrom(l, "asset_import/") && (in_engine || in_game_or_tools))
                {
                    why = "includes the importer";
                }
                if (IncludesFrom(l, "tools/") && in_engine)
                {
                    why = "includes a tool";
                }
                if (IsDecoderInclude(l) && !decoder_home)
                {
                    why = "includes a decoder header";
                }
                if (IsCodecInclude(l) && !codec_home)
                {
                    why = "includes an Ogg Vorbis header";
                }
            }
            if (why == nullptr)
            {
                continue;
            }
            if (entry >= 0)
            {
                allow.entries[static_cast<usize>(entry)].used = true;
                continue;
            }
            const Text shown = gates::ReplaceAll(
                gates::ReplaceAll(gates::ReplaceAll(l, "<LB>", "[").View(), "<RB>", "]").View(), "<SEMI>", ";");
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            report.Problem(
                vsebuild::Concat({f, ":", number, ": ", why,
                                  "; the runtime and the demos reach glTF import and the image decoders only as "
                                  "tools/asset_boundary_check/main.cpp says (or add the file to "
                                  "tools/asset_boundary_check/allowlist.txt with a reason): ",
                                  gates::Strip(shown.View())})
                    .View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(),
                                             ": nothing in it crosses the boundary any more; remove it"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("asset_boundary_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("asset_boundary_check: %zu files clean\n", scanned);
    return 0;
}
