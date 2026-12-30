#!/usr/bin/env python3
"""Paint a blue square at the TB371FC macOS 27 kernel entry.

The macOS 27 kernel is stripped, so scripts/patch-xnu-entry-probe.py cannot
locate its symbols and is not applied by the payload step.  The Mach-O
LC_UNIXTHREAD entry pc is still present: it is a branch-only entry followed
by zero padding.  This script redirects that branch through a small
position-independent stub in the padding.  The stub reads the video geometry
from the Darwin boot_args in x0, paints a 24x24 blue square in slot 1
(x = width - 84, y = height - 48, BGRA 0xFF0000FF) and then branches to the
original kernel entry target.

This is a bring-up probe only; it does not change kernel behaviour.
"""
import struct
import sys
from pathlib import Path

# ldr x9,[x0,#0x38]; ldr x10,[x0,#0x40]; ldr x11,[x0,#0x48]; ldr x12,[x0,#0x28]
# subs x10,x10,#84; b.lo skip; subs x11,x11,#48; b.lo skip
# madd x11,x11,x9,x12; add x11,x11,x10,lsl#2
# movz w13,#0xFF; movk w13,#0xFF00,lsl#16; mov x14,#24
# row: mov x15,#96; col: subs x15,x15,#4; str w13,[x11,x15]; b.ne col
# add x11,x11,x9; subs x14,x14,#1; b.ne row
# skip: b <original entry target>
STUB_WORDS = (
    0xF9401C09, 0xF940200A, 0xF940240B, 0xF940140C,
    0xF101514A, 0x540001E3, 0xF100C16B, 0x540001A3,
    0x9B09316B, 0x8B0A096B, 0x52801FED, 0x72BFE00D,
    0xD280030E, 0xD2800C0F, 0xF10011EF, 0xB82F696D,
    0x54FFFFC1, 0x8B09016B, 0xF10005CE, 0x54FFFF41,
)
STUB_BYTES = 4 * (len(STUB_WORDS) + 1)


def branch(from_va, to_va):
    delta = to_va - from_va
    if delta % 4 or not -(1 << 25) <= (delta // 4) < (1 << 25):
        raise SystemExit(f"branch {from_va:#x} -> {to_va:#x} is out of range")
    return 0x14000000 | ((delta // 4) & 0x03FFFFFF)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: patch-tb371fc-entry-blue.py KERNEL.macho")
    path = Path(sys.argv[1])
    data = bytearray(path.read_bytes())
    magic, = struct.unpack_from("<I", data, 0)
    if magic != 0xFEEDFACF:
        raise SystemExit("not a 64-bit little-endian Mach-O kernel")
    ncmds = struct.unpack_from("<I", data, 16)[0]
    segments = []
    entry = None
    offset = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, offset)
        if size < 8:
            raise SystemExit("malformed load command")
        if cmd == 0x19:  # LC_SEGMENT_64
            name, vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<16sQQQQ", data, offset + 8)
            segments.append((vmaddr, vmsize, fileoff, filesize, name.rstrip(b"\0").decode("ascii", "replace")))
        elif cmd == 0x5:  # LC_UNIXTHREAD
            entry = struct.unpack_from("<Q", data, offset + 16 + 32 * 8)[0]
        offset += size
    if entry is None:
        raise SystemExit("no LC_UNIXTHREAD entry")

    def file_offset(va):
        for vmaddr, vmsize, fileoff, filesize, name in segments:
            if vmaddr <= va < vmaddr + min(vmsize, filesize):
                return fileoff + (va - vmaddr)
        raise SystemExit(f"entry {va:#x} is not in a file-backed segment")

    entry_offset = file_offset(entry)
    first = struct.unpack_from("<I", data, entry_offset)[0]
    if first >> 26 != 0b000101:
        raise SystemExit(f"kernel entry {entry:#x} is not a branch-only entry ({first:#010x})")
    imm = first & 0x03FFFFFF
    if imm & (1 << 25):
        imm -= 1 << 26
    target = entry + imm * 4
    cave = entry + 4
    for index in range(STUB_BYTES // 4):
        if struct.unpack_from("<I", data, entry_offset + 4 + 4 * index)[0] != 0:
            raise SystemExit(f"entry padding at {cave + 4 * index:#x} is not empty")

    struct.pack_into("<I", data, entry_offset, branch(entry, cave))
    for index, word in enumerate(STUB_WORDS):
        struct.pack_into("<I", data, entry_offset + 4 + 4 * index, word)
    last = entry_offset + 4 + 4 * len(STUB_WORDS)
    struct.pack_into("<I", data, last, branch(cave + 4 * len(STUB_WORDS), target))
    path.write_bytes(data)
    print(f"blue entry probe: entry {entry:#x} -> cave {cave:#x} -> original {target:#x}")


if __name__ == "__main__":
    main()
