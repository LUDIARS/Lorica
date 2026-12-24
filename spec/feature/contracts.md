# Runtime contracts (C++26 contract emulation) {#SPEC-LR-CONTRACTS}

Human instruction (neco, 2026-11-10): implement the standard contract model as a
library ahead of compiler support. Contracts are C++26 (P2900, adopted 2025-02),
not C++23; this component tracks P2900 and works from C++17 upward.

Purpose: the Rust analogue of `assert!`/`debug_assert!` + `panic`. A contract states an
invariant of a correct program. A violation is a bug, never expected hostile input:
reject input through ordinary error paths (`Lorica::boundary`, `optional`/`expected`)
and do not encode input validation as a contract, because `ignore` removes it.

## API (`Lorica::contracts`, `<lorica/contracts.hpp>`)

| Macro | P2900 equivalent | Notes |
| --- | --- | --- |
| `LORICA_PRE(pred)` | `pre(pred)` | First statement of the body |
| `LORICA_POST(pred)` | `post(pred)` | Scope guard; checked on normal exit only; not constexpr |
| `return LORICA_POST_RETURN(expr, r, pred);` | `post(r: pred)` | Passes an lvalue on as one, an rvalue by value; constexpr |
| `LORICA_CONTRACT_ASSERT(pred)` | `contract_assert(pred)` | |

Each macro takes one condition: a second argument, such as a message, does not
compile (the predicate text is the message).

`<lorica/contract_violation.hpp>` mirrors `<contracts>`: `assertion_kind`,
`evaluation_semantic`, `detection_mode`, non-copyable `contract_violation` (`kind`,
`semantic`, `mode`, `comment` = predicate text, `location`, `evaluation_exception`,
`is_terminating`), `invoke_default_contract_violation_handler`. The replaceable
`::handle_contract_violation` is emulated by `set_violation_handler` (atomic,
returns the previous handler, `nullptr` = default): the one process-wide mutable
value in Lorica, comparable to `std::set_terminate`. Every participating executable and plugin must dynamically
link the same loaded instance of `Lorica::contracts`. That runtime owns both the
atomic handler (exchange with acquire-release, load with acquire) and the
per-thread re-entry guard. Independent runtime copies, static embeddings and
separate loader namespaces have independent state and are outside this guarantee.

Ship the runtime DLL next to the executable on Windows (link the import library);
on Linux deploy the SONAME in the loader search path. Use compatible C++ ABIs and standard
libraries; on MSVC use matching configurations and the shared CRT (/MD or /MDd)
across modules, including plugins whose handlers throw. Replacing the handler
does not wait for callbacks in flight, and a handler can run on several threads at
once. Before unloading a handler's plugin, quiesce callers, remove its handler, and
wait for any outstanding calls (stop the threads that can violate a contract, or
forward through a handler the host owns).

## Evaluation semantics

Selected per translation unit by `LORICA_CONTRACT_EVALUATION_SEMANTIC`
(`ignore|observe|enforce|quick_enforce`, default `enforce`). An unknown value fails
to compile. Mixed semantics across TUs for inline/template code follow P2900 mixed
mode: which definition the linker keeps is unspecified, so use one per program.
A source file that defines the macro itself keeps its own value; the compiler
reports the redefinition.

| ID | Guaranteed behaviour |
| --- | --- |
| LR-CONTRACT-01 | `ignore`: predicate compiled but never evaluated, handler never called |
| LR-CONTRACT-02 | `observe`: handler called once per violation; execution continues when it returns |
| LR-CONTRACT-03 | `enforce`: handler called, then `std::abort` (no unwinding, no terminate handler) |
| LR-CONTRACT-04 | `quick_enforce`: no handler, no I/O; `__builtin_trap` / `__fastfail(7)` |
| LR-CONTRACT-05 | A predicate that throws is a violation with `evaluation_exception` and the captured `exception_ptr`; it does not escape. The handler runs while that exception is being handled (`std::current_exception()`, `throw;`) |
| LR-CONTRACT-06 | A handler may throw; the exception propagates from the checking site |
| LR-CONTRACT-07 | A violation raised while a handler runs on the same thread aborts without recursion |
| LR-CONTRACT-08 | In constant evaluation a violated contract makes the expression ill-formed under `observe`, `enforce` and `quick_enforce` (under `ignore` the predicate is not evaluated) |
| LR-CONTRACT-09 | `LORICA_POST` is skipped when the scope exits by exception |
| LR-CONTRACT-10 | `-fno-exceptions` builds compile and enforce; no evaluation-exception path exists |
| LR-CONTRACT-11 | A target's semantic is selectable from the build without editing its sources, replacing a definition the target already has; an unknown semantic or a second, different one from the project for the same target fails configuration; an injected one replaces the project's |

