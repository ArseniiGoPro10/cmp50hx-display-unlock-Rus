# d3d12_caps — D3D12 feature/capability probe

Queries `ID3D12Device5::CheckFeatureSupport` on the `10de:1e09` adapter and prints:

- DXGI adapter name/VRAM
- `D3D12_FEATURE_D3D12_OPTIONS5` → `RaytracingTier`
- `D3D12_FEATURE_D3D12_OPTIONS6` → Variable Rate Shading tier
- `D3D12_FEATURE_D3D12_OPTIONS7` → Mesh Shader / Sampler Feedback tiers
- `D3D12_FEATURE_D3D12_OPTIONS12` / `OPTIONS13`
- max feature level, UMA/tiled info, GPU virtual address bits
- `GetRaytracingAccelerationStructurePrebuildInfo` for a one-triangle BLAS

Build (Visual Studio 2022 + Windows SDK 10.0.26100):

```bat
cl /nologo /W3 /O2 /DUNICODE /D_UNICODE probe.c /Fe:probe.exe d3d12.lib dxgi.lib dxguid.lib user32.lib
probe.exe
```

Example output on CMP 50HX with HS54 (driver 621.47):

```
DXGI adapter 0: NVIDIA GeForce RTX 2080 Ti (vendor 10de device 1e09)
OPTIONS5 hr=00000000 RaytracingTier=UNKNOWN [int=20] RenderPassesTier=0 SRVOnlyTiledResourceTier3=1
OPTIONS7 hr=00000000 MeshShaderTier=10 SamplerFeedbackTier=90
OPTIONS6 hr=00000000 VariableRateShadingTier=2
OPTIONS12 hr=00000000 EnhancedBarriersSupported=0
FEATURE_LEVELS hr=00000000 MaxSupportedFeatureLevel=0xc200
BLAS prebuild info: ResultDataMaxSizeInBytes=2560 ScratchDataSizeInBytes=512
```

Evidence: `../../logs/RT_UNLOCK_STRESS_20261229.md`.
