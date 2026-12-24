// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <errno.h>
#include <stdatomic.h>

enum { boot_capacity = 64 * 1024 };
static alignas(MG_ALIGNMENT) unsigned char arena[boot_capacity];
static _Atomic size_t used;
/* Bootstrap metadata is indexed by address and separate from its payload. */
static _Atomic size_t sizes[boot_capacity / MG_ALIGNMENT];

bool mg_boot_contains(const void *pointer)
{
    return (uintptr_t)pointer - (uintptr_t)arena < sizeof(arena);
}

void *mg_boot_allocate(size_t size, size_t alignment)
{
    const size_t payload = size ? size : 1;
    const uintptr_t mask = alignment - 1;
    if (alignment <= sizeof(arena) && payload <= sizeof(arena)) {
        size_t offset = atomic_load_explicit(&used, memory_order_relaxed);
        do {
            const uintptr_t address = (uintptr_t)arena + offset;
            const size_t start = offset + ((-address) & mask);
            if (start > sizeof(arena) - payload)
                break;
            if (atomic_compare_exchange_weak_explicit(&used, &offset, start + payload,
                                                       memory_order_relaxed, memory_order_relaxed)) {
                atomic_store_explicit(&sizes[start / MG_ALIGNMENT], size + 1, memory_order_release);
                return arena + start;
            }
        } while (true);
    }
    errno = ENOMEM;
    return NULL;
}

size_t mg_boot_size(const void *pointer)
{
    const size_t offset = (uintptr_t)pointer - (uintptr_t)arena;
    if (offset >= sizeof(arena) || offset % MG_ALIGNMENT != 0)
        mg_stop("invalid bootstrap pointer", pointer);
    const size_t encoded = atomic_load_explicit(&sizes[offset / MG_ALIGNMENT], memory_order_acquire);
    if (!encoded)
        mg_stop("invalid bootstrap pointer", pointer);
    return encoded - 1;
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
