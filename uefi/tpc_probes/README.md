# TPC / SM unlock probes — EXPERIMENTAL TEST EFIs

> ## ⚠️ WARNING — USE AT YOUR OWN RISK
>
> The `EXPERIMENTAL_*.EFI` files in this folder enable fused-off TPC/SM blocks with volatile fuse-shadow writes. **They are test builds, not a daily driver.**
>
> - A probe can **hang the GPU, leave no display image, trigger TDR / PF FLR / system resets, or make the system unbootable into Windows** until you power-cycle and/or restore the stable EFI.
> - **Keep a backup of the stable `\EFI\50HX\50HXUNLK.EFI` and know how to restore it before testing** (second GPU / iGPU / Linux live USB / another PC to edit the ESP). If you overwrite your only bootable EFI with a test build and it fails, you may be left without display/video output.
> - No fuse/OTP/SPI writes are performed — every change is volatile and disappears after a full power cycle. The main stable payload is `../hs54/50HXUNLK_HS54.EFI` (stock 56 SM + RT cores + display + audio).
> - All test EFIs are built from HS54, so they also enable the RT cores, display and audio; they only add the TPC shadow writes listed below.
> - Each per-TPC test EFI enables **one** TPC per boot. The combined EFI enables both working TPCs (60 SM) and inherits TPC02's DXR defect. Do not mix/stack them; test one at a time and compare against stock 56 SM.

## Ready-to-use test EFI files (in this folder)

| File | What it enables | Expected SM | Result / caveats |
|---|---|---|---|
| `../hs54/50HXUNLK_HS54.EFI` | **STABLE — recommended.** Stock TPCs (56 SM) + RT cores + HDMI/audio | 56 | Stable daily build; see `../hs54/README.md`. SHA256 `2572D90A7340DA973F8147B3DE7C47E9E41A14093231D59057AF952802F05EC9` |
| `EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI` | GPC2 TPC5 only (+2 SM) | 58 | Clean in our tests: CUDA 0 errors, DXR/Vulkan 100 %, 2K visual test 0 misses. Still experimental. Logs to `50hx_log.txt`. SHA256 `D5355259859F69542B1D0C7DE10DCCB06BA25DD3EECCE706C19425BCA8E44CC2` |
| `EXPERIMENTAL_TPC02_GPC5TPC1_58SM.EFI` | GPC5 TPC1 only (+2 SM) | 58 | **DXR defect:** CUDA/Vulkan clean, but DXR `TraceRay` loses ~3.9 % hits (8×8 tiles, frequency-independent). Not recommended for DXR/RT games. Logs to `50hx_log.txt`. SHA256 `8C32D02E2A656BCAB707E0874466ADB69E8B9F5DF47696E453C7272D0461347C` |
| `EXPERIMENTAL_TPC01_TPC02_60SM.EFI` | GPC2 TPC5 + GPC5 TPC1 (both) | 60 | Both blocks together; CUDA clean, Vulkan exact, DXR ~96.2 % hits and ~3.9 % missing rays; heavier RT workloads may be unstable/crash. Logs to `tpc_log.txt`. SHA256 `7F6E8FB2A144BD21A11E99F68ED44D529E53BB5CF5CD9F7065B89881BAA22531` |

How to deploy / roll back safely:

1. **Back up** the current `\EFI\50HX\50HXUNLK.EFI` (copy it to USB/another partition; keep a copy of `50HXUNLK_HS54.EFI` somewhere reachable without the GPU display).
2. Copy the chosen experimental EFI to `\EFI\50HX\50HXUNLK.EFI` (overwriting the stable file) **or** create a separate one-shot boot entry for it (e.g. on Linux: `efibootmgr -c -L "50HX TPC test" -l '\EFI\50HX\EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI'`, then select it once at boot). On Linux `sudo bash ../hs54/install-linux.sh --efi ./EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI` copies it to `\EFI\50HX\50HXUNLK.EFI` (make your own backup first).
3. If the test boot hangs or shows no image: **power cycle** (hold power button), then restore the stable `50HXUNLK_HS54.EFI` as `\EFI\50HX\50HXUNLK.EFI` if you overwrote it. If Windows boots, verify the SM count (CUDA/NVAPI: 58 or 60), run your tests, then **restore HS54**.
4. For normal use, always keep `uefi/hs54/50HXUNLK_HS54.EFI` as `\EFI\50HX\50HXUNLK.EFI` — stock 56 SM + RT cores + display + audio.

Further background and results: `../../logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`.

## What was explored

These probes explored the 8 fused-off TPCs (16 SMs) on CMP 50HX: GPC2 TPC5, GPC4 TPC0..TPC5, GPC5 TPC1. They were built from HS54 as local one-shot EFI apps (`TPC00001.EFI`..`TPC00008.EFI`), booted once through a temporary `Boot0003` + `BootNext` in our tests, and every write is volatile (cleared by power cycle). No `FUSEWDATA`, no `CMD_PROGRAM`, no OTP/SPI writes.

## Isolation rule

Test **one TPC per boot**; previously enabled TPCs must be disabled during another TPC's test. Each probe boots from a fresh fuse sense (HS48 block), writes only its target TPC shadows, and in our tests Windows live registers + CUDA SM count (expected 56 + 2 = 58) were checked before running any tests. TPC01/TPC02/TPC03/TPC04 log to `50hx_log.txt`; TPC05–TPC08 log to `tpc_log.txt`.

