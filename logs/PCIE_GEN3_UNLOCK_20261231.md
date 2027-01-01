# PCIe Gen3 x16 on CMP 50HX — HS58 + `50HX Gen3 Auto` (2026-12-31)

> [!IMPORTANT]
> **PCIe Gen3 x16 работает — но ему тоже нужен SS0/SS1 FEAT SM-speed/Tensor unlock (проверено 01.01.2027).**
> Причина прежней «просадки на Gen3» найдена: когда `50HX Gen2 Auto` выключен ради Gen3, никто не применял волатильный `SS0/SS1` FEAT override (`0x409664=0x88888888`, `0x40966C=0x00000008`, `0x409650=0xFFFFFFFF`). Без него GPU оставался на `SS0=0x00024004` / `SS1=0x00000007` (урезанная скорость SM/Tensor), из-за чего Bright Memory RT (2560×1440, RTX High, DLSS Performance) падал с **66.43 FPS (Gen3 + SS0/SS1)** до **20.69 FPS (Gen3 без SS unlock)**, хотя 68 SM, скорость RT, частоты и тренировка линка Gen3 x16 были в норме. С `win_ss_unlock.py`, который вызывается из `gen3_auto_start.ps1` перед `win_gen3_auto.py`, Gen3 x16 + 68 SM даёт **средние 66.43 FPS на 2560×1440 DLSS Performance** (как старые 66.80 на Gen2), **45.66 FPS на 2560×1440 DLSS Quality**, **100.80 FPS на 1920×1080 DLSS Performance** и **71.94 FPS на 1920×1080 DLSS Quality**. Оставляем `50HX Gen3 Auto` + SS unlock Ready, `50HX Gen2 Auto` Disabled.


**Result:** PCIe **Gen3 x16 (8.0 GT/s)** working on CMP 50HX (TU102, `10de:1e09`) together with **68 SM / 4352 CUDA / 68 RT**, J3 DisplayPort 2560×1440 @ 200 Hz, no fuse/OTP/SPI writes. Verified on a clean cold boot (power off/on) with the full automatic task chain — no manual commands after login.

## Short version

1. **EFI (HS58, `uefi/hs58/`)**: HS57 68 SM two-pass PCIe FLR stack plus a Pass-2 `EN_SW_OVERRIDE=0` Row-0 re-sense with a **pre-`EN=0` 960-shadow snapshot** and full restore; no EFI TLS3 write. This makes Windows preserve Gen3 capability instead of clamping to Gen2:
   - GPU `LnkCap = 00453d03`, `LnkCap2 = 0000000e` (VSEC `0x1801`), `LnkCtl2 = 0003`
   - root port `LnkCap = 0261ad03`, `LnkCtl2 = 0043`
   - BAR mirrors `8841C=20b48d00`, `8C1C0=00130036`, `8C2C0=060731b2`, `8872C=00000000`, `21250=2157C=21580=00000000`
2. **Windows task `50HX Gen3 Auto`** (logon +35 s, Interactive/Highest; `windows/gen3_auto_start.ps1` → `windows/win_gen3_auto.py`, with `windows/nv_rm_gen3.py`, `windows/set_refresh.ps1`):
   - waits for `50HX Display Auto` to finish its replay/UPHY switch (otherwise its WinRing0 activity overlaps the blank window and the GPU stays at P0);
   - blanks the monitor(s) via DPMS (`SC_MONITORPOWER 2`) and waits for `pstate=P8` + `display_active=Disabled`;
   - `NV2080_CTRL_CMD_BUS_SET_PCIE_SPEED (0x20801805)` speed **2** → status `0x0`;
   - waits **6 s** for Gen2 training, then speed **3**, retrying `0x56` up to 12× (typically attempt 1 `0x56`, attempt 2–3 `0x0`);
   - verifies RM `GEN_INFO` `cur=Gen3 x16 max=Gen3 x16 cap=Gen3`;
   - wakes the monitor, then **sets 2560×1440 @ 200 Hz** and verifies it.
