#pragma once

#include "containers/hash.h"
#include "containers/vector.h"
#include "string_view.h"
#include "types.h"
#include "string/utf8_codec.h"

//! Text types: non-owning StringView, allocator-backed String, and
//! StringBuilder for formatting numbers and text.
//!
//! Strings are byte sequences, treated as UTF-8 by the helpers in utf8.h.
namespace vse
{

/// Owning, growable, always NUL-terminated string whose bytes come from an allocator.
///
/// Backed by a [[Vector]] of `char`, so it inherits that class's allocation
/// behavior: growth abandons old blocks inside the allocator rather than freeing
/// them. Contents are expected to be well-formed UTF-8. A moved-from string is
/// left with no storage and must not be used except for assignment or
/// destruction.
///
/// - Thread-safety: not-thread-safe. Synchronize externally if shared.
/// - Ownership: the allocator owns the memory and must outlive the string; the
///   string never frees it. Views and C-string pointers are invalidated by any
///   append.
template <typename Allocator> class String
{
public:
    /// Creates an empty string, allocating space for the terminator.
    ///
    /// - Param allocator: allocator for the characters; must outlive the string.
    /// - Aborts: the allocator is out of memory.
    explicit String(Allocator& allocator) : chars_(allocator) { chars_.Push('\0'); }

    /// Creates a string holding a copy of `sv`.
    ///
    /// - Param allocator: allocator for the characters; must outlive the string.
    /// - Param sv: text to copy; need not be NUL-terminated.
    /// - Aborts: the allocator is out of memory.
    String(Allocator& allocator, StringView sv) : chars_(allocator)
    {
        chars_.Reserve(sv.Length() + 1);
        for (usize i = 0; i < sv.Length(); ++i)
        {
            chars_.Push(sv[i]);
        }
        chars_.Push('\0');
    }

    /// Creates a string holding a copy of `sv` on the allocator's shared default (lets a
    /// [[HashMap]] or [[HashSet]] keyed by strings make its key from a view or a literal).
    ///
    /// Only available when the allocator has a static `Default()`, as [[HeapAllocator]] does.
    ///
    /// - Param sv: text to copy; need not be NUL-terminated.
    /// - Aborts: the allocator is out of memory.
    explicit String(StringView sv)
        requires requires { Allocator::Default(); }
        : String(Allocator::Default(), sv)
    {
    }

    String(const String&) = delete;
    String& operator=(const String&) = delete;

    String(String&&) noexcept = default;
    String& operator=(String&&) noexcept = default;

    /// Appends a copy of `sv`.
    ///
    /// - Param sv: text to append; it may view this string's own storage (the copy is taken from its offset after
    ///   growing).
    /// - Aborts: growth is needed and the allocator is out of memory.
    void Append(StringView sv) { AppendRawBytes(sv.Data(), sv.Length()); }

    /// Appends one ASCII character.
    ///
    /// - Param c: character to append; must be ASCII (below 0x80) because a lone
    ///   non-ASCII byte would make the string malformed UTF-8 (not checked).
    ///   Use [[StringBuilder::AppendCodepoint]] for other codepoints.
    /// - Aborts: growth is needed and the allocator is out of memory.
    void Append(char c)
    {
        chars_.Pop();
        chars_.Push(c);
        chars_.Push('\0');
    }

    /// Appends already-encoded bytes verbatim, without validating them.
    ///
    /// Unlike `Append(char)`, the bytes may be part of a multi-byte UTF-8
    /// sequence; the caller is responsible for keeping the string well formed.
    ///
    /// - Param bytes: first byte to append.
    /// - Param count: number of bytes.
    /// - Aborts: growth is needed and the allocator is out of memory.
    void AppendRawBytes(const char* bytes, usize count)
    {
        if (count == 0)
        {
            return;
        }
        // One growth that already counts the terminator (container audit Day 12): appending after the '\0' and then
        // shifting the bytes down over it. Popping the '\0', appending and pushing it back grew twice per append (the
        // push found an exact-size buffer full), which ran a fixed arena out of room (the Windows window host's
        // 128-byte message scratch).
        const usize end = chars_.Size() - 1;  // the terminator's index, where the bytes go
        chars_.Append(bytes, count);          // [text, '\0', bytes]; safe when `bytes` is in this string's storage
        MemMove(chars_.Data() + end, chars_.Data() + end + 1, count);
        chars_[end + count] = '\0';
    }

    /// Makes room for `length` bytes of text without growing again.
    ///
    /// - Param length: the length to make room for, not counting the terminator.
    /// - Aborts: the allocator is out of memory.
    void Reserve(usize length) { chars_.Reserve(length + 1); }

    /// Empties the string and keeps its storage.
    void Clear()
    {
        chars_.Clear();
        chars_.Push('\0');
    }

    /// The first byte, for a range-for over the bytes (`for (char c : text)`); bytes, not code points (see
    /// `string/utf8.h` for those).
    ///
    /// - Internal: the range-for protocol.
    const char* begin() const { return CStr(); }
    /// The end of a range-for over the bytes.
    ///
    /// - Internal: the range-for protocol.
    const char* end() const { return CStr() + Length(); }

    /// Returns the NUL-terminated contents.
    ///
    /// The pointer is valid until the string is appended to, moved from or
    /// destroyed.
    const char* CStr() const { return &chars_[0]; }
    /// Returns the length in bytes, excluding the terminator.
    usize Length() const { return chars_.Size() - 1; }

    /// Returns a non-owning view of the contents, valid until the string is modified or destroyed.
    StringView View() const { return StringView(CStr(), Length()); }
    /// Converts to a view of the contents (the same lifetime rules as `View`).
    operator StringView() const& { return View(); }
    /// A temporary string does not convert: the view would dangle; call `View()` while the string is alive instead.
    operator StringView() const&& = delete;

    /// Returns true if the contents equal `other`, byte for byte.
    bool operator==(StringView other) const { return View() == other; }
    /// Returns true if the contents differ from `other`.
    bool operator!=(StringView other) const { return View() != other; }

private:
    Vector<char, Allocator> chars_;
};

/// Hash function for [[String]] keys of a [[HashMap]]: the hash of the contents' [[StringView]], so
/// a map keyed by strings is searched with a view, without making a string.
template <typename Allocator> struct Hash<String<Allocator>>
{
    /// Returns the hash of the string's bytes, equal to `Hash<StringView>` of its view.
    usize operator()(const String<Allocator>& k) const { return Hash<StringView>{}(k.View()); }
};

/// Accumulates text and formatted numbers into a [[String]]; each `Append` returns
/// the builder so calls can be chained.
///
/// No printf-style formatting is used; the number formatters are hand-written.
/// Memory behavior is that of the underlying [[String]].
///
/// - Thread-safety: not-thread-safe. Synchronize externally if shared.
/// - Ownership: the allocator owns the memory and must outlive the builder; the
///   views and C-string pointers it returns are invalidated by any append.
template <typename Allocator> class StringBuilder
{
public:
    /// Creates an empty builder.
    ///
    /// - Param allocator: allocator for the characters; must outlive the builder.
    /// - Aborts: the allocator is out of memory.
    explicit StringBuilder(Allocator& allocator) : str_(allocator) {}

    /// Makes room for `length` bytes of text without growing again.
    ///
    /// - Param length: the length to make room for.
    /// - Returns: this builder.
    /// - Aborts: the allocator is out of memory.
    StringBuilder& Reserve(usize length)
    {
        str_.Reserve(length);
        return *this;
    }

    /// Appends the text `sv`.
    ///
    /// - Param sv: text to append.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& Append(StringView sv)
    {
        str_.Append(sv);
        return *this;
    }

    /// Appends one ASCII character.
    ///
    /// - Param c: character to append; must be below 0x80 (not checked).
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& Append(char c)
    {
        str_.Append(c);
        return *this;
    }

    /// Appends a Unicode codepoint encoded as UTF-8.
    ///
    /// - Param codepoint: scalar value to encode; surrogates and values above
    ///   0x10FFFF are replaced by U+FFFD.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& AppendCodepoint(u32 codepoint)
    {
        char buf[4];
        usize len = EncodeUtf8(codepoint, buf);
        str_.AppendRawBytes(buf, len);
        return *this;
    }

    /// Appends a signed integer in decimal, with a leading `-` if negative.
    ///
    /// Handles the full `i64` range.
    ///
    /// - Param value: number to format.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& AppendInt(i64 value)
    {
        if (value == 0)
        {
            return Append('0');
        }
        bool negative = value < 0;
        // Avoid UB negating INT64_MIN directly.
        u64 magnitude = negative ? (static_cast<u64>(-(value + 1)) + 1) : static_cast<u64>(value);
        if (negative)
        {
            Append('-');
        }
        AppendDigits(magnitude);
        return *this;
    }

    /// Appends an unsigned integer in decimal.
    ///
    /// - Param value: number to format.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& AppendUInt(u64 value)
    {
        if (value == 0)
        {
            return Append('0');
        }
        AppendDigits(value);
        return *this;
    }

    /// Appends an unsigned integer as lowercase hexadecimal with no `0x` prefix.
    ///
    /// Always emits at least one digit, so 0 becomes `0`.
    ///
    /// - Param value: number to format.
    /// - Param min_digits: minimum digit count; the output is zero-padded on the
    ///   left, and values above 16 are treated as 16.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& AppendHex(u64 value, int min_digits = 1)
    {
        char digits[16];
        int n = 0;
        while (value > 0)
        {
            u64 nibble = value & 0xF;
            digits[n++] = static_cast<char>(nibble < 10 ? '0' + nibble : 'a' + (nibble - 10));
            value >>= 4;
        }
        while (n < min_digits && n < 16)
        {
            digits[n++] = '0';
        }
        if (n == 0)
        {
            digits[n++] = '0';
        }
        while (n > 0)
        {
            Append(digits[--n]);
        }
        return *this;
    }

    /// Appends a number in fixed-point notation, rounding half up.
    ///
    /// Not a general shortest-round-trip formatter: use it for values that are exactly or nearly representable at the
    /// requested precision. NaN appends `nan` and the infinities `inf` and `-inf`. A magnitude of 2^64 or more does not
    /// fit a `u64`: its first 19 digits or so are printed, followed by zeros.
    ///
    /// - Param value: number to format.
    /// - Param precision: digits after the decimal point, clamped to 0..18; 0 omits the point.
    /// - Returns: this builder.
    /// - Aborts: growth is needed and the allocator is out of memory.
    StringBuilder& AppendFloat(f64 value, int precision = 6)
    {
        precision = precision < 0 ? 0 : (precision > 18 ? 18 : precision);
        if (value != value)
        {
            Append("nan");
            return *this;
        }
        if (value < 0)
        {
            Append('-');
            value = -value;
        }
        if (value - value != 0)  // only an infinity is left that does this
        {
            Append("inf");
            return *this;
        }
        f64 scale = 1.0;
        for (int i = 0; i < precision; ++i)
        {
            scale *= 10.0;
        }
        constexpr f64 kU64Limit = 18446744073709551616.0;  // 2^64
        u64 int_part = 0;
        u64 frac_part = 0;
        u32 zeros = 0;  // trailing zeros of an integer part too large for a u64
        if (value * scale < kU64Limit)
        {
            const u64 scaled = static_cast<u64>(value * scale + 0.5);
            const u64 divisor = static_cast<u64>(scale);
            int_part = scaled / divisor;
            frac_part = scaled % divisor;
        }
        else if (value < kU64Limit)
        {
            // The scaled value does not fit but the number does: round the fraction on its own.
            int_part = static_cast<u64>(value);
            frac_part = static_cast<u64>((value - static_cast<f64>(int_part)) * scale + 0.5);
            if (frac_part >= static_cast<u64>(scale))
            {
                frac_part = 0;
                ++int_part;
            }
        }
        else
        {
            while (value >= kU64Limit)
            {
                value /= 10.0;
                ++zeros;
            }
            int_part = static_cast<u64>(value);
        }

        AppendUInt(int_part);
        for (u32 i = 0; i < zeros; ++i)
        {
            Append('0');
        }
        if (precision > 0)
        {
            Append('.');
            AppendFracDigits(frac_part, precision);
        }
        return *this;
    }

    /// Returns a view of the text built so far, valid until the next append.
    StringView View() const { return str_.View(); }
    /// Returns the NUL-terminated text built so far, valid until the next append.
    const char* CStr() const { return str_.CStr(); }

private:
    void AppendDigits(u64 value)
    {
        char digits[20];
        int n = 0;
        while (value > 0)
        {
            digits[n++] = static_cast<char>('0' + (value % 10));
            value /= 10;
        }
        while (n > 0)
        {
            Append(digits[--n]);
        }
    }

    // Appends exactly `precision` digits (at most 18), zero-padded on the left.
    void AppendFracDigits(u64 value, int precision)
    {
        char digits[20];
        int n = 0;
        if (value == 0)
        {
            for (int i = 0; i < precision; ++i)
            {
                digits[n++] = '0';
            }
        }
        else
        {
            while (value > 0)
            {
                digits[n++] = static_cast<char>('0' + (value % 10));
                value /= 10;
            }
            while (n < precision)
            {
                digits[n++] = '0';
            }
        }
        while (n > 0)
        {
            Append(digits[--n]);
        }
    }

    String<Allocator> str_;
};

}  // namespace vse
