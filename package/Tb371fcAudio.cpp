// SPDX-License-Identifier: BSD-2-Clause-Patent
// Default-off staged bring-up of tb371fc's internal audio subsystem (Lenovo Xiaoxin Pad Pro 12.7 2023, SM8250-AC):
//   - Quad NXP TFA9894 smart speaker amplifiers on i2c15 (QUPV3_2 SE2, i2c@884000: 0x34 pri_l, 0x35 pri_r, 0x36 sec_l,
//     0x37 sec_r; active-high resets TLMM GPIO 115/117/118/116; 8-bit register address + 16-bit big-endian data)
//   - LPASS Primary TDM pinmux (MI2S0: TLMM WEST GPIOs 138 sck, 139 data0, 140 data1, 141 ws; function 1, 8 mA)
//   - LPASS / ADSP / SoundWire / WCD9380 readiness survey (adsp@17300000, adsp_mem@8bb00000, rx/tx/va macros, swr1/2)
//   - Register-level TFA9894 control layer (`tb371fc_audio_amps`, `tb371fc_audio_line`, `tb371fc_audio_line_poll`):
//     GPIO reset, I2C reset (0x00 I2CR), CoolFlux DSP reset (0x90 RST), MTP unlock (0x0F = 0x5A6B, 0xA0 = 0xFB ^ 0x5A),
//     per-revision optimal settings (tfa9894_specific), CFSM soft mute (0x51[3]) and VOL (0x51[15:8]).
//   - The per-panel DSP tuning containers (tfa98xx_QS.cnt / tfa98xx_YC.cnt) are staged as weak symbols and validated.
//     Downloading a container into the CoolFlux DSP (Linux tfaRunSpeakerBoost / tfa_container.c) is not implemented yet.
//   - active macOS 27 PCM streaming is owned exclusively by `Tb371fcSound.cpp` + `Tb371fcSoundService.cpp` + `hal/Tb371fcAudioPlugIn.c`.
//   - Optional stage-5 `Tb371fcAudioDevice` / `Tb371fcAudioEngine` IOKit bridge is legacy telemetry/iOS shim only.
//
// Boot argument `tb371fc-audio=<stage>`:
//   0  disabled (default)
//   1  read-only snapshot of GCC wrapper 2 votes/halts, i2c15 pins, MI2S0 pins, and LPASS/ADSP windows
//   2  vote QUPV3_2 + SE2 clocks, mux i2c15 (GPIO 44/45 qup15) and primary TDM (GPIO 138..141 mi2s0_*), verify GENI_SE_I2C
//   3  pulse active-high reset on all 4 TFA9894s, probe REV (0x03, low byte 0x94) + STATUS (0x10), keep muted
//   4  I2CR + DSP reset, MTP unlock, per-revision optimal settings, CFSM mute + safe -12.0 dB VOL, verify LPASS/ADSP windows
//   5  publish `Tb371fcAudioDevice` + `Tb371fcAudioEngine` IOKit CoreAudio bridge with hardware volume & mute controls
//
// Safety:
//   - Amps stay CFSM soft-muted at the -12.0 dB ceiling (AUD_VOL_SAFE_CAP_STEPS = 96) until CoreAudio explicitly
//     unmutes / starts a stream and the line clock is reported stable (STATUS.CLKS, bit 6).
//   - All MMIO/I2C polls are strictly bounded.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IODeviceMemory.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSharedPtr.h>
#include <libkern/c++/OSString.h>
#include <pexpert/pexpert.h>
#include "AudioBoard.h"
#include "Tfa9894Core.h"
#include "Tb371fcAudio.h"
#include "Tb371fcAdsp.h"
#include "Tb371fcApr.h"
#include "Tb371fcSound.h"
#include <sys/errno.h>

extern "C" {
int snprintf(char *, unsigned long, const char *, ...);
int PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);
void IOSleep(unsigned milliseconds);
}

char tb371fc_audio_row[128];
char tb371fc_audio_tune_row[192];
volatile uint32_t tb371fc_audio_stage_req;
volatile uint32_t tb371fc_audio_stage_done;
volatile uint32_t tb371fc_audio_amps_probed;
volatile uint32_t tb371fc_audio_amps_active;
volatile uint32_t tb371fc_audio_volume_pct = 50u;
volatile int32_t  tb371fc_audio_volume_db_tenths = -240;
volatile uint32_t tb371fc_audio_muted = 1u;
volatile uint32_t tb371fc_audio_silence_automute = 1u;
volatile uint32_t tb371fc_audio_peak_sample;
volatile int tb371fc_audio_error;

