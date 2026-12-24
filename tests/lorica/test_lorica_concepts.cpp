// Domain: contract-verification
// Compile-time only: what each concept of <lorica/concepts.h> accepts and, above
// all, what it refuses. Built into lorica.checked.*; the calls these concepts
// guard are checked in tests/checked.cpp.
// @implements SPEC-LR-VERIFY
#include <lorica/concepts.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace {
// checked_integral: arithmetic integers only, never bool or a character type.
static_assert(lorica::checked_integral<signed char> && lorica::checked_integral<unsigned char> &&
              lorica::checked_integral<std::int64_t> && lorica::checked_integral<const std::size_t>);
static_assert(!lorica::checked_integral<bool> && !lorica::checked_integral<const bool> &&
              !lorica::checked_integral<char> && !lorica::checked_integral<wchar_t> &&
              !lorica::checked_integral<char8_t> && !lorica::checked_integral<char16_t> &&
              !lorica::checked_integral<char32_t>);
enum class level : int { low };
static_assert(!lorica::checked_integral<double> && !lorica::checked_integral<int*> &&
              !lorica::checked_integral<int&> && !lorica::checked_integral<level>);

// same_checked_integral: one type on both sides, and that type a checked_integral.
static_assert(lorica::same_checked_integral<int, int> &&
              lorica::same_checked_integral<std::size_t, std::size_t>);
static_assert(!lorica::same_checked_integral<int, unsigned> &&
              !lorica::same_checked_integral<std::int32_t, std::int64_t> &&
              !lorica::same_checked_integral<bool, bool> &&
              !lorica::same_checked_integral<char, char>);

// text_character: the character types that form C strings, unqualified.
static_assert(lorica::text_character<char> && lorica::text_character<wchar_t> &&
              lorica::text_character<char8_t> && lorica::text_character<char16_t> &&
              lorica::text_character<char32_t>);
static_assert(!lorica::text_character<unsigned char> && !lorica::text_character<signed char> &&
              !lorica::text_character<std::byte> && !lorica::text_character<const char> &&
              !lorica::text_character<int>);

// writable_text: writable characters that outlive the call.
static_assert(lorica::writable_text<char (&)[8]> && lorica::writable_text<std::string&> &&
              lorica::writable_text<std::array<wchar_t, 4>&> &&
              lorica::writable_text<std::span<char>>);
static_assert(!lorica::writable_text<std::string> && !lorica::writable_text<const std::string&> &&
              !lorica::writable_text<std::string_view> &&
              !lorica::writable_text<std::span<const char>> &&
              !lorica::writable_text<std::span<unsigned char>> && !lorica::writable_text<char*>);

// text_source: an array of the destination's character type, or a string view of it.
static_assert(lorica::text_source<char[4], char> && lorica::text_source<const char[4], char> &&
              lorica::text_source<const char*, char> && lorica::text_source<std::string, char> &&
              lorica::text_source<std::u16string_view, char16_t>);
static_assert(!lorica::text_source<char[], char> && !lorica::text_source<wchar_t[4], char> &&
              !lorica::text_source<std::nullptr_t, char> && !lorica::text_source<int, char> &&
              !lorica::text_source<std::wstring, char>);
} // namespace
