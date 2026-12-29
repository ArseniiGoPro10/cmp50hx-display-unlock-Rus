# HS52 — HS51 + HDMI audio unlock (TU102 CMP 50HX)

HS52 is the previous revision (hardcoded `E6000000/E7000000` relay for the ASRock H110 Pro BTC+ test board); it is superseded by **HS53** (`../hs53/`) with dynamic free-hole search. It is **HS51** (`../hs51/`) with one additional block executed right before chainloading Windows Boot Manager:

- writes `0x8A15C = 0xF` (BAR0) — exposes the hidden TU102 multi-function PCI layout:
  - fn0 header type `0x00 → 0x80`
  - fn1 HDA `10de:10f7`
  - fn2 USB 3.1 xHCI `10de:1ad6`
  - fn3 UCSI `10de:1ad7`
- relays the GPU root port `00:01.0` non-prefetchable window from `F6000000–F6FFFFFF` (fully used by GPU BAR0) to `E6000000–E7FFFFFF`, moves GPU BAR0 to `E6000000`, gives HDA fn1 BAR0 `E7000000` and enables fn1 memory space + bus master (so Windows no longer reports Code 12 for the 16 KiB HDA BAR).
- Guarded by `root_id == 19018086` (ASRock H110 Pro BTC+), `fn0 BAR0 == F6000000`, `fn1 == 10f710de`; skipped otherwise.

Result: Windows binds `hdaudbus.sys`, codec `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091`, endpoint "KG277R (NVIDIA High Definition Audio)" works over J6 HDMI. Details: `../../logs/AUDIO_UNLOCK_20261229.md`.

### Files

- `unlock50x_v1.c` — HS51 source + HS52 audio block (`[HS52] AUDIO_*` log lines).
- `build.sh` — gnu-efi build; output `50HXUNLK_HS52.EFI`.
- `blobs/` — same payload blobs as HS51.
- `50HXUNLK_HS52.EFI` — prebuilt (SHA256 `11D66D20C4A69EEBB8BECDDD24A7C1782671DA185491C9C3D8ECA2149F68D5E8`).

### Deploy

Backup `\EFI\50HX\50HXUNLK.EFI`, copy `50HXUNLK_HS52.EFI` to `\EFI\50HX\50HXUNLK.EFI`; the existing `50HX Unlock` UEFI boot entry runs it automatically.