namespace {

constexpr uint32_t kPollLimit = 50000u;

struct Region {
    OSSharedPtr<IOMemoryMap> keep;
    uintptr_t va = 0;
};

struct AmpRuntime {
    bool probed = false;
    bool configured = false;
    uint16_t rev = 0;
    uint16_t status = 0;
};

struct AudioState {
    Region gccVote, gccWrap2, gccCore0;
    Region tlmmWest, tlmmSouth, tlmmNorth;
    Region i2c15;
    Region adsp, rxMacro, txMacro, vaMacro, swr1, swr2;
    IOLock *lock = nullptr;
    AmpRuntime amps[AUD_AMP_COUNT];
    bool hwReady = false;
    bool streaming = false;
    unsigned volumePct = 50u;
    int32_t volumeDbTenths = -240;
    bool useDbCurve = false;
    bool muted = true;
    struct aud_pcm_guard_state pcmGuard = { 0ULL, 0ULL, 0ULL, 0u, 1u };
    uint32_t fwRev15 = 0;
    uint32_t lpassMask = 0;
    uint8_t containerQs = 0;
    uint8_t containerYc = 0;
};

AudioState gAud;
Tb371fcAudioDevice *gAudioDev = nullptr;

bool mapRegion(uint64_t phys, uint64_t len, Region &out) {
    IODeviceMemory *mem = IODeviceMemory::withRange(phys, len);
    if (!mem) return false;
    out.keep = OSSharedPtr<IOMemoryMap>(mem->map(kIOMapAnywhere | kIOMapInhibitCache), OSNoRetain);
    mem->release();
    out.va = out.keep ? static_cast<uintptr_t>(out.keep->getVirtualAddress()) : 0;
    return out.va != 0;
}

uint32_t rd32(uintptr_t base, uint32_t reg) {
    return *reinterpret_cast<volatile uint32_t *>(base + reg);
}

void wr32(uintptr_t base, uint32_t reg, uint32_t val) {
    *reinterpret_cast<volatile uint32_t *>(base + reg) = val;
    __asm__ volatile("dsb sy" ::: "memory");
}

uintptr_t tileBaseForGpio(unsigned gpio) {
    uint32_t tile = aud_tlmm_tile(gpio);
    if (tile == AUD_TILE_WEST) return gAud.tlmmWest.va;
    if (tile == AUD_TILE_SOUTH) return gAud.tlmmSouth.va;
    return gAud.tlmmNorth.va;
}

void writeGpioCfg(unsigned gpio, uint32_t cfg) {
    uintptr_t base = tileBaseForGpio(gpio);
    if (base) wr32(base, gpio * AUD_GPIO_STRIDE, cfg);
}

void writeGpioOut(unsigned gpio, bool high) {
    uintptr_t base = tileBaseForGpio(gpio);
    if (base) wr32(base, gpio * AUD_GPIO_STRIDE + 4u, high ? 2u : 0u);
}

void updateRow(const char *note) {
    snprintf(tb371fc_audio_row, sizeof tb371fc_audio_row,
             "aud stg=%u/%u err=%d amps=%u/%u vol=%u mute=%u lpass=%x %s",
             tb371fc_audio_stage_done, tb371fc_audio_stage_req, tb371fc_audio_error,
             tb371fc_audio_amps_probed, tb371fc_audio_amps_active,
             tb371fc_audio_volume_pct, tb371fc_audio_muted, gAud.lpassMask, note ? note : "");
}

int waitClkReady(uintptr_t base, uint32_t offset, bool allowHwcg) {
    uint32_t last = 0;
    for (uint32_t i = 0; i < kPollLimit; ++i) {
        last = rd32(base, offset);
        if ((last & AUD_CBCR_CLK_OFF) == 0u || (allowHwcg && (last & 2u) != 0u)) return 0;
        IODelay(2);
    }
    IOLog("Tb371fcAudio: clk timeout off=0x%x val=%08x\n", offset, last);
    return -10;
}

void geniCancelCmd(uintptr_t se) {
    wr32(se, AUD_GENI_M_CMD_CTRL, (1u << 2));
    for (uint32_t i = 0; i < 5000u; ++i) {
        uint32_t irq = rd32(se, AUD_GENI_M_IRQ_STATUS);
        if (irq & (1u << 4)) {
            wr32(se, AUD_GENI_M_IRQ_CLEAR, irq);
            return;
        }
        IODelay(2);
    }
    wr32(se, AUD_GENI_M_CMD_CTRL, (1u << 1));
    IODelay(20);
    wr32(se, AUD_GENI_M_IRQ_CLEAR, rd32(se, AUD_GENI_M_IRQ_STATUS));
}

void geniI2cInit(uintptr_t se) {
    if (rd32(se, AUD_GENI_STATUS) & 1u) geniCancelCmd(se);
    wr32(se, AUD_GENI_DMA_MODE_EN, 0u);
    wr32(se, AUD_GENI_BYTE_GRAN, 0u);
    wr32(se, AUD_GENI_TX_PACK0, AUD_GENI_I2C_PACK_0);
    wr32(se, AUD_GENI_TX_PACK1, AUD_GENI_I2C_PACK_1);
    wr32(se, AUD_GENI_RX_PACK0, AUD_GENI_I2C_PACK_0);
    wr32(se, AUD_GENI_RX_PACK1, AUD_GENI_I2C_PACK_1);
    wr32(se, AUD_GENI_SER_M_CLK_CFG, 1u | (AUD_I2C_400K_CLK_DIV << 4));
    wr32(se, AUD_I2C_SCL_COUNTERS, AUD_I2C_400K_SCL_CNT);
    wr32(se, AUD_GENI_M_IRQ_CLEAR, 0xFFFFFFFFu);
}

int geniI2cWait(uintptr_t se) {
    constexpr uint32_t kErrMask = (1u << 1) | (1u << 2) | (1u << 3) | (1u << 10) | (1u << 12) | (1u << 13);
    for (uint32_t i = 0; i < kPollLimit; ++i) {
        uint32_t irq = rd32(se, AUD_GENI_M_IRQ_STATUS);
        if (irq & kErrMask) {
            wr32(se, AUD_GENI_M_IRQ_CLEAR, irq);
            geniCancelCmd(se);
            return -20;
        }
        if (irq & 1u) {
            wr32(se, AUD_GENI_M_IRQ_CLEAR, irq);
            return 0;
        }
        IODelay(5);
    }
    geniCancelCmd(se);
    return -21;
}
uintptr_t i2cBaseForAmp(const struct aud_amp_desc &d) {
    (void)d;
    return gAud.i2c15.va;
}

// TFA98xx register protocol (tfa98xx_regmap: reg_bits 8, val_bits 16): 8-bit register address + 16-bit big-endian data.
int tfaWriteRegLocked(const struct aud_amp_desc &d, uint8_t reg, uint16_t val) {
    uintptr_t se = i2cBaseForAmp(d);
    if (!se) return -30;
    uint32_t word = static_cast<uint32_t>(reg) |
                    (static_cast<uint32_t>((val >> 8) & 0xFFu) << 8) |
                    (static_cast<uint32_t>(val & 0xFFu) << 16);
    uint32_t cmd = (1u << 27) | (static_cast<uint32_t>(d.i2c_addr & 0x7Fu) << 9);
    wr32(se, AUD_GENI_M_IRQ_CLEAR, 0xFFFFFFFFu);
    wr32(se, AUD_I2C_TX_TRANS_LEN, 3u);
    wr32(se, AUD_GENI_M_CMD0, cmd);
    wr32(se, AUD_GENI_TX_FIFO0, word);
    return geniI2cWait(se);
}

int tfaReadRegLocked(const struct aud_amp_desc &d, uint8_t reg, uint16_t *outVal) {
    uintptr_t se = i2cBaseForAmp(d);
    if (!se || !outVal) return -30;
    // Phase 1: write the 1-byte register address with STOP_STRETCH (bit 2).
    uint32_t wrCmd = (1u << 27) | (static_cast<uint32_t>(d.i2c_addr & 0x7Fu) << 9) | (1u << 2);
    wr32(se, AUD_GENI_M_IRQ_CLEAR, 0xFFFFFFFFu);
    wr32(se, AUD_I2C_TX_TRANS_LEN, 1u);
    wr32(se, AUD_GENI_M_CMD0, wrCmd);
    wr32(se, AUD_GENI_TX_FIFO0, static_cast<uint32_t>(reg));
    int rc = geniI2cWait(se);
    if (rc) return rc;

    // Phase 2: read 2 bytes (MSB first).
    uint32_t rdCmd = (2u << 27) | (static_cast<uint32_t>(d.i2c_addr & 0x7Fu) << 9);
    wr32(se, AUD_GENI_M_IRQ_CLEAR, 0xFFFFFFFFu);
    wr32(se, AUD_I2C_RX_TRANS_LEN, 2u);
    wr32(se, AUD_GENI_M_CMD0, rdCmd);
    rc = geniI2cWait(se);
    if (rc) return rc;

    if (!(rd32(se, AUD_GENI_RX_FIFO_STATUS) & AUD_GENI_RX_FIFO_WORDS)) return -22;
    uint32_t word = rd32(se, AUD_GENI_RX_FIFO0);
    uint8_t msb = static_cast<uint8_t>(word & 0xFFu);
    uint8_t lsb = static_cast<uint8_t>((word >> 8) & 0xFFu);
    *outVal = static_cast<uint16_t>((static_cast<uint16_t>(msb) << 8) | lsb);
    return 0;
}

int tfaUpdateBitsLocked(const struct aud_amp_desc &d, uint8_t reg, uint16_t clearMask, uint16_t setMask) {
    uint16_t v = 0;
    int rc = tfaReadRegLocked(d, reg, &v);
    if (rc) return rc;
    return tfaWriteRegLocked(d, reg, static_cast<uint16_t>((v & static_cast<uint16_t>(~clearMask)) | setMask));
}

// Board DTS: reset-gpios active high, reset-polarity = 1. The Linux driver asserts for 1 ms then releases for 1 ms.
void resetAmpGpio(const struct aud_amp_desc &d) {
    writeGpioCfg(d.reset_gpio, aud_pin_cfg(AUD_FUNC_GPIO, AUD_DRIVE_2MA, 0u, 1u));
    writeGpioOut(d.reset_gpio, true);
    IOSleep(1);
    writeGpioOut(d.reset_gpio, false);
    IOSleep(1);
}

uint8_t currentVolCodeLocked(void) {
    const uint32_t atten = gAud.useDbCurve
        ? tfa9894_db_tenths_to_atten_steps(gAud.volumeDbTenths, AUD_VOL_SAFE_CAP_STEPS)
        : tfa9894_percent_to_atten_steps(gAud.volumePct, AUD_VOL_SAFE_CAP_STEPS);
    return tfa9894_vol_code(atten);
}

int configureAmpLocked(unsigned idx) {
    const struct aud_amp_desc &d = kTb371fcAmps[idx];
    AmpRuntime &rt = gAud.amps[idx];
    if (!rt.probed) return -32;

    tfa_reg_pair plan[24];
    const size_t planCount = tfa9894_optimal_regs(rt.rev, plan, sizeof plan / sizeof plan[0]);
    if (planCount == 0u) return -35;

    // tfa98xx_init(): I2CR resets the I2C register map to POR defaults (auto-clearing), then hold the CoolFlux DSP in reset.
    int rc = tfaWriteRegLocked(d, AUD_TFA_REG_MODE, AUD_TFA_MODE_I2CR);
    if (rc) return rc;
    IOSleep(1);
    rc = tfaUpdateBitsLocked(d, AUD_TFA_REG_DSPRESET, 0u, AUD_TFA_DSP_RST);
    if (rc) return rc;

    // tfa9894_specific(): MTP unlock keys, then the per-revision optimal settings.
    rc = tfaWriteRegLocked(d, TFA9894_UNLOCK_REG, TFA9894_UNLOCK_KEY);
    if (rc) return rc;
    uint16_t key2 = 0;
    rc = tfaReadRegLocked(d, TFA9894_KEY2_REG, &key2);
    if (rc) return rc;
    rc = tfaWriteRegLocked(d, TFA9894_KEY3_REG, tfa9894_unlock_key3(key2));
    if (rc) return rc;
    for (size_t i = 0; i < planCount; ++i) {
        rc = tfaWriteRegLocked(d, plan[i].reg, plan[i].val);
        if (rc) return rc;
    }

    // CFSM soft mute + VOL: stay muted at the safe -12.0 dB ceiling until the line runs and "amp on" is issued.
    uint16_t reg51 = 0;
    rc = tfaReadRegLocked(d, AUD_TFA_REG_CFSM_VOL, &reg51);
    if (rc) return rc;
    reg51 = tfa9894_cfsm_apply(reg51, 1);
    reg51 = tfa9894_volume_set(reg51, currentVolCodeLocked());
    rc = tfaWriteRegLocked(d, AUD_TFA_REG_CFSM_VOL, reg51);
    if (rc) return rc;

    rt.configured = true;
    return 0;
}

int applyGainAndMuteAllLocked(void) {
    const uint8_t code = currentVolCodeLocked();
    const bool silentMute = gAud.streaming && (gAud.pcmGuard.auto_muted != 0u);
    const bool effMuted = gAud.muted || silentMute ||
                          (gAud.useDbCurve ? (gAud.volumeDbTenths <= AUD_HAL_VOLUME_MIN_DB_TENTH) : (gAud.volumePct == 0u));
    int lastErr = 0;
    uint32_t activeCount = 0u;
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        if (!gAud.amps[i].configured) continue;
        const struct aud_amp_desc &d = kTb371fcAmps[i];
        uint16_t reg51 = 0;
        int rc = tfaReadRegLocked(d, AUD_TFA_REG_CFSM_VOL, &reg51);
        if (!rc) {
            reg51 = tfa9894_volume_set(reg51, effMuted ? AUD_TFA_VOL_MUTE : code);
            reg51 = tfa9894_cfsm_apply(reg51, effMuted ? 1 : 0);
            rc = tfaWriteRegLocked(d, AUD_TFA_REG_CFSM_VOL, reg51);
        }
        if (rc) lastErr = rc;
        else if (!effMuted) ++activeCount;
    }
    tb371fc_audio_amps_active = activeCount;
    tb371fc_audio_volume_pct = gAud.volumePct;
    tb371fc_audio_volume_db_tenths = gAud.volumeDbTenths;
    tb371fc_audio_muted = gAud.muted ? 1u : 0u;
    tb371fc_audio_silence_automute = gAud.pcmGuard.auto_muted;
    tb371fc_audio_peak_sample = gAud.pcmGuard.peak_abs;
    return lastErr;
}

