// Domain: memory-guard
#ifndef LORICA_MEMGUARD_INTERNAL_H
#define LORICA_MEMGUARD_INTERNAL_H

#ifdef __linux__
#include <lorica/memguard.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MG_EXPORT __attribute__((visibility("default")))
#define MG_TLS _Thread_local __attribute__((tls_model("initial-exec")))
#define MG_ALIGNMENT ((alignof(max_align_t) > 16) ? alignof(max_align_t) : 16)
#define MG_REDZONE 16u

enum mg_state { MG_UNUSED, MG_LIVE, MG_BUSY, MG_FREEING, MG_QUARANTINED, MG_EVICTING };

/* Describes a tracked allocation's payload and redzone layout. */
struct mg_block {
    void *base;
    unsigned char *user;
    size_t size;
    size_t alignment;
    size_t front;
    size_t rear;
};

_Noreturn void mg_stop(const char *reason, const void *pointer);

extern int mg_mode;
extern size_t mg_page_size;
extern MG_TLS unsigned int mg_in_hook;
void mg_initialize(void);
void *mg_real_malloc(size_t size, size_t alignment);
void mg_real_free(void *pointer);
void *mg_real_realloc(void *pointer, size_t size);
size_t mg_real_usable(void *pointer);

bool mg_boot_contains(const void *pointer);
void *mg_boot_allocate(size_t size, size_t alignment);
size_t mg_boot_size(const void *pointer);

void mg_canary_seed(void);
void mg_canary_fill(const struct mg_block *block);
bool mg_canary_valid(const struct mg_block *block);
void mg_poison(const struct mg_block *block);
bool mg_poison_valid(const struct mg_block *block);

void *mg_registry_allocate(size_t size, size_t alignment);
size_t mg_registry_access(void *pointer, bool claim);
void mg_registry_restore(void *pointer);
void mg_registry_release(void *pointer, enum mg_state expected);
void mg_registry_lock_all(void);
void mg_registry_unlock_all(bool child);

void mg_slot_initialize(void);
bool mg_slot_contains(const void *pointer);
void *mg_slot_allocate(size_t size, size_t alignment);
size_t mg_slot_access(void *pointer, bool claim);
void mg_slot_restore(void *pointer);
void mg_slot_release(void *pointer, enum mg_state expected);
void mg_slot_lock(void);
void mg_slot_unlock(bool child);

#endif
#endif
