#pragma once
// The file operations of the executor and the build state, over the file layer, on the tool's text paths.
#include "common.h"

namespace vsebuild
{

/// A file's size and modification time; false when it is not there (or is not a regular file).
bool StatFile(vse::StringView path, vse::u64* size, vse::i64* modified_ns);

/// Whether a path exists (file or directory).
bool PathExists(vse::StringView path);

/// Reads a whole file; false when it cannot be read.
bool ReadWholeFile(vse::StringView path, Text* out);

/// Makes the directory of a file (and its parents); true when it exists afterwards.
bool MakeParentDirectories(vse::StringView file);

/// Makes a directory and its parents.
bool MakeDirectories(vse::StringView dir);

/// Removes a file; true when it is gone (also when it was never there).
bool RemoveFile(vse::StringView path);

/// Renames a file over another (atomic on one file system).
bool RenameFile(vse::StringView from, vse::StringView to);

/// Replaces a file's contents atomically (a reader sees the old file or the new one).
bool WriteFileReplacing(vse::StringView path, vse::StringView text);

/// Like `WriteFileReplacing` for a file the build can make again (a unity or response file): written to a temporary
/// of its own name and renamed over it, but not synced to the disk, which makes writing thousands of them cheap.
bool WriteGeneratedFile(vse::StringView path, vse::StringView text);

}  // namespace vsebuild
