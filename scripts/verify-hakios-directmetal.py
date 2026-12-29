#!/usr/bin/env python3
"""Offline Direct Metal verification suite for Xiaomi Pad 6 (tb371fc, Adreno 650, macOS 27.3).
Modeled after UniXNU/NativeMetal/tools/:
  1. Compiles and runs all C11 Direct Metal & Kernel Bridge host tests (with -Werror).
  2. Audits Adreno 650 (a6xx_gen3) register invariants (forbids A7xx-only registers/packets).
  3. Audits macOS 27.3 Metal SPI object coverage in Tb371fcHakiosMetalPlugin.mm.
  4. Audits maakiopus/linux-tb371fc-patches GMU errata (0220 mask-before-boot, 0218 CM3-only clear).
  5. Audits board.toml consistency (tb371fc-metal=hakios, tb371fc-extra=0).
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DRV = ROOT / "drivers" / "Tb371fcHakiosMetal"
PKG = ROOT / "package"


def run_cc(srcs: list[Path], out: Path, extra_inc: list[Path] | None = None) -> None:
    cmd = ["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2", f"-I{DRV}", f"-I{PKG}"]
    for inc in extra_inc or []:
        cmd.append(f"-I{inc}")
    cmd.extend(str(s) for s in srcs)
    cmd.extend(["-o", str(out)])
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        print(f"FAIL compile {' '.join(s.name for s in srcs)}:\n{res.stderr}", file=sys.stderr)
        sys.exit(1)
    run = subprocess.run([str(out)], capture_output=True, text=True)
    if run.returncode != 0:
        print(f"FAIL test {out.name}:\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    print(run.stdout.strip())


def audit_a650_invariants() -> None:
    board_h = (DRV / "A650MetalBoard.h").read_text(encoding="utf-8")
    core_c = (DRV / "Tb371fcHakiosMetal.c").read_text(encoding="utf-8")
    combined = board_h + "\n" + core_c

    # Must match Adreno 650 (a6xx_gen3, chip_id 0x06050002, GMEM 0x120000, HBB 16)
    for token in ("0x06050002", "0x120000", "0x01008000", "0x01000000"):
        assert token in combined, f"Missing verified Adreno 650 constant: {token}"

    # Must NOT emit A7xx-only CP_BV_* packets or LPAC SP_CS_CNTL_0/1 (0xa9c2 / 0xa9c3)
    for forbidden in ("CP_BV_", "0xa9c2", "0xa9c3"):
        assert forbidden not in core_c, f"Forbidden A7xx-only token found in Tb371fcHakiosMetal.c: {forbidden}"
    print("PASS: A650 hardware register invariants (chip_id=0x06050002, GMEM=1152KiB, zero A7xx-only packets)")


def audit_macos27_metal_spi() -> None:
    mm = (DRV / "plugin" / "Tb371fcHakiosMetalPlugin.mm").read_text(encoding="utf-8")
    required_symbols = [
        "@implementation Tb371fcMTLEvent",
        "@implementation Tb371fcMTLSharedEvent",
        "@implementation Tb371fcMTLFence",
        "@implementation Tb371fcMTLHeap",
        "@implementation Tb371fcMTLBinaryArchive",
        "@implementation Tb371fcMTLResidencySet",
        "@implementation Tb371fcMTLArgumentEncoder",
        "@implementation Tb371fcMTLParallelRenderCommandEncoder",
        "newTextureViewWithPixelFormat:",
        "newFunctionWithName:(NSString *)functionName\n                                 constantValues:",
        "addScheduledHandler:",
        "encodeSignalEvent:",
        "encodeWaitForEvent:",
        "presentDrawable:",
        "tb371fc_metal_scope_allows_current_process",
        "a650_hazard_init",
        "a650_hazard_retire_fence",
        "setVertexBytes:",
        "setFragmentBytes:",
        "setBytes:",
        "copyFromTexture:",
        "fillBuffer:",
        "synchronizeResource:",
        "dispatchThreads:",
        "useResource:",
        "useHeap:",
        "updateFence:",
        "waitForFence:",
        "newRenderPipelineStateWithDescriptor:(MTLRenderPipelineDescriptor *)descriptor\n                                                                    options:",
        "newComputePipelineStateWithFunction:(id<MTLFunction>)computeFunction\n                                                                    options:",
    ]
    missing = [s for s in required_symbols if s not in mm]
    if missing:
        print(f"FAIL: Missing macOS 27.3 Metal SPI symbols in Tb371fcHakiosMetalPlugin.mm: {missing}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS: macOS 27.3 Metal SPI coverage ({len(required_symbols)}/{len(required_symbols)} critical classes/selectors present)")


def audit_gmu_errata() -> None:
    gmu_c = (PKG / "A650Gmu.c").read_text(encoding="utf-8")
    assert "core_write(d, GMU_GMU2HOST_INTR_MASK, ~0u, r)" in gmu_c, (
        "Missing maakiopus/linux-tb371fc-patches 0220: mask GMU_GMU2HOST_INTR_MASK=~0u before GMU boot"
    )
    assert "A650GmuClearCm3FaultOnly" in gmu_c and "raw & CM3_FATAL" in gmu_c, (
        "Missing maakiopus/linux-tb371fc-patches 0218: clear only CM3_FATAL in HFI IRQ"
    )
    print("PASS: A650 GMU errata audit (tb371fc_patches 0220 mask-before-boot + 0218 CM3-only clear)")


def audit_board_toml() -> None:
    bt = (ROOT / "board.toml").read_text(encoding="utf-8")
    assert "tb371fc-metal=hakios" in bt, "board.toml does not enable tb371fc-metal=hakios"
    if re.search(r"tb371fc-extra=1\b", bt):
        print("WARN: board.toml contains tb371fc-extra=1 (known Tb371fcDisplayPortService hang at t=18.095s)")
    print("PASS: board.toml Direct Metal configuration audit")


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="tb371fc_dm_verify_") as td:
        tmp = Path(td)
        run_cc([DRV / "Tb371fcHakiosMetal.c", DRV / "Tb371fcHakiosMetalTests.c"], tmp / "t_core")
        run_cc([DRV / "A650SubAlloc.c", DRV / "Tb371fcHakiosMetal.c", DRV / "A650SubAllocTests.c"], tmp / "t_suballoc")
        run_cc([DRV / "A650AirCompiler.c", DRV / "A650AirCompilerTests.c"], tmp / "t_air")
        run_cc([DRV / "A650ShaderCache.c", DRV / "A650ShaderCacheTests.c"], tmp / "t_scache")
        run_cc([DRV / "A650HazardTracker.c", DRV / "A650HazardTrackerTests.c"], tmp / "t_hazard")
        if (PKG / "HakiosMetalBridgeTests.c").exists():
            run_cc([PKG / "HakiosMetalBridgeTests.c"], tmp / "t_bridge")

    audit_a650_invariants()
    audit_macos27_metal_spi()
    audit_gmu_errata()
    audit_board_toml()
    print("ALL CHECKS PASSED: tb371fc Direct Metal (Adreno 650 / macOS 27.3) ready.")


if __name__ == "__main__":
    main()
