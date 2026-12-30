# UniXNU-tb371fc

Multi-OS **UniXNU** device repository (Format 2) for the **Lenovo Xiaoxin Pad Pro 12.7 (2023, `TB371FC` / `spinel`, Qualcomm SM8250-AC / Snapdragon 870, Adreno 650)** — 8 GiB / 128 GB SKU — supporting macOS 27.3 and iPadOS 17/26/27.

> **Bring-up state:** the driver set, kernel patch series and userspace runtimes are inherited from the reference
> `UniXNU-pipa-macos27` bring-up on the same SoC and are re-parameterised for this board (2944x1840 dual-DSI DSC
> panel, TFA9894 audio, NVT touch on `spi14`, 8 GiB DRAM window). The image builds end to end in
> `.github/workflows/package.yml`; on-device verification on TB371FC is the next step and nothing below is
> claimed as measured on this tablet unless it says so.

## OS Profiles & Boot Status

| Profile (`board.toml`) | CLI Flag | Arch / XNU | Defconfig | `kernel_args` | Current Status |
| --- | --- | --- | --- | --- | --- |
| `macos-27.3-26C5035r` (`Mac17,11`) | `--os macos-27` | `arm64e`, `xnu-12377.121.6`, `HAS_SW_PAC` | `configs/tb371fc_macos_defconfig` | 987 / 1000 B (`1000 B` w/ `data-reset=1`) | **Active target** — `scripts/package.sh --os macos --init-data` builds kernel, EDK II firmware, payload and `boot.img` in CI; first flash on TB371FC pending |
| `ipados-17.7.11-21H461` (default) | `--os 17` | `arm64`, `xnu-10063.141.1` | `configs/tb371fc_defconfig` | 952 / 1000 B | Upstream baseline; its defconfig mounts owner-Data, so a build needs a preserved `data.dbr` (the package workflow seeds only iPadOS 27 / macOS 27) |
| `ipados-27.0.1-24A446` (`iPad17,3`) | `--os 27` | `arm64e`, `xnu-12377.121.6`, `HAS_SW_PAC` | `configs/tb371fc_ipados27_defconfig` | 901 / 1000 B | Host & static-verified only; `scripts/package.sh --os 27 --init-data` seeds Data and builds |
| `ipados-26.5.2-23F84` (`iPad17,3`) | `--os 26` | `arm64e`, `xnu-12377.121.6`, `HAS_SW_PAC` | `configs/tb371fc_ipados26_defconfig` | 773 / 1000 B | Host & static-verified only; owner-Data defconfig, so it needs a preserved `data.dbr` |

### Hardware Verification Summary

* **Inherited from the reference pipa bring-up (same SM8250-AC / Adreno 650), re-parameterised here; not yet re-measured on TB371FC:**
  * Mu-Silicium `uefi-tb371fc` bootloader, 8-core SMP (`4× A55` + `4× A77`), 19.2 MHz → 24 MHz exact `5/4` virtual timebase, UFS 3.1 root + 60 GiB Data partition, ramoops log capture, and 3-tier SW-PAC (`arm64e` on ARMv8.2-A SM8250) under macOS 27.3.
  * Adreno 650 GPU + GMU DCVS + 120 Hz triple-buffered display, Novatek NT36532 touch + side buttons, Bluetooth HID (keyboard & mouse verified), USB 3.0 / USB-C bring-up, QCA6390 Wi-Fi, CoreAudio HAL speakers, `NativeBattery`, and `Tb371fcThermal`.
