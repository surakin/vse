#pragma once
// The types every part of vsebuild uses: heap-allocated text and lists.
#include "containers/vector.h"
#include "lang/initializer_list.h"
#include "mem/heap_allocator.h"
#include "string/string.h"
#include "string_view.h"
#include "types.h"

namespace vsebuild
{

/// The tool's strings: heap-allocated.
using Text = vse::String<vse::HeapAllocator>;

/// The tool's lists: heap-allocated.
template <typename T> using List = vse::Vector<T, vse::HeapAllocator>;

/// Returns a heap string holding a copy of `view`.
inline Text MakeText(vse::StringView view)
{
    return Text(vse::HeapAllocator::Default(), view);
}

/// Returns a view of a text, also of a temporary one: the view is valid until the end of the full expression, so use it
/// only as an argument (`host->FileExists(View(JoinPath(dir, name)))`).
inline vse::StringView View(const Text& text)
{
    return text.View();
}

/// Returns the parts joined into one text (`Concat({"target ", name, " links ", other})`).
inline Text Concat(vse::InitializerList<vse::StringView> parts)
{
    Text out(vse::HeapAllocator::Default());
    for (const vse::StringView part : parts)
    {
        out.Append(part);
    }
    return out;
}

}  // namespace vsebuild
