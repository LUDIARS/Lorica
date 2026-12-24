---
task: lorica-contracts-mobile
project: Lr
kind: implementation
created: 2026-12-25
memory_links: []
---

# Contracts on Apple platforms and Android

Human instruction (2026-12-25 conversation): Lorica's contracts are the self-made
implementation shaped after the C++ draft, so mobile targets are to be supported
with that same implementation.

Before this task `Lorica::contracts` could not be configured outside Windows and
Linux: the runtime calls `lorica_harden_target`, which refuses every other
platform.

Implemented:

- The runtime takes the baseline hardening where Lorica supports it and is built
  with the toolchain's own defaults elsewhere; configuration prints which. Hardening
  itself is not extended: `lorica_harden_target` stays refused on those platforms
  (LR-CONTRACT-12).
- `tests/portable` builds the observe, overlay, ignore and termination sources of
  the full suite with no hardening call, inside Lorica
  (`-DLORICA_BUILD_PORTABLE_TESTS=ON`) or against an installed package.
- CI jobs: `macos` (Apple Clang; build, run, install, run against the package, then
  a build of the runtime for iOS arm64) and `android` (NDK Clang, arm64-v8a; build).

Not included: hardening for Apple platforms or Android; `Lorica::protection` and
memguard there; running anything on an Android or iOS device; the multi-module
test (`tests/contract_modules`) on these platforms.

Executed in this session (Ubuntu 24.04): the portable suite with GCC 13.3 in
Lorica's build and against an installed package (13 tests each); a build of the
unhardened branch with Clang 18.1 under a foreign `CMAKE_SYSTEM_NAME`; the
`lorica.contracts.*`, `lorica.portable.*`, `lorica.demo.contracts.*` and hardening
tests of the full tree (50 tests). Not executed here: anything with Apple Clang or
the Android NDK (no such toolchain in the session); those are the new CI jobs.

CI on the pull request: the macOS job ran on the first commit (Apple Clang 17, 13
tests in Lorica's build and 13 against the installed package, all passed) and the
Android job built on both commits (NDK Clang 21). The iOS build never ran: the
separate job, and then the macOS job that took it over, were cancelled four times
because no macOS runner was acquired. The library and test sources did not change
between the commits. The iOS build is therefore unverified.