int mapHardware(void) {
    if (!mapRegion(AUD_GCC_BASE + AUD_GCC_VOTE_PAGE, 0x1000, gAud.gccVote)) return -1;
    if (!mapRegion(AUD_GCC_BASE + 0x1e000ULL, 0x1000, gAud.gccWrap2)) return -2;
    if (!mapRegion(AUD_GCC_BASE + 0x23000ULL, 0x1000, gAud.gccCore0)) return -3;
    if (!mapRegion(AUD_TLMM_BASE + AUD_TILE_WEST,  0xA0000ULL, gAud.tlmmWest)) return -4;
    if (!mapRegion(AUD_TLMM_BASE + AUD_TILE_SOUTH, 0x90000ULL, gAud.tlmmSouth)) return -5;
    if (!mapRegion(AUD_TLMM_BASE + AUD_TILE_NORTH, 0x80000ULL, gAud.tlmmNorth)) return -6;
    if (!mapRegion(AUD_I2C15_BASE, AUD_I2C15_SIZE, gAud.i2c15)) return -7;

    // Optional LPASS/ADSP window mappings for telemetry (non-fatal if restricted by firmware).
    if (mapRegion(AUD_ADSP_BASE, 0x1000, gAud.adsp)) gAud.lpassMask |= (1u << 0);
    if (mapRegion(AUD_RXMACRO_BASE, AUD_RXMACRO_SIZE, gAud.rxMacro)) gAud.lpassMask |= (1u << 1);
    if (mapRegion(AUD_TXMACRO_BASE, AUD_TXMACRO_SIZE, gAud.txMacro)) gAud.lpassMask |= (1u << 2);
    if (mapRegion(AUD_VAMACRO_BASE, AUD_VAMACRO_SIZE, gAud.vaMacro)) gAud.lpassMask |= (1u << 3);
    if (mapRegion(AUD_SWR1_BASE, AUD_SWR1_SIZE, gAud.swr1)) gAud.lpassMask |= (1u << 4);
    if (mapRegion(AUD_SWR2_BASE, AUD_SWR2_SIZE, gAud.swr2)) gAud.lpassMask |= (1u << 5);
    return 0;
}

} // namespace
#if defined(TB371FC_HAVE_IOAUDIO_FAMILY)
OSDefineMetaClassAndStructors(Tb371fcAudioEngine, IOAudioEngine)
OSDefineMetaClassAndStructors(Tb371fcAudioDevice, IOAudioDevice)

