RWStructuredBuffer<uint> gOut : register(u0);
RaytracingAccelerationStructure gScene : register(t0);

struct Payload { uint hit; float t; uint prim; };

[shader("raygeneration")]
void MyRayGen() {
    uint3 idx = DispatchRaysIndex();
    uint3 dim = DispatchRaysDimensions();
    float u = ((float)idx.x + 0.5) / (float)dim.x;
    float v = ((float)idx.y + 0.5) / (float)dim.y;
    RayDesc ray;
    ray.Origin = float3((u * 2.0 - 1.0) * 50.0, (1.0 - v * 2.0) * 50.0, -10.0);
    ray.Direction = float3(0.0, 0.0, 1.0);
    ray.TMin = 0.001;
    ray.TMax = 100.0;
    Payload p;
    p.hit = 0; p.t = 0.0; p.prim = 0;
    TraceRay(gScene, RAY_FLAG_FORCE_OPAQUE, 0xFF, 0, 1, 0, ray, p);
    uint i = idx.x + idx.y * dim.x;
    if (p.hit == 0) {
        gOut[i] = 0xFFFF00FFu; // magenta = unexpected miss
        return;
    }
    // deterministic tile/gradient pattern (never pure magenta)
    uint gx = idx.x / 16u;
    uint gy = idx.y / 16u;
    float r = 0.25 + 0.55 * u;
    float g = 0.25 + 0.55 * v;
    float b = 0.20 + 0.35 * abs(sin((float)((gx + gy) & 7u) * 0.7));
    if (((gx ^ gy) & 1u) != 0u) { r += 0.08; g += 0.05; }
    uint R = (uint)(min(r, 0.92) * 255.0);
    uint G = (uint)(min(g, 0.92) * 255.0);
    uint B = (uint)(min(b, 0.92) * 255.0);
    gOut[i] = 0xFF000000u | (R << 16) | (G << 8) | B;
}

[shader("miss")]
void MyMiss(inout Payload p) { p.hit = 0; }

[shader("closesthit")]
void MyClosestHit(inout Payload p, in BuiltInTriangleIntersectionAttributes attr) {
    p.hit = 1;
    p.t = RayTCurrent();
    p.prim = PrimitiveIndex();
}
