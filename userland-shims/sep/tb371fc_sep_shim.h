// SPDX-License-Identifier: BSD-2-Clause-Patent
// Userland SEP / AppleKeyStore compatibility shim for Xiaomi Pad 6 (tb371fc, SM8250) on UniXNU.
//
// Clean BSD-2-Clause-Patent implementation informed by Darwin MobileKeyBag / libaks / securityd IOKit ABI
// documented in:
//   - hakios-xnu-kernel (https://github.com/oosexgang/hakios-xnu-kernel, NOTICE.md, APSL-2.0):
//     drivers/iokit/MiniAppleKeyStore.cpp & components/sep/keychain_test.c
//   - package/KeyStoreProbe.cpp (sheng-aks=1, sheng-aks-sls=<0..7>, selector telemetry counters)
//
// SECURITY NOTICE:
//   SM8250 (Xiaomi Pad 6) has no Apple Secure Enclave Processor (SEP). The key-wrap envelope provided here is a
//   deterministic, reversible RFC 3394-sized (+8 byte) software transform intended solely to unblock Darwin
//   securityd / MobileKeyBag / SpringBoard bring-up on ephemeral or development data volumes. It provides NO
//   cryptographic secrecy on persistent storage.
#ifndef TB371FC_SEP_SHIM_H
#define TB371FC_SEP_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// ============================================================================================================================
// 1. Darwin AppleKeyStore External Method Selectors (MobileKeyBag.framework / libaks ABI)
// ============================================================================================================================
enum tb371fc_aks_selector {
    TB371FC_AKS_SEL_OPEN_CHECK          = 0x00u,
    TB371FC_AKS_SEL_GET_LOCK_STATE      = 0x07u, // in: handle; out: scalar[0] = state flags
    TB371FC_AKS_SEL_LOCK_DEVICE         = 0x08u,
    TB371FC_AKS_SEL_UNLOCK_DEVICE       = 0x09u,
    TB371FC_AKS_SEL_WRAP_KEY            = 0x0au, // in: scalar[handle, class], struct[key]; out: scalar[class], struct[8+len]
    TB371FC_AKS_SEL_UNWRAP_KEY          = 0x0bu, // in: scalar[handle, class], struct[8+len]; out: struct[key]
    TB371FC_AKS_SEL_UNLOCK_BAG          = 0x0cu,
    TB371FC_AKS_SEL_GET_SYSTEM          = 0x0eu, // out: scalar[0] = system keybag handle (0)
    TB371FC_AKS_SEL_GET_DEVICE_STATE    = 0x11u, // in: handle; out: DER SET { SEQUENCE { UTF8String, INTEGER } ... }
    TB371FC_AKS_SEL_GET_BAG_UUID        = 0x17u, // out: 16-byte system bag UUID
    TB371FC_AKS_SEL_ASSERT_HOLD         = 0x1au,
    TB371FC_AKS_SEL_ASSERT_DROP         = 0x1bu,
    TB371FC_AKS_SEL_GET_CONFIGURATION   = 0x1fu, // in: handle; out: DER SET { bd, gp, mua }
    TB371FC_AKS_SEL_LOCK_DEVICE_NOW     = 0x20u,
    TB371FC_AKS_SEL_GET_EXTENDED_STATE  = 0x23u, // same DER layout as GET_DEVICE_STATE
    TB371FC_AKS_SEL_GENERATION          = 0x28u, // out: scalar[0] = generation
    TB371FC_AKS_SEL_ASSERT_PROMOTE      = 0x64u,
    TB371FC_AKS_SEL_ASSERT_CONSUME      = 0x65u,
    TB371FC_AKS_SEL_NOTIFY_STATE_SET    = 0x66u, // records that first-unlock notification was posted
    TB371FC_AKS_SEL_NOTIFY_STATE_IS_SET = 0x67u, // out: scalar[0] = 0/1
    TB371FC_AKS_SEL_PREWARM             = 0x73u,
};

