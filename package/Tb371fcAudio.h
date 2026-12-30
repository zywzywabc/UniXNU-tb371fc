// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public interface for tb371fc's internal audio driver (quad NXP TFA9894 smart amps on i2c15 + LPASS/ADSP + CoreAudio bridge).
#ifndef TB371FC_AUDIO_H
#define TB371FC_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Boot-log status row and counters (consumed by BootRamoops.c or diagnostics).
extern char tb371fc_audio_row[128];
extern char tb371fc_audio_tune_row[192];
extern volatile uint32_t tb371fc_audio_stage_req;
extern volatile uint32_t tb371fc_audio_stage_done;
extern volatile uint32_t tb371fc_audio_amps_probed;
extern volatile uint32_t tb371fc_audio_amps_active;
extern volatile uint32_t tb371fc_audio_volume_pct;
extern volatile int32_t  tb371fc_audio_volume_db_tenths;
extern volatile uint32_t tb371fc_audio_muted;
extern volatile uint32_t tb371fc_audio_silence_automute;
extern volatile uint32_t tb371fc_audio_peak_sample;
extern volatile int tb371fc_audio_error;

// Weak-linked TFA9894 DSP tuning containers staged from .cache/firmware/audio (tfa98xx_QS.cnt / tfa98xx_YC.cnt).
extern const uint8_t tb371fc_audio_tfa9894_qs_fw[] __attribute__((weak_import));
extern const uint32_t tb371fc_audio_tfa9894_qs_size __attribute__((weak_import));
extern const uint8_t tb371fc_audio_tfa9894_yc_fw[] __attribute__((weak_import));
extern const uint32_t tb371fc_audio_tfa9894_yc_size __attribute__((weak_import));

// Staged entry point invoked from LegacyDisplayProbe.cpp's late probe (boot arg: tb371fc-audio=<0..5>).
void tb371fc_audio_probe(void);

// Amplifiers by command, for test images: "setup", "check", "tune", "status", "clock", "on" (steps: eighths of a dB of attenuation), "off".
int tb371fc_audio_amps(const char *verb, uint32_t steps);
void tb371fc_audio_line(int running);
void tb371fc_audio_line_poll(uint64_t now_ms);   // from the sound thread while the line runs

// Runtime master volume (0..100% or -480..0 tenths of dB) and mute controls across all active TFA9894 amps.
int tb371fc_audio_set_volume_percent(unsigned percent);
int tb371fc_audio_set_volume_db_tenths(int32_t db_tenths);
int tb371fc_audio_set_mute(int muted);

// Observe outgoing 16-bit PCM frames for silence auto-mute protection & peak telemetry.
int tb371fc_audio_observe_pcm16(const int16_t *samples, size_t frames, unsigned channels);

#ifdef __cplusplus
}

#ifdef KERNEL
#include <IOKit/IOService.h>

#if defined(__has_include)
#if __has_include(<IOKit/audio/IOAudioDevice.h>) && __has_include(<IOKit/audio/IOAudioEngine.h>)
#define TB371FC_HAVE_IOAUDIO_FAMILY 1
#include <IOKit/audio/IOAudioDevice.h>
#include <IOKit/audio/IOAudioEngine.h>
#include <IOKit/audio/IOAudioStream.h>
#include <IOKit/audio/IOAudioLevelControl.h>
#include <IOKit/audio/IOAudioToggleControl.h>
#endif
#endif

#if defined(TB371FC_HAVE_IOAUDIO_FAMILY)
class Tb371fcAudioEngine : public IOAudioEngine {
    OSDeclareDefaultStructors(Tb371fcAudioEngine)

    void *sampleBuf = nullptr;
    size_t sampleBufBytes = 0;

public:
    bool initHardware(IOService *provider) override;
    void free(void) override;
    IOReturn performAudioEngineStart(void) override;
    IOReturn performAudioEngineStop(void) override;
    UInt32 getCurrentSampleFrame(void) override;
    IOReturn performFormatChange(IOAudioStream *audioStream, const IOAudioStreamFormat *newFormat,
                                 const IOAudioSampleRate *newSampleRate) override;
};

class Tb371fcAudioDevice : public IOAudioDevice {
    OSDeclareDefaultStructors(Tb371fcAudioDevice)

public:
    bool initHardware(IOService *provider) override;
    static IOReturn volumeChangeHandler(OSObject *target, IOAudioControl *volumeControl,
                                        SInt32 oldValue, SInt32 newValue);
    static IOReturn muteChangeHandler(OSObject *target, IOAudioControl *muteControl,
                                      SInt32 oldValue, SInt32 newValue);
};
#else
// Lightweight CoreAudio / IOAudio2-compatible IOKit bridge when macOS IOAudioFamily headers are not in the XNU SDK.
class Tb371fcAudioEngine : public IOService {
    OSDeclareDefaultStructors(Tb371fcAudioEngine)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setStreaming(bool active);
};

class Tb371fcAudioDevice : public IOService {
    OSDeclareDefaultStructors(Tb371fcAudioDevice)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn setProperties(OSObject *properties) override;
    void publishTelemetry(void);
};
#endif
#endif
#endif

#endif
