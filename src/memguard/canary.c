// Domain: memory-guard
// @implements SPEC-LR-MEMGUARD
#ifdef __linux__
#include "internal.h"

#include <errno.h>
#include <string.h>
#include <sys/random.h>

static unsigned char seed[32];

void mg_canary_seed(void)
{
    size_t used = 0;
    while (used < sizeof(seed)) {
        const ssize_t received = getrandom(seed + used, sizeof(seed) - used, 0);
        if (received < 0 && errno == EINTR)
            continue;
        if (received <= 0)
            mg_stop("cannot obtain canary entropy", NULL);
        used += (size_t)received;
    }
}

static unsigned char canary_byte(const unsigned char *user, size_t index, size_t side)
{
    const uintptr_t address = (uintptr_t)user;
    const size_t shift = (index % sizeof(address)) * 8;
    return seed[(index + (address >> 4) + side) % sizeof(seed)] ^
           (unsigned char)(address >> shift);
}

void mg_canary_fill(const struct mg_block *block)
{
    unsigned char *front = block->user - block->front;
    unsigned char *rear = block->user + block->size;
    for (size_t i = 0; i < block->front; ++i)
        front[i] = canary_byte(block->user, i, 0);
    for (size_t i = 0; i < block->rear; ++i)
        rear[i] = canary_byte(block->user, i, sizeof(seed) / 2);
}

bool mg_canary_valid(const struct mg_block *block)
{
    if ((uintptr_t)block->user % block->alignment != 0)
        return false;
    const unsigned char *front = block->user - block->front;
    const unsigned char *rear = block->user + block->size;
    for (size_t i = 0; i < block->front; ++i)
        if (front[i] != canary_byte(block->user, i, 0))
            return false;
    for (size_t i = 0; i < block->rear; ++i)
        if (rear[i] != canary_byte(block->user, i, sizeof(seed) / 2))
            return false;
    return true;
}

void mg_poison(const struct mg_block *block)
{
    memset(block->user, 0xa5, block->size);
}

bool mg_poison_valid(const struct mg_block *block)
{
    for (size_t i = 0; i < block->size; ++i)
        if (block->user[i] != 0xa5)
            return false;
    return true;
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