// Protection classes matching Security's SecKeybagSupport.h / libaks numbering.
enum tb371fc_aks_key_class {
    TB371FC_AKS_CLASS_AK   = 6u,  // kSecAttrAccessibleWhenUnlocked
    TB371FC_AKS_CLASS_CK   = 7u,  // kSecAttrAccessibleAfterFirstUnlock
    TB371FC_AKS_CLASS_DK   = 8u,  // kSecAttrAccessibleAlways
    TB371FC_AKS_CLASS_AKU  = 9u,  // kSecAttrAccessibleWhenUnlockedThisDeviceOnly
    TB371FC_AKS_CLASS_CKU  = 10u, // kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly
    TB371FC_AKS_CLASS_DKU  = 11u, // kSecAttrAccessibleAlwaysThisDeviceOnly
    TB371FC_AKS_CLASS_AKPU = 12u, // kSecAttrAccessibleWhenPasscodeSetThisDeviceOnly (refused when no passcode)
};

// Device lock states (matching MobileKeyBag & package/KeyStoreProbe.cpp sheng-aks-sls=<0..7>).
enum tb371fc_aks_lock_state {
    TB371FC_AKS_LOCK_UNLOCKED             = 0u,
    TB371FC_AKS_LOCK_LOCKED               = 1u,
    TB371FC_AKS_LOCK_LOCKING              = 2u,
    TB371FC_AKS_LOCK_DISABLED_NO_PASSCODE = 3u,
};

// State flags returned by kAKSGetLockState and DER "ss".
#define TB371FC_AKS_FLAG_LOCKED              (1u << 0)
#define TB371FC_AKS_FLAG_NO_PASSCODE         (1u << 1)
#define TB371FC_AKS_FLAG_UNLOCKED_SINCE_BOOT (1u << 2)
#define TB371FC_AKS_DEFAULT_STATE_FLAGS      (TB371FC_AKS_FLAG_NO_PASSCODE | TB371FC_AKS_FLAG_UNLOCKED_SINCE_BOOT) // 0x6

// Standard IOKit-compatible IOReturn values used by AppleKeyStoreUserClient.
#define TB371FC_AKS_OK                0
#define TB371FC_AKS_ERR_BAD_ARG       (-536870206) // kIOReturnBadArgument  (0xe00002c2)
#define TB371FC_AKS_ERR_NO_SPACE      (-536870181) // kIOReturnNoSpace      (0xe00002db)
#define TB371FC_AKS_ERR_NOT_PERMITTED (-536870174) // kIOReturnNotPermitted (0xe00002e2)
#define TB371FC_AKS_ERR_UNSUPPORTED   (-536870201) // kIOReturnUnsupported  (0xe00002c7)
#define TB371FC_AKS_ERR_LOCKED        (-536870171) // kIOReturnNotPrivileged/locked gate (0xe00002e5)

#define TB371FC_AKS_MAX_KEY_BYTES     64u
#define TB371FC_AKS_WRAP_OVERHEAD     8u
#define TB371FC_AKS_WRAP_MAX_BYTES    (TB371FC_AKS_MAX_KEY_BYTES + TB371FC_AKS_WRAP_OVERHEAD)
#define TB371FC_AKS_UUID_BYTES        16u
#define TB371FC_AKS_DER_MAX_BYTES     128u
#define TB371FC_AKS_TRACKED_SELECTORS 128u
#define TB371FC_AKS_DEFAULT_MUA       10u

// ============================================================================================================================
// 2. Context & Portable External Method Arguments
// ============================================================================================================================
struct tb371fc_sep_ctx {
    uint8_t lock_state;          // tb371fc_aks_lock_state (default 3 = disabled / no passcode, or 0 via sheng-aks-sls=0)
    uint8_t passcode_set;        // 0 = no passcode (default), 1 = passcode configured (enables lock/unlock & AKPU)
    uint8_t unlocked_since_boot; // 1 once unlocked since boot (default 1 when no passcode)
    uint8_t notify_state_set;    // toggled by TB371FC_AKS_SEL_NOTIFY_STATE_SET (0x66)
    uint8_t failed_attempts;
    uint8_t backoff_delay;
    uint8_t grace_period;
    uint8_t max_unlock_attempts; // default 10 ("mua")
    uint32_t assert_count;
    uint32_t generation;
    uint8_t bag_uuid[TB371FC_AKS_UUID_BYTES];
    uint32_t opens;
    uint32_t calls;
    uint32_t sel_count[TB371FC_AKS_TRACKED_SELECTORS];
    int32_t sel_last_rc[TB371FC_AKS_TRACKED_SELECTORS];
};

