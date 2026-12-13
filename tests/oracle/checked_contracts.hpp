#pragma once

// The contracts of Lorica's C++20 checked APIs (checked_integer.hpp,
// byte_reader.hpp, bounded_text.hpp) as overlays (SPEC-LR-CONTRACT-OVERLAY), laid
// over any implementation of the same interface. As for the C++17 parts, rejected
// input is behaviour and stated as a postcondition; preconditions state only what
// the caller owes and the function cannot see.
//
// The conditions are stated independently of the implementations:
//   - integer results are compared with the exact result in a wider type (a
//     128-bit integer for 64-bit operands where the compiler has one), never with
//     the overflow tests the implementation uses;
//   - integers read from bytes are compared with a value accumulated digit by
//     digit in base 256, not assembled by shifts or byte swaps;
//   - text results are compared character by character with the source and the
//     destination's earlier content.
#include <lorica/bounded_text.hpp>
#include <lorica/byte_reader.hpp>
#include <lorica/checked_integer.hpp>
#include <lorica/contract_overlay.hpp>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

namespace lorica_oracle {

namespace message {
inline constexpr char result_given_iff_exact_fits[] =
    "a result is given exactly when the exact result is defined and fits the type";
inline constexpr char result_exact[] = "a given result is the exact result";
inline constexpr char saturated_is_clamped[] = "a saturated result is the exact result clamped to the type";
inline constexpr char narrowed_given_iff_fits[] = "a conversion is given exactly when the value fits the target";
inline constexpr char narrowed_same_value[] = "a given conversion has the same value";
inline constexpr char read_inside_buffer[] = "the reader's size and start lie inside the buffer";
inline constexpr char read_given_iff_enough[] =
    "a read is given exactly when enough bytes remain";
inline constexpr char read_value_in_order[] =
    "a given integer is the bytes read as base-256 digits in the requested order";
inline constexpr char read_consumes_exactly[] =
    "a read consumes exactly what it gives and a refused read consumes nothing";
inline constexpr char field_given_iff_fits[] =
    "a field is given exactly when its length is readable, not negative and covered by the rest";
inline constexpr char field_is_in_place[] = "a given field is the bytes right after its length";
inline constexpr char text_given_iff_fits[] =
    "text is given exactly when the result and its terminator fit and the source holds no terminator";
inline constexpr char text_written_exactly[] =
    "given text is the earlier string followed by the source and a terminator";
inline constexpr char refused_text_empty[] = "a refused write leaves an empty string";
} // namespace message

// ---- Integers ----

#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 wide_signed;
__extension__ typedef unsigned __int128 wide_unsigned;
#else
using wide_signed = std::intmax_t;
using wide_unsigned = std::uintmax_t;
#endif

// Whether every exact sum, difference, product and quotient of two T values is
// representable in the wide types (product of unsigned values in wide_unsigned,
// everything else in wide_signed). False for 64-bit T without a 128-bit integer.
template <class T>
inline constexpr bool exactly_checkable = sizeof(T) * 2 <= sizeof(wide_signed);

enum class operation { add, subtract, multiply, divide };

// The exact result of an operation, or empty when it is undefined (a zero divisor).
// Kept as a sign and a magnitude so that one type holds every result.
struct exact_value final {
    bool negative;
    wide_unsigned magnitude;
};

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
constexpr exact_value exact_of(T value) {
    if constexpr (std::is_signed_v<T>) {
        // Negated in the unsigned type (modular), so the minimum of any type is exact.
        if (value < 0) return {true, static_cast<wide_unsigned>(wide_unsigned{0} - static_cast<wide_unsigned>(value))};
    }
    return {false, static_cast<wide_unsigned>(value)};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <operation Op, class T>
constexpr std::optional<exact_value> exact(T left, T right) {
    static_assert(exactly_checkable<T>, "no wider type holds every exact result of T");
    if constexpr (Op == operation::multiply && std::is_unsigned_v<T>) {
        return exact_value{false, static_cast<wide_unsigned>(left) * static_cast<wide_unsigned>(right)};
    } else {
        const wide_signed a = left;
        const wide_signed b = right;
        wide_signed out = 0;
        if constexpr (Op == operation::add) out = a + b;
        if constexpr (Op == operation::subtract) out = a - b;
        if constexpr (Op == operation::multiply) out = a * b;
        if constexpr (Op == operation::divide) {
            if (b == 0) return std::nullopt;
            out = a / b;
        }
        if (out < 0) return exact_value{true, static_cast<wide_unsigned>(-out)};
        return exact_value{false, static_cast<wide_unsigned>(out)};
    }
}

// @implements SPEC-LR-CONTRACT-ORACLE
constexpr bool less_than(const exact_value& left, const exact_value& right) {
    if (left.negative != right.negative) return left.negative;
    return left.negative ? left.magnitude > right.magnitude : left.magnitude < right.magnitude;
}

// @implements SPEC-LR-CONTRACT-ORACLE
constexpr bool equal(const exact_value& left, const exact_value& right) {
    return (left.magnitude == 0 && right.magnitude == 0) ||
           (left.negative == right.negative && left.magnitude == right.magnitude);
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
constexpr bool fits(const exact_value& value) {
    using limits = std::numeric_limits<T>;
    return !less_than(value, exact_of((limits::min)())) && !less_than(exact_of((limits::max)()), value);
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
constexpr exact_value clamped(const exact_value& value) {
    using limits = std::numeric_limits<T>;
    if (less_than(value, exact_of((limits::min)()))) return exact_of((limits::min)());
    if (less_than(exact_of((limits::max)()), value)) return exact_of((limits::max)());
    return value;
}

// checked_<op>(left, right) -> optional<T>, for any operand type T.
// @implements SPEC-LR-CONTRACT-ORACLE
template <operation Op, class Overlay>
constexpr auto with_checked_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const auto& result, const auto& left, const auto& right) {
                  using T = std::remove_cvref_t<decltype(left)>;
                  const auto value = exact<Op, T>(left, right);
                  return result.has_value() == (value && fits<T>(*value));
              },
              message::result_given_iff_exact_fits)
        .post([](const auto& result, const auto& left, const auto& right) {
                  using T = std::remove_cvref_t<decltype(left)>;
                  return !result || equal(exact_of(*result), *exact<Op, T>(left, right));
              },
              message::result_exact);
}

// saturating_<op>(left, right) -> T
// @implements SPEC-LR-CONTRACT-ORACLE
template <operation Op, class Overlay>
constexpr auto with_saturating_contract(Overlay overlay) {
    return std::move(overlay).post(
        [](const auto& result, const auto& left, const auto& right) {
            using T = std::remove_cvref_t<decltype(left)>;
            return equal(exact_of(result), clamped<T>(*exact<Op, T>(left, right)));
        },
        message::saturated_is_clamped);
}

// narrow<To>(value) -> optional<To>
// @implements SPEC-LR-CONTRACT-ORACLE
template <class To, class Overlay>
constexpr auto with_narrow_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const std::optional<To>& result, const auto& value) {
                  return result.has_value() == fits<To>(exact_of(value));
              },
              message::narrowed_given_iff_fits)
        .post([](const std::optional<To>& result, const auto& value) {
                  return !result || equal(exact_of(*result), exact_of(value));
              },
              message::narrowed_same_value);
}