`lorica_set_contract_semantic(<target> <semantic>)` (`cmake/LoricaContracts.cmake`,
loaded with the package) sets it for a target's C++ sources, in-body macros and
overlays alike. External injection does the same for every listed target with
`-DLORICA_CONTRACT_SEMANTIC=<semantic>` next to `LORICA_TARGETS`
(`cmake/LoricaInject.cmake`), so a project's contracts are stripped (`ignore`) or
switched back on from the command line. List every target that compiles the same
contract-bearing inline or template code: a target left out keeps its own semantic
and the shared code is in mixed mode. A translation unit built with `ignore`
references nothing in the runtime library, so a target built only with `ignore` or
`quick_enforce` can link `Lorica::boundary` (same headers) instead. A target that
links `Lorica::contracts` still records the runtime as a dependency unless the
linker drops unused libraries (GNU `--as-needed`: Ubuntu's GCC passes it, Clang
does not), and the shared object must then be deployed.

Constant evaluation uses `std::is_constant_evaluated` (C++20) or the
`__builtin_is_constant_evaluated` builtin (GCC, Clang, MSVC 19.25+) in C++17. Without
either, contracts are runtime-only and a constexpr function containing one cannot be
constant-evaluated.

## Overlay: a contract laid over an existing callable {#SPEC-LR-CONTRACT-OVERLAY}

Human instruction (neco, 2026-11-12): contracts must be implementable by overlaying,
as the referenced JavaScript `contract(func)` wrapper does (preconditions,
postconditions that take the result first, a failure delegate), without changing
behaviour, and must double as a test mechanism.

`<lorica/contract_overlay.hpp>` (C++17, templates over the same runtime) attaches
conditions to a callable from outside. The callable's body is not edited, so the
contract can be added to code one does not own and taken off again:

```cpp
int divide(int dividend, int divisor);                       // unchanged
const auto checked_divide = LORICA_CONTRACT(divide)
    .pre([](int, int divisor) { return divisor != 0; }, "divisor is not zero")
    .post([](int quotient, int dividend, int divisor) {
        return quotient * divisor <= dividend; }, "quotient is rounded down");
checked_divide(6, 3);          // divide(6, 3), with both conditions checked
checked_divide.test(1, 0);     // {precondition_failed, "divisor is not zero"}; no call
```

`LORICA_CONTRACT(callable)` uses the translation unit's evaluation semantic;
`LORICA_CONTRACT_WITH(semantic, callable)` names one. Functions, function objects,
lambdas and pointers to members (object first, as `std::invoke`) are accepted and
held by value. `pre`, `post` and `on_violation` each return a new overlay; an
overlay is immutable, so concurrent calls are as safe as the callable, the
predicates and the delegate are. A message is not copied: it must outlive the
overlay (normally a string literal).

