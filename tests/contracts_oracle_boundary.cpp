// Lorica's C++17 boundary APIs under their own contracts (tests/oracle), used as
// the test oracle. Built with LORICA_CONTRACT_EVALUATION_SEMANTIC=enforce at C++17
// and C++23: every case is evaluated by test() and also called through the
// overlay, where a violation would abort. The same contracts are laid over
// deliberately defective implementations, which they must refuse.
#include "oracle/boundary_contracts.hpp"
#include "oracle/oracle_harness.hpp"
#include <array>
#include <cstddef>
#include <cstdio>
#include <tuple>
#include <vector>

namespace {
using lorica_oracle::charge;
using lorica_oracle::charge_outcome;
using lorica_oracle::size_max;
using lorica_oracle::size_t;
namespace message = lorica_oracle::message;
using backing_bytes = std::array<std::byte, 8>;

// ---- The implementations under test: Lorica's, called as a product would. ----

constexpr auto lorica_add = [](size_t left, size_t right) { return lorica::checked_add(left, right); };
constexpr auto lorica_multiply = [](size_t left, size_t right) {
    return lorica::checked_multiply(left, right);
};
constexpr auto lorica_contains = [](size_t capacity, size_t offset, size_t length) {
    return lorica::contains_range(capacity, offset, length);
};
constexpr auto lorica_make_view = [](const backing_bytes& backing, size_t declared, size_t maximum) {
    return lorica::byte_view::make(backing.data(), declared, maximum);
};
constexpr auto lorica_subview = [](const backing_bytes& backing, size_t declared, size_t offset,
                                   size_t length) {
    return lorica::byte_view::make(backing.data(), declared, declared).value().subview(offset, length);
};

// @implements SPEC-LR-CONTRACT-ORACLE
charge_outcome lorica_charge_twice(const lorica::budget_limits& limits, const charge& first,
                                   const charge& second) {
    lorica::input_budget budget(limits);
    const bool first_accepted = budget.consume(first.bytes, first.elements, first.allocations);
    const bool second_accepted = budget.consume(second.bytes, second.elements, second.allocations);
    return {first_accepted, second_accepted, budget.remaining()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool lorica_permits(const lorica::budget_limits& limits, size_t depth) {
    const lorica::input_budget budget(limits);
    return budget.permits_depth(depth);
}

// ---- Mutants: plausible defects of the same interfaces. ----

constexpr auto add_unchecked = [](size_t left, size_t right) -> std::optional<size_t> {
    return static_cast<size_t>(left + right);
};
constexpr auto add_saturating = [](size_t left, size_t right) -> std::optional<size_t> {
    return lorica::checked_add(left, right).value_or(size_max);
};
constexpr auto add_off_by_one = [](size_t left, size_t right) -> std::optional<size_t> {
    // Refuses a sum that lands exactly on SIZE_MAX.
    if (right >= size_max - left) return std::nullopt;
    return left + right;
};
constexpr auto multiply_by_wraparound = [](size_t left, size_t right) -> std::optional<size_t> {
    // "The product got smaller" is not an overflow test.
    const size_t product = static_cast<size_t>(left * right);
    if (left != 0 && right != 0 && (product < left || product < right)) return std::nullopt;
    return product;
};
constexpr auto contains_naive = [](size_t capacity, size_t offset, size_t length) {
    return static_cast<size_t>(offset + length) <= capacity; // wraps around
};
constexpr auto contains_refusing_end = [](size_t capacity, size_t offset, size_t length) {
    return offset < capacity && length <= capacity - offset; // an empty range at the end
};
constexpr auto make_view_unbounded = [](const backing_bytes& backing, size_t declared, size_t) {
    return lorica::byte_view::make(backing.data(), declared, size_max);
};
constexpr auto subview_from_start = [](const backing_bytes& backing, size_t declared, size_t offset,
                                       size_t length) -> std::optional<lorica::byte_view> {
    // Checks the range correctly but forgets to move to the offset.
    if (!lorica::contains_range(declared, offset, length)) return std::nullopt;
    return lorica::byte_view::make(backing.data(), length, length);
};

enum class defect { partial_charge, strict_limit, depth_drift };

// A budget with one defect, otherwise like lorica::input_budget.
// @implements SPEC-LR-CONTRACT-ORACLE
template <defect Defect>
class defective_budget final {
public:
    explicit defective_budget(lorica::budget_limits limits) : remaining_(limits) {}
    bool consume(size_t bytes, size_t elements, size_t allocations) {
        if constexpr (Defect == defect::partial_charge) {
            // Subtracts the dimensions that fit before noticing one that does not.
            bool accepted = true;
            if (bytes <= remaining_.bytes) remaining_.bytes -= bytes; else accepted = false;
            if (elements <= remaining_.elements) remaining_.elements -= elements; else accepted = false;
            if (allocations <= remaining_.allocations) remaining_.allocations -= allocations; else accepted = false;
            return accepted;
        } else {
            const bool fits = Defect == defect::strict_limit
                                  ? bytes < remaining_.bytes && elements < remaining_.elements &&
                                        allocations < remaining_.allocations
                                  : bytes <= remaining_.bytes && elements <= remaining_.elements &&
                                        allocations <= remaining_.allocations;
            if (!fits) return false;
            remaining_.bytes -= bytes;
            remaining_.elements -= elements;
            remaining_.allocations -= allocations;
            if (Defect == defect::depth_drift && remaining_.depth != 0) --remaining_.depth;
            return true;
        }
    }
    lorica::budget_limits remaining() const { return remaining_; }

private:
    lorica::budget_limits remaining_;
};

// @implements SPEC-LR-CONTRACT-ORACLE
template <defect Defect>
charge_outcome defective_charge_twice(const lorica::budget_limits& limits, const charge& first,
                                      const charge& second) {
    defective_budget<Defect> budget(limits);
    const bool first_accepted = budget.consume(first.bytes, first.elements, first.allocations);
    const bool second_accepted = budget.consume(second.bytes, second.elements, second.allocations);
    return {first_accepted, second_accepted, budget.remaining()};
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool permits_strictly(const lorica::budget_limits& limits, size_t depth) {
    return depth < limits.depth; // the configured depth itself refused
}

// ---- The contracts laid over each implementation. ----

constexpr auto add = lorica_oracle::with_checked_add_contract(LORICA_CONTRACT(lorica_add));
constexpr auto multiply = lorica_oracle::with_checked_multiply_contract(LORICA_CONTRACT(lorica_multiply));
constexpr auto contains = lorica_oracle::with_contains_range_contract(LORICA_CONTRACT(lorica_contains));

// LR-OVERLAY-07: the oracle also runs in constant evaluation, on the real
// implementation and on a mutant. Arguments are forwarded unchanged, so they are
// written as size_t (an int would convert inside the callable).
constexpr size_t zero = 0, one = 1, two = 2, three = 4 - 1, four = 4;
static_assert(add.test(two, three) && add.test(size_max, zero) && add.test(size_max, one));
static_assert(multiply.test(size_max, one) && multiply.test(size_max / 2 + 1, two));
static_assert(contains.test(size_max, size_max, zero) && contains.test(zero, size_max, one));
static_assert(lorica_oracle::with_checked_add_contract(LORICA_CONTRACT(add_unchecked))
                  .test(size_max, one)
                  .condition == message::sum_given_iff_fits);
static_assert(lorica_oracle::with_contains_range_contract(LORICA_CONTRACT(contains_naive))
                  .test(four, size_max, two)
                  .status == lorica::contracts::test_status::postcondition_failed);

// Boundary values of size_t: around zero, around the half-width (where products
// start to overflow), around SIZE_MAX / 2 and around SIZE_MAX.
constexpr size_t half_bits = size_t{1} << (std::numeric_limits<size_t>::digits / 2);
constexpr size_t edges[] = {0,         1,          2,           3,           7,        8,
                            9,         half_bits - 1, half_bits, half_bits + 1, size_max / 2,
                            size_max / 2 + 1, size_max - 1, size_max};

// @implements SPEC-LR-CONTRACT-ORACLE
bool arithmetic() {
    const auto two = lorica_oracle::pairs(edges);
    const auto three = lorica_oracle::triples(edges);
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    bool passed = holds("checked_add", add, two);
    passed &= holds("checked_multiply", multiply, two);
    passed &= holds("contains_range", contains, three);
    passed &= catches("mutant: add without overflow check",
                      lorica_oracle::with_checked_add_contract(LORICA_CONTRACT(add_unchecked)), two,
                      message::sum_given_iff_fits);
    passed &= catches("mutant: add saturating instead of empty",
                      lorica_oracle::with_checked_add_contract(LORICA_CONTRACT(add_saturating)), two,
                      message::sum_given_iff_fits);
    passed &= catches("mutant: add refusing SIZE_MAX",
                      lorica_oracle::with_checked_add_contract(LORICA_CONTRACT(add_off_by_one)), two,
                      message::sum_given_iff_fits);
    passed &= catches("mutant: multiply by wrap-around test",
                      lorica_oracle::with_checked_multiply_contract(LORICA_CONTRACT(multiply_by_wraparound)),
                      two, message::product_given_iff_fits);
    passed &= catches("mutant: range end that wraps",
                      lorica_oracle::with_contains_range_contract(LORICA_CONTRACT(contains_naive)), three,
                      message::range_iff_inside);
    passed &= catches("mutant: range refusing empty end",
                      lorica_oracle::with_contains_range_contract(LORICA_CONTRACT(contains_refusing_end)),
                      three, message::range_iff_inside);
    return passed;
}

// Distinct bytes, so a view taken from the wrong place is told apart.
const backing_bytes backing{std::byte{11}, std::byte{12}, std::byte{13}, std::byte{14},
                            std::byte{15}, std::byte{16}, std::byte{17}, std::byte{18}};

// @implements SPEC-LR-CONTRACT-ORACLE
bool views() {
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    const size_t maxima[] = {0, 1, 4, 7, 8, 9, size_max};
    const size_t positions[] = {0, 1, 2, 3, 7, 8, 9, size_max - 1, size_max};
    std::vector<std::tuple<backing_bytes, size_t, size_t>> make_cases;
    std::vector<std::tuple<backing_bytes, size_t, size_t, size_t>> subview_cases;
    for (size_t declared = 0; declared <= backing.size(); ++declared) {
        for (size_t maximum : maxima) make_cases.emplace_back(backing, declared, maximum);
        for (size_t offset : positions)
            for (size_t length : positions) subview_cases.emplace_back(backing, declared, offset, length);
    }
    // A size larger than the object is the caller's error, which the function
    // cannot see: the precondition refuses it and the callable is not called.
    const std::vector<std::tuple<backing_bytes, size_t, size_t>> oversized = {
        {backing, 9, size_max}, {backing, size_max, size_max}};

    const auto make = lorica_oracle::with_make_view_contract(LORICA_CONTRACT(lorica_make_view));
    const auto subview = lorica_oracle::with_subview_contract(LORICA_CONTRACT(lorica_subview));
    bool passed = holds("byte_view::make", make, make_cases);
    passed &= holds("byte_view::subview", subview, subview_cases);
    passed &= lorica_oracle::refuses("byte_view::make over a short object", make, oversized,
                                     message::declared_within_backing);
    passed &= catches("mutant: view ignoring its maximum",
                      lorica_oracle::with_make_view_contract(LORICA_CONTRACT(make_view_unbounded)),
                      make_cases, message::view_iff_allowed);
    passed &= catches("mutant: subview not moved to offset",
                      lorica_oracle::with_subview_contract(LORICA_CONTRACT(subview_from_start)),
                      subview_cases, message::subview_reads_backing);
    return passed;
}

// @implements SPEC-LR-CONTRACT-ORACLE
bool budgets() {
    using lorica_oracle::catches;
    using lorica_oracle::holds;
    const lorica::budget_limits limits[] = {{10, 3, 2, 4}, {0, 0, 0, 0}, {size_max, size_max, size_max, 1}};
    const size_t amounts[] = {0, 1, 3, 10, 11, size_max};
    std::vector<charge> charges;
    for (size_t bytes : amounts)
        for (size_t elements : amounts)
            for (size_t allocations : amounts) charges.push_back({bytes, elements, allocations});
    std::vector<std::tuple<lorica::budget_limits, charge, charge>> charge_cases;
    for (const auto& start : limits)
        for (const charge& first : charges)
            for (const charge& second : charges) charge_cases.emplace_back(start, first, second);
    std::vector<std::tuple<lorica::budget_limits, size_t>> depth_cases;
    for (const auto& start : limits)
        for (size_t depth : edges) depth_cases.emplace_back(start, depth);

    bool passed = holds("input_budget::consume (two charges)",
                        lorica_oracle::with_budget_contract(LORICA_CONTRACT(lorica_charge_twice)),
                        charge_cases);
    passed &= holds("input_budget::permits_depth",
                    lorica_oracle::with_depth_contract(LORICA_CONTRACT(lorica_permits)), depth_cases);
    passed &= catches("mutant: budget charging partially",
                      lorica_oracle::with_budget_contract(
                          LORICA_CONTRACT(defective_charge_twice<defect::partial_charge>)),
                      charge_cases, message::charge_subtracted_exactly);
    passed &= catches("mutant: budget refusing the exact rest",
                      lorica_oracle::with_budget_contract(
                          LORICA_CONTRACT(defective_charge_twice<defect::strict_limit>)),
                      charge_cases, message::charge_accepted_iff_covered);
    passed &= catches("mutant: budget lowering the depth",
                      lorica_oracle::with_budget_contract(
                          LORICA_CONTRACT(defective_charge_twice<defect::depth_drift>)),
                      charge_cases, message::depth_fixed);
    passed &= catches("mutant: depth limit exclusive",
                      lorica_oracle::with_depth_contract(LORICA_CONTRACT(permits_strictly)), depth_cases,
                      message::depth_permitted_iff_within);
    return passed;
}
} // namespace

// @implements SPEC-LR-CONTRACT-ORACLE
int main() {
    bool passed = arithmetic();
    passed &= views();
    passed &= budgets();
    std::printf("%s\n", passed ? "every contract held and every defect was caught" : "ORACLE FAILURE");
    return passed ? 0 : 1;
}
