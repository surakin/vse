#include "exec/files.h"

#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"

namespace vsebuild
{
namespace
{

bool ToNativePath(vse::StringView text, vse::io::Path* out)
{
    return text.Length() > 0 && vse::io::Path::Parse(text, vse::io::NativePathStyle(), out);
}

}  // namespace

bool StatFile(vse::StringView path, vse::u64* size, vse::i64* modified_ns)
{
    vse::io::Path p;
    vse::io::FileInfo info;
    if (!ToNativePath(path, &p) || !vse::io::Stat(p, &info).Ok() || info.type != vse::io::FileType::Regular)
    {
        return false;
    }
    *size = info.size;
    *modified_ns = info.modified_unix_ns;
    return true;
}

bool PathExists(vse::StringView path)
{
    vse::io::Path p;
    return ToNativePath(path, &p) && vse::io::Exists(p);
}

bool ReadWholeFile(vse::StringView path, Text* out)
{
    vse::io::Path p;
    List<vse::u8> bytes;
    if (!ToNativePath(path, &p) || !vse::io::ReadFile(p, &bytes).Ok())
    {
        return false;
    }
    *out = MakeText(vse::StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    return true;
}

bool MakeDirectories(vse::StringView dir)
{
    vse::io::Path p;
    return ToNativePath(dir, &p) && vse::io::CreateDirectories(p).Ok();
}

bool MakeParentDirectories(vse::StringView file)
{
    vse::io::Path p;
    if (!ToNativePath(file, &p))
    {
        return false;
    }
    const vse::io::Path parent = p.Parent();
    return parent.View().Length() == 0 || vse::io::CreateDirectories(parent).Ok();
}

bool RemoveFile(vse::StringView path)
{
    vse::io::Path p;
    if (!ToNativePath(path, &p))
    {
        return false;
    }
    const vse::io::Status status = vse::io::Remove(p);
    return status.Ok() || status.error == vse::io::Error::NotFound;
}

bool RenameFile(vse::StringView from, vse::StringView to)
{
    vse::io::Path a;
    vse::io::Path b;
    return ToNativePath(from, &a) && ToNativePath(to, &b) && vse::io::Rename(a, b).Ok();
}

bool WriteFileReplacing(vse::StringView path, vse::StringView text)
{
    vse::io::Path p;
    return ToNativePath(path, &p) && MakeParentDirectories(path) &&
           vse::io::WriteFileAtomic(p, text.Data(), text.Length(), 0644).Ok();
}

bool WriteGeneratedFile(vse::StringView path, vse::StringView text)
{
    vse::io::Path p;
    if (!ToNativePath(path, &p) || !MakeParentDirectories(path))
    {
        return false;
    }
    // A temporary of its own name beside the file, renamed over it: a reader sees the old file or the new one. Not
    // synced to the disk (WriteFileAtomic syncs each file: 9 ms each, 10 s for the 1,100 generated files of a clean
    // build): a generated file is made again by the next build, and a damaged one is a different hash.
    vse::usize cut = path.Length();
    while (cut > 0 && path[cut - 1] != '/' && path[cut - 1] != '\\')
    {
        --cut;
    }
    vse::io::Path directory;
    vse::io::Path temporary;
    if (cut == 0 || !ToNativePath(path.Substring(0, cut - 1), &directory) ||
        !vse::io::CreateTempFile(directory, ".vsebuild-tmp", &temporary).Ok())
    {
        return false;
    }
    if (!vse::io::WriteFile(temporary, text.Data(), text.Length()).Ok() || !vse::io::Rename(temporary, p).Ok())
    {
        vse::io::Remove(temporary);
        return false;
    }
    return true;
}

}  // namespace vsebuild
