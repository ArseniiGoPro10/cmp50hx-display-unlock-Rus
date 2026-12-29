# HS56 — slim payload + volatile media codec unlock (+ optional TPC01 58 SM) — 2026-12-29

## Summary

HS56 is the slimmer successor of HS54/HS55 (1,742,266 B → 624,673 / 625,147 B, ~2.8× smaller) with a new volatile media-codec unlock. Two builds:

| Build | Size | SHA256 | Notes |
|---|---:|---|---|
| `50HXUNLK_HS56.EFI` (stable 56 SM) | 624,673 B | `0D4AEC0663CDA1B089B9688D8C437220A17F862E1BC872DCD322728D29EDAA9A` | slim + RT + codecs, stock TPCs |
| `50HXUNLK_HS56_58SM.EFI` (experimental 58 SM) | 625,147 B | `6342F284192435029998A74448D7B1531869EEF3B0E6E07A53616F89E4F147E0` | stable + TPC01 (GPC2 TPC5) block |

Everything remains volatile: no fuse/OTP/SPI writes. Original SPI VBIOS untouched.

## Slimming

- Removed unused blobs, VBIOS dump path, `probe_preload`; buffered 64 KB log buffer dumped before booter and before chainload; ConOut disabled; `--gc-sections`.
- Slim removed most per-line delays → race: GSP `CPUCTL` was read as `0x00000000` instead of halted `0x10`, SEC2 booter stalled.
- Fix: poll `0x00110100 & 0x10` up to 2 s before booter. Log shows `[SLIM] GSP cpuctl wait i=99 val=00000010`; original 3 s + 1 s booter waits kept.

## Codec unlock (volatile shadow writes, `EN_SW_OVERRIDE = 1`)

| Engine | Shadow registers | Status register | Before → After |
|---|---|---|---|
| NVDEC | `0x21378`, `0x21458`, `0x215E0`, `0x21824` | `0x21C24` | `7 → 6` |
| NVENC | `0x21414`, `0x2145C`, `0x215DC`, `0x21968` | `0x21D68` | `3 → 2` |
| NVJPG | `0x21370`, `0x21488`, `0x215BC`, `0x2180C` | `0x21C0C` | `1` (enabled) |

Log excerpt (`logs/hs56_slim_58sm_log.txt`):

```
[HS56] CODEC PRE NVDEC dis=00000007 cp=00000000 def=00000000 ctrl=00000000 stat=00000007
[HS56] CODEC PRE NVENC dis=00000003 cp=00000000 def=00000000 ctrl=00000000 stat=00000003
[HS56] CODEC PRE NVJPG dis=00000000 cp=00000000 def=00000000 ctrl=00000000 stat=00000001 EN=00000001
[HS56] CODEC POST NVDEC dis=00000000 cp=00000000 def=00000000 ctrl=00000000 stat=00000006
[HS56] CODEC POST NVENC dis=00000000 cp=00000000 def=00000000 ctrl=00000000 stat=00000002
[HS56] CODEC POST NVJPG dis=00000000 cp=00000000 def=00000000 ctrl=00000000 stat=00000001 EN=00000001
```

## API verification (Windows, ffmpeg)

- `h264_nvenc` encode 1280×720@60, 1 s — rc=0
- `hevc_nvenc` encode 1280×720@60, 1 s — rc=0
- `h264_cuvid` decode — rc=0
- `hevc_cuvid` decode — rc=0
- `nvidia-smi`: encoder 5 %, decoder 4 % during test
- Codec-only proof also verified in `CODEC001.EFI` (NVDEC/NVENC/NVJPG statuses identical; `codec_log.txt`).

## TPC01 block (experimental 58 SM build only)

Between the HS55 body and the codec step, while gates are open and `EN_SW_OVERRIDE = 1`:

- `0x21768`, `0x215F4`, `0x21840` bit 5 → 0 (GPC2 TPC5), status `0x21C40` → 0
- Result: `[TPC01] ... EN=00000001`, Windows sees **58 SM**, clean in CUDA/Vulkan/DXR/visual tests (see `TPC_UNLOCK_EXPERIMENTS_20261229.md`).

## Boot / display verification

- `[SLIM] GSP cpuctl wait i=99 val=00000010`
- `[50HX] booter_load_tu102_direct returned 0`
- `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`
- `[HS51] GATES_CLOSED ...`
- `[HS53] PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0 occ=49`
- Windows: 58 SM, display 2560×1440 @ 143 Hz OK, RT cores unchanged.

## HDCP / ReBAR notes (not part of HS56 payload)

- HDCP: removed `RmDisableHdcp22` from GPU class key `0003` (backup `C:\TEST\reg_backup_gpu_0003_before_hdcp_TEST.reg`); display/codecs unaffected. Protected DRM playback not yet verified.
- ReBAR: ASRock H110 Pro BTC+ P1.10 exposes 64 MiB BAR1, all windows below 4 GiB; no ReBAR without UEFI ReBarDxe / large prefetchable window — not attempted.
