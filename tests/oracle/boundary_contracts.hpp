#pragma once

// The contracts of Lorica's C++17 boundary APIs (checked_size.hpp, byte_view.hpp,
// input_budget.hpp), written once as overlays (SPEC-LR-CONTRACT-OVERLAY) and laid
// over any implementation of the same interface. None of these functions has a
// precondition on its input: bad input is rejected through an empty result, which
// is behaviour, so it is stated as a postcondition. The only preconditions are
// obligations of the caller that the function cannot check (the size of the
// object behind a pointer).
//
// Each condition is stated independently of the implementation's own test, so
// that a defect in the implementation is not repeated in its oracle:
//   - "the exact result fits" is decided by wrap-around, not by the subtraction
//     the implementation uses (unsigned arithmetic is modular, so it is defined);
//   - views are compared byte by byte with the object they were taken from;
//   - a budget is compared dimension by dimension with its starting limits.
#include <lorica/byte_view.hpp>
#include <lorica/checked_size.hpp>
#include <lorica/contract_overlay.hpp>
#include <lorica/input_budget.hpp>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>

namespace lorica_oracle {
using std::size_t;
inline constexpr size_t size_max = (std::numeric_limits<size_t>::max)();

// Condition messages. A test names the condition it expects to refuse a defect
// by the same object, so each message exists once.
namespace message {
inline constexpr char sum_given_iff_fits[] = "a sum is given exactly when the true sum fits size_t";
inline constexpr char sum_exact[] = "a given sum is the true sum";
inline constexpr char product_given_iff_fits[] =
    "a product is given exactly when the true product fits size_t";
inline constexpr char product_exact[] = "a given product is the true product";
inline constexpr char range_iff_inside[] =
    "a range is contained exactly when offset + length, computed exactly, is at most capacity";
inline constexpr char declared_within_backing[] = "the declared size does not exceed the backing object";
inline constexpr char view_iff_allowed[] =
    "a view is made exactly when the size is within the maximum";
inline constexpr char view_reads_backing[] =
    "a view reads the backing bytes inside its size and nothing outside it";
inline constexpr char subview_iff_inside[] =
    "a subview is made exactly when the range lies inside the view";
inline constexpr char subview_reads_backing[] =
    "a subview reads the backing bytes from its offset and nothing past its length";
inline constexpr char charge_accepted_iff_covered[] =
    "a charge is accepted exactly when every dimension is covered by what remains";
inline constexpr char charge_subtracted_exactly[] =
    "an accepted charge is subtracted in every dimension and a refused one changes nothing";
inline constexpr char depth_fixed[] = "the depth limit never changes";
inline constexpr char depth_permitted_iff_within[] =
    "a depth is permitted exactly when it is at most the configured depth";
} // namespace message

// checked_add(left, right) -> optional<size_t>
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_checked_add_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const std::optional<size_t>& sum, size_t left, size_t right) {
                  const bool wraps = static_cast<size_t>(left + right) < left;
                  return sum.has_value() == !wraps;
              },
              message::sum_given_iff_fits)
        .post([](const std::optional<size_t>& sum, size_t left, size_t right) {
                  return !sum || (*sum == static_cast<size_t>(left + right) && *sum >= left &&
                                  *sum >= right);
              },
              message::sum_exact);
}

// checked_multiply(left, right) -> optional<size_t>
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_checked_multiply_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const std::optional<size_t>& product, size_t left, size_t right) {
                  const size_t wrapped = static_cast<size_t>(left * right);
                  const bool fits = left == 0 || wrapped / left == right;
                  return product.has_value() == fits;
              },
              message::product_given_iff_fits)
        .post([](const std::optional<size_t>& product, size_t left, size_t right) {
                  return !product || *product == static_cast<size_t>(left * right);
              },
              message::product_exact);
}

// contains_range(capacity, offset, length) -> bool
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_contains_range_contract(Overlay overlay) {
    return std::move(overlay).post(
        [](bool contained, size_t capacity, size_t offset, size_t length) {
            const size_t end = static_cast<size_t>(offset + length);
            const bool end_exact = end >= offset; // no wrap-around
            return contained == (end_exact && end <= capacity);
        },
        message::range_iff_inside);
}

// The bytes a view stands for, for comparison with the object it was taken from.
// @implements SPEC-LR-CONTRACT-ORACLE
template <size_t N>
constexpr bool reads_exactly(const lorica::byte_view& view, const std::array<std::byte, N>& backing,
                             size_t from, size_t length) {
    if (view.size() != length) return false;
    for (size_t index = 0; index < length; ++index) {
        const std::optional<std::byte> each = view.at(index);
        if (!each || *each != backing[from + index]) return false;
    }
    return !view.at(length) && !view.at(size_max);
}

