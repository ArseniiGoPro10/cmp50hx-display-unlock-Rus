# rt_visual — 2K DXR visual test

Headless DirectX 12 DXR visual test for the RT cores: dispatches a full-screen `TraceRay` pass (one ray per pixel, one large quad in a BLAS/TLAS) and writes a 24-bit BMP. Pixels that unexpectedly return miss are painted **magenta** (`0xFFFF00FF`) so missing rays are visible to the eye; hit pixels are shaded with a deterministic gradient/checker pattern (never magenta). Prints total miss pixels and frames per second.

- `visual.hlsl` — HLSL library `lib_6_3` (RayGen + Miss + ClosestHit; payload 16 bytes).
- `app.cpp` — D3D12 device, BLAS/TLAS, RTPSO, SBT, `DispatchRays` loop, readback, BMP writer.

Build (Visual Studio 2022 + Windows SDK 10.0.26100, dxc from Vulkan SDK):

```bat
dxc -T lib_6_3 visual.hlsl -Fo visual.dxil
cl /EHsc /O2 /std:c++17 /DUNICODE /D_UNICODE app.cpp /Fe:rt_visual.exe d3d12.lib dxgi.lib dxguid.lib user32.lib
rt_visual.exe 2560 1440 200 frame.bmp visual.dxil
```

Example results on CMP 50HX (2026-12-29):

| Config | Resolution | Frames | Missing pixels | FPS |
|---|---|---:|---:|---:|
| Stock HS54, 56 SM | 2560×1440 | 200 | 0 / 3,686,400 | 1303.35 |
| HS54 + TPC01 (clean), 58 SM | 2560×1440 | 200 | 0 / 3,686,400 | 1351.40 |
| HS54 + TPC01 + TPC02 (defective DXR), 60 SM | 2560×1440 | 1000 (warm) | 143,966–145,015 (3.905–3.934 %) | 1402–1404 |

Comparison image: `../../media/tpc_visual_crop_58_vs_60.png` (left = clean 58 SM, right = 60 SM with magenta miss tiles). Full evidence: `../../logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`.
