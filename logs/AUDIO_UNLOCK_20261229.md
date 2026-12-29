# HDMI audio unlock on CMP 50HX — 2026-12-29

**Result:** HDMI audio from the CMP 50HX to **KG277R** works. Windows shows:
- `PCI\VEN_10DE&DEV_10F7&SUBSYS_155410DE&REV_A1` — Microsoft HDAudBus — **OK**
- `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091&SUBSYS_10DE1554&REV_1001` — **NVIDIA High Definition Audio** — **OK**
- Audio endpoint **KG277R (NVIDIA High Definition Audio)** — active and default
- Also exposed and working: `PCI\VEN_10DE&DEV_1AD6` (NVIDIA USB 3.10 xHCI) and `PCI\VEN_10DE&DEV_1AD7` (USB Type-C UCSI) — **OK**

## What was wrong at stock

- GPU is a single PCI function (`header type 0x00`) on CMP 50HX: no fn1 HDA, fn2 USB, fn3 UCSI.
- The TU102 XVE/PCFG1 template for fn1 exists in BAR0 at `0x8a000` (`10de:10f7`, class `040300`, header `0x80`, subsystem `10de:1554`).
- The HDA/SOR capability register `0x8A15C` reads `0` on CMP (on GeForce it is non-zero).

## What HS52 does before chainloading Windows (hardcoded relay, test board only)

1. Writes `0x8A15C = 0xF` via BAR0 MMIO. This makes the XVE expose the hidden functions:
   - fn0 header type becomes `0x80` (multifunction),
   - fn1 = HDA `10de:10f7`,
   - fn2 = USB xHCI `10de:1ad6`,
   - fn3 = UCSI `10de:1ad7`.
2. Relays the GPU root port (`00:01.0`, ASRock H110 Pro BTC+ P1.10) non-prefetchable memory window, because its original 16 MiB window `F6000000–F6FFFFFF` is fully occupied by GPU BAR0 and Windows cannot allocate the 16 KiB HDA BAR0 (Code 12 `CM_PROB_NORMAL_CONFLICT`):
   - root port config `0x20`: `F6F0F600` → `E7F0E600` (window `E6000000–E7FFFFFF`),
   - fn0 BAR0 `0x10`: `F6000000` → `E6000000` (16 MiB),
   - fn1 BAR0 `0x10`: `0` → `E7000000` (16 KiB),
   - fn1 command `0x04`: `0x00000006` (memory space + bus master).
   - Guarded by `root_id == 19018086`, `fn0 BAR0 == F6000000`, `fn1 ID == 10f710de`; skipped on other layouts.

## What HS53 does instead (dynamic relay, works on other boards)

HS53 replaces the hardcoded addresses/board IDs with a free-hole search:

1. Writes `0x8A15C = 0xF`, verifies fn1 `10de:10f7`.
2. Reads the UEFI memory map (`GetMemoryMap`) and scans PCI buses 0..31 (bridge memory windows + endpoint BARs) into an occupied-range list below 4 GiB.
3. Finds the GPU's upstream root port by matching a bridge's secondary bus number to the GPU bus (no hardcoded `00:01.0`).
4. Searches for a free 32 MiB window below 4 GiB (top-down from `0xFA000000`, 16 MiB step) and relays:
   - root-port config `0x20` → `[hole, hole+32 MiB)`,
   - fn0 BAR0 `0x10` → `hole` (16 MiB),
   - fn1 BAR0 `0x10` → `hole + 16 MiB` (16 KiB),
   - fn1 command `0x04` → `0x00000006`.
5. Two-pass memory-map occupancy: pass 1 treats all entries (including `EfiMemoryMappedIO`) as occupied; pass 2 (only if no hole) retries ignoring `EfiMemoryMappedIO` / `EfiMemoryMappedIOPortSpace`.

Verified on the ASRock H110 Pro BTC+ test unit (2026-12-29):

```
[HS53] AUDIO_EN a15c=0000000f fn0_cfg0c=00800000 fn1=10f710de
[HS53] PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0 occ=49
[HS53] HOLE=f3000000
[HS53] ROOT_MEM old=f6f0f600 new=f4f0f300 hole=f3000000
[HS53] RELAY root_mem=f4f0f300 fn0_bar0=f3000000 fn1_bar0=f4000000 fn1_cmd=00100006
```

After this, Windows binds `hdaudbus.sys` to fn1 and `nvhda64v.sys` to codec `10de:0091`; the monitor EDID advertises LPCM 2-ch 48 kHz.

## Evidence

- `logs/hs53_audio_probe_log_20261229.txt` — HS53 dynamic relay boot log (`[HS53]` lines: `PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0`, `HOLE=f3000000`, `ROOT_MEM old=f6f0f600 new=f4f0f300`, `RELAY root_mem=f4f0f300 fn0_bar0=f3000000 fn1_bar0=f4000000 fn1_cmd=00100006`).
- `logs/hs52_audio_probe_log_20261229.txt` — earlier HS52 hardcoded relay log (AUDIO2 lines: `0x8A15C=0xF`, `fn1_id=10f710de`, `root_mem_set rb=e7f0e600`, `fn0_bar0_set rb=e6000000`, `fn1_bar0=e7000000 fn1_cmd=00100006`).
- Windows device state after HS53 boot (2026-12-29): all fn0–fn3 and codec `VEN_10DE&DEV_0091` are `OK`; default audio endpoint is `KG277R (NVIDIA High Definition Audio)`.
