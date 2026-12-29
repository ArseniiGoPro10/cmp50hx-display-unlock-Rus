# Dead TPC / SM unlock experiments — 2026-12-29

**Result:** two of the eight fused-off TPCs on CMP 50HX (TU102, `10de:1e09`) were re-enabled one at a time with volatile UEFI fuse-shadow probes built from HS54. No fuse/OTP programming, no SPI writes; all probes were one-shot BootNext tests and the main HS54 payload is unchanged.

- **TPC01 — GPC2 TPC5 — clean working:** SM 56 → 58 (+2 SM). All CUDA, DXR and Vulkan tests pass with exact results.
- **TPC02 — GPC5 TPC1 — enabled, but defective in DXR:** SM 56 → 58 (+2 SM); CUDA and Vulkan ray-query are exact, but DXR `TraceRay` returns miss for ~3.9 % of rays in a deterministic tile pattern, independent of SM clock (600–1800 MHz).
- **GPC4 — TPC0..TPC5 (6 TPC, 12 SM) — not reachable via volatile fuse shadows:** after clearing all GPC + PES + TPC shadow layers, status registers report 6 active GPCs / 3 PES / 6 TPCs, but `GR_TOPO` (`0x409604`) still reports `GPC_COUNT=5` and `RING_ENUM_GPC` (`0x120078`) stays `5`; booting Windows with a coherent GPC4+PES0+TPC0+TPC1 slice fails with GPU recovery/PF FLR.
- **Both TPC01 + TPC02 enabled = 60 SM:** CUDA is clean, Vulkan ray-query is exact, DXR is ~3.9 % short on hits; measured speed-up is +3.8–3.9 %.

## Baseline fuse map

TU102 full die: 6 GPC × 6 TPC × 2 SM = 36 TPC / 72 SM. CMP 50HX stock: 56 SM = 28 TPC; 8 TPC (16 SM) are disabled:

| GPC | Status reg | Value | Disabled TPC |
|---|---|---:|---|
| GPC0 | `0x21C38` | `0x00` | none |
| GPC1 | `0x21C3C` | `0x00` | none |
| GPC2 | `0x21C40` | `0x20` | TPC5 |
| GPC3 | `0x21C44` | `0x00` | none |
| GPC4 | `0x21C48` | `0x3F` | TPC0..TPC5 (whole GPC disabled at GPC + PES + TPC levels) |
| GPC5 | `0x21C4C` | `0x02` | TPC1 |

Popcount = 1 + 6 + 1 = 8 TPC = 16 SM; 72 − 16 = 56 SM. GPC4 is disabled at four layers: GPC (`0x21350` `OPT_GPC_DISABLE` bit4 = 0x10, `0x215C4` `OPT_GPC_DEFECTIVE` bit4 = 0x10, `0x2122C` `GPC_DISABLE_CP` bit4 = 0x10, `0x2181C` `CTRL_OPT_GPC` = 0), PES (`0x21690` `PES_DISABLE` = 0x7000 bits 12–14, `0x21694` `PES_DISABLE_CP` = 0x7000, `0x21698` `PES_DEFECTIVE` = 0x7000, `STATUS_OPT_PES_GPC4` `0x21DCC` = 0x7), and TPC (`0x21770` = 0x3F, `0x214C4` = 0x3F, `0x21564` = 0x3F, `0x21848` = 0, `STATUS_OPT_TPC_GPC4` `0x21C48` = 0x3F).

`STATUS_OPT_*` registers (`0x21C1C`, `0x21DCC`, `0x21C48`, `0x21C40`, `0x21C4C`) are read-only/auto-derived; clearing the matching `OPT_*` / `*_CP` shadow registers updates them automatically. `OPT_*_DEFECTIVE` bits are factory classification markers (TPC01/TPC02 worked while their `DEFECTIVE` bits remained set).

## Probe mechanism

Each probe is built from the HS54 source with one extra block after the HS54 RT block and before `hs49_step5b()`, while the PLM gates are open and `EN_SW_OVERRIDE` (`0x21040`) = 1:

- write only the target TPC's volatile shadow registers (`OPT_TPC_GPCn_DISABLE` at `0x21760 + 4g`, `TPC_GPCn_DISABLE_CP`, `CTRL_OPT_TPC_GPCn`; read-only status follows);
- log pre/post values to a separate `tpc_log.txt` on the ESP (so a fallback HS54 boot does not overwrite it);
- built as a 12-character filename (e.g. `TPC00001.EFI`) so it can be cloned into a temporary `Boot0003` entry from the `50HX Unlock` entry and booted once via `BootNext`; BootOrder and the main `\EFI\50HX\50HXUNLK.EFI` are untouched;
- each test boot enables **only one** target TPC; live registers and the SM count (56 + 2 = 58) are checked before running tests; previously enabled TPCs return to baseline on the next cold boot;
- no `FUSEWDATA` / `CMD_PROGRAM` / OTP / SPI writes in any probe.

## Probe results

