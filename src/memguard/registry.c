// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <errno.h>
#include <pthread.h>
#include <sys/mman.h>

enum { shard_count = 64, bucket_count = 64, shard_budget = 1024 * 1024 };

struct entry {
    struct mg_block block;
    enum mg_state state;
    size_t charge;
    struct entry *bucket_next;
    struct entry *queue_next;
};

struct shard {
    pthread_mutex_t lock;
    struct entry *buckets[bucket_count];
    struct entry *available;
    struct entry *oldest;
    struct entry *newest;
    size_t bytes;
};

/* Zero-initialized normal mutexes have the glibc PTHREAD_MUTEX_INITIALIZER layout. */
static struct shard shards[shard_count];

static size_t pointer_hash(const void *pointer)
{
    uintptr_t value = (uintptr_t)pointer >> 4;
    value ^= value >> 12;
    value *= UINT32_C(0x9e3779b1);
    return value ^ (value >> 16);
}

static struct shard *shard_for(const void *pointer)
{
    return &shards[pointer_hash(pointer) % shard_count];
}

static struct entry **lookup(struct shard *shard, const void *pointer)
{
    struct entry **link = &shard->buckets[(pointer_hash(pointer) / shard_count) % bucket_count];
    while (*link && (*link)->block.user != pointer)
        link = &(*link)->bucket_next;
    return link;
}

static struct entry *take_entry(struct shard *shard)
{
    pthread_mutex_lock(&shard->lock);
    struct entry *entry = shard->available;
    if (entry)
        shard->available = entry->queue_next;
    pthread_mutex_unlock(&shard->lock);
    if (entry)
        return entry;

    struct entry *page = mmap(NULL, mg_page_size, PROT_READ | PROT_WRITE,
                              MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED)
        return NULL;
    const size_t count = mg_page_size / sizeof(*page);
    pthread_mutex_lock(&shard->lock);
    for (size_t i = 1; i < count; ++i) {
        page[i].queue_next = shard->available;
        shard->available = &page[i];
    }
    pthread_mutex_unlock(&shard->lock);
    return page;
}

void *mg_registry_allocate(size_t size, size_t alignment)
{
    const size_t margin = MG_REDZONE * 2 + alignment - 1;
    if (margin > PTRDIFF_MAX || size > (size_t)PTRDIFF_MAX - margin) {
        errno = ENOMEM;
        return NULL;
    }
    const size_t total = size + margin;
    void *base = mg_real_malloc(total, MG_ALIGNMENT);
    if (!base)
        return NULL;
    const uintptr_t candidate = (uintptr_t)base + MG_REDZONE;
    unsigned char *user = (unsigned char *)(candidate + ((-candidate) & (alignment - 1)));
    struct shard *shard = shard_for(user);
    struct entry *entry = take_entry(shard);
    if (!entry) {
        mg_real_free(base);
        errno = ENOMEM;
        return NULL;
    }

    *entry = (struct entry){
        .block = {base, user, size, alignment, MG_REDZONE, MG_REDZONE},
        .state = MG_LIVE,
        .charge = total + sizeof(*entry),
    };
    mg_canary_fill(&entry->block);
    mg_poison(&entry->block);
    pthread_mutex_lock(&shard->lock);
    struct entry **link = lookup(shard, user);
    const bool collision = *link != NULL;
    if (!collision)
        *link = entry;
    pthread_mutex_unlock(&shard->lock);
    if (collision)
        mg_stop("registry address collision", user);
    return user;
}

static struct entry *require_state(struct shard *shard, void *pointer, enum mg_state expected)
{
    struct entry *entry = *lookup(shard, pointer);
    if (!entry || entry->state != expected) {
        pthread_mutex_unlock(&shard->lock);
        mg_stop(entry ? "allocation is not live" : "unknown allocation", pointer);
    }
    return entry;
}

size_t mg_registry_access(void *pointer, bool claim)
{
    struct shard *shard = shard_for(pointer);
    pthread_mutex_lock(&shard->lock);
    struct entry *entry = require_state(shard, pointer, MG_LIVE);
    if (claim)
        entry->state = MG_BUSY;
    const size_t size = entry->block.size;
    pthread_mutex_unlock(&shard->lock);
    return size;
}

void mg_registry_restore(void *pointer)
{
    struct shard *shard = shard_for(pointer);
    pthread_mutex_lock(&shard->lock);
    require_state(shard, pointer, MG_BUSY)->state = MG_LIVE;
    pthread_mutex_unlock(&shard->lock);
}

static struct entry *detach_oldest(struct shard *shard)
{
    struct entry *entry = shard->oldest;
    if (!mg_canary_valid(&entry->block) || !mg_poison_valid(&entry->block)) {
        const void *user = entry->block.user;
        pthread_mutex_unlock(&shard->lock);
        mg_stop("quarantined allocation was modified", user);
    }
    shard->oldest = entry->queue_next;
    if (!shard->oldest)
        shard->newest = NULL;
    shard->bytes -= entry->charge;
    *lookup(shard, entry->block.user) = entry->bucket_next;
    entry->state = MG_EVICTING;
    return entry;
}

static void free_detached(struct shard *shard, struct entry *entries)
{
    while (entries) {
        struct entry *entry = entries;
        entries = entry->queue_next;
        mg_real_free(entry->block.base);
        pthread_mutex_lock(&shard->lock);
        entry->queue_next = shard->available;
        shard->available = entry;
        pthread_mutex_unlock(&shard->lock);
    }
}

void mg_registry_release(void *pointer, enum mg_state expected)
{
    struct shard *shard = shard_for(pointer);
    pthread_mutex_lock(&shard->lock);
    struct entry *entry = require_state(shard, pointer, expected);
    entry->state = MG_FREEING;
    if (!mg_canary_valid(&entry->block)) {
        pthread_mutex_unlock(&shard->lock);
        mg_stop("allocation boundary was modified", pointer);
    }

    struct entry *detached = NULL;
    if (entry->charge > shard_budget) {
        *lookup(shard, pointer) = entry->bucket_next;
        entry->state = MG_EVICTING;
        entry->queue_next = NULL;
        detached = entry;
    } else {
        mg_poison(&entry->block);
        entry->state = MG_QUARANTINED;
        entry->queue_next = NULL;
        if (shard->newest)
            shard->newest->queue_next = entry;
        else
            shard->oldest = entry;
        shard->newest = entry;
        shard->bytes += entry->charge;
        while (shard->bytes > shard_budget) {
            struct entry *oldest = detach_oldest(shard);
            oldest->queue_next = detached;
            detached = oldest;
        }
    }
    pthread_mutex_unlock(&shard->lock);
    free_detached(shard, detached);
}

void mg_registry_lock_all(void)
{
    for (size_t i = 0; i < shard_count; ++i)
        pthread_mutex_lock(&shards[i].lock);
}

static void restore_shard_after_fork(struct shard *shard)
{
    for (size_t b = 0; b < bucket_count; ++b)
        for (struct entry *e = shard->buckets[b]; e; e = e->bucket_next)
            if (e->state == MG_BUSY)
                e->state = MG_LIVE;
}

void mg_registry_unlock_all(bool child)
{
    for (size_t i = shard_count; i != 0; --i) {
        struct shard *shard = &shards[i - 1];
        if (child)
            restore_shard_after_fork(shard);
        pthread_mutex_unlock(&shard->lock);
    }
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