struct tb371fc_aks_call {
    const uint64_t *scalar_in;
    uint32_t scalar_in_count;
    uint64_t *scalar_out;
    uint32_t scalar_out_count;
    const void *struct_in;
    size_t struct_in_size;
    void *struct_out;
    size_t struct_out_size;
};

// Volatile wipe so stack key buffers are cleared before returning.
static inline void tb371fc_sep_zero_bytes(void *buf, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)buf;
    for (size_t i = 0; i < len; ++i) p[i] = 0u;
}

static inline uint32_t tb371fc_sep_compute_state_flags(const struct tb371fc_sep_ctx *ctx) {
    if (!ctx) return 0u;
    uint32_t flags = 0u;
    if (!ctx->passcode_set) {
        flags |= TB371FC_AKS_FLAG_NO_PASSCODE;
    } else if (ctx->lock_state == TB371FC_AKS_LOCK_LOCKED || ctx->lock_state == TB371FC_AKS_LOCK_LOCKING) {
        flags |= TB371FC_AKS_FLAG_LOCKED;
    }
    if (ctx->unlocked_since_boot) flags |= TB371FC_AKS_FLAG_UNLOCKED_SINCE_BOOT;
    return flags;
}

// Initialize a tb371fc SEP/KeyStore shim context. Pass lock_state_override=3 (MobileKeyBag no-passcode) or 0 (sheng-aks-sls=0).
static inline void tb371fc_sep_init(struct tb371fc_sep_ctx *ctx, uint8_t lock_state_override) {
    static const uint8_t kTb371fcBagUuid[TB371FC_AKS_UUID_BYTES] = {
        't', 'b', '3', '7', '1', 'f', 'c', '-', 's', 'm', '8', '2', '5', '0', '-', 0x01u
    };
    if (!ctx) return;
    memset(ctx, 0, sizeof *ctx);
    ctx->lock_state = (lock_state_override <= 7u) ? lock_state_override : (uint8_t)TB371FC_AKS_LOCK_DISABLED_NO_PASSCODE;
    ctx->passcode_set = 0u;
    ctx->unlocked_since_boot = 1u;
    ctx->max_unlock_attempts = TB371FC_AKS_DEFAULT_MUA;
    memcpy(ctx->bag_uuid, kTb371fcBagUuid, sizeof kTb371fcBagUuid);
}

// Enable or disable simulated passcode mode for testing locked/unlocked state transitions and class AKPU.
static inline void tb371fc_sep_set_passcode_mode(struct tb371fc_sep_ctx *ctx, int enabled) {
    if (!ctx) return;
    ctx->passcode_set = enabled ? 1u : 0u;
    ctx->lock_state = enabled ? (uint8_t)TB371FC_AKS_LOCK_UNLOCKED : (uint8_t)TB371FC_AKS_LOCK_DISABLED_NO_PASSCODE;
    ctx->unlocked_since_boot = 1u;
}

// ============================================================================================================================
// 3. Minimal ASN.1 DER Codec for AppleKeyStore State & Configuration Replies
// ============================================================================================================================
// Encodes SET (0x31) of SEQUENCE (0x30) { UTF8String (0x0c) key, INTEGER (0x02) value } for non-negative values < 128.
static inline size_t tb371fc_sep_der_put_u7(uint8_t *buf, size_t cap, size_t pos, const char *key, uint8_t value) {
    if (!buf || !key || value >= 128u) return 0u;
    size_t klen = strlen(key);
    if (klen == 0u || klen > 32u) return 0u;
    size_t need = 2u + 2u + klen + 3u;
    if (pos + need > cap) return 0u;
    buf[pos++] = 0x30u; // SEQUENCE
    buf[pos++] = (uint8_t)(klen + 5u);
    buf[pos++] = 0x0cu; // UTF8String
    buf[pos++] = (uint8_t)klen;
    memcpy(buf + pos, key, klen);
    pos += klen;
    buf[pos++] = 0x02u; // INTEGER
    buf[pos++] = 0x01u;
    buf[pos++] = value;
    return pos;
}

