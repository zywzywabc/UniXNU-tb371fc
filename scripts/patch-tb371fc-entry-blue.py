#!/usr/bin/env python3
"""Install visible early-boot probes in the stripped TB371FC macOS 27 kernel.

scripts/patch-xnu-entry-probe.py cannot be used here: it needs llvm-nm symbols
and the macOS 27 kernel is stripped.  This script finds the three instruction
sequences directly and uses the zero padding after the Mach-O LC_UNIXTHREAD
entry (the same cave layout as the upstream probe):

  stage 1, kernel entry (MMU off)      blue 24x24 square, slot 1
  stage 2, just before SCTLR_EL1.M=1   magenta 24x24 square, slot 2
  stage 3, after the MMU is enabled    wait 6 s, then PSCI SYSTEM_RESET

The colours go into the bottom-right status area painted by DarwinBoot's
green slot 0.  A reboot about six seconds after the magenta square proves the
CPU got through the MMU enable even though the framebuffer may no longer be
mapped.  This is a bring-up probe only.
"""
import struct
import sys
from pathlib import Path

STAGE1_WORDS = (
    0xF9401C09, 0xF940200A, 0xF940240B, 0xF940140C,
    0xF101514A, 0x540001E3, 0xF100C16B, 0x540001A3,
    0x9B09316B, 0x8B0A096B, 0x52801FED, 0x72BFE00D,
    0xD280030E, 0xD2800C0F, 0xF10011EF, 0xB82F696D,
    0x54FFFFC1, 0x8B09016B, 0xF10005CE, 0x54FFFF41,
)

STAGE2_WORDS = (
    0xF9401681, 0xB40002A1, 0xF9401E82, 0xF9402283,
    0xF9402684, 0xF100C063, 0x54000203, 0xF100C084,
    0x540001C3, 0x9B020481, 0x8B030821, 0x52801FE6,
    0x72BFFFE6, 0xD2800304, 0xD2800C03, 0xF1001063,
    0xB8236826, 0x54FFFFC1, 0x8B020021, 0xF1000484,
    0x54FFFF41, 0xD5033F9F, 0xD5181000, 0x14000000,
)

STAGE3_WORDS = (
    0xD2A00600, 0xD53BE021, 0xD29A0002, 0xF2A0DBA2,
    0xF2C00002, 0x8B020022, 0xD5033FDF, 0xD53BE021,
    0xEB02003F, 0x54FFFFA3, 0x52800120, 0x72B08000,
    0xAA1F03E1, 0xAA1F03E2, 0xAA1F03E3, 0xD4000003,
    0xD503205F, 0x17FFFFFF,
)

CAVE1 = 0x04
CAVE2 = 0x78
CAVE3 = 0xD8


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
            segments.append((vmaddr, vmsize, fileoff, filesize))
        elif cmd == 0x5:  # LC_UNIXTHREAD
            entry = struct.unpack_from("<Q", data, offset + 16 + 32 * 8)[0]
        offset += size
    if entry is None:
        raise SystemExit("no LC_UNIXTHREAD entry")

    def file_offset(va):
        for vmaddr, vmsize, fileoff, filesize in segments:
            if vmaddr <= va < vmaddr + min(vmsize, filesize):
                return fileoff + (va - vmaddr)
        raise SystemExit(f"{va:#x} is not in a file-backed segment")

    def word(va):
        return struct.unpack_from("<I", data, file_offset(va))[0]

    def write_word(va, value):
        struct.pack_into("<I", data, file_offset(va), value)

    def require_zero(va, count, what):
        for index in range(count):
            if word(va + 4 * index) != 0:
                raise SystemExit(f"{what} padding at {va + 4 * index:#x} is not empty")

    entry_offset = file_offset(entry)
    first = struct.unpack_from("<I", data, entry_offset)[0]
    if first >> 26 != 0b000101:
        raise SystemExit(f"kernel entry {entry:#x} is not a branch-only entry ({first:#010x})")
    imm = first & 0x03FFFFFF
    if imm & (1 << 25):
        imm -= 1 << 26
    start_first_cpu = entry + imm * 4

    matches = []
    for va in range(start_first_cpu, start_first_cpu + 0x1000, 4):
        if (word(va) == 0xD5181000 and word(va + 4) == 0xD5033FDF and
                word(va + 0x20) == 0xD2A00600 and word(va + 0x24) == 0xD5181040):
            matches.append(va)
    if len(matches) != 1:
        raise SystemExit(f"expected one SCTLR/ISB/CPACR/TCR sequence, found {len(matches)}")
    mmu_enable = matches[0]
    after_mmu = mmu_enable + 0x20

    cave1 = entry + CAVE1
    cave2 = entry + CAVE2
    cave3 = entry + CAVE3
    require_zero(cave1, len(STAGE1_WORDS) + 1, "stage 1")
    require_zero(cave2, len(STAGE2_WORDS), "stage 2")
    require_zero(cave3, len(STAGE3_WORDS), "stage 3")

    write_word(entry, branch(entry, cave1))
    for index, value in enumerate(STAGE1_WORDS):
        write_word(cave1 + 4 * index, value)
    write_word(cave1 + 4 * len(STAGE1_WORDS), branch(cave1 + 4 * len(STAGE1_WORDS), start_first_cpu))

    write_word(mmu_enable, branch(mmu_enable, cave2))
    for index, value in enumerate(STAGE2_WORDS):
        write_word(cave2 + 4 * index, value)
    write_word(cave2 + 4 * (len(STAGE2_WORDS) - 1), branch(cave2 + 4 * (len(STAGE2_WORDS) - 1), mmu_enable + 4))

    write_word(after_mmu, branch(after_mmu, cave3))
    for index, value in enumerate(STAGE3_WORDS):
        write_word(cave3 + 4 * index, value)

    path.write_bytes(data)
    print(f"probes: entry {entry:#x} -> {start_first_cpu:#x}; mmu {mmu_enable:#x}; after {after_mmu:#x}")


if __name__ == "__main__":
    main()
