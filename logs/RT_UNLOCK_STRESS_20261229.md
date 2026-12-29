# RT-core unlock, DXR/Vulkan verification and stress test — 2026-12-29

**Result:** the 56 RT cores (one Tree Traversal Unit per active SM) on CMP 50HX were enabled and verified under load with both Vulkan ray query and DirectX 12 DXR (`DispatchRays`).

## Public status (web search, 2026-12-29)

- No prior verified public report of RT cores / ray tracing actually executing on **CMP 50HX (TU102, `10de:1e09`)** was found.
- The only previously documented, hardware-verified CMP RT-core unlock was for **CMP 40HX (TU106, `10de:1f0b`)** — `Cyridd/cmpunlocker` (`docs/rt-cores.md`, first committed 2026-12-21), `shelejonok/cmp40hx-rt-unlock` (2026-12-21), `physicsdolphin/nv-uefi-unlocker` notes (2026-12-25). A separate report of hardware RT on **CMP 90HX (GA102)** is recorded on `cmp.wiki` (2026-10-16).
- Earlier CMP 50HX research (`xrip/cmp50hx-unlock`, `docs/CMP50HX.md`, status 2026-08-30) raised the reported RT count at the driver/user-space level, which made Vulkan accept RT objects, but the first ray-query instruction faulted in the SM (`INVALID_OPCODE`, warp error 9); BAR0 `0x21168` read `0` and a signed-Booter write of `1` did not stick. Independent fuse dumps (`lx52534/tu102-fuse-map#20`, 2026-12-24) confirmed `0x021168 = 0` on five CMP 50HX dies.
- In HS54 the write `0x21168 = 1` is done **before the NVIDIA driver/GSP loads**, while the gates are open and `EN_SW_OVERRIDE = 1`; after that the RT/TTU hardware executes real ray queries (Vulkan and DXR below). According to public sources checked on 2026-12-29, this is the first verified public RT-core unlock on CMP 50HX.
- (One unverified September 2026 forum comment claimed ray-traced effects "run slowly" in games on 50HX without any logs; primary technical reports from the same period document the `INVALID_OPCODE` fault instead. No hardware evidence backs that anecdote.)

## Mechanism (volatile, no fuse burn, no SPI)

- `OPT_SM_TTU_EN` shadow at BAR0 `0x21168` reads `0` on stock CMP 50HX (GeForce TU102 cards read `1`).
- HS54 (HS53 + RT) writes `0x21168 = 1` in the pre-OS payload while the gates and `EN_SW_OVERRIDE` (`0x21040 = 1`) are open.
- EFI log: `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`
- Windows live readback: `0x21168 = 0x00000001`, `0x21040 = 0x00000001` (BAR0 = `0xf3000000` after the HS53 dynamic relay). Volatile — reapplied by HS54 on every boot.

## Feature verification

- **DXDIAG**: NVIDIA adapter reports `Feature Levels: 12_2,12_1,12_0,...` (DirectX 12 Ultimate / DXR requires 12_2).
- **D3D12** (`tools/d3d12_caps`, driver `32.0.16.2147` / 621.47): DXGI adapter reports `NVIDIA GeForce RTX 2080 Ti` (`10de:1e09`) with 9743 MB VRAM; `MaxSupportedFeatureLevel = 0xc200` (12_2), `RaytracingTier = 20` (SDK 26100 enum values are `1_0=10, 1_1=11, 1_2=12` — the driver reports a higher tier and the runtime accepts it), `MeshShaderTier = 10`, `SamplerFeedbackTier = 90`, `VariableRateShadingTier = 2`, 40-bit GPU virtual addresses; BLAS prebuild info: 2560 B result / 512 B scratch.
- **Driver restrictions check**: no RayTracing / DXR / RTX disable flags in the device class key (`HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0008`, only `NV_R&T` monitor mode timings) or in `nvlddmkm\Parameters`.
- **Vulkan**: `NVIDIA CMP 50HX (10de:1e09)` exposes:
  `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_ray_tracing_maintenance1`, `VK_KHR_ray_tracing_position_fetch`, `VK_NV_ray_tracing`, `VK_EXT_ray_tracing_invocation_reorder`, `VK_NV_cluster_acceleration_structure`, `VK_NV_partitioned_acceleration_structure`.

