# J3 DisplayPort 1.4 (IFPE) — BOM, pinout and board notes

Reference boardview: PG150 / `PG150C03.cad`. J3 is the **DP-E** connector footprint on the **TOP** side near the IO bracket (second slot from the bottom, between J6 HDMI and J4); most passives and transistors are on the **BOTTOM** side.

**Verified on the test unit:** J3 DisplayPort output works at **2560×1440 @ 200 Hz (native) and 245 Hz (OC)** on Titan Army KG277R with HS56 + VBIOS override v2 + `DP` display profile. U5, Q856/Q857 and R1601 are **not populated** on the test unit and are not required for a native DP monitor (see notes below).

## 1. J3 pinout (20-pin DisplayPort + shell)

| Pin | Signal | Net | Connects to |
|---:|---|---|---|
| 1 | Lane 0+ | `IFPE_L0_C` | `C47.2` (`C47.1` → GPU `G1.BN26 IFPE_L0`) |
| 2 | GND | GND | — |
| 3 | Lane 0− | `IFPE_L0_C*` | `C46.2` (`C46.1` → GPU `G1.BP26 IFPE_L0*`) |
| 4 | Lane 1+ | `IFPE_L1_C` | `C41.2` (`C41.1` → GPU `G1.BU26 IFPE_L1`) |
| 5 | GND | GND | — |
| 6 | Lane 1− | `IFPE_L1_C*` | `C40.2` (`C40.1` → GPU `G1.BT26 IFPE_L1*`) |
| 7 | Lane 2+ | `IFPE_L2_C` | `C39.2` (`C39.1` → GPU `G1.BR24 IFPE_L2`) |
| 8 | GND | GND | — |
| 9 | Lane 2− | `IFPE_L2_C*` | `C38.2` (`C38.1` → GPU `G1.BT24 IFPE_L2*`) |
| 10 | Lane 3+ | `IFPE_L3_C` | `C36.2` (`C36.1` → GPU `G1.BU23 IFPE_L3`) |
| 11 | GND | GND | — |
| 12 | Lane 3− | `IFPE_L3_C*` | `C35.2` (`C35.1` → GPU `G1.BT23 IFPE_L3*`) |
| 13 | CONFIG1 | `DPE_MODE_C` | `R1584.2`, `R1599.1` (1 MΩ → GND) |
| 14 | CONFIG2 / CEC | `DPE_CEC` | `R1601` 5.1 MΩ → GND (optional) |
| 15 | AUX CH+ | `IFPE_AUX_CON` | `C2109.2`, `Q856.4` (optional), `D822.1`, `R1636.1` (100 kΩ → GND) |
| 16 | GND | GND | — |
| 17 | AUX CH− | `IFPE_AUX_CON*` | `C2111.2`, `Q857.4` (optional), `D823.1`, `R1639.2` (100 kΩ → `DP_PWR2`) |
| 18 | HPD | `DP_E_HPD_C` | `R1632.2` (0 Ω), `C2110.1` (180/220 pF → GND) |
| 19 | GND | GND | — |
| 20 | DP_PWR | `DP_PWR2` | `C2120.1` (0.1 µF → GND), `U5.1` (optional), `R1639` bias |
| 21–26 | Shell / GND | GND | — |

## 2. Mandatory BOM (populate for J3 DP)