* **Newly landed in `9378b7b` (host-verified, pending next on-device flash):**
  * `gpuaddon` GitHub Actions workflow (`.github/workflows/build-gpuaddon-macos27.yml`) bundling `turnip-darwin-bo-retire-safe.patch` + `0018-gts7xlwifi-xr10-and-alignment.patch` (fixes Terminal transparency / XR10 / alignment / BO-retire bugs without requiring a local Mac).
  * XNU 12377 heterogeneous Prime-core scheduler patch (`patches/xnu-12377/13-tb371fc-edge-prime-cpu.patch`, built-in `edge-prime-cpu=7` default, zero extra `board.toml` bytes).
  * `HW_CTRL` clock-gating fix across `Tb371fcBacklight`, `Tb371fcAudio`, and `Tb371fcBluetooth`, plus `KTZ8866` I2C FIFO packing & RX FIFO wait fix.
  * Native 3-interrupter (`IR[0..2]` via `GICD_ISPENDR`) USB support in `Tb371fcUsbHost` + `IOUSBMassStorageDriverNub::start` dedicated workloop patch (`scripts/patch-xhci-single-ir.py`).
  * `com.apple.wifip2pd` auto-disable in `BootWatchdogPolicy.c` (prevents `airportd` XPC deadlock) + `kVirtualIfRole`/`kVirtualIfParent` in `Tb371fcAirport`.
  * E-First Thermal Shedding (`cpufreq-e-shed=1`), 4-sample EMA battery ETA + `Watts`/`CycleCount`, contiguous UFS `readv` coalescing, `org.unixnu.swaptune` (`vm.compressor_mode=4`), and unified `tb371fc-extra=1` opt-in policy.
* **Experimental / deferred (no macOS userspace consumer yet):**
  * **Known open items & boot safety rules:** Keep **`tb371fc-extra=0`** (`tb371fc-extra=1` hits `OSMetaClass: preModLoad() wasn't called for class Tb371fcDisplayPortService` and hangs at `t=18.095s`). `Terminal` shader-cache error and `ERROR_OUT_OF_DEVICE_MEMORY` are fixed and verified in `LOG.BIN v26`; `NativeAdrenoMetal.bundle` no longer reads stale `/private/var/ngpu/tu_debug` (preventing split-brain compositor/app Turnip flags). On the latest flash (`86b6563b33...`), `Terminal` still rendered blank — tracked in [docs/LESSONS-LEARNED.md](docs/LESSONS-LEARNED.md).
  * `Tb371fcVenus` (Iris2 hardware video codec) and `Tb371fcCamera` (CAMSS) stay gated behind `tb371fc-extra=2`; macOS VideoToolbox and AVFoundation expect Apple Silicon media blocks.
  * `Tb371fcWcd9380` (mics & analog USB-C audio) is opt-in and excluded from default `macos-27.3` `kernel_args`.

## Platform & Driver Matrix (21 Wired Drivers)

All 21 drivers are verified by `scripts/check-tb371fc.py --board-only` and backed by pure C11 board headers and host unit tests (`39` C11 suites + `4` `Tb371fcHakiosMetal` suites + `15` Python SW-PAC/board checks via `scripts/run-all-host-tests.sh`, plus `8` `Adreno650` C++17 host tests). Core SoC infrastructure (`ArmSmmu4K` IOMMU, `QcomGeniSpi` / GENI I2C & UART / TLMM pinmux, `BootRamoops`, `BootWatchdogPolicy`, and PSCI) is wired through `board.toml` and per-driver board headers.

