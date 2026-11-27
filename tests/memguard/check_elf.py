"""Verify the public allocator ABI and the first executable dependency."""
from pathlib import Path
import re
import subprocess
import sys


def output(*arguments):
    return subprocess.check_output(arguments, text=True)


def needed(binary):
    dynamic = output("readelf", "-d", binary)
    return re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", dynamic)


def check(library, enabled, disabled):
    expected = set(("malloc calloc realloc free posix_memalign aligned_alloc memalign "
                    "valloc pvalloc reallocarray cfree malloc_usable_size").split())
    symbols = {line.split()[-1] for line in output("nm", "-D", "--defined-only", library).splitlines()}
    asserts = {
        f"allocator exports differ: {symbols}": symbols == expected,
        "DF_1_NOOPEN is required": "NOOPEN" in output("readelf", "-d", library),
        "the runtime links libstdc++ or Lorica contracts": not any(
            "stdc++" in name or "lorica_contracts" in name for name in needed(library)
        ),
        "memguard must precede libc": needed(enabled)[:1] == [Path(library).name],
        "off binary references memguard": "lorica_memguard" not in output("readelf", "-d", disabled)
        and "lorica_memguard" not in output("nm", disabled),
    }
    for diagnostic, valid in asserts.items():
        if not valid:
            raise SystemExit(diagnostic)


if __name__ == "__main__":
    check(*sys.argv[1:])
