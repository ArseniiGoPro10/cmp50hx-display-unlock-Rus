> **HISTORICAL DOCUMENT (pre-display, November 2026).**
> This file describes the early research stage when PDISP/display output was still being investigated.
> It is kept for history only. The working solution is documented in the repository `README.md` / `README.ru.md`
> and in `docs/DISPLAY_DEEP_RESEARCH_20261228.md`.

# CMP 50HX — objective and current state

## Primary objective
Make the hardware treat the display fuse as **off/0** and bring up / initialize **PDISP + display engine**.
Allowed: software, firmware, HS/EFI, VBIOS, board work, glitch/fault injection — on this personally owned card.
Not allowed: third-party systems, unrelated harm.

## Current confirmed state (P1-only, live)
- P1-only driver: `nvlddmkm_P1_signed.sys`; device OK / CM_PROB_NONE; no Code 43.
- `0x21000 = 0xC0040000`
- `0x21040 = 0x00000000`
- `0x213F4 = 0x00000000`  ← previous "strong lead" was false
- `0x21378 = 0x00000007`
- `0x2174C = 0x00000001`
- `0x21C00 = 0x00000000`
- `0x21C04 = 0x00000001`  ← display fuse
- `0x21C08 = 0x0000000F`
- `0x21C0C = 0x00000001`
- `0x21C1C = 0x00000010`
- `0x2104C = 0xBADF5040`  ← new anomaly in fuse window
- `0x600000 = 0xBADF1100` (DECODE)
- `0x610000/18/60/74/61C000 = 0xBADF1301` (FLOORSWEEP)
- `0x6254E8/0x625F04 = 0xBADF1301`
- `0x409650 = 0xFFFFFF8F`
- `SS0 = 0x00024004`, `SS1 = 0x00000007`
- `0x120064 = 0x00000CDD`
- Raw dump: `dump_fuse_021000.bin`; live census: `p1_live_census.json`

## Key ideas
1. The "removed engine" is the software `KernelDisplay` object, not the PDISP hardware.
   - It is deleted in `gpuStatePreInit` after PreInit returns `0x56`.
   - It can be kept/re-created in software by patching the cleanup or by P1+P3+P4+P5.
   - This yields a phantom KernelDisplay, not a hardware display engine and not pixels.
2. Driver-only fuse spoof (P1/P3/P4/P5/B) changes driver belief, not the chip's fuse/PDISP/power state.
3. Hardware-side candidates: HS/Booter BAR0, fuse latch/override, `0x2104C`, `0x21378` control, PDISP/SOR power/clock, VBIOS topology, board routing, glitch/decap.
4. Actual output requires all: hardware un-floor + VBIOS topology + board connectors/routing + driver.

## Next tests, in order
1. **HS6 read-only**: `0x2104C`, `0x21378`, `0x21040`, `0x21C04`, `0x21000`, `0x2174C`, PDISP, `0x6254E8/0x625F04`, power/clock. No writes.
2. **HS6 control**: write a different value to `0x21378`, read back.
   - No change → fuse block write-protected; stop HS fuse writes.
   - Change → `0x21040 = 0`, then `0x21C04 = 0`, read back.
3. If `0x21C04` becomes 0: check PDISP; then power/clock; then VBIOS; then board.
4. If `0x21C04` stays 1: fuse OTP hard; only glitch/decap/GPU swap or donor board remains.
5. Software parallel: P1+P3+P4+P5 (and keep/re-create object) to see phantom engine; no hardware fuse effect.
6. Only after baseline: glitch/fault injection, board photos/continuity, VBIOS hybrid, GPU swap.

## Constraints
- Keep iGPU as recovery; keep stock driver fallback.
- No blind writes to the fuse block; no glitch before the read-only/control baseline.
- Record every test in this project folder.
