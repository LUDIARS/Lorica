// Domain: boundary-validation
#pragma once

#include <cstddef>
#include <optional>
#include <type_traits>
#include "byte_order.hpp"
#include "checked_size.hpp"

namespace lorica {
// Non-owning, read-only view. The caller must supply a live contiguous object
// of at least size bytes and retain it unchanged for the lifetime of the view.
class byte_view final {
public:
    [[nodiscard]] static constexpr std::optional<byte_view> make(
        const std::byte* data, std::size_t size, std::size_t maximum) noexcept {
        if (size > maximum || (data == nullptr && size != 0)) return std::nullopt;
        return byte_view(data, size);
    }

    // The first byte, for interfaces that take a pointer and a length (a digest, a
    // C++20 std::span). Null only for an empty view made from null. Accesses through
    // the pointer are not checked: stay below size().
    // @implements SPEC-LR-VIEW-READ
    [[nodiscard]] constexpr const std::byte* data() const noexcept { return data_; }
    [[nodiscard]] constexpr std::size_t size() const noexcept { return size_; }
    [[nodiscard]] constexpr std::optional<std::byte> at(std::size_t index) const noexcept {
        if (index >= size_) return std::nullopt;
        return data_[index];
    }
    [[nodiscard]] constexpr std::optional<byte_view> subview(
        std::size_t offset, std::size_t length) const noexcept {
        if (!contains_range(size_, offset, length)) return std::nullopt;
        // Even adding zero to a null pointer is avoided.
        return byte_view(offset == 0 ? data_ : data_ + offset, length);
    }

    // The unsigned integer stored in the sizeof(T) bytes at offset (from the start of
    // this view), in order. Empty, without reading, unless those bytes lie inside the
    // view; the range is compared without forming offset + sizeof(T), so a huge offset
    // cannot wrap around. T is an unsigned integer type other than bool and the
    // character types (std::uint8_t to std::uint64_t); other types do not take part in
    // overload resolution.
    // @implements SPEC-LR-VIEW-READ
    template<class T, std::enable_if_t<detail::is_byte_readable_v<T>, int> = 0>
    [[nodiscard]] constexpr std::optional<T> read(std::size_t offset, byte_order order) const noexcept {
        if (!contains_range(size_, offset, sizeof(T))) return std::nullopt;
        return detail::assemble_unsigned<T>(data_, offset, order);
    }
    template<class T, std::enable_if_t<detail::is_byte_readable_v<T>, int> = 0>
    [[nodiscard]] constexpr std::optional<T> read_big_endian(std::size_t offset) const noexcept {
        return read<T>(offset, byte_order::big_endian);
    }
    template<class T, std::enable_if_t<detail::is_byte_readable_v<T>, int> = 0>
    [[nodiscard]] constexpr std::optional<T> read_little_endian(std::size_t offset) const noexcept {
        return read<T>(offset, byte_order::little_endian);
    }

private:
    constexpr byte_view(const std::byte* data, std::size_t size) noexcept
        : data_(data), size_(size) {}
    const std::byte* data_;
    std::size_t size_;
};
} // namespace lorica
