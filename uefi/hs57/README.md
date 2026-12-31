# HS57 — GPC4 two-pass PCIe FLR unlock (68 SM on CMP 50HX)

HS57 is the HS56 slim stack (J6 HDMI + J3 DisplayPort, RT cores, NVDEC/NVENC/NVJPG codecs, dynamic HDMI-audio BAR relay) plus a **volatile two-pass PCIe FLR topology unlock** that awakens the whole fused-off **GPC4** on CMP 50HX (TU102, `10de:1e09`).

**Result on the test unit:** **68 SM** (56 stock + 5 clean GPC4 TPCs × 2 SM + TPC01 GPC2 TPC5 × 2 SM) = **4352 CUDA cores / 68 RT cores**, RTX 2080 Ti level, verified with CUDA (`cuda_check` 0 errors), DXR (`dxr_probe` 2,097,152,000 rays hitsOK, 5.25 G ray/s) and Vulkan ray-query (`rt_stress` 2,516,582,400 rays hitsOK, 8.38 G ray/s). No fuse/OTP/SPI writes — fully volatile, reversible by a cold power cycle.

## Why two passes

On CMP 50HX the GPC4 fuse shadows (`GPC_DISABLE`/`PES_DISABLE`/`TPC_DISABLE` at `0x21350`, `0x21690..98`, `0x21770`, etc.) already clear and their status registers go to 0 with the HS48/HS56 PLM gates open + `EN_SW_OVERRIDE=1`, **but `GR_TOPO (0x409604)` and `RING_ENUM_GPC (0x120078)` stay latched at 5 GPCs** — the GPU only evaluates them once at reset/DevInit, before our EFI runs.

HS57 breaks this limitation in a fully software-only, volatile way:

1. **Pass 1:** normal HS booter opens the PLM gates, Row-0/1 re-sense clears DSOV, `EN_SW_OVERRIDE=1`, then writes the GPC4 whole-GPC, PES0/1/2 and selected TPC shadows (and optionally GPC2 TPC5).
2. **PCIe FLR:** the EFI issues a Function-Level Reset on the GPU function via direct CF8/CFC (PCIe cap `0x78`, Device Control bit 15), saves/restores config BARs/command. FLR keeps `EN_SW_OVERRIDE=1` and the shadow overrides, clears `FEAT_PLM`, and **re-runs the GPU VBIOS/PMU DevInit**, which now reads the overridden fuse state and re-latches `GR_TOPO = 0x0A050006` (**6 GPCs**) and `RING_ENUM_GPC = 6`.
3. **Pass 2:** the EFI repeats GFW kill → FWSEC/Booter → Row-0 sense (snapshot already contains the new shadows) → restore → display/audio → chainloads Windows with the full 6-GPC topology active.

## GPC4 TPC results (tested one at a time via two-pass FLR)

| GPC4 TPC | PES | Status |
|---|---|---|
| TPC0 | PES0 | ✅ clean (CUDA/DXR/Vulkan 100 %) |
| TPC1 | PES0 | ✅ clean |
| TPC2 | PES1 | ❌ defective (flaky illegal memory access in CUDA FP32/FP64; excluded) |
| TPC3 | PES1 | ✅ clean |
| TPC4 | PES2 | ✅ clean |
| TPC5 | PES2 | ✅ clean |

GPC2 TPC5 (`TPC01`) is also clean and can be combined. Full details and logs: `../../logs/GPC4_FLR_UNLOCK_20261231.md`, `../../logs/DP_UNLOCK_20261230.md`.

## Files

- `50HXUNLK_HS57_68SM.EFI` — **all clean TPCs enabled: GPC4 TPC0,1,3,4,5 + GPC2 TPC01 → 68 SM** (log `hs57_log.txt`). 628,334 B, SHA256 `613254ABF0B9099E92E0FDD9D9587E799E9686B31DB619DFA96B671F5D1DC5C9`.
- `unlock50x_v1.c`, `build.sh` (gnu-efi; output `50HXUNLK_HS57_68SM.EFI`), `blobs/` — sources/payloads for the 68 SM build.
- `experimental/` — ready-to-use one-shot builds for testing individual GPC4 TPCs and cumulative steps:
  - `EXPERIMENTAL_HS57_GPC4_TPC0_58SM.EFI` — SHA `4EF7B13C1006D7EEF32735EC6A534A243B2DEAB79154AFAD5B10A6376478F8E8`
  - `EXPERIMENTAL_HS57_GPC4_TPC1_58SM.EFI` — SHA `EAE9E56FD171AA87885E30F56AD5471825195C8F1A1CE27F6BD8FEE4FD25EC5E`
  - `EXPERIMENTAL_HS57_GPC4_TPC3_58SM.EFI` — SHA `6372D252CE1DC0001F74A8815B64A256971B24F0B23998CE92CB84950F78DBF5`
  - `EXPERIMENTAL_HS57_GPC4_TPC4_58SM.EFI` — SHA `42DD44E64FAD64E159154CA0441C9BA61219F8FBD7E152A046E58D40284BF624`
  - `EXPERIMENTAL_HS57_GPC4_TPC5_58SM.EFI` — SHA `CFCA98D2A57E2260928A8C4B2922A66ACC2647A482903471067CE99B535D1482`
  - `EXPERIMENTAL_HS57_GPC4_TPC0_TPC1_60SM.EFI` — SHA `C059A01F84598D3ED9ABD7290D00E4E943BD22B138B2A66993AF721599619A0F`
  - `EXPERIMENTAL_HS57_GPC4_TPC0_TPC1_TPC3_62SM.EFI` — SHA `540E09A9EF32AE87E982F93D30E259940249BFD0A29828E261AA87E650594A58`
  - `EXPERIMENTAL_HS57_GPC4_TPC0_TPC1_TPC3_TPC4_64SM.EFI` — SHA `93DCB9B8141E95F37C6D7FAA4E37D63FEB205679713D96E13EE7373DB6451D94`
  - `EXPERIMENTAL_HS57_GPC4_TPC0_TPC1_TPC3_TPC4_TPC5_66SM.EFI` — SHA `527ED1CAA272734FE27E348EF734D722AAF3BF5E945DE756D946B7299CF4FD69`
- `install-linux.sh`, `sign-efi.sh` — ESP installer / Secure Boot signer (default `50HXUNLK_HS57_68SM.EFI`).

## Warnings

> **EXPERIMENTAL / use at your own risk.** Enabling fused-off TPCs/GPC depends on silicon that NVIDIA binned off. GPC4 TPC0, TPC1, TPC3, TPC4, TPC5 and GPC2 TPC5 passed CUDA/DXR/Vulkan on our test card; **TPC2 is defective and is not enabled in any shipped build**. Other cards may have different defective units or may hang/leave no image/PF FLR under load until you restore a stable EFI (keep a backup of `\\EFI\\50HX\\50HXUNLK.EFI`). All writes are volatile; no fuse/OTP/SPI writes; a cold power cycle restores factory state. The card's power delivery is partially unpopulated compared to a full RTX 2080 Ti — watch power/thermals under sustained 225 W loads.

Recommended stable daily driver remains `../hs56/50HXUNLK_HS56.EFI` (stock 56 SM + RT + codecs + DP/HDMI). HS57 is the experimental unlock generation.