// saturate_cast<To>(value) -> To
// @implements SPEC-LR-CONTRACT-ORACLE
template <class To, class Overlay>
constexpr auto with_saturate_cast_contract(Overlay overlay) {
    return std::move(overlay).post(
        [](const To& result, const auto& value) {
            return equal(exact_of(result), clamped<To>(exact_of(value)));
        },
        message::saturated_is_clamped);
}

// ---- Byte reader ----

using byte_buffer = std::array<std::byte, 10>;

// What one read did: the value (or field) and the reader's offset afterwards.
template <class Value>
struct read_outcome final {
    std::optional<Value> value;
    std::size_t offset;
};

// The integer that sizeof(T) bytes stand for, as base-256 digits.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order>
constexpr T digits_of(const byte_buffer& bytes, std::size_t at) {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        const std::size_t digit = Order == std::endian::big ? index : sizeof(T) - 1 - index;
        value = value * 256u + std::to_integer<std::uint64_t>(bytes[at + digit]);
    }
    // C++20 makes the conversion modular, which is the two's complement reading.
    return static_cast<T>(value);
}

// read_at<T, Order>(buffer, size, start) -> read_outcome<T>: a reader over the
// first `size` bytes, moved to `start`, reads one T.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order, class Overlay>
constexpr auto with_read_contract(Overlay overlay) {
    return std::move(overlay)
        .pre([](const byte_buffer& bytes, std::size_t size, std::size_t start) {
                 return size <= bytes.size() && start <= size;
             },
             message::read_inside_buffer)
        .post([](const read_outcome<T>& out, const byte_buffer&, std::size_t size, std::size_t start) {
                  return out.value.has_value() == (size - start >= sizeof(T));
              },
              message::read_given_iff_enough)
        .post([](const read_outcome<T>& out, const byte_buffer& bytes, std::size_t, std::size_t start) {
                  return !out.value || *out.value == digits_of<T, Order>(bytes, start);
              },
              message::read_value_in_order)
        .post([](const read_outcome<T>& out, const byte_buffer&, std::size_t, std::size_t start) {
                  return out.offset == (out.value ? start + sizeof(T) : start);
              },
              message::read_consumes_exactly);
}

