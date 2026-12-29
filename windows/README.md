# Windows scripts

- `apply_vbios_override_stageA2_test.ps1` — apply VBIOS v2 override + Stage A2 RM keys (dry-run by default; `-Execute` to apply).
- `rollback_vbios_override_test.ps1` — remove override/test keys, restore baseline.
- `apply_stageC_gsp_modes_test.ps1` — experimental GSP mode switch; not needed for the working route (Default/HostRM gave Code 43 on 621.47).
- `win_step5b_replay.py` — volatile post-boot replay of PMGR/DispPLL/UPHY (`--execute`); required after each Windows boot with GSP mode.
- `win_uphy_hdmi_switch.py` — switch UPHY pad to HDMI (`0x611754 = 0xA2000001`).
- `win_gen2_kick.py` (uses `win_retrain.py`) — Windows-stage PCIe Gen2 policy + single link retrain, plus volatile SS0/SS1 compute unlock (FP32 ~13.3 TFLOPS, FP16 Tensor dense ~106.8 TFLOPS). Run elevated after driver load.
- `gen2_auto_start.ps1`, `register_gen2_task.ps1` — scheduled task `50HX Gen2 Auto` (AtStartup, 20 s delay, SYSTEM) that waits for `nvlddmkm`/`nvidia-smi` and runs `win_gen2_kick.py` on every Windows start (registered on the test unit).
- `display_auto_start.ps1`, `register_display_task.ps1` — scheduled task `50HX Display Auto` (AtStartup, 30 s delay, SYSTEM) that waits for the driver, runs `win_step5b_replay.py --execute` (up to 2 attempts) then `win_uphy_hdmi_switch.py` on every Windows start (registered on the test unit).
- `win_pdisp_v2_read_fixed.py`, `win_hdmi_extra_probe.py` — read-only diagnostics.
- `registry_gpu_0003_snapshot_20261228_pre_override_baseline.json` — **baseline snapshot taken BEFORE applying the override** (no `vbios`, no Stage A2 keys, `EnableMsHybrid=1`); not the final working configuration.
- `patch_nvlddmkm_hostrm.py` — experimental host-RM KernelDisplay patch (not used in the final working route; V1 caused boot loop; V2 adds P0).
