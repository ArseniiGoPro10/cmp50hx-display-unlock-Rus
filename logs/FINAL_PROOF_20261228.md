# Final working state — 2026-12-28

## Device / driver

- GPU: `NVIDIA CMP 50HX`, driver 621.47 (32.0.16.2147), Code 0
- Windows device: `NVIDIA GeForce RTX 2080 Ti`, `PCI\VEN_10DE&DEV_1E09&SUBSYS_155410DE&REV_A1`
- PCIe: x16 (Gen2 after `win_gen2_kick.py`; Gen1 idle in nvidia-smi)
- Display: **2560×1440 @ 143/144 Hz** on NVIDIA
- Active monitor: `KG277R` on NVIDIA instance `DISPLAY\TTR91E8\5&2e14c20b&0&UID4352`
- `nvidia-smi`: `display_active = Enabled`
- CUDA benchmark: 56 SMs, FP32 13.325 TFLOPS, Tensor WMMA FP16 106.8 TFLOPS dense (corrected 2026-12-29: the earlier 212.606 number was 2x double-counted; theoretical dense 56 SM = 106.7 TFLOPS at ~1.86 GHz, 120.4 at 2.1 GHz)

## Effective software chain

1. **HS51 UEFI** on ESP (`\EFI\50HX\50HXUNLK.EFI`, SHA256 `AEA68A0A9111502EB5D7A27568FB66613CE660F33D4FF5DB5B7176C1321537F8`)
   - `[HS51] GATES_OPEN E0=ffffffff FS=ffffffff XVE=ffffffff XP3G=ffffffff E5C4=ffffffff E2B0=ffffffff E2B4=ffffffff`
   - `[HS49] PMGR E5C8=00000001 E2E0=ffff0000 E2E4=ffff0000 118FB8=00000000 118FBC=00000000`
   - `[HS49] DISPLL first E8C0=00000010 E8D0=00000010 lock=1 iter=1`
   - `[HS49] UPHY fuse_pre=00000001 post_clear=00000000`
   - `[HS51] GATES_CLOSED`
   - `[HS48] PDISP_ALIVE=1 610000=c5700400`
2. **VBIOS override v2** in registry `0003`: `cmp50hx_vbios_override_v2.bin`, 328704 B, SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`, with Stage A2 RM keys.
3. **Windows Step-5B replay**: `win_step5b_replay.py --execute`
   - `DISPLL first E8C0=00000010 E8D0=00000011 lock=1 iter=0`
   - `UPHY wrote 66 words`
   - `STEP5B_REPLAY_DONE lock=1 E8C0=00000010 E8D0=00000011`
   - `FUSE_RESTORED 0x211A4=00000001`
4. **UPHY HDMI switch**: `0x611754 = 0xA2000001` (from `0xA0000000`).
5. **Hardware**: new J6 connector, full TMDS/DDC/HPD BOM, **R1365 = 1 kΩ** (two 2 kΩ parallel) on `IFPC_RSET`; `Q841`, `R1520`, `R1546` removed.

## Key registers after success

- `0xE8C0=0x00000010`, `0xE8D0=0x00000011`
- `0xE5C8=1`, `0xE2E0/E2E4=0xFFFF0000`, `0x118FBC=0`
- `0x612408=0x00000F02` (IFPC link A → SOR1)
- `SOR1` `PWR=1`, `TEST=0x00800600`, `PLL0=0x05050000`, `PLL2=0x00020000`, `PLL4=0xB8000500`, `PADCTL130=0x00402600`, `PADCTL1B0=0x00C02600`
- `HEAD0_HDMI_CTRL 0x6165C0=0x41020038`, AVI/VSI/ACR/GCP active
- `0x610000=0xC5700400`, `0x6254E8=0`
