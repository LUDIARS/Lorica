"""Inspect mitigation and sanitizer metadata; never execute the artifact.

This cannot prove every object was instrumented or establish memory safety.
Only PE32+ x64 and ELF executables are supported. Python standard library only.
"""
import argparse
import os
from pathlib import Path
import re
import struct
import subprocess
import sys


def pe_rva_reader(data, pe, optional, optional_size):
    """Resolve import RVAs only within file-backed portions of the image."""
    count, = struct.unpack_from("<H", data, pe + 6)
    headers_end, = struct.unpack_from("<I", data, optional + 60)
    table = optional + optional_size
    if table + 40 * count > len(data) or headers_end > len(data):
        raise ValueError("truncated PE section table")
    ranges = [(0, headers_end, 0)]
    for section in range(table, table + 40 * count, 40):
        virtual_size, rva, raw_size, raw = struct.unpack_from("<IIII", data, section + 8)
        if raw_size and raw + raw_size > len(data):
            raise ValueError("truncated PE section data")
        ranges.append((rva, min(virtual_size or raw_size, raw_size), raw))

    def read(rva, size):
        for start, length, raw in ranges:
            relative = rva - start
            if 0 <= relative < length and size <= length - relative:
                offset = raw + relative
                return offset, raw + length
        raise ValueError("PE import RVA is outside file-backed sections")

    return read


def verify_pe_imports(data, pe, optional, optional_size):
    """Reject sanitizer DLL names in the standard and delay import tables."""
    count, = struct.unpack_from("<I", data, optional + 108)
    if count > (optional_size - 112) // 8:
        raise ValueError("truncated PE data directories")
    for index, width, name_field in ((1, 20, 12), (13, 32, 4)):
        if count <= index:
            continue
        rva, size = struct.unpack_from("<II", data, optional + 112 + 8 * index)
        if not rva and not size:
            continue
        if not rva or size < width:
            raise ValueError("invalid PE import directory")
        read = pe_rva_reader(data, pe, optional, optional_size)
        start, _ = read(rva, size)
        for offset in range(start, start + size - width + 1, width):
            if not any(data[offset:offset + width]):
                break
            if index == 13 and struct.unpack_from("<I", data, offset)[0] != 1:
                raise ValueError("unsupported PE delay import descriptor")
            name_rva, = struct.unpack_from("<I", data, offset + name_field)
            if not name_rva:
                raise ValueError("missing PE import name")
            name, end = read(name_rva, 1)
            terminator = data.find(b"\0", name, min(end, name + 4096))
            if terminator <= name:
                raise ValueError("missing or unterminated PE import name")
            dll = data[name:terminator].decode("ascii")
            basename = re.split(r"[/\\]", dll)[-1]
            if re.fullmatch(
                    r"(?:lib)?(?:clang_rt\.)?(?:asan|ubsan|tsan|lsan|msan|hwasan)(?:[-_][\w.-]+)?\.dll",
                    basename, re.IGNORECASE):
                raise ValueError(f"sanitizer runtime import: {dll}")
        else:
            raise ValueError("unterminated PE import table")


def verify_pe(data):
    """Check executable type, sanitizer imports and PE mitigation flags."""
    if len(data) < 64:
        raise ValueError("truncated DOS header")
    pe = struct.unpack_from("<I", data, 60)[0]
    if pe > len(data) - 24 or data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("invalid PE header")
    machine, = struct.unpack_from("<H", data, pe + 4)
    optional_size, characteristics = struct.unpack_from("<HH", data, pe + 20)
    optional = pe + 24
    if optional_size < 112 or optional_size > len(data) - optional:
        raise ValueError("truncated PE optional header")
    magic, = struct.unpack_from("<H", data, optional)
    if machine != 0x8664 or magic != 0x20B or characteristics & 0x2000 or not characteristics & 2:
        raise ValueError("only x64 PE32+ executables are supported")
    verify_pe_imports(data, pe, optional, optional_size)
    flags, = struct.unpack_from("<H", data, optional + 70)
    required = {"ASLR": 0x40, "high-entropy ASLR": 0x20, "NX": 0x100, "CFG marker": 0x4000}
    missing = [name for name, mask in required.items() if not flags & mask]
    if missing:
        raise ValueError("missing PE flags: " + ", ".join(missing))
    print("PE mitigation flags present (CFG tables/instruction coverage not verified)")