| Probe | Target | Shadows cleared | EFI / Windows result |
|---|---|---|---|
| TPC01 | GPC2 TPC5 | `0x21768` bit5 → 0, `0x21840` bit5 → 0, `0x215F4` bit5 → 0 (status `0x21C40` auto → 0) | SM **58**, clean (see below) |
| TPC02 | GPC5 TPC1 | `0x21774` bit1 → 0, `0x2184C` bit1 → 0, `0x214CC` bit1 → 0 (status `0x21C4C` auto → 0) | SM **58**, DXR defect (see below) |
| TPC03 | GPC4 TPC0 only | TPC masks only (`0x21770` → 0x3E, `0x214C4` → 0x3E, `0x2122C` bit4 → 0) | GPC4 whole-disable still active: status stayed `0x10` / `0x3F`; SM 56, normal boot |
| TPC04 | GPC4 + TPC0, without PES | `0x21350` bit4 → 0 + TPC0 bit | GPU init failure: `nvlddmkm` Event 14 PF FLR, no image; next boot HS54 |
| TPC05 | GPC4 only, zero TPC (control) | GPC4 + PES untouched; all TPC4 masked `0x3F` | Invalid `GpcWithoutTpc` state: PF FLR/no image (matches public Tesla T10 evidence) |
| D0 (TPC06) | GPC4 all layers, readback-only | GPC4 GPC + 3 PES + 6 TPC → 0; no Windows chainload | POST statuses all 0, but `GR_TOPO=0x0A050005` / `RING=5` unchanged; halted, power cycle → HS54 |
| TPC07 | GPC4 + PES0 + TPC0+TPC1, coherent slice | GPC4 → 0; PES0 only (`0x6000`, stat `0x6`); TPC0+1 only (`0x3C`, stat `0x3C`) | `GR_TOPO=0x0A050005` / `RING=5` still; Windows boot → PF FLR/no image, reset; next boot HS54 |
| TPC08 | GPC2 TPC5 + GPC5 TPC1 (both) | bit5/bits cleared in both TPCs; GPC4 untouched | SM **60**, CUDA clean, DXR ~3.9 % hit loss |

Probe EFI SHA-256 (local experimental one-shot builds, not shipped in the repo):

- `TPC00001.EFI` `D5355259859F69542B1D0C7DE10DCCB06BA25DD3EECCE706C19425BCA8E44CC2`
- `TPC00002.EFI` `8C32D02E2A656BCAB707E0874466ADB69E8B9F5DF47696E453C7272D0461347C`
- `TPC00003.EFI` `C1E53057B391639C4269F251C711494550C6B2612ADD0296AB7D5779E930A390`
- `TPC00004.EFI` `6F1BA970134205EACC9A5B60131D4D079C00754A11835EA877EC2F01DE14AB71`
- `TPC00005.EFI` `F9669DE2B97C0B3526FF0C433F7F278C4DC5F4B146CF5C7D3E6655DDF74BE4E3`
- `TPC00006.EFI` (D0) `D94DB3850B136461B73699812A83AD34ECA49671693A60C3934B01E1FE9FB1AE`
- `TPC00007.EFI` `6638C331384567D55F01DB2B6835B17970748846FEAF60A9173E220F60632391`
- `TPC00008.EFI` `7F6E8FB2A144BD21A11E99F68ED44D529E53BB5CF5CD9F7065B89881BAA22531`

## Deep test results

### TPC01 — GPC2 TPC5 (58 SM, isolated)

- Live Windows regs: GPC2 `0x21768` / `0x215F4` / `0x21840` / `0x21C40` = `0`; GPC5 `0x21774` / `0x214CC` / `0x21C4C` = `0x02`; GPC4 = `0x3F`; SM = 58.
- **CUDA** (all 58 SMs, 16,777,216 elements each): INT32 mix, FP32 FMA chain, FP64 FMA chain, shared-memory block reduction (65,536 blocks), global `atomicAdd` — **0 errors**; FP32 burn no launch errors.
- **Vulkan ray-query** (`tools/rt_stress`): 4,194,304,000 rays, `hits == total` (100 %), 0.551 s (~7.61 G ray/s).
- **DXR** (`tools/dxr_probe`): 64×64 map 4096/4096 (100 %); 2,097,152,000 rays, `hits == total`, 0.387 s (~5.43 G ray/s).
- **Visual 2K DXR test** (`tools/rt_visual`, 2560×1440, 200 frames): **0 missing pixels / 3,686,400**, ~1351 fps (vs ~1303 fps at stock 56 SM, +3.7 %).

### TPC02 — GPC5 TPC1 (58 SM, isolated)

