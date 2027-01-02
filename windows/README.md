# Windows scripts

> [!IMPORTANT]
> **PCIe Gen3 x16 работает — но ему тоже нужен SS0/SS1 FEAT SM-speed/Tensor unlock (проверено 01.01.2027).**
> Причина прежней «просадки на Gen3» найдена: когда `50HX Gen2 Auto` выключен ради Gen3, никто не применял волатильный `SS0/SS1` FEAT override (`0x409664=0x88888888`, `0x40966C=0x00000008`, `0x409650=0xFFFFFFFF`). Без него GPU оставался на `SS0=0x00024004` / `SS1=0x00000007` (урезанная скорость SM/Tensor), из-за чего Bright Memory RT (2560×1440, RTX High, DLSS Performance) падал с **66.43 FPS (Gen3 + SS0/SS1)** до **20.69 FPS (Gen3 без SS unlock)**, хотя 68 SM, скорость RT, частоты и тренировка линка Gen3 x16 были в норме. С `win_ss_unlock.py`, который вызывается из `gen3_auto_start.ps1` перед `win_gen3_auto.py`, Gen3 x16 + 68 SM даёт **средние 66.43 FPS на 2560×1440 DLSS Performance** (как старые 66.80 на Gen2), **45.66 FPS на 2560×1440 DLSS Quality**, **100.80 FPS на 1920×1080 DLSS Performance** и **71.94 FPS на 1920×1080 DLSS Quality**. Оставляем `50HX Gen3 Auto` + SS unlock Ready, `50HX Gen2 Auto` Disabled.

> [!TIP]
> **Новая цель (02.01.2027): 70 SM** — в каждом дефектном TPC по 1 битому SM + 1 здоровому; отключаем по одному SM в каждом дефектном TPC и оставляем здоровый парный SM. Текущее чистое состояние — 68 SM (HS58).


- `apply_vbios_override_stageA2_test.ps1` - apply VBIOS v2 override + Stage A2 RM keys (dry-run by default; `-Execute` to apply). VBIOS override v2 includes both J6 HDMI and J3 DP tables.
- `rollback_vbios_override_test.ps1` - remove override/test keys, restore baseline.
- `apply_stageC_gsp_modes_test.ps1` - experimental GSP mode switch; not needed for the working route (Default/HostRM gave Code 43 on 621.47).
- `win_step5b_replay.py` - volatile post-boot replay of PMGR/DispPLL/UPHY (`--execute`); required after each Windows boot with GSP mode (for both HDMI and DP).
- `win_uphy_dp_switch.py` - switch UPHY pad PADLINK_F to DisplayPort for J3 (`0x611754 = (old & 0xFCFFFFFE) | 0x02000000` → `0xA2000000`).
- `win_uphy_hdmi_switch.py` - switch UPHY pad PADLINK_F to HDMI for J6 (`0x611754 = 0xA2000001`).
- `display_profile.txt` - output profile used by `display_auto_start.ps1`: `DP` (default, J3), `HDMI` (J6 fallback), or `DP_ONCE` (one-shot DP test, then automatically reverts to `HDMI`). Both connectors share the single UPHY switch, so only one is active at a time.
- `win_ss_unlock.py` — волатильный FEAT `SS0/SS1` SM-speed/Tensor unlock через inpoutx64 BAR0 MMIO (`PLM=0xFFFFFFFF`, `SS0=0x88888888`, `SS1=0x00000008`, `READOUT1=0`); вызывается из `gen3_auto_start.ps1` перед `win_gen3_auto.py` (нужен в Gen3-режиме, потому что `50HX Gen2 Auto` выключен).
- `win_gen2_kick.py` (uses `win_retrain.py`) - Windows-stage PCIe Gen2 policy + single link retrain, plus volatile SS0/SS1 compute unlock (FP32 ~13.3 TFLOPS, FP16 Tensor dense ~106.8 TFLOPS). Run elevated after driver load.
- `gen2_auto_start.ps1`, `register_gen2_task.ps1` - scheduled task `50HX Gen2 Auto` (AtStartup, 20 s delay, SYSTEM) that waits for `nvlddmkm`/`nvidia-smi` and runs `win_gen2_kick.py` on every Windows start.
- `display_auto_start.ps1`, `register_display_task.ps1` - scheduled task `50HX Display Auto` (AtStartup, 30 s delay, SYSTEM) that waits for the driver, runs `win_step5b_replay.py --execute` (up to 2 attempts), then applies the selected display profile (`win_uphy_dp_switch.py` or `win_uphy_hdmi_switch.py`) on every Windows start.
- `win_pdisp_v2_read_fixed.py`, `win_hdmi_extra_probe.py` - read-only diagnostics.
- `registry_gpu_0003_snapshot_20261228_pre_override_baseline.json` - **baseline snapshot taken BEFORE applying the override** (no `vbios`, no Stage A2 keys, `EnableMsHybrid=1`); not the final working configuration.
- `patch_nvlddmkm_hostrm.py` - experimental host-RM KernelDisplay patch (not used in the final working route; V1 caused boot loop; V2 adds P0).
