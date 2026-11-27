# Lorica sanitizer profiles

`LoricaSanitizers.cmake` provides a C/C++ verification profile. Include it
directly or use the API loaded by `find_package(Lorica)`.

```cmake
lorica_enable_sanitizers(my_app MODE asan)
lorica_enable_sanitizers(my_library MODE asan)
```

`lorica_sanitize_target` is an alias for the same API. `MODE off` adds no compiler
or linker options, definitions, RPATH, generated sources, probes, or install
policy in a fresh configuration. Use the same mode for the connected local
targets. Repeating an enabled mode is idempotent. A different second mode is an
error. Select `off` on the next configure to detach a profile.

| Target | Modes |
| --- | --- |
| Native MSVC x64 on Windows with release shared CRT (`/MD`) | `asan` |
| GCC or Clang with a 64-bit Linux ABI | `asan`, `asan-ubsan`, `tsan` |

On Windows, use a release configuration, for example
`-DCMAKE_CONFIGURATION_TYPES=Release -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL`
with Visual Studio. Every active configuration must use `/MD` and support
ASan together with CFG and SDL in a link probe. Lorica adds `/Zi` and disables
incremental linking. It removes standalone target `/RTC` options and rejects
conflicting directory/configuration flags or edit-and-continue. The ASan DLL
must exist beside the compiler and be discoverable when running the test
program. Prebuilt libraries and dynamically loaded modules remain the caller's
ABI and instrumentation responsibility.

On Linux, ASan modes disable FORTIFY so the sanitizer sees the checks and
keep frame pointers. ASan+UBSan stops at the first sanitizer report. TSan
uses position-independent code and a PIE executable. Native configuration
runs a minimal TSan mapping probe. When it reports an unexpected memory mapping,
use a test host with `vm.mmap_rnd_bits=28` or run configure and test via
`setarch` with `-R`. Cross-builds link-probe TSan and warn that its runtime
mapping is unverified.

For external injection, point `CMAKE_PROJECT_TOP_LEVEL_INCLUDES` at
`LoricaInject.cmake`, set `LORICA_TARGETS` to all participating targets and
select `-DLORICA_SANITIZER=asan`. The injection default is `off`.

Configuration checks local binary dependencies in both directions, following
link and interface edges and literal `TARGET_OBJECTS` references in sources.
Conditional link expressions are checked across all their literal branches.
Expose imported targets used by the graph to the root scope. Configure
rejects link expressions it cannot resolve statically, mismatched local
instrumentation and a closure containing both a sanitizer and
`Lorica::memguard`. The generated compile guard checks effective compiler
instrumentation for each enabled binary. Raw compiler or linker flags can
also conflict with the requested profile.

An enabled profile replaces the root and all CMake subdirectory install
scripts with a fatal error and suppresses generation of the `install` target.
CMake may warn that the project declared install rules. Reconfiguring the same
tree through the module with `MODE off` or
`-DLORICA_ALLOW_SANITIZER_INSTALL=ON` restores the prior skip-install cache.
The explicit override is for test staging. The binary verifier still rejects
known sanitizer runtime names in the PE import table or ELF dynamic metadata.
That metadata check cannot establish instrumentation coverage or identify
every statically linked, stripped or renamed runtime.