3. **Required platform condition:** **Intel iGPU connection present at boot** alongside CMP DP. With the iGPU connected at boot, the GPU is in **P8** when the task runs (even with the monitor briefly dark); without the iGPU connected at boot, the CMP stays in P0, DPMS-off does not bring it to P8, and RM `SET_PCIE_SPEED(2)` returns `0x56 NV_ERR_NOT_SUPPORTED`. Hot-plugging the iGPU after Windows boot does **not** reproduce it — boot-time display enumeration matters. After the task restores 200 Hz the GPU may sit in P0 (~80 W) while the **trained Gen3 link remains**.

## Why the iGPU/P8 dance is needed

- `NV2080_CTRL_CMD_BUS_SET_PCIE_SPEED` is refused (`0x56`) while the GPU is in P0/P3; it is accepted in **P8**.
- CMP 50HX firmware/driver does not lower its own P-state (documented in `cmp50hx-unlock/idle-governor/README.md`: idle P0 62–64 W; P8 needs an explicit request/governor on Linux).
- On Windows, DPMS monitor-off alone produced `display_active=Disabled` but P-state stayed `P0` (69 W) when the CMP was the sole adapter at 200 Hz; with the iGPU connected at boot, `nvidia-smi` reported `P8, Enabled` at task time (36–42 W) and `SET_PCIE_SPEED(2)` was accepted on the first try.
- Do **not** use `NvAPI_GPU_SetForcePstate` (NVAPI ID `0x025BFB10`) while the display is active: `windows/win_pstate.py --pstate 8` caused a `nvlddmkm` crash (`BSOD 0x7e`, minidump `123126-11046-01.dmp`) at 17:02 on the test unit. Nothing permanent was damaged; reboot recovered. `win_pstate.py` is not included/used in the auto task.

## Cold-boot proof (2026-12-31 17:21:41 boot)

`logs/hs58_gen3_cold_boot_task_log.txt` / `logs/hs58_win_gen3_auto_log.txt`:

```
2026-12-31T17:22:35 === 50HX Gen3 Auto task start ===
2026-12-31T17:22:45 display_auto_done=True
2026-12-31T17:22:45 driver ready; running win_gen3_auto.py
... GPU 0000:01:00.0 before: cur=Gen1 x16 max=Gen3 x16 cap=Gen3
... SMI before=[P8, Enabled]
... monitor_off posted
... state [P8, Disabled] t=0.6s
... SET_PCIE_SPEED(2) attempt 1 -> status=0x0 (state=P8, Disabled)
... waiting 6s after Gen2 request before SET_PCIE_SPEED(3)
... mid SMI=[P0, Disabled, 3, 1]
... SET_PCIE_SPEED(3) attempt 1 -> status=0x56
... SET_PCIE_SPEED(3) attempt 2 -> status=0x0
... after: cur=Gen3 x16 max=Gen3 x16 cap=Gen3 curGen=Gen3 gpuGen=Gen1
... RESULT SUCCESS Gen3 x16
... monitor_wake sent
... refresh_200: ChangeDisplaySettingsEx flags=registry result=0 | after=...@200Hz
... refresh_now=2560x1440@200
2026-12-31T17:22:57 === 50HX Gen3 Auto task done ===
```

Hardware link check under load after RM (`logs/hs58_gen3_under_load_watch.txt`, direct PCIe config via WinRing0 while `rt_stress` runs):

- GPU: `CAP=00454d03` (Gen3 max), `CTL2=0003`, `STA=1103`, `STA2=001f` → speed 3, width 16
- Root: `CAP=0261ad03`, `CTL2=0043`, `STA=d103`, `STA2=001e` → speed 3, width 16, equalization complete
- BAR mirrors: `88084=00454d03`, `88088=11030040`, `880A4=0000000e`, `880A8=001f0003`
- GPU-Z: `PCIe x16 3.0 @ x16 3.0`, 4352 shaders (68 SM), 80/272 ROPs/TMUs, 10 GB 320-bit, 12_2 + Ray Tracing.

