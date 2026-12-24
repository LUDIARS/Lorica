---
task: lorica-native-contract-alignment
project: Lr
kind: implementation
created: 2026-12-24
memory_links: []
---

# Align the contract emulation with the C++26 draft and with native contracts

Human instruction (2026-12-24 conversation): the contracts in Lorica are a
self-made implementation; where an official implementation exists it is preferred,
and if Lorica's can be made the same as the official one from the draft, what is
in Lorica is to take that form. The design is contract files (names along the
lines of `_cnt` / `_cr`): a contract is in effect when its file is part of the
compilation and gone when the file is left out. The compiler stays Clang; GCC is
considered only for the tests that need native contracts.

Status: planned. This file states the work and its acceptance; no source, build
or test file changes with it. It extends SPEC-LR-CONTRACTS and
SPEC-LR-CONTRACT-OVERLAY in spec/feature/contracts.md, which the implementation
updates.

## What was read (2026-12-24), and what was not confirmed

- Draft `<contracts>`: `assertion_kind`, `evaluation_semantic` and `detection_mode`
  with the enumerators and values Lorica already uses; `contract_violation` is not
  copyable, has no constructor a program can call, and has `comment`,
  `detection_mode`, `evaluation_exception`, `is_terminating`, `kind`, `location`
  (`std::source_location`) and `semantic`; the handler is the replaceable
  `::handle_contract_violation(const std::contracts::contract_violation&)`.
- Draft [dcl.contract.func]: function contract specifiers belong to a first
  declaration; a later declaration has none or the same sequence. `pre` and `post`
  on a virtual function are ill-formed in C++26 (P2900R14).
- Compilers: GCC 16.1 (2026-04-30) implements P2900R14 as experimental
  (`-std=c++26 -fcontracts`, semantic per translation unit with
  `-fcontract-evaluation-semantic=`). Clang's C++ status page lists P2900R14 as
  not implemented; a fork exists outside mainline. MSVC has no implementation.
- libstdc++ trunk, `include/std/contracts`: the enumerators and values of the
  draft with a 16-bit underlying type; `contract_violation` has `kind`,
  `semantic`, `mode`, `comment`, `location` and `is_terminating`. It spells the
  draft's `detection_mode()` as `mode()` and has no `evaluation_exception()`.
  The default handler is a weak definition; replacing it is supported on ELF
  targets and announced by `__cpp_lib_replaceable_contract_violation_handler`.
- Not confirmed: that the GCC 16.1 release header equals trunk; the accepted
  spellings of the semantic flag's values (sources give both `ignore`/`observe`
  and `ignored`/`observed`); that GCC accepts a contract-bearing first declaration
  followed by a plain redeclaration and checks it in the definition, as the draft
  allows. No GCC 16 was available to this session (Ubuntu 24.04, GCC 13.3,
  Clang 18.1), so nothing below has been compiled.

## Consequence for the shape

Lorica keeps its own `lorica::contracts::contract_violation` and gives it the
draft's shape; it does not become an alias of `std::contracts::contract_violation`.
A program cannot construct the standard type, and the statement macros and the
overlay must construct a violation themselves to report a kind, a message and a
per-overlay delegate. Native contracts are joined to the same handler by a bridge
instead (N-2). Handler code is then written once against Lorica's type, whose
accessors carry the draft's names.

## Work and acceptance

- N-1 Violation model in the draft's shape. `contract_violation` gains
  `detection_mode()`; `mode()` stays as the spelling libstdc++ uses and existing
  callers use. `location()` yields the draft's type where that is possible with
  one layout of `contract_violation` across the shared runtime: C++17 and C++20
  translation units link the same `Lorica::contracts`, so the location crosses
  that boundary in a representation independent of the language standard.
  spec/feature/contracts.md lists every remaining difference from the draft.
- N-2 Native bridge. In a build with native contracts, an opt-in source supplied
  by Lorica defines `::handle_contract_violation`, converts the native violation
  and passes it to the installed Lorica handler, so native `pre`, `post` and
  `contract_assert`, the statement macros and overlays report to one handler.
  Offered only where the compiler announces a replaceable handler; elsewhere
  configuration refuses it with the reason. A program that defines
  `::handle_contract_violation` itself does not add the bridge.
- N-3 One semantic. `lorica_set_contract_semantic` also sets the compiler's
  contract semantic for a target built with native contracts, so emulated and
  native assertions in one target never differ. `LORICA_CONTRACT_ASSERT` may then
  expand to `contract_assert`; `LORICA_PRE`, `LORICA_POST` and `LORICA_POST_RETURN`
  stay emulated, because their position in the body has no native form that keeps
  the kind.
- N-4 Handler by file. A handler is installed by adding one source file to a
  target and removed by leaving the file out, on every supported platform
  including the shared runtime on Windows. Two such files in one program fail the
  link. Violations raised before static initialization reaches the file go to the
  default handler; the spec says so.
- N-5 Contract files. A convention and a CMake function attach contract files to
  a target. With native contracts a contract file holds contract-bearing first
  declarations of free functions and is placed before every C++ translation unit
  of the target; without the file the same sources build unchanged. Without
  native contracts a contract file holds overlays, which check calls made through
  them (SPEC-LR-CONTRACT-OVERLAY). Stated limits: member and virtual functions
  cannot receive native contracts from outside the class; every translation unit
  that declares the function needs the same contract file (differing first
  declarations are ill-formed, no diagnostic required).
- N-6 Verification. A Linux GCC 16 job builds the native path and runs
  LR-CONTRACT-01 to 07 through the bridge, a contract file added and removed over
  one unchanging project (the form of `tests/contract_semantic_switch.cmake`), and
  the refusals of N-2 and N-5. The existing GCC 13, Clang and MSVC jobs keep
  passing with the emulation alone. The items listed above as not confirmed are
  settled by these runs and recorded with the compiler version.

Not included: making Clang or MSVC accept native contracts; contracts on virtual
functions; removing the emulation; changes to `test` or to delegates of the
overlay.

## Decisions for neco before implementation

- The names of the contract files and of the handler file (`_cnt`, `_cr` or
  other), and whether the convention is per source file or per target.
- Whether the GCC 16 job is required for merging or informational while the
  compiler's support is experimental, and where the job gets the compiler.
- Whether `mode()` is kept indefinitely or deprecated once libstdc++ follows the
  draft's name.

Related: the open change "contract oracle" (`spec/tasks/2026-12-13-contract-oracle.md`
on its branch) adds overlay contracts for Lorica's own APIs under `tests/oracle/`.
This task builds on main and does not depend on it; when both are in, those
headers are the first contract files to follow N-5.

Executed: nothing (documentation only). Not executed: every build and test named
in N-6.