bool Tb371fcAudioEngine::initHardware(IOService *provider) {
    if (!IOAudioEngine::initHardware(provider)) return false;
    setDescription("Lenovo TB371FC Quad TFA9894 Speakers (PRIMARY_TDM_RX_0)");
    IOAudioSampleRate initialRate = { AUD_DEFAULT_RATE_HZ, 0 };
    setSampleRate(&initialRate);
    setNumSampleFramesPerBuffer(4096);
    setSampleOffsetPad(0);

    sampleBufBytes = 4096u * AUD_DEFAULT_CHANNELS * (AUD_DEFAULT_BIT_DEPTH / 8u);
    sampleBuf = IOMalloc(sampleBufBytes);
    if (!sampleBuf) return false;

    IOAudioStream *stream = new IOAudioStream;
    if (!stream || !stream->initWithAudioEngine(this, kIOAudioStreamDirectionOutput, 1)) {
        if (stream) stream->release();
        return false;
    }
    IOAudioStreamFormat fmt = {
        AUD_DEFAULT_CHANNELS,
        kIOAudioStreamSampleFormatLinearPCM,
        kIOAudioStreamNumericRepresentationSignedInt,
        AUD_DEFAULT_BIT_DEPTH,
        AUD_DEFAULT_BIT_DEPTH,
        kIOAudioStreamAlignmentHighByte,
        kIOAudioStreamByteOrderLittleEndian,
        true,
        0
    };
    stream->setSampleBuffer(sampleBuf, sampleBufBytes);
    stream->addAvailableFormat(&fmt, &initialRate, &initialRate);
    stream->setFormat(&fmt);
    addAudioStream(stream);
    stream->release();
    return true;
}

void Tb371fcAudioEngine::free(void) {
    if (sampleBuf) {
        IOFree(sampleBuf, sampleBufBytes);
        sampleBuf = nullptr;
    }
    IOAudioEngine::free();
}

IOReturn Tb371fcAudioEngine::performAudioEngineStart(void) {
    gAud.streaming = true;
    return kIOReturnSuccess;
}

IOReturn Tb371fcAudioEngine::performAudioEngineStop(void) {
    gAud.streaming = false;
    return kIOReturnSuccess;
}

UInt32 Tb371fcAudioEngine::getCurrentSampleFrame(void) {
    return 0;
}

IOReturn Tb371fcAudioEngine::performFormatChange(IOAudioStream *audioStream, const IOAudioStreamFormat *newFormat,
                                              const IOAudioSampleRate *newSampleRate) {
    (void)audioStream;
    (void)newFormat;
    (void)newSampleRate;
    return kIOReturnSuccess;
}

bool Tb371fcAudioDevice::initHardware(IOService *provider) {
    if (!IOAudioDevice::initHardware(provider)) return false;
    setDeviceName("Lenovo Pad Pro 12.7 Internal Speakers");
    setDeviceShortName("Pad Pro 12.7 Speakers");
    setManufacturerName("Lenovo / NXP TFA9894");

    Tb371fcAudioEngine *engine = new Tb371fcAudioEngine;
    if (!engine || !engine->init(nullptr)) {
        if (engine) engine->release();
        return false;
    }
    IOAudioControl *volCtl = IOAudioLevelControl::createVolumeControl(
        50, 0, 100, (-90 << 16), (-12 << 16),
        kIOAudioControlChannelIDAll, kIOAudioControlChannelNameAll,
        0, kIOAudioControlUsageOutput);
    if (volCtl) {
        volCtl->setValueChangeHandler(volumeChangeHandler, this);
        engine->addDefaultAudioControl(volCtl);
        volCtl->release();
    }
    IOAudioControl *muteCtl = IOAudioToggleControl::createMuteControl(
        true, kIOAudioControlChannelIDAll, kIOAudioControlChannelNameAll,
        0, kIOAudioControlUsageOutput);
    if (muteCtl) {
        muteCtl->setValueChangeHandler(muteChangeHandler, this);
        engine->addDefaultAudioControl(muteCtl);
        muteCtl->release();
    }
    activateAudioEngine(engine);
    engine->release();
    return true;
}

IOReturn Tb371fcAudioDevice::volumeChangeHandler(OSObject *target, IOAudioControl *volumeControl,
                                              SInt32 oldValue, SInt32 newValue) {
    (void)target; (void)volumeControl; (void)oldValue;
    int pct = (newValue < 0) ? 0 : (newValue > 100 ? 100 : static_cast<int>(newValue));
    return tb371fc_audio_set_volume_percent(static_cast<unsigned>(pct)) ? kIOReturnIOError : kIOReturnSuccess;
}

IOReturn Tb371fcAudioDevice::muteChangeHandler(OSObject *target, IOAudioControl *muteControl,
                                            SInt32 oldValue, SInt32 newValue) {
    (void)target; (void)muteControl; (void)oldValue;
    return tb371fc_audio_set_mute(newValue ? 1 : 0) ? kIOReturnIOError : kIOReturnSuccess;
}
#else
OSDefineMetaClassAndStructors(Tb371fcAudioEngine, IOService)
OSDefineMetaClassAndStructors(Tb371fcAudioDevice, IOService)

bool Tb371fcAudioEngine::start(IOService *provider) {
    if (!IOService::start(provider)) return false;
    setName("Tb371fcAudioEngine");
    setProperty("SampleRate", static_cast<uint64_t>(AUD_DEFAULT_RATE_HZ), 32);
    setProperty("Channels", static_cast<uint64_t>(AUD_QUAD_CHANNELS), 32);
    setProperty("BitDepth", static_cast<uint64_t>(AUD_DEFAULT_BIT_DEPTH), 32);
    setProperty("TDMPort", "PRIMARY_TDM_RX_0");
    registerService();
    return true;
}