static inline size_t tb371fc_sep_der_encode_device_state(const struct tb371fc_sep_ctx *ctx, uint8_t *buf, size_t cap) {
    if (!ctx || !buf || cap < 96u) return 0u;
    uint8_t ss = (uint8_t)(tb371fc_sep_compute_state_flags(ctx) & 0x7fu);
    uint8_t sls = (uint8_t)(ctx->lock_state & 0x7fu);
    uint8_t sas = (ctx->assert_count > 0u) ? 1u : 0u;
    uint8_t sfa = (ctx->failed_attempts < 128u) ? ctx->failed_attempts : 127u;
    uint8_t sgs = (uint8_t)(ctx->generation & 0x7fu);
    size_t pos = 2u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sb", ctx->backoff_delay & 0x7fu);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sr", 0u);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "ss", ss);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sas", sas);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sfa", sfa);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sgs", sgs);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sls", sls);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "sgpe", ctx->grace_period ? 1u : 0u);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "srcd", 0u);
    if (!pos || pos - 2u >= 128u) return 0u;
    buf[0] = 0x31u; // SET
    buf[1] = (uint8_t)(pos - 2u);
    return pos;
}

static inline size_t tb371fc_sep_der_encode_config(const struct tb371fc_sep_ctx *ctx, uint8_t *buf, size_t cap) {
    if (!ctx || !buf || cap < 40u) return 0u;
    size_t pos = 2u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "bd", ctx->backoff_delay & 0x7fu);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "gp", ctx->grace_period & 0x7fu);
    if (!pos) return 0u;
    pos = tb371fc_sep_der_put_u7(buf, cap, pos, "mua", ctx->max_unlock_attempts & 0x7fu);
    if (!pos || pos - 2u >= 128u) return 0u;
    buf[0] = 0x31u; // SET
    buf[1] = (uint8_t)(pos - 2u);
    return pos;
}

// Parse a DER SET produced by tb371fc_sep_der_encode_* and fetch the integer value for `key`.
// Returns 0 on match, -1 if not found or malformed DER.
static inline int tb371fc_sep_der_find_uint8(const uint8_t *buf, size_t len, const char *key, uint8_t *val_out) {
    if (!buf || !key || !val_out || len < 2u || buf[0] != 0x31u) return -1;
    size_t set_len = buf[1];
    if (2u + set_len != len) return -1;
    size_t klen = strlen(key);
    size_t pos = 2u;
    while (pos < len) {
        if (pos + 2u > len || buf[pos] != 0x30u) return -1;
        size_t seq_len = buf[pos + 1u];
        size_t seq_end = pos + 2u + seq_len;
        if (seq_end > len || seq_len < 5u) return -1;
        size_t p = pos + 2u;
        if (buf[p] != 0x0cu) return -1;
        size_t slen = buf[p + 1u];
        if (p + 2u + slen + 3u != seq_end) return -1;
        size_t ip = p + 2u + slen;
        if (buf[ip] != 0x02u || buf[ip + 1u] != 0x01u) return -1;
        if (slen == klen && memcmp(buf + p + 2u, key, klen) == 0) {
            *val_out = buf[ip + 2u];
            return 0;
        }
        pos = seq_end;
    }
    return -1;
}

// ============================================================================================================================
// 4. Protection-Class Access Gate & RFC 3394-Sized (+8 B) Software Key Wrap/Unwrap
// ============================================================================================================================
static inline int tb371fc_sep_class_valid(uint8_t key_class) {
    return key_class >= TB371FC_AKS_CLASS_AK && key_class <= TB371FC_AKS_CLASS_AKPU;
}

