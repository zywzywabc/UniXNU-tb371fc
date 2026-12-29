# AGENTS.md — Lenovo TB371FC (`spinel`, SM8250-AC) UniXNU device repository

Onboarding notes for agents and humans working in this repository. Paths are relative to the repository root.

## 1. Layout

| Path | Contents |
| --- | --- |
| `board.toml` | Format 2 board description: profiles, kernel args, ADT, firmware/UEFI, userdata windows, payload runtime |
| `configs/` | `tb371fc_defconfig` (iPadOS 17), `tb371fc_ipados26/27_defconfig`, `tb371fc_macos_defconfig` |
| `package/` | Board drivers (C/C++17), pure-C11 board headers and their host tests |
| `dts/`, `socs/sm8250/` | Hardware device tree and the SM8250 SoC profile (patches, configs) |
| `patches/xnu`, `patches/xnu-12377` | Device XNU patch series (arm64 and arm64e/SW-PAC) |
| `patches/gopframebuffer`, `patches/metal`, `patches/nativemetal` | Patch sets read by the device archive builders |
| `scripts/` | Board build/extract scripts, `package.sh` (packaging entry), `check-tb371fc.py` (static board checks) |
| `hal/`, `userland-shims/` | CoreAudio plug-in source, userspace SEP/IOKit shims |
| `.github/workflows/package.yml` | End-to-end build: kernel -> EDK II firmware -> payload -> `boot.img` (macos-26 runner) |
| `.github/workflows/ci.yml` | Host C11/Python/ADT checks, Format 2 resolution, staged UEFI tree |

## 2. Build

CI (recommended):

```
gh workflow run package.yml -f os=macos -f page_size=4k -f gpu_backend=native -f init_data=true
```

Local (macOS host with Xcode, Homebrew `dtc llvm lld cmake mtools ninja bison ipsw unifdef zstd`):

```
git clone https://github.com/UniXNU/UniXNU                      ../UniXNU
git clone --recurse-submodules https://github.com/Denis0x00/uefi-j716f ../uefi-tb371fc
git clone https://github.com/zy900114/uefi-tb371fc              ../uefi-tb371fc-board
cp -a ../uefi-tb371fc-board/Platforms/Lenovo/tb371fcPkg    ../uefi-tb371fc/Platforms/Lenovo/
cp -a ../uefi-tb371fc-board/Resources/Configs/tb371fc.toml ../uefi-tb371fc/Resources/Configs/
scripts/package.sh --os macos --gpu-backend native --uefi ../uefi-tb371fc --init-data
```

Outputs land in `../UniXNU/out/tb371fc/<os-profile>/<defconfig>/` (`boot/boot.img`, `payload/payload.img`,
`kernel/kernel.macho`, `package.manifest.json`).

## 3. Hard invariants

- `kernel_args` (joined by single spaces) and `kernel_args + confirm_args[0]` must stay <= 1000 bytes;
  DarwinBoot refuses longer command lines. Check with `python scripts/check-tb371fc.py --board-only`.
- macOS `data_gib` + 18 GiB must fit `[userdata]` (`0x327a28..0x1327aff`, 4096-byte LBAs = 64 GiB); it is 44.
- The device repository must **not** carry `patches/mesa/`: it shadows the pinned `UniXNU/UniXNU`
  Mesa patch set (`scripts/data/adreno-compiler-inputs.json`) and the runtime build stops at the first
  missing patch.
- `dts/tb371fc.dts` declares one contiguous DRAM node (`0x80000000` + `0x200000000`, the 8 GiB SKU);
  it must equal `[payload] dram_size`. DarwinBoot fills the excluded-range table for the hole.
- Defconfig names are the output directory names: `tb371fc`, `tb371fc_ipados26`, `tb371fc_ipados27`,
  `tb371fc_macos`.
- Never commit Apple IPSWs/cache files, `data.dbr` seeds, proprietary firmware blobs or build outputs;
  `.github/workflows/ci.yml` enforces this.
- Never commit device serial numbers, host IPs/domains, GitHub tokens or absolute local paths.

## 4. Board facts used by the code

- Panel: 2944x1840, dual DSI + DSC (slice 736x20, 2 slices/pkt, chunk 736, 10 bpc), 30/60/120/144 Hz;
  BOE (`0x36`) and Tianma (`0x42`) ID via GPIO 82, DCS init in `package/Tb371fcPanelInit.h`.
- DSI: 1.13 Gbps per lane for every mode (no PLL switch); `package/DisplayBoard.h` holds the timing tables.
- Touch: Novatek on QUPV3_2 SE0 (`spi14`), wrapper `0x008c0000`, SE `0x00880000`, SPI_FIRST 40, CS 43,
  IRQ 68, panel-id 82; GCC wrap2 vote `0x52010`.
- Backlight: two KTZ8866 on i2c5 (`0x00994000`, HWEN GPIO 54) and i2c11.
- Audio: four TFA9894 on i2c15 (`0x00884000`), addresses `0x34..0x37`, resets GPIO 115/117/118/116,
  shared primary TDM; CoreAudio plug-in in `hal/Tb371fcAudioPlugIn.c`.
- DRAM: 8 GiB window `0x80000000..0x280000000`; UEFI log region at `0x1f9000000`.

## 5. Status

- Builds: kernel, EDK II firmware (`Platforms/Lenovo/tb371fcPkg` staged into Mu-Silicium `uefi-j716f`),
  payload and `boot.img` are produced by `package.yml`; `ci.yml` runs the host checks.
- Pending: first flash on hardware and on-device verification of display, touch, audio, USB, Wi-Fi/BT.
- UEFI `[uefi_fd] base/size` (0xce000000 / 0x700000) and `owned_memory_size` are still candidates taken
  from the SM8250 reference; confirm against the tablet's memory map before trusting a boot.
