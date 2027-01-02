# CMP 50HX (TU102) — Display Output Bring-Up

> [!IMPORTANT]
> **PCIe Gen3 x16 works — but it needs the SS0/SS1 FEAT SM-speed/Tensor unlock too (verified 2027-01-01).**
> Root cause of the earlier Gen3 "slowdown" was found: with `50HX Gen2 Auto` disabled for Gen3, nobody ran the volatile `SS0/SS1` FEAT override (`0x409664=0x88888888`, `0x40966C=0x00000008`, `0x409650=0xFFFFFFFF`). Without it the GPU stayed at `SS0=0x00024004` / `SS1=0x00000007` (reduced SM/Tensor speed), so Bright Memory RT (2560×1440, RTX High, DLSS Performance) fell from **66.43 FPS (Gen3 + SS0/SS1)** to **20.69 FPS (Gen3 without SS unlock)** while 68 SM, RT throughput, clocks and Gen3 x16 link training all looked normal. With `win_ss_unlock.py` called by `gen3_auto_start.ps1` before `win_gen3_auto.py`, Gen3 x16 + 68 SM gives **mean 66.43 FPS at 2560×1440 DLSS Performance** (same as the old Gen2 66.80 FPS run), **45.66 FPS at 2560×1440 DLSS Quality**, **100.80 FPS at 1920×1080 DLSS Performance** and **71.94 FPS at 1920×1080 DLSS Quality**. Keep `50HX Gen3 Auto` + SS unlock Ready; `50HX Gen2 Auto` stays Disabled.


**First public display output on an NVIDIA CMP 50HX (TU102, `10de:1e09`).**

**First public RT-core unlock on CMP 50HX (TU102): all stock 56 RT cores (TTU) enabled and verified under DXR and Vulkan ray tracing (HS54, included in HS56); HS57 extends the card to 68 SM / 68 RT cores.**

**DisplayPort 1.4 (J3) unlocked: 2560×1440 @ 200 Hz native and 245 Hz OC verified (HS56 + VBIOS override v2).**

**GPC4 unlocked: 68 SM / 4352 CUDA cores / 68 RT cores on CMP 50HX via volatile two-pass PCIe FLR (HS57, 2026-12-31 — first public CMP 50HX 68 SM result we found).**

**PCIe Gen3 x16 unlocked and automated (HS58, 2026-12-31): 68 SM + PCIe 3.0 x16 (8.0 GT/s) + J3 DisplayPort 2560×1440 @ 200 Hz, automatically on cold boot (Intel iGPU connected at boot, `50HX Gen3 Auto`).**

> [!TIP]
> **NEW GOAL (2027-01-02): 70 SM — per-SM masking in defective TPCs.**
> We found that **each defective TPC contains only one bad SM** (paired with one healthy SM in the same TPC). The new target is **70 SM**: instead of disabling the whole TPC pair, disable **one SM in each defective TPC** (the bad one) and keep its healthy partner SM active. This needs a working per-SM disable/floor-sweep mechanism; currently documented TU102 fuse bits and the CWD/FE TPC controls we tested act at TPC granularity (drop both SMs). Current clean state remains **68 SM (HS58)**.

> [!NOTE]
> **Priority & credits:** our public firsts on CMP 50HX are the **lit display output (J6 HDMI, 28.12.2026; J3 DP 1.4 200/245 Hz on 30.12)**, **RT/TTU unlock (29.12)**, **NVDEC/NVENC/NVJPG codec unlock (29.12)** and **clean 68 SM via GPC4 two-pass PCIe FLR (31.12)**. The UEFI base (`uefi/hs51/unlock50x_v1.c` / README) is adapted from **xrip/cmp50hx-unlock**'s public `efi-unlock`; thanks to **xrip, nvlight, REXDEVRU**, **PZH1gdmu/CMP40HX-Unlock**, **cat3399/cmp40hx-display-unlock**, **Cyridd/cmpunlocker** and **Jon Pry** for prior work. Full details and dates: [Priority & credits](#priority--credits).

[Русская версия](README.ru.md)