void Tb371fcAudioEngine::stop(IOService *provider) {
    gAud.streaming = false;
    IOService::stop(provider);
}

IOReturn Tb371fcAudioEngine::setStreaming(bool active) {
    gAud.streaming = active;
    setProperty("Streaming", active);
    return kIOReturnSuccess;
}

bool Tb371fcAudioDevice::start(IOService *provider) {
    if (!IOService::start(provider)) return false;
    setName("Tb371fcAudioDevice");
    setProperty("compatible", "xiaomi,tb371fc-audio");
    setProperty("DeviceName", "Lenovo Pad Pro 12.7 Internal Speakers (4x TFA9894)");
    setProperty("AudioDeviceUID", "Speaker");
    setProperty("CompanionUID", "Hawking");
    setProperty("TransportType", static_cast<uint64_t>(AUD_HAL_TRANSPORT_BUILTIN), 32);
    setProperty("VolumeRangeDB", static_cast<uint64_t>(AUD_HAL_VOLUME_RANGE_DB), 32);
    setProperty("ZeroTimestampPeriod", static_cast<uint64_t>(AUD_HAL_TIMESTAMP_PERIOD), 32);
    setProperty("MaxOutputChannelCount", static_cast<uint64_t>(AUD_QUAD_CHANNELS), 32);
    setProperty("Codec", "qcom,wcd9380-codec");
    setProperty("ADSPFirmware", "qcom/sm8250/xiaomi/tb371fc/adsp.mbn");
    publishTelemetry();

    Tb371fcAudioEngine *eng = new Tb371fcAudioEngine;
    if (eng && eng->init() && eng->attach(this) && eng->start(this)) {
        eng->release();
    } else if (eng) {
        eng->release();
    }
    registerService();
    return true;
}

void Tb371fcAudioDevice::stop(IOService *provider) {
    IOService::stop(provider);
}

void Tb371fcAudioDevice::publishTelemetry(void) {
    setProperty("AmpsProbed", static_cast<uint64_t>(tb371fc_audio_amps_probed), 32);
    setProperty("AmpsActive", static_cast<uint64_t>(tb371fc_audio_amps_active), 32);
    setProperty("VolumePercent", static_cast<uint64_t>(gAud.volumePct), 32);
    setProperty("VolumeDbTenths", static_cast<uint64_t>(static_cast<uint32_t>(gAud.volumeDbTenths)), 32);
    setProperty("Muted", gAud.muted);
    setProperty("SilenceAutoMute", gAud.pcmGuard.auto_muted != 0u);
    setProperty("PeakSample", static_cast<uint64_t>(gAud.pcmGuard.peak_abs), 32);
    setProperty("SoundFrames", gAud.pcmGuard.sound_frames, 64);
    setProperty("LPASSWindows", static_cast<uint64_t>(gAud.lpassMask), 32);
}

IOReturn Tb371fcAudioDevice::setProperties(OSObject *properties) {
    OSDictionary *dict = OSDynamicCast(OSDictionary, properties);
    if (!dict) return kIOReturnBadArgument;
    if (OSBoolean *muteObj = OSDynamicCast(OSBoolean, dict->getObject("mute"))) {
        if (tb371fc_audio_set_mute(muteObj->isTrue() ? 1 : 0)) return kIOReturnIOError;
    }
    if (OSNumber *volObj = OSDynamicCast(OSNumber, dict->getObject("volume-percent"))) {
        if (tb371fc_audio_set_volume_percent(volObj->unsigned32BitValue())) return kIOReturnIOError;
    }
    if (OSNumber *dbObj = OSDynamicCast(OSNumber, dict->getObject("volume-db-tenths"))) {
        if (tb371fc_audio_set_volume_db_tenths(static_cast<int32_t>(dbObj->unsigned32BitValue()))) {
            return kIOReturnIOError;
        }
    }
    publishTelemetry();
    return kIOReturnSuccess;
}
#endif

extern "C" int tb371fc_audio_set_volume_percent(unsigned percent) {
    if (!gAud.lock || !gAud.hwReady) return -31;
    IOLockLock(gAud.lock);
    gAud.volumePct = (percent > 100u) ? 100u : percent;
    gAud.volumeDbTenths = aud_hal_milli_scalar_to_db_tenths(gAud.volumePct * 10u);
    gAud.useDbCurve = false;
    int rc = applyGainAndMuteAllLocked();
    updateRow("vol");
    IOLockUnlock(gAud.lock);
    return rc;
}

extern "C" int tb371fc_audio_set_volume_db_tenths(int32_t db_tenths) {
    if (!gAud.lock || !gAud.hwReady) return -31;
    IOLockLock(gAud.lock);
    if (db_tenths < AUD_HAL_VOLUME_MIN_DB_TENTH) db_tenths = AUD_HAL_VOLUME_MIN_DB_TENTH;
    if (db_tenths > AUD_HAL_VOLUME_MAX_DB_TENTH) db_tenths = AUD_HAL_VOLUME_MAX_DB_TENTH;
    gAud.volumeDbTenths = db_tenths;
    gAud.volumePct = (db_tenths <= AUD_HAL_VOLUME_MIN_DB_TENTH)
        ? 0u
        : static_cast<unsigned>((db_tenths - AUD_HAL_VOLUME_MIN_DB_TENTH) * 100 /
                                (AUD_HAL_VOLUME_MAX_DB_TENTH - AUD_HAL_VOLUME_MIN_DB_TENTH));
    gAud.useDbCurve = true;
    int rc = applyGainAndMuteAllLocked();
    updateRow("vol-db");
    IOLockUnlock(gAud.lock);
    return rc;
}

extern "C" int tb371fc_audio_set_mute(int muted) {
    if (!gAud.lock || !gAud.hwReady) return -31;
    IOLockLock(gAud.lock);
    gAud.muted = (muted != 0);
    int rc = applyGainAndMuteAllLocked();
    updateRow(muted ? "mute" : "unmute");
    IOLockUnlock(gAud.lock);
    return rc;
}

extern "C" int tb371fc_audio_observe_pcm16(const int16_t *samples, size_t frames, unsigned channels) {
    if (!gAud.lock || !gAud.hwReady) return -31;
    IOLockLock(gAud.lock);
    uint8_t prevAutoMute = gAud.pcmGuard.auto_muted;
    int hasSound = aud_pcm_guard_observe(&gAud.pcmGuard, samples, frames, channels);
    tb371fc_audio_peak_sample = gAud.pcmGuard.peak_abs;
    tb371fc_audio_silence_automute = gAud.pcmGuard.auto_muted;
    int rc = 0;
    if (gAud.pcmGuard.auto_muted != prevAutoMute) {
        rc = applyGainAndMuteAllLocked();
    }
    IOLockUnlock(gAud.lock);
    return rc ? rc : hasSound;
}

