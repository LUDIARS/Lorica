// Lorica's C++20 checked APIs under their own contracts (tests/oracle), used as
// the test oracle. Built with LORICA_CONTRACT_EVALUATION_SEMANTIC=enforce at C++20
// and C++23: every case is evaluated by test() and also called through the
// overlay, where a violation would abort. The same contracts are laid over
// deliberately defective implementations, which they must refuse.
#include "oracle/checked_contracts.hpp"
#include "oracle/oracle_harness.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string_view>
#include <tuple>
#include <vector>

namespace {
using lorica_oracle::operation;
using lorica_oracle::byte_buffer;
using lorica_oracle::read_outcome;
using lorica_oracle::text_outcome;
namespace message = lorica_oracle::message;
using field = std::span<const std::byte>;

// ---- Lorica's implementations, called as a product would. ----

constexpr auto lorica_add = []<class T>(T left, T right) { return lorica::checked_add(left, right); };
constexpr auto lorica_subtract = []<class T>(T left, T right) { return lorica::checked_subtract(left, right); };
constexpr auto lorica_multiply = []<class T>(T left, T right) { return lorica::checked_multiply(left, right); };
constexpr auto lorica_divide = []<class T>(T left, T right) { return lorica::checked_divide(left, right); };
constexpr auto lorica_saturating_add = []<class T>(T left, T right) {
    return lorica::saturating_add(left, right);
};
constexpr auto lorica_saturating_subtract = []<class T>(T left, T right) {
    return lorica::saturating_subtract(left, right);
};
constexpr auto lorica_saturating_multiply = []<class T>(T left, T right) {
    return lorica::saturating_multiply(left, right);
};

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order>
read_outcome<T> lorica_read(const byte_buffer& bytes, std::size_t size, std::size_t start) {
    lorica::byte_reader reader(std::span<const std::byte>(bytes.data(), size));
    static_cast<void>(reader.skip(start));
    const std::optional<T> value = reader.read<T, Order>();
    return {value, reader.offset()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class Length, std::endian Order>
read_outcome<field> lorica_field(const byte_buffer& bytes, std::size_t size, std::size_t start) {
    lorica::byte_reader reader(std::span<const std::byte>(bytes.data(), size));
    static_cast<void>(reader.skip(start));
    const std::optional<field> value = reader.read_prefixed<Length, Order>();
    return {value, reader.offset()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
text_outcome<N> lorica_copy(std::array<char, N> destination, std::string_view source) {
    const std::optional<std::size_t> length = lorica::copy_string(destination, source);
    return {length, destination};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
text_outcome<N> lorica_append(std::array<char, N> destination, std::string_view source) {
    const std::optional<std::size_t> length = lorica::append_string(destination, source);
    return {length, destination};
}

// ---- Mutants: plausible defects of the same interfaces. ----

constexpr auto add_forgetting_negative = []<class T>(T left, T right) -> std::optional<T> {
    // Tests only the positive overflow; MIN + -1 is wrongly accepted.
    // The sum wraps (in the unsigned type, so the defect stays defined behaviour).
    if (right > 0 && left > (std::numeric_limits<T>::max)() - right) return std::nullopt;
    using U = std::make_unsigned_t<T>;
    return static_cast<T>(static_cast<U>(static_cast<U>(left) + static_cast<U>(right)));
};
constexpr auto subtract_refusing_zero = []<class T>(T left, T right) -> std::optional<T> {
    if (left <= right) return std::nullopt; // x - x is refused
    return static_cast<T>(left - right);
};
constexpr auto divide_forgetting_minimum = []<class T>(T left, T right) -> std::optional<T> {
    // MIN / -1 is not tested. For 8-bit operands the division happens in int, so
    // the defect wraps instead of trapping; only those operands are given to it.
    static_assert(sizeof(T) < sizeof(int));
    if (right == 0) return std::nullopt;
    return static_cast<T>(left / right);
};
constexpr auto saturating_multiply_upward = []<class T>(T left, T right) -> T {
    return lorica::checked_multiply<>(left, right).value_or((std::numeric_limits<T>::max)());
};
constexpr auto narrow_forgetting_negative = [](std::int32_t value) -> std::optional<std::uint8_t> {
    if (value > 255) return std::nullopt; // -1 wrongly becomes 255
    return static_cast<std::uint8_t>(value);
};
constexpr auto saturate_upward_only = [](std::int32_t value) -> std::int8_t {
    return value > 127 ? std::int8_t{127} : static_cast<std::int8_t>(value);
};

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order>
read_outcome<T> read_in_host_order(const byte_buffer& bytes, std::size_t size, std::size_t start) {
    // Reinterprets the bytes in the other order: the classic portability defect.
    constexpr std::endian other = Order == std::endian::big ? std::endian::little : std::endian::big;
    return lorica_read<T, other>(bytes, size, start);
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order>
read_outcome<T> read_draining_on_failure(const byte_buffer& bytes, std::size_t size, std::size_t start) {
    lorica::byte_reader reader(std::span<const std::byte>(bytes.data(), size));
    static_cast<void>(reader.skip(start));
    const std::optional<T> value = reader.read<T, Order>();
    if (!value) static_cast<void>(reader.skip(reader.remaining())); // consumes the tail it refused
    return {value, reader.offset()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class Length, std::endian Order>
read_outcome<field> field_keeping_length(const byte_buffer& bytes, std::size_t size, std::size_t start) {
    // Reads the length, then the body, without giving the length back on failure.
    lorica::byte_reader reader(std::span<const std::byte>(bytes.data(), size));
    static_cast<void>(reader.skip(start));
    const std::optional<Length> length = reader.read<Length, Order>();
    const std::optional<std::size_t> count = length ? lorica::narrow<std::size_t>(*length) : std::nullopt;
    const std::optional<field> value = count ? reader.take(*count) : std::nullopt;
    return {value, reader.offset()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
text_outcome<N> copy_truncating(std::array<char, N> destination, std::string_view source) {
    // strlcpy-like: copies what fits and reports the cut-off text as complete.
    if (N == 0) return {std::nullopt, destination};
    const std::size_t length = std::min(source.size(), N - 1);
    std::copy_n(source.begin(), length, destination.begin());
    destination[length] = '\0';
    return {length, destination};
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
text_outcome<N> copy_leaving_old_text(std::array<char, N> destination, std::string_view source) {
    // Refuses correctly but leaves the earlier string in place.
    if (N == 0 || source.size() >= N || lorica_oracle::holds_terminator(source)) return {std::nullopt, destination};
    return lorica_copy(destination, source);
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
text_outcome<N> append_overwriting(std::array<char, N> destination, std::string_view source) {
    return lorica_copy(destination, source); // forgets the string already there
}

// ---- Cases ----

// Boundary values of an integer type: its extremes, around zero, around half its
// width (where products start to overflow) and around half its range.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
std::vector<T> edges_of() {
    using limits = std::numeric_limits<T>;
    std::vector<T> out;
    if constexpr (sizeof(T) == 1) {
        for (int value = (limits::min)(); value <= (limits::max)(); ++value) out.push_back(static_cast<T>(value));
        return out;
    } else {
        const T half_width = static_cast<T>(T{1} << (limits::digits / 2));
        out = {(limits::min)(),  static_cast<T>((limits::min)() + 1), static_cast<T>((limits::min)() / 2),
               T{0},             T{1},                                T{2},
               T{3},             static_cast<T>(half_width - 1),      half_width,
               static_cast<T>(half_width + 1), static_cast<T>((limits::max)() / 2),
               static_cast<T>((limits::max)() / 2 + 1), static_cast<T>((limits::max)() - 1), (limits::max)()};
        if constexpr (std::is_signed_v<T>) {
            for (T value : {T{-1}, T{-2}, T{-3}, static_cast<T>(-half_width), static_cast<T>(1 - half_width)})
                out.push_back(value);
        }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
std::vector<std::tuple<T, T>> pairs_of(const std::vector<T>& values) {
    std::vector<std::tuple<T, T>> out;
    out.reserve(values.size() * values.size());
    for (T left : values)
        for (T right : values) out.emplace_back(left, right);
    return out;
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
std::vector<std::tuple<T>> singles_of(const std::vector<T>& values) {
    std::vector<std::tuple<T>> out;
    for (T value : values) out.emplace_back(value);
    return out;
}

// Every integer operation on one operand type, against the exact result.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class T>
bool integers(const char* type) {
    if constexpr (!lorica_oracle::exactly_checkable<T>) {
        std::printf("%-40s not run: the compiler has no 128-bit integer\n", type);
        return true;
    } else {
        using lorica_oracle::holds;
        using lorica_oracle::with_checked_contract;
        using lorica_oracle::with_saturating_contract;
        const auto cases = pairs_of(edges_of<T>());
        char name[64];
        const auto label = [&](const char* function) {
            std::snprintf(name, sizeof name, "%s<%s>", function, type);
            return name;
        };
        bool passed = holds(label("checked_add"), with_checked_contract<operation::add>(LORICA_CONTRACT(lorica_add)), cases);
        passed &= holds(label("checked_subtract"),
                        with_checked_contract<operation::subtract>(LORICA_CONTRACT(lorica_subtract)), cases);
        passed &= holds(label("checked_multiply"),
                        with_checked_contract<operation::multiply>(LORICA_CONTRACT(lorica_multiply)), cases);
        passed &= holds(label("checked_divide"),
                        with_checked_contract<operation::divide>(LORICA_CONTRACT(lorica_divide)), cases);
        passed &= holds(label("saturating_add"),
                        with_saturating_contract<operation::add>(LORICA_CONTRACT(lorica_saturating_add)), cases);
        passed &= holds(label("saturating_subtract"),
                        with_saturating_contract<operation::subtract>(LORICA_CONTRACT(lorica_saturating_subtract)),
                        cases);
        passed &= holds(label("saturating_multiply"),
                        with_saturating_contract<operation::multiply>(LORICA_CONTRACT(lorica_saturating_multiply)),
                        cases);
        return passed;
    }
}

// LR-OVERLAY-07: the oracle also runs in constant evaluation.
static_assert(lorica_oracle::with_checked_contract<operation::add>(LORICA_CONTRACT(lorica_add))
                  .test(std::int8_t{127}, std::int8_t{1}));
static_assert(lorica_oracle::with_checked_contract<operation::divide>(LORICA_CONTRACT(lorica_divide))
                  .test(std::int8_t{-128}, std::int8_t{-1}));
static_assert(lorica_oracle::with_checked_contract<operation::add>(LORICA_CONTRACT(add_forgetting_negative))
                  .test(std::int8_t{-128}, std::int8_t{-1})
                  .condition == message::result_given_iff_exact_fits);

// @implements SPEC-LR-CONTRACT-ORACLE
bool conversions() {
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    using lorica_oracle::with_narrow_contract;
    using lorica_oracle::with_saturate_cast_contract;
    std::vector<std::int32_t> int32_values = edges_of<std::int32_t>();
    for (std::int32_t value : {-129, -128, -1, 127, 128, 255, 256, 65535, 65536}) int32_values.push_back(value);
    const auto from_int32 = singles_of(int32_values);
    const auto from_uint64 = singles_of(edges_of<std::uint64_t>());
    const auto from_int64 = singles_of(edges_of<std::int64_t>());

    bool passed = holds("narrow<uint8_t>(int32_t)",
                        with_narrow_contract<std::uint8_t>(
                            LORICA_CONTRACT([](std::int32_t v) { return lorica::narrow<std::uint8_t>(v); })),
                        from_int32);
    passed &= holds("narrow<int8_t>(int32_t)",
                    with_narrow_contract<std::int8_t>(
                        LORICA_CONTRACT([](std::int32_t v) { return lorica::narrow<std::int8_t>(v); })),
                    from_int32);
    passed &= holds("narrow<uint32_t>(int32_t)",
                    with_narrow_contract<std::uint32_t>(
                        LORICA_CONTRACT([](std::int32_t v) { return lorica::narrow<std::uint32_t>(v); })),
                    from_int32);
    passed &= holds("narrow<int64_t>(uint64_t)",
                    with_narrow_contract<std::int64_t>(
                        LORICA_CONTRACT([](std::uint64_t v) { return lorica::narrow<std::int64_t>(v); })),
                    from_uint64);
    passed &= holds("narrow<uint64_t>(int64_t)",
                    with_narrow_contract<std::uint64_t>(
                        LORICA_CONTRACT([](std::int64_t v) { return lorica::narrow<std::uint64_t>(v); })),
                    from_int64);
    passed &= holds("saturate_cast<int8_t>(int32_t)",
                    with_saturate_cast_contract<std::int8_t>(
                        LORICA_CONTRACT([](std::int32_t v) { return lorica::saturate_cast<std::int8_t>(v); })),
                    from_int32);
    passed &= holds("saturate_cast<uint16_t>(int64_t)",
                    with_saturate_cast_contract<std::uint16_t>(
                        LORICA_CONTRACT([](std::int64_t v) { return lorica::saturate_cast<std::uint16_t>(v); })),
                    from_int64);
    passed &= catches("mutant: narrow forgetting negatives",
                      with_narrow_contract<std::uint8_t>(LORICA_CONTRACT(narrow_forgetting_negative)), from_int32,
                      message::narrowed_given_iff_fits);
    passed &= catches("mutant: saturate_cast upward only",
                      with_saturate_cast_contract<std::int8_t>(LORICA_CONTRACT(saturate_upward_only)), from_int32,
                      message::saturated_is_clamped);
    return passed;
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool integer_mutants() {
    using lorica_oracle::catches;
    using lorica_oracle::with_checked_contract;
    const auto int8_cases = pairs_of(edges_of<std::int8_t>());
    const auto uint8_cases = pairs_of(edges_of<std::uint8_t>());
    const auto int32_cases = pairs_of(edges_of<std::int32_t>());
    bool passed = catches("mutant: add forgetting negative (int8)",
                          with_checked_contract<operation::add>(LORICA_CONTRACT(add_forgetting_negative)),
                          int8_cases, message::result_given_iff_exact_fits);
    passed &= catches("mutant: add forgetting negative (int32)",
                      with_checked_contract<operation::add>(LORICA_CONTRACT(add_forgetting_negative)), int32_cases,
                      message::result_given_iff_exact_fits);
    passed &= catches("mutant: subtract refusing zero (uint8)",
                      with_checked_contract<operation::subtract>(LORICA_CONTRACT(subtract_refusing_zero)),
                      uint8_cases, message::result_given_iff_exact_fits);
    passed &= catches("mutant: divide forgetting MIN/-1 (int8)",
                      with_checked_contract<operation::divide>(LORICA_CONTRACT(divide_forgetting_minimum)),
                      int8_cases, message::result_given_iff_exact_fits);
    passed &= catches("mutant: saturating multiply upward (int8)",
                      lorica_oracle::with_saturating_contract<operation::multiply>(
                          LORICA_CONTRACT(saturating_multiply_upward)),
                      int8_cases, message::saturated_is_clamped);
    return passed;
}

// Lengths that fit, an empty field, a length past the end, a negative 8-bit
// length, and bytes that differ in each position so that byte order matters.
constexpr byte_buffer reader_bytes{std::byte{0x00}, std::byte{0x02}, std::byte{0xAA}, std::byte{0xBB},
                                   std::byte{0x00}, std::byte{0x00}, std::byte{0xFF}, std::byte{0x80},
                                   std::byte{0x00}, std::byte{0x01}};

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::endian Order, class Cases>
bool read_holds(const char* name, const Cases& cases) {
    return lorica_oracle::holds(
        name, lorica_oracle::with_read_contract<T, Order>(LORICA_CONTRACT(lorica_read<T, Order>)), cases);
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool reader() {
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    using lorica_oracle::with_field_contract;
    using lorica_oracle::with_read_contract;
    using std::endian;
    std::vector<std::tuple<byte_buffer, std::size_t, std::size_t>> cases;
    for (std::size_t size = 0; size <= reader_bytes.size(); ++size)
        for (std::size_t start = 0; start <= size; ++start) cases.emplace_back(reader_bytes, size, start);
    const std::vector<std::tuple<byte_buffer, std::size_t, std::size_t>> outside = {
        {reader_bytes, 11, 0}, {reader_bytes, 4, 5}};

    bool passed = read_holds<std::uint8_t, endian::big>("read<uint8_t, big>", cases);
    passed &= read_holds<std::int16_t, endian::big>("read<int16_t, big>", cases);
    passed &= read_holds<std::uint16_t, endian::little>("read<uint16_t, little>", cases);
    passed &= read_holds<std::int32_t, endian::big>("read<int32_t, big>", cases);
    passed &= read_holds<std::uint32_t, endian::little>("read<uint32_t, little>", cases);
    passed &= read_holds<std::int64_t, endian::little>("read<int64_t, little>", cases);
    passed &= read_holds<std::uint64_t, endian::big>("read<uint64_t, big>", cases);
    passed &= holds("read_prefixed<uint16_t, big>",
                    with_field_contract<std::uint16_t, endian::big>(
                        LORICA_CONTRACT(lorica_field<std::uint16_t, endian::big>)),
                    cases);
    passed &= holds("read_prefixed<int8_t, big>",
                    with_field_contract<std::int8_t, endian::big>(
                        LORICA_CONTRACT(lorica_field<std::int8_t, endian::big>)),
                    cases);
    passed &= holds("read_prefixed<uint32_t, little>",
                    with_field_contract<std::uint32_t, endian::little>(
                        LORICA_CONTRACT(lorica_field<std::uint32_t, endian::little>)),
                    cases);
    passed &= lorica_oracle::refuses(
        "byte_reader outside its buffer",
        with_read_contract<std::uint16_t, endian::big>(LORICA_CONTRACT(lorica_read<std::uint16_t, endian::big>)),
        outside, message::read_inside_buffer);
    passed &= catches("mutant: read in the other byte order",
                      with_read_contract<std::uint32_t, endian::big>(
                          LORICA_CONTRACT(read_in_host_order<std::uint32_t, endian::big>)),
                      cases, message::read_value_in_order);
    passed &= catches("mutant: read draining on failure",
                      with_read_contract<std::uint16_t, endian::little>(
                          LORICA_CONTRACT(read_draining_on_failure<std::uint16_t, endian::little>)),
                      cases, message::read_consumes_exactly);
    passed &= catches("mutant: field keeping its length",
                      with_field_contract<std::uint16_t, endian::big>(
                          LORICA_CONTRACT(field_keeping_length<std::uint16_t, endian::big>)),
                      cases, message::read_consumes_exactly);
    return passed;
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <std::size_t N>
std::vector<std::tuple<std::array<char, N>, std::string_view>> text_cases(
    std::initializer_list<std::array<char, N>> destinations) {
    using namespace std::string_view_literals;
    const std::string_view sources[] = {""sv, "a"sv, "ab"sv, "abcd"sv, "abcde"sv, "abcdef"sv, "ab\0c"sv, "\0"sv};
    std::vector<std::tuple<std::array<char, N>, std::string_view>> out;
    for (const auto& destination : destinations)
        for (std::string_view source : sources) out.emplace_back(destination, source);
    return out;
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool text() {
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    using lorica_oracle::with_text_contract;
    // No terminator, a short string with old characters after it, all zero, full.
    const auto six = text_cases<6>({{'x', 'x', 'x', 'x', 'x', 'x'},
                                    {'a', 'b', '\0', 'y', 'y', 'y'},
                                    {'\0', '\0', '\0', '\0', '\0', '\0'},
                                    {'a', 'b', 'c', 'd', 'e', '\0'}});
    const auto one = text_cases<1>({{'x'}, {'\0'}});

    bool passed = holds("copy_string<char[6]>", with_text_contract<false>(LORICA_CONTRACT(lorica_copy<6>)), six);
    passed &= holds("copy_string<char[1]>", with_text_contract<false>(LORICA_CONTRACT(lorica_copy<1>)), one);
    passed &= holds("append_string<char[6]>", with_text_contract<true>(LORICA_CONTRACT(lorica_append<6>)), six);
    passed &= holds("append_string<char[1]>", with_text_contract<true>(LORICA_CONTRACT(lorica_append<1>)), one);
    passed &= catches("mutant: copy truncating (strlcpy-like)",
                      with_text_contract<false>(LORICA_CONTRACT(copy_truncating<6>)), six,
                      message::text_given_iff_fits);
    passed &= catches("mutant: refused copy keeping old text",
                      with_text_contract<false>(LORICA_CONTRACT(copy_leaving_old_text<6>)), six,
                      message::refused_text_empty);
    passed &= catches("mutant: append overwriting",
                      with_text_contract<true>(LORICA_CONTRACT(append_overwriting<6>)), six,
                      message::text_written_exactly);
    return passed;
}
} // namespace

// @implements SPEC-LR-CONTRACT-ORACLE
int main() {
    bool passed = integers<std::int8_t>("int8_t");
    passed &= integers<std::uint8_t>("uint8_t");
    passed &= integers<std::int16_t>("int16_t");
    passed &= integers<std::uint16_t>("uint16_t");
    passed &= integers<std::int32_t>("int32_t");
    passed &= integers<std::uint32_t>("uint32_t");
    passed &= integers<std::int64_t>("int64_t");
    passed &= integers<std::uint64_t>("uint64_t");
    passed &= integer_mutants();
    passed &= conversions();
    passed &= reader();
    passed &= text();
    std::printf("%s\n", passed ? "every contract held and every defect was caught" : "ORACLE FAILURE");
    return passed ? 0 : 1;
}
