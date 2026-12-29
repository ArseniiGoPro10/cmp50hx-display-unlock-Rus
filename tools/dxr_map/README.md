# dxr_map — per-pixel DXR hit-map probe

Variant of `dxr_probe`: each pixel writes 1 if its `TraceRay` hit the covering triangle, 0 otherwise, into a `width × height` buffer; host reports missed pixel count, rows/columns with misses, and the first missed indices.

Build with `dxc` + Visual Studio (same as `../dxr_probe/README.md`):

```bat
dxc -T lib_6_3 ray_map.hlsl -Fo ray_map.dxil
cl /EHsc /O2 /std:c++17 /DUNICODE /D_UNICODE app.cpp /Fe:dxr_map.exe d3d12.lib dxgi.lib dxguid.lib user32.lib
dxr_map.exe 64 64 1 ray_map.dxil
```

Observed on the defective TPC02 (GPC5 TPC1) boot: `64×64` → 3968/4096 hits, misses in two 8×8 tiles (rows 8–15 / cols 32–39 and rows 56–63 / cols 24–31), identical on repeated runs; 128×128 → 512 misses; 256×256 → 1665; 512×512 → 9645. On clean TPC01 and stock 56 SM → 100 % hits. Details: `../../logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`.
