// SPDX-License-Identifier: BSD-2-Clause-Patent
// Public interface for Tier 3 XNU EL0+EL1 Software PAC & ARMv8.3+/v8.4+ Trap Emulator (`Tb371fcSwPac`).
#ifndef TB371FC_SWPAC_H
#define TB371FC_SWPAC_H

#include <stdint.h>
#include "SwPacBoard.h"

#ifdef __cplusplus
extern "C" {
#endif

// Boot-log status row (`BootRamoops.c` logs `swpac: ...`) and live telemetry counters.
extern char tb371fc_swpac_row[160];
extern volatile uint64_t tb371fc_swpac_el0_traps;
extern volatile uint64_t tb371fc_swpac_el1_traps;
extern volatile uint64_t tb371fc_swpac_patched;
extern volatile uint64_t tb371fc_swpac_ldraa;
extern volatile uint64_t tb371fc_swpac_fjcvtzs;
extern volatile uint64_t tb371fc_swpac_ldapr;
extern volatile uint64_t tb371fc_swpac_fcma;
extern volatile uint64_t tb371fc_swpac_flagm;
extern volatile uint64_t tb371fc_swpac_pstate;
extern volatile uint64_t tb371fc_swpac_sha3;
extern volatile uint64_t tb371fc_swpac_mem_faults;
extern volatile uint64_t tb371fc_swpac_fast_hits;
extern volatile uint32_t tb371fc_swpac_mode;

// Late board probe entry point (`LegacyDisplayProbe.cpp`): parses `sw-pac=canonical|qarma|off`
// and publishes the `Tb371fcSwPac` IOKit telemetry service.
void tb371fc_swpac_probe(void);

// Synchronous UNDEF trap hooks invoked from XNU `osfmk/arm64/sleh.c`:
//   arm_saved_state:  `arm_saved_state64_t *` (opaque here for pure-C header portability)
//   arm_neon_state:   `arm_neon_saved_state64_t *` from `arm_context_t->ns.ns_64` (may be NULL;
//                     required for FEAT_SHA3 / FEAT_SHA512 / FEAT_FCMA / FJCVTZS so NEON writes
//                     persist across `exception_return` `ldp q0..q31` before `eret`!)
//   esr:              raw `ESR_EL1`
//   is_el1:           0 for EL0 user trap, 1 for EL1 kernel trap (non-reentrant fast path)
// Returns 1 if the instruction was emulated (state updated), 0 to fall through to XNU's handler.
int tb371fc_swpac_handle_sleh_ctx(void *arm_saved_state, void *arm_neon_state, uint64_t esr, int is_el1);
int tb371fc_swpac_handle_sleh(void *arm_saved_state, uint64_t esr, int is_el1);

// Optional shared-region / dyld pointer-signing helper for `osfmk/vm/vm_shared_region.c`.
// In canonical mode (default) returns `ptr` stripped/canonicalized; in QARMA mode signs via QARMA-64.
uint64_t tb371fc_swpac_sign_user_ptr(uint64_t ptr, uint32_t key_id, uint64_t discriminator);

// Tier 2 trap-once in-place code patcher hook (exported by `Tb371fcSwPacPatcher.h`, weak-imported here).
// Returns 0 on successful atomic rewrite + D/I-cache sync, or negative errno if disabled/refused.
extern int tb371fc_swpac_try_patch(uint64_t va, uint32_t orig_insn, int is_el1, int canonical_mode)
    __attribute__((weak_import));

#ifdef __cplusplus
}

#ifdef KERNEL
#include <IOKit/IOService.h>

class Tb371fcSwPac : public IOService {
    OSDeclareDefaultStructors(Tb371fcSwPac)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    void publishTelemetry(void);
};
#endif
#endif

#endif
