// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <unistd.h>

#ifndef __GLIBC__
#error "Lorica memguard requires glibc"
#endif

extern const int lorica_memguard_link_mode __attribute__((weak, visibility("default")));
extern void __asan_init(void) __attribute__((weak));
extern void __tsan_init(void) __attribute__((weak));
extern void __lsan_init(void) __attribute__((weak));
extern void __msan_init(void) __attribute__((weak));
extern void __hwasan_init(void) __attribute__((weak));

static pthread_once_t initialized;
static void *(*base_malloc)(size_t);
static void (*base_free)(void *);
static void *(*base_realloc)(void *, size_t);
static void *(*base_memalign)(size_t, size_t);
static size_t (*base_usable)(void *);

int mg_mode;
size_t mg_page_size;
MG_TLS unsigned int mg_in_hook;

static void *resolve(const char *symbol)
{
    void *address = dlsym(RTLD_NEXT, symbol);
    if (!address)
        mg_stop("cannot resolve the next allocator", NULL);
    return address;
}

static void before_fork(void)
{
    mg_registry_lock_all();
    mg_slot_lock();
}

static void after_fork_parent(void)
{
    mg_slot_unlock(false);
    mg_registry_unlock_all(false);
}

static void after_fork_child(void)
{
    mg_slot_unlock(true);
    mg_registry_unlock_all(true);
}

static void initialize(void)
{
    if (__asan_init || __tsan_init || __lsan_init || __msan_init || __hwasan_init)
        mg_stop("incompatible sanitizer runtime", NULL);
    if (!&lorica_memguard_link_mode)
        mg_stop("missing executable mode selector", NULL);
    mg_mode = lorica_memguard_link_mode;
    if (mg_mode < LORICA_MEMGUARD_CANARY || mg_mode > LORICA_MEMGUARD_SAMPLED)
        mg_stop("invalid executable mode selector", NULL);

    base_malloc = (void *(*)(size_t))resolve("malloc");
    base_free = (void (*)(void *))resolve("free");
    base_realloc = (void *(*)(void *, size_t))resolve("realloc");
    base_memalign = (void *(*)(size_t, size_t))resolve("memalign");
    base_usable = (size_t (*)(void *))resolve("malloc_usable_size");

    const long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0 || ((unsigned long)page_size & ((unsigned long)page_size - 1)))
        mg_stop("invalid system page size", NULL);
    mg_page_size = (size_t)page_size;
    mg_canary_seed();
    if (mg_mode != LORICA_MEMGUARD_CANARY)
        mg_slot_initialize();
    if (pthread_atfork(before_fork, after_fork_parent, after_fork_child))
        mg_stop("cannot register fork handlers", NULL);
}

void mg_initialize(void)
{
    const int saved_errno = errno;
    if (pthread_once(&initialized, initialize))
        mg_stop("cannot initialize allocator hooks", NULL);
    errno = saved_errno;
}

__attribute__((constructor)) static void initialize_at_startup(void)
{
    ++mg_in_hook;
    mg_initialize();
    --mg_in_hook;
}

void *mg_real_malloc(size_t size, size_t alignment)
{
    return alignment <= alignof(max_align_t) ? base_malloc(size) : base_memalign(alignment, size);
}

void mg_real_free(void *pointer)
{
    base_free(pointer);
}

void *mg_real_realloc(void *pointer, size_t size)
{
    return base_realloc(pointer, size);
}

size_t mg_real_usable(void *pointer)
{
    return base_usable(pointer);
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