// read_field_at<Length, Order>(buffer, size, start) -> read_outcome<span>: a
// length-prefixed field.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Length, std::endian Order, class Overlay>
constexpr auto with_field_contract(Overlay overlay) {
    using field = std::span<const std::byte>;
    return std::move(overlay)
        .pre([](const byte_buffer& bytes, std::size_t size, std::size_t start) {
                 return size <= bytes.size() && start <= size;
             },
             message::read_inside_buffer)
        .post([](const read_outcome<field>& out, const byte_buffer& bytes, std::size_t size,
                 std::size_t start) {
                  const std::size_t rest = size - start;
                  bool fits = false;
                  if (rest >= sizeof(Length)) {
                      const exact_value length = exact_of(digits_of<Length, Order>(bytes, start));
                      fits = !length.negative && length.magnitude <= rest - sizeof(Length);
                  }
                  return out.value.has_value() == fits;
              },
              message::field_given_iff_fits)
        .post([](const read_outcome<field>& out, const byte_buffer& bytes, std::size_t,
                 std::size_t start) {
                  if (!out.value) return true;
                  const exact_value length = exact_of(digits_of<Length, Order>(bytes, start));
                  return out.value->data() == bytes.data() + start + sizeof(Length) &&
                         out.value->size() == length.magnitude;
              },
              message::field_is_in_place)
        .post([](const read_outcome<field>& out, const byte_buffer&, std::size_t, std::size_t start) {
                  return out.offset == (out.value ? start + sizeof(Length) + out.value->size() : start);
              },
              message::read_consumes_exactly);
}

// ---- Bounded text ----

// What a write did to a destination of N characters.
template <std::size_t N>
struct text_outcome final {
    std::optional<std::size_t> length;
    std::array<char, N> after;
};

// The length of the C string held in text, or N when it holds no terminator.
// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
constexpr std::size_t string_length(const std::array<char, N>& text) {
    for (std::size_t index = 0; index < N; ++index)
        if (text[index] == '\0') return index;
    return N;
}

// @implements SPEC-LR-CONTRACT-ORACLE
constexpr bool holds_terminator(std::string_view source) {
    return source.find('\0') != std::string_view::npos;
}

// Shared by copy (Appending = false: the earlier string is ignored) and append.
// @implements SPEC-LR-CONTRACT-ORACLE
template <bool Appending, class Overlay>
constexpr auto with_text_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const auto& out, const auto& before, std::string_view source) {
                  constexpr std::size_t n = std::tuple_size_v<std::remove_cvref_t<decltype(before)>>;
                  const std::size_t used = Appending ? string_length(before) : 0;
                  const bool fits = n > 0 && used < n && source.size() < n - used && !holds_terminator(source);
                  return out.length.has_value() == fits;
              },
              message::text_given_iff_fits)
        .post([](const auto& out, const auto& before, std::string_view source) {
                  if (!out.length) return true;
                  const std::size_t used = Appending ? string_length(before) : 0;
                  if (*out.length != used + source.size()) return false;
                  for (std::size_t index = 0; index < used; ++index)
                      if (out.after[index] != before[index]) return false;
                  for (std::size_t index = 0; index < source.size(); ++index)
                      if (out.after[used + index] != source[index]) return false;
                  return out.after[used + source.size()] == '\0';
              },
              message::text_written_exactly)
        .post([](const auto& out, const auto& before, std::string_view) {
                  constexpr std::size_t n = std::tuple_size_v<std::remove_cvref_t<decltype(before)>>;
                  return out.length || n == 0 || out.after[0] == '\0';
              },
              message::refused_text_empty);
}
} // namespace lorica_oracle