| Subsystem | Source Files | Active `macos-27.3` Arg | Safety & Key Features | Status |
| --- | --- | --- | --- | --- |
| **GPU Kernel & GMU** | `GpuProbe.cpp`, `A650Gmu.{h,c}`, `drivers/Adreno650/`, `patches/adreno650-tb371fc-local.patch` | `tb371fc-gpu=12`, `fb-gpu=1`, `gpu-addon=1` | Timeout-restart, `CP_SET_MARKER` IFPC framing, GL drawable broker (`cecd849`), bounded SMMU `StateMismatch` retry (`6093143`), `mount()`/`reset` reclaim fixes, `owned_coherent=0` | Hardware-booted; parity patch ready for device test |
| **GPU Userspace (`gpuaddon`)** | `patches/metal/`, `.github/workflows/build-gpuaddon-macos27.yml` | `gpu-addon=1`, `gpu-bundle-system=1` | Mesa Turnip pinned patch set + `NativeAdrenoMetal` XR10 & alignment fixes; opt-in `tb371fc-metal=hakios` bridge (`Tb371fcHakiosMetalBridge.cpp`) | CI workflow ready; run Actions to rebuild `gpuaddon` |
| **Display (120 Hz) & Backlight** | `Tb371fcDisplay.{h,cpp}`, `Dpu6BackendBoard.h`, `Dpu6MultiLayerBoard.h`, `drivers/GopFramebuffer` (`06b3fbf`), `Tb371fcBacklight.{h,cpp}` | `tb371fc-display=4`, `vsync=120`, `ca-triple-buffer=1`, `tb371fc-backlight=4` | `2944×1840@120 Hz` dual-DSI DSC (BOE / Tianma), DPU 6.0 4-layer Dual-LM ABI v2 (8 SMMU slots / 256 MiB, auto-staged patches), `KTZ8866` 11-bit I2C dimming | Display hardware-booted; 4-layer ABI v2 ready to test |
| **CPU, Scheduler & Thermal** | `Tb371fcThermal.{h,cpp}`, `ThermalBoard.h`, `13-tb371fc-edge-prime-cpu.patch` | `tb371fc-perf=1`, `tb371fc-cpufreq=1`, `armcpu-edge=1` | `tb371fc-perf=1` auto-enables `mode=2` Turbo EPSS + E-First Shedding (`cpufreq-e-shed=1`) + sustained `kIOPMOverTemp` (SoC ≥ 108 °C / Batt ≥ 52 °C for ≥ 3 s) + `edge-prime-cpu=7` | Hardware-booted; `edge-prime` patch ready for build/test |
| **Storage (UFS 3.1) & SWAP** | `scripts/build-tb371fc-ufs.py`, `BootWatchdogPolicy.c` | `native-ufs-root=1`, `sheng-data-persist=2` | Contiguous `native_ufs_store_readv` coalescing, `kern.maxvnodes=66560`, `org.unixnu.swaptune` (`vm.compressor_mode=4` + `/private/var/vm`) | Hardware-booted; coalescing + swap tune ready to test |
| **Battery (PM8150B)** | `NativeBattery.cpp`, `NativeBatteryBoard.h` | `tb371fc-battery=1` | Read-only FG/SMB5 telemetry (8840 mAh), 4-sample EMA `AvgTimeToEmpty`/`Full`, `CycleCount`, `AdapterDetails` (`Watts` 5–33 W), exports `native_battery_temp_mc` | Hardware-booted; EMA/Watts update ready to test |
| **USB 3.0 & USB-C** | `Tb371fcUsbHost.cpp`, `Tb371fcUsbC.cpp`, `scripts/patch-xhci-single-ir.py` | `tb371fc-usb=5`, `tb371fc-usbc=4` | Native 3-IR (`GICD_ISPENDR`), `3/3` U3/LPM + `1/1` MSD dedicated workloop patch + `1/1` in-kernel HID personality, `vbus_in` SPMI race fix | Hardware-booted; 3-IR + MSD fix ready to test |
| **Wi-Fi (QCA6390)** | `Tb371fcWifiPcie.{h,cpp}`, `Tb371fcAirport.cpp`, `drivers/Tb371fcAth11kWifi/` | `tb371fc-wifi=5` | `ath11k_pci`, `wifip2pd` auto-disable (fixes `airportd` XPC hang), `kVirtualIfRole`/`kVirtualIfParent` | Hardware-booted; `wifip2pd` fix ready to test |
| **Bluetooth (QCA6390 H4)** | `Tb371fcBluetooth.cpp`, `Tb371fcBluetoothTty.c` | `tb371fc-bt=4` | QCA6390 coex + UART + `QUP0` `HW_CTRL` clock fix | **HID keyboard & mouse verified on hardware**; A2DP pending |
| **Audio (Quad TFA9894 + HAL)** | `Tb371fcAudio.cpp`, `Tb371fcSound.cpp`, `hal/Tb371fcAudioPlugIn.c` | `adsp=4` | CoreAudio HAL plugin, `-12 dB` safe cap + 500 ms silence guard, TFA9894 register driver on i2c15 (QUPV3_2 SE2) + primary TDM (MI2S0) | Register driver builds; DSP container load + on-device test pending |
| **Touch, Buttons & Keyboard** | `TouchProbe.cpp`, `Tb371fcKeyboard.cpp`, `Tb371fcMacHidInput.cpp` | `tb371fc-touch=5`, `tb371fc-kbd=4`, `tb371fc-buttons=1` | NT36532 polling default (`irqArg=0`, opt-in `tb371fc-touch-irq=1`), `nanosic,803` magnetic keyboard | Touch & buttons hardware-booted; keyboard ready to test |
| **Opt-In Tier 1 (`tb371fc-extra=1`)** | `ExtraDriversPolicy.h`, `Tb371fcSensorsSleep`, `Tb371fcFastCharge`, `Tb371fcPenCharger`, `Tb371fcDisplayPort` | **`tb371fc-extra=0`** (default safe) | Safe defaults: Hall sensors (stage 3), WFI-only sleep (stage 2, deep collapse off), FastCharge ADC + 30 s watchdog with **`CHG_EN=0`** (stage 3; 33 W stage 4 strictly opt-in), RX1665 pen (stage 4), DP Alt Mode probe (stage 2) | **Gated off (`0`)** — `tb371fc-extra=1` hangs at `t=18.095s` (`Tb371fcDisplayPortService` `preModLoad()`) |
| **Opt-In Tier 2 (`tb371fc-extra=2`)** | `Tb371fcVenus.cpp`, `Tb371fcCamera.cpp`, `Tb371fcWcd9380.cpp` | Read-only snapshot (`tb371fc-extra=1`) / active (`tb371fc-extra=2` or explicit arg) | Venus Iris2 codec, CAMSS OV13B10/Hi-846, WCD9380 mics/analog USB-C | Experimental / deferred |

