# rt_stress — Vulkan ray-query RT-core test

Minimal headless Vulkan compute test for the RT cores (TTU): builds a one-triangle BLAS/TLAS, runs a compute shader (`rt_query.comp`, `GL_EXT_ray_query`) that traces 64 rays per invocation and checks `hits == total`; reports wall time and throughput.

Build (cross-compile with MinGW-w64; needs Vulkan headers from the Vulkan SDK):

```bash
x86_64-w64-mingw32-gcc -O2 -I/path/to/VulkanSDK/Include rt_stress.c -o rt_stress.exe
glslangValidator --target-env vulkan1.2 -V rt_query.comp -o rt_query.spv
./rt_stress.exe <groups> <iters> <path-to-rt_query.spv>
```

Example (on CMP 50HX with HS54): `rt_stress.exe 512 2000 rt_query.spv` → 4,194,304,000 rays in 0.556 s (~7.54 G ray/s), hits OK. Results and monitoring: `../../logs/RT_UNLOCK_STRESS_20261229.md`.
