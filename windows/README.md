# Windows scripts

> [!WARNING]
> **PCIe Gen3 x16 — экспериментально и сейчас душит производительность в играх; пока используем Gen2 x16 (31.12.2026).**
> На тестовом экземпляре включение Gen3 x16 (HS58 + `50HX Gen3 Auto`) вызвало сильную просадку в бенчмарке Bright Memory Infinite RT (2560×1440, RTX High, DLSS Performance): средний FPS упал с **66.80** (Gen2 x16, 68 SM) до **20.69** (Gen3 x16, те же 68 SM). Количество SM (68), скорость RT (~8.3 G ray/s), корректность DXR, частоты (~1860 МГц / 150 Вт) и реальное состояние линка (Gen3 x16, GPU `LnkSta=0x1103`, root `0xd103`) при этом были в норме. Возврат на **Gen2 x16** (выключить `50HX Gen3 Auto`, включить `50HX Gen2 Auto`) вернул бенчмарк к **средним 58.45 FPS на 2560×1440** и **89.32 FPS на 1920×1080** (остаточный разброс, вероятно, из-за CPU/фоновых задач на i5-6500). **Причина просадки на Gen3 выясняется.** До решения используем **HS58 с Gen2** (`50HX Gen3 Auto` Disabled, `50HX Gen2 Auto` Ready) или HS57; **не оставлять `50HX Gen3 Auto` включённым**.


- `apply_vbios_override_stageA2_test.ps1` - apply VBIOS v2 override + Stage A2 RM keys (dry-run by default; `-Execute` to apply). VBIOS override v2 includes both J6 HDMI and J3 DP tables.
- `rollback_vbios_override_test.ps1` - remove override/test keys, restore baseline.
- `apply_stageC_gsp_modes_test.ps1` - experimental GSP mode switch; not needed for the working route (Default/HostRM gave Code 43 on 621.47).
- `win_step5b_replay.py` - volatile post-boot replay of PMGR/DispPLL/UPHY (`--execute`); required after each Windows boot with GSP mode (for both HDMI and DP).
- `win_uphy_dp_switch.py` - switch UPHY pad PADLINK_F to DisplayPort for J3 (`0x611754 = (old & 0xFCFFFFFE) | 0x02000000` → `0xA2000000`).
- `win_uphy_hdmi_switch.py` - switch UPHY pad PADLINK_F to HDMI for J6 (`0x611754 = 0xA2000001`).
- `display_profile.txt` - output profile used by `display_auto_start.ps1`: `DP` (default, J3), `HDMI` (J6 fallback), or `DP_ONCE` (one-shot DP test, then automatically reverts to `HDMI`). Both connectors share the single UPHY switch, so only one is active at a time.
- `win_gen2_kick.py` (uses `win_retrain.py`) - Windows-stage PCIe Gen2 policy + single link retrain, plus volatile SS0/SS1 compute unlock (FP32 ~13.3 TFLOPS, FP16 Tensor dense ~106.8 TFLOPS). Run elevated after driver load.
- `gen2_auto_start.ps1`, `register_gen2_task.ps1` - scheduled task `50HX Gen2 Auto` (AtStartup, 20 s delay, SYSTEM) that waits for `nvlddmkm`/`nvidia-smi` and runs `win_gen2_kick.py` on every Windows start.
- `display_auto_start.ps1`, `register_display_task.ps1` - scheduled task `50HX Display Auto` (AtStartup, 30 s delay, SYSTEM) that waits for the driver, runs `win_step5b_replay.py --execute` (up to 2 attempts), then applies the selected display profile (`win_uphy_dp_switch.py` or `win_uphy_hdmi_switch.py`) on every Windows start.
- `win_pdisp_v2_read_fixed.py`, `win_hdmi_extra_probe.py` - read-only diagnostics.
- `registry_gpu_0003_snapshot_20261228_pre_override_baseline.json` - **baseline snapshot taken BEFORE applying the override** (no `vbios`, no Stage A2 keys, `EnableMsHybrid=1`); not the final working configuration.
- `patch_nvlddmkm_hostrm.py` - experimental host-RM KernelDisplay patch (not used in the final working route; V1 caused boot loop; V2 adds P0).
