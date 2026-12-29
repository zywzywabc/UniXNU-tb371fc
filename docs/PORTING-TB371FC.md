# TB371FC (Lenovo Xiaoxin Pad Pro 12.7 2023, spinel, SM8250-AC) port notes

Base: DevEslam1/UniXNU-pipa-macos27 (same SM8250-AC / Adreno 650 SoC), renamed pipa->tb371fc.

## Facts taken from the device (mainline DTB sm8250-lenovo-tb371fc.dtb, 140015 B)

Touch (Novatek NVT-ts-spi):
  node      /soc@0/geniqup@8c0000/spi@880000/touchscreen@0   (= spi14, QUPV3_2 SE0)
  reg       0, spi-max-frequency 0x927c00 (9.6 MHz)
  reset-gpios      tlmm 0x38 (56), flags 1
  irq-gpios        tlmm 0x44 (68), flags 0
  panel-id-gpios   tlmm 0x52 (82), flags 0
  fw        lenovo/tb371fc/novatek_ts_fw_boe_6.bin, lenovo/tb371fc/novatek_ts_tm_fw_6.bin
  x-mm 0xab (171), y-mm 0x112 (274), touchscreen-inverted-x, touchscreen-swapped-x-y
  novatek,swrst-n8-addr 0x1fb43e, super-resolution 10, pen-support, stylus-resol-double

Backlight: two KTZ8866 (same IC as pipa)
  i2c5  -> /soc@0/geniqup@9c0000/i2c@994000/backlight@11   compatible lenovo,tb371fc-ktz8866, lenovo,primary-backlight
  i2c11 -> /soc@0/geniqup@ac0000/i2c@a8c000/backlight@11   compatible lenovo,tb371fc-ktz8866

Display: qcom,sm8250-mdss + lenovo,tb371fc-dpu (display-controller@ae01000), DPU 6.x on SM8250.
Panel: 2944x1840 (12.7", 3K DSC video mode per stock DTBO), BOE / Tianma variants.

## GCC QUPV3_2 clocks (drivers/clk/qcom/gcc-sm8250.c, mainline)

  enable reg 0x52010 (wrap2), GPLL0 0x52018 bit0
  m_ahb   mask BIT(2) halt 0x1e004
  s_ahb   mask BIT(1) halt 0x1e008 (hwcg bit 1)
  core    mask BIT(0) halt 0x23270
  core_2x mask BIT(3) halt 0x23278
  s0      mask BIT(4) halt 0x1e00c, RCG cmd_rcgr 0x1e010, mnd 16, hid 5

## Done in this tree

- mechanical rename pipa->tb371fc (116 paths, 296 text files), then board-specific porting.
- board.toml: userdata 0x327a28..0x1327aff (64 GiB window), `Platforms/Lenovo`, `model = "lenovo,tb371fc"`,
  `[firmware]` pointed at the Mu-Silicium `uefi-j716f` base with `zy900114/uefi-tb371fc` staged into
  `Platforms/Lenovo/tb371fcPkg`, `[bootimg] dtb = "../device-tree/hardware.dtb"`, `[package] unixnu = "../UniXNU"`.
- dts/tb371fc.dts: `model`/`compatible` and one contiguous 8 GiB DRAM node (0x80000000 + 0x200000000).
- Display: `package/DisplayBoard.h` 2944x1840 DSC timings (491 px/link, htot 764 @120 Hz / 636 @144 Hz,
  vtotal 2050/4100/8200, 30/60/120/144 Hz), 10 bpc PPS, DSI 1.13 Gbps per lane for every mode.
- Panel init: `package/Tb371fcPanelInit.h` with BOE (0x36) and Tianma (0x42) DCS sequences selected from
  GPIO 82; Tianma-only `0xb3` refresh-rate command (page 0x10).
- Touch: `package/TouchBoard.h` QUP wrapper 0x8c0000, SE 0x880000, GCC wrap2 vote masks/halts/RCG,
  SPI_FIRST 40 / CS 43 / IRQ 68 / panel-id 82.
- Backlight: `package/BacklightBoard.h` KTZ8866 on i2c5 (0x00994000, HWEN GPIO 54) and i2c11.
- Audio: `package/AudioBoard.h` four TFA9894 on i2c15 (0x00884000), addresses 0x34..0x37, reset GPIOs
  115/117/118/116, shared primary TDM.
- DRAM: `dram_size = 0x200000000` (8 GiB SKU); gaps inside the window are handed to XNU through
  `darwinboot-memory-excluded` (64 slots).
- Kernel cmdline: macOS profile 987/1000 B (1000 B with `data-reset=1`), `data_gib = 44` inside the 64 GiB
  userdata window; `tb371fc-extra` omitted (policy stage 0).
- UEFI: `package.yml` stages the Lenovo package into Mu-Silicium and builds `SILICIUM_UEFI.fd`.

## Still open (needs device time)

1. First flash of the CI-built `boot.img` and on-device verification (display, touch, audio, USB, Wi-Fi/BT).
2. UEFI `[uefi_fd] base/size` (0xce000000 / 0x700000), `owned_memory_size` (0x170000000) and the
   `[userdata]` window still come from the SM8250 reference; confirm against the tablet's memory map/GPT.
3. Firmware blobs extracted from the tablet's vendor partition (novatek boe/tm, tfa98xx.cnt,
   a650_gmu.bin, a650_sqe.fw, a650_zap.mbn, adsp/cdsp/slpi/venus, QCA6390 ath11k + bt) — fetched at build
   time, never committed.
