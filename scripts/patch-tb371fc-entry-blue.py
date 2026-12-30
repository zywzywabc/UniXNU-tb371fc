#!/usr/bin/env python3
"""Install visible early-boot probes in the stripped TB371FC macOS 27 kernel.

scripts/patch-xnu-entry-probe.py cannot be used here: it needs llvm-nm symbols
and the macOS 27 payload kernel is stripped.  This script finds the two entry
instruction sequences directly and can install a timed PSCI reset probe at a
symbol address taken from the same build's unstripped kernel.  Those symbols
describe the native kernel before the payload relocation, so their addresses
are translated by the delta measured from `_start_first_cpu` to the final
entry code found in the stripped kernel:

  stage 1, kernel entry (MMU off)      blue 24x24 square, slot 1
  stage 2, just before SCTLR_EL1.M=1   magenta 24x24 square, slot 2
  reset probe, at --reset-symbol       wait --reset-delay s, then PSCI reset

The colours go into the bottom-right status area painted by DarwinBoot's
green slot 0.  The reset probe is a noreturn branch placed on the first
instruction of the chosen symbol, so it proves only that control reached the
symbol; it does not execute the symbol.  This is a bring-up probe only.
"""
import argparse
import struct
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

CAVE1 = 0x04
CAVE2 = 0x78
CAVE3 = 0xD8


