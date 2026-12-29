# dxr_probe — DirectX 12 DXR (DispatchRays) test

Minimal headless DXR 1.0 test for the enabled RT cores on CMP 50HX:

- `ray.hlsl` — HLSL library (`lib_6_3`): RayGen `MyRayGen` calls `TraceRay` into a one-triangle TLAS; `MyMiss` returns `hit = 0`; `MyClosestHit` returns `hit = 1`; counters use `InterlockedAdd` on `RWStructuredBuffer<uint> gOut` (`out[0]` = rays, `out[1]` = hits).
- `app.cpp` — D3D12 app: device (`ID3D12Device5`), root signature (root UAV `u0` + descriptor table SRV `t0`), BLAS/TLAS build, RTPSO (`CreateStateObject`), SBT, `DispatchRays` loop, copy to readback heap, verifies `hits == total`, prints throughput.

Build (Visual Studio 2022 + Windows SDK 10.0.26100, dxc from Vulkan SDK):

```bat
dxc -T lib_6_3 ray.hlsl -Fo ray.dxil
cl /EHsc /O2 /std:c++17 /DUNICODE /D_UNICODE app.cpp /Fe:dxr_probe.exe d3d12.lib dxgi.lib dxguid.lib user32.lib
dxr_probe.exe <width> <height> <loops> ray.dxil
```

Example results on CMP 50HX with HS54 (driver 621.47):

- `dxr_probe.exe 64 64 1 ray.dxil` → 4,096 rays, hits=4096 OK
- `dxr_probe.exe 1024 512 200 ray.dxil` → 104,857,600 rays, 0.0214 s, 4.89 G ray/s, hits OK
- `dxr_probe.exe 1024 512 4000 ray.dxil` → 2,097,152,000 rays, 0.4035 s, 5.20 G ray/s, hits OK; 92→147 W, 49.5→55.2 °C

Full evidence: `../../logs/RT_UNLOCK_STRESS_20261229.md`.