[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/ArseniiGoPro10/cmp50hx-display-unlock?label=release&color=blue)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock/releases/tag/v1.9-hs58-gen3)
[![GPU](https://img.shields.io/badge/GPU-CMP%2050HX%20%2F%20TU102-76B900)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)
[![HDMI](https://img.shields.io/badge/HDMI-2560%C3%971440%40144%20Hz-brightgreen)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)
[![DP](https://img.shields.io/badge/DisplayPort-2560%C3%971440%40200%E2%80%93245%20Hz-brightgreen)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)
[![PCIe](https://img.shields.io/badge/PCIe-Gen3%20x16%20(8.0%20GT%2Fs)-brightgreen)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)

## Status (2026-12-31)
- ✅ **PCIe Gen3 x16 works (2026-12-31, HS58 + `50HX Gen3 Auto`):** on top of HS57 68 SM, the new main EFI **HS58** (`uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI`, 628,818 B, SHA256 `200E2BA3ABDE5611E436CBB5A2AEEEEE0D1366A830E3AD43F2A9CFA4D60EA8A7`) preserves Gen3 capability into Windows (`CAP=00453d03`, `CAP2=0e`, `CTL2=0003`, root `CTL2=0043`) by re-sensing Row-0 with `EN_SW_OVERRIDE=0` from a pre-snapshot of all 960 fuse shadows and restoring them (no EFI TLS3 write); the Windows task `50HX Gen3 Auto` (`windows/gen3_auto_start.ps1` → `win_gen3_auto.py` + `nv_rm_gen3.py`) waits for `50HX Display Auto`, blanks the monitor briefly, needs the GPU in **P8** (keep the **Intel iGPU connected at boot**; otherwise CMP stays at P0 and RM returns `0x56`), issues RM `NV2080_CTRL_CMD_BUS_SET_PCIE_SPEED` speed **2** → wait 6 s → speed **3**, and restores **2560×1440 @ 200 Hz**. Verified on a clean cold boot: `RESULT SUCCESS Gen3 x16`, direct PCIe config under load GPU `STA=1103/STA2=001f`, root `STA=d103/STA2=001e` (speed 3, width 16), GPU-Z **PCIe x16 3.0 @ x16 3.0**, 68 SM / 4352 CUDA / 68 RT intact, DP 200 Hz restored. No fuse/OTP/SPI writes; `50HX Gen2 Auto` must stay **Disabled** (its Gen2 policy would overwrite Gen3). **Do not force GPU P8 via NVAPI with an active display — it crashed `nvlddmkm` (`BSOD 0x7e`) on the test unit.** Details: `logs/PCIE_GEN3_UNLOCK_20261231.md`, `uefi/hs58/`.

- ✅ **GPC4 unlocked — 68 SM (2026-12-31, HS57):** a volatile **two-pass PCIe FLR** (Pass 1: PLM gates + `EN_SW_OVERRIDE=1` + GPC4/PES/TPC shadows → PCIe FLR re-runs DevInit with those shadows → `GR_TOPO 0x0A050006` / `RING_ENUM_GPC 6` → Pass 2 → Windows) unlocks the whole fused-off GPC4 on CMP 50HX: **56 → 68 SM, 4352 CUDA cores, 68 RT cores** (RTX 2080 Ti level) using GPC4 **TPC0, TPC1, TPC3, TPC4, TPC5** + GPC2 **TPC01**. GPC4 **TPC2 is defective** (flaky illegal memory access in CUDA FP32/FP64) and is excluded. Verified: `cuda_check` bad=0 ×2, DXR 2,097,152,000/2,097,152,000 hits (5.25 G ray/s), Vulkan 2,516,582,400/2,516,582,400 hits (8.38 G ray/s). No fuse/OTP/SPI writes, fully reversible by cold power cycle. First public CMP 50HX 68 SM / GPC4 result as of 2026-12-31 (prior art for the two-pass FLR method on TU104 RTX 2060: issue #415 / `Tamat21/tu104-gpc0-software-unlock`; CMP 50HX GPC4 was only a question in #485). **CPU note:** on the test unit the Intel Core i5-6500 (4c/4t) remains the bottleneck feeding the 68 SM card in CPU-heavy tests, but the Bright Memory RT benchmark and overall feel are already noticeably better than on earlier 56/58 SM builds. Details: `logs/GPC4_FLR_UNLOCK_20261231.md`, `uefi/hs57/`.
- ✅ **HDMI (J6) is working right now: 2560×1440 @ 144 Hz** on Titan Army KG277R, driven by the CMP 50HX (TU102), with the original SPI VBIOS intact.
- ✅ **HS56 slim + media codecs (2026-12-29):** the UEFI payload is now **~2.8× smaller** (1,742,266 B → **624,673 B** stable / **625,147 B** experimental) while keeping J6 HDMI display, HDMI audio and RT cores. HS56 adds a **volatile media-codec unlock** — NVDEC (status `0x21C24` `7→6`), NVENC (`0x21D68` `3→2`), NVJPG (`0x21C0C` `1`) — verified with `ffmpeg`: `h264_nvenc`, `hevc_nvenc`, `h264_cuvid`, `hevc_cuvid` all return 0, and `nvidia-smi` shows encoder/decoder utilization. No fuse/OTP/SPI writes. Two builds: **stable 56 SM** `uefi/hs56/50HXUNLK_HS56.EFI` (recommended) and **experimental 58 SM** `uefi/hs56/50HXUNLK_HS56_58SM.EFI` (TPC01; see the warning below).
- ✅ **RT cores unlocked (HS54, included in HS56):** all 56 RT cores (TTU) are enabled via the volatile `OPT_SM_TTU_EN` shadow `0x21168 = 1`. Verified by DXDIAG Feature Level 12_2, Vulkan ray-tracing extensions (`VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_acceleration_structure`, `VK_NV_ray_tracing`), and a ray-query stress test: 4.19B rays in 0.556 s (~7.54 G ray/s), 167.8B rays in 22.57 s (~7.43 G ray/s), all hits correct, GPU 100 %, 49→63 °C, no errors. Also verified with a D3D12 DXR test (`tools/dxr_probe`): Feature Level 12_2, `RaytracingTier = 20`, RTPSO + `DispatchRays` 2,097,152,000 rays in 0.4035 s (5.20 G ray/s), all hits correct (92→147 W, 49.5→55.2 °C). No fuse/SPI writes — volatile. Public search (2026-12-29) found no earlier verified RT-core unlock on CMP 50HX — previous public RT-core unlock was only for CMP 40HX (TU106).
- ✅ **Dead TPC/SM unlock experiments (HS54-based one-shot UEFI probes, local):** two of the eight fused-off TPCs were re-enabled individually with volatile fuse-shadow writes. **TPC01 (GPC2 TPC5)** is a clean win: SM 56 → 58, CUDA/DXR/Vulkan all exact, 2K DXR visual test 0 missing pixels, ~+3.7 % speed. **TPC02 (GPC5 TPC1)** also enables (+2 SM) and passes CUDA/Vulkan, but DXR `TraceRay` drops ~3.9 % of rays deterministically (8×8 tiles, frequency-independent 600–1800 MHz). **GPC4 (6 TPC / 12 SM)** needed the topology re-latch breakthrough: in-place shadows clear statuses but `GR_TOPO`/`RING_ENUM_GPC` stay at 5 GPCs; **two-pass PCIe FLR (HS57) re-latches them to 6 GPCs** and unlocks GPC4 TPC0/1/3/4/5 cleanly (TPC2 defective) for **68 SM total** with TPC01. The stable HS56 build keeps stock TPCs (56 SM); experimental builds: HS56 58 SM (TPC01 only), HS57 68 SM and incremental GPC4 variants in `uefi/hs57/experimental/`.
- ✅ **HDMI audio works too (HS53, dynamic BAR relay; included in HS56):** Windows sees **NVIDIA High Definition Audio** (PCI `10de:10f7` → codec `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091`) with the active and default endpoint **KG277R (NVIDIA High Definition Audio)**. The GPU's USB 3.1 (`10de:1ad6`) and UCSI (`10de:1ad7`) functions are exposed as well.
- ✅ **DisplayPort (J3 / DP 1.4) works too (2026-12-30): 2560×1440 @ 200 Hz native and 245 Hz OC** verified on Titan Army KG277R via J3 with HS56 + VBIOS override v2 (HBR3 ×4, 8 bpc; no DSC required for 245 Hz). Full J3 BOM, pinout and wiring: `hardware/J3_BOM.md`. **Important:** on our CMP 50HX, **Q853** (dual N-MOS SC70-6, 2N7002DW) was unpopulated from the factory — without Q853 the IFPE AUX path is open, the DP sink is never detected and J3 has no image; after populating Q853 the DP link trained and 200/245 Hz worked. J6 HDMI and J3 DP share the single UPHY switch, so one output is active at a time (profile switch; HDMI stays as fallback).

This repository documents how a display-less CMP 50HX mining card was made to output **2560×1440 @ 144 Hz over HDMI (J6)** and **2560×1440 @ 200 Hz native / 245 Hz OC over DisplayPort 1.4 (J3)** on a **Titan Army KG277R** monitor, **without reflashing the SPI VBIOS and without patching `nvlddmkm.sys`**.

The final working path is a combination of:

1. **Hardware:** full J6 HDMI population (50+ parts) + the missing PHY bias resistor **R1365 (1 kΩ, `IFPC_RSET`)**:
   - **Connector:** J6 HDMI.
   - **TMDS:** C2080–C2087 (8× 0.1 µF), R1621–R1628 (8× 5.6 Ω BOM; 0 Ω bridges in the tested build, works at 1440p144), R1591–R1598 (8× 510 Ω), LB805–LB812 (8× BLM15AG601SN1D).
   - **Switches / ESD:** Q851, Q860 (2× 2N7002), Q839, Q840 (2× 2N7002DW), D816, D817 (2× BESD0P2RF-02LRH).
   - **DDC / HPD passives:** C2046, C2055 (2× 0.1 µF), C2054, C2056 (2× 10 nF), C2121 (100 pF), C2114, C2122 (2× 180 pF), R1582, R1583 (2× 2 kΩ), R1589, R1590 (2× 100 kΩ), R1566 (10 kΩ), R4030 (100 kΩ), R1543, R1526 (2× 10 kΩ), R1631 (10 kΩ), R1644 (10 kΩ), R1647, R1648 (2× 100 kΩ), R1634 (0 Ω 0603), plus **R1365 (1 kΩ)**.
   - **Pre-existing:** U825, C2116, C2112, C2108, R1612, Q858, R1641 (plus R1619/R1608 on J3). **Q853 is NOT populated from the factory and must be added for J3 DP** — see `hardware/J3_BOM.md`.
   - **Removed / do not install:** Q841, R1520, R1546 (AUX/strap boot conflict), plus full DNP list below.
   - **J3 DisplayPort (optional second output):** see the J3 BOM in `hardware/J3_BOM.md` — J3 connector, 8 lane AC caps, AUX/HPD/mode parts, **R1368 (1 kΩ)** and **Q853 (2N7002DW, mandatory — was unpopulated from factory on our CMP)**.
2. **UEFI:** **HS56 slim** (`uefi/hs56/`) — the HS54 stack (7-gate PDISP/PMGR/DispPLL/UPHY display bring-up, `0x8A15C = 0xF` to expose the hidden TU102 HDA/USB/UCSI PCI functions, dynamic free-hole BAR relay for HDA, volatile RT-core unlock `0x21168 = 1`) in a ~2.8× smaller slim build, plus the volatile media-codec unlock (NVDEC/NVENC/NVJPG). Works for both J6 HDMI and J3 DisplayPort. Stable 56 SM is recommended; experimental HS56 58 SM adds TPC01; experimental **HS57 68 SM** adds two-pass PCIe FLR + 5 clean GPC4 TPCs + TPC01. **Gen3 main:** **HS58** (`uefi/hs58/`) = HS57 68 SM + persistent Gen3 capability; paired with the Windows task `50HX Gen3 Auto` for real Gen3 x16 training and 200 Hz restore.
3. **Windows driver:** a **software VBIOS override** (`vbios` registry payload, 0x50400 bytes) + official RM display keys.
4. **Post-boot lock (volatile):** the **Step-5B replay** from Windows and the **display profile switch** (UPHY PADLINK_F: DP `0xA2000000` or HDMI `0xA2000001`) — full GSP-RM resets `0xE8C0/0xE8D0` on every boot, so they must be re-run after each Windows start. On the test unit the scheduled tasks `50HX Display Auto` (replay + selected profile) and `50HX Gen2 Auto` (`win_gen2_kick.py`: Gen2 x16 + SS0/SS1) do this automatically at boot. With HS58, `50HX Gen3 Auto` (`windows/gen3_auto_start.ps1` → `win_gen3_auto.py`) additionally trains PCIe Gen3 x16 in P8 (RM `SET_PCIE_SPEED(2→3)`) and restores 2560×1440 @ 200 Hz; `50HX Gen2 Auto` stays Disabled.

> The SPI flash still contains the **original CMP 50HX VBIOS**. No fuse was burned. Everything is reversible.

---

## Tested hardware

| Item | Value |
|---|---|
| GPU | NVIDIA CMP 50HX, TU102, PCI `10de:1e09`, 10 GiB GDDR6 320-bit |
| Active SMs | **68 SM (HS57/HS58: 56 stock + GPC4 TPC0/1/3/4/5 + GPC2 TPC01; TPC2 defective and excluded)**; **new goal: 70 SM by disabling one SM in each defective TPC (defective TPCs each have 1 bad SM + 1 healthy partner)**; stable HS56 = 56 SM; experimental single/cumulative GPC4 variants in `uefi/hs57/experimental/` |
| Board | PG150-based CMP |
| Monitor | Titan Army KG277R, 27" 2560×1440, native 200 Hz, OC 245 Hz, HDMI 2.0b + DP 1.4 |
| Display outputs | **J6 HDMI 2560×1440 @ 144 Hz** + **J3 DisplayPort 1.4 2560×1440 @ 200 Hz native / 245 Hz OC** (shared UPHY switch: one active at a time, selected by `display_profile.txt`) |
| Driver | 621.47 / `32.0.16.2147` (device-ID-patched for CMP; no display patches) |
| Result | **2560×1440 @ 144 Hz over HDMI (J6)** + **2560×1440 @ 200 Hz native / 245 Hz OC over DisplayPort 1.4 (J3, restored automatically after Gen3)** + **HDMI audio** (KG277R — NVIDIA High Definition Audio) + **68 SM / 4352 CUDA / 68 RT** + **PCIe Gen3 x16 (8.0 GT/s)** via HS58 + `50HX Gen3 Auto` (BIOS slot Gen3, iGPU connected at boot; nvidia-smi idle `current=1` is link LPM; GPU-Z/under load `3.0 @ x16 3.0`); FP32 ~13.3 TFLOPS, FP16 Tensor dense ~106.8 TFLOPS; DX12 FL 12_2 + RT cores |

### Gaming: first short check (incomplete)

- **CS2, map Anubis:** with the CMP 50HX driving the KG277R over J6 HDMI (2560×1440 @ 144 Hz) the game produced **78–100 fps**, with occasional drops to **55–58 fps**.
- **Comparison on the same PC:** with the Intel HD 530 iGPU (output capped at 60 Hz) CS2 gave **52–60 fps**.
- **Why this is not a complete/clean test:**
  - only one map (Anubis), short session, no built-in benchmark, no long-run stability check;
  - background load was **not** cleaned up during the test (extra apps and processes were running);
  - the frame rate is **CPU-limited** by the **Intel Core i5-6500 (OEM)** — the CMP 50HX can likely deliver more with a faster CPU and/or a clean run;
  - the test was done before HDMI audio was enabled (display-only setup).
  Treat these numbers as an early indicator only.

---

## What to install (complete checklist)

This is the exact set of parts and software needed to reproduce the working **J6 HDMI** output on a CMP 50HX. Everything else on the board stays as-is.

### A. Hardware — parts to add / replace on the board

**Mandatory PHY bias (CMP leaves it unpopulated):**
- **R1365 — 1.00 kΩ 0402** between `IFPC_RSET` (G1.BK27) and GND. **Without R1365 there is no TMDS output at all.** (Two 2 kΩ 0402 in parallel = 1.0 kΩ was used as a temporary equivalent.)

**J6 HDMI connector and TMDS path:**
- **J6** — HDMI 19-pin SMD connector.
- **C2080–C2087** — 8× **0.1 µF 0402 X7R** (TMDS AC coupling).
- **R1621–R1628** — 8× **5.6 Ω 0402** (series damping; reference is 6.04 Ω). The tested build uses **0 Ω solder bridges** and runs **2560×1440 @ 144 Hz** fine; 5.6 Ω is the BOM value for extra signal-integrity margin at higher TMDS rates (optional, not required for 1440p144).
- **R1591–R1598** — 8× **510 Ω 0402** (TMDS pulldowns; reference 499 Ω).
- **LB805–LB812** — 8× **BLM15AG601SN1D 0402 ferrite beads** (bias rail beads to `HDMI_PD_1`).
- **Q851** — **2N7002** (`702`) SOT-23 N-MOS: G=`NV3V3`, S=`GND`, D=`HDMI_PD_1` (pulls the 510 Ω pulldown rail to GND).
- **Q860** — **2N7002** (`702`) SOT-23 N-MOS (HPD level shifter).

**DDC / AUX / mode pass transistors and ESD:**
- **Q839, Q840** — 2× **2N7002DW** (SOT-363/SC-70-6) dual N-MOS pass/level-shift pair.
- **D816, D817** — 2× **BESD0P2RF-02LRH** (DFN1006 bidirectional ESD; **no polarity, either orientation**).
- **C2046, C2055** — 2× **0.1 µF 0402**.
- **C2054, C2056** — 2× **10 nF (0.01 µF) 0402**.
- **C2121** — 1× **100 pF 0402**.
- **C2114, C2122** — 2× **180 pF 0402** (reference 220 pF; 180 pF is fine).

**Bias / pull-up / pull-down resistors (all 0402 unless noted):**
- **R1582, R1583** — 2× **2 kΩ** (DDC pull-ups to DDC_5V).
- **R1589, R1590** — 2× **100 kΩ** (weak DDC bias).
- **R1566** — **10 kΩ** (Q839/Q840 gate pull-up to 12 V; with R4030 forms divider).
- **R4030** — **100 kΩ** (Q839/Q840 gate pulldown).
- **R1543, R1526** — 2× **10 kΩ** (Q-side AUX bias to 3V3).
- **R1631** — **10 kΩ** (DP_AUX_PROT pull-up; present in working setup).
- **R1644** — **10 kΩ** (GPIO27/HPD pull-up to 1V8_AON — **must be present** for HPD).
- **R1647, R1648** — 2× **100 kΩ** (Q860 HPD gate bias).
- **R1634** — **0 Ω 0603** (HPD series link).

**Already present on the CMP PCB (do not install again):**
- `U825` (DDC_5V switch), `C2116` 10 µF 0805, `C2112` 4.7 µF 0603, `C2108` 220 pF, `R1612` 0 Ω, `Q858`, `R1641`, `R1643`.

**Do NOT install / remove if present:**
- **Q841 — remove / do not populate.**
- **R1520, R1546 — remove / do not populate.**
  - Why: `Q841` + `R1631` + `R1543/R1526` pull GPU `IFPC_AUX/AUX*` strap pins high during boot; the VBIOS then does not run (`GFW=0xBADF5108`, Windows Code 43). Q841 is DP AUX protection, not needed for HDMI TMDS. R1520/R1546 are 100 kΩ on those same GPU AUX pins.
- **DNP:** `Q845`, `Q852`, `R1575`, `R1605`, `R1559`, `R1524`, `R1536`, `R1533`, `R1525`, `R1390`, `R4019`, `R1618`, `U819`, `U820`.
- **R1367** (1 kΩ, IFPAB_RSET) — not needed for J6.
- **R1368** (1 kΩ, IFPEF_RSET) — **needed later for J3 DisplayPort**, not for J6 HDMI.

### B. Software — what to install

1. **UEFI: HS56 slim — stable 56 SM (recommended)** (`uefi/hs56/50HXUNLK_HS56.EFI`, 624,673 B, SHA256 `0D4AEC0663CDA1B089B9688D8C437220A17F862E1BC872DCD322728D29EDAA9A`) — slim HS54 (J6 HDMI and J3 DP display, dynamic HDMI-audio BAR relay, RT cores) + volatile codec unlock (NVDEC/NVENC/NVJPG)
   - Backup existing ESP `\EFI\50HX\50HXUNLK.EFI` and copy `50HXUNLK_HS56.EFI` there as `\EFI\50HX\50HXUNLK.EFI`.
   - Add/keep a UEFI boot entry pointing to `\EFI\50HX\50HXUNLK.EFI` and boot it (or select it from the boot menu). It must run before Windows.
   - **Experimental alternative:** `uefi/hs56/50HXUNLK_HS56_58SM.EFI` (625,147 B, SHA256 `6342F284192435029998A74448D7B1531869EEF3B0E6E07A53616F89E4F147E0`) adds volatile TPC01 (GPC2 TPC5) → **58 SM**. ⚠️ **Use at your own risk:** back up the stable EFI first and know how to restore it (iGPU / second GPU / Linux live USB); a failed unlock can hang the GPU or leave you without display until the stable EFI is restored. Both builds are volatile and reversible by booting the stable EFI.
   - Do **not** put compute SS0/SS1 unlock in EFI; that stays in Windows (`win_gen2_kick.py`).

2. **VBIOS software override v2** (`vbios/cmp50hx_vbios_override_v2.bin`, 328 704 B, SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`)
   - SPI VBIOS stays **original** — never reflash SPI for this route.
   - Run elevated: `powershell -ExecutionPolicy Bypass -File windows\apply_vbios_override_stageA2_test.ps1 -Execute` (edit `$VbiosPath`/paths to your folder first). This writes `vbios` REG_BINARY to GPU class key `0003` and the Stage A2 RM keys (`EnableGpuFirmware=1`, `RMEnableIMP=0`, `RmDisableDisplayMux=17`, `RMDisableDispNotifyCfgCmd=1`, `RmDisableOptimalPowerForPadlinkPll=1`, `RMDisableDispClkDisablement=1`, `RmDisableHdcp22=1`, `RMI2cValidatedPortMask=0x3FF`, `RMI2cRevalidateDdcPortWAR=1`, etc.).
   - The same override already contains the **J3 DisplayPort** tables (DCB[1] `or=4`/IFPE, AUX4/CCB7, connector 2, HPD GPIO18, HBR3 ×4, DP PADCTL/LEVELS) — no v3 needed.
   - Cold boot (full power off/on or full restart) once after applying.

3. **Windows Step-5B replay** (`windows/win_step5b_replay.py`)
   - Required after every Windows boot: full GSP-RM resets `E8C0/E8D0` during driver init, so this re-locks DispPLL and re-runs UPHY calibration (volatile). Run elevated: `python C:\TEST\win_step5b_replay.py --execute` (or let the autostart task do it).
   - The script path `C:\TEST` and helper driver paths assume the layout used in this project; edit paths if yours differ.

4. **Display profile switch** (`windows/display_profile.txt` + `win_uphy_dp_switch.py` / `win_uphy_hdmi_switch.py`)
   - Edit `C:\TEST\display_profile.txt`: **`DP`** (default in this repo, J3 DisplayPort), **`HDMI`** (J6 HDMI fallback) or **`DP_ONCE`** (one-shot DP attempt that auto-reverts to `HDMI`).
   - After replay the startup task applies the profile: `DP` → `win_uphy_dp_switch.py` sets `0x611754 = (old & 0xFCFFFFFE) | 0x02000000` → **`0xA2000000`** (PADLINK_F = DP); `HDMI` → `win_uphy_hdmi_switch.py` sets **`0xA2000001`** (PADLINK_F = HDMI).
   - Both connectors share the single UPHY switch, so one output is active at a time; both stay populated and switchable.

5. **Related: Gen2 + compute unlock** (`windows/win_gen2_kick.py`)
   - Gen2 x16 + volatile SS0/SS1 compute unlock: FP32 ~13.3 TFLOPS and FP16 Tensor dense ~106.8 TFLOPS measured at ~1.86 GHz (theoretical ceilings at 2.1 GHz: 15.0 / 120.4 TFLOPS); CUDA-core FP16 ~26.9 TFLOPS. Display works without it, but the card otherwise stays Gen1 with reduced SM clock/speed selectors. On the test unit the task `50HX Gen2 Auto` runs it automatically at each Windows start.
   - `windows/win_pdisp_v2_read_fixed.py` and `win_hdmi_extra_probe.py` — read-only diagnostics.

### C. PCIe Gen3 x16 — HS58 + `50HX Gen3 Auto` (current main, verified 2026-12-31)

PCIe Gen3 x16 is now part of the working setup (together with 68 SM and J3 DP 200 Hz). Requirements: **BIOS PCIe slot speed = Gen3**, **Intel iGPU connected at boot** alongside CMP DP, and **`50HX Gen2 Auto` disabled**.

1. **UEFI: HS58 (current main for 68 SM + Gen3)** — `uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI` (628,818 B, SHA256 `200E2BA3ABDE5611E436CBB5A2AEEEEE0D1366A830E3AD43F2A9CFA4D60EA8A7`), deploy as `\EFI\50HX\50HXUNLK.EFI` (back up the old one). HS58 = HS57 68 SM + Gen3 capability preservation; log `\hs58_log.txt`. `uefi/hs56/50HXUNLK_HS56.EFI` (stable 56 SM) and `uefi/hs57/50HXUNLK_HS57_68SM.EFI` remain as stable / previous experimental builds.
2. **Windows scripts** — copy `windows\win_gen3_auto.py`, `windows\nv_rm_gen3.py`, `windows\gen3_auto_start.ps1`, `windows\set_refresh.ps1`, `windows\register_gen3_task.ps1` to `C:\TEST`; run elevated `powershell -ExecutionPolicy Bypass -File C:\TEST\register_gen3_task.ps1`. It registers `50HX Gen3 Auto` (LogonTrigger +35 s, Interactive/Highest), waits for `50HX Display Auto`, blanks the monitor, does RM `SET_PCIE_SPEED(2)` → 6 s → `SET_PCIE_SPEED(3)` in **P8**, verifies `cur=Gen3 x16`, wakes the monitor and sets **2560×1440 @ 200 Hz**.
3. **What happens per cold boot:** `50HX Display Auto` (replay + UPHY DP) → `50HX Gen3 Auto` (P8 → Gen2 → Gen3 → 200 Hz). The monitor blanks briefly once during training. The GPU may sit in P0 (~80 W) at 200 Hz after training while the trained Gen3 link remains. Logs: `C:\TEST\win_gen3_auto_log.txt`, `C:\TEST\gen3_auto_task_log.txt`, `C:\TEST\display_auto_start_log.txt`; full evidence: `logs/PCIE_GEN3_UNLOCK_20261231.md`.

### Quick install order

1. Solder the hardware: J6 HDMI list above and/or J3 DP BOM from `hardware/J3_BOM.md`; **make sure Q841 / R1520 / R1546 are not populated**, **R1365 = 1 kΩ is populated** (J6), and for J3 **R1368 = 1 kΩ and Q853 are populated**.
2. Deploy HS56 slim (stable; or experimental 58 SM) to ESP; boot through it.
3. Apply the VBIOS v2 override + Stage A2 keys; **cold boot**.
4. Run `win_step5b_replay.py --execute` (or let `50HX Display Auto` do it).
5. Set `C:\TEST\display_profile.txt` to `DP` (J3, default) or `HDMI` (J6) and run the matching `win_uphy_dp_switch.py` / `win_uphy_hdmi_switch.py` (or let the startup task do it).
6. Windows should show KG277R on the NVIDIA adapter at **2560×1440 @ 143/144 Hz over J6 HDMI** or **2560×1440 @ 200/245 Hz over J3 DisplayPort**; Windows also exposes the **KG277R (NVIDIA High Definition Audio)** playback device (HDMI audio) and the RT cores (DX12 FL 12_2, Vulkan RT).


### Automatic post-boot tasks (used on the test unit)

Because the replay/UPHY switch are volatile, the test unit has two Scheduled Tasks (`AtStartup`, `SYSTEM`, elevated) that run after every Windows start:

| Task | Script | What it does |
|---|---|---|
| `50HX Gen2 Auto` | `windows\gen2_auto_start.ps1` → `win_gen2_kick.py` | waits for `nvlddmkm`/`nvidia-smi`, then trains PCIe to Gen2 x16 and applies the SS0/SS1 compute unlock |
| `50HX Display Auto` | `windows\display_auto_start.ps1` → `win_step5b_replay.py --execute` + profile switch (`win_uphy_dp_switch.py` / `win_uphy_hdmi_switch.py`) | 30 s delay, waits for driver + 8 s, re-locks DispPLL / re-runs UPHY, applies `display_profile.txt` (`DP` default / `HDMI` / `DP_ONCE`); logs `display_auto_start_log.txt` |
| `50HX Gen3 Auto` | `windows\gen3_auto_start.ps1` → `win_gen3_auto.py` + `nv_rm_gen3.py` + `set_refresh.ps1` | **HS58 Gen3:** waits for Display Auto, blanks the monitor, waits for P8/Disabled, RM `SET_PCIE_SPEED(2)` → 6 s → `SET_PCIE_SPEED(3)` retries, verifies `cur=Gen3 x16`, wakes the monitor, sets 2560×1440 @ 200 Hz. Needs iGPU connected at boot. Logs `win_gen3_auto_log.txt` / `gen3_auto_task_log.txt` |

> **With HS58 Gen3:** `50HX Gen2 Auto` must stay **Disabled** (its Gen2 policy overwrites Gen3); register `50HX Gen3 Auto` instead with `windows\register_gen3_task.ps1`. Requirements: BIOS slot Gen3, Intel iGPU connected at boot.

Register them with elevated PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File windows\register_gen2_task.ps1
powershell -ExecutionPolicy Bypass -File windows\register_display_task.ps1
powershell -ExecutionPolicy Bypass -File windows\register_gen3_task.ps1
```

> **Correction (2026-12-28):** an earlier revision of this README claimed the display "survived a full shutdown/cold boot without autostart". That was wrong: the logs show the silent `50HX Display Auto` task ran 20:47:09–20:47:21 right after the 20:46 cold boot and brought the display up. Without the tasks (or manual replay + display profile switch) the image does not come up after a reboot.

### Known limitations
- **PCIe Gen3 x16 (HS58 + `50HX Gen3 Auto`, experimental):** Requires BIOS slot **Gen3**, **Intel iGPU connected at boot** (boot-time display init lets the CMP reach P8; without iGPU the CMP stays P0, DPMS-off does not bring it to P8 and RM returns `0x56`; hot-plugging the iGPU after boot does not reproduce it) and `50HX Gen2 Auto` **Disabled**. The monitor blanks briefly during training; after training at 200 Hz the GPU may sit in P0 while Gen3 remains trained. Volatile EFI + Windows RM request. **Do not force P8 via NVAPI with an active display** (caused `nvlddmkm` BSOD `0x7e` on the test unit).

- The Windows replay and display profile switch are **volatile**: a reboot/driver reset restores GSP-managed state (`E8C0/E8D0`), so the display does **not** come up on its own after a reboot. On the test unit the `50HX Display Auto` task re-runs the replay + profile switch automatically at each Windows start; without the task, run them manually.
- `R1621–R1628` in the tested build are 0 Ω solder bridges and **work fine at 2560×1440 @ 144 Hz**; 5.6 Ω is the BOM value (reference 6.04 Ω) — replacing them is optional extra signal-integrity margin for higher TMDS rates, not a known problem.
- **No BIOS/POST picture:** on the test unit the monitor shows nothing during POST/UEFI (no BIOS screen, no boot logo) — the first visible image is the **Windows login screen**, once the driver is up. So BIOS/UEFI setup and boot menus are currently not accessible on J6 HDMI.
- **HS (HS51–HS56) is required on every boot** (verified 2026-12-28): a one-boot test that bypassed HS via UEFI BootNext (booting straight to Windows Boot Manager) produced **no display output**; without the pre-OS chain the card does not come up even in Windows. The next boot returned to the normal HS-first BootOrder automatically (`BootNext` is one-shot).
- **CPU bottleneck (test unit):** even with 68 SM unlocked, the Intel Core i5-6500 (4 cores / 4 threads) still limits the card in CPU-bound workloads/games — the GPU has headroom; the experience and Bright Memory RT result are nonetheless noticeably better than before.
- **HS57 68 SM is experimental:** two-pass PCIe FLR + GPC4/TCP fuse shadows are volatile; GPC4 TPC0/1/3/4/5 and TPC01 passed CUDA/DXR/Vulkan on the test unit, TPC2 is excluded, but other cards may have different defective units or hang/PF FLR under load. Back up `\EFI\50HX\50HXUNLK.EFI`; cold power cycle restores factory 56 SM. The CMP 50HX power stage is partially unpopulated vs a full 2080 Ti — watch power/thermals under sustained 225 W.
- **J6 HDMI and J3 DP share the single UPHY PADLINK_F switch** (`0x611754`): only one output is active at a time — choose `DP` or `HDMI` in `display_profile.txt`. 2560×1440 @ 245 Hz over J3 is verified at 8 bpc (HBR3 ×4); 10 bpc at 245 Hz would require DSC (not needed for 8 bpc).
- **J3 DP optional hardware:** `Q853` is mandatory; `Q856/Q857` (+ the CONFIG1→IFPE_MODE chain) are only needed for DP++/passive HDMI adapters; `U5` (`DP_PWR2` load switch) is not required for a standard passive DP cable (absent on the test unit); `R1601` (CEC) is unused.
- **HDMI audio needs the HS53+ dynamic BAR relay (included in HS56):** at stock the GPU is single-function (`header type 0x00`); `0x8A15C = 0xF` exposes fn1 HDA `10de:10f7` (plus USB `10de:1ad6` and UCSI `10de:1ad7`), but the GPU root port's non-prefetchable window (`F6000000–F6FFFFFF` on the test board, 16 MiB) is fully consumed by GPU BAR0, so Windows reports Code 12 (`CM_PROB_NORMAL_CONFLICT`) for the 16 KiB HDA BAR. HS53 scans the UEFI memory map + PCI buses 0..31 for a free 32 MiB window below 4 GiB, finds the GPU root port by secondary bus number, relays the root-port window there and puts GPU BAR0 at the hole base and HDA BAR0 at `hole + 16 MiB` (two-pass: first treating all memory-map entries including `EfiMemoryMappedIO` as occupied, then falling back to ignoring MMIO entries). On the ASRock H110 Pro BTC+ test board it picks `F3000000` (window `F3000000–F4FFFFFF`, HDA `F4000000`). The previous HS52 revision used hardcoded `E6000000/E7000000` addresses and only worked on that board.
- Tested on Windows 11 with driver 621.47 (32.0.16.2147). Other driver versions may need re-validation.

---

## Priority & credits

### What is ours — public firsts on CMP 50HX (as of publication)
- **28.12.2026 — first public lit display output on CMP 50HX:** populated J6 HDMI, HS51 UEFI, VBIOS v2 registry override and Windows Step-5B replay, **2560×1440 @ 144 Hz** on screen; J3 DisplayPort 1.4 **2560×1440 @ 200 Hz native / 245 Hz OC** followed on **30.12.2026**. (xrip/nvlight independently proved PDISP re-live headless earlier the same day, 28.12 09:55, but did not light a physical connector.)
- **29.12.2026 — first public RT/TTU unlock:** volatile `OPT_SM_TTU_EN` shadow (`0x21168 = 1`), HS54; verified with DXR and Vulkan ray-query.
- **29.12.2026 — first public NVDEC/NVENC/NVJPG codec unlock:** HS56; verified with ffmpeg (`h264_nvenc`, `hevc_nvenc`, `h264_cuvid`, `hevc_cuvid`) and NVJPG.
- **31.12.2026 — first public clean 68 SM on GPC4 via two-pass PCIe FLR:** HS57/HS58 — 4352 CUDA / 68 RT, DXR and Vulkan exact.
- **01.01.2027 — Gen3 3× FPS regression root cause/fix:** volatile `SS0/SS1` FEAT SM-speed/Tensor unlock on Gen3 boots (`win_ss_unlock.py` + `50HX Gen3 Auto`); Gen3 itself was not first — see credits below.

### What is not ours — thank you
- **xrip/cmp50hx-unlock (Ilya Maslennikov, nvlight, REXDEVRU):** our `uefi/hs51/unlock50x_v1.c` and `uefi/hs51/README.md` are adapted from their public `efi-unlock` (ported from CMP40HX-Unlock v3.0.0; first committed 10.09.2026). Their project independently documented **RM Gen3 training in forced P8 + `PRIV_MISC_1` bit31** (commit `7d04955`, 27.12.2026 19:53), **PDISP headless revive + VBIOS generator** (commit `8adbaae`, 28.12.2026 09:55), and later independent **RT/TTU + NVDEC/NVENC activation** (REXDEVRU, 31.12.2026) using the same TU102 registers. Thank you for publishing the base and the research.
- **PZH1gdmu/CMP40HX-Unlock v3.0.0 (MIT)** and **Jon Pry, "A Canary in the Crypto Mine"** — upstream UEFI/V67 exploit; **cat3399/cmp40hx-display-unlock** and **Cyridd/cmpunlocker** — CMP 40HX display/unlock references; **physicsdolphin/nv-uefi-unlocker** — Turing gate lists.
- In return: if xrip/REXDEVRU used our public 29.12.2026 RT/TTU and codec commits, please cite this repository and those commits in the RT/codec docs. We are happy to credit their earlier `efi-unlock`, Gen3 and PDISP work here.

---

## Roadmap / future work

- **NEW GOAL (2027-01-02): 70 SM via per-SM masking in defective TPCs.** Defective TPCs were found to contain **one bad SM each** (with one healthy SM alongside); the target is to disable **one SM in each defective TPC** (the bad one) instead of disabling the whole TPC, keeping the healthy partner SM active and moving the card from **68 → 70 SM**. The blocker is a working per-SM disable/floor-sweep mechanism: no per-SM fuse bit is documented yet, and the CWD/FE TPC controls tested so far drop both SMs of a TPC. Current clean max remains **68 SM (HS58)**.
- **Dead TPC / SM unlock (done 2026-12-29; GPC4 solved 2026-12-31):** all 8 fused-off TPCs mapped: GPC2 TPC5 (TPC01) clean; GPC5 TPC1 (TPC02) enables but has a deterministic DXR defect (~3.9 % missed rays); GPC4 TPC0/1/3/4/5 are clean, TPC2 is defective (CUDA illegal memory access); GPC4 reachability barrier (GR/ring topology latch) was solved by **two-pass PCIe FLR** (HS57) → **68 SM** (56 + 10 GPC4 + 2 TPC01). Shipped as `uefi/hs57/50HXUNLK_HS57_68SM.EFI` + experimental single/cumulative GPC4 builds `uefi/hs57/experimental/`; stable HS56 remains 56 SM.
- **USB-C port (hardware mod candidate):** the PG150 PCB is the full RTX 2080 Ti layout and the boardview has the USB-C connector footprint `CON_USB_024_SMT_RA_F_100X096_B` plus `USBC_VBUS`, `USB_CC1/CC2`, `5V_VCONN`, `PS_USBC_*` nets — just unpopulated. HS56 already exposes `10de:1ad6` (USB 3.1 xHCI) and `10de:1ad7` (UCSI), so with connector + BOM soldered USB-C could work; BOM/feasibility to be checked from boardview when desired.
- **Optional HDCP / DRM test:** our Stage A2 keys disable HDCP (`RmDisableHdcp22=1` etc.). On the test unit `RmDisableHdcp22` was removed from key `0003` (backup kept) — display, HDMI audio and codecs kept working; protected DRM playback has not been verified yet (may fail if CMP lacks HDCP keys). Does not affect games/HDR otherwise.
- **PCIe Gen3 / ReBAR:** PCIe **Gen3 x16 is done** (HS58 + `50HX Gen3 Auto`, 2026-12-31 — `logs/PCIE_GEN3_UNLOCK_20261231.md`; BIOS slot Gen3, iGPU at boot, `50HX Gen2 Auto` disabled). Remaining quirk: CMP does not self-drop P-state; iGPU-at-boot/P8 is needed for the RM request. **ReBAR is parked** on the test board: ASRock H110 Pro BTC+ P1.10 exposes a 64 MiB BAR1 and places all windows below 4 GiB; enabling ReBAR would require modified UEFI (ReBarDxe / large prefetchable window) plus driver work.

---

## Why the CMP 50HX has no display by default

On this card:

- `NV_FUSE_STATUS_OPT_DISPLAY` (`0x21C04`) reads `1` at power-on; the display engine is floor-swept from the VBIOS point of view.
- The original CMP VBIOS is displayless: `DCB count=0`, `Connector count=0`, display GPIO functions `0xFF`, BIT display pointers null.
- The GPU is physically a TU102 with working PDISP/SOR/HEAD hardware. HS48 and HS51–HS56 clear the volatile fuse shadows (`0x21C04/0x21C08/0x2137C/0x21804 → 0`), wake PDISP (`PMC_ENABLE bit30`) and make `0x610000 = 0xC5700400`.
- The driver also needs valid display tables; these are supplied through the `vbios` registry override, not SPI.

---

## HDMI audio: how it was enabled (HS53, dynamic relay; included in HS56)

At stock the CMP 50HX is a single-function PCI device (`header type 0x00`) and Windows sees no "NVIDIA High Definition Audio". The TU102 die still contains the full HDA function-1 config template inside BAR0 at `0x8a000` (`10de:10f7`, class `040300`, header `0x80`, subsystem `10de:1554`), and the HDA/SOR mask register `0x8A15C` reads `0`.

HS53 (`uefi/hs53/`, historical; the same audio step is included in HS56) does two things right before chainloading Windows:

1. **Writes `0x8A15C = 0xF`** — the XVE then exposes the hidden multi-function layout: fn0 header type becomes `0x80`, **fn1 = HDA `10de:10f7`**, **fn2 = USB 3.1 xHCI `10de:1ad6`**, **fn3 = UCSI `10de:1ad7`**.
2. **Relays the GPU BAR window dynamically:** the root port non-prefetchable window (16 MiB on the test board) is completely filled by GPU BAR0, so Windows gives the 16 KiB HDA BAR0 Code 12. HS53 reads the UEFI memory map and scans PCI buses 0..31 (bridge windows + BARs), finds the GPU root port by matching the bridge secondary bus to the GPU bus, searches for a free 32 MiB window below 4 GiB and relays: root-port non-prefetchable window → `[hole, hole+32 MiB)`, GPU BAR0 → `hole`, HDA fn1 BAR0 → `hole+16 MiB`, fn1 command = memory space + bus master. No hardcoded addresses or board IDs; two-pass memory-map handling avoids `EfiMemoryMappedIO` regions in pass 1 and falls back to ignoring them only if no hole is found. On the ASRock H110 Pro BTC+ test board HS53 picks `F3000000` (window `F3000000–F4FFFFFF`, fn0 BAR0 `F3000000`, fn1 BAR0 `F4000000`); the earlier HS52 used fixed `E6000000/E7000000`.

After that Windows binds `PCI\VEN_10DE&DEV_10F7` (Microsoft HDAudBus) and codec `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091` (**NVIDIA High Definition Audio**); the active/default audio endpoint is **KG277R (NVIDIA High Definition Audio)** (monitor EDID advertises LPCM 2-ch 48 kHz). No SPI flash or VBIOS change was needed for audio; the HDA config is in the die. Evidence: `logs/AUDIO_UNLOCK_20261229.md`, `logs/hs53_audio_probe_log_20261229.txt` (and the earlier `logs/hs52_audio_probe_log_20261229.txt`). Audio is available in HDMI mode; in DP mode the monitor's DP audio is not part of this guide.

## RT cores: how they were unlocked (HS54, included in HS56)

The TU102 has 56 active SMs and one RT core (Tree Traversal Unit, TTU) per SM on stock CMP 50HX (58/60 SMs with the experimental TPCs from the section below — RT cores follow their SM). On stock CMP 50HX the `OPT_SM_TTU_EN` fuse shadow at BAR0 `0x21168` reads `0` (GeForce TU102 cards read `1`), so the RT cores are disabled even though the driver can expose RT-related UI.

HS54 (`uefi/hs54/`) — and the current HS56 build — writes `0x21168 = 1` in the pre-OS payload while the gates are open and `EN_SW_OVERRIDE` (`0x21040`) = 1, then verifies readback: `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`. It is volatile: reapplied every boot, no fuse/OTP burn, no SPI flash; `EN_SW_OVERRIDE` stays 1 as in HS51–HS53.

**Public status (checked 2026-12-29):** no earlier verified public report of RT cores / ray tracing working on CMP 50HX was found. Previously, public RT-core unlock was documented only for **CMP 40HX (TU106)** (`Cyridd/cmpunlocker`, `docs/rt-cores.md`, 2026-12-21; plus `shelejonok/cmp40hx-rt-unlock` and `physicsdolphin/nv-uefi-unlocker` notes), with a separate **CMP 90HX (GA102)** report (`cmp.wiki`, 2026-10-16). Earlier CMP 50HX research (`xrip/cmp50hx-unlock`, `docs/CMP50HX.md`, 2026-08-30) exposed RT only at API level (raising the reported RT count) and saw `INVALID_OPCODE` on the first ray-query instruction; `0x21168` read 0 and a signed-Booter write of 1 did not stick; `lx52534/tu102-fuse-map#20` (2026-12-24) confirmed `0x021168 = 0` on five 50HX dies. Writing `0x21168 = 1` before the driver loads, with `EN_SW_OVERRIDE = 1` while the gates are open, makes the RT hardware execute real ray queries — to our knowledge, the first verified public RT-core unlock on CMP 50HX / TU102.

Verified on the test unit (2026-12-29):
- live readback in Windows: `0x21168 = 1`, `0x21040 = 1`;
- DXDIAG: `Feature Levels: 12_2,12_1,12_0,...` (DirectX 12 Ultimate / DXR);
- Vulkan: `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_ray_tracing_maintenance1`, `VK_KHR_ray_tracing_position_fetch`, `VK_NV_ray_tracing`, etc.;
- Vulkan ray-query stress (`tools/rt_stress`, one-triangle BLAS/TLAS, 64 rays per invocation, `hits == total` check): 4,194,304,000 rays in 0.556 s (~7.54 G ray/s); 167,772,160,000 rays in 22.57 s (~7.43 G ray/s); GPU 100 %, 49→63 °C, ~136 W, SM 1860→1845 MHz, no device lost. (32-bit hit counters wrap in the long run but both wrapped equally; the medium run is exact.)
- DirectX 12 DXR (`tools/dxr_probe`; driver 32.0.16.2147 / 621.47, DXGI adapter `NVIDIA GeForce RTX 2080 Ti` / `10de:1e09`, 9743 MB): `MaxSupportedFeatureLevel = 12_2`, `RaytracingTier = 20` (above SDK enum `1_0=10, 1_1=11, 1_2=12`), `MeshShaderTier = 10`, `VariableRateShadingTier = 2` (`tools/d3d12_caps`); RTPSO + SBT + `DispatchRays` with RayGen `TraceRay` / Miss / ClosestHit: 4,096 rays OK; 104,857,600 rays in 0.0214 s (4.89 G ray/s); 2,097,152,000 rays in 0.4035 s (5.20 G ray/s), all hits correct; 92→147 W, 49.5→55.2 °C, SM 1875 MHz, no device lost. DXR has no GPU software fallback, so these are real RT-core executions.
- Driver side: no RT/DXR-disable flags in the device class key (`...\Class\{4d36e968-...}\0008`; only `NV_R&T` monitor timings) or `nvlddmkm\Parameters`; the driver reports the adapter as full DXR 1.1+ capable and does not cut RT.
- Display (J6 HDMI 2560×1440 @ 144 Hz; later also J3 DP 2560×1440 @ 200/245 Hz) and HDMI audio unchanged.

Evidence: `logs/RT_UNLOCK_STRESS_20261229.md`, `logs/hs54_rt_probe_log_20261229.txt`; test sources in `tools/rt_stress/`, `tools/dxr_probe/`, `tools/d3d12_caps/`.

## Dead TPC / SM unlock experiments (one-shot UEFI probes, 2026-12-29)

CMP 50HX has 56 SM = 28 TPC active; a full TU102 is 6 GPC × 6 TPC × 2 SM = 72 SM. The 8 fused-off TPCs are GPC2 TPC5 (`0x21C40 = 0x20`), GPC4 TPC0..TPC5 (`0x21C48 = 0x3F`; whole GPC4 disabled at GPC + PES + TPC layers) and GPC5 TPC1 (`0x21C4C = 0x02`).

Using one-shot UEFI probes built from HS54 (volatile shadow writes while the gates are open and `EN_SW_OVERRIDE = 1`, no fuse/OTP/SPI writes, one TPC per boot, separate `tpc_log.txt` log), two dead TPCs were re-enabled individually:

| Probe | Target | Shadow registers cleared | Result |
|---|---|---|---|
| TPC01 | GPC2 TPC5 | `0x21768`, `0x215F4`, `0x21840` bit 5 → 0 (status `0x21C40` → 0) | SM **56 → 58**, clean: CUDA deep tests 0 errors, Vulkan ray-query 4.194B rays `hits == total`, DXR 2.097B rays `hits == total`, 2K visual DXR test 0 missing pixels, ~+3.7 % fps |
| TPC02 | GPC5 TPC1 | `0x21774`, `0x214CC`, `0x2184C` bit 1 → 0 (status `0x21C4C` → 0) | SM **56 → 58**; CUDA/Vulkan clean, but DXR `TraceRay` loses ~3.9 % hits deterministically (two 8×8 tiles in 64×64 map; independent of 600–1800 MHz SM clock) |
| TPC03–TPC07 | GPC4 TPC0..TPC5 | GPC `0x21350` / `0x215C4` / `0x2122C` bit 4; PES `0x21690` / `0x21694` / `0x21698` bits 12–14; TPC `0x21770` / `0x214C4` / `0x21564` | Not reachable: GPC/PES/TPC statuses clear to 0, but `GR_TOPO 0x409604` stays `0x0A050005` (`GPC_COUNT = 5`) and `RING_ENUM_GPC 0x120078` stays `5`; Windows boot with a coherent GPC4 + PES0 + TPC0+TPC1 slice fails with `nvlddmkm` Event 14 PF FLR (no image, next boot returns to HS54) |
| TPC08 | TPC01 + TPC02 | both TPCs cleared | SM **60**; CUDA clean, Vulkan exact, DXR hits ≈96.2 %; DXR/Vulkan/visual throughput +3.8–3.9 % vs 58 SM |

GPC4 is disabled at four layers: GPC (`0x21350` `OPT_GPC_DISABLE`, `0x215C4` `OPT_GPC_DEFECTIVE`, `0x2122C` `GPC_DISABLE_CP`, `0x2181C` `CTRL_OPT_GPC`), PES (`0x21690` `PES_DISABLE`, `0x21694` `PES_DISABLE_CP`, `0x21698` `PES_DEFECTIVE`; 3 bits per GPC, GPC4 = bits 12–14), TPC (`0x21770` `OPT_TPC_GPC4_DISABLE`, `0x214C4` `TPC_GPC4_DISABLE_CP`, `0x21564` `TPC_GPC4_DEFECTIVE`, `0x21848` `CTRL_OPT_TPC_GPC4`) and read-only statuses (`0x21C1C`, `0x21DCC`, `0x21C48`). After clearing them the statuses report 6 GPCs / 3 PES / 6 TPCs, but `GR_TOPO`/`RING_ENUM_GPC` remain at 5 active GPCs and the GPU fails Windows initialization. Whole-GPC topology is latched at reset/DevInit; reaching GPC4 would require a VBIOS/DevInit/GSP change or fuse/glitch-level work, not volatile shadows.

TPC01 isolation was verified live in Windows: GPC2 shadows/status all 0, GPC5 baseline `0x02`, GPC4 `0x3F`, SM = 58; TPC02 boot similarly had GPC5 cleared and GPC2 baseline `0x20` (SM = 58, not 60). Tests on `tools/rt_visual` (2K DXR visual), `tools/dxr_map` (per-pixel hit map), `tools/cuda_check` (CUDA correctness) and `tools/rt_stress` (Vulkan ray-query). Comparison image: `media/tpc_visual_crop_58_vs_60.png` (left = clean 58 SM, right = 60 SM with TPC02 — magenta marks missing rays in the test only).

Real DXR benchmark note (Bright Memory: Infinite Ray Tracing Benchmark, 2560×1440, RTX High, DLSS Performance): on the clean 58 SM boot one run reached the results screen at 58 FPS (4037 frames, avg 62.15 FPS; GPU 92–98 %, 220–225 W at the 225 W power limit with peaks to 250 W, up to 83.3 °C); another run showed "GPU Crashed or D3D Device Removed" at the end without a Windows TDR event. On the 60 SM boot (TPC02 enabled) it crashed during GPU detection with Display Event 4101 / nvlddmkm Event 153. The CMP 50HX board has a partially unpopulated power-delivery section compared to a full 2080 Ti (missing phases/inductors/bulk caps/MOSFETs), so intermittent instability under sustained ~225 W load is suspected; not yet conclusively separated from benchmark/exit behavior.

Stable HS56 keeps stock TPCs (56 SM + RT cores); the tested TPC01 +2 SM build is shipped as experimental `uefi/hs56/50HXUNLK_HS56_58SM.EFI`. The `uefi/tpc_probes/` EFIs are older one-shot HS54-based local probes, not baked into the main EFI. Full register map, probe hashes and per-test results: `logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`, `uefi/tpc_probes/README.md`; test tools: `tools/rt_visual/`, `tools/dxr_map/`, `tools/cuda_check/`.

> **⚠️ Experimental test EFIs are shipped in `uefi/tpc_probes/`** (older ready binaries built from HS54 — RT cores, display and audio included): `EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI` (58 SM, clean in our tests), `EXPERIMENTAL_TPC02_GPC5TPC1_58SM.EFI` (58 SM, DXR defect ~3.9 %), `EXPERIMENTAL_TPC01_TPC02_60SM.EFI` (60 SM, both, DXR defect). **WARNING: test builds — a probe can hang the GPU, leave no display image, cause TDR/PF FLR/resets or leave you without video output until you restore the stable EFI; back up `\EFI\50HX\50HXUNLK.EFI` and know how to restore it before use. No fuse/OTP/SPI writes; one TPC per boot; restore `uefi/hs56/50HXUNLK_HS56.EFI` (stable 56 SM + RT cores + codecs, or `uefi/hs56/50HXUNLK_HS56_58SM.EFI` for 58 SM) for daily use.** Details and rollback: `uefi/tpc_probes/README.md`.

---

## J3 DisplayPort 1.4 (IFPE) — BOM, pinout, verified 2560×1440 @ 200/245 Hz

J3 is the 20-pin DP-E footprint on the **TOP** side near the IO bracket (between J6 HDMI and J4); almost all passives/transistors are on the **BOTTOM**. Full reference: `hardware/J3_BOM.md`.

### What to solder for J3 DP

| Ref | Value / part | Side | Function |
|---|---|---|---|
| **R1368** | **1.00 kΩ 0402** (2× 2 kΩ parallel works) | BOTTOM | `IFPEF_RSET` (G1.BK24) → GND — **critical IFPE PHY bias** (analog of R1365 for J6) |
| **J3** | `CON_DP_020_SMT_RA_F_B` 20-pin DP SMT right-angle | TOP | DisplayPort connector |
| **C47, C46, C41, C40, C39, C38, C36, C35** | 0.1 µF 0402 X7R | TOP | 8× lane AC-coupling caps |
| **C2109, C2111** | 0.1 µF 0402 | BOTTOM | AUX AC-coupling caps |
| **Q853** | **2N7002DW** dual N-MOS SC70-6 | BOTTOM | AUX pass between GPU AUX and C2109/C2111. **Mandatory** — was unpopulated from factory on our CMP; without it DP is not detected. Pinout: 1=`IFPE_AUX_GPU*`, 2=`DP_AUX_PROT`, 3=`IFPE_AUX_RQ`, 4=`IFPE_AUX_GPU`, 5=`DP_AUX_PROT`, 6=`IFPE_AUX_RQ*` |
| **Q861** | MMBT3904 NPN SOT-323 (1=B, 2=E, 3=C) | BOTTOM | HPD level shift / inverter |
| **D822, D823** | BESD0P2RF-02LRH DFN1006 (polarity-free) | BOTTOM | AUX ESD |
| **R1632** | 0 Ω 0603 | BOTTOM | HPD series link (`J3.18` → `R1641`) |
| **R1640** | 100 kΩ 0402 | BOTTOM | HPD base pulldown |
| **R1641** | 100 kΩ 0402 | BOTTOM | HPD series to Q861 base — **present on CMP** |
| **R1646** | 10 kΩ 0402 | BOTTOM | HPD collector pull-up to `1V8_AON` (GPIO18) |
| **C2110, C2123** | 180–220 pF 0402 | BOTTOM | HPD filter caps |
| **R1619, R1608** | 100 kΩ 0402 | BOTTOM | GPU-side AUX pulldowns (present on test unit) |
| **R1636, R1639** | 100 kΩ 0402 | BOTTOM | `IFPE_AUX_CON` → GND; `IFPE_AUX_CON*` → `DP_PWR2` bias |
| **C2120** | 0.1 µF 0402 | BOTTOM | `DP_PWR2` decoupling |
| **Q858 + R1629, R1642, R1631, C2054, C2095** | dual N-MOS SC70-6 + 10 kΩ / 10 nF | BOTTOM | `DP_AUX_PROT` gate network — present on test unit (verify; Q858 required) |
| **R1584, R1599, R1557, R1541, R3999, C2050**; **Q843, Q844** | 10 kΩ, 1 MΩ, 3× 100 kΩ, 10 nF; 2× MMBT3904 | BOTTOM | CONFIG1 → `IFPE_MODE` chain: only drives Q856/Q857 gates; optional for native DP (needed only with Q856/Q857 for DP++) |

**Optional / not needed for a native DP monitor (absent on our test unit, DP works):**
- **Q856, Q857** (2N7002DW): AUX bypass switches **across** C2109/C2111 for DP++ / passive HDMI adapters only; with a native DP monitor they are OFF.
- **U5** (SOT23-5 load switch 3V3 → `DP_PWR2`, EN=`PS_DP_PWR_EN_2`): supplies pin 20 `DP_PWR2` / R1639 bias; not required for a standard passive DP cable.
- **R1601** 5.1 MΩ: CEC pulldown, unused.

### J3 pinout

| Pin | Signal | Pin | Signal |
|---:|---|---:|---|
| 1 | Lane 0+ (`C47`) | 11 | GND |
| 2 | GND | 12 | Lane 3− (`C35`) |
| 3 | Lane 0− (`C46`) | 13 | CONFIG1 (`DPE_MODE_C`, R1584 / R1599 1 MΩ→GND) |
| 4 | Lane 1+ (`C41`) | 14 | CONFIG2 / CEC (`R1601` optional) |
| 5 | GND | 15 | AUX CH+ (`C2109`, Q853 via C2109, D822, R1636→GND) |
| 6 | Lane 1− (`C40`) | 16 | GND |
| 7 | Lane 2+ (`C39`) | 17 | AUX CH− (`C2111`, Q853 via C2111, D823, R1639→DP_PWR2) |
| 8 | GND | 18 | HPD (`R1632` → R1641 → Q861 base) |
| 9 | Lane 2− (`C38`) | 19 | GND |
| 10 | Lane 3+ (`C36`) | 20 | DP_PWR (`C2120`, optional U5) |
| — | — | 21–26 | Shell / GND |

Lane capacitor mapping: `C47` → J3.1, `C46` → J3.3, `C41` → J3.4, `C40` → J3.6, `C39` → J3.7, `C38` → J3.9, `C36` → J3.10, `C35` → J3.12 (other side of each cap goes to the matching GPU IFPE ball `BN26/BP26/BU26/BT26/BR24/BT24/BU23/BT23`).

### Software for J3 DP

- UEFI **HS56** (no UEFI change needed for DP; UPHY `0x611754` is untouched by UEFI and defaults to DP `0xA0000000`; J3 route `0x612508 = 0x801` → SOR0).
- VBIOS override v2 already includes J3 DP DCB/Connector/GPIO18/AUX4/HBR3 ×4 tables — no v3 needed.
- Windows: `win_step5b_replay.py --execute` is required every boot; `display_profile.txt = DP` makes `display_auto_start.ps1` run `win_uphy_dp_switch.py` (`0x611754 = 0xA2000000`). For J6 HDMI set `display_profile.txt = HDMI` (`0xA2000001`). Detailed evidence: `logs/DP_UNLOCK_20261230.md`.

---

## Hardware modifications (J6 HDMI)

(For J3 DisplayPort hardware, BOM and wiring see the section above and `hardware/J3_BOM.md`.)

Schematic reference: PG150 (`boardview2080ti/PG150C03.cad`). J6 is HDMI on **IFPC link A** (GPU `IFPC_TXC/TXD0/1/2` → `C2080–C2087` → `R1591–R1598` / `R1621–R1628` → J6). J3 is DP on **IFPE link A** (not populated in this milestone).

### Critical: R1365 — missing PHY bias resistor

The CMP PCB leaves **R1365 (`IFPC_RSET`, G1.BK27 ↔ GND, 1.00 kΩ 0402, bottom side)** unpopulated. Without it the IFPC TMDS/DP PHY receives no bias current and **no TMDS output is possible**, even when SOR1/HEAD0/HDMI registers look completely correct.

- Fix: populate **R1365 = 1 kΩ 0402**.
- Temporary equivalent used here: **two 2 kΩ 0402 resistors in parallel = 1.0 kΩ**.
- Related PHY bias resistors for later: **R1368** (`IFPEF_RSET`) for J3 DP, **R1367** (`IFPAB_RSET`) for another PHY.

### J6 BOM populated

- **J6** HDMI connector (replaced with a known-good connector).
- **TMDS:** `C2080–C2087` 0.1 µF; `R1591–R1598` 510 Ω; `LB805–LB812` BLM15AG601SN1D; `R1621–R1628` 0 Ω solder bridges in the tested build (works at 2560×1440 @ 144 Hz; **5.6 Ω** is the BOM value for extra margin at higher rates).
- **Q851** 2N7002 SOT-23: gate=`NV3V3`, source=`GND`, drain=`HDMI_PD_1` (pulls the 499/510 Ω pulldown rail to GND). **Q851 is N-MOS, not P-MOS.**
- **HPD:** `Q860` 2N7002, `R1644` 10 kΩ to `1V8_AON`, `R1647/R1648` 100 kΩ, `R1634` 0 Ω, `C2114/C2122` 180 pF (reference 220 pF).
- **DDC:** `Q839/Q840` 2N7002DW; `D816/D817` BESD0P2RF-02LRH (bidirectional ESD, orientation irrelevant); `R1582/R1583` 2 kΩ to DDC_5V; `R1589/R1590` 100 kΩ; `C2046/C2055` 0.1 µF; `C2054/C2056` 10 nF; `R1566` 10 kΩ + `R4030` 100 kΩ; `R1543/R1526` 10 kΩ; `C2121` 100 pF.
- **Do NOT populate:** `Q841`, `R1520`, `R1546` — these sit on the GPU AUX/strap pins through the `DP_AUX_PROT` path. With `Q841` + `R1543/R1526` populated, the GPU AUX pins are pulled toward 3.3 V during boot and the **VBIOS does not run** (`GFW=0xBADF5108`, Windows Code 43). Removing `Q841`, `R1520`, `R1546` fixed boot; Q841 is AUX protection for the IFPC DP path, not required for HDMI TMDS.
- Also DNP: `Q845`, `Q852`, `R1575`, `R1605`, `R1559`, `R1524`, `R1536`, `R1533`, `R1525`, `R1390`, `R4019`, `R1618`, `U819`, `U820`.
- Keep `R1644` and `Q860` for HPD.

---

## Software chain

### 0. UEFI: HS56 slim — stable 56 SM / experimental 58 SM (`uefi/hs56/`)

HS56 is the current main payload. It is the HS54 stack (display bring-up for both **J6 HDMI** and **J3 DisplayPort**, `0x8A15C = 0xF` HDA/USB/UCSI, dynamic BAR relay, RT-core shadow `0x21168 = 1`) **slimmed** and extended with a volatile **media-codec unlock**:

- **Slim:** unused blobs, VBIOS dump path and `probe_preload` removed; 64 KB buffered log, ConOut disabled; `--gc-sections`. Size drops from 1,742,266 B to **624,673 B** (stable) / **625,147 B** (experimental), ~2.8× smaller. Because slimming removed most per-line delays, a GSP race surfaced (SEC2 booter read `CPUCTL = 0x00000000` instead of halted `0x10`); fixed with a poll of `0x00110100 & 0x10` up to 2 s before the booter (`[SLIM] GSP cpuctl wait i=99 val=00000010`).
- **Codecs (volatile shadows, `EN_SW_OVERRIDE = 1`):** NVDEC `0x21378`, `0x21458`, `0x215E0`, `0x21824` → status `0x21C24` `7→6`; NVENC `0x21414`, `0x2145C`, `0x215DC`, `0x21968` → status `0x21D68` `3→2`; NVJPG `0x21370`, `0x21488`, `0x215BC`, `0x2180C` → status `0x21C0C = 1`. Verified with `ffmpeg` (`h264_nvenc`, `hevc_nvenc`, `h264_cuvid`, `hevc_cuvid` rc=0; `nvidia-smi` encoder 5 % / decoder 4 %). No fuse/OTP/SPI writes.
- **DP support:** the UEFI payload does not touch `UPHY_CFG_CTRL (0x611754)`; J3 route `0x612508 = 0x801` (IFPE link A → SOR0) is the default, and VBIOS override v2 supplies the J3 DP DCB/Connector/AUX4/HBR3 ×4 tables. Output selection is done in Windows via `C:\TEST\display_profile.txt` (`DP` default / `HDMI` / `DP_ONCE`) — verified 2560×1440 @ 200 Hz native and 245 Hz OC.
- **Experimental 58 SM (optional):** the TPC01 block (GPC2 TPC5: `0x21768`, `0x215F4`, `0x21840` bit 5 → 0, status `0x21C40` → 0) adds +2 SM. Clean in CUDA/Vulkan/DXR/visual tests on the test unit, but it depends on fused-off silicon — **use at your own risk**.

Prebuilt:

- `uefi/hs56/50HXUNLK_HS56.EFI` — **stable 56 SM**, 624,673 B, SHA256 `0D4AEC0663CDA1B089B9688D8C437220A17F862E1BC872DCD322728D29EDAA9A` (**recommended**)
- `uefi/hs56/50HXUNLK_HS56_58SM.EFI` — **experimental 58 SM**, 625,147 B, SHA256 `6342F284192435029998A74448D7B1531869EEF3B0E6E07A53616F89E4F147E0`

Details: `uefi/hs56/README.md`, `logs/HS56_SLIM_CODECS_20261229.md`, `logs/DP_UNLOCK_20261230.md`, `hardware/J3_BOM.md`, `logs/hs56_slim_58sm_log.txt`.

### 0b. UEFI: HS57 — GPC4 two-pass PCIe FLR unlock (68 SM, experimental, `uefi/hs57/`)

HS57 = HS56 slim stack + volatile two-pass PCIe FLR topology unlock:

- **Pass 1:** V67 PLM gates + Row-0/1 re-sense + `EN_SW_OVERRIDE=1`; clear GPC4 whole-GPC (`0x21350/0x215C4/0x2122C` bit4, `0x2181C`), PES0/1/2 (`0x21690/94/98` bits 12–14, `0x219CC`), TPC bits of clean TPCs (`0x21770/0x214C4`, `0x21848`), plus GPC2 TPC5 (`0x21768/0x215F4/0x21840` bit5).
- **PCIe FLR:** direct CF8/CFC walk to PCIe cap `0x78`, Device Control bit 15 (DEVCAP `0x112c8de1`, FLR bit28=1); save/restore config BARs/command. FLR keeps `EN_SW_OVERRIDE=1` and shadows, clears `FEAT_PLM`, and re-runs GPU DevInit → `GR_TOPO 0x409604 = 0x0A050006` (6 GPCs), `RING_ENUM_GPC 0x120078 = 6`.
- **Pass 2:** GFW kill → FWSEC/Booter → Row-0 sense (snapshot includes GPC4 shadows) → restore → `hs49_step5b` → gates close → audio relay → chainload Windows.

Tested on the unit: **68 SM** with GPC4 TPC0,1,3,4,5 + GPC2 TPC01 (TPC2 defective, excluded). All single/cumulative variants (58/60/62/64/66 SM) are in `uefi/hs57/experimental/`; `50HXUNLK_HS57_68SM.EFI` SHA256 `613254ABF0B9099E92E0FDD9D9587E799E9686B31DB619DFA96B671F5D1DC5C9`. Details: `uefi/hs57/README.md`, `logs/GPC4_FLR_UNLOCK_20261231.md`.

### 0c. UEFI: HS58 — 68 SM + persistent PCIe Gen3 capability (current main, `uefi/hs58/`)

HS58 is HS57 68 SM plus the Gen3 capability fix. In Pass 2 after the PCIe FLR, `EN_SW_OVERRIDE=1` is forced to 0, Row-0 is re-sensed to clear the silicon `DISABLE_SW_OVERRIDE` latch, all 960 fuse shadows are restored from a snapshot taken **before** `EN=0` (so GPC4/PES/TPC/RT/codec shadows survive), and Gen3 policy is applied without an EFI `TLS=3` write. The two Row-0 keys `0x21324=4` / `0x215A8=1` are attempted for HS46 parity (`[HS58] ROW0_KEYS`); readback is `0/0` on the test card — they don't stick but do no harm.

Verified live state in Windows: GPU `CAP=00453d03`, `CAP2=0e`, `CTL2=0003`; root `CAP=0261ad03`, `CTL2=0043`; `8841C=20b48d00`, `8C1C0=00130036`, `8C2C0=060731b2`, `8872C=0`, `21250/2157C/21580=0`; device Code 0, 68 SM, DP 200 Hz. After RM `SET_PCIE_SPEED(2→3)` in P8: GPU-Z `PCIe x16 3.0 @ x16 3.0`; direct PCIe config under load GPU `CAP=00454d03`, `CTL2=0003`, `STA=1103`, `STA2=001f`; root `CAP=0261ad03`, `CTL2=0043`, `STA=d103`, `STA2=001e`.

Prebuilt: `uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI` — 628,818 B, SHA256 `200E2BA3ABDE5611E436CBB5A2AEEEEE0D1366A830E3AD43F2A9CFA4D60EA8A7`. Details: `uefi/hs58/README.md`, `logs/PCIE_GEN3_UNLOCK_20261231.md`.

### 1. UEFI: HS54 = HS53 + volatile RT-core unlock (`uefi/hs54/`, historical — included in HS56)

Based on the 40HX/CMP unlocker work, extended with 7 gates and TU102 display bring-up:

- 7-gate payload opens:
  - `DEBUGCTRL_PLM 0x0210E0`
  - `FLOORSWEEP_PLM 0x0210DC`
  - `XVE_B_PLM 0x088AB4`
  - `XP3G_PLM0 0x08E1B0`
  - `PMGR_E5C4_PLM 0x00E5C4`
  - `PMGR_E2B0_PLM 0x00E2B0`
  - `PMGR_E2B4_PLM 0x00E2B4`
- PMGR values (TU102 FE/EVGA): `0xE5C8=1`, `0xE2E0=E2E4=0xFFFF0000`, `0x118FB8=0`, `0x118FBC=0`.
- Clears display/Gen3 shadows, sets `EN_SW_OVERRIDE=1`, restores security shadows, closes `DEBUGCTRL`.
- DispPLL init (`0x137270=0x8710000E`, `0x137180`, `E9C0..CC`, `E900..0C`, `EBC4`, `E940..4C`, `E9A0`, `EAC4`, `EAC0`, `EB80..98`, `E8C0=0x10`) with TU102 FE/EVGA values and CMP fallback; polls `0xE8D0 & 0x10` → lock.
- Mirrors `SW_SYS_CAP` and releases VGA claim `0x6254E8`.
- UPHY: temporarily clears `0x211A4` (`FUSE_OPT_SEC_UPHY_WR_SECURE`), `0x61171C=0x7F`, writes 66-word TU102 FE/EVGA UPHY sequence to `0x611750`, commits bit30, restores `0x211A4`.
- Closes all 7 gates (canonical closed values) and chainloads Windows.
- **HS54 RT step (before hs49_step5b, while gates open):** writes `0x21168 = 1` (`OPT_SM_TTU_EN` fuse shadow) and logs `RT_TTU_EN old=... new=... EN=...`; volatile, no fuse writes.
- **HS53/HS54 audio step (before chainload):** writes `0x8A15C = 0xF` (exposes fn1 HDA `10de:10f7`, fn2 USB `10de:1ad6`, fn3 UCSI `10de:1ad7`; fn0 header `0x80`); builds an occupied-range list from the UEFI memory map (`GetMemoryMap`) and PCI buses 0..31 (bridge windows + endpoint BARs); finds the GPU root port by matching bridge secondary bus == GPU bus; picks a free 32 MiB window below 4 GiB (top-down from `0xFA000000`, 16 MiB steps) and writes: root-port `0x20` = window, fn0 BAR0 `0x10` = hole, fn1 BAR0 `0x10` = hole+16 MiB, fn1 command `0x04` = `0x00000006`. Two-pass MMAP handling (pass 1 includes `EfiMemoryMappedIO` entries as occupied; pass 2 ignores them if needed). On the test board: `PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0`, `HOLE=f3000000`, `ROOT_MEM old=f6f0f600 new=f4f0f300`, `fn0_bar0=f3000000 fn1_bar0=f4000000`.

Prebuilt: `uefi/hs54/50HXUNLK_HS54.EFI` (SHA256 `2572D90A7340DA973F8147B3DE7C47E9E41A14093231D59057AF952802F05EC9`). Previous revisions: `uefi/hs53/50HXUNLK_HS53.EFI` (dynamic audio relay, SHA256 `378A36A3C36C2CE2044EB426BC3F19F926DD46E803DCD42C637C8B247B2B9163`), `uefi/hs52/50HXUNLK_HS52.EFI` (hardcoded E6000000/E7000000, SHA256 `11D66D20C4A69EEBB8BECDDD24A7C1782671DA185491C9C3D8ECA2149F68D5E8`) and `uefi/hs51/50HXUNLK_HS51.EFI` (display only, SHA256 `AEA68A0A9111502EB5D7A27568FB66613CE660F33D4FF5DB5B7176C1321537F8`).

### 2. VBIOS override (`vbios/`)

Original CMP VBIOS stays in SPI. The driver is given a software override via registry `vbios` (`REG_BINARY`):

- Payload: `vbios/cmp50hx_vbios_override_v2.bin`, 328 704 bytes (`0x50400`, active bank only: `1.bin[0x28600:0x78A00]`), SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`.
- Patcher: `vbios/patch_vbios_cmp50hx_v2.py` (validates hashes, sums, writes 135 patches / 355 changed bytes into the override bank).
- v2 fixes critical v1 bugs:
  - TMDS table `SOR_PLL4` writes for all 4 PLL bands: data offset was shifted by one byte in v1, clearing PLL enable bit 27; v2 matches FE/EVGA (`0x58000500 / 0x48000500 / 0x38000500 / 0x38000500`).
  - TMDS header max clock `0x5258`: `0x57E4` (225 MHz) → `0xEA60` (600 MHz).
- Tables include `J6 HDMI` (DCB[0] `or=2`, i2c=5, connector 1, HPD GPIO27) and `J3 DP` (DCB[1] `or=4`, i2c=7, connector 2, HPD GPIO18), GPIO functions, BIT `T/U/d`, display scripts, TMDS PLL/SEQ, DP PADCTL/LEVELS, Clock Domain/Programming, P-State 3.5.

### 3. Windows registry (`windows/apply_vbios_override_stageA2_test.ps1`)

Target key: `HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003` (active CMP instance, `SUBSYS_155410DE`).

- `vbios` = v2 override binary
- `AdapterType=1`, `EnableMsHybrid=0`, `EnableGpuFirmware=1` (keep GSP mode)
- `RMDisableOptimalPowerForPadlinkPll=1`
- `RMDisableDispClkDisablement=1`
- `RmDispLowPowerFeatures=0`
- `RmDispInitLatencyDispclkOptimization=0`
- `RMI2cValidatedPortMask=0x3FF`
- `RMI2cRevalidateDdcPortWAR=1`
- `RMEnableIMP=0`
- `RMDisableDispNotifyCfgCmd=1`
- `RmDisableDisplayMux=17`
- `RmDpuHdcpOffload=0`
- `RmDisableHdcp22=1`
- `RMHdcpOffload=0`

Do **not** set `RmDisableGsp=1` (BSOD 0x3B) or `RmDisableGspLoad=1` with GSP mode.

On the test unit `RmDisableHdcp22` was removed from key `0003` to unblock HDCP 2.2 (backup kept); display, HDMI audio and codecs were unaffected. Protected DRM playback has not been verified.

`windows/rollback_vbios_override_test.ps1` removes the test keys and restores baseline.

### 4. Post-boot Step-5B replay + display profile switch (DP / HDMI)

Full GSP-RM (driver 621.47, GSP 620.85.01) resets the display power state during Windows driver init: EFI locks `E8C0=0x10 / E8D0=0x10`, but after Windows `E8C0=0x00 / E8D0=0x01`, so no display output despite configured SOR/HEAD (the same applies to J3 DisplayPort — replay is required for both outputs).

After each Windows boot, run (elevated):

```powershell
python C:\TEST\win_step5b_replay.py --execute
```

This repeats the Step-5B sequence from Windows via ThrottleStop/WinRing0 MMIO:
- PMGR safe registers,
- DispPLL init + poll `0xE8D0 & 0x10` → `lock=1`,
- mirrors + VGA claim release,
- temporarily clears `0x211A4`, writes 66 UPHY words, commits, restores fuse.

Then apply the desired display profile:

```powershell
python C:\TEST\win_uphy_dp_switch.py     # J3 DisplayPort: 0x611754 -> 0xA2000000 (PADLINK_F = DP)
python C:\TEST\win_uphy_hdmi_switch.py   # J6 HDMI:       0x611754 -> 0xA2000001 (PADLINK_F = HDMI)
```

For J3 DP the script writes `(old & 0xFCFFFFFE) | 0x02000000` → `0xA2000000` (matches the FE VBIOS rec4 script); for J6 HDMI `(old & 0xFCFFFFFF) | 0x02000001` → `0xA2000001`.

For **J3 DisplayPort** keep `C:\TEST\display_profile.txt = DP` (default in this repo): `win_uphy_dp_switch.py` writes `0x611754 = 0xA2000000`; J3 route `0x612508 = 0x00000801` (IFPE link A → SOR0) is the default and VBIOS override v2 already contains the J3 DP tables. `display_auto_start.ps1` runs replay + profile switch automatically at Windows startup. For a one-shot DP test set `DP_ONCE` (auto-reverts to `HDMI`); to return to J6 HDMI set `HDMI`.

Resulting state (J6 HDMI profile):

- `0xE8C0 = 0x10`, `0xE8D0 = 0x11` (lock bit4=1)
- `0x612408 = 0x00000F02` (IFPC link A → SOR1)
- SOR1: `PWR=1`, `TEST=0x00800600` (HEAD0 awake), `PLL0=0x05050000`, `PLL2=0x00020000`, `PLL4=0xB8000500`, `PADCTL130=0x00402600`, `PADCTL1B0=0x00C02600`
- HEAD0: `0x6165C0=0x41020038` (HDMI enable bit30=1), AVI/VSI/ACR/GCP active, raster counters running
- R1365 = 1 kΩ (`IFPC_RSET`)

For **J3 DisplayPort profile**: `0x611754 = 0xA2000000`; route `0x612508 = 0x00000801` (IFPE link A → SOR0); DP link training uses the VBIOS override v2 DP tables; verified 2560×1440 @ 200 Hz native and 245 Hz OC on KG277R (Windows enumerates KG277R on the NVIDIA adapter).

The replay is volatile: a reboot/driver reset restores `E8C0/E8D0` and the display does not come up by itself. On the test unit the `50HX Display Auto` task (replay + profile switch from `display_profile.txt`) and `50HX Gen2 Auto` task (`win_gen2_kick.py`) run automatically at each Windows start; without them, run the scripts manually. A persistent host-RM/driver patch remains future work (see `docs/`).

---

### 5. Post-boot PCIe Gen3 training (HS58 + `50HX Gen3 Auto`)

Windows driver init preserves Gen3 capability from HS58 but leaves the link at Gen1/Gen2 until the RM speed request runs in P8. `windows\win_gen3_auto.py` (called by `windows\gen3_auto_start.ps1` from scheduled task `50HX Gen3 Auto`, LogonTrigger +35 s, Interactive/Highest) opens `\\.\NvAdminDevice`, checks RM `GEN_INFO`, waits for `50HX Display Auto` to finish (in the wrapper), blanks the monitor(s) via DPMS and waits for `P8 + display_active=Disabled`, sends RM `NV2080_CTRL_CMD_BUS_SET_PCIE_SPEED (0x20801805)` speed 2, waits 6 s, sends speed 3 (retries up to 12× at 1 s), verifies `cur=Gen3 x16`, wakes the monitor and sets 2560×1440 @ 200 Hz via `set_refresh.ps1 -Hz 200`. `50HX Gen2 Auto` stays Disabled. iGPU must be connected at boot (GPU needs to be in P8; otherwise RM returns 0x56). Do not force P8 via NVAPI with active display (BSOD 0x7e on test unit). Full evidence: `logs/PCIE_GEN3_UNLOCK_20261231.md`.

## Reproducing from scratch (summary)

1. Populate J6 HDMI per `hardware/J6_BOM.md` (solder **R1365 = 1 kΩ**; remove/do not install `Q841`, `R1520`, `R1546`; keep `R1644`) and/or J3 DP per `hardware/J3_BOM.md` (solder **R1368 = 1 kΩ**, J3 connector, 8 lane caps, **Q853 mandatory**, AUX/HPD parts).
2. Deploy **HS58** (`uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI`) as `\EFI\50HX\50HXUNLK.EFI` for 68 SM + Gen3 (or stable `uefi/hs56/50HXUNLK_HS56.EFI` for 56 SM without GPC4/Gen3; older experimental `uefi/hs57/50HXUNLK_HS57_68SM.EFI` = 68 SM without the Gen3 fix). On Linux, `sudo bash uefi/hs58/install-linux.sh` copies it and creates/updates the `50HX Unlock` boot entry (Secure Boot: sign with `sign-efi.sh` and pass `--efi`).
3. Apply the `vbios` override + JSON keys from `windows/apply_vbios_override_stageA2_test.ps1 -Execute` (cold boot).
4. Run `python C:\TEST\win_step5b_replay.py --execute`; set `C:\TEST\display_profile.txt` to `DP` (J3) or `HDMI` (J6) and run `win_uphy_dp_switch.py` / `win_uphy_hdmi_switch.py` (or let `50HX Display Auto` do both at Windows startup).
5. Connect KG277R to J3 DP (select 2560×1440 @ 200 Hz native; enable OC 245 Hz in the monitor OSD) or to J6 HDMI (2560×1440 @ 144 Hz). With HS56 you also get the **KG277R (NVIDIA High Definition Audio)** playback endpoint (HDMI mode), RT cores (DX12 FL 12_2 / Vulkan RT), and NVENC/NVDEC/NVJPG codecs; the experimental 58 SM build adds +2 SM.
6. For **HS58 Gen3 + 200 Hz auto:** keep BIOS PCIe slot = **Gen3**, keep the **Intel iGPU connected at boot**, disable `50HX Gen2 Auto`, copy the Gen3 Windows scripts to `C:\TEST` and run `register_gen3_task.ps1`; cold boot should end with Gen3 x16 + 2560×1440 @ 200 Hz automatically. Details: `logs/PCIE_GEN3_UNLOCK_20261231.md`.

---

## Proof / Gallery

### GPC4 unlocked — 68 SM / 4352 CUDA cores (GPU-Z + Bright Memory RT)

![Windows 11 advanced display settings + GPU-Z — KG277R on NVIDIA GeForce RTX 2080 Ti (CMP 50HX) at 2560×1440 @ 200 Hz; GPU-Z shows 4352 Unified shaders (68 SM × 64), 80/272 ROPs/TMUs, PCIe x16 2.0, DirectX 12 (12_2), Ray Tracing, 10018 MB GDDR6](media/windows_1440p200_dp_nvidia_68sm_gpuz.png)

![Bright Memory: Infinite RTX benchmark on CMP 50HX with HS57 68 SM — 62 FPS at 2560×1440, RTX Quality High, DLSS Performance](media/bright_memory_68sm_1440p_rtx_high_62fps.png)

*HS57 68 SM proof: GPU-Z reports **4352 Unified shaders** (68 SM × 64 = RTX 2080 Ti-level) with Ray Tracing enabled and PCIe x16 2.0; Bright Memory: Infinite RTX benchmark completed to the results screen at **62 FPS** (2560×1440, RTX High, DLSS Performance) at 68 SM without crash/TDR. CSV frame samples: 4296 s, avg 66.8, median 64.1, p1 38.0 FPS (`logs/BMI_BenchMark_Score_2026-12-31_68sm.csv`). Details: `logs/GPC4_FLR_UNLOCK_20261231.md`. **Note:** on the i5-6500 test system the CPU still bottlenecks the card at 68 SM, but the test already feels noticeably better than on earlier 56/58 SM builds.*

### DisplayPort (J3): KG277R on NVIDIA CMP 50HX, 2560×1440 @ 200 Hz native / 245 Hz OC

![Windows 11 advanced display settings — KG277R on NVIDIA GeForce RTX 2080 Ti (CMP 50HX) at 2560×1440 @ 200 Hz, 8-bit RGB; Device Manager shows KG277R (NVIDIA High Definition Audio); GPU-Z shows TU102, PCIe x16 2.0 @ x16 2.0, DirectX 12 (12_2), Ray Tracing, 3712 shaders (58 SM experimental HS56 build)](media/windows_1440p200_dp_nvidia_kg277r.png)

![Windows 11 advanced display settings and GPU-Z — KG277R on NVIDIA adapter at 2560×1440 @ 200 Hz, PCIe x16 2.0, DirectX 12 (12_2), Ray Tracing](media/windows_1440p200_dp_nvidia_gpuz.png)

*J3 DisplayPort proof: Windows enumerates KG277R on the NVIDIA adapter (`DISPLAY\TTR91E8\...`, parent `PCI\VEN_10DE&DEV_1E09`), `display_active = Enabled`, desktop and active signal **2560×1440 @ 200 Hz (8-bit RGB)**; 245 Hz (monitor OC) also verified. GPU-Z on the experimental 58 SM HS56 build shows 3712 shaders (58 × 64), PCIe x16 2.0, DirectX 12 (12_2) with Ray Tracing enabled. Details: `logs/DP_UNLOCK_20261230.md`.*

### Windows: KG277R on NVIDIA CMP 50HX, 2560×1440 @ 144 Hz

![Windows 11 display settings — KG277R on NVIDIA RTX 2080 Ti (CMP 50HX), 2560×1440 @ 144 Hz](media/windows_1440p144_nvidia_proof.png)

*Windows display settings: KG277R on display 2 / NVIDIA GeForce RTX 2080 Ti (CMP 50HX), 2560×1440, 144 Hz, 8-bit RGB. Device Manager shows the NVIDIA adapter without errors; GPU-Z reports TU102, 10 GB GDDR6, 320-bit, driver 621.47.*

### NVIDIA App (621.47): card and display recognized

<table>
<tr>
<td><img src="media/nvidia_app_system_cmp50hx_kg277r_1440p144.png" width="420" alt="NVIDIA App — My System: NVIDIA CMP 50HX, KG277R 2560x1440 recommended | 144 Hz | max (32-bit)"></td>
<td><img src="media/nvidia_app_displays_hdmi_kg277r_1440p144.png" width="420" alt="NVIDIA App — Displays: 1 display, KG277R, connector HDMI — HDTV, 2560x1440 recommended, 144 Hz, primary"></td>
</tr>
<tr>
<td><img src="media/nvidia_app_performance_cmp50hx.png" width="420" alt="NVIDIA App — Performance: 1875 MHz, 90 W, 50 °C, 1.043 V, 7000 MHz memory, 1496 RPM fan"></td>
<td><img src="media/nvidia_app_graphics_cmp50hx.png" width="420" alt="NVIDIA App — Graphics: preferred GPU for applications = NVIDIA CMP 50HX"></td>
</tr>
<tr>
<td><img src="media/nvidia_app_video.png" width="420" alt="NVIDIA App — Video: RTX Video Super Resolution and HDR"></td>
<td><img src="media/nvidia_app_advanced.png" width="420" alt="NVIDIA App — System > Advanced: debug mode and GPU performance counters"></td>
</tr>
</table>

*NVIDIA App 621.47 (Russian UI) on Windows 11: My System lists the card as **NVIDIA CMP 50HX** with **KG277R — 2560×1440 (recommended) | 144 Hz | max (32-bit)**; Displays shows 1 display, connector **HDMI — HDTV**, 2560×1440 @ 144 Hz, primary. Performance tab: 1875 MHz core, 90 W, 50 °C, 1.043 V, 7000 MHz memory, 1496 RPM fan. Graphics tab: preferred GPU for applications = NVIDIA CMP 50HX.*

### What NVIDIA App exposes on this CMP 50HX — and what we honestly don't know

> **Honest caveat (read this first):** we did **not** capture NVIDIA App on the **unmodified** CMP 50HX (stock VBIOS, no J6 + R1365 hardware, no VBIOS override/driver patch) before the mod — the author simply forgot to take that screenshot. So we **cannot know for certain** which of the items below are unlocked *by the modification* and which would have been present (or absent) on a stock CMP 50HX in NVIDIA App. This is a dated observation of the modified card compared with what NVIDIA normally allows on a CMP-class (non-GeForce) product — not a controlled A/B test.

**Observed as available** (NVIDIA App 621.47, Windows 11 22631, 2026-12-28; the card is still named `NVIDIA CMP 50HX`):
- **Displays tab** — the single display is recognized as **KG277R**, connector **HDMI — HDTV**, 2560×1440 @ 144 Hz primary, with active scaling (aspect ratio / device scaling: display) and color (accurate color mode) controls. A stock CMP has no display pipeline at all.
- **Video tab** — **RTX Video Super Resolution** and **HDR** controls are present and editable (GeForce RTX features).
- **Graphics tab** — **DLSS Override** (model presets and Super Resolution preset) selectable; **DSR factors**; **RTX Dynamic Vibrance**; **Image Scaling (NIS)**; Max Frame Rate; Low Latency Mode; Shader Cache; Vulkan/OpenGL present method; CUDA sysmem fallback; Power management; V-Sync.
- **Performance tab** — **Automatic Tuning (auto-OC / OC scanner)** toggle, GPU/memory offset line, **Max Voltage** and **Max Power** limit sliders, fan target dropdown. NVIDIA normally does not offer OC/auto-tuning on CMP mining SKUs.
- **Preferred GPU for applications = NVIDIA CMP 50HX** — an Optimus-style selector that appears because the Intel iGPU is present (listed under "Other adapters: Displays not connected").
- **Advanced tab** — Debug Mode and GPU performance counters access (admin-only).
- Driver is reported as **Game Ready 621.47** with no incompatibility warning.

**Still greyed / unavailable in the app (a UI feature gate — not proof that the hardware can't do it):**
- **G-SYNC: Unavailable** / **Surround: Unavailable** — single display, HDMI path, KG277R is not G-SYNC-certified (its adaptive sync is DP-side).
- **DLSS Override — Frame Generation** greyed — NVIDIA markets Frame Generation as RTX 40 series and newer (optical-flow accelerator); we did not test whether it can be forced on this card.
- **Smooth Motion** greyed — NVIDIA markets Smooth Motion as RTX 40/50 series; the exact gating reason on this card was not tested.
- **RTX HDR** greyed — most likely because HDR is off in Windows and the display is in SDR; Turing itself supports RTX HDR. Enabling HDR may unlock it, but HDMI 2.0b cannot carry 2560×1440 @ 144 Hz 10-bit RGB (would need 120 Hz or 4:2:2).

Note that a greyed-out control is an NVIDIA App/driver feature gate, not a hardware verdict: this card already exposes plenty of features (DLSS overrides, RTX Video Super Resolution, DSR, auto-tuning) that a stock CMP normally would not show, and several greyed items may simply be gated by GPU generation in the app.

**Not covered by these screenshots (unverified):** the Alt+Z overlay (ShadowPlay / Instant Replay / game filters / Ansel), NVIDIA Broadcast, driver update check, and per-game optimal settings.

### Dead TPC DXR comparison (58 SM clean vs 60 SM with TPC02)

![2K DXR visual test crop: left = clean 58 SM (TPC01), right = 60 SM (TPC01+TPC02) with magenta miss tiles](media/tpc_visual_crop_58_vs_60.png)

*`tools/rt_visual` 2560×1440 DXR `TraceRay` test. Left: TPC01 only (58 SM) — 0 missing pixels. Right: TPC01 + TPC02 (60 SM) — ~3.9 % pixels return miss; in this test misses are painted magenta (games would show missing reflections/shadows instead). Full miss mask: `media/tpc_visual_diff_mask_60.png`.*

### Hardware photos

**Card front / cooler**

<p><img src="media/card_front.jpg" width="360" alt="CMP 50HX card front with triple-fan cooler"></p>

**PCB back side**

<p><img src="media/board_back.jpg" width="760" alt="CMP 50HX PCB back side"></p>

**Card installed in the PC, HDMI cable connected to J6**

<p><img src="media/installed_j6_hdmi.jpg" width="760" alt="CMP 50HX installed in the PC with HDMI cable in J6"></p>

**J6 HDMI on the IO bracket (card removed)**

<p><img src="media/io_bracket_j6.jpg" width="360" alt="CMP 50HX IO bracket with added J6 HDMI connector"></p>

---

## Evidence and logs
- `logs/PCIE_GEN3_UNLOCK_20261231.md` — PCIe Gen3 x16: HS58 changes, P8/iGPU condition, RM `SET_PCIE_SPEED(2→3)` sequence, 200 Hz restore, BSOD caution, cold-boot proof.
- `uefi/hs58/README.md`, `uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI` — HS58 source/build/EFI (SHA256 `200E2BA3…EA8A7`), 68 SM + Gen3 capability.
- `logs/hs58_boot_log.txt`, `logs/hs58_gen3_cold_boot_task_log.txt`, `logs/hs58_win_gen3_auto_log.txt`, `logs/hs58_gen3_under_load_watch.txt`, `logs/hs58_gen3_before_rm_snapshot.txt` — HS58 EFI log, automatic cold-boot task log, RM log, direct `LnkSta` under load (`1103`/`d103`) and pre-RM capability snapshot.
- `windows/win_gen3_auto.py`, `windows/nv_rm_gen3.py`, `windows/gen3_auto_start.ps1`, `windows/set_refresh.ps1`, `windows/register_gen3_task.ps1` — Gen3 training + 200 Hz restore scripts and task registration.

- `logs/hs56_slim_58sm_log.txt` — HS56 slim 58 SM boot log (`[SLIM] GSP cpuctl wait i=99 val=00000010`, `[HS54] RT_TTU_EN=1`, `[TPC01] EN=1`, `[HS56] CODEC POST` NVDEC `7→6` / NVENC `3→2` / NVJPG `1`, `[HS53] PASS=1`).
- `logs/HS56_SLIM_CODECS_20261229.md` — HS56 slim + codec unlock summary, register map, SHA256s, ffmpeg proof.
- `logs/DP_UNLOCK_20261230.md` — J3 DisplayPort bring-up: verified 2560×1440 @ 200/245 Hz, Q853 mandatory finding, software profile flow.
- `logs/GPC4_FLR_UNLOCK_20261231.md` — GPC4 two-pass PCIe FLR unlock: 56→68 SM, GR_TOPO 0x0A050006, per-TPC results (TPC2 defective), CUDA/DXR/Vulkan verification, first-status check (2026-12-31).
- `uefi/hs57/README.md`, `uefi/hs57/gen_variants.py` — HS57 source, build, single/cumulative GPC4 experimental EFIs and variant generator.
- `hardware/J3_BOM.md` — full J3 DP BOM, pinout, wiring, transistor pinouts and assembly notes.
- `windows/win_uphy_dp_switch.py`, `windows/display_auto_start.ps1`, `windows/display_profile.txt` — DP/HDMI display profile scripts.
- `logs/fresh_hs_log.txt` — HS51 log: 7 gates open/closed, PMGR `E5C8=1`, DispPLL lock in EFI, PDISP alive.
- `logs/hs54_rt_probe_log_20261229.txt` — HS54 RT unlock boot log (`[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`).
- `logs/RT_UNLOCK_STRESS_20261229.md` — RT unlock + verification evidence: public-status check, DXDIAG FL 12_2, D3D12/DXR caps and `DispatchRays` (2.097B rays, 5.20 G ray/s, 147 W), Vulkan RT extensions and ray-query stress (4.19B/167.8B rays, monitoring), driver restriction check.
- `logs/TPC_UNLOCK_EXPERIMENTS_20261229.md` — dead TPC/SM experiments: GPC2 TPC5 clean (+2 SM), GPC5 TPC1 DXR defect (+2 SM), GPC4 unreachable (GR/ring topology latched), 60 SM both-TPC results, real Bright Memory RT benchmark note.
- `uefi/tpc_probes/README.md` — TPC probe register map and generator scripts; `tools/rt_visual/`, `tools/dxr_map/`, `tools/cuda_check/` — visual DXR, per-pixel DXR map and CUDA correctness tests.
- `logs/hs53_audio_probe_log_20261229.txt` — HS53 dynamic relay boot log (`[HS53]` lines: `PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0`, `HOLE=f3000000`, `ROOT_MEM old=f6f0f600 new=f4f0f300`, `fn0_bar0=f3000000 fn1_bar0=f4000000`).
- `logs/hs52_audio_probe_log_20261229.txt` — earlier HS52 hardcoded relay boot log (`[AUDIO2]` lines: `0x8A15C=0xF`, `fn1=10f710de`, `root_mem=e7f0e600`, `fn0_bar0=e6000000`, `fn1_bar0=e7000000`).
- `logs/AUDIO_UNLOCK_20261229.md` — HDMI audio unlock summary and Windows device/endpoint evidence.
- `logs/win_step5b_replay_log.txt` — Windows replay: `DISPLL lock=1`, UPHY 66 words, `STEP5B_REPLAY_DONE`.
- `logs/win_pdisp_v2_read_fixed_log.txt` — register dump.
- `logs/win_hdmi_extra_probe_log.txt` — route `0x612408=0xF02`, SOR1/HEAD0/HDMI control/AVI/VSI/GCP.
- `logs/FINAL_PROOF_20261228.md` — final working state: 2560×1440@143 on NVIDIA, KG277R active on NVIDIA UID4352, PCIe x16.
- `docs/DISPLAY_DEEP_RESEARCH_20261228.md` — 22-section research log (driver RE, VBIOS tables, board, UPHY, CM40HX/Cyridd references).
- `docs/MINI_REPORT_TMDS.md` — TMDS debugging summary and R1365 discovery.

---

## What did NOT work / known pitfalls

- **Hardware VBIOS flash (tables-only hybrid)** via CH341A: flash verified (SHA `fc378254…`), but boot failed with `GFW=0xBADF5108` — later root-caused to the populated `Q841`/AUX strap path, not necessarily the VBIOS itself. Not needed for this working path; SPI remains stock.
- **Host-RM driver mode** (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`) with 621.47 needs a KernelDisplay patch; our first patch (`0F95C0→B00190` etc.) caused a NULL-pointer boot loop (`0x1E`); a corrected V2 exists (`windows/patch_nvlddmkm_hostrm.py` + signed test binary not included) but was not needed once replay worked.
- **`EnableGpuFirmware=0x12`** gave Code 43 on 621.47.
- **Q841 populated** causes boot failure (`GFW=0xBADF5108`, Code 43) because GPU AUX/strap pins are pulled through `Q841 → R1543/R1526` to 3.3 V.
- **Q851 expectation:** N-MOS pulls `HDMI_PD_1` to **GND**, not 3.3 V.

---

## Credits / prior work

This work builds on:

- [cat3399/cmp40hx-display-unlock](https://github.com/cat3399/cmp40hx-display-unlock) — CMP 40HX display unlock proof, 7-gate UEFI patch, registry override + RM keys.
- [Cyridd/cmpunlocker](https://github.com/Cyridd/cmpunlocker) — 7-gate PDISP payload format, host-RM/GSP profiles, issues #44/#50/#55.
- [Panchovix/nvidia-windows-vbios-vix-loader](https://github.com/Panchovix/nvidia-windows-vbios-vix-loader) — `vbios` override loader/verification.
- NVIDIA open-gpu-kernel-modules / nouveau register knowledge for TU102/SOR/HEAD/UPHY.

CMP 50HX (TU102) adaptation, J6 hardware bring-up, R1365 bias fix, VBIOS v2 override, Windows Step-5B replay: **He & worm shadow**, 2026-12-28; HS56 slim + RT/codecs: 2026-12-29; J3 DisplayPort 1.4 (2560×1440 @ 200/245 Hz) + Q853 fix: 2026-12-30; HS57 GPC4 two-pass PCIe FLR 68 SM: 2026-12-31. HS58 PCIe Gen3 x16 + 200 Hz auto-restore: 2026-12-31.

---

## Donate / Благотворительность

If this work helped you, donations are welcome. Full details in [`DONATE.md`](DONATE.md):

- **USDT TON:** `UQBj5ND0wIPFfTkq-xuo09KuSTye3PURbiiut5s-GTdr0-GE`
- **TRON (TRC20):** `TS92vPemewJacx63x9ruk8mG3wj67TVaC5`
- **Ethereum (ERC20):** `0xeE6aC38c70Af31A88F25C2b1f215C036275D672d`
- **BNB Smart Chain (BEP20):** `0xeE6aC38c70Af31A88F25C2b1f215C036275D672d`
- **Solana (SOL):** `5RTnqtF2MSn5LCsooP2R6Gi4pPgKWw6MbdpyL3PQF12u`
- **Сбербанк СБП / Озон СБП (другие банки сейчас не активны):** `79632177850`

---

## License

MIT (see `LICENSE`). UEFI source retains its upstream license (`uefi/hs56/LICENSE-40HX-UNLOCK`). NVIDIA VBIOS-derived data is provided for research/interoperability on personally owned hardware; no NVIDIA binary driver is included.