## 3-Tier Software PAC & ARMv8.3+ Layer (`HAS_SW_PAC`)

Qualcomm SM8250 (Kryo 585) is **ARMv8.2-A** and lacks hardware `FEAT_PAuth`. All `xnu-12377` profiles (`macos-27.3`, `ipados-27`, `ipados-26`) enable `CONFIG_XNU_SW_PAC=y` with 3 cooperating tiers and 13 XNU patches (`patches/xnu-12377/01..13`):

| Tier | Component | Role | Control |
| --- | --- | --- | --- |
| **Tier 1 (Offline Static)** | `scripts/rewrite-arm64e-pac.py` (15/15 tests), `scripts/prepare-arm64e-rootfs.py` | Rewrites `arm64e` Mach-O, fileset kexts, and `dyld_shared_cache_arm64e` subcaches offline while skipping `LC_DATA_IN_CODE` and `LDR` literal pools | Offline CLI |
| **Tier 2 (Trap-Once Dynamic)** | `Tb371fcSwPacPatcher.{h,cpp}`, `SwPacPatcherBoard.h` | Lock-free in-place patcher on eligible canonical-mode traps (`PAC*`/`AUT*`/`XPAC*`/`BRAA*`/`BLRAA*`/`RETAA/B`/`LDRAA/B`, `LDAPR*`, `MSR DIT/SSBS #imm`) via `AT S1E0R/S1E1R` + direct-map CAS + I-cache sync | `sw-pac-rewrite=1` |
| **Tier 3 (EL0+EL1 Emulator & XNU Patches)** | `Tb371fcSwPac.{h,cpp}`, `SwPacBoard.h`, `patches/xnu-12377/01..13` | Suppresses `AP*Key*_EL1` MSRs, handles AMFI/decmpfs/VMTC validation (`08`, `09`, `cs-lazy=1`), emulates remaining ARMv8.3/v8.4+ ops (`FJCVTZS`, `FCMA`, `FlagM`, `DIT`/`SSBS`, canonical or software QARMA-64), plus `13-tb371fc-edge-prime-cpu.patch` | `sw-pac=canonical` (default) \| `qarma` \| `off` |

