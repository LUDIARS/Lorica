---
task: lorica-contract-oracle
project: Lr
kind: verification
created: 2026-12-13
memory_links: []
---

# Lorica's own APIs under contract, as their test oracle

Human instruction (2026-12-13): build contract implementations around Lorica and
write tests that use them. Implement SPEC-LR-CONTRACT-ORACLE in
spec/feature/contracts.md with the existing overlay (SPEC-LR-CONTRACT-OVERLAY).
Acceptance: the contracts of the C++17 boundary APIs and the C++20 checked APIs
are written once under `tests/oracle/`; rejected input is a postcondition and a
precondition only states what the caller owes; conditions do not repeat the
implementation's own tests; Lorica's implementation satisfies them on every case
through `test` and through the overlay under `enforce`; each deliberately
defective implementation is refused by the condition naming its defect; C++17,
C++20 and C++23 builds registered with CTest.
Not included: `format_into`, a public contracts header, proofs beyond the listed
cases.

Executed (2026-12-13, Linux x86-64, GCC 13.3 and Clang 18.1, CMake 3.28, Ninja,
Release, `-DLORICA_BUILD_TESTS=ON -DLORICA_BUILD_EXAMPLES=ON`): the full suite
builds and passes (145 of 145 tests), including the four `lorica.contracts.oracle_*`
tests with hardened targets; both sources also built directly with `-Wall -Wextra -Wpedantic
-Wconversion -Wsign-conversion -Werror` by GCC and Clang at C++17/23 and C++20/23
and pass. Two edits to a copy of the library headers were refused: `checked_add`
refusing a sum equal to `SIZE_MAX` stops the build at a `static_assert`; a refused
`read_prefixed` that keeps its length and an `input_budget` charging a refused
charge partially each fail the run with the broken condition named.
Not executed: MSVC (no 128-bit integer there: the 64-bit arithmetic sweeps report
"not run").