def branch(from_va, to_va):
    delta = to_va - from_va
    if delta % 4 or not -(1 << 25) <= (delta // 4) < (1 << 25):
        raise SystemExit(f"branch {from_va:#x} -> {to_va:#x} is out of range")
    return 0x14000000 | ((delta // 4) & 0x03FFFFFF)


def movz_x(reg, imm16, hw=0):
    return 0xD2800000 | (hw << 21) | ((imm16 & 0xFFFF) << 5) | reg


def movk_x(reg, imm16, hw=0):
    return 0xF2800000 | (hw << 21) | ((imm16 & 0xFFFF) << 5) | reg


def reset_words(delay):
    ticks = 19_200_000 * delay
    return (
        0xD2A00600, 0xD53BE021,
        movz_x(2, ticks & 0xFFFF),
        movk_x(2, (ticks >> 16) & 0xFFFF, 1),
        movk_x(2, (ticks >> 32) & 0xFFFF, 2),
        0x8B020022, 0xD5033FDF, 0xD53BE021, 0xEB02003F, 0x54FFFFA3,
        0x52800120, 0x72B08000, 0xAA1F03E1, 0xAA1F03E2, 0xAA1F03E3,
        0xD4000003, 0xD503205F, 0x17FFFFFF,
    )


def load_symbols(path):
    symbols = {}
    for line in Path(path).read_text(errors="ignore").splitlines():
        parts = line.split()
        if len(parts) < 3:
            continue
        try:
            address = int(parts[0], 16)
        except ValueError:
            continue
        symbols.setdefault(parts[2], address)
    return symbols


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kernel")
    parser.add_argument("--symbols", help="nm -n output from the unstripped kernel of this build")
    parser.add_argument("--reset-symbol", default="_arm_vm_init")
    parser.add_argument("--reset-offset", type=lambda value: int(value, 0), default=0,
                        help="byte offset added to --reset-symbol (default: 0)")
    parser.add_argument("--reset-va", type=lambda value: int(value, 0),
                        help="final payload virtual address; overrides --reset-symbol/--reset-offset")
    parser.add_argument("--reset-delay", type=int, default=8)
    args = parser.parse_args()
    if not 1 <= args.reset_delay <= 3600:
        parser.error("--reset-delay must be in 1..3600")

    path = Path(args.kernel)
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
                return fileoff + (va - vmaddr), name
        raise SystemExit(f"{va:#x} is not in a file-backed segment")

    def word(va):
        return struct.unpack_from("<I", data, file_offset(va)[0])[0]

    def write_word(va, value):
        struct.pack_into("<I", data, file_offset(va)[0], value)

    def require_zero(va, count, what):
        for index in range(count):
            if word(va + 4 * index) != 0:
                raise SystemExit(f"{what} padding at {va + 4 * index:#x} is not empty")

    entry_offset = file_offset(entry)[0]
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

    cave1 = entry + CAVE1
    cave2 = entry + CAVE2
    cave3 = entry + CAVE3
    require_zero(cave1, len(STAGE1_WORDS) + 1, "stage 1")
    require_zero(cave2, len(STAGE2_WORDS), "stage 2")

    write_word(entry, branch(entry, cave1))
    for index, value in enumerate(STAGE1_WORDS):
        write_word(cave1 + 4 * index, value)
    write_word(cave1 + 4 * len(STAGE1_WORDS), branch(cave1 + 4 * len(STAGE1_WORDS), start_first_cpu))

    write_word(mmu_enable, branch(mmu_enable, cave2))
    for index, value in enumerate(STAGE2_WORDS):
        write_word(cave2 + 4 * index, value)
    write_word(cave2 + 4 * (len(STAGE2_WORDS) - 1), branch(cave2 + 4 * (len(STAGE2_WORDS) - 1), mmu_enable + 4))

    if args.reset_va is not None:
        target = args.reset_va
        if target % 4:
            raise SystemExit(f"reset address {target:#x} is not 4-byte aligned")
        try:
            _, target_segment = file_offset(target)
            if target_segment != "__TEXT_EXEC":
                raise SystemExit(
                    f"reset address {target:#x} is in {target_segment}, expected __TEXT_EXEC"
                )
            branch(target, cave3)
        except SystemExit as error:
            print(f"reset address {target:#x}: unusable ({error})")
        else:
            words = reset_words(args.reset_delay)
            require_zero(cave3, len(words), "reset")
            write_word(target, branch(target, cave3))
            for index, value in enumerate(words):
                write_word(cave3 + 4 * index, value)
            print(f"reset probe: {target:#x} ({target_segment}) -> {cave3:#x}, {args.reset_delay}s")
    elif args.symbols:
        symbols = load_symbols(args.symbols)
        native_start = symbols.get("_start_first_cpu")
        if native_start is None:
            raise SystemExit("_start_first_cpu is missing from the unstripped symbol table")
        symbol_delta = (start_first_cpu - native_start) & 0xFFFFFFFFFFFFFFFF
        print(f"native symbol delta: {native_start:#x} -> {start_first_cpu:#x} ({symbol_delta:#x})")
        chosen = None
        for name in (args.reset_symbol, "_machine_startup", "_kernel_bootstrap", "_arm_init"):
            native_target = symbols.get(name)
            if native_target is None:
                print(f"reset symbol {name}: not in symbols")
                continue
            target = (native_target + symbol_delta + args.reset_offset) & 0xFFFFFFFFFFFFFFFF
            try:
                target_offset, target_segment = file_offset(target)
                if target_segment != "__TEXT_EXEC":
                    raise SystemExit(
                        f"translated address {target:#x} is in {target_segment}, expected __TEXT_EXEC"
                    )
                check = branch(target, cave3)
            except SystemExit as error:
                print(f"reset symbol {name}: unusable ({error})")
                continue
            chosen = (name, target, target_segment, check)
            break
        if chosen is None:
            print("no usable reset symbol; skipping the symbol reset probe")
        else:
            name, target, target_segment, _ = chosen
            words = reset_words(args.reset_delay)
            require_zero(cave3, len(words), "reset")
            write_word(target, branch(target, cave3))
            for index, value in enumerate(words):
                write_word(cave3 + 4 * index, value)
            print(f"reset probe: {name} {target:#x} ({target_segment}) -> {cave3:#x}, {args.reset_delay}s")
    else:
        print("no --symbols supplied; skipping the symbol reset probe")

    path.write_bytes(data)
    print(f"entry probes: entry {entry:#x} -> {start_first_cpu:#x}; mmu {mmu_enable:#x}")


if __name__ == "__main__":
    main()
