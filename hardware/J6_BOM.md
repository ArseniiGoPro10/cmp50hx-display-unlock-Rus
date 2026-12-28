# J6 HDMI (IFPC link A) BOM and board notes

Reference boardview: PG150 / `PG150C03.cad`. J6 is on the top side; all passives and transistors below are on the bottom side.

## Critical PHY bias resistor

| Ref | Value | Net / location | Status on CMP |
|---|---|---|---|
| **R1365** | **1.00 kΩ 0402** | `IFPC_RSET` (G1.BK27) ↔ GND, bottom `(2035.039, 2258.268)` | **DNP on CMP — MUST be populated** |
| R1368 | 1.00 kΩ 0402 | `IFPEF_RSET` ↔ GND, bottom `(1995.669, 2282.284)` | Needed later for J3 DP (IFPE) |
| R1367 | 1.00 kΩ 0402 | `IFPAB_RSET` ↔ GND, bottom `(1997.756, 2100.079)` | Not needed for J6/J3 |

Without R1365 the IFPC TMDS/DP PHY has no bias current and produces no TMDS output even with SOR1/HEAD0/HDMI registers fully active.

Temporary fix used: two 2 kΩ 0402 in parallel = 1.0 kΩ.

## TMDS chain

`GPU ball` → `C2080–C2087 (0.1 µF)` → node `_C1` (`R1591–R1598` 510 Ω to beads + `R1621–R1628` series) → `J6 pin`

| J6 pin | Signal | C | R pull-down | LB | R series |
|---|---|---|---|---|---|
| 12 | TXC− | C2080 | R1591 | LB805 | R1621 |
| 10 | TXC+ | C2081 | R1592 | LB806 | R1622 |
| 9 | TXD0− | C2082 | R1593 | LB807 | R1623 |
| 7 | TXD0+ | C2083 | R1594 | LB808 | R1624 |
| 6 | TXD1− | C2084 | R1595 | LB809 | R1625 |
| 4 | TXD1+ | C2085 | R1596 | LB810 | R1626 |
| 3 | TXD2− | C2086 | R1597 | LB811 | R1627 |
| 1 | TXD2+ | C2087 | R1598 | LB812 | R1628 |

- `C2080–C2087`: 0.1 µF X7R 0402.
- `R1591–R1598`: 510 Ω 0402.
- `LB805–LB812`: BLM15AG601SN1D (ferrite beads, DCR < 1 Ω — not 600 Ω resistors).
- `R1621–R1628`: 0 Ω solder bridges in the tested build — works at **2560×1440 @ 144 Hz**. **5.6 Ω** is the BOM value (reference 6.04 Ω) for extra signal-integrity margin at higher TMDS rates; optional, not required for 1440p144.
- `Q851`: 2N7002 SOT-23, pin1 gate=`NV3V3`, pin2 source=`GND`, pin3 drain=`HDMI_PD_1` (pulls the 499/510 Ω pulldown node to GND).
- `C2070–C2077` belong to the alternative DP J2 path, not J6.

## DDC / HPD / AUX

- DDC: `J6.15/16` → `Q839/Q840` (2N7002DW) → `R1582/R1583` 2 kΩ to `DDC_5V`; `D816/D817` bidirectional ESD (BESD0P2RF-02LRH, orientation irrelevant); `R1589/R1590` 100 kΩ; `C2046/C2055` 0.1 µF; `C2054/C2056` 10 nF; `R1566` 10 kΩ + `R4030` 100 kΩ; `R1543/R1526` 10 kΩ; `C2121` 100 pF; `U825` DDC_5V switch.
- HPD: `J6.19` → `R1634` 0 Ω 0603 → `R1647/R1648` 100 kΩ + `Q860` 2N7002 → `R1644` 10 kΩ to `1V8_AON`; `C2114/C2122` 180 pF to GND.
- **Do not populate Q841, R1520, R1546** for the working configuration. `Q841` (plus `R1631` gate pull-up to 12 V and `R1543/R1526` to 3.3 V) pulls GPU AUX/strap pins high during power-on, preventing VBIOS POST (`GFW=0xBADF5108`, Windows Code 43). Q841 is AUX protection for the IFPC DP path, not needed for HDMI TMDS.
- Keep DNP: `Q845`, `Q852`, `R1575`, `R1605`, `R1559`, `R1524`, `R1536`, `R1533`, `R1525`, `R1390`, `R4019`, `R1618`, `U819`, `U820`.

