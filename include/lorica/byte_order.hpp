// Domain: boundary-validation
#pragma once

#include <climits>
#include <cstddef>
#include <type_traits>

namespace lorica {
// The order in which a multi-byte integer is stored. A run-time value, so a format
// that declares its order in the data (TIFF's "II" or "MM") selects it per input.
// @implements SPEC-LR-VIEW-READ
enum class byte_order : unsigned char { big_endian, little_endian };

namespace detail {
// The unsigned integer types an offset read of byte_view returns: bool and the
// character types are excluded, as checked_integral excludes them, because arithmetic
// on them is almost always a defect. Signed types are left to the caller's
// conversion: C++17 does not define the modular conversion to them.
template<class T>
inline constexpr bool is_byte_readable_v =
    std::is_integral_v<T> && std::is_unsigned_v<T> && std::is_same_v<T, std::remove_cv_t<T>> &&
    !std::is_same_v<T, bool> && !std::is_same_v<T, char> && !std::is_same_v<T, wchar_t> &&
#if defined(__cpp_char8_t)
    !std::is_same_v<T, char8_t> &&
#endif
    !std::is_same_v<T, char16_t> && !std::is_same_v<T, char32_t>;

// The value of sizeof(U) bytes starting at bytes[first], stored in order. The bytes
// are shifted in one by one, so neither the host's byte order nor alignment matters.
// Bytes is anything indexable by size_t that yields std::byte (a pointer, a span).
// The caller has already checked that the sizeof(U) bytes lie inside its range.
// @implements SPEC-LR-VIEW-READ
template<class U, class Bytes>
[[nodiscard]] constexpr U assemble_unsigned(Bytes bytes, std::size_t first, byte_order order) noexcept {
    static_assert(std::is_unsigned_v<U>, "assemble_unsigned builds an unsigned value");
    U value = 0;
    for (std::size_t index = 0; index < sizeof(U); ++index) {
        const std::size_t source = order == byte_order::big_endian ? index : sizeof(U) - 1 - index;
        // A one-byte U is promoted to int before the shift; keep its high bits out.
        value = static_cast<U>((sizeof(U) > 1 ? static_cast<U>(value << CHAR_BIT) : U{0}) |
                               std::to_integer<U>(bytes[first + source]));
    }
    return value;
}
} // namespace detail
} // namespace lorica
