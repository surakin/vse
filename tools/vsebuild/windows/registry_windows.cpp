// The Windows registry reads of the compiler discovery (toolchain/host.h): the Windows SDK's root and the LLVM
// installer's directory, both string values under HKEY_LOCAL_MACHINE. Written on Linux; the PC proves it.
#include "toolchain/host.h"

#include "containers/array.h"
#include "os/windows/utf16.h"
#include "os/windows/win32.h"

namespace vsebuild
{

bool ReadWindowsRegistryString(vse::StringView key, vse::StringView value, Text* out)
{
    // Only HKLM is read (the discovery's keys are the machine's, as the CMake toolchain files read them).
    const vse::StringView prefix("HKLM\\");
    if (!key.StartsWith(prefix))
    {
        return false;
    }
    vse::Array<wchar_t, 512> key_wide;
    vse::Array<wchar_t, 256> value_wide;
    const vse::StringView sub_key = key.Substring(prefix.Length());
    if (vse::os::windows::Utf8ToUtf16(sub_key, key_wide.Data(), key_wide.Size()) >= key_wide.Size() ||
        vse::os::windows::Utf8ToUtf16(value, value_wide.Data(), value_wide.Size()) >= value_wide.Size())
    {
        return false;
    }
    vse::Array<wchar_t, 1024> data;
    DWORD bytes = static_cast<DWORD>(data.Size() * sizeof(wchar_t));
    // RRF_SUBKEY_WOW6464KEY: the 64-bit view, whatever the tool was built as. An empty value name reads the default
    // value.
    const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, key_wide.Data(),
                                        value.Length() > 0 ? value_wide.Data() : nullptr,
                                        RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, data.Data(), &bytes);
    if (status != ERROR_SUCCESS || bytes < sizeof(wchar_t))
    {
        return false;
    }
    const vse::usize length = bytes / sizeof(wchar_t) - 1;  // RegGetValueW counts the terminator it guarantees
    vse::Array<char, 3072> utf8;
    const vse::usize needed = vse::os::windows::Utf16ToUtf8(data.Data(), length, utf8.Data(), utf8.Size());
    if (needed >= utf8.Size())
    {
        return false;
    }
    *out = MakeText(vse::StringView(utf8.Data(), needed));
    return true;
}

}  // namespace vsebuild
