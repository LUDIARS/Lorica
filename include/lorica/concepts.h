// Domain: boundary-validation
#pragma once

#if !defined(__cplusplus) || (defined(_MSVC_LANG) ? _MSVC_LANG : __cplusplus) < 202002L
#error "lorica/concepts.h requires C++20 or newer"
#endif

#include <concepts>
#include <cstddef>
#include <ranges>
#include <string_view>
#include <type_traits>

// The concepts of the boundary component in one place. The headers that use them
// include this one, so consumers keep including <lorica/checked_integer.hpp> and
// <lorica/bounded_text.hpp>.
namespace lorica {
// Integer types whose arithmetic is meaningful: bool and the character types are
// excluded because arithmetic on them is almost always a defect (std::in_range and
// the std::cmp_* functions reject them for the same reason).
// @implements SPEC-LR-INTEGER
template<class T>
concept checked_integral = std::integral<T> &&
    !std::same_as<std::remove_cv_t<T>, bool> &&
    !std::same_as<std::remove_cv_t<T>, char> &&
    !std::same_as<std::remove_cv_t<T>, wchar_t> &&
    !std::same_as<std::remove_cv_t<T>, char8_t> &&
    !std::same_as<std::remove_cv_t<T>, char16_t> &&
    !std::same_as<std::remove_cv_t<T>, char32_t>;

// Two operands of one checked_integral type.
// @implements SPEC-LR-INTEGER
template<class L, class R>
concept same_checked_integral = checked_integral<L> && std::same_as<L, R>;

// Character types that form C strings.
// @implements SPEC-LR-TEXT
template<class T>
concept text_character = std::same_as<T, char> || std::same_as<T, wchar_t> ||
    std::same_as<T, char8_t> || std::same_as<T, char16_t> || std::same_as<T, char32_t>;

// A contiguous, sized buffer of writable characters that outlives the call: an
// lvalue array or container, or a view such as std::span. A temporary container
// would discard the result, so it is rejected at compile time. The size is the
// capacity and is never changed: a std::string destination keeps its size.
// @implements SPEC-LR-TEXT
template<class R>
concept writable_text = std::ranges::contiguous_range<R> && std::ranges::sized_range<R> &&
    std::ranges::borrowed_range<R> &&
    !std::is_const_v<std::remove_reference_t<std::ranges::range_reference_t<R>>> &&
    text_character<std::ranges::range_value_t<R>>;

template<class R>
using text_character_t = std::ranges::range_value_t<R>;

// What copy_string and append_string read from: an array of the destination's
// character type, or anything else convertible to a string view of it. An array
// of unknown bound has no extent to search, so it does not compile.
// @implements SPEC-LR-TEXT
template<class S, class C>
concept text_source =
    (std::is_bounded_array_v<S> && std::same_as<std::remove_cv_t<std::remove_extent_t<S>>, C>) ||
    (!std::is_array_v<S> && !std::is_null_pointer_v<S> &&
     std::convertible_to<const S&, std::basic_string_view<C>>);
} // namespace lorica