| Ref | Value / part | Layer | Function |
|---|---|---|---|
| **R1368** | **1.00 kΩ 0402** (2× 2 kΩ in parallel = 1.0 kΩ works) | BOTTOM `(1995.7, 2282.3)` | `IFPEF_RSET` (G1.BK24) → GND — **critical IFPE PHY bias** (analog of R1365 for J6) |
| **J3** | `CON_DP_020_SMT_RA_F_B` (20-pin DP SMT right-angle) | TOP `(-1339.6, 1350)` | DP connector |
| **C47, C46, C41, C40, C39, C38, C36, C35** | 0.1 µF 0402 X7R | TOP | 8× lane AC-coupling caps (pin1 GPU side, pin2 J3 side) |
| **C2109, C2111** | 0.1 µF 0402 | BOTTOM | AUX AC-coupling caps (`RQ↔CON`, `RQ*↔CON*`) |
| **Q853** | **dual N-MOS SC70-6 (2N7002DW)** | BOTTOM `(-933.1, 1484.3)` | AUX pass/protection between GPU AUX and C2109/C2111. **Must be populated** — see note below |
| **Q861** | NPN SOT-323 (MMBT3904; pin 1=B, 2=E, 3=C) | BOTTOM `(-1342.5, 1220.5)` | HPD level shift / inverter (open collector) |
| **D822, D823** | ESD diode DFN1006 (BESD0P2RF-02LRH class, polarity-free) | BOTTOM | AUX ESD on `IFPE_AUX_CON/_CON*` |
| **R1632** | 0 Ω 0603 | BOTTOM | HPD series link (`DP_E_HPD_C` ↔ `_R`) |
| **R1640** | 100 kΩ 0402 | BOTTOM | HPD base pulldown (`DP_E_HPD_R_Q` → GND) |
| **R1641** | 100 kΩ 0402 | BOTTOM | HPD series to Q861 base (`_R` ↔ `_R_Q`) — **present on CMP** |
| **R1646** | 10 kΩ 0402 | BOTTOM | pull-up `GPIO18_IFPE_HPD` → `1V8_AON` (HPD collector) |
| **C2110, C2123** | 180–220 pF 0402 | BOTTOM | HPD filter capacitors (`DP_E_HPD_C`, `DP_E_HPD_R` → GND) |
| **R1619, R1608** | 100 kΩ 0402 | BOTTOM | AUX pulldowns GPU side (`IFPE_AUX_GPU/GPU*` → GND) — **present on CMP test unit** |
| **R1636** | 100 kΩ 0402 | BOTTOM | pulldown `IFPE_AUX_CON` → GND |
| **R1639** | 100 kΩ 0402 | BOTTOM | `IFPE_AUX_CON*` → `DP_PWR2` bias |
| **Q858** | dual N-MOS SC70-6 | BOTTOM | `DP_AUX_PROT` gate control — **present on CMP (required; shared with J6)** |
| **R1629, R1642, R1631** | 10 kΩ 0402 | BOTTOM | `DP_AUX_PROT` gate network (Q858 / 12V_F / PS_NV3V3_EN) — verify/populate if missing |
| **C2054, C2095** | 10 nF 0402 | BOTTOM | `DP_AUX_PROT` gate filter — verify/populate if missing |
| **C2120** | 0.1 µF 0402 | BOTTOM | `DP_PWR2` decoupling |

**Q853 — important note:** on our CMP 50HX board **Q853 was unpopulated from the factory** (DNP). It is not an optional part: without Q853 the GPU AUX pins (`G1.BR21/BP21`) are disconnected from `C2109/C2111`/J3, the DP sink is never detected and J3 gives no image. We populated Q853 with a **2N7002DW** (the same dual N-MOS as Q856/Q857/Q839/Q840) and DP immediately trained (up to 2560×1440 @ 245 Hz). Pinout (pin 1 = S1):

| Q853 pin | Net |
|---:|---|
| 1 | `IFPE_AUX_GPU*` (R1608 / G1.BP21) |
| 2 | `DP_AUX_PROT` |
| 3 | `IFPE_AUX_RQ` (C2109.1) |
| 4 | `IFPE_AUX_GPU` (R1619 / G1.BR21) |
| 5 | `DP_AUX_PROT` |
| 6 | `IFPE_AUX_RQ*` (C2111.1) |

The circuit is symmetric (both gates tied to `DP_AUX_PROT`, pairs 1/4 = GPU AUX, 3/6 = RQ), so 2N7002DW can be placed in either 0° or 180° orientation as long as pin 1 lands on pad 1 / pin 4 on pad 4 (i.e. the two 3-pin rows match the pads).

## 3. Optional parts (not required for a native DP monitor)

| Ref | Value | When needed |
|---|---|---|
| **Q856, Q857** | 2N7002DW SC70-6 | AUX bypass switches **across** C2109/C2111 for DP++ / passive HDMI adapters (CONFIG1 high → `IFPE_MODE` high → FETs ON). For a native DP monitor they are OFF and can be left empty. |
| **Q843, Q844**, R1584, R1599, R1557, R1541, R3999, C2050 | MMBT3904 ×2, 10k/1M/100k, 10 nF | `CONFIG1 → IFPE_MODE` chain that drives Q856/Q857 gates only. Has no effect on native DP while Q856/Q857 are not populated. Populate together with Q856/Q857 if DP++ support is wanted. |
| **U5** | SOT23-5 load switch, 3V3 → `DP_PWR2`, EN=`PS_DP_PWR_EN_2` (pins: 1=`DP_PWR2`, 2=GND, 3=`SNN_DP_PWR_OC4`, 4=`PS_DP_PWR_EN_2`, 5=`3V3`) | Supplies 3.3 V to DP pin 20 `DP_PWR2` and R1639 AUX− bias. **Not populated on our test unit**; DP 2560×1440@200/245 works with a standard passive DP cable without it. Populate if you need DP_PWR for active cables/adapters or troubleshooting AUX bias. |
| **R1601** | 5.1 MΩ 0402 | CONFIG2/CEC pulldown — CEC unused, can be left empty. |

