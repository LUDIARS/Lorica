// Domain: memory-guard
// @implements SPEC-LR-VERIFY
#ifdef __linux__
#include <errno.h>
#include <malloc.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void (*volatile release_pointer)(void *) = free;
static void *(*volatile resize_pointer)(void *, size_t) = realloc;
static void *(*volatile allocate_pointer)(size_t) = malloc;
static void *(*volatile allocate_zeroed)(size_t, size_t) = calloc;

static int api(int tracked)
{
    unsigned char *value = allocate_zeroed(19, 3);
    if (!value || (uintptr_t)value % 16 || (tracked && malloc_usable_size(value) != 57))
        return 1;
    for (size_t i = 0; i < 57; ++i)
        if (value[i])
            return 2;
    value[0] = 31;
    errno = 0;
    if (resize_pointer(value, SIZE_MAX) || errno != ENOMEM || value[0] != 31)
        return 3;
    value = resize_pointer(value, 101);
    if (!value || value[0] != 31 || (tracked && malloc_usable_size(value) != 101))
        return 4;
    if (resize_pointer(value, 0))
        return 5;

    void *out = NULL;
    errno = EDOM;
    if (posix_memalign(&out, 17, 11) != EINVAL || out || errno != EDOM)
        return 6;
    if (posix_memalign(&out, 128, 11) || (uintptr_t)out % 128 || errno != EDOM)
        return 7;
    release_pointer(out);
    if (errno != EDOM)
        return 8;

    out = aligned_alloc(256, 512);
    if (!out || (uintptr_t)out % 256)
        return 9;
    release_pointer(out);
    out = allocate_pointer(0);
    void *other = allocate_zeroed(0, 42);
    if (!out || !other || out == other || (tracked && malloc_usable_size(out) != 0))
        return 10;
    release_pointer(out);
    release_pointer(other);
    errno = 0;
    if (allocate_zeroed(SIZE_MAX, 2) || errno != ENOMEM)
        return 11;

    /* glibc DSO allocation crosses the same ownership boundary. */
    char *string = strdup("library allocation");
    if (!string || strcmp(string, "library allocation"))
        return 12;
    release_pointer(string);
    out = reallocarray(NULL, 3, 17);
    if (!out || (tracked && malloc_usable_size(out) != 51))
        return 13;
    release_pointer(out);
    const long page = sysconf(_SC_PAGESIZE);
    out = pvalloc(11);
    if (!out || (uintptr_t)out % (size_t)page || (tracked && malloc_usable_size(out) != (size_t)page))
        return 14;
    release_pointer(out);
    out = valloc(11);
    if (!out || (uintptr_t)out % (size_t)page)
        return 15;
    release_pointer(out);
    return 0;
}

static void *allocate_in_thread(void *unused)
{
    (void)unused;
    for (size_t i = 0; i < 10000; ++i) {
        void *data = allocate_pointer(31);
        if (!data)
            return (void *)(uintptr_t)1;
        void *replacement = resize_pointer(data, 51);
        if (!replacement)
            return (void *)(uintptr_t)1;
        release_pointer(replacement);
    }
    return NULL;
}

static int concurrent(void)
{
    pthread_t worker;
    if (pthread_create(&worker, NULL, allocate_in_thread, NULL))
        return 1;
    for (size_t i = 0; i < 8; ++i) {
        int status;
        const pid_t pid = fork();
        if (!pid) {
            void *data = allocate_pointer(41);
            release_pointer(data);
            _exit(data ? 0 : 2);
        }
        if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status) || WEXITSTATUS(status))
            return 3;
    }
    void *result;
    return pthread_join(worker, &result) || result ? 4 : 0;
}

static int slab_full(void)
{
    static void *blocks[16389];
    int canaries = 0;
    const size_t page = (size_t)sysconf(_SC_PAGESIZE);
    for (size_t i = 0; i < sizeof(blocks) / sizeof(*blocks); ++i) {
        blocks[i] = allocate_pointer(32);
        if (!blocks[i] || malloc_usable_size(blocks[i]) != 32)
            return 1;
        if ((uintptr_t)blocks[i] % page != page - 32)
            ++canaries;
    }
    for (size_t i = 0; i < sizeof(blocks) / sizeof(*blocks); ++i)
        release_pointer(blocks[i]);
    return canaries >= 4 ? 0 : 2;
}

static int sampled(void)
{
    size_t previous = 0;
    int found = 0;
    for (size_t i = 0; i < 10000; ++i) {
        void *data = allocate_pointer(47);
        if (!data)
            return 1;
        const int guarded = malloc_usable_size(data) == 47;
        release_pointer(data);
        if (guarded) {
            if (found && i - previous != 5000)
                return 2;
            previous = i;
            ++found;
        }
    }
    return found == 2 ? 0 : 3;
}

static int stop_case(const char *name)
{
    int local = 0;
    if (!strcmp(name, "invalid")) {
        release_pointer(&local);
        return 99;
    }
    const int page_overflow = !strcmp(name, "page-overflow");
    unsigned char *data = allocate_pointer(page_overflow ? 32 : 31);
    if (!data)
        return 99;
    volatile unsigned char *bytes = data;
    if (!strcmp(name, "double") || !strcmp(name, "uaf")) {
        const uintptr_t address = (uintptr_t)data;
        release_pointer(data);
        if (!strcmp(name, "double"))
            release_pointer((void *)address);
        else
            *(volatile unsigned char *)address = 17;
    } else {
        const ptrdiff_t offset = !strcmp(name, "underflow") ? -1 : 31 + page_overflow;
        bytes[offset] ^= 0xff;
        release_pointer(data);
    }
    return 99;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 98;
    const char *name = argv[1];
    if (!strcmp(name, "api") || !strcmp(name, "native"))
        return api(!strcmp(name, "api"));
    if (!strcmp(name, "threads"))
        return concurrent();
    if (!strcmp(name, "full"))
        return slab_full();
    if (!strcmp(name, "sample"))
        return sampled();
    return stop_case(name);
}
#else
int main(void) { return 0; }
#endif
