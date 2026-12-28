# Reddit post (EN)

Suggested subreddits: r/pcmasterrace, r/nvidia, r/LocalLLaMA, r/homelab

Title: First public display output on NVIDIA CMP 50HX (TU102): 2560x1440 @ 144 Hz over HDMI, no SPI reflash and no driver patch

Body:
We got a display-less NVIDIA CMP 50HX (TU102, 10 GB) to output 2560x1440 @ 144 Hz over HDMI on a Titan Army KG277R.

No SPI VBIOS reflash. No nvlddmkm.sys patch. The original CMP VBIOS stays in the flash, no fuses burned.

How the chain works:
1. Hardware: populate the unpopulated J6 HDMI output (PG150 reference) and - the key part - add the missing PHY bias resistor R1365 (1 kOhm, IFPC_RSET). Without R1365 the IFPC TMDS PHY gives no output at all even when every SOR/HEAD/HDMI register is active.
2. UEFI: custom HS51 payload opens 7 fuse gates (including PMGR E5C4/E2B0/E2B4), writes TU102 FE/EVGA PMGR values, initializes DispPLL (locks E8D0 bit4), mirrors SW_SYS_CAP, releases VGA claim 0x6254E8 and runs the 66-word UPHY calibration.
3. Windows: a software VBIOS override (328704-byte active bank with DCB/Connector/GPIO/BIT display tables) is passed via the official registry `vbios` value + RM display keys. Driver is stock 621.47 GSP with only device IDs added.
4. Because GSP resets DispPLL during Windows boot, a small Windows Step-5B replay re-locks DispPLL and re-runs UPHY, then one register switches UPHY pad from DP to HDMI (0x611754).

Gotchas found on the way:
- Populating Q841 / R1520 / R1546 pulls GPU AUX/strap pins through the DP_AUX_PROT path and breaks VBIOS POST (GFW=0xBADF5108, Code 43) - they must be removed.
- The CMP PCB leaves R1365 unpopulated.
- Q851 is an N-MOS 2N7002 and pulls the 510 Ohm HDMI pulldown rail to GND, not 3.3 V.

Proof: 2560x1440 @ 144 Hz on KG277R in Windows settings + GPU-Z showing TU102/10 GB, Hardware photos, HS51/replay logs.

Repo (English): https://github.com/ArseniiGoPro10/cmp50hx-display-unlock
Russian mirror: https://github.com/ArseniiGoPro10/cmp50hx-display-unlock-Rus

Status: J6 HDMI is working now. J3 DisplayPort 1.4 (for 2K 245 Hz on KG277R) is the next step and needs the J3 connector/BOM + R1368 (IFPEF_RSET).

Tested on Windows 11, driver 621.47, KG277R. This is hobby/research on personally owned hardware.
