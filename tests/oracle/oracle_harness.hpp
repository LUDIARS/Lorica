#pragma once

// Drives an overlay's conditions as a test oracle (LR-OVERLAY-06) over a set of
// argument tuples. Two verdicts matter:
//   - Lorica's own implementation must satisfy the contract for every case, both
//     through test() and through a call made with the translation unit's
//     evaluation semantic (enforce in these tests: a violation would abort).
//   - A deliberately defective implementation (a mutant) laid under the same
//     contract must be refused for at least one case; otherwise the contract has
//     no teeth for that defect.
#include <lorica/contract_overlay.hpp>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <tuple>
#include <utility>
#include <vector>

namespace lorica_oracle {

struct tally final {
    std::size_t cases = 0;
    std::size_t satisfied = 0;
    std::size_t precondition_failed = 0;
    std::size_t postcondition_failed = 0;
    // The message of the first condition that did not hold, and its case number.
    const char* first_condition = nullptr;
    std::size_t first_case = 0;
    // Cases refused by the condition the caller expected, and the first of them.
    std::size_t expected_refusals = 0;
    std::size_t first_expected_case = 0;
};

// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay, class Cases>
tally evaluate(const Overlay& overlay, const Cases& cases, const char* expected = nullptr) {
    tally result;
    for (const auto& arguments : cases) {
        const lorica::contracts::test_result outcome = std::apply(
            [&](const auto&... each) { return overlay.test(each...); }, arguments);
        switch (outcome.status) {
        case lorica::contracts::test_status::satisfied: ++result.satisfied; break;
        case lorica::contracts::test_status::precondition_failed: ++result.precondition_failed; break;
        case lorica::contracts::test_status::postcondition_failed: ++result.postcondition_failed; break;
        }
        if (outcome.condition != nullptr && result.first_condition == nullptr) {
            result.first_condition = outcome.condition;
            result.first_case = result.cases;
        }
        if (expected != nullptr && outcome.condition == expected) {
            if (result.expected_refusals == 0) result.first_expected_case = result.cases;
            ++result.expected_refusals;
        }
        ++result.cases;
    }
    return result;
}

// Fails the run unless every case satisfies the contract. When they all do, each
// case is then also called through the overlay itself, so the conditions run as
// contract assertions under the build's semantic exactly as they would in a
// product (under enforce a violation there aborts). The report comes first, so a
// broken contract is named before anything can stop the run.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay, class Cases>
bool holds(const char* name, const Overlay& overlay, const Cases& cases) {
    const tally result = evaluate(overlay, cases);
    const bool passed = result.cases != 0 && result.satisfied == result.cases;
    std::printf("%-40s %5zu cases: %s", name, result.cases, passed ? "contract holds" : "CONTRACT BROKEN");
    if (!passed && result.first_condition != nullptr) {
        std::printf(" (case %zu: %s)", result.first_case, result.first_condition);
    }
    std::printf("\n");
    std::fflush(stdout);
    if (passed) {
        for (const auto& arguments : cases) {
            std::apply([&](const auto&... each) { static_cast<void>(overlay(each...)); }, arguments);
        }
    }
    return passed;
}

// Fails the run unless the contract refuses the mutant by the expected condition
// for at least one case. Conditions are compared by object, not by text: each
// message exists once (namespace message of the contract headers).
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay, class Cases>
bool catches(const char* name, const Overlay& overlay, const Cases& cases, const char* expected) {
    const tally result = evaluate(overlay, cases, expected);
    const std::size_t refused = result.postcondition_failed + result.precondition_failed;
    const bool caught = result.expected_refusals != 0;
    std::printf("%-40s %5zu cases: %s", name, result.cases,
                caught ? "defect caught" : (refused != 0 ? "CAUGHT BY ANOTHER CONDITION ONLY" : "DEFECT MISSED"));
    if (caught) {
        std::printf(" (%zu of %zu refused by it, first at case %zu: %s)", result.expected_refusals,
                    refused, result.first_expected_case, expected);
    } else if (refused != 0) {
        std::printf(" (expected: %s; first refusal at case %zu: %s)", expected, result.first_case,
                    result.first_condition);
    }
    std::printf("\n");
    std::fflush(stdout);
    return caught;
}

// Counts how many cases a precondition refused; such cases are never called.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class Overlay, class Cases>
bool refuses(const char* name, const Overlay& overlay, const Cases& cases, const char* expected) {
    const tally result = evaluate(overlay, cases, expected);
    const bool passed = result.cases != 0 && result.precondition_failed == result.cases &&
                        result.expected_refusals == result.cases;
    std::printf("%-40s %5zu cases: %s\n", name, result.cases,
                passed ? "refused by precondition" : "NOT REFUSED AS EXPECTED");
    std::fflush(stdout);
    return passed;
}

// Every ordered pair, and every ordered triple, drawn from one list of values.
// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::size_t N>
std::vector<std::tuple<T, T>> pairs(const T (&values)[N]) {
    std::vector<std::tuple<T, T>> out;
    out.reserve(N * N);
    for (const T& left : values)
        for (const T& right : values) out.emplace_back(left, right);
    return out;
}

// @implements SPEC-LR-CONTRACT-ORACLE
template <class T, std::size_t N>
std::vector<std::tuple<T, T, T>> triples(const T (&values)[N]) {
    std::vector<std::tuple<T, T, T>> out;
    out.reserve(N * N * N);
    for (const T& first : values)
        for (const T& second : values)
            for (const T& third : values) out.emplace_back(first, second, third);
    return out;
}
} // namespace lorica_oracle