## 4. Package pinouts

- **MMBT3904 (`1AM`, SOT-23 / SOT-323):** 1 = Base, 2 = Emitter, 3 = Collector.
  - Q861: 1=`DP_E_HPD_R_Q`, 2=GND, 3=`GPIO18_IFPE_HPD`.
- **2N7002DW (SC70-6 / SOT-363 dual N-MOS):** 1 = S1, 2 = G1, 3 = D2, 4 = S2, 5 = G2, 6 = D1.
  - Q853: 1=`IFPE_AUX_GPU*`, 2=`DP_AUX_PROT`, 3=`IFPE_AUX_RQ`, 4=`IFPE_AUX_GPU`, 5=`DP_AUX_PROT`, 6=`IFPE_AUX_RQ*`.
- **BESD0P2RF-02LRH (DFN1006):** 2 terminals, no polarity.

## 5. Soldering / assembly notes

- J3 is on TOP; all lane caps are TOP; R1368 and all HPD/AUX/mode passives and transistors are BOTTOM (except optional U5 on TOP).
- R1368 must measure **1.00 kΩ** to GND at `G1.BK24` / R1368 pad; without it the IFPE PHY has no bias and high-speed lanes will not work.
- Keep Q841 / R1520 / R1546 removed (J6 HDMI boot fix); do not touch R1365 (IFPC bias) or R1367 (other PHY).
- HPD circuit: `J3.18 → R1632 (0 Ω) → R1641 (100 kΩ) → Q861.1 (B)`, `R1640 100 kΩ` base→GND, `Q861.3 (C) → GPIO18_IFPE_HPD` + `R1646 10 kΩ → 1V8_AON`; `C2110` on connector side, `C2123` on R side.
- AUX circuit: `GPU G1.BR21 → R1619 100 kΩ→GND → Q853.4 (S2)`, `Q853.3 (D2) → IFPE_AUX_RQ → C2109.1`, `C2109.2 → IFPE_AUX_CON → J3.15 + D822 + R1636 100 kΩ→GND`. Negative side mirror: `G1.BP21 → R1608 → Q853.1 (S1)`, `Q853.6 (D1) → IFPE_AUX_RQ* → C2111.1`, `C2111.2 → IFPE_AUX_CON* → J3.17 + D823 + R1639 100 kΩ→DP_PWR2`.
- After soldering (power off) verify: no shorts on J3 lanes/AUX/HPD/DP_PWR2; R1368 = 1 kΩ; lane caps continuity `<1 Ω` from J3 pins to caps and from caps to GPU balls; HPD/AUX continuity per the tables above.

## 6. Software support for J3 DP

- **UEFI:** HS56 (same payload as for J6 HDMI) — it does not touch `UPHY_CFG_CTRL (0x611754)`; after GSP reset the default is DP mode `0xA0000000`, J3 route `0x612508 = 0x801` (IFPE link A → SOR0).
- **VBIOS override v2:** already contains J3 DP tables — DCB[1] = `0x04822F76 / 0x04600010` (DP, OR=4/IFPE, AUX4/CCB7, connector 2, HBR3 ×4), Connector[2] = `0x01000246` (HPD_E/GPIO18), DP info/LEVELS from FE. No v3 needed.
- **Windows:** `win_step5b_replay.py --execute` is required after every boot (GSP resets DispPLL/UPHY). Then select output profile in `C:\TEST\display_profile.txt`:
  - `DP` → `win_uphy_dp_switch.py` writes `(old & 0xFCFFFFFE) | 0x02000000` → **`0xA2000000`** (PADLINK_F switch to DP);
  - `HDMI` → `win_uphy_hdmi_switch.py` writes `0xA2000001` (J6 HDMI);
  - `DP_ONCE` → run DP once and automatically revert to `HDMI` for the next boot.
  Both connectors stay usable one at a time (UPHY `SWITCH_MODE` is a single global switch). `display_auto_start.ps1` (scheduled task `50HX Display Auto`) runs replay + the selected profile switch automatically at Windows startup.
