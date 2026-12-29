RWStructuredBuffer<uint> gOut : register(u0);
RaytracingAccelerationStructure gScene : register(t0);

struct Payload { uint hit; };

[shader("raygeneration")]
void MyRayGen() {
    uint3 idx = DispatchRaysIndex();
    uint3 dim = DispatchRaysDimensions();
    float fx = ((float)idx.x + 0.5) / (float)dim.x * 200.0 - 100.0;
    float fy = ((float)idx.y + 0.5) / (float)dim.y * 200.0 - 100.0;
    RayDesc ray;
    ray.Origin = float3(fx, fy, -1.0);
    ray.Direction = float3(0.0, 0.0, 1.0);
    ray.TMin = 0.001;
    ray.TMax = 100.0;
    Payload p;
    p.hit = 0;
    TraceRay(gScene, RAY_FLAG_FORCE_OPAQUE, 0xFF, 0, 1, 0, ray, p);
    InterlockedAdd(gOut[0], 1);
    if (p.hit != 0) InterlockedAdd(gOut[1], p.hit);
}

[shader("miss")]
void MyMiss(inout Payload p) { p.hit = 0; }

[shader("closesthit")]
void MyClosestHit(inout Payload p, in BuiltInTriangleIntersectionAttributes attr) { p.hit = 1; }
