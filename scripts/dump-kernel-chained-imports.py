#!/usr/bin/env python3
"""Print the symbol names in a kernel Mach-O's chained-fixups import table."""
import struct
import sys
from pathlib import Path

LC_DYLD_CHAINED_FIXUPS = 0x80000034


def main():
    data = Path(sys.argv[1]).read_bytes()
    if struct.unpack_from("<I", data, 0)[0] != 0xfeedfacf:
        raise SystemExit("not a 64-bit Mach-O")
    ncmds = struct.unpack_from("<I", data, 16)[0]
    off = 32
    fixups = None
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == LC_DYLD_CHAINED_FIXUPS:
            _, _, fixups, _ = struct.unpack_from("<IIII", data, off)
            break
        off += size
    if fixups is None:
        print("no LC_DYLD_CHAINED_FIXUPS")
        return
    _, starts, imports_off, symbols_off, count, fmt, _ = struct.unpack_from(
        "<7I", data, fixups
    )
    print(f"fixups={fixups:#x} starts={starts:#x} imports={count} fmt={fmt}")
    names = fixups + symbols_off
    table = fixups + imports_off
    for index in range(count):
        addend = 0
        if fmt == 1:
            entry = struct.unpack_from("<I", data, table + index * 4)[0]
            lib = entry & 0xFF
            weak = (entry >> 8) & 1
            name_offset = entry >> 9
        elif fmt == 2:
            entry, addend = struct.unpack_from("<Ii", data, table + index * 8)
            lib = entry & 0xFF
            weak = (entry >> 8) & 1
            name_offset = entry >> 9
        elif fmt == 3:
            entry, addend = struct.unpack_from("<Qq", data, table + index * 16)
            lib = entry & 0xFFFF
            weak = (entry >> 16) & 1
            name_offset = (entry >> 32) & 0xFFFFFFFF
        else:
            raise SystemExit(f"unsupported chained import format {fmt}")
        end = data.index(0, names + name_offset)
        name = data[names + name_offset:end].decode("utf-8", "replace")
        print(f"{index:4d} lib={lib} weak={weak} addend={addend:+#x} {name}")


if __name__ == "__main__":
    main()