// Evaluate whether a key of `key_class` may be wrapped/unwrapped in the current lock & passcode state.
static inline int tb371fc_sep_class_allowed(const struct tb371fc_sep_ctx *ctx, uint8_t key_class, int is_unwrap) {
    if (!ctx || !tb371fc_sep_class_valid(key_class)) return TB371FC_AKS_ERR_BAD_ARG;
    if (key_class == TB371FC_AKS_CLASS_AKPU && !ctx->passcode_set) {
        return TB371FC_AKS_ERR_NOT_PERMITTED; // passcode-only class refused without passcode
    }
    int locked = (ctx->passcode_set &&
                  (ctx->lock_state == TB371FC_AKS_LOCK_LOCKED || ctx->lock_state == TB371FC_AKS_LOCK_LOCKING));
    if (locked) {
        // Class A (AK/AKU/AKPU) requires device unlocked for both wrap and unwrap.
        if (key_class == TB371FC_AKS_CLASS_AK || key_class == TB371FC_AKS_CLASS_AKU || key_class == TB371FC_AKS_CLASS_AKPU) {
            return TB371FC_AKS_ERR_LOCKED;
        }
        // Class C (CK/CKU) requires unlocked-since-boot.
        if ((key_class == TB371FC_AKS_CLASS_CK || key_class == TB371FC_AKS_CLASS_CKU) && !ctx->unlocked_since_boot) {
            return TB371FC_AKS_ERR_LOCKED;
        }
        (void)is_unwrap;
    }
    return TB371FC_AKS_OK;
}

// Reversible software mask mixing class + byte position (non-cryptographic; see security notice at top of file).
static inline void tb371fc_sep_wrap_mix(uint8_t *bytes, size_t len, uint8_t key_class) {
    for (size_t i = 0; i < len; ++i) {
        bytes[i] ^= (uint8_t)(0x5au + (uint8_t)(37u * i) + (uint8_t)(key_class * 13u));
    }
}

static inline int tb371fc_sep_copy_out(struct tb371fc_aks_call *call, const uint8_t *src, size_t len) {
    if (!call || !call->struct_out || call->struct_out_size < len) return TB371FC_AKS_ERR_NO_SPACE;
    memcpy(call->struct_out, src, len);
    call->struct_out_size = len;
    return TB371FC_AKS_OK;
}

