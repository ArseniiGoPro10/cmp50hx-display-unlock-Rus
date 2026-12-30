# HS56 — slim HS55 + media codecs (+ optional experimental TPC01 58 SM build)

HS56 is the **slim** generation of the CMP 50HX UEFI unlock. Two ready binaries are shipped:

| File | TPCs | SM | RT cores | Codecs | Status |
|---|---|---:|---|---|---|
| `50HXUNLK_HS56.EFI` | stock (28 TPC) | **56** | ✅ | NVDEC/NVENC/NVJPG ✅ | **Stable — recommended** |
| `50HXUNLK_HS56_58SM.EFI` | + TPC01 (GPC2 TPC5) | **58** | ✅ | NVDEC/NVENC/NVJPG ✅ | **Experimental** |

Both include everything from HS54/HS55: 7-gate PDISP/PMGR/DispPLL/UPHY display bring-up, `0x8A15C = 0xF` exposing HDA/USB/UCSI, dynamic free-hole BAR relay (HDMI audio), volatile RT-core unlock (`0x21168 = 1`), plus the new volatile media-codec unlock. Everything is volatile — **no fuse/OTP/SPI writes**.

**Display outputs:** HS56 supports both **J6 HDMI** (2560×1440@144) and **J3 DisplayPort 1.4** (verified 2560×1440@200 native and 245 Hz OC on KG277R). The UEFI payload does not touch the UPHY switch (`0x611754`); after GSP reset the default is DP (`0xA0000000`), J3 route `0x612508` (SOR0). The active output is selected in Windows via `C:\TEST\display_profile.txt` (`DP` / `HDMI` / `DP_ONCE`) — see `../../hardware/J3_BOM.md` and `../../windows/README.md`.

### What is new vs HS54/HS55

1. **Slim payload:** 1,742,266 B → **~625 KB** (about 2.8× smaller). Unused blobs, VBIOS dump path and `probe_preload` were removed; logging is buffered in RAM (64 KB) and ConOut is disabled; linked with `--gc-sections`.
   - Slimming removed most per-line delays, which exposed a GSP race: SEC2 booter read `GSP CPUCTL = 0x00000000` instead of the halted `0x10` and stalled. Fix: a poll of `0x00110100 & 0x10` for up to 2 s **before** the booter (observed `[SLIM] GSP cpuctl wait i=99 val=00000010`, ~2 s), with the original booter waits restored. See `logs/hs55slim_log.txt` and `logs/hs56_slim_58sm_log.txt`.
2. **Media codecs unlocked (volatile shadow writes, `EN_SW_OVERRIDE = 1`):**
   - **NVDEC:** `0x21378`, `0x21458`, `0x215E0`, `0x21824`; status `0x21C24`: `7 → 6`
   - **NVENC:** `0x21414`, `0x2145C`, `0x215DC`, `0x21968`; status `0x21D68`: `3 → 2`
   - **NVJPG:** `0x21370`, `0x21488`, `0x215BC`, `0x2180C`; status `0x21C0C`: `1` (enabled)
   - Verified with `ffmpeg`: `h264_nvenc`, `hevc_nvenc`, `h264_cuvid`, `hevc_cuvid` all return 0; `nvidia-smi` shows encoder/decoder utilization. Re-applied on every boot, no OTP/SPI.
3. **Optional TPC01 (+2 SM, experimental build only):** volatile enable of GPC2 TPC5 via `0x21768`, `0x215F4`, `0x21840` bit 5 → 0 (status `0x21C40` → 0). Tested clean in CUDA, Vulkan, DXR and the 2K visual ray test (0 misses), ~+3.7 % speed.

### ⚠️ Experimental 58 SM warning

`50HXUNLK_HS56_58SM.EFI` is an **experimental** build. TPC unlock depends on silicon that NVIDIA fused off; behaviour on other CMP 50HX boards is not guaranteed. A failed unlock can **hang the GPU, leave no display image, or cause TDR/reset loops until you restore the stable EFI**. Back up `\EFI\50HX\50HXUNLK.EFI` and know how to restore it (iGPU / second GPU / Linux live USB) before using it. Both EFIs are volatile and reversible by booting `50HXUNLK_HS56.EFI`.

### Verified result (ASRock H110 Pro BTC+ P1.10 test unit, 2026-12-29)

- Slim 58 SM build: `[SLIM] GSP cpuctl wait i=99 val=00000010`, booter OK, `[HS54] RT_TTU_EN=1`, `[TPC01] EN=1`, `[HS56] CODEC POST` NVDEC `7→6`, NVENC `3→2`, NVJPG `1`, `[HS53] PASS=1`.
- Windows: 58 SM (`cuda_check`), display 2560×1440@143 OK, ffmpeg NVENC/NVDEC rc=0, `nvidia-smi` encoder 5 % / decoder 4 %.
- Stable 56 SM slim build: built from the same source without the TPC01 block (SHA256 `0D4AEC0663CDA1B089B9688D8C437220A17F862E1BC872DCD322728D29EDAA9A`).

### Hashes

- `50HXUNLK_HS56.EFI` — 624,673 B, SHA256 `0D4AEC0663CDA1B089B9688D8C437220A17F862E1BC872DCD322728D29EDAA9A` (stable, 56 SM)
- `50HXUNLK_HS56_58SM.EFI` — 625,147 B, SHA256 `6342F284192435029998A74448D7B1531869EEF3B0E6E07A53616F89E4F147E0` (experimental, 58 SM)

### Files

- `unlock50x_v1.c` — slim HS56 source **with** TPC01 (experimental 58 SM build, writes `hs56_log.txt`).
- `unlock50x_v1_stable.c` — slim HS56 source **without** TPC01 (stable 56 SM build).
- `build.sh` — gnu-efi build: `bash build.sh` → `50HXUNLK_HS56_58SM.EFI`; `bash build.sh stable` → `50HXUNLK_HS56.EFI`.
- `install-linux.sh` — one-click Linux ESP installer (auto-detects `50HXUNLK_HS56.EFI`; use `--efi 50HXUNLK_HS56_58SM.EFI` for the experimental build, `--remove` to roll back).
- `sign-efi.sh` — sign a local build for UEFI Secure Boot.
- `blobs/` — production payload blobs only (`v67_payload.bin`, `booter_ucode_prod.bin`, `gsp_rm_boot_dbg.bin`, `fwsec_50hx_prod.bin`, `bl_gsp_tu102.bin`, `fwsec_50hx_desc.json`).

### Deploy

Backup `\EFI\50HX\50HXUNLK.EFI`, copy the chosen EFI there as `50HXUNLK.EFI`; the existing `50HX Unlock` UEFI boot entry runs it automatically. On Linux: `sudo bash install-linux.sh` (stable) or `sudo bash install-linux.sh --efi 50HXUNLK_HS56_58SM.EFI` (experimental).

Logs: `logs/hs56_slim_58sm_log.txt`, `logs/HS56_SLIM_CODECS_20261229.md`. Previous revisions: `hs54/` (RT cores), `hs53/` (dynamic audio relay), `hs52/`, `hs51/`.