## Complete final component status (working configuration)

### Present / populate

| Ref | Value | Role |
|---|---|---|
| **R1365** | **1.00 kΩ 0402** (two 2 kΩ parallel used) | **IFPC_RSET — critical PHY bias; DNP from factory, MUST add** |
| J6 | HDMI 19-pin SMT connector | replaced with known-good connector |
| Q851, Q860 | 2N7002 (`702`), SOT-23 | HDMI_PD_1 pulldown switch, HPD level shifter |
| Q839, Q840 | 2N7002DW, SOT-363 | DDC pass/level-shift pair |
| D816, D817 | BESD0P2RF-02LRH DFN1006 | DDC ESD (bidirectional, no polarity) |
| C2080–C2087 | 0.1 µF 0402 X7R | TMDS AC coupling (8 pcs) |
| R1621–R1628 | 0 Ω solder bridges in tested build (works at 1440p144); 5.6 Ω 0402 is the BOM/reference value for extra margin | TMDS series damping (8 pcs) |
| R1591–R1598 | 510 Ω 0402 | TMDS pulldowns (8 pcs) |
| LB805–LB812 | BLM15AG601SN1D 0402 ferrite | TMDS pulldown bias beads (8 pcs) |
| C2046, C2055 | 0.1 µF 0402 | DDC/AUX coupling |
| C2054, C2056 | 10 nF 0402 | gate filter (Q841 side / Q839-Q840) |
| C2121 | 100 pF 0402 | DDC_5V filter |
| C2114, C2122 | 180 pF 0402 (ref 220 pF) | HPD filters |
| R1582, R1583 | 2 kΩ 0402 | DDC pull-ups to DDC_5V |
| R1589, R1590 | 100 kΩ 0402 | weak DDC bias |
| R1566 | 10 kΩ 0402 | Q839/Q840 gate pull-up to 12 V (with R4030 divider) |
| R4030 | 100 kΩ 0402 | Q839/Q840 gate pulldown |
| R1543, R1526 | 10 kΩ 0402 | Q-side AUX bias to 3V3 |
| R1631 | 10 kΩ 0402 | DP_AUX_PROT gate pull-up (present; Q841 side) |
| R1647, R1648 | 100 kΩ 0402 | Q860 HPD gate bias |
| **R1644** | **10 kΩ 0402** | Q860 drain pull-up to 1V8_AON (needed for HPD; restored) |
| R1634 | 0 Ω 0603 | HPD series bridge |

### Already on the CMP board (do not re-add)

| Ref | Value | Role |
|---|---|---|
| U825 | SOT23-5 | DDC_5V load switch |
| C2116 | 10 µF 0805 | DDC_5V bulk |
| C2112 | 4.7 µF 0603 | DDC_5V bulk |
| C2108 | 220 pF 0402 | DDC_5V filter |
| R1612 | 0 Ω 0402 | DDC5V_EN link |
| Q858, R1641, R1643 | present | DP/AUX protection & related; leave alone |

### Deliberately removed / DNP

| Ref | Reason |
|---|---|
| **Q841** | **removed** — pulls GPU AUX/strap pins via 12 V gate / 3V3 pull-ups and breaks boot (GFW 0xBADF5108 / Code 43) |
| **R1520, R1546** | **removed** — 100 kΩ on GPU IFPC_AUX/AUX* pins; keep off with Q841 |
| Q845, Q852 | not used |
| R1575, R1605 | optional gate / DDC enable pull-ups; not needed |
| R1559, R1524, R1536, R1533, R1525 | bypass links; DNP |
| R1390, R4019, R1618 | alternate DDC_5V feed links; DNP |
| U819, U820 | alternate power switches; absent / DNP |
| R1367 | 1 kΩ IFPAB_RSET — other PHY, not needed for J6 |
| R1368 | 1 kΩ IFPEF_RSET — **needed later for J3 DP (IFPE)**, not for J6 |

## J3 DP (current work in progress — 2K 245 Hz target)

J3 is DP-E on IFPE link A; HPD = GPIO18 (`HOTPLUG_E`), AUX = AUX4 / CCB[7]. Needs J3 connector + full DP BOM and **R1368 (1 kΩ, `IFPEF_RSET`)** for IFPE PHY bias. This is the active next stage: HDMI J6 already works at **2560×1440 @ 144 Hz**, while J3 DP 1.4 is being prepared for **2K 245 Hz** (KG277R overclock mode).
