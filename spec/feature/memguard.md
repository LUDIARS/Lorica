# Detachable heap monitoring (v1) {#SPEC-LR-MEMGUARD}

`Lorica::memguard` is an opt-in C11 shared library for dynamically linked Linux
ELF executables built with GCC or Clang and glibc. It watches the process's
interposable C allocation API, including C++ standard library allocations that
use those entry points.

```cmake
find_package(Lorica REQUIRED COMPONENTS memguard)
lorica_enable_memguard(my_app MODE canary)
```

Build the package with `-DLORICA_BUILD_MEMGUARD=ON`. The default is OFF.
`lorica_enable_memguard(my_app MODE off)` adds zero sources, compiler flags,
link flags, RPATH entries or runtime dependencies. Non-off modes require a local
executable and reject Windows, static linkage and allocator-interposing
sanitizers (ASan, TSan, LSan, MSan and HWASan). Direct and installed-package use
keep the same mode contract. Installed external injection uses
`CMAKE_PROJECT_TOP_LEVEL_INCLUDES` with `LoricaInject.cmake` and both
`LORICA_MEMGUARD_EXECUTABLES` and `LORICA_MEMGUARD_MODE`.

| Mode | Coverage |
| --- | --- |
| `off` | Native allocator only. |
| `canary` | Checks front and rear canaries at release. Retains freed blocks in a bounded, poisoned quarantine and checks them again on eviction. |
| `guard-page` | Uses a shared slab of guarded pages and protects freed pages immediately. Oversized, over-aligned and unslottable allocations fall back to canary monitoring. |
| `sampled` | Tries a guard slot once every 5,000 allocations per thread with 128 slots. Nonselected and unslottable requests use the native allocator. |

Canary metadata lives in separate mappings with 64 registry shards. Quarantine
charges include allocator padding and metadata. Each shard retains at most 1 MiB,
for a total of 64 MiB. Large individual blocks skip quarantine after boundary
validation. Guard mode reserves at most `min(16384, vm.max_map_count / 4)`
slots. Freed slots remain inaccessible until reuse. When no pristine slot
remains, the oldest freed slot can be reused. All monitored allocations honor
at least 16-byte alignment and stricter requested alignment. Guard pages use
right placement with a canary in the trailing alignment slack and a leading
canary to the extent that the slot has room. Guard fallback counts are internal.

For tracked allocations, `malloc_usable_size` returns exactly the requested
size. Zero-sized allocations have distinct, non-null success results.
`free(NULL)` has no effect and `free` preserves `errno`. Failed tracked
`realloc` keeps the original allocation live. Invalid `posix_memalign`
alignment returns `EINVAL` with the output and `errno` intact. Size overflow
returns allocation failure with `ENOMEM`. A bounded bootstrap arena handles
allocator reentry during initialization. A detected invariant violation writes
one diagnostic to standard error and terminates immediately. An inaccessible
guard page can instead cause a synchronous fault.

## Limits

The security boundary is OS process isolation. Code in the same process with
arbitrary memory or mapping access can alter the monitor. ELF symbol
interposition requires one startup-linked allocator chain in a shared linker
namespace. Alternate allocators, private or hidden allocation entry points,
and modules that bypass interposition must keep ownership inside their own
allocation domain. Interprocess ownership, signal-handler allocation, stack or
global storage, intra-object overwrite and type confusion are outside coverage.

Canaries detect corruption on release or eviction. A stale pointer may match a
later allocation at the same address after eviction or guard slot reuse.
Non-sampled allocations follow native behavior. A kernel write into a protected
page may return `EFAULT` instead of delivering a fault. Page-protection changes
can delay unrelated real-time threads through TLB shootdowns. Enabled modes add
process-wide mutable state. Use `Lorica::boundary` for expected bad-input
rejection in every build.