## Shadow registers

Writable while the PLM gates are open and `EN_SW_OVERRIDE` (`0x21040`) = 1. `STATUS_OPT_*` registers are read-only and update automatically when the matching shadow is written.

| Target | Writable shadows (clear bits) | Read-only status |
|---|---|---|
| GPC2 TPC5 (TPC01) | `0x21768` (`OPT_TPC_GPC2_DISABLE`) bit5; `0x215F4` (`TPC_GPC2_DISABLE_CP`) bit5; `0x21840` (`CTRL_OPT_TPC_GPC2`) bit5 | `0x21C40` (`STATUS_OPT_TPC_GPC2`) |
| GPC5 TPC1 (TPC02) | `0x21774` (`OPT_TPC_GPC5_DISABLE`) bit1; `0x214CC` (`TPC_GPC5_DISABLE_CP`) bit1; `0x2184C` (`CTRL_OPT_TPC_GPC5`) bit1 | `0x21C4C` (`STATUS_OPT_TPC_GPC5`) |
| GPC4 TPCn (n=0..5) | `0x21770` (`OPT_TPC_GPC4_DISABLE`) bit n; `0x214C4` (`TPC_GPC4_DISABLE_CP`) bit n; `0x21848` (`CTRL_OPT_TPC_GPC4`) bit n | `0x21C48` (`STATUS_OPT_TPC_GPC4`) |
| GPC4 whole-GPC disable | `0x21350` (`OPT_GPC_DISABLE`) bit4; `0x215C4` (`OPT_GPC_DEFECTIVE`) bit4; `0x2122C` (`GPC_DISABLE_CP`) bit4; `0x2181C` (`CTRL_OPT_GPC`) bit4 | `0x21C1C` (`STATUS_OPT_GPC`) |
| GPC4 PES (3 units, bits 12–14) | `0x21690` (`PES_DISABLE`), `0x21694` (`PES_DISABLE_CP`), `0x21698` (`PES_DEFECTIVE`) | `0x21DCC` (`STATUS_OPT_PES_GPC4`) |

Example EFI block inserted from HS54 source (TPC01):

```c
/* volatile TPC01 probe: GPC2 TPC5, while gates open and EN_SW_OVERRIDE=1 */
UINT32 opt  = mmio_read32(0x21768u);
UINT32 cp   = mmio_read32(0x215F4u);
UINT32 ctrl = mmio_read32(0x21840u);
mmio_write32(0x21768u, opt  & ~0x20u);
mmio_write32(0x21840u, ctrl & ~0x20u);
mmio_write32(0x215F4u, cp   & ~0x20u);
uefi_call_wrapper(BS->Stall, 1, 1000);
Print(L"[TPC01] opt=%08x cp=%08x ctrl=%08x stat=%08x\n",
      mmio_read32(0x21768u), mmio_read32(0x215F4u),
      mmio_read32(0x21840u), mmio_read32(0x21C40u));
```

The probe must run before `hs49_step5b()` inside the HS54 HS48 post-sense block (same point as the HS54 RT write `0x21168 = 1`).

## Scripts

- `patch_tpc01.py`, `patch_tpc03.py`, `patch_tpc04.py`, `patch_tpc05.py`, `patch_tpc06.py`, `patch_tpc07.py`, `patch_tpc08.py` — generator scripts used for the probes (they assume an extracted HS54 build tree at `C:\TEST\hs54_main_build`; copy of the HS54 source from `uefi/hs54/`). Each copies the HS54 build tree, inserts its probe block before `hs49_step5b()`, and renames the output EFI to a 12-character name (`TPC0000N.EFI`) matching the path length of `50HXUNLK.EFI` for the `Boot0003` clone. `patch_tpc05.py`..`patch_tpc08.py` also switch the EFI log filename from `50hx_log.txt` to `tpc_log.txt` (TPC01/TPC03/TPC04 originally still wrote `50hx_log.txt`; TPC02 used the same pattern as TPC01 with the GPC5 registers from the table above).
- The three `EXPERIMENTAL_*.EFI` files here are renamed copies of `TPC00001.EFI` (TPC01), `TPC00002.EFI` (TPC02) and `TPC00008.EFI` (both), byte-identical (SHA-256 in the table above).

## Results summary

- **TPC01 (GPC2 TPC5):** SM 56 → 58, all tests clean (`tools/rt_stress`, `tools/dxr_probe`, `tools/dxr_map`, `tools/cuda_check`, `tools/rt_visual`).
- **TPC02 (GPC5 TPC1):** SM 56 → 58, CUDA/Vulkan clean, DXR `TraceRay` loses ~3.9 % hits deterministically on 8×8 tiles; frequency-independent.
- **GPC4 (6 TPC):** all four layers (GPC + PES + TPC) can be cleared in shadows and status reads 0, but `GR_TOPO 0x409604` stays `0x0A050005` (5 GPCs) and `RING_ENUM_GPC 0x120078` stays 5; booting Windows fails with nvlddmkm PF FLR. Not reachable via volatile fuse shadows (no GPC4 EFIs are shipped).
- **Both TPC01+TPC02:** 60 SM, +3.8–3.9 % speed, CUDA clean, DXR ~3.9 % hit loss.
