// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <errno.h>
#include <malloc.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { sample_period = 5000 };
static MG_TLS unsigned int sample_count;
static _Atomic size_t guard_fallbacks;

static bool mg_product(size_t count, size_t size, size_t *result)
{
    if (size && count > SIZE_MAX / size) {
        errno = ENOMEM;
        return false;
    }
    *result = count * size;
    return true;
}

static bool power_of_two(size_t alignment)
{
    return alignment && !(alignment & (alignment - 1));
}

static bool sample(void)
{
    if (++sample_count != sample_period)
        return false;
    sample_count = 0;
    return true;
}

static void *allocate(size_t size, size_t alignment)
{
    if (size > PTRDIFF_MAX || alignment > PTRDIFF_MAX) {
        errno = ENOMEM;
        return NULL;
    }
    if (mg_mode == LORICA_MEMGUARD_CANARY)
        return mg_registry_allocate(size, alignment);
    if (mg_mode == LORICA_MEMGUARD_SAMPLED) {
        void *guarded = sample() ? mg_slot_allocate(size, alignment) : NULL;
        return guarded ? guarded : mg_real_malloc(size ? size : 1, alignment);
    }

    void *guarded = mg_slot_allocate(size, alignment);
    if (guarded)
        return guarded;
    atomic_fetch_add_explicit(&guard_fallbacks, 1, memory_order_relaxed);
    return mg_registry_allocate(size, alignment);
}

static void *hook_allocate(size_t size, size_t alignment)
{
    if (alignment < MG_ALIGNMENT)
        alignment = MG_ALIGNMENT;
    if (mg_in_hook)
        return mg_boot_allocate(size, alignment);
    ++mg_in_hook;
    mg_initialize();
    void *pointer = allocate(size, alignment);
    --mg_in_hook;
    return pointer;
}

MG_EXPORT void *malloc(size_t size)
{
    return hook_allocate(size, MG_ALIGNMENT);
}

MG_EXPORT void *calloc(size_t count, size_t size)
{
    size_t bytes;
    if (!mg_product(count, size, &bytes))
        return NULL;
    void *pointer = hook_allocate(bytes, MG_ALIGNMENT);
    if (pointer)
        memset(pointer, 0, bytes);
    return pointer;
}

static void release(void *pointer, enum mg_state expected)
{
    if (mg_slot_contains(pointer))
        mg_slot_release(pointer, expected);
    else if (mg_mode == LORICA_MEMGUARD_SAMPLED)
        mg_real_free(pointer);
    else
        mg_registry_release(pointer, expected);
}

MG_EXPORT void free(void *pointer)
{
    if (!pointer)
        return;
    const int saved_errno = errno;
    if (mg_boot_contains(pointer)) {
        (void)mg_boot_size(pointer);
    } else {
        if (mg_in_hook)
            mg_stop("recursive free outside bootstrap arena", pointer);
        ++mg_in_hook;
        mg_initialize();
        release(pointer, MG_LIVE);
        --mg_in_hook;
    }
    errno = saved_errno;
}

static void *resize_bootstrap(void *pointer, size_t size)
{
    const size_t old_size = mg_boot_size(pointer);
    void *replacement = hook_allocate(size, MG_ALIGNMENT);
    if (replacement)
        memcpy(replacement, pointer, old_size < size ? old_size : size);
    return replacement;
}

static void *resize_tracked(void *pointer, size_t size, bool slab)
{
    const size_t old_size = slab ? mg_slot_access(pointer, true) : mg_registry_access(pointer, true);
    void *replacement = allocate(size, MG_ALIGNMENT);
    if (!replacement) {
        if (slab)
            mg_slot_restore(pointer);
        else
            mg_registry_restore(pointer);
        errno = ENOMEM;
        return NULL;
    }
    memcpy(replacement, pointer, old_size < size ? old_size : size);
    release(pointer, MG_BUSY);
    return replacement;
}

MG_EXPORT void *realloc(void *pointer, size_t size)
{
    if (!pointer)
        return hook_allocate(size, MG_ALIGNMENT);
    if (!size) {
        free(pointer);
        return NULL;
    }
    if (mg_boot_contains(pointer))
        return resize_bootstrap(pointer, size);
    if (mg_in_hook)
        mg_stop("recursive realloc outside bootstrap arena", pointer);
    ++mg_in_hook;
    mg_initialize();
    const bool slab = mg_slot_contains(pointer);
    void *replacement = !slab && mg_mode == LORICA_MEMGUARD_SAMPLED
        ? mg_real_realloc(pointer, size) : resize_tracked(pointer, size, slab);
    --mg_in_hook;
    return replacement;
}

MG_EXPORT void *reallocarray(void *pointer, size_t count, size_t size)
{
    size_t bytes;
    return mg_product(count, size, &bytes) ? realloc(pointer, bytes) : NULL;
}

MG_EXPORT int posix_memalign(void **output, size_t alignment, size_t size)
{
    if (!power_of_two(alignment) || alignment % sizeof(void *))
        return EINVAL;
    const int saved_errno = errno;
    void *pointer = hook_allocate(size, alignment);
    errno = saved_errno;
    if (!pointer)
        return ENOMEM;
    *output = pointer;
    return 0;
}

MG_EXPORT void *memalign(size_t alignment, size_t size)
{
    if (!power_of_two(alignment)) {
        errno = EINVAL;
        return NULL;
    }
    return hook_allocate(size, alignment);
}

MG_EXPORT void *aligned_alloc(size_t alignment, size_t size)
{
    if (!alignment || size % alignment) {
        errno = EINVAL;
        return NULL;
    }
    return memalign(alignment, size);
}

static size_t page_size(void)
{
    /* Recursive loader calls can precede initialization of mg_page_size. */
    if (mg_in_hook)
        return (size_t)getpagesize();
    ++mg_in_hook;
    mg_initialize();
    --mg_in_hook;
    return mg_page_size;
}

MG_EXPORT void *valloc(size_t size)
{
    return hook_allocate(size, page_size());
}

MG_EXPORT void *pvalloc(size_t size)
{
    const size_t page = page_size();
    const size_t padding = (-size) & (page - 1);
    if (size > SIZE_MAX - padding) {
        errno = ENOMEM;
        return NULL;
    }
    return hook_allocate(size ? size + padding : page, page);
}

MG_EXPORT void cfree(void *pointer)
{
    free(pointer);
}

MG_EXPORT size_t malloc_usable_size(void *pointer)
{
    if (!pointer)
        return 0;
    if (mg_boot_contains(pointer))
        return mg_boot_size(pointer);
    if (mg_in_hook)
        mg_stop("recursive size query outside bootstrap arena", pointer);
    ++mg_in_hook;
    mg_initialize();
    size_t size;
    if (mg_slot_contains(pointer))
        size = mg_slot_access(pointer, false);
    else if (mg_mode == LORICA_MEMGUARD_SAMPLED)
        size = mg_real_usable(pointer);
    else
        size = mg_registry_access(pointer, false);
    --mg_in_hook;
    return size;
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
