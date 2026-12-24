// Domain: memory-guard
// @implements SPEC-LR-VERIFY
#ifdef __linux__
#include "internal.h"

#include <errno.h>

int main(void)
{
    void *first = mg_boot_allocate(0, MG_ALIGNMENT);
    void *second = mg_boot_allocate(37, 256);
    if (!first || !second || first == second || !mg_boot_contains(first) ||
        (uintptr_t)second % 256 != 0 || mg_boot_size(first) != 0 || mg_boot_size(second) != 37)
        return 1;
    if (mg_boot_allocate(64 * 1024, MG_ALIGNMENT) || errno != ENOMEM)
        return 2;
    return mg_boot_size(second) == 37 ? 0 : 3;
}
#else
int main(void) { return 0; }
#endif