| ID | Guaranteed behaviour |
| --- | --- |
| LR-OVERLAY-01 | While its conditions hold, a call through the overlay has the callable's result type, value category, result and exceptions; arguments are forwarded unchanged and the callable runs once |
| LR-OVERLAY-02 | Each condition is one contract assertion under the overlay's semantic (LR-CONTRACT-01 to 08 apply), reported with its kind, its message as comment, the callable as written, and the file and line where the overlay was started |
| LR-OVERLAY-03 | `ignore`: no condition is evaluated and the call is the callable's own, including its `noexcept` and a result that cannot be moved; the unit references nothing in the runtime library. A condition that cannot take the call's arguments still fails to compile |
| LR-OVERLAY-04 | A postcondition takes the result first (nothing for `void`) and then the arguments, and is checked on normal return only |
| LR-OVERLAY-05 | `on_violation(delegate)` sends that overlay's violations to the delegate in place of the installed handler; `enforce` still terminates when it returns, `quick_enforce` calls neither |
| LR-OVERLAY-06 | `test(arguments...)` evaluates the conditions under every semantic, `ignore` included, reports the first that does not hold (`satisfied`, `precondition_failed`, `postcondition_failed` and its message), calls no handler or delegate, and does not call the callable when a precondition fails; an exception from the callable or from a predicate propagates out of `test` |
| LR-OVERLAY-07 | An overlay over a `constexpr` callable is usable in constant evaluation, as is `test`; a violated condition there is ill-formed |

The test mechanism is LR-OVERLAY-06: conditions written once are the callable's
oracle. A test feeds arguments to `test` and compares the outcome, also for calls
the contract refuses, which the product could only observe by terminating. The
same conditions can be laid over a second implementation of the same interface.
`on_violation` is for tests that run the overlay in place inside a larger system.

Deliberate differences from the JavaScript model:

- No argument-rewriting fail-safe. A contract that repairs arguments changes
  behaviour and cannot be stripped; repair or reject input at the boundary
  (`Lorica::boundary`).
- A violation never replaces the result with a null value: the semantic decides
  (terminate, or report and continue), as for the in-body macros. `test` is the
  form that reports without calling.
- Setters return a new overlay instead of mutating, which makes chaining and
  sharing between threads safe.
- No invariants, as in the model and in P2900.

Limits of the overlay:

- It checks calls made through it. C++ cannot rebind a function's name, so a
  direct call to the function is unchecked; hand out the overlay where the
  contract must hold.
- The callable must be callable as `const`; wrap a stateful object in `std::ref`.
- Postconditions see the arguments as the call left them (moved from, or
  written through a reference).
- Under a checking semantic an overlay with postconditions keeps the result in a
  local, so the result type must be movable or copyable. `ignore` has no such need.
- A violation's location is where the overlay was started, not the line of the
  single condition; the message identifies the condition.
- A pointer to member is callable in constant evaluation from C++20 only.
- Arguments are perfectly forwarded: default arguments, a literal 0 for a pointer
  and braced lists must be written out; a by-value argument is moved once; an
  overload set needs a lambda; the call is not `noexcept` under a checking
  semantic. An overlay answers `std::is_invocable` as its callable does.
- Under `ignore` a condition is checked by its signature only; the body of a
  generic condition with a declared return type is compiled first under a
  checking semantic or by `test`.

## Lorica's own APIs under contract, as their test oracle {#SPEC-LR-CONTRACT-ORACLE}

Human instruction (2026-12-13): build contract implementations around Lorica and
write tests that use them.

`tests/oracle/` states the contracts of Lorica's boundary and checked APIs once, as
overlays (SPEC-LR-CONTRACT-OVERLAY), and the tests use them as the oracle
(LR-OVERLAY-06). They are test code, not a public header: a product states its own
contracts at its own call sites.

| Header | Covers |
| --- | --- |
| `tests/oracle/boundary_contracts.hpp` (C++17) | `checked_add`, `checked_multiply`, `contains_range`, `byte_view::make`/`subview`, `input_budget::consume`/`permits_depth` |
| `tests/oracle/checked_contracts.hpp` (C++20) | `checked_*` and `saturating_*` for any operand type, `narrow`, `saturate_cast`, `byte_reader::read`/`read_prefixed`, `copy_string`, `append_string` |
| `tests/oracle/oracle_harness.hpp` | `holds`, `catches`, `refuses` over a list of argument tuples |

Rules the contracts follow:

- Rejecting bad input is behaviour of these functions, so it is stated as a
  postcondition ("a result is given exactly when ..."), never as a precondition.
  A precondition states only what the caller owes and the function cannot see:
  that a declared size does not exceed the object behind the pointer, or that a
  reader's start lies inside its buffer.
- Each condition is stated independently of the implementation, so a defect is not
  repeated in its oracle: overflow by wrap-around of unsigned arithmetic or by the
  exact result in a wider type (a 128-bit integer for 64-bit operands), integers
  read from bytes as base-256 digits, views, fields and text compared element by
  element with the object they come from, and budgets with their starting limits.
- A stateful API is put under contract through a small pure function of the
  test (two charges against a fresh budget, one read from a reader moved to a
  start), so the postcondition sees the state before and after.
- Every condition message exists once (`namespace message`); a test names the
  condition it expects by that object.

| ID | Guaranteed by the tests |
| --- | --- |
| LR-ORACLE-01 | Lorica's implementation satisfies every condition for every case (`test` reports `satisfied`), and every case is also called through the overlay under `enforce`, where a violation aborts |
| LR-ORACLE-02 | The same contract laid over a deliberately defective implementation of the same interface (a mutant) refuses it, by the condition that states the defect, for at least one case |
| LR-ORACLE-03 | A call that breaks a precondition is refused as `precondition_failed` and the implementation is not called |
| LR-ORACLE-04 | Selected cases, on the real implementation and on a mutant, are checked in constant evaluation (LR-OVERLAY-07) |

Cases: every pair of 8-bit operands; boundary values (extremes, around zero, half
width and half range) of 16-, 32- and 64-bit and `size_t` operands, in pairs and,
for `contains_range`, triples; every size and start of a 10-byte reader buffer;
every declared size of an 8-byte view with maxima, offsets and lengths around its
ends; three budgets with every pair of charges drawn from six amounts per
dimension; text destinations of 1 and 6 characters with and without a terminator
and sources that fit, do not fit or hold a terminator.

Mutants and the condition that must refuse each: an addition without an overflow
test, saturating where it must be empty, refusing a sum equal to `SIZE_MAX`, and
testing only positive overflow; a multiplication testing "the product got
smaller"; a range end that wraps around and one refusing an empty range at the
end; a subtraction refusing a zero result; a division without the `MIN / -1`
test; a saturating multiplication that always clamps upward; `narrow` forgetting
negative values and `saturate_cast` clamping upward only; a view ignoring its
maximum and a subview not moved to its offset; a budget subtracting the
dimensions that fit from a refused charge, refusing the exact rest, or lowering
its depth, and an exclusive depth limit; a read in the other byte order, one
draining the buffer on failure, and a field keeping its length on failure; a
truncating copy (strlcpy-like), a refused copy that keeps the old text, and an
append that overwrites.

Limits: the contracts are checked on the listed cases only; they do not prove the
functions correct for other inputs (the fuzzer and `tests/checked.cpp`
supplement them). Where the compiler has no 128-bit integer, the 64-bit
arithmetic sweeps print "not run" and do not count as passed. `format_into` is not
under contract here.

## Limits (differences from native contracts)

- Statement macros, not declaration syntax: preconditions are not visible to callers
  or tools at the declaration, and virtual-function contracts are not modelled.
- `LORICA_POST` sees parameters and earlier locals by reference; a predicate over a
  parameter that the body modifies sees the modified value (P2900 requires const).
  Multiple `LORICA_POST` in one scope are checked in reverse declaration order.
  It runs after the return value has been constructed: a parameter or local that
  the return statement moves from is seen moved-from; state a condition on the
  result with `LORICA_POST_RETURN`.
- `LORICA_POST_RETURN` copies an lvalue local (write `std::move(local)` to move
  it) and moves an rvalue once instead of eliding it, in every semantic including
  `ignore`, so a type that cannot be moved cannot pass through it; an overlay
  moves a by-value argument once. An rvalue is returned by value, so a function
  that returns `T&&` cannot use it (the compiler reports the temporary).
