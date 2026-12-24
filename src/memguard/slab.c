// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

enum { sampled_slots = 128, guard_slots_max = 16384 };

struct slot {
    struct mg_block block;
    enum mg_state state;
    struct slot *next;
};

static pthread_mutex_t lock;
static struct slot *slots;
static struct slot *oldest;
static struct slot *newest;
static unsigned char *slab;
static size_t slab_size;
static size_t slot_count;
static size_t activated;

static size_t guard_slots(void)
{
    const int fd = open("/proc/sys/vm/max_map_count", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        mg_stop("cannot open Linux VMA limit", NULL);

    char value[32];
    const ssize_t length = read(fd, value, sizeof(value));
    close(fd);
    size_t limit = 0;
    if (length <= 0)
        mg_stop("cannot read Linux VMA limit", NULL);
    for (ssize_t i = 0; i < length && value[i] >= '0' && value[i] <= '9'; ++i) {
        limit = limit * 10 + (unsigned int)(value[i] - '0');
        if (limit >= guard_slots_max * 4)
            return guard_slots_max;
    }
    if (limit < 4)
        mg_stop("invalid Linux VMA limit", NULL);
    return limit / 4;
}

void mg_slot_initialize(void)
{
    slot_count = mg_mode == LORICA_MEMGUARD_SAMPLED ? sampled_slots : guard_slots();
    const size_t pages = slot_count * 2 + 1;
    if (mg_page_size > PTRDIFF_MAX / pages)
        mg_stop("guard slab size overflow", NULL);
    slab_size = pages * mg_page_size;
    slab = mmap(NULL, slab_size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    slots = mmap(NULL, slot_count * sizeof(*slots), PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (slab == MAP_FAILED || slots == MAP_FAILED)
        mg_stop("cannot reserve guard slab", NULL);
}

bool mg_slot_contains(const void *pointer)
{
    return (uintptr_t)pointer - (uintptr_t)slab < slab_size;
}

static struct slot *next_slot(void)
{
    if (activated < slot_count)
        return &slots[activated++];
    struct slot *slot = oldest;
    if (slot) {
        slot->state = MG_EVICTING;
        oldest = slot->next;
        if (!oldest)
            newest = NULL;
    }
    return slot;
}

static void protect(void *page, int permissions)
{
    if (mprotect(page, mg_page_size, permissions)) {
        pthread_mutex_unlock(&lock);
        mg_stop("cannot change guard page protection", page);
    }
}

void *mg_slot_allocate(size_t size, size_t alignment)
{
    if (size > mg_page_size || alignment > mg_page_size)
        return NULL;
    pthread_mutex_lock(&lock);
    struct slot *slot = next_slot();
    if (!slot) {
        pthread_mutex_unlock(&lock);
        return NULL;
    }

    unsigned char *page = slab + (2 * (size_t)(slot - slots) + 1) * mg_page_size;
    unsigned char *end = page + mg_page_size;
    const size_t span = size ? size : 1;
    unsigned char *user = (unsigned char *)((uintptr_t)(end - span) & ~(uintptr_t)(alignment - 1));
    const size_t front_space = (size_t)(user - page);
    protect(page, PROT_READ | PROT_WRITE);
    slot->block = (struct mg_block){
        page, user, size, alignment, front_space < MG_REDZONE ? front_space : MG_REDZONE,
        (size_t)(end - (user + size)),
    };
    mg_canary_fill(&slot->block);
    mg_poison(&slot->block);
    slot->state = MG_LIVE;
    pthread_mutex_unlock(&lock);
    return user;
}

static struct slot *require_state(void *pointer, enum mg_state expected)
{
    const size_t page = ((uintptr_t)pointer - (uintptr_t)slab) / mg_page_size;
    struct slot *slot = (page % 2 == 1 && page / 2 < activated) ? &slots[page / 2] : NULL;
    if (!slot || slot->block.user != pointer || slot->state != expected) {
        pthread_mutex_unlock(&lock);
        mg_stop("invalid or non-live guard allocation", pointer);
    }
    return slot;
}

size_t mg_slot_access(void *pointer, bool claim)
{
    pthread_mutex_lock(&lock);
    struct slot *slot = require_state(pointer, MG_LIVE);
    if (claim)
        slot->state = MG_BUSY;
    const size_t size = slot->block.size;
    pthread_mutex_unlock(&lock);
    return size;
}

void mg_slot_restore(void *pointer)
{
    pthread_mutex_lock(&lock);
    require_state(pointer, MG_BUSY)->state = MG_LIVE;
    pthread_mutex_unlock(&lock);
}

void mg_slot_release(void *pointer, enum mg_state expected)
{
    pthread_mutex_lock(&lock);
    struct slot *slot = require_state(pointer, expected);
    slot->state = MG_FREEING;
    if (!mg_canary_valid(&slot->block)) {
        pthread_mutex_unlock(&lock);
        mg_stop("guard allocation boundary was modified", pointer);
    }
    protect(slot->block.base, PROT_NONE);
    if (madvise(slot->block.base, mg_page_size, MADV_DONTNEED)) {
        pthread_mutex_unlock(&lock);
        mg_stop("cannot discard guard allocation page", pointer);
    }
    slot->state = MG_QUARANTINED;
    slot->next = NULL;
    if (newest)
        newest->next = slot;
    else
        oldest = slot;
    newest = slot;
    pthread_mutex_unlock(&lock);
}

void mg_slot_lock(void)
{
    pthread_mutex_lock(&lock);
}

void mg_slot_unlock(bool child)
{
    if (child)
        for (size_t i = 0; i < activated; ++i)
            if (slots[i].state == MG_BUSY)
                slots[i].state = MG_LIVE;
    pthread_mutex_unlock(&lock);
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