def verify_elf(path, readelf):
    """Check ELF dynamic metadata and mitigation headers via trusted readelf."""
    result = subprocess.run(
        [readelf, "--wide", "--file-header", "--program-headers", "--dynamic", "--dyn-syms", str(path)],
        text=True, encoding="utf-8", errors="replace", capture_output=True,
        check=True, timeout=30, env={**os.environ, "LC_ALL": "C"})
    output = result.stdout
    # Dynamic entries by tag, so text in RUNPATH or SONAME strings matches nothing.
    entries = re.findall(r"^\s*0x[0-9a-fA-F]+\s+\((\w+)\)[ \t]*(.*)$", output, re.M)
    for tag, value in entries:
        if tag != "NEEDED":
            continue
        library = re.fullmatch(r"(?:Shared library: )?\[([^\]]+)\]\s*", value)
        if library and re.fullmatch(
                r"lib(?:clang_rt\.)?(?:asan|ubsan|tsan|lsan|msan|hwasan)(?:[-_][\w.-]+)?\.so(?:\.\d+)*",
                library[1].rsplit("/", 1)[-1]):
            raise ValueError(f"sanitizer runtime dependency: {library[1]}")
    symbols = re.findall(r"^[ \t]*\d+:\s+[0-9a-fA-F]+\s+\d+\s+\S+\s+\S+\s+\S+\s+\S+\s+(\S+)",
                         output, re.M)
    for symbol in symbols:
        name = symbol.split("@", 1)[0]
        if re.fullmatch(r"__(?:asan|tsan|lsan|msan|hwasan)_init|__ubsan_handle_\w+", name):
            raise ValueError(f"sanitizer runtime symbol: {name}")
    if not re.search(r"Type:\s+DYN\b", output):
        raise ValueError("executable is not position independent")
    dynamic = dict(entries)
    # FLAGS_1 PIE distinguishes an executable from an ordinary shared library.
    if not re.search(r"\bPIE\b", dynamic.get("FLAGS_1", "")):
        raise ValueError("ELF PIE executable marker missing")
    stack = next((line.split() for line in output.splitlines() if line.lstrip().startswith("GNU_STACK")), None)
    if not stack or "E" in "".join(stack[6:-1]):
        raise ValueError("non-executable GNU_STACK required")
    relro = any(line.lstrip().startswith("GNU_RELRO") for line in output.splitlines())
    now = ("BIND_NOW" in dynamic or re.search(r"\bBIND_NOW\b", dynamic.get("FLAGS", ""))
           or re.search(r"\bNOW\b", dynamic.get("FLAGS_1", "")))
    if not relro or not now:
        raise ValueError("full RELRO requires GNU_RELRO and immediate binding")
    print("ELF PIE/NX-stack/full-RELRO metadata present (instruction coverage not verified)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--readelf", default="readelf", help="trusted readelf executable")
    args = parser.parse_args()
    path = args.binary.resolve(strict=True)
    with path.open("rb") as stream:
        magic = stream.read(4)
        stream.seek(0)
        if magic[:2] == b"MZ":
            # Restrict input allocation; this is an artifact inspector, not a public parser.
            if path.stat().st_size > 256 * 1024 * 1024:
                raise ValueError("PE inspection limit is 256 MiB")
            verify_pe(stream.read())
        elif magic == b"\x7fELF":
            verify_elf(path, args.readelf)
        else:
            raise ValueError("unsupported executable format")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error, subprocess.SubprocessError) as error:
        print(f"Lorica verification failed: {error}", file=sys.stderr)
        sys.exit(1)
