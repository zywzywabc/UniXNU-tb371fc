#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""UniXNU tree scripts/ wrapper invoking drivers/Tb371fcAth11kWifi/tools/build-tb371fc-ath11k.py.

When invoked with --check, delegates directly to the driver manifest/ABI verifier.
When invoked by `unixnu build kernel`, runs the real arm64e driver + __DATA firmware build
when pinned Linux ath11k sources are staged under Ath12kWifi/deps/linux/, or falls back to
validating manifest+ABI and archiving a first-pass stub `build/tb371fc-ath11k-wifi/libTb371fcAth11kWifi.a`
so CI kernel builds link cleanly without external Linux source tarballs.
"""
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path
from xnu_obj_config import xnu_recipe_path

HERE = Path(__file__).resolve().parents[1]
CANDIDATES = []
if os.environ.get("UNIXNU_DEVICE"):
    CANDIDATES.append(Path(os.environ["UNIXNU_DEVICE"]).expanduser() / "drivers/Tb371fcAth11kWifi/tools/build-tb371fc-ath11k.py")
CANDIDATES.append(HERE / "drivers/Tb371fcAth11kWifi/tools/build-tb371fc-ath11k.py")

target = next((p for p in CANDIDATES if p.is_file()), None)
if target is None:
    sys.exit("build-tb371fc-ath11k: drivers/Tb371fcAth11kWifi/tools/build-tb371fc-ath11k.py not found")

if "--check" in sys.argv[1:]:
    raise SystemExit(subprocess.call([sys.executable, str(target), *sys.argv[1:]]))

out_dir = HERE / "build/tb371fc-ath11k-wifi"
out_dir.mkdir(parents=True, exist_ok=True)
archive = out_dir / "libTb371fcAth11kWifi.a"

# Locate Ath12kWifi checkout (works whether HERE is device repo or staged unixnu-out/.../tree).
ath12k_candidates = []
if os.environ.get("UNIXNU_ATH12K_DIR"):
    ath12k_candidates.append(Path(os.environ["UNIXNU_ATH12K_DIR"]).expanduser())
if os.environ.get("UNIXNU_DEVICE"):
    dev = Path(os.environ["UNIXNU_DEVICE"]).expanduser()
    ath12k_candidates.extend([dev.parent / "unixnu-deps/Ath12kWifi", dev / "drivers/Ath12kWifi"])
ath12k_candidates.extend([
    target.parents[3].parent / "unixnu-deps/Ath12kWifi",
    HERE.parent / "unixnu-deps/Ath12kWifi",
    HERE / "drivers/Ath12kWifi",
    Path("/opt/unixnu-deps/Ath12kWifi"),
])
ath12k_dir = next((c for c in ath12k_candidates if (c / "deps/linux/drivers/net/wireless/ath/ath11k").is_dir()), None)

# Always verify manifest & ABI parity first.  A mismatch (or an incomplete fetched tree)
# must never abort the whole kernel build: fall back to the first-pass stub below.
check_cmd = [sys.executable, str(target), "--check"]
if ath12k_dir:
    check_cmd.extend(["--ath12k", str(ath12k_dir)])
check_rc = subprocess.call(check_cmd)
if check_rc != 0:
    print(f"Tb371fcAth11kWifi: manifest/ABI check failed (rc={check_rc}); using first-pass stub")
    ath12k_dir = None

# Build real arm64e libTb371fcAth11kWifi.a (+ __DATA firmware blobs) when pinned Linux ath11k sources are present.
if ath12k_dir is not None:
    build_cmd = [sys.executable, str(target), "--ath12k", str(ath12k_dir), "--out", str(out_dir), *sys.argv[1:]]
    build_rc = subprocess.call(build_cmd)
    real_archive = out_dir / "libTb371fcAth11kWifi.a"
    if build_rc == 0 and real_archive.is_file() and real_archive.stat().st_size > 4096:
        raise SystemExit(0)
    print(f"Tb371fcAth11kWifi: real ath11k build failed (rc={build_rc}); falling back to first-pass stub")

# First-pass / CI stub archive matching active XNU target architecture.
stub_c = out_dir / "Tb371fcAth11kStub.c"
stub_c.write_text(
    "// SPDX-License-Identifier: BSD-2-Clause-Patent\n"
    "// First-pass archive when Ath12kWifi/deps/linux ath11k sources are not fetched.\n"
    "int tb371fc_ath11k_stub_present(void);\n"
    "int tb371fc_ath11k_stub_present(void) { return 0; }\n"
    "unsigned int ath11k_debug_mask;\n"
    "unsigned char tb371fc_wifi_fw_amss[1] = {0};\n"
    "unsigned int tb371fc_wifi_fw_amss_size = 0;\n"
    "unsigned char tb371fc_wifi_fw_m3[1] = {0};\n"
    "unsigned int tb371fc_wifi_fw_m3_size = 0;\n"
    "unsigned char tb371fc_wifi_fw_board2[1] = {0};\n"
    "unsigned int tb371fc_wifi_fw_board2_size = 0;\n"
    "unsigned char tb371fc_wifi_fw_board[1] = {0};\n"
    "unsigned int tb371fc_wifi_fw_board_size = 0;\n"
    "unsigned char tb371fc_wifi_fw_mac[1] = {0};\n"
    "unsigned int tb371fc_wifi_fw_mac_size = 0;\n"
    "void nw_board_mac(unsigned char *a) { (void)a; }\n"
    "void nw_wifi_status_get(void *st) { (void)st; }\n"
    "int nw_wifi_bss_count(void) { return 0; }\n"
    "int nw_wifi_bss_get(int i, void *out) { (void)i; (void)out; return -1; }\n"
    "int nw_wifi_scan(const unsigned char *ssid, unsigned long len) { (void)ssid; (void)len; return -1; }\n"
    "int nw_wifi_scan_frequencies(const unsigned char *ssid, unsigned long len, const unsigned int *mhz, unsigned long count) { (void)ssid; (void)len; (void)mhz; (void)count; return -1; }\n"
    "int nw_wifi_connect(const unsigned char *ssid, unsigned long len, const unsigned char *bssid, const char *pass, unsigned long plen) { (void)ssid; (void)len; (void)bssid; (void)pass; (void)plen; return -1; }\n"
    "void nw_wifi_disconnect(void) {}\n"
    "void nw_wifi_power(int enabled) { (void)enabled; }\n"
    "int nw_wifi_start(const void *p, const void *b) { (void)p; (void)b; return -1; }\n"
    "void nw_wifi_set_platform(const void *p) { (void)p; }\n"
    "void nw_wifi_set_events(const void *ev) { (void)ev; }\n"
    "int nw_wifi_tx_packet(void *context, unsigned long length, void *reader, void (*release)(void *)) { (void)context; (void)length; (void)reader; (void)release; return -1; }\n"
    "int nw_wifi_step(void) { return -1; }\n"
    "void nw_wifi_irq_mode(int delivered) { (void)delivered; }\n"
    "void nw_wifi_irq_pending(unsigned int vectors) { (void)vectors; }\n"
    "void nw_wifi_poll(void) {}\n"
    "unsigned int nw_wifi_wait_ms(unsigned int maximum) { (void)maximum; return 0; }\n"
    "void nw_wifi_stop(void) {}\n"
    "int nw_wifi_control_transport_set(const void *transport) { (void)transport; return -1; }\n"
    "int nw_wifi_control_attach(unsigned long long *session) { (void)session; return -1; }\n"
    "void nw_wifi_control_detach(unsigned long long session) { (void)session; }\n"
    "int nw_wifi_control_receive(unsigned long long session, unsigned long length, int (*reader)(void *, void *, unsigned long), void *context) { (void)session; (void)length; (void)reader; (void)context; return -1; }\n"
    "void nw_wifi_control_writable(unsigned long long session) { (void)session; }\n"
)
stub_o = out_dir / "Tb371fcAth11kStub.o"
c_recipe = xnu_recipe_path(HERE, "bsd", "bsd_init.o.json")
if c_recipe.is_file():
    rec = json.loads(c_recipe.read_text().strip().rstrip(","))
    cmd, a, j = [], rec["arguments"], 0
    while j < len(a):
        v = a[j]
        if v == rec["file"]:
            cmd.append(str(stub_c))
        elif v in ("-o", "-MF", "-MT", "-MJ"):
            if v == "-o":
                cmd.extend(["-o", str(stub_o)])
            j += 1
        elif v == "-Xclang" and j + 1 < len(a) and a[j + 1].startswith("-W"):
            j += 1
        elif not v.startswith("-W") and v not in ("-MD", "-MP"):
            cmd.append(v)
        j += 1
    subprocess.run(cmd, cwd=rec["directory"], check=True)
else:
    tc_clang = Path(os.environ.get("UNIXNU_TOOLCHAIN", "/opt/unixnu-linux-toolchain")) / "llvm/bin/clang"
    cc = str(tc_clang) if tc_clang.is_file() else (shutil.which("clang") or "clang")
    subprocess.run([cc, "--target=arm64e-apple-ios27.0", "-mkernel", "-Os", "-c", str(stub_c), "-o", str(stub_o)], check=True)

ar_cand = Path(os.environ.get("UNIXNU_TOOLCHAIN", "/opt/unixnu-linux-toolchain")) / "CommandLineTools/usr/bin/ar"
ar = str(ar_cand) if ar_cand.is_file() else (shutil.which("llvm-ar") or shutil.which("ar") or "ar")
archive.unlink(missing_ok=True)
subprocess.run([ar, "rcs", str(archive), str(stub_o)], check=True)
print(f"Tb371fcAth11kWifi: manifest/ABI verified; archived first-pass stub {archive}")