// ============================================================================================================================
// 5. AppleKeyStore External-Method Dispatcher & High-Level Convenience Helpers
// ============================================================================================================================
static inline int tb371fc_sep_dispatch_inner(struct tb371fc_sep_ctx *ctx, uint32_t selector, struct tb371fc_aks_call *call) {
    static const uint8_t kWrapMagic[4] = { 'P', 'K', 'S', 'W' };
    uint8_t der[TB371FC_AKS_DER_MAX_BYTES];

    if (!ctx || !call) return TB371FC_AKS_ERR_BAD_ARG;

    switch (selector) {
    case TB371FC_AKS_SEL_OPEN_CHECK:
        ctx->opens++;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_LOCK_DEVICE:
    case TB371FC_AKS_SEL_LOCK_DEVICE_NOW:
        if (ctx->passcode_set) ctx->lock_state = (uint8_t)TB371FC_AKS_LOCK_LOCKED;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_UNLOCK_DEVICE:
    case TB371FC_AKS_SEL_UNLOCK_BAG:
        if (ctx->passcode_set) ctx->lock_state = (uint8_t)TB371FC_AKS_LOCK_UNLOCKED;
        ctx->unlocked_since_boot = 1u;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_ASSERT_HOLD:
        ctx->assert_count++;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_ASSERT_DROP:
    case TB371FC_AKS_SEL_ASSERT_CONSUME:
        if (ctx->assert_count > 0u) ctx->assert_count--;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_ASSERT_PROMOTE:
    case TB371FC_AKS_SEL_PREWARM:
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_GET_LOCK_STATE:
        if (!call->scalar_out || call->scalar_out_count < 1u) return TB371FC_AKS_ERR_BAD_ARG;
        call->scalar_out[0] = (uint64_t)tb371fc_sep_compute_state_flags(ctx);
        call->scalar_out_count = 1u;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_GET_SYSTEM:
        if (call->scalar_out && call->scalar_out_count >= 1u) {
            call->scalar_out[0] = 0ULL;
            call->scalar_out_count = 1u;
        }
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_GENERATION:
        if (call->scalar_out && call->scalar_out_count >= 1u) {
            call->scalar_out[0] = (uint64_t)ctx->generation;
            call->scalar_out_count = 1u;
        }
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_GET_DEVICE_STATE:
    case TB371FC_AKS_SEL_GET_EXTENDED_STATE: {
        size_t n = tb371fc_sep_der_encode_device_state(ctx, der, sizeof der);
        if (!n) return TB371FC_AKS_ERR_NO_SPACE;
        return tb371fc_sep_copy_out(call, der, n);
    }

    case TB371FC_AKS_SEL_GET_CONFIGURATION: {
        size_t n = tb371fc_sep_der_encode_config(ctx, der, sizeof der);
        if (!n) return TB371FC_AKS_ERR_NO_SPACE;
        return tb371fc_sep_copy_out(call, der, n);
    }

    case TB371FC_AKS_SEL_GET_BAG_UUID:
        return tb371fc_sep_copy_out(call, ctx->bag_uuid, TB371FC_AKS_UUID_BYTES);

    case TB371FC_AKS_SEL_NOTIFY_STATE_SET:
        ctx->notify_state_set = 1u;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_NOTIFY_STATE_IS_SET:
        if (!call->scalar_out || call->scalar_out_count < 1u) return TB371FC_AKS_ERR_BAD_ARG;
        call->scalar_out[0] = ctx->notify_state_set ? 1ULL : 0ULL;
        call->scalar_out_count = 1u;
        return TB371FC_AKS_OK;

    case TB371FC_AKS_SEL_WRAP_KEY: {
        uint8_t wrapped[TB371FC_AKS_WRAP_MAX_BYTES];
        size_t klen = call->struct_in_size;
        if (!call->struct_in || klen == 0u || klen > TB371FC_AKS_MAX_KEY_BYTES ||
            !call->scalar_in || call->scalar_in_count < 2u) {
            return TB371FC_AKS_ERR_BAD_ARG;
        }
        uint8_t kclass = (uint8_t)(call->scalar_in[1] & 0xffu);
        int gate = tb371fc_sep_class_allowed(ctx, kclass, 0);
        if (gate != TB371FC_AKS_OK) return gate;

        memcpy(wrapped, kWrapMagic, sizeof kWrapMagic);
        wrapped[4] = kclass;
        wrapped[5] = (uint8_t)klen;
        wrapped[6] = 0u;
        wrapped[7] = 0u;
        memcpy(wrapped + TB371FC_AKS_WRAP_OVERHEAD, call->struct_in, klen);
        tb371fc_sep_wrap_mix(wrapped + TB371FC_AKS_WRAP_OVERHEAD, klen, kclass);

        if (call->scalar_out && call->scalar_out_count >= 1u) {
            call->scalar_out[0] = (uint64_t)kclass;
            call->scalar_out_count = 1u;
        }
        int rc = tb371fc_sep_copy_out(call, wrapped, TB371FC_AKS_WRAP_OVERHEAD + klen);
        tb371fc_sep_zero_bytes(wrapped, sizeof wrapped);
        return rc;
    }

    case TB371FC_AKS_SEL_UNWRAP_KEY: {
        uint8_t key[TB371FC_AKS_MAX_KEY_BYTES];
        const uint8_t *wrapped = (const uint8_t *)call->struct_in;
        size_t wlen = call->struct_in_size;
        if (!wrapped || wlen <= TB371FC_AKS_WRAP_OVERHEAD || wlen > TB371FC_AKS_WRAP_MAX_BYTES ||
            memcmp(wrapped, kWrapMagic, sizeof kWrapMagic) != 0) {
            return TB371FC_AKS_ERR_BAD_ARG;
        }
        uint8_t stored_class = wrapped[4];
        size_t klen = wlen - TB371FC_AKS_WRAP_OVERHEAD;
        if (wrapped[5] != (uint8_t)klen || !tb371fc_sep_class_valid(stored_class)) {
            return TB371FC_AKS_ERR_BAD_ARG;
        }
        if (call->scalar_in && call->scalar_in_count >= 2u &&
            stored_class != (uint8_t)(call->scalar_in[1] & 0xffu)) {
            return TB371FC_AKS_ERR_NOT_PERMITTED;
        }
        int gate = tb371fc_sep_class_allowed(ctx, stored_class, 1);
        if (gate != TB371FC_AKS_OK) return gate;

        memcpy(key, wrapped + TB371FC_AKS_WRAP_OVERHEAD, klen);
        tb371fc_sep_wrap_mix(key, klen, stored_class);
        int rc = tb371fc_sep_copy_out(call, key, klen);
        tb371fc_sep_zero_bytes(key, sizeof key);
        return rc;
    }

    default:
        return TB371FC_AKS_ERR_UNSUPPORTED;
    }
}