- In a `noexcept` function a throwing observe handler calls `std::terminate`.
- A violated `observe` contract in constant evaluation is a hard error here
  (LR-CONTRACT-08); P2900 makes only the terminating semantics ill-formed there and
  lets `observe` diagnose and continue.
- No stack trace: the default handler prints `file:line: function: contract
  violation: <kind> (<semantic>, <mode>): <predicate>` with one `fprintf` to stderr;
  Lorica's code allocates nothing there.
  `std::stacktrace` (C++23) is a follow-up that needs per-toolchain link flags.

## Migration

When toolchains define `__cpp_contracts`, replace the macros with `pre`/`post` on
declarations and `contract_assert`, and the handler with `::handle_contract_violation`.
The enumerators and accessor names are kept identical to make that mechanical,
except `contract_violation::mode()`, which the standard spells `detection_mode()`.

## Verification

`tests/contracts_observe.cpp` (C++17/20/23), `tests/contracts_ignore.cpp`, and
`tests/contracts_termination.cpp` run in children by `tests/contract_termination.py`
for enforce, quick_enforce and enforce with `-fno-exceptions` (abort with diagnostic,
custom returning handler still aborts, re-entry abort, trap with empty stderr; with
exceptions also a throwing predicate). `lorica.contracts.ignore` links only
`Lorica::boundary`: a reference to the runtime from an ignored contract fails the
link. `lorica.contracts.rejected.*` build, through `tests/run_build_probe.cmake`,
what must not compile: a condition of the wrong arity under `ignore`, a message as
a second macro argument and an unknown semantic.

`tests/contracts_overlay.cpp` (C++17/20/23, observe) covers LR-OVERLAY-01, 02 and
04 to 07; `tests/contracts_ignore.cpp` covers LR-OVERLAY-03 and 06 under `ignore`;
`tests/contracts_termination.cpp` is built a second time with the contract as an
overlay (`LORICA_TEST_OVERLAY`) and must end exactly as the in-body form does,
plus a delegate that returns under `enforce`. `examples/contracts` is the demo:
one contract over a correct and a defective implementation, run as a test table,
built with `enforce` and with `ignore` (both runs must report every outcome as
expected).

`tests/contract_semantic_switch.cmake` (LR-CONTRACT-11) configures, builds and runs
one unchanging project whose program prints how many predicates ran: the default,
the function, injection over a definition and over a function call the project
makes itself under warnings as errors, injection switching the checks back on,
unknown semantics and two different ones from the project for one target.
`lorica.inject` (`tests/inject_refusals.cmake`) configures a project that does not
know Lorica through `LoricaInject.cmake` and checks the profile it applies and its
refusals.

`tests/contract_modules` also builds against an installed Lorica package. Two
shared libraries independently set, read and reset the handler and raise observe
violations. With a shared runtime, exchanges made from two threads through the two
modules must agree on one order, and a violation raised on a second thread while a
handler runs is handled (the re-entry guard is per thread). A non-atomic slot is
detected by this test only in a `-fsanitize=thread` build:
`cmake ... '-DCMAKE_CXX_FLAGS=-fsanitize=thread' && ctest -R '^lorica\.contracts'`
(GCC 13.3, x86-64: all contract tests pass, and a plain-pointer slot fails
`lorica.contracts.modules`). On Linux the test binds locally defined functions so that symbol
interposition cannot hide a statically embedded copy.

The fixture fails if the two modules see different handlers. Standalone against
an installed package:

```sh
cmake -S tests/contract_modules -B modules -DCMAKE_PREFIX_PATH=<absolute-prefix>
cmake --build modules --config Release
ctest --test-dir modules -C Release -V
```

`lorica.contracts.oracle_boundary` (C++17, and `.cxx23`) and
`lorica.contracts.oracle_checked.cxx20` / `.cxx23` (SPEC-LR-CONTRACT-ORACLE) build
`tests/contracts_oracle_boundary.cpp` and `tests/contracts_oracle_checked.cpp`
with `enforce` and must print "every contract held and every defect was caught".
