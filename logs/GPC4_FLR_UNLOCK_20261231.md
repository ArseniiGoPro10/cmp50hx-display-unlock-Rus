# GPC4 two-pass PCIe FLR unlock — CMP 50HX 68 SM (2026-12-31)

## Result

Volatile, software-only unlock of the whole fused-off **GPC4** on CMP 50HX (TU102, `10de:1e09`) via a **two-pass PCIe FLR**:

- **56 → 68 SM** (4352 CUDA cores, 68 RT cores — RTX 2080 Ti-level for this die) using **GPC4 TPC0, TPC1, TPC3, TPC4, TPC5** + **GPC2 TPC5 (TPC01)**.
- Topology relatched: `GR_TOPO 0x409604: 0x0A050005 → 0x0A050006` (6 GPCs), `RING_ENUM_GPC 0x120078: 5 → 6`, `PTOP_FS_STATUS 0x22470: 0x3F → 0x1D`, GPC4 status `GPC=0 / PES=0 / TPC=0x04` (only defective TPC2 left disabled).
- Verified in Windows on the 68 SM boot (driver 621.47, 2560×1440 @ 200 Hz DP):
  - `cuda_check` ×2: INT32 mix, FP32 FMA chain, FP64 FMA chain, shared-memory reduction, atomicAdd — **bad=0**, burn OK.
  - `dxr_probe`: 64×64 = 4096/4096 hits; 104,857,600/104,857,600 hits (3.84 G ray/s); 2,097,152,000/2,097,152,000 hits, 0.3998 s, **5.25 G ray/s**.
  - `rt_stress` (Vulkan ray query): 524,288,000/524,288,000 hits (6.05 G ray/s); 2,516,582,400/2,516,582,400 hits, 0.300 s, **8.38 G ray/s**.
  - Display/DP 2560×1440@200 Hz, audio relay, RT cores and codecs all active; 52 °C / 96 W after tests.
- No fuse/OTP/SPI writes; fully volatile — cold power cycle restores factory 56 SM.

## Why earlier shadow-only attempts failed, and how FLR fixes it

With HS54/HS56 7-gate PLM + Row-0/1 re-sense + `EN_SW_OVERRIDE=1`, all GPC4 shadows are writable and statuses clear (`STATUS_OPT_GPC 0x21C1C → 0`, `STATUS_OPT_PES_GPC4 0x21DCC → 0`, `STATUS_OPT_TPC_GPC4 0x21C48 → 0`), but `GR_TOPO`/`RING_ENUM_GPC` remained 5 — the topology is latched once at reset/DevInit. Direct L3 writes to `GR_TOPO` and PRI ring commands were already shown ineffective (see `C:\TEST\GPC4_RESEARCH.md`).

**Two-pass FLR method (invented/applied for CMP 50HX):**
1. **Pass 1:** open PLM gates/FEAT via V67, Row-0/1 re-sense, `EN_SW_OVERRIDE=1`, write GPC4 whole-GPC + PES + TPC shadows (and TPC01 for 68 SM).
2. **PCIe FLR** on the GPU function via direct CF8/CFC (PCIe cap `0x78`, DevCtl bit 15; Devcap `0x112c8de1`, FLR bit28=1; config BARs/command saved and restored). Probe results: `EN_SW_OVERRIDE=1` and all target shadows survive FLR, `FEAT_PLM` resets (`ffffffff → ffffff8f`), `PDISP/PMC` reset — DevInit re-runs and re-latches topology from the overridden fuse state.
3. **Pass 2:** GFW kill → FWSEC/Booter → Row-0 sense (snapshot already contains the GPC4 shadows) → restore → display/audio → chainload Windows.

## GPC4 TPC isolation results (one TPC per boot, two-pass FLR)

| TPC | PES | GR_TOPO / RING | CUDA | DXR | Vulkan | Verdict |
|---|---|---|---|---|---|---|
| TPC0 | PES0 | 6 GPC / 6 | OK bad=0 | hitsOK | hitsOK | ✅ clean |
| TPC1 | PES0 | 6 GPC / 6 | OK bad=0 | hitsOK | hitsOK | ✅ clean |
| TPC2 | PES1 | 6 GPC / 6 | **illegal memory access** (first FP32, repeat FP64) | hitsOK | hitsOK | ❌ defective, excluded |
| TPC3 | PES1 | 6 GPC / 6 | OK bad=0 | hitsOK | hitsOK | ✅ clean |
| TPC4 | PES2 | 6 GPC / 6 | OK bad=0 | hitsOK | hitsOK | ✅ clean |
| TPC5 | PES2 | 6 GPC / 6 | OK bad=0 | hitsOK | hitsOK | ✅ clean |

