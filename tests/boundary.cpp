// Domain: contract-verification
#include <lorica/byte_view.hpp>
#include <lorica/input_budget.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <type_traits>
#include <utility>

namespace {
// @implements SPEC-LR-VERIFY
void require(bool condition) { if (!condition) std::abort(); }

// A charge smaller than the budget: every dimension is subtracted, and adds up.
constexpr bool partial_charges() {
    lorica::input_budget budget({10, 3, 2, 4});
    if (!budget.consume(4, 1, 1)) return false;
    const auto left = budget.remaining();
    if (left.bytes != 6 || left.elements != 2 || left.allocations != 1 || left.depth != 4) return false;
    if (budget.consume(0, 3, 0) || budget.consume(0, 0, 2)) return false;
    return budget.consume(6, 2, 1) && !budget.consume(0, 1, 0) && !budget.consume(0, 0, 1);
}
static_assert(partial_charges());
// A copy would be a second budget that the request's charges never reach.
static_assert(!std::is_copy_constructible<lorica::input_budget>::value &&
              !std::is_copy_assignable<lorica::input_budget>::value);

// Exactly three bytes: in a constant expression a read past them does not compile,
// which is the "without reading backing memory" half of LR-VIEW-02.
constexpr std::byte exact[3]{std::byte{1}, std::byte{2}, std::byte{3}};
constexpr auto shorter = lorica::byte_view::make(exact, 2, 3);   // size < maximum
static_assert(shorter.value().size() == 2 && !shorter.value().at(2));
constexpr auto whole = lorica::byte_view::make(exact, 3, 3);
static_assert(!whole.value().at(3));
static_assert(!whole.value().subview(1, 3) && !whole.value().subview(2, 2));
constexpr auto head = whole.value().subview(0, 1);
static_assert(head.value().size() == 1 && !head.value().at(1));
static_assert(lorica::byte_view::make(nullptr, 0, 16).has_value());
static_assert(noexcept(lorica::byte_view::make(nullptr, 0, 0)));

// SPEC-LR-VIEW-READ. An integer read past the three bytes would read past the array,
// which does not compile in a constant expression: an empty result proves that
// nothing was read, as for at().
static_assert(!whole.value().read_big_endian<std::uint32_t>(0) &&
              !whole.value().read_little_endian<std::uint16_t>(2) &&
              !shorter.value().read_big_endian<std::uint16_t>(1));
static_assert(whole.value().read_big_endian<std::uint16_t>(1).value() == 0x0203 &&
              shorter.value().read_little_endian<std::uint16_t>(0).value() == 0x0201);
static_assert(whole.value().data() == exact && head.value().data() == exact);
static_assert(whole.value().subview(1, 2).value().data() == exact + 1);
static_assert(lorica::byte_view::make(nullptr, 0, 0).value().data() == nullptr);
static_assert(noexcept(std::declval<const lorica::byte_view&>().read<std::uint8_t>(0, lorica::byte_order::big_endian)) &&
              noexcept(std::declval<const lorica::byte_view&>().data()));

// Unsigned integer types only: bool, the character types, signed, cv-qualified and
// floating-point types do not take part in overload resolution.
template<class T, class = void>
struct view_reads : std::false_type {};
template<class T>
struct view_reads<T, std::void_t<decltype(std::declval<const lorica::byte_view&>().read_big_endian<T>(0)),
                                 decltype(std::declval<const lorica::byte_view&>().read_little_endian<T>(0)),
                                 decltype(std::declval<const lorica::byte_view&>().read<T>(
                                     0, lorica::byte_order::little_endian))>> : std::true_type {};
static_assert(view_reads<std::uint8_t>::value && view_reads<std::uint16_t>::value &&
              view_reads<std::uint32_t>::value && view_reads<std::uint64_t>::value &&
              view_reads<std::size_t>::value && view_reads<unsigned char>::value);
static_assert(!view_reads<bool>::value && !view_reads<char>::value && !view_reads<wchar_t>::value &&
              !view_reads<char16_t>::value && !view_reads<char32_t>::value &&
              !view_reads<std::int8_t>::value && !view_reads<int>::value &&
              !view_reads<std::int64_t>::value && !view_reads<const std::uint16_t>::value &&
              !view_reads<volatile std::uint32_t>::value && !view_reads<float>::value &&
              !view_reads<std::byte>::value);
#if defined(__cpp_char8_t)
static_assert(!view_reads<char8_t>::value);
#endif

// A TIFF header ("II", 42, IFD offset 8) followed by eight distinct bytes.
constexpr std::byte tiff[16]{std::byte{0x49}, std::byte{0x49}, std::byte{0x2A}, std::byte{0x00},
                             std::byte{0x08}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
                             std::byte{0x01}, std::byte{0x23}, std::byte{0x45}, std::byte{0x67},
                             std::byte{0x89}, std::byte{0xAB}, std::byte{0xCD}, std::byte{0xEF}};

// Every width in both orders, the run-time order, the exact end and huge offsets.
// @implements SPEC-LR-VERIFY
constexpr bool view_reads_values(const std::byte* bytes) {
    constexpr auto max = std::numeric_limits<std::size_t>::max();
    const auto made = lorica::byte_view::make(bytes, 16, 16);
    if (!made) return false;
    const lorica::byte_view view = *made;
    bool ok = view.data() == bytes;
    ok = ok && view.read_big_endian<std::uint8_t>(0).value() == 0x49 &&
         view.read_little_endian<std::uint8_t>(15).value() == 0xEF;
    ok = ok && view.read_little_endian<std::uint16_t>(2).value() == 42 &&
         view.read_big_endian<std::uint16_t>(2).value() == 0x2A00;
    ok = ok && view.read_little_endian<std::uint32_t>(4).value() == 8U &&
         view.read_big_endian<std::uint32_t>(4).value() == 0x08000000U;
    ok = ok && view.read_big_endian<std::uint64_t>(8).value() == 0x0123456789ABCDEFULL &&
         view.read_little_endian<std::uint64_t>(8).value() == 0xEFCDAB8967452301ULL;
    // Unaligned: offsets need no particular alignment.
    ok = ok && view.read_big_endian<std::uint32_t>(9).value() == 0x23456789U &&
         view.read_little_endian<std::uint16_t>(13).value() == 0xCDAB;
    // The order chosen at run time from the data, as a TIFF reader does.
    const auto mark = view.read_big_endian<std::uint16_t>(0);
    const auto order = mark == std::uint16_t{0x4949} ? lorica::byte_order::little_endian : lorica::byte_order::big_endian;
    ok = ok && view.read<std::uint16_t>(2, order).value() == 42 && view.read<std::uint32_t>(4, order).value() == 8U;
    // The last whole value fits; one byte further does not.
    ok = ok && view.read_big_endian<std::uint64_t>(8).has_value() && !view.read_big_endian<std::uint64_t>(9);
    ok = ok && view.read_little_endian<std::uint32_t>(12).has_value() && !view.read_little_endian<std::uint32_t>(13);
    ok = ok && view.read_big_endian<std::uint16_t>(14).has_value() && !view.read_big_endian<std::uint16_t>(15);
    ok = ok && !view.read_big_endian<std::uint8_t>(16) && !view.read_little_endian<std::uint8_t>(16);
    // offset + sizeof(T) would wrap around; the comparison never forms it.
    for (const std::size_t offset : {max, max - 1, max - 3, max - 7, max - 15}) {
        ok = ok && !view.read_big_endian<std::uint8_t>(offset) && !view.read_little_endian<std::uint16_t>(offset) &&
             !view.read_big_endian<std::uint32_t>(offset) && !view.read_little_endian<std::uint64_t>(offset);
    }
    // Offsets count from the start of the view, and its size bounds them, not the
    // bytes after it.
    const auto ifd = view.subview(8, 4);
    ok = ok && ifd && ifd->data() == bytes + 8 && ifd->read_big_endian<std::uint32_t>(0).value() == 0x01234567U;
    ok = ok && !ifd->read_big_endian<std::uint32_t>(1) && !ifd->read_big_endian<std::uint64_t>(0) &&
         ifd->read_big_endian<std::uint16_t>(2).value() == 0x4567;
    const auto tail = view.subview(16, 0);
    ok = ok && tail && tail->data() == bytes + 16 && !tail->read_big_endian<std::uint8_t>(0);
    const auto empty = lorica::byte_view::make(nullptr, 0, 0);
    ok = ok && empty && empty->data() == nullptr && !empty->read_big_endian<std::uint8_t>(0) &&
         !empty->read_little_endian<std::uint64_t>(0);
    return ok;
}
static_assert(view_reads_values(tiff));
}
// @implements SPEC-LR-VERIFY
int main() {
    constexpr auto max = std::numeric_limits<std::size_t>::max();
    static_assert(!lorica::checked_add(max, 1));
    static_assert(lorica::checked_add(max, 0).value() == max);
    static_assert(lorica::checked_add(2, 3).value() == 5 && lorica::checked_add(max - 1, 1).value() == max);
    static_assert(!lorica::checked_multiply(max, 2));
    static_assert(lorica::checked_multiply(max, 0).value() == 0);
    static_assert(lorica::checked_multiply(0, max).value() == 0 && lorica::checked_multiply(6, 7).value() == 42);
    static_assert(lorica::checked_multiply(max, 1).value() == max && !lorica::checked_multiply(max / 2 + 1, 2));
    static_assert(lorica::contains_range(max, max, 0));
    static_assert(!lorica::contains_range(max, max, 1));
    static_assert(!lorica::contains_range(0, max, 1));
    static_assert(lorica::contains_range(10, 4, 6) && !lorica::contains_range(10, 4, 7));

    lorica::input_budget budget({10, 3, 2, 4});
    require(!budget.consume(11, 1, 1));
    require(budget.remaining().bytes == 10 && budget.remaining().allocations == 2);
    require(!budget.consume(1, 4, 1));
    require(!budget.consume(1, 1, 3));
    require(budget.consume(10, 3, 2));
    require(!budget.consume(1, 0, 0));
    require(budget.consume(0, 0, 0));
    require(budget.permits_depth(4) && !budget.permits_depth(5));

    const std::array<std::byte, 3> data{std::byte{1}, std::byte{2}, std::byte{3}};
    require(!lorica::byte_view::make(nullptr, 1, 1));
    require(!lorica::byte_view::make(data.data(), 3, 2));
    const auto view = lorica::byte_view::make(data.data(), data.size(), 3).value();
    require(view.at(2).value() == std::byte{3});
    require(!view.at(3) && !view.at(max));
    require(!view.subview(1, max) && !view.subview(max, 0));
    require(view.subview(3, 0).value().size() == 0);
    require(view.subview(1, 2).value().at(1).value() == std::byte{3});
    const auto empty = lorica::byte_view::make(nullptr, 0, 0).value();
    require(empty.subview(0, 0).has_value() && !empty.at(0));

    // The offset reads again at run time. The TIFF bytes pass through a volatile
    // array first, so the optimizer cannot fold the reads into constants and the
    // compiled code path runs. byte_view indexes a raw pointer: contains_range
    // (LR-VIEW-03) is its only guard, and no hardened standard-library check applies
    // to each byte, unlike byte_reader, which indexes a span.
    require(view.data() == data.data() && view.read_big_endian<std::uint16_t>(1).value() == 0x0203);
    require(!view.read_little_endian<std::uint32_t>(0) && !view.read_big_endian<std::uint16_t>(max));
    volatile std::byte staged[sizeof(tiff)]{};
    for (std::size_t index = 0; index < sizeof(tiff); ++index) staged[index] = tiff[index];
    std::array<std::byte, sizeof(tiff)> copied{};
    for (std::size_t index = 0; index < copied.size(); ++index) copied[index] = staged[index];
    require(view_reads_values(copied.data()));
}