## Vulkan ray-query stress (`tools/rt_stress`, Vulkan ray-query compute shader)

Test scene: one triangle BLAS in a TLAS; each shader invocation traces 64 rays that must hit the triangle; every hit is counted and checked (`hits == total`).

| Run | Rays | Time | Throughput | Result |
|---|---:|---:|---:|---|
| smoke (2×64 groups) | 524,288 | — | — | hits 524,288 / total 524,288 OK |
| medium (2000×512 groups) | 4,194,304,000 | 0.556 s | 7.54 G ray/s | hits 4,194,304,000 / total 4,194,304,000 OK |
| long stress (80000×512 groups) | 167,772,160,000 | 22.573 s | 7.43 G ray/s | `submit/wait result = 0`; 32-bit counters wrapped equally: hits 268,435,456 / total 268,435,456 OK |

Monitoring during the long stress (1.5 s samples):

- GPU utilization: **100 %**
- Temperature: **49 → 63 °C**
- Power: **~136 W**
- SM clock: **1860 → 1845 MHz**, memory 7000 MHz, fan 40 %
- No device-lost, no hangs, no errors.

Note: this is a synthetic ray-query microbenchmark (one triangle), not a full DXR game/3DMark run; it proves the RT/TTU hardware executes ray queries correctly at sustained full load.

## DirectX 12 DXR verification (`tools/dxr_probe`)

`ray.hlsl` (compiled with `dxc` 1.9 as `lib_6_3`: RayGen calls `TraceRay` into a one-triangle TLAS, Miss sets `hit = 0`, ClosestHit sets `hit = 1`), full DXR pipeline: global root signature (root UAV `u0` + descriptor table SRV `t0` for the TLAS), BLAS + TLAS build via `BuildRaytracingAccelerationStructure`, RTPSO (`CreateStateObject`), shader binding table, `DispatchRays`, UAV counters `InterlockedAdd` to `out[0]` (rays) and `out[1]` (hits), readback via copy to READBACK heap. Every ray must hit.

| Run | Rays | Time | Throughput | Result |
|---|---:|---:|---:|---|
| smoke (64×64 ×1) | 4,096 | — | — | total=4096 hits=4096 OK |
| medium (1024×512 ×200) | 104,857,600 | 0.0214 s | 4.89 G ray/s | total=hits=104,857,600 OK |
| long (1024×512 ×4000) | 2,097,152,000 | 0.4035 s | 5.20 G ray/s | total=hits=2,097,152,000 OK |

Monitoring around the 2.1B-ray run: power **92 → 147 W**, temperature **49.5 → 55.2 °C**, SM **1875 MHz**, memory 7000 MHz. No device lost/hangs/errors.

D3D12 DXR has no software fallback on the GPU adapter (WARP does not provide DXR), so correct `DispatchRays` results on `10de:1e09` are execution on the RT cores. The driver does not cut RT: it reports Feature Level 12_2, RaytracingTier 20 and full DXR/Vulkan RT functionality.

## Evidence files

- `logs/hs54_rt_probe_log_20261229.txt` — EFI boot log with `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`
- Windows live readback log: `0x21168 = 0x00000001`, `0x21040 = 0x00000001`
- `DXDIAG` report: Feature Levels `12_2,12_1,12_0,...`
- Test sources: `tools/rt_stress/rt_stress.c`, `tools/rt_stress/rt_query.comp`, `tools/dxr_probe/app.cpp`, `tools/dxr_probe/ray.hlsl`, `tools/d3d12_caps/probe.c`
