# HS53 — HS52 + dynamic audio BAR relay (no hardcoded addresses / board IDs)

HS53 is the previous revision (superseded by **HS54** `../hs54/`, which adds the volatile RT-core unlock `0x21168=1`). It keeps everything from **HS52/HS51** (7-gate unlock, PMGR, DispPLL/UPHY display bring-up, `0x8A15C = 0xF` to expose the hidden TU102 PCI functions: fn1 HDA `10de:10f7`, fn2 USB `10de:1ad6`, fn3 UCSI `10de:1ad7`) and replaces the hardcoded audio BAR relay with a **dynamic free-hole search**, so the same EFI works on other motherboards without editing addresses:

1. `0x8A15C = 0xF` is written and fn1 is verified (`10de:10f7`).
2. The payload reads the UEFI memory map (`GetMemoryMap`) and scans PCI buses 0..31 (bridge memory windows + endpoint BARs) to build an occupied-address list below 4 GiB.
3. It finds the GPU's upstream root port by matching the bridge **secondary bus** to the GPU bus number (no hardcoded `00:01.0` / ASRock ID).
4. It searches for a free **32 MiB** window below 4 GiB (16 MiB step, top-down from `0xFA000000`) and relays:
   - root-port non-prefetchable window (config `0x20`) → `[hole, hole+0x01FFFFFF]`
   - GPU fn0 BAR0 (`0x10`) → `hole`
   - HDA fn1 BAR0 (`0x10`) → `hole + 16 MiB`
   - fn1 command (`0x04`) → `0x00000006` (memory space + bus master)
5. Two-pass memory-map handling: pass 1 treats **all** memory-map entries (including `EfiMemoryMappedIO`) as occupied; if no hole is found (firmware marking the whole PCI aperture as MMIO), pass 2 retries ignoring `EfiMemoryMappedIO` / `EfiMemoryMappedIOPortSpace` entries.
6. All steps are logged as `[HS53] ...` lines in `\50hx_log.txt` (`PRE`, `AUDIO_EN`, `PASS=… ROOT_FOUND=…`, `HOLE=…`, `ROOT_MEM`, `RELAY`).

### Verified result (ASRock H110 Pro BTC+ P1.10 test unit, 2026-12-29)

```
[HS53] AUDIO_EN a15c=0000000f fn0_cfg0c=00800000 fn1=10f710de
[HS53] PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0 occ=49
[HS53] HOLE=f3000000
[HS53] ROOT_MEM old=f6f0f600 new=f4f0f300 hole=f3000000
[HS53] RELAY root_mem=f4f0f300 fn0_bar0=f3000000 fn1_bar0=f4000000 fn1_cmd=00100006
```

Windows binds `PCI\VEN_10DE&DEV_10F7` (Microsoft HDAudBus) and codec `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091` — **NVIDIA High Definition Audio** works; display unchanged (2560×1440 @ 144 Hz over J6 HDMI). Evidence: `../../logs/hs53_audio_probe_log_20261229.txt`, `../../logs/AUDIO_UNLOCK_20261229.md`.

### Files

- `unlock50x_v1.c` — HS52 source + HS53 dynamic audio block (`[HS53]` log lines).
- `build.sh` — gnu-efi build; output `50HXUNLK_HS53.EFI`.
- `blobs/` — same payload blobs as HS51/HS52.
- `50HXUNLK_HS53.EFI` — prebuilt (SHA256 `378A36A3C36C2CE2044EB426BC3F19F926DD46E803DCD42C637C8B247B2B9163`).

### Deploy

Backup `\EFI\50HX\50HXUNLK.EFI`, copy `50HXUNLK_HS53.EFI` to `\EFI\50HX\50HXUNLK.EFI`; the existing `50HX Unlock` UEFI boot entry runs it automatically. Previous revisions `hs51/` (display only) and `hs52/` (hardcoded E6000000/E7000000 relay for the ASRock test board) remain in the repository.
