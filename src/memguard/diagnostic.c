#ifdef __linux__
#include "internal.h"

#include <unistd.h>

static char *copy_string(char *out, const char *input)
{
    while (*input)
        *out++ = *input++;
    return out;
}

_Noreturn void mg_stop(const char *reason, const void *pointer)
{
    static const char hex[] = "0123456789abcdef";
    char line[512];
    char *out = copy_string(line, "Lorica memguard: ");
    out = copy_string(out, reason);
    out = copy_string(out, " at 0x");
    const uintptr_t address = (uintptr_t)pointer;
    for (size_t n = sizeof(address) * 2; n != 0; --n)
        *out++ = hex[(address >> ((n - 1) * 4)) & 15u];
    *out++ = '\n';
    (void)write(STDERR_FILENO, line, (size_t)(out - line));
    _exit(134);
}
#else
typedef int lorica_memguard_non_linux_tu;
#endif
