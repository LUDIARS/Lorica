// Domain: memory-guard
#ifndef LORICA_MEMGUARD_H
#define LORICA_MEMGUARD_H

/* The mode is selected for an entire executable by lorica_enable_memguard. */
enum lorica_memguard_mode {
    LORICA_MEMGUARD_OFF,
    LORICA_MEMGUARD_CANARY,
    LORICA_MEMGUARD_GUARD_PAGE,
    LORICA_MEMGUARD_SAMPLED
};

#endif