static inline int tb371fc_sep_dispatch(struct tb371fc_sep_ctx *ctx, uint32_t selector, struct tb371fc_aks_call *call) {
    if (!ctx) return TB371FC_AKS_ERR_BAD_ARG;
    int rc = tb371fc_sep_dispatch_inner(ctx, selector, call);
    ctx->calls++;
    if (selector < TB371FC_AKS_TRACKED_SELECTORS) {
        ctx->sel_count[selector]++;
        ctx->sel_last_rc[selector] = rc;
    }
    return rc;
}

// High-level convenience wrappers for MobileKeyBag / libaks callers.
static inline int tb371fc_mkb_get_lock_state(struct tb371fc_sep_ctx *ctx, uint32_t *flags_out) {
    if (!flags_out) return TB371FC_AKS_ERR_BAD_ARG;
    uint64_t out = 0ULL;
    struct tb371fc_aks_call call;
    memset(&call, 0, sizeof call);
    call.scalar_out = &out;
    call.scalar_out_count = 1u;
    int rc = tb371fc_sep_dispatch(ctx, TB371FC_AKS_SEL_GET_LOCK_STATE, &call);
    if (rc == TB371FC_AKS_OK) *flags_out = (uint32_t)out;
    return rc;
}

static inline int tb371fc_aks_wrap_key(struct tb371fc_sep_ctx *ctx, uint32_t bag_handle, uint8_t key_class,
                                    const uint8_t *key, size_t key_len, uint8_t *wrapped_out, size_t *wrapped_len_io) {
    if (!wrapped_out || !wrapped_len_io) return TB371FC_AKS_ERR_BAD_ARG;
    uint64_t in_s[2] = { bag_handle, key_class };
    uint64_t out_s = 0ULL;
    struct tb371fc_aks_call call;
    memset(&call, 0, sizeof call);
    call.scalar_in = in_s;
    call.scalar_in_count = 2u;
    call.scalar_out = &out_s;
    call.scalar_out_count = 1u;
    call.struct_in = key;
    call.struct_in_size = key_len;
    call.struct_out = wrapped_out;
    call.struct_out_size = *wrapped_len_io;
    int rc = tb371fc_sep_dispatch(ctx, TB371FC_AKS_SEL_WRAP_KEY, &call);
    if (rc == TB371FC_AKS_OK) *wrapped_len_io = call.struct_out_size;
    return rc;
}

static inline int tb371fc_aks_unwrap_key(struct tb371fc_sep_ctx *ctx, uint32_t bag_handle, uint8_t key_class,
                                      const uint8_t *wrapped, size_t wrapped_len, uint8_t *key_out, size_t *key_len_io) {
    if (!key_out || !key_len_io) return TB371FC_AKS_ERR_BAD_ARG;
    uint64_t in_s[2] = { bag_handle, key_class };
    struct tb371fc_aks_call call;
    memset(&call, 0, sizeof call);
    call.scalar_in = in_s;
    call.scalar_in_count = 2u;
    call.struct_in = wrapped;
    call.struct_in_size = wrapped_len;
    call.struct_out = key_out;
    call.struct_out_size = *key_len_io;
    int rc = tb371fc_sep_dispatch(ctx, TB371FC_AKS_SEL_UNWRAP_KEY, &call);
    if (rc == TB371FC_AKS_OK) *key_len_io = call.struct_out_size;
    return rc;
}

// Exported ABI entrypoints provided by userland-shims/sep/tb371fc_sep_shim.c for shared-library / dylib builds.
void tb371fc_sep_global_init(uint8_t lock_state_override);
struct tb371fc_sep_ctx *tb371fc_sep_global_ctx(void);
int tb371fc_sep_global_dispatch(uint32_t selector, struct tb371fc_aks_call *call);
size_t tb371fc_sep_format_telemetry(const struct tb371fc_sep_ctx *ctx, char *out, size_t cap);

#ifdef __cplusplus
}
#endif
#endif // TB371FC_SEP_SHIM_H
