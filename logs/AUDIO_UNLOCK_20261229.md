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

## What HS52 does before chainloading Windows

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

After this, Windows binds `hdaudbus.sys` to fn1 and `nvhda64v.sys` to codec `10de:0091`; the monitor EDID advertises LPCM 2-ch 48 kHz.

## Evidence

- `logs/hs52_audio_probe_log_20261229.txt` — EFI log from the one-shot probe boot (AUDIO2 lines: `0x8A15C=0xF`, `fn1_id=10f710de`, `root_mem_set rb=e7f0e600`, `fn0_bar0_set rb=e6000000`, `fn1_bar0=e7000000 fn1_cmd=00100006`).
- Windows device state after that boot (2026-12-29): all fn0–fn3 and codec `VEN_10DE&DEV_0091` are `OK`; default audio endpoint is `KG277R (NVIDIA High Definition Audio)`.