- Live Windows regs: GPC5 cleared to 0; GPC2 remains baseline `0x20`; GPC4 `0x3F`; SM = 58.
- **CUDA:** all deep tests 0 errors; **Vulkan ray-query:** 4,194,304,000 rays `hits == total` (100 %).
- **DXR `TraceRay` defect:** 64×64 map 3968/4096 (96.875 %; exactly two 8×8 tiles miss); 1024×512×4000: 2,015,656,504 / 2,097,152,000 hits (~96.11 %). A control DXR shader without `TraceRay` writes 4096/4096 (dispatch itself is fine). Locking SM clock to 600 / 900 / 1200 / 1500 / 1800 MHz produces the same miss pattern/count — the defect is frequency-independent.
- **Visual 2K DXR test** (TPC02 only): ~3.9 % of pixels miss; with both TPC01+TPC02 (60 SM): 143,966–145,015 magenta-miss pixels / 3,686,400 = 3.905–3.934 %.

### Both TPCs — 60 SM (TPC01 + TPC02)

- CUDA deep tests: 0 errors (device reports 60 SMs).
- DXR long: 5.64 G ray/s vs 5.43 G at 58 SM (+3.9 %) but hits ≈ 96.2 % (2,018,206,750 / 2,097,152,000).
- Vulkan ray-query: 7.91 G ray/s vs 7.61 G (+3.9 %), `hits == total` (100 %).
- Visual 2K test: 1402–1404 fps warm (1000 frames) vs 1351 fps at 58 SM (+3.8 %); ~3.9 % of pixels are misses (see `media/tpc_visual_crop_58_vs_60.png`, left = clean 58 SM, right = 60 SM).

### GPC4 — unreachable through volatile shadows

- D0 (`tpc_log.txt`): PRE GPC `0x10`, PES `0x7000`/status `0x7`, TPC `0x3F`/status `0x3F`, `GR_TOPO=0x0A050005`, `RING_ENUM_GPC=5`, `PTOP_NUM_GPCS 0x22430=6`, `PTOP_NUM_PES_PER_GPC 0x22460=3`; POST after clearing GPC + 3 PES + 6 TPC: GPC/PES/TPC statuses all `0`, but `GR_TOPO=0x0A050005` (GPC_COUNT=5) and `RING_ENUM_GPC=5` unchanged; per-GPC GR reads (`0x522608`, `0x520C50`) returned `badf1200`/`badf1201`.
- TPC07 coherent slice (GPC4 + PES0 + TPC0+TPC1): POST `GPC=0`, `PES dis=0x6000/stat=0x6`, `TPC dis=0x3C/stat=0x3C`, `GR_TOPO/RING` still 5; Windows boot failed with `nvlddmkm` Event 14 PF FLR and no image; the following boot returned to normal HS54 (56 SM).

## Real DXR benchmark observation (Bright Memory: Infinite Ray Tracing Benchmark)

- On the 60 SM boot (TPC02 enabled), the benchmark crashed during GPU detection: Windows System log `Display` Event 4101 (nvlddmkm stopped responding and recovered) + `nvlddmkm` Event 153.
- On the clean 58 SM boot (TPC01 only), one run completed: 58 FPS at 2560×1440, RTX High, DLSS Performance (CSV: 4037 frames, avg 62.15 FPS, median 61.75); telemetry showed GPU 92–98 %, power 220–225 W (225 W limit, peaks up to 250 W), temperature up to 83.3 °C, SM clock 1545–1800 MHz. Another run on the same clean 58 SM boot showed the same "GPU Crashed or D3D Device Removed" dialog at the end without a Windows TDR event.
- The CMP 50HX board has a stripped power-delivery section compared to a full RTX 2080 Ti (some VRM phases/inductors/bulk capacitors/MOSFETs unpopulated), so intermittent instability under sustained ~225 W RT load is suspected; this is not yet conclusively separated from benchmark/exit behavior. Further tests (lower power limit, stock 56 SM comparison) were not run.

## Ready-to-use experimental EFI files

The tested per-TPC builds are shipped in `../uefi/tpc_probes/` as `EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI` (TPC01, 58 SM), `EXPERIMENTAL_TPC02_GPC5TPC1_58SM.EFI` (TPC02, 58 SM, DXR defect) and `EXPERIMENTAL_TPC01_TPC02_60SM.EFI` (both, 60 SM, DXR defect). All are HS54-based (RT cores/display/audio included), volatile, no OTP/SPI. **WARNING: test builds — a probe can hang the GPU, leave no image, cause TDR/PF FLR/reset or leave you without video output until you restore the stable `uefi/hs54/50HXUNLK_HS54.EFI`; back up `\EFI\50HX\50HXUNLK.EFI` before testing and restore HS54 afterwards.** Details/rollback: `../uefi/tpc_probes/README.md`.

## Test tools and evidence

- `tools/rt_visual/` — 2K DXR visual test (magenta = unexpected miss), writes BMP and counts misses/fps.
- `tools/dxr_map/` — per-pixel DXR `TraceRay` hit map.
- `tools/cuda_check/` — CUDA correctness tests (INT32/FP32/FP64/shared/atomic/burn).
- `tools/rt_stress/`, `tools/dxr_probe/`, `tools/d3d12_caps/` — RT-core verification.
- `uefi/tpc_probes/README.md` — registers, probe design and isolation rules.
