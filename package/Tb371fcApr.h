/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* The APR transport to tb371fc's audio DSP (SM8250 firmware speaks APR, not the GPR of SM8550) over Tb371fcAdsp's "apr_audio_svc" channel. */
#ifndef TB371FC_APR_H
#define TB371FC_APR_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define TB371FC_APR_MAX 512u
#define TB371FC_APR_BUFFER (256u * 1024u)
typedef struct {
    uint32_t up;            /* the DSP opened the channel */
    uint32_t buffer_error;  /* 0: the buffer is mapped for the DSP */
    uint64_t buffer_pa;     /* as the DSP sees it (AprWindow.h); its address is buffer_pa | 1 << 32 (stream 0x1801 & 15) */
    uint32_t sent, received, dropped;
    const char *smmu;       /* the SMMU helper's error, or null */
} Tb371fcAprInfo;
void tb371fc_apr_start(void);
/* One whole packet, header included. 0 queued, otherwise an errno value. */
int tb371fc_apr_packet(const void *packet, uint32_t length);
/* Takes the oldest received packet: its length, 0 when there is none. */
uint32_t tb371fc_apr_take(void *to, uint32_t room);
/* Maps the buffer and the SMMU stream, once; 0 or an errno value. */
int tb371fc_apr_map(void);
/* Fills the buffer with a sine of 16-bit samples, peak at most 1024 (-30 dBFS); hz 0 is silence. */
int tb371fc_apr_tone(uint32_t hz, uint32_t peak, uint32_t channels);
void tb371fc_apr_info(Tb371fcAprInfo *info);
/* The mapped buffer (write-combined), null before tb371fc_apr_map; and one listener for received packets, on the DSP thread. */
void *tb371fc_apr_buffer(void);
void tb371fc_apr_listen(void (*listener)(const uint8_t *packet, uint32_t length));
#ifdef __cplusplus
}
#endif
#endif
