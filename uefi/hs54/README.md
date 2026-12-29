# HS54 — HS53 + volatile RT-core unlock (OPT_SM_TTU_EN shadow)

HS54 is the current main UEFI payload. It is **HS53** (`../hs53/`) plus a small block that enables the Turing RT cores (Tree Traversal Unit, TTU) before Windows boots:

- while the 7 gates are still open and `EN_SW_OVERRIDE` (`0x21040`) = 1, it writes **`0x21168 = 1`** (`OPT_SM_TTU_EN` fuse shadow; CMP 50HX reads 0 in stock, GeForce TU102 reads 1) and logs readback:
  `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`
- volatile: re-applied on every boot, no fuse/OTP burn, no SPI flash; `EN_SW_OVERRIDE` is left at 1 as in HS51/HS52/HS53.
- Everything else is HS53: 7-gate PDISP/PMGR/DispPLL/UPHY display bring-up, `0x8A15C = 0xF` exposing fn1 HDA `10de:10f7` + fn2 USB `10de:1ad6` + fn3 UCSI `10de:1ad7`, and dynamic free-hole BAR relay (UEFI memory map + PCI scan buses 0..31, root port by secondary bus, 32 MiB window below 4 GiB).

### Verified result (ASRock H110 Pro BTC+ P1.10 test unit, 2026-12-29)

- EFI: `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`
- Windows live readback: `0x21168 = 0x00000001`, `0x21040 = 0x00000001`
- DXDIAG: `Feature Levels: 12_2,12_1,12_0,...` (DirectX 12 Ultimate / DXR)
- Vulkan: `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_NV_ray_tracing`, etc.
- Vulkan ray-query stress (`tools/rt_stress`): 4,194,304,000 rays in 0.556 s (~7.54 G ray/s), 167,772,160,000 rays in 22.57 s (~7.43 G ray/s), all hits correct, GPU 100 %, 49→63 °C, ~136 W, no device lost.
- Display (J6 HDMI 2560×1440 @ 144 Hz) and HDMI audio (KG277R — NVIDIA High Definition Audio) unchanged.

Details: `../../logs/RT_UNLOCK_STRESS_20261229.md`, `../../logs/hs54_rt_probe_log_20261229.txt`.

### Files

- `unlock50x_v1.c` - HS53 source + HS54 RT block (`[HS54] RT_TTU_EN` log line).
- `build.sh` - gnu-efi build; output `50HXUNLK_HS54.EFI`.
- `install-linux.sh` - one-click Linux ESP installer (auto-detects `50HXUNLK_HS54.EFI`, copies it to `\EFI\50HX\50HXUNLK.EFI`, creates the `50HX Unlock` boot entry first in BootOrder, supports `--efi FILE` and `--remove`).
- `sign-efi.sh` - sign a local build for UEFI Secure Boot (defaults to `50HXUNLK_HS54.EFI`).
- `blobs/` - same payload blobs as HS51-HS53.
- `50HXUNLK_HS54.EFI` - prebuilt (SHA256 `2572D90A7340DA973F8147B3DE7C47E9E41A14093231D59057AF952802F05EC9`).

### Deploy

Backup `\EFI\50HX\50HXUNLK.EFI`, copy `50HXUNLK_HS54.EFI` to `\EFI\50HX\50HXUNLK.EFI`; the existing `50HX Unlock` UEFI boot entry runs it automatically.

On Linux in one step (root):

```bash
sudo bash install-linux.sh
```

It finds `50HXUNLK_HS54.EFI` beside the script, mounts the ESP if needed, deploys it as `\EFI\50HX\50HXUNLK.EFI`, (re)creates the `50HX Unlock` boot entry at the front of BootOrder and sets BootNext for the first test boot. With Secure Boot enabled, sign a copy first (`bash sign-efi.sh`, then `sudo bash install-linux.sh --efi 50HXUNLK_HS54.signed.EFI`) and enroll the key in UEFI db. Rollback: `sudo bash install-linux.sh --remove`.

Previous revisions: `hs53/` (dynamic audio relay), `hs52/` (hardcoded relay), `hs51/` (display only).