static void amplifierStages(uint32_t stage);
extern "C" void tb371fc_audio_probe(void) {
    static int started = 0;
    if (started) return;
    started = 1;

    // The audio DSP (adsp=1 survey, adsp=2 start) does not depend on the amplifier stages below.
    tb371fc_adsp_probe();
    const int dsp = tb371fc_adsp_running_requested();
    uint32_t audioStage = 0u;
    (void)PE_parse_boot_argn("audio", &audioStage, sizeof audioStage);
    if (dsp) tb371fc_apr_start();
    if (dsp >= 3 || (dsp >= 2 && audioStage >= 4u)) (void)tb371fc_sound_start();

    uint32_t stage = 0u;
    PE_parse_boot_argn("tb371fc-audio", &stage, sizeof stage);
    if (stage) amplifierStages(stage);
}

// ---- amplifiers by command (kern.tb371fc_apr "amp ..."), so that they can be brought up after the line works ----
// setup: stages 1 to 4, the line's pins and the register configuration; amplifiers stay CFSM soft-muted.
// clock: set VOL, keep CFSM muted: shows in STATUS whether the amplifier sees a stable clock (CLKS, bit 6).
// on N:  unmute at N eighths of a dB below full scale, at least AUD_VOL_SAFE_CAP_STEPS (-12 dB). Owner's approval needed.
// off:   CFSM soft mute at the mute code. status: registers to the log only. check: read back REV/VOL/STATUS.
static uint32_t gAmpSteps;      // attenuation while armed; 0: the amplifiers do not follow the line
enum { kAmpIdle, kAmpLocking, kAmpOn };
static uint32_t gAmpPhase;
static uint64_t gAmpSince, gAmpPolled;

static int amplifiersLocked(const char *what, int mute, int steps) {
    int error = 0;
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        if (!gAud.amps[i].configured) continue;
        const struct aud_amp_desc &d = kTb371fcAmps[i];
        uint16_t vol = 0, st = 0;
        int rc = tfaReadRegLocked(d, AUD_TFA_REG_CFSM_VOL, &vol);
        if (!rc) {
            uint16_t v = vol;
            if (steps >= 0) v = tfa9894_volume_set(v, tfa9894_vol_code(static_cast<uint32_t>(steps)));
            if (mute >= 0) v = tfa9894_cfsm_apply(v, mute);
            rc = tfaWriteRegLocked(d, AUD_TFA_REG_CFSM_VOL, v);
            vol = v;
        }
        if (!rc) rc = tfaReadRegLocked(d, AUD_TFA_REG_STATUS, &st);
        IOLog("Tb371fcAudio: amp %s %s rc=%d vol51=%04x status=%04x%s%s\n", what, d.label, rc, vol, st,
              tfa9894_clocks_stable(st) ? " clks" : "", (st & AUD_TFA_STATUS_FAULTS) ? " FAULT" : "");
        if (rc) error = rc;
        // A fault on any amplifier: never leave its output unmuted.
        if (!rc && (st & AUD_TFA_STATUS_FAULTS) && !(vol & (1u << AUD_TFA_CFSM_BIT))) {
            (void)tfaWriteRegLocked(d, AUD_TFA_REG_CFSM_VOL, tfa9894_cfsm_apply(vol, 1));
            error = -40;
        }
    }
    return error;
}

// Reads the live REV/VOL/STATUS back from every amplifier. Returns how many amplifiers look unhealthy.
static int amplifiersCheck(void) {
    int bad = 0;
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        const struct aud_amp_desc &d = kTb371fcAmps[i];
        if (!gAud.amps[i].configured) { IOLog("Tb371fcAudio: amp check %s: not set up\n", d.label); ++bad; continue; }
        uint16_t rev = 0, vol = 0, st = 0;
        int rc = tfaReadRegLocked(d, TFA9894_REV_REG, &rev);
        if (!rc) rc = tfaReadRegLocked(d, AUD_TFA_REG_CFSM_VOL, &vol);
        if (!rc) rc = tfaReadRegLocked(d, AUD_TFA_REG_STATUS, &st);
        const bool muted = (vol & (1u << AUD_TFA_CFSM_BIT)) != 0u;
        IOLog("Tb371fcAudio: amp check %s rev=%04x vol51=%04x status=%04x rc=%d cfsm=%u%s\n",
              d.label, rev, vol, st, rc, muted ? 1u : 0u,
              (st & AUD_TFA_STATUS_FAULTS) ? " FAULT" : "");
        if (rc || !tfa9894_rev_supported(rev) || (st & AUD_TFA_STATUS_FAULTS)) ++bad;
    }
    return bad;
}

extern "C" int tb371fc_audio_amps(const char *verb, uint32_t steps) {
    if (!strncmp(verb, "setup", 5)) {
        if (!gAud.lock) amplifierStages(4);
        return gAud.hwReady ? 0 : EIO;
    }
    if (!gAud.lock || !gAud.hwReady) return ENXIO;
    int rc = EINVAL;
    IOLockLock(gAud.lock);
    if (!strncmp(verb, "check", 5)) { (void)amplifiersCheck(); rc = 0; }
    else if (!strncmp(verb, "tune", 4)) {       // reset and set up again, muted; only while nothing plays
        rc = gAmpPhase != kAmpIdle ? EBUSY : 0;
        for (unsigned i = 0; !rc && i < AUD_AMP_COUNT; ++i) {
            if (!gAud.amps[i].probed) continue;
            resetAmpGpio(kTb371fcAmps[i]);
            if (configureAmpLocked(i)) rc = EIO;
        }
        if (!rc) (void)amplifiersCheck();
    }
    else if (!strncmp(verb, "status", 6)) rc = amplifiersLocked("status", -1, -1);
    else if (!strncmp(verb, "off", 3)) { gAmpSteps = 0; gAmpPhase = kAmpIdle; rc = amplifiersLocked("off", 1, static_cast<int>(AUD_VOL_MUTE_STEPS)); }
    else if (!strncmp(verb, "clock", 5)) { gAmpSteps = 0; gAmpPhase = kAmpIdle; rc = amplifiersLocked("clock", 1, static_cast<int>(AUD_VOL_MUTE_STEPS)); }
    else if (!strncmp(verb, "on", 2) && steps >= AUD_VOL_SAFE_CAP_STEPS && steps <= AUD_VOL_MUTE_STEPS) {
        gAmpSteps = steps;      // takes effect when the line starts (tb371fc_audio_line)
        rc = 0;
    }
    IOLockUnlock(gAud.lock);
    return rc > 0 ? rc : rc ? EIO : 0;
}