// make_view(backing, declared, maximum) -> optional<byte_view>, a view of the
// first `declared` bytes of `backing`, refused above `maximum`.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_make_view_contract(Overlay overlay) {
    return std::move(overlay)
        .pre([](const auto& backing, size_t declared, size_t) { return declared <= backing.size(); },
             message::declared_within_backing)
        .post([](const std::optional<lorica::byte_view>& view, const auto&, size_t declared,
                 size_t maximum) { return view.has_value() == (declared <= maximum); },
              message::view_iff_allowed)
        .post([](const std::optional<lorica::byte_view>& view, const auto& backing, size_t declared,
                 size_t) { return !view || reads_exactly(*view, backing, 0, declared); },
              message::view_reads_backing);
}

// subview_of(backing, declared, offset, length) -> optional<byte_view>, the
// subview of a view of the first `declared` bytes of `backing`.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_subview_contract(Overlay overlay) {
    return std::move(overlay)
        .pre([](const auto& backing, size_t declared, size_t, size_t) {
                 return declared <= backing.size();
             },
             message::declared_within_backing)
        .post([](const std::optional<lorica::byte_view>& part, const auto&, size_t declared,
                 size_t offset, size_t length) {
                  const size_t end = static_cast<size_t>(offset + length);
                  return part.has_value() == (end >= offset && end <= declared);
              },
              message::subview_iff_inside)
        .post([](const std::optional<lorica::byte_view>& part, const auto& backing, size_t,
                 size_t offset, size_t length) {
                  return !part || reads_exactly(*part, backing, offset, length);
              },
              message::subview_reads_backing);
}

// One charge against a budget.
struct charge final {
    size_t bytes;
    size_t elements;
    size_t allocations;
};

// What two charges in a row did to a fresh budget.
struct charge_outcome final {
    bool first_accepted;
    bool second_accepted;
    lorica::budget_limits left;
};

// @implements SPEC-LR-CONTRACT-ORACLE
constexpr bool covers(const lorica::budget_limits& remaining, const charge& each) {
    return each.bytes <= remaining.bytes && each.elements <= remaining.elements &&
           each.allocations <= remaining.allocations;
}

// @implements SPEC-LR-CONTRACT-ORACLE
constexpr lorica::budget_limits less(lorica::budget_limits remaining, const charge& each) {
    remaining.bytes -= each.bytes;
    remaining.elements -= each.elements;
    remaining.allocations -= each.allocations;
    return remaining;
}

// @implements SPEC-LR-CONTRACT-ORACLE
// The three charged dimensions; depth has a condition of its own.
constexpr bool same_charged(const lorica::budget_limits& left, const lorica::budget_limits& right) {
    return left.bytes == right.bytes && left.elements == right.elements &&
           left.allocations == right.allocations;
}

// charge_twice(limits, first, second) -> charge_outcome. The expected state is
// built from the limits and the charges alone, never from the budget under test.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_budget_contract(Overlay overlay) {
    return std::move(overlay)
        .post([](const charge_outcome& out, const lorica::budget_limits& limits, const charge& first,
                 const charge& second) {
                  const lorica::budget_limits after_first =
                      out.first_accepted ? less(limits, first) : limits;
                  return out.first_accepted == covers(limits, first) &&
                         out.second_accepted == covers(after_first, second);
              },
              message::charge_accepted_iff_covered)
        .post([](const charge_outcome& out, const lorica::budget_limits& limits, const charge& first,
                 const charge& second) {
                  lorica::budget_limits expected = limits;
                  if (out.first_accepted) expected = less(expected, first);
                  if (out.second_accepted) expected = less(expected, second);
                  return same_charged(out.left, expected);
              },
              message::charge_subtracted_exactly)
        .post([](const charge_outcome& out, const lorica::budget_limits& limits, const charge&,
                 const charge&) { return out.left.depth == limits.depth; },
              message::depth_fixed);
}

// permits_depth(limits, depth) -> bool
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay>
constexpr auto with_depth_contract(Overlay overlay) {
    return std::move(overlay).post(
        [](bool permitted, const lorica::budget_limits& limits, size_t depth) {
            return permitted == (depth <= limits.depth);
        },
        message::depth_permitted_iff_within);
}
} // namespace lorica_oracle