## EFI boot log (HS58)

`logs/hs58_boot_log.txt`:

```
[HS58] EN forced 0 -> 00000000
[HS58] ROW0_KEYS 21324=00000000 215a8=00000000
[HS48] RESTORE attempted=20
[HS57] PASS2 continue: EN=00000001 TOPO gr=0a050006 ring=00000006 ptopfs=0000001d st=00000000/00000000/00000004
[HS48] CHAINLOAD Windows Boot Manager now
```

`0x21324=4` and `0x215A8=1` writes do not stick on this card (readback `0/0`) but do no harm; the Gen3 capability preservation comes from the pre-`EN=0` shadow snapshot/restore path.

## What did not work (from 2026-12-23 and earlier)

- BIOS slot speed = Gen3 alone: only changed `8C1C0` (`00220036 → 00120036`), `LnkCap` stayed Gen2; on BIOS Gen2 `PL_LINK_RATE` bit20=0 gave Gen2 kick functionality, on Gen3 bit20=1 locked the `0x8872C=6` one-shot adoption.
- HS46 + Gen3 policy preserved capability into Windows (`max=3`, `CAP=00453d03`) but RM `SET_PCIE_SPEED(2)` still returned `0x56` in P0/P3; manual retrain pulses stayed Gen1.
- Raw EFI/Windows retrain / `0x8872C=6` kick never produced Gen3; RM speed selection in P8 is what actually trains it.
- EFI `LnkCtl2.TLS=3` write caused Code 43/no image on a test boot; Windows sets TLS 3 itself once capability survives.
- Extra `0x8872C`/policy-only changes or BIOS Gen2/Gen3 switching did not replace the P8 requirement.

## Files

- `uefi/hs58/50HXUNLK_HS58_68SM_GEN3.EFI` — SHA256 `200E2BA3ABDE5611E436CBB5A2AEEEEE0D1366A830E3AD43F2A9CFA4D60EA8A7`, 628,818 B.
- `uefi/hs58/unlock50x_v1.c`, `build.sh`, `blobs/` — source/build.
- `windows/win_gen3_auto.py`, `windows/nv_rm_gen3.py` — RM/P8/DPMS/RM-speed helper.
- `windows/gen3_auto_start.ps1` — task wrapper (waits Display Auto, runs helper, restores 200 Hz).
- `windows/set_refresh.ps1` — sets primary display refresh via `ChangeDisplaySettingsEx`.
- `windows/register_gen3_task.ps1` — registers `50HX Gen3 Auto` (LogonTrigger +35 s, current user, Interactive/Highest).
- On the test unit: main ESP `\EFI\50HX\50HXUNLK.EFI` = HS58; `50HX Display Auto` Ready; `50HX Gen2 Auto` **Disabled**; `50HX Gen3 Auto` Ready; BIOS PCIe slot **Gen3**; iGPU connected at boot; `DisplayProfile=DP`.

## Caveats / honest notes

- This is still a **workaround**: the CMP 50HX P-state behavior is quirky (needs iGPU-at-boot/P8 for RM); a cleaner solution would be a driver/GSP-side P8 or a supported speed request path. The iGPU boot condition is empirically verified on the test unit (3 failed no-iGPU cold boots → `P0`/`0x56`; full auto success with iGPU at boot).
- `50HX Gen2 Auto` must stay disabled: its Gen2 policy would overwrite the Gen3 state.
- The screen blanks briefly during the task (~1–16 s depending on how fast DPMS takes effect on that boot) and returns with 200 Hz after Gen3 training.
- All changes are volatile: no SPI flash, no OTP/fuse writes; cold power cycle resets everything, and the EFI/task reapply it each boot.