// From Tb371fcSound: after the line's clock started, and before it stops. Does nothing until "amp on".
// The amplifiers are put in "clock" state (CFSM muted, VOL set): the poll unmutes them once all four report
// STATUS.CLKS. No stable clock in 3 s: all stay muted.
static void amplifiersShut(const char *why) {
    gAmpPhase = kAmpIdle;
    gAmpSteps = 0;              // not again until the next "amp on"
    IOLog("Tb371fcAudio: amplifiers off: %s\n", why);
    (void)amplifiersLocked("off", 1, static_cast<int>(AUD_VOL_MUTE_STEPS));
}
extern "C" void tb371fc_audio_line(int running) {
    if (!gAud.lock || !gAud.hwReady) return;
    IOLockLock(gAud.lock);
    if (gAmpSteps && running) {
        const int rc = amplifiersLocked("clock", 1, static_cast<int>(gAmpSteps));
        if (rc) amplifiersShut("no answer");
        else { gAmpPhase = kAmpLocking; gAmpSince = gAmpPolled = 0; }
    } else if (gAmpSteps) { gAmpPhase = kAmpIdle; (void)amplifiersLocked("off", 1, static_cast<int>(AUD_VOL_MUTE_STEPS)); }
    IOLockUnlock(gAud.lock);
}
extern "C" void tb371fc_audio_line_poll(uint64_t now) {
    if (!gAud.lock || !gAud.hwReady || !gAmpPhase || now - gAmpPolled < (gAmpPhase == kAmpOn ? 500u : 50u)) return;
    IOLockLock(gAud.lock);
    gAmpPolled = now;
    if (!gAmpSince) gAmpSince = now;
    unsigned locked = 0;
    bool fault = false;
    for (unsigned i = 0; gAmpPhase && i < AUD_AMP_COUNT; ++i) {
        uint16_t st = 0;
        if (!gAud.amps[i].configured || tfaReadRegLocked(kTb371fcAmps[i], AUD_TFA_REG_STATUS, &st)) continue;
        if (tfa9894_clocks_stable(st)) ++locked;
        if (st & AUD_TFA_STATUS_FAULTS) fault = true;
    }
    if (!gAmpPhase) {}
    else if (fault) amplifiersShut("fault");
    else if (gAmpPhase == kAmpOn) { if (locked != AUD_AMP_COUNT) amplifiersShut("lost the clock"); }
    else if (locked == AUD_AMP_COUNT) {
        gAmpPhase = kAmpOn;
        IOLog("Tb371fcAudio: all locked %llu ms after the first look\n", now - gAmpSince);
        if (amplifiersLocked("on", 0, static_cast<int>(gAmpSteps))) amplifiersShut("switching on failed");
    } else if (now - gAmpSince > 3000) amplifiersShut("no lock in 3 s");
    IOLockUnlock(gAud.lock);
}
static void amplifierStages(uint32_t stage) {
    tb371fc_audio_stage_req = stage;
    IOLog("Tb371fcAudio: boot args stage=%u cap=%u steps\n", stage, AUD_VOL_SAFE_CAP_STEPS);
    gAud.lock = IOLockAlloc();
    if (!gAud.lock) {
        tb371fc_audio_error = -1;
        updateRow("lock-fail");
        return;
    }

    int rc = mapHardware();
    if (rc) {
        tb371fc_audio_error = rc;
        updateRow("map-fail");
        IOLog("Tb371fcAudio: MMIO map failed (%d)\n", rc);
        return;
    }

    // Stage 1: read-only snapshot of GCC wrapper 2 clocks, i2c15 pins, MI2S0 pins, and LPASS windows.
    const uint32_t vote2 = rd32(gAud.gccVote.va, AUD_GCC_VOTE_WRAP2 & 0xFFFu);
    const uint32_t s1Cbcr = rd32(gAud.gccWrap2.va, AUD_HALT_WRAP2_S1 & 0xFFFu);
    const uint32_t rcgCfg = rd32(gAud.gccWrap2.va, AUD_S1_WRAP2_RCG & 0xFFFu);
    const uint32_t tdmSck = rd32(gAud.tlmmWest.va, AUD_GPIO_TDM_SCK * AUD_GPIO_STRIDE);
    const uint32_t i2cSda = rd32(gAud.tlmmSouth.va, AUD_GPIO_I2C15_SDA * AUD_GPIO_STRIDE);
    IOLog("Tb371fcAudio: stage1 vote2=%08x s1=%08x rcg=%08x tdmSck=%08x i2cSda=%08x lpassMask=%02x\n",
          vote2, s1Cbcr, rcgCfg, tdmSck, i2cSda, gAud.lpassMask);
    tb371fc_audio_stage_done = 1u;
    updateRow("snap");
    if (stage < 2u) return;

    // Stage 2: point the SE2 RCG at the 19.2 MHz TCXO (div 1), vote QUPV3_2 + SE2 clocks, mux i2c15 and MI2S0 pins.
    const uint32_t wantRcg = (rcgCfg & ~AUD_RCG_CFG_SRC_MASK) | (AUD_RCG_DIV_1 << 8) | AUD_RCG_SRC_TCXO;
    if (rcgCfg != wantRcg) {
        wr32(gAud.gccWrap2.va, AUD_S1_WRAP2_RCG & 0xFFFu, wantRcg);
        IODelay(10);
    }
    wr32(gAud.gccVote.va, AUD_GCC_VOTE_WRAP2 & 0xFFFu, vote2 | AUD_VOTE_WRAP2_ALL);
    (void)rd32(gAud.gccVote.va, AUD_GCC_VOTE_WRAP2 & 0xFFFu);
    if ((rc = waitClkReady(gAud.gccWrap2.va, AUD_HALT_WRAP2_M_AHB & 0xFFFu, true)) != 0 ||
        (rc = waitClkReady(gAud.gccWrap2.va, AUD_HALT_WRAP2_S_AHB & 0xFFFu, true)) != 0 ||
        (rc = waitClkReady(gAud.gccCore0.va, AUD_HALT_WRAP2_CORE & 0xFFFu, false)) != 0 ||
        (rc = waitClkReady(gAud.gccCore0.va, AUD_HALT_WRAP2_CORE_2X & 0xFFFu, false)) != 0 ||
        (rc = waitClkReady(gAud.gccWrap2.va, AUD_HALT_WRAP2_S1 & 0xFFFu, false)) != 0) {
        tb371fc_audio_error = rc;
        updateRow("clk-fail");
        IOLog("Tb371fcAudio: QUPV3_2/SE2 clock wait failed (%d)\n", rc);
        return;
    }

    // Configure i2c15 (GPIO 44 SDA / 45 SCL, SOUTH, function qup15) and primary TDM (MI2S0 GPIO 138..141, WEST, func 1, 8 mA).
    writeGpioCfg(AUD_GPIO_I2C15_SDA, aud_pin_cfg(AUD_FUNC_QUP15, AUD_DRIVE_2MA, 0u, 0u));
    writeGpioCfg(AUD_GPIO_I2C15_SCL, aud_pin_cfg(AUD_FUNC_QUP15, AUD_DRIVE_2MA, 0u, 0u));
    writeGpioCfg(AUD_GPIO_TDM_SCK,  aud_pin_cfg(AUD_FUNC_MI2S0, AUD_DRIVE_8MA, 0u, 0u));
    writeGpioCfg(AUD_GPIO_TDM_DIN,  aud_pin_cfg(AUD_FUNC_MI2S0, AUD_DRIVE_8MA, 0u, 0u));
    writeGpioCfg(AUD_GPIO_TDM_DOUT, aud_pin_cfg(AUD_FUNC_MI2S0, AUD_DRIVE_8MA, 0u, 0u));
    writeGpioCfg(AUD_GPIO_TDM_WS,   aud_pin_cfg(AUD_FUNC_MI2S0, AUD_DRIVE_8MA, 0u, 0u));

    gAud.fwRev15 = rd32(gAud.i2c15.va, AUD_GENI_FW_REVISION_RO);
    if (((gAud.fwRev15 >> 8) & 0xFFu) != AUD_GENI_PROTO_I2C) {
        tb371fc_audio_error = -15;
        updateRow("proto-mismatch");
        IOLog("Tb371fcAudio: GENI proto mismatch i2c15=%08x\n", gAud.fwRev15);
        return;
    }

    geniI2cInit(gAud.i2c15.va);
    tb371fc_audio_stage_done = 2u;
    updateRow("buses-ok");
    if (stage < 3u) return;

    // Stage 3: reset & probe all 4 TFA9894 smart amps (read REVISIONNUMBER 0x03 & STATUS 0x10, keep muted).
    uint32_t probed = 0u;
    IOLockLock(gAud.lock);
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        const struct aud_amp_desc &d = kTb371fcAmps[i];
        resetAmpGpio(d);
        uint16_t rev = 0, st = 0;
        const int readStatus = tfaReadRegLocked(d, TFA9894_REV_REG, &rev);
        tfa_reg_pair plan[24];
        const bool known = tfa9894_rev_supported(rev) && tfa9894_optimal_regs(rev, plan, sizeof plan / sizeof plan[0]) > 0u;
        if (readStatus == 0 && known) {
            (void)tfaReadRegLocked(d, AUD_TFA_REG_STATUS, &st);
            gAud.amps[i].probed = true;
            gAud.amps[i].rev = rev;
            gAud.amps[i].status = st;
            ++probed;
            IOLog("Tb371fcAudio: %s i2c15@0x%02x rev=0x%04x status=0x%04x\n", d.label, d.i2c_addr, rev, st);
        } else {
            IOLog("Tb371fcAudio: %s i2c15@0x%02x probe failed (read=%d rev=0x%04x)\n", d.label, d.i2c_addr, readStatus, rev);
        }
    }
    IOLockUnlock(gAud.lock);
    tb371fc_audio_amps_probed = probed;
    if (probed == 0u) {
        tb371fc_audio_error = -33;
        updateRow("no-amps");
        return;
    }
    tb371fc_audio_stage_done = 3u;
    updateRow("probed");
    if (stage < 4u) return;

    // Stage 4: I2CR, DSP reset, MTP unlock, per-revision optimal settings, CFSM mute + safe -12.0 dB VOL.
    IOLockLock(gAud.lock);
    uint32_t configured = 0u;
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        if (gAud.amps[i].probed && configureAmpLocked(i) == 0) {
            ++configured;
        }
    }
    gAud.hwReady = (configured > 0u);
    for (unsigned i = 0; i < AUD_AMP_COUNT; ++i) {
        const struct aud_amp_desc &d = kTb371fcAmps[i];
        if (!gAud.amps[i].configured) {
            IOLog("Tb371fcAudio: %s not configured\n", d.label);
            continue;
        }
        uint16_t rev = 0, vol = 0, st = 0;
        int rrc = tfaReadRegLocked(d, TFA9894_REV_REG, &rev);
        if (!rrc) rrc = tfaReadRegLocked(d, AUD_TFA_REG_CFSM_VOL, &vol);
        if (!rrc) rrc = tfaReadRegLocked(d, AUD_TFA_REG_STATUS, &st);
        IOLog("Tb371fcAudio: %s tuned rc=%d rev=0x%04x vol51=0x%04x status=0x%04x\n", d.label, rrc, rev, vol, st);
        // Compact copy for BootRamoops, which prints it again before the timed restart (the console ring can wrap past this).
        size_t used = 0;
        while (used < sizeof tb371fc_audio_tune_row && tb371fc_audio_tune_row[used]) ++used;
        if (used + 1u < sizeof tb371fc_audio_tune_row)
            snprintf(tb371fc_audio_tune_row + used, sizeof tb371fc_audio_tune_row - used, "%s%u:%d %04x %04x %04x",
                     used ? " | " : "", i, rrc, rev, vol, st);
    }
    IOLockUnlock(gAud.lock);
    if (!gAud.hwReady) {
        tb371fc_audio_error = -34;
        updateRow("cfg-fail");
        return;
    }

    // Tuning containers staged from the vendor /firmware partition (weak symbols; empty when not staged).
    if (&tb371fc_audio_tfa9894_qs_fw != nullptr && &tb371fc_audio_tfa9894_qs_size != nullptr) {
        gAud.containerQs = static_cast<uint8_t>(tfa9894_container_valid(tb371fc_audio_tfa9894_qs_fw, tb371fc_audio_tfa9894_qs_size));
        IOLog("Tb371fcAudio: TFA9894 tuning QS container: %u B valid=%u\n", (unsigned)tb371fc_audio_tfa9894_qs_size, gAud.containerQs);
    }
    if (&tb371fc_audio_tfa9894_yc_fw != nullptr && &tb371fc_audio_tfa9894_yc_size != nullptr) {
        gAud.containerYc = static_cast<uint8_t>(tfa9894_container_valid(tb371fc_audio_tfa9894_yc_fw, tb371fc_audio_tfa9894_yc_size));
        IOLog("Tb371fcAudio: TFA9894 tuning YC container: %u B valid=%u\n", (unsigned)tb371fc_audio_tfa9894_yc_size, gAud.containerYc);
    }

    tb371fc_audio_stage_done = 4u;
    updateRow("tuned");
    if (stage < 5u) return;

    // Stage 5: publish CoreAudio IOKit bridge (Tb371fcAudioDevice + Tb371fcAudioEngine).
    Tb371fcAudioDevice *dev = new Tb371fcAudioDevice;
    IOService *parent = IOService::getResourceService();
    if (dev && parent && dev->init() && dev->attach(parent) && dev->start(parent)) {
        gAudioDev = dev;
#if !defined(TB371FC_HAVE_IOAUDIO_FAMILY)
        gAudioDev->publishTelemetry();
#else
        (void)gAudioDev;
#endif
        tb371fc_audio_stage_done = 5u;
        updateRow("published");
        IOLog("Tb371fcAudio: CoreAudio IOKit device published (%u amps probed, %u configured)\n",
              probed, configured);
    } else {
        if (dev) dev->release();
        tb371fc_audio_error = -40;
        updateRow("iokit-fail");
    }
}
