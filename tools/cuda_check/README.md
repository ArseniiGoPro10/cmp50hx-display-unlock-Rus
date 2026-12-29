# cuda_check — CUDA correctness tests

Standalone CUDA program used to verify SM correctness after enabling fused-off TPCs:

- INT32 mix (`x = mix32(x + i + k)`, 16 iterations) over 16,777,216 elements;
- FP32 FMA chain (48 `fmaf` steps), bit-exact compare;
- FP64 FMA chain (24 `fma` steps), bit-exact compare;
- shared-memory block reduction (65,536 blocks, sum check);
- global `atomicAdd` ×16,777,216;
- FP32 burn loop (no launch errors / no device lost).

Build (CUDA Toolkit 12.5 + Visual Studio 2022):

```bat
call vcvars64.bat
nvcc -O2 cuda_check.cu -o cuda_check.exe
cuda_check.exe
```

Results on CMP 50HX: stock 56 SM, TPC01 (58 SM), TPC02 (58 SM) and TPC01+TPC02 (60 SM) all passed with **0 errors**. Details: `../../logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`.
