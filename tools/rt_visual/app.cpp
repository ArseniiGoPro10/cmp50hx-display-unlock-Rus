#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
#include <fstream>
#include <chrono>

using Microsoft::WRL::ComPtr;

static void Check(HRESULT hr, const char *what) {
    if (FAILED(hr)) { printf("FAIL %s hr=0x%08lx\n", what, (unsigned long)hr); exit(1); }
}

static UINT64 Align(UINT64 v, UINT64 a) { return (v + a - 1) & ~(a - 1); }

int main(int argc, char **argv) {
    UINT width = argc > 1 ? (UINT)atoi(argv[1]) : 1920;
    UINT height = argc > 2 ? (UINT)atoi(argv[2]) : 1080;
    UINT loops = argc > 3 ? (UINT)atoi(argv[3]) : 200;
    const char *bmp_path = argc > 4 ? argv[4] : "C:\\TEST\\rt_visual\\out.bmp";
    const char *dxil_path = argc > 5 ? argv[5] : "C:\\TEST\\rt_visual\\visual.dxil";
    UINT64 outSize = (UINT64)width * height * 4;

    ComPtr<IDXGIFactory4> factory;
    Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0;; i++) {
        ComPtr<IDXGIAdapter1> a;
        if (factory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d);
        if (d.VendorId == 0x10de && d.DeviceId == 0x1e09) { adapter = a; break; }
    }
    if (!adapter) { printf("no 10de:1e09 adapter\n"); return 2; }
    DXGI_ADAPTER_DESC1 ad; adapter->GetDesc1(&ad);
    printf("Adapter: %ls (vendor %04x device %04x) VRAM %llu MB\n", ad.Description, ad.VendorId, ad.DeviceId,
           (unsigned long long)(ad.DedicatedVideoMemory / (1024 * 1024)));

    ComPtr<ID3D12Device5> dev;
    Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)), "D3D12CreateDevice");

    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
    Check(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5)), "CheckFeatureSupport OPTIONS5");
    printf("RaytracingTier = %d (1_0=10, 1_1=11, 1_2=12)\n", (int)o5.RaytracingTier);

    D3D12_COMMAND_QUEUE_DESC qd{}; qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    Check(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
    ComPtr<ID3D12CommandAllocator> alloc;
    Check(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc)), "CreateCommandAllocator");
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    Check(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&cmd)), "CreateCommandList4");
    Check(cmd->Close(), "Close initial list");

    ComPtr<ID3D12Fence> fence;
    Check(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT64 fenceVal = 0;
    auto wait_gpu = [&]() {
        fenceVal++;
        Check(queue->Signal(fence.Get(), fenceVal), "Signal");
        Check(fence->SetEventOnCompletion(fenceVal, ev), "SetEvent");
        WaitForSingleObject(ev, INFINITE);
    };

    auto make_upload = [&](UINT64 size, ComPtr<ID3D12Resource> *res, void **mapped) {
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = size; rd.Height = 1; rd.DepthOrArraySize = 1;
        rd.MipLevels = 1; rd.Format = DXGI_FORMAT_UNKNOWN; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(res->GetAddressOf())), "create upload");
        if (mapped) { Check((*res)->Map(0, nullptr, mapped), "map upload"); memset(*mapped, 0, (size_t)size); }
    };
    auto make_default = [&](UINT64 size, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource> *res) {
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = size; rd.Height = 1; rd.DepthOrArraySize = 1;
        rd.MipLevels = 1; rd.Format = DXGI_FORMAT_UNKNOWN; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; rd.Flags = flags;
        Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr, IID_PPV_ARGS(res->GetAddressOf())), "create default");
    };
    auto make_readback = [&](UINT64 size, ComPtr<ID3D12Resource> *res) {
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = size; rd.Height = 1; rd.DepthOrArraySize = 1;
        rd.MipLevels = 1; rd.Format = DXGI_FORMAT_UNKNOWN; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Check(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(res->GetAddressOf())), "create readback");
    };

    // geometry (huge triangle covering all ray origins in xy [-100,100])
    float verts[18] = {
        -1000.0f, -1000.0f, 0.0f,  1000.0f, -1000.0f, 0.0f,  1000.0f, 1000.0f, 0.0f,
        -1000.0f, -1000.0f, 0.0f,  1000.0f, 1000.0f, 0.0f,  -1000.0f, 1000.0f, 0.0f
    };
    ComPtr<ID3D12Resource> vbuf; void *vptr = nullptr;
    make_upload(sizeof(verts), &vbuf, &vptr); memcpy(vptr, verts, sizeof(verts));

    D3D12_RAYTRACING_GEOMETRY_DESC geom{};
    geom.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    geom.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    geom.Triangles.VertexBuffer.StartAddress = vbuf->GetGPUVirtualAddress();
    geom.Triangles.VertexBuffer.StrideInBytes = 12;
    geom.Triangles.VertexCount = 6;
    geom.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    geom.Triangles.IndexBuffer = 0;
    geom.Triangles.IndexCount = 0;
    geom.Triangles.IndexFormat = DXGI_FORMAT_UNKNOWN;
    geom.Triangles.Transform3x4 = 0;

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bInputs{};
    bInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    bInputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    bInputs.NumDescs = 1; bInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY; bInputs.pGeometryDescs = &geom;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bi{};
    dev->GetRaytracingAccelerationStructurePrebuildInfo(&bInputs, &bi);
    printf("BLAS sizes: result=%llu scratch=%llu\n", (unsigned long long)bi.ResultDataMaxSizeInBytes, (unsigned long long)bi.ScratchDataSizeInBytes);

    ComPtr<ID3D12Resource> blas, blasScratch;
    make_default(bi.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, &blas);
    make_default(bi.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, &blasScratch);

    // instance + TLAS
    ComPtr<ID3D12Resource> ibuf; void *iptr = nullptr;
    make_upload(64, &ibuf, &iptr);
    D3D12_RAYTRACING_INSTANCE_DESC inst{};
    inst.Transform[0][0] = 1.0f; inst.Transform[1][1] = 1.0f; inst.Transform[2][2] = 1.0f;
    inst.InstanceID = 0; inst.InstanceMask = 0xFF; inst.InstanceContributionToHitGroupIndex = 0;
    inst.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE;
    inst.AccelerationStructure = blas->GetGPUVirtualAddress();
    memcpy(iptr, &inst, sizeof(inst));

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS tInputs{};
    tInputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    tInputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    tInputs.NumDescs = 1; tInputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
    tInputs.InstanceDescs = ibuf->GetGPUVirtualAddress();
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO ti{};
    dev->GetRaytracingAccelerationStructurePrebuildInfo(&tInputs, &ti);
    printf("TLAS sizes: result=%llu scratch=%llu\n", (unsigned long long)ti.ResultDataMaxSizeInBytes, (unsigned long long)ti.ScratchDataSizeInBytes);
    ComPtr<ID3D12Resource> tlas, tScratch;
    make_default(ti.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, &tlas);
    make_default(ti.ScratchDataSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, &tScratch);

    // output + zero + readback
    ComPtr<ID3D12Resource> outBuf, zeroBuf, readback;
    make_default(outSize, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, &outBuf);
    make_upload(outSize, &zeroBuf, nullptr);
    make_readback(outSize, &readback);

    // descriptor heap + TLAS SRV
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors = 1; hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ComPtr<ID3D12DescriptorHeap> heap;
    Check(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_UNKNOWN;
    srv.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.RaytracingAccelerationStructure.Location = tlas->GetGPUVirtualAddress();
    dev->CreateShaderResourceView(nullptr, &srv, heap->GetCPUDescriptorHandleForHeapStart());

    // root signature
    D3D12_DESCRIPTOR_RANGE1 range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = 1; range.BaseShaderRegister = 0; range.Flags = D3D12_DESCRIPTOR_RANGE_FLAG_NONE;
    D3D12_ROOT_PARAMETER1 params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV; params[0].Descriptor.ShaderRegister = 0; params[0].Descriptor.RegisterSpace = 0; params[0].Descriptor.Flags = D3D12_ROOT_DESCRIPTOR_FLAG_NONE; params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; params[1].DescriptorTable.NumDescriptorRanges = 1; params[1].DescriptorTable.pDescriptorRanges = &range; params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC vrsd{};
    vrsd.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    vrsd.Desc_1_1.NumParameters = 2; vrsd.Desc_1_1.pParameters = params; vrsd.Desc_1_1.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    ComPtr<ID3DBlob> sig, err;
    HRESULT hr = D3D12SerializeVersionedRootSignature(&vrsd, &sig, &err);
    if (FAILED(hr)) { if (err) printf("RS sig err: %s\n", (const char *)err->GetBufferPointer()); Check(hr, "SerializeVersionedRootSignature"); }
    ComPtr<ID3D12RootSignature> rootsig;
    Check(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&rootsig)), "CreateRootSignature");

    // DXIL
    std::ifstream f(dxil_path, std::ios::binary);
    if (!f) { printf("cannot open %s\n", dxil_path); return 3; }
    std::vector<char> dxil((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    printf("DXIL %s: %zu bytes\n", dxil_path, dxil.size());

    // RTPSO
    D3D12_EXPORT_DESC exports[3]{};
    exports[0].Name = L"MyRayGen"; exports[1].Name = L"MyMiss"; exports[2].Name = L"MyClosestHit";
    D3D12_DXIL_LIBRARY_DESC lib{};
    lib.DXILLibrary.pShaderBytecode = dxil.data(); lib.DXILLibrary.BytecodeLength = dxil.size();
    lib.NumExports = 3; lib.pExports = exports;
    D3D12_HIT_GROUP_DESC hg{};
    hg.HitGroupExport = L"HitGroup"; hg.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES; hg.ClosestHitShaderImport = L"MyClosestHit";
    D3D12_RAYTRACING_SHADER_CONFIG sc{}; sc.MaxPayloadSizeInBytes = 16; sc.MaxAttributeSizeInBytes = 8;
    D3D12_GLOBAL_ROOT_SIGNATURE grs{}; grs.pGlobalRootSignature = rootsig.Get();
    D3D12_RAYTRACING_PIPELINE_CONFIG pc{}; pc.MaxTraceRecursionDepth = 1;
    D3D12_STATE_SUBOBJECT subs[5]{};
    subs[0].Type = D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY; subs[0].pDesc = &lib;
    subs[1].Type = D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP; subs[1].pDesc = &hg;
    subs[2].Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG; subs[2].pDesc = &sc;
    subs[3].Type = D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE; subs[3].pDesc = &grs;
    subs[4].Type = D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG; subs[4].pDesc = &pc;
    D3D12_STATE_OBJECT_DESC sod{};
    sod.Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE; sod.NumSubobjects = 5; sod.pSubobjects = subs;
    ComPtr<ID3D12StateObject> so;
    Check(dev->CreateStateObject(&sod, IID_PPV_ARGS(&so)), "CreateStateObject(RTPSO)");
    ComPtr<ID3D12StateObjectProperties> props;
    Check(so.As(&props), "QI StateObjectProperties");

    // SBT (upload, 3 records x 64 bytes)
    ComPtr<ID3D12Resource> sbt; void *sbtPtr = nullptr;
    make_upload(256, &sbt, &sbtPtr);
    const void *idRg = props->GetShaderIdentifier(L"MyRayGen");
    const void *idMiss = props->GetShaderIdentifier(L"MyMiss");
    const void *idHit = props->GetShaderIdentifier(L"HitGroup");
    printf("SBT ids: rg=%p miss=%p hit=%p\n", idRg, idMiss, idHit);
    if (!idRg || !idMiss || !idHit) { printf("GetShaderIdentifier failed\n"); return 4; }
    memcpy((BYTE *)sbtPtr + 0, idRg, 32);
    memcpy((BYTE *)sbtPtr + 64, idMiss, 32);
    memcpy((BYTE *)sbtPtr + 128, idHit, 32);

    // ---- pass 1: zero output + build AS ----
    Check(alloc->Reset(), "Reset alloc");
    Check(cmd->Reset(alloc.Get(), nullptr), "Reset cmd");
    D3D12_RESOURCE_BARRIER bar{};
    bar.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; bar.Transition.pResource = outBuf.Get();
    bar.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    bar.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    cmd->ResourceBarrier(1, &bar);
    cmd->CopyBufferRegion(outBuf.Get(), 0, zeroBuf.Get(), 0, outSize);
    bar.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    cmd->ResourceBarrier(1, &bar);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bd{};
    bd.DestAccelerationStructureData = blas->GetGPUVirtualAddress();
    bd.Inputs = bInputs;
    bd.ScratchAccelerationStructureData = blasScratch->GetGPUVirtualAddress();
    cmd->BuildRaytracingAccelerationStructure(&bd, 0, nullptr);
    D3D12_RESOURCE_BARRIER uav{};
    uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; uav.UAV.pResource = blas.Get();
    cmd->ResourceBarrier(1, &uav);

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC td{};
    td.DestAccelerationStructureData = tlas->GetGPUVirtualAddress();
    td.Inputs = tInputs;
    td.ScratchAccelerationStructureData = tScratch->GetGPUVirtualAddress();
    cmd->BuildRaytracingAccelerationStructure(&td, 0, nullptr);
    uav.UAV.pResource = tlas.Get();
    cmd->ResourceBarrier(1, &uav);

    Check(cmd->Close(), "Close build");
    ID3D12CommandList *lists[] = { cmd.Get() };
    queue->ExecuteCommandLists(1, lists);
    wait_gpu();
    printf("AS build submitted OK\n");

    // ---- pass 2: DispatchRays loop ----
    Check(alloc->Reset(), "Reset alloc2");
    Check(cmd->Reset(alloc.Get(), nullptr), "Reset cmd2");
    cmd->SetDescriptorHeaps(1, heap.GetAddressOf());
    cmd->SetPipelineState1(so.Get());
    cmd->SetComputeRootSignature(rootsig.Get());
    cmd->SetComputeRootUnorderedAccessView(0, outBuf->GetGPUVirtualAddress());
    cmd->SetComputeRootDescriptorTable(1, heap->GetGPUDescriptorHandleForHeapStart());

    D3D12_DISPATCH_RAYS_DESC dr{};
    dr.RayGenerationShaderRecord.StartAddress = sbt->GetGPUVirtualAddress() + 0; dr.RayGenerationShaderRecord.SizeInBytes = 32;
    dr.MissShaderTable.StartAddress = sbt->GetGPUVirtualAddress() + 64; dr.MissShaderTable.SizeInBytes = 32; dr.MissShaderTable.StrideInBytes = 32;
    dr.HitGroupTable.StartAddress = sbt->GetGPUVirtualAddress() + 128; dr.HitGroupTable.SizeInBytes = 32; dr.HitGroupTable.StrideInBytes = 32;
    dr.CallableShaderTable.StartAddress = 0; dr.CallableShaderTable.SizeInBytes = 0; dr.CallableShaderTable.StrideInBytes = 0;
    dr.Width = width; dr.Height = height; dr.Depth = 1;

    for (UINT i = 0; i < loops; i++) cmd->DispatchRays(&dr);

    uav.UAV.pResource = outBuf.Get();
    cmd->ResourceBarrier(1, &uav);
    bar.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; bar.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    cmd->ResourceBarrier(1, &bar);
    cmd->CopyBufferRegion(readback.Get(), 0, outBuf.Get(), 0, outSize);
    Check(cmd->Close(), "Close dispatch");

    auto t0 = std::chrono::steady_clock::now();
    queue->ExecuteCommandLists(1, lists);
    wait_gpu();
    auto t1 = std::chrono::steady_clock::now();
    double sec = std::chrono::duration<double>(t1 - t0).count();

    uint32_t *res = nullptr;
    Check(readback->Map(0, nullptr, (void **)&res), "map readback");
    size_t npix = (size_t)width * height;
    size_t misses = 0, zeroPix = 0;
    std::vector<unsigned> rowMiss(height, 0);
    for (UINT y = 0; y < height; y++) for (UINT x = 0; x < width; x++) {
        uint32_t v = res[(size_t)y * width + x];
        if (v == 0xFFFF00FFu) { misses++; rowMiss[y]++; }
        if (v == 0) zeroPix++;
    }
    // write 24-bit BMP
    FILE *fp = fopen(bmp_path, "wb");
    if (!fp) { printf("cannot write %s\n", bmp_path); readback->Unmap(0, nullptr); return 6; }
    UINT stride = ((width * 3 + 3) & ~3u);
    UINT imgSize = stride * height;
    BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
    fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(ih); fh.bfSize = fh.bfOffBits + imgSize;
    ih.biSize = sizeof(ih); ih.biWidth = (LONG)width; ih.biHeight = (LONG)height; ih.biPlanes = 1;
    ih.biBitCount = 24; ih.biCompression = BI_RGB; ih.biSizeImage = imgSize;
    fwrite(&fh, sizeof(fh), 1, fp); fwrite(&ih, sizeof(ih), 1, fp);
    std::vector<BYTE> row(stride);
    for (int y = (int)height - 1; y >= 0; y--) {
        memset(row.data(), 0, stride);
        for (UINT x = 0; x < width; x++) {
            uint32_t v = res[(size_t)y * width + x];
            row[x * 3 + 0] = (BYTE)(v & 0xFF);          // B
            row[x * 3 + 1] = (BYTE)((v >> 8) & 0xFF);   // G
            row[x * 3 + 2] = (BYTE)((v >> 16) & 0xFF);  // R
        }
        fwrite(row.data(), 1, stride, fp);
    }
    fclose(fp);
    readback->Unmap(0, nullptr);
    printf("visual: %ux%u x %u frames, time=%.4f s, fps=%.2f, pixels/frame=%zu\n",
           width, height, loops, sec, loops / sec, npix);
    printf("miss_pixels=%zu / %zu (%.4f%%), zero_pixels=%zu, bmp=%s\n",
           misses, npix, 100.0 * (double)misses / (double)npix, zeroPix, bmp_path);
    if (misses) {
        printf("rows_with_misses:");
        int shown = 0;
        for (UINT y = 0; y < height; y++) if (rowMiss[y]) { printf(" %u:%u", y, rowMiss[y]); if (++shown >= 32) { printf(" ..."); break; } }
        printf("\n");
    }
    return 0;
}
