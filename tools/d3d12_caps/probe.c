#define COBJMACROS
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <dxgi1_6.h>
#include <d3d12.h>

static const char *tier_name(D3D12_RAYTRACING_TIER t) {
    switch (t) {
        case D3D12_RAYTRACING_TIER_NOT_SUPPORTED: return "NOT_SUPPORTED (0)";
        case D3D12_RAYTRACING_TIER_1_0: return "1_0 (10)";
        case D3D12_RAYTRACING_TIER_1_1: return "1_1 (11)";
        default: return "UNKNOWN";
    }
}

int main(void) {
    IDXGIFactory4 *factory = NULL;
    HRESULT hr = CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&factory);
    if (FAILED(hr)) { printf("CreateDXGIFactory1 failed %08lx\n", hr); return 1; }

    IDXGIAdapter1 *adapter = NULL;
    for (UINT i = 0; ; i++) {
        IDXGIAdapter1 *a = NULL;
        if (IDXGIFactory4_EnumAdapters1(factory, i, &a) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 d; IDXGIAdapter1_GetDesc1(a, &d);
        printf("DXGI adapter %u: %ls (vendor %04x device %04x)\n", i, d.Description, d.VendorId, d.DeviceId);
        if (d.DeviceId == 0x1e09 && d.VendorId == 0x10de) { adapter = a; break; }
        IDXGIAdapter1_Release(a);
    }
    if (!adapter) { printf("NVIDIA 10de:1e09 adapter not found\n"); return 2; }

    IDXGIFactory4_Release(factory);

    ID3D12Device5 *dev = NULL;
    hr = D3D12CreateDevice((IUnknown *)adapter, D3D_FEATURE_LEVEL_12_2, &IID_ID3D12Device5, (void **)&dev);
    if (FAILED(hr)) {
        printf("D3D12CreateDevice(FL 12_2) failed %08lx, trying FL 12_0...\n", hr);
        hr = D3D12CreateDevice((IUnknown *)adapter, D3D_FEATURE_LEVEL_12_0, &IID_ID3D12Device5, (void **)&dev);
        if (FAILED(hr)) { printf("D3D12CreateDevice(12_0) failed %08lx\n", hr); return 3; }
    }

    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5; memset(&o5, 0, sizeof(o5));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5));
    printf("OPTIONS5 hr=%08lx RaytracingTier=%s [int=%d] RenderPassesTier=%d SRVOnlyTiledResourceTier3=%d\n",
           hr, tier_name(o5.RaytracingTier), (int)o5.RaytracingTier, o5.RenderPassesTier, o5.SRVOnlyTiledResourceTier3);

    D3D12_FEATURE_DATA_D3D12_OPTIONS7 o7; memset(&o7, 0, sizeof(o7));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS7, &o7, sizeof(o7));
    printf("OPTIONS7 hr=%08lx MeshShaderTier=%d SamplerFeedbackTier=%d\n", hr, o7.MeshShaderTier, o7.SamplerFeedbackTier);

    D3D12_FEATURE_DATA_D3D12_OPTIONS6 o6; memset(&o6, 0, sizeof(o6));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS6, &o6, sizeof(o6));
    printf("OPTIONS6 hr=%08lx VariableRateShadingTier=%d\n", hr, o6.VariableShadingRateTier);

    D3D12_FEATURE_DATA_D3D12_OPTIONS12 o12; memset(&o12, 0, sizeof(o12));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS12, &o12, sizeof(o12));
    printf("OPTIONS12 hr=%08lx EnhancedBarriersSupported=%d\n", hr, o12.EnhancedBarriersSupported);

    D3D12_FEATURE_DATA_D3D12_OPTIONS13 o13; memset(&o13, 0, sizeof(o13));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_D3D12_OPTIONS13, &o13, sizeof(o13));
    printf("OPTIONS13 hr=%08lx\n", hr);

    D3D12_FEATURE_DATA_FEATURE_LEVELS fl; memset(&fl, 0, sizeof(fl));
    D3D_FEATURE_LEVEL wants[4] = { D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1 };
    fl.NumFeatureLevels = 4; fl.pFeatureLevelsRequested = wants;
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_FEATURE_LEVELS, &fl, sizeof(fl));
    printf("FEATURE_LEVELS hr=%08lx MaxSupportedFeatureLevel=0x%x\n", hr, (unsigned)fl.MaxSupportedFeatureLevel);

    D3D12_FEATURE_DATA_ARCHITECTURE1 arch; memset(&arch, 0, sizeof(arch));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_ARCHITECTURE1, &arch, sizeof(arch));
    printf("ARCH1 hr=%08lx TileBasedRenderer=%d UMA=%d\n", hr, arch.TileBasedRenderer, arch.UMA);

    D3D12_FEATURE_DATA_GPU_VIRTUAL_ADDRESS_SUPPORT gva; memset(&gva, 0, sizeof(gva));
    hr = ID3D12Device5_CheckFeatureSupport(dev, D3D12_FEATURE_GPU_VIRTUAL_ADDRESS_SUPPORT, &gva, sizeof(gva));
    printf("GVA hr=%08lx MaxGPUVirtualAddressBitsPerResource=%u PerProcess=%u\n", hr, gva.MaxGPUVirtualAddressBitsPerResource, gva.MaxGPUVirtualAddressBitsPerProcess);

    /* RTPSO-only test: create a trivial ray tracing pipeline (DXR 1.0/1.1 state object) */
    /* Subobject: one DXIL library would be needed; skip shader, just verify RT API object creation via GetRaytracingAccelerationStructurePrebuildInfo */
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bi; memset(&bi, 0, sizeof(bi));
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in; memset(&in, 0, sizeof(in));
    in.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    in.NumDescs = 1;
    D3D12_RAYTRACING_GEOMETRY_DESC gd; memset(&gd, 0, sizeof(gd));
    gd.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    gd.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    gd.Triangles.VertexBuffer.StartAddress = 0x100000;
    gd.Triangles.VertexBuffer.StrideInBytes = 12;
    gd.Triangles.VertexCount = 3;
    gd.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    in.pGeometryDescs = &gd;
    ID3D12Device5_GetRaytracingAccelerationStructurePrebuildInfo(dev, &in, &bi);
    printf("BLAS prebuild info: ResultDataMaxSizeInBytes=%llu ScratchDataSizeInBytes=%llu\n",
           (unsigned long long)bi.ResultDataMaxSizeInBytes, (unsigned long long)bi.ScratchDataSizeInBytes);

    /* driver version via adapter */
    DXGI_ADAPTER_DESC1 ad; IDXGIAdapter1_GetDesc1(adapter, &ad);
    printf("Adapter: %ls  VRAM=%llu MB\n", ad.Description, (unsigned long long)(ad.DedicatedVideoMemory / (1024 * 1024)));

    ID3D12Device5_Release(dev);
    IDXGIAdapter1_Release(adapter);
    return 0;
}