> **Security Note:** `sw-pac=canonical` prioritizes native execution speed on ARMv8.2-A and does not provide cryptographic pointer authentication. Likewise, `AppleKeyStoreState` and `userland-shims/sep/` provide Darwin keystore compatibility for booting macOS/iPadOS and do **not** offer hardware Secure Enclave (SEP) cryptographic isolation.

## Hardware Specifications & Timebase

| Parameter | Verified Value | Source |
| --- | --- | --- |
| **SoC & CPUs** | SM8250-AC: `cpu0..3` Cortex-A55 (E), `cpu4..6` Cortex-A77 (Gold), `cpu7` Cortex-A77 (Prime 3.19 GHz) | `socs/sm8250/dts/sm8250.dtsi` |
| **Timebase** | Hardware `CNTFRQ_EL0 = 19.2 MHz` in DTS/ADT; `timebase-hz=24000000` + `timebase-user=1` scales by exact `5/4` | `board.toml`, `make-tb371fc-adt.py` |
| **DRAM & Page Size** | 4 KiB pages (SM8250 lacks hardware `TGran16`); `owned_memory_size = 0x170000000` (5.75 GiB); `boot.img <= 192 MiB` | `board.toml`, `AGENTS.md` |
| **Storage (`sda34`)** | UFS 3.1 (`ufshc@1d84000`), 106.59 GiB userdata; macOS 27.3 uses `data_gib = 60` GiB (fits inside 80 GiB multiboot or full userdata) | `board.toml`, `docs/MULTIBOOT.md` |
| **Display & GPU** | Dual-DSI `1800×2880` NT36532 (60/90/120/144 Hz), KTZ8866 backlight (`i2c11` `0x11`), Adreno 650 (`0x06050002`) | `DisplayBoard.h`, `BacklightBoard.h` |
| **Battery & Charging** | PM8150B (SPMI USID 2, 8840 mAh); optional BQ2597x/SC8551 2:1 pump (`i2c16` `0x66`, `CHG_EN=0` by default) | `NativeBatteryBoard.h`, `FastChargeBoard.h` |

## Testing & Verification

Run all host C11 suites and Python validators with a single command (Linux or macOS):

```sh
# 28 C11 host test suites (-std=c11 -O2 -Wall -Wextra -Werror) + board & SW-PAC checks
bash scripts/run-all-host-tests.sh

# xHCI U3/LPM + MSD workloop + HID prelink binary patcher tests
python3 scripts/test-patch-xhci-single-ir.py

# Rootfs pipeline & multiboot dry-run planner tests
python3 scripts/test-prepare-arm64e-rootfs.py
python3 scripts/test-multiboot.py
```

## GitHub Actions & Build Workflows

This public repository includes three GitHub Actions workflows under `.github/workflows/`:

| Workflow | Runner | Purpose |
| --- | --- | --- |
| `ci.yml` | `ubuntu-latest` | Host C11 tests, `check-tb371fc.py`, SW-PAC tests, and conditional UEFI verification |
| `build-gpuaddon-macos27.yml` | `macos-15` (Apple Silicon) | Builds `Mesa Turnip` (`libvulkan_freedreno.dylib`) + `NativeAdrenoMetal.bundle` with `turnip-darwin-bo-retire-safe.patch` and `0018-gts7xlwifi-xr10-and-alignment.patch` and uploads the `gpuaddon` artifact |
| `macos-build.yml` | `macos-26` (Apple Silicon) | Full OS profile builds (`iPadOS 17.7.11`, `iPadOS 27.0.1`, `macOS 27.3`) and `boot.img` packing (uses release tag `uefi-tb371fc-v1`, overridable via `-f uefi_release_tag=<tag>` on forks) |

