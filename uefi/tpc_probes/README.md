# TPC / SM unlock probes (experimental, one-shot)

These probes explored the 8 fused-off TPCs (16 SMs) on CMP 50HX: GPC2 TPC5, GPC4 TPC0..TPC5, GPC5 TPC1. They are **not part of the main HS54 payload** — they were built from HS54 as local one-shot EFI apps (`TPC00001.EFI`..`TPC00008.EFI`), booted once through a temporary `Boot0003` + `BootNext`, and every write is volatile (cleared by power cycle). No `FUSEWDATA`, no `CMD_PROGRAM`, no OTP/SPI writes.

Full results: `../../logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`.

## Isolation rule

Test **one TPC per boot**; previously enabled TPCs must be disabled during another TPC's test. Each probe boots from a fresh fuse sense (HS48 block), writes only its target TPC shadows, logs to a separate `tpc_log.txt` on the ESP, and Windows live registers + CUDA SM count (expected 56 + 2 = 58) are checked before running any tests.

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

The probe must run before `hs49_step5b()` inside the HS54 HS48 post-sense block (same point as the HS54 RT write `0x21168 = 1`), and must log to a different ESP filename (e.g. `tpc_log.txt`) so a fallback HS54 boot does not overwrite the probe log.

## Scripts

- `patch_tpc01.py`, `patch_tpc03.py`, `patch_tpc04.py`, `patch_tpc05.py`, `patch_tpc06.py`, `patch_tpc07.py`, `patch_tpc08.py` - generator scripts used for the probes (they assume an extracted HS54 build tree at `C:\TEST\hs54_main_build`; copy of the HS54 source from `uefi/hs54/`). Each copies the HS54 build tree, inserts its probe block before `hs49_step5b()`, and renames the output EFI to a 12-character name (`TPC0000N.EFI`) matching the path length of `50HXUNLK.EFI` for the `Boot0003` clone. `patch_tpc05.py`..`patch_tpc08.py` also switch the EFI log filename from `50hx_log.txt` to `tpc_log.txt` (TPC01/TPC03/TPC04 originally still wrote `50hx_log.txt`; TPC02 used the same pattern as TPC01 with the GPC5 registers from the table above).
- One-shot deployment clones the `50HX Unlock` boot entry into `Boot0003` with path `\EFI\50HX\TPC0000N.EFI`, writes it to the ESP, sets `BootNext=0003`, then power-cycles; BootOrder and `\EFI\50HX\50HXUNLK.EFI` stay untouched.

## Results summary

- **TPC01 (GPC2 TPC5):** SM 56 → 58, all tests clean (`tools/rt_stress`, `tools/dxr_probe`, `tools/dxr_map`, `tools/cuda_check`, `tools/rt_visual`).
- **TPC02 (GPC5 TPC1):** SM 56 → 58, CUDA/Vulkan clean, DXR `TraceRay` loses ~3.9 % hits deterministically on 8×8 tiles; frequency-independent.
- **GPC4 (6 TPC):** all four layers (GPC + PES + TPC) can be cleared in shadows and status reads 0, but `GR_TOPO 0x409604` stays `0x0A050005` (5 GPCs) and `RING_ENUM_GPC 0x120078` stays 5; booting Windows fails with nvlddmkm PF FLR. Not reachable via volatile fuse shadows.
- **Both TPC01+TPC02:** 60 SM, +3.8–3.9 % speed, CUDA clean, DXR ~3.9 % hit loss.
