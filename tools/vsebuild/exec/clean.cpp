#include "exec/clean.h"

#include "containers/hash_map.h"
#include "containers/vector.h"
#include "io/directory.h"
#include "io/file_system.h"
#include "io/path.h"

namespace vsebuild
{
namespace
{

bool CleanPath(vse::StringView text, vse::io::Path* out)
{
    return text.Length() > 0 && vse::io::Path::Parse(text, vse::io::NativePathStyle(), out);
}

// The canonical text of a path that exists; false when it does not.
bool CleanCanonical(vse::StringView text, Text* out)
{
    vse::io::Path p;
    vse::io::Path canonical;
    if (!CleanPath(text, &p) || !vse::io::Canonical(p, &canonical).Ok())
    {
        return false;
    }
    *out = MakeText(canonical.View());
    return true;
}

bool CleanIsUnder(vse::StringView path, vse::StringView dir)
{
    return path.Length() > dir.Length() && path.StartsWith(dir) &&
           (path[dir.Length()] == '/' || path[dir.Length()] == '\\');
}

void CleanFail(CleanResult* result, vse::StringView path, const char* why)
{
    Text line = MakeText(path);
    line.Append(": ");
    line.Append(why);
    result->failed.Push(vse::Move(line));
}

// Removes one name (a file, a link as itself, or a directory with its contents); counts it.
void CleanRemoveOne(vse::StringView path, const vse::io::FileInfo& info, bool dry_run, CleanResult* result)
{
    result->files += 1;
    result->bytes += info.type == vse::io::FileType::Regular ? info.size : 0;
    result->removed.Push(MakeText(path));
    if (dry_run)
    {
        return;
    }
    vse::io::Path p;
    if (!CleanPath(path, &p))
    {
        CleanFail(result, path, "not a path");
        return;
    }
    const vse::io::Status status = info.type == vse::io::FileType::Directory ? vse::io::RemoveAll(p)
                                                                             : vse::io::Remove(p);
    if (!status.Ok() && status.error != vse::io::Error::NotFound)
    {
        CleanFail(result, path, "cannot be removed");
    }
}

}  // namespace

bool CleanFiles(vse::StringView build_dir, const List<Text>& candidates, bool dry_run, CleanResult* result)
{
    Text tree = MakeText("");
    if (!CleanCanonical(build_dir, &tree))
    {
        return false;
    }
    vse::HashMap<Text, bool, vse::HeapAllocator> seen(vse::HeapAllocator::Default());
    for (const Text& candidate : candidates)
    {
        if (seen.Find(candidate) != nullptr)
        {
            continue;  // named twice (an output and its temporary name): once in the count, and the list of a dry run
        }
        seen.Insert(MakeText(candidate.View()), true);
        vse::io::Path p;
        vse::io::FileInfo info;
        if (!CleanPath(candidate.View(), &p) || !vse::io::Lstat(p, &info).Ok())
        {
            continue;  // never built
        }
        // The text must name a place inside the tree, and so must the directory it is in once links are followed.
        const vse::StringView text = candidate.View();
        vse::usize cut = text.Length();
        while (cut > 0 && text[cut - 1] != '/' && text[cut - 1] != '\\')
        {
            --cut;
        }
        Text parent = MakeText("");
        const bool resolved = cut > 1 && CleanCanonical(text.Substring(0, cut - 1), &parent);
        if (!resolved || !(CleanIsUnder(parent.View(), tree.View()) || parent.View() == tree.View()))
        {
            result->outside.Push(MakeText(text));
            continue;
        }
        CleanRemoveOne(text, info, dry_run, result);
    }
    return true;
}

bool CleanEverything(vse::StringView build_dir, const List<Text>& keep, bool dry_run, CleanResult* result)
{
    Text tree = MakeText("");
    vse::io::Path dir;
    vse::Vector<vse::io::DirectoryItem> items;
    if (!CleanCanonical(build_dir, &tree) || !CleanPath(tree.View(), &dir) ||
        !vse::io::ListDirectory(dir, true, &items).Ok())
    {
        return false;
    }
    for (const vse::io::DirectoryItem& item : items)
    {
        const vse::StringView name = item.name.View();
        bool kept = false;
        for (const Text& k : keep)
        {
            kept = kept || k.View() == name;
        }
        Text path = MakeText(tree.View());
        path.Append('/');
        path.Append(name);
        vse::io::FileInfo info;
        vse::io::Path p;
        if (!CleanPath(path.View(), &p) || !vse::io::Lstat(p, &info).Ok())
        {
            continue;
        }
        if (name == vse::StringView(".vsebuild"))
        {
            // The configuration stays; the record of what ran does not.
            List<Text> state;
            for (const char* leaf : {"/.vsebuild/state", "/.vsebuild/state.journal"})
            {
                Text file = MakeText(tree.View());
                file.Append(leaf);
                state.Push(vse::Move(file));
            }
            CleanFiles(tree.View(), state, dry_run, result);
            continue;
        }
        if (!kept)
        {
            CleanRemoveOne(path.View(), info, dry_run, result);
        }
    }
    return true;
}

}  // namespace vsebuild