```sh
# Rebuild macOS 27.3 gpuaddon on GitHub's Apple Silicon runner (no local Mac required)
gh workflow run build-gpuaddon-macos27.yml -R DevEslam1/UniXNU-tb371fc-macos27

# Local Format 2 build (requires LLVM 22 + Xcode 26.6 / Linux toolchain)
./unixnu build kernel payload -D . --os macos-27
./unixnu bootimg -D . --uefi ../uefi-tb371fc --dtb ../uefi-tb371fc/Resources/DTBs/tb371fc.dtb --os macos-27
```

## Proprietary Firmware Handling

**No proprietary firmware blobs, IPSWs, DMGs, or secrets are tracked in Git.** Vendor firmware (`a650_gmu.bin`, `a650_sqe.fw`, `a650_zap.elf`, `novatek_nt36532_m82_fw_tm.bin`, QCA6390 Wi-Fi/BT, TFA9894 tuning containers `tfa98xx_QS.cnt`/`tfa98xx_YC.cnt`, ADSP ELF, `venus.mbn`) is extracted locally into `.cache/firmware/` (gitignored):

```sh
python3 scripts/extract-wifi-firmware.py --verify
python3 scripts/extract-bt-audio-firmware.py --check
python3 scripts/extract-venus-firmware.py --check
```

## Additional Documentation

* [AGENTS.md](AGENTS.md) — Hardware invariants, boot-arg budget (`<= 1000 B`), `boot.img` size limit (`<= 192 MiB`), and build notes
* [docs/LESSONS-LEARNED.md](docs/LESSONS-LEARNED.md) — Root causes, exact fixes, toolchain gotchas, and open items from macOS 27.3 hardware testing
* [docs/WIFI_BT_HANDOFF.md](docs/WIFI_BT_HANDOFF.md) — Wi-Fi, Bluetooth, GPU, and Touch bring-up status & diagnostics
* [docs/NATIVE-METAL-A650-ROADMAP.md](docs/NATIVE-METAL-A650-ROADMAP.md) — Adreno 650 NativeMetal roadmap (`tb371fc-metal=hakios`), DPU v6.0 spec, and `NativeAdrenoMetal` status
* [docs/MULTIBOOT.md](docs/MULTIBOOT.md) — Safe `--dry-run`-default HyperOS + macOS 27.3 / iPadOS GPT multiboot guide

## HakiOS-Informed Shims & Opt-In Direct Adreno 650 Metal

* **Wi-Fi / `IONetworkStack` & Userland Shims:** `Tb371fcWifiPcie` (`tb371fc-netstack=1`), `userland-shims/{sep,brightness,statusbar,audio}/`, and CoreAudio `AudioServerPlugIn` HAL (`hal/Tb371fcAudioPlugIn.c`).
* **Opt-In Direct Adreno 650 Metal (`tb371fc-metal=hakios`):** Default remains `tb371fc-metal=turnip` (Mesa Turnip / `AdrenoMetal`). `drivers/Tb371fcHakiosMetal/` + `package/Tb371fcHakiosMetalBridge.cpp` provide an experimental direct PM4/GMEM/UBWC 4.0 path with zero-copy `Tb371fcDisplay` scanout (`selector 0x7f`).

## License & Third-Party Attributions

* **Core repository:** **BSD-2-Clause-Patent** (see [LICENSE](LICENSE)).
* **HakiOS-informed shims & IOKit/daemon ABI conventions:** informed by `oosexgang/hakios-xnu-kernel` (**MIT** for `components/metal/plugin`, **APSL-2.0** for `drivers/iokit` & `components/{audio,brightness,statusbar,sep}`).
* **Adreno 650 (`a6xx_gen3`) hardware constants & magic registers:** verified against Mesa Freedreno (**MIT**, see [drivers/Tb371fcHakiosMetal/LICENSE](drivers/Tb371fcHakiosMetal/LICENSE)).