All six single-TPC boots showed 58 SM; TPC0–TPC5 all share `PTOP_FS_STATUS=0x3D` (PES0/1/2 each enabled with one TPC). TPC2's failure moved between FP32 and FP64 kernels across runs (DXR/Vulkan tests passed), indicating an unstable/defective SM in TPC2 rather than an access or test artifact. TPC01 (GPC2 TPC5) had already been verified clean in HS56 experimental 58 SM.

## First-status check (2026-12-31)

GitHub issue/repo search (API) for `"CMP 50HX" 68 SM`, `"CMP 50HX" GPC4`, `"1e09" GPC4`, `"CMP 50HX" TPC01`, `"TU102" "68 SM"` found:
- `physicsdolphin/nv-uefi-unlocker#485` (created 2026-12-31 05:40 UTC): a **question** asking whether full GPC4 `[DEF]` can be overridden on CMP 50HX — no unlock result; `gpc_unlock` skipped fully [DEF] GPCs.
- `lx52534/tu102-fuse-map#20`: fuse dump of CMP 50HX 20 GB cards (no SM unlock).
- Prior art for the **method** on another Turing chip: `physicsdolphin/nv-uefi-unlocker#415` / `Tamat21/tu104-gpc0-software-unlock` — TU104 RTX 2060 whole-disabled GPC0 unlocked via two-pass PCIe FLR (30 → 44 SM, 6/6 GPCs), published 2026-12-29. Also `#362` RTX 2080 Ti (1e07, different SKU) reports 72 SM via rc5 `tpc_unlock=all-off`, and `#474` RTX 2080 Ti 2 SM recovered.
- **No earlier public report found of a CMP 50HX (`10de:1e09`) GPC4 unlock or 68 SM result.** This is, to our knowledge on 2026-12-31, the first public CMP 50HX 68 SM / whole-GPC4 unlock; prior art credit belongs to the TU104 two-pass FLR work for demonstrating the FLR DevInit re-latch method on Turing.

## Files

- `uefi/hs57/50HXUNLK_HS57_68SM.EFI` — all clean TPCs (68 SM), SHA `613254ABF0B9099E92E0FDD9D9587E799E9686B31DB619DFA96B671F5D1DC5C9`.
- `uefi/hs57/experimental/` — single-TPC and cumulative GPC4 builds (58/60/62/64/66 SM).
- Local build trees: `C:\TEST\hs57_68sm_build`, `C:\TEST\flr_gpc4_build` (GPC4 single-probe), `C:\TEST\flr_gpc4w_build` (two-pass chainload probe); logs `C:\TEST\flr_log.txt`, `flrg4_log.txt`, `flrg4w_log.txt`.
- Deployed main on test unit: HS57 68SM (`613254AB…`), backup of previous HS56 58SM: `C:\TEST\esp_backups\50HXUNLK.before_hs57_20261231_111911.efi`.


## Real RT benchmark (Bright Memory: Infinite RTX, 2026-12-31)

- 68 SM boot (HS57, GPU-Z: 4352 Unified shaders, 80/272 ROPs/TMUs, 68 RT cores): benchmark **reached the results screen at 62 FPS** (2560×1440, RTX Quality High, DLSS Performance, driver 621.47) without crash/TDR. Screenshot: `media/bright_memory_68sm_1440p_rtx_high_62fps.png`; GPU-Z proof: `media/windows_1440p200_dp_nvidia_68sm_gpuz.png`; frame CSV: `logs/BMI_BenchMark_Score_2026-12-31_68sm.csv` (4296 samples, avg 66.8, median 64.1, p1 38.0 FPS).
- Earlier 58 SM boot (TPC01 only) reached the results screen at 58 FPS in one run (previous note); the 68 SM run completed at 62 FPS. The partially unpopulated CMP power stage still warrants caution under sustained ~225 W RT loads.
- **CPU bottleneck note:** on the test unit the Intel Core i5-6500 (4 cores / 4 threads) remains the bottleneck feeding the 68 SM card in CPU-heavy workloads; the GPU still has headroom. Even so, the Bright Memory RT benchmark and overall feel are noticeably better than on the earlier 56/58 SM builds.
