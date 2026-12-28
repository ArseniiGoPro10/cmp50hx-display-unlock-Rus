#!/usr/bin/env python3
"""READ-ONLY corrected BAR0 dump for CMP 50HX after v2. NOT auto-run.

Fixes the bug in win_pdisp_v2_read.py: the SOR loop read physical address
(0x61C000+...) instead of BAR0+0x61C000+..., returning system-RAM ASCII.
Also reads DispPLL/UPHY/SW_SYS_CAP mirror state to check whether the UEFI
Step-5B (CMP40HX 7-gate) init ever ran.

Run (elevated, only with He's GO):
    python C:\TEST\win_pdisp_v2_read_fixed.py
Writes only C:\TEST\win_pdisp_v2_read_fixed_log.txt; no GPU writes.
"""
import os
import sys
import time

sys.path.insert(0, r"C:\TEST")
import win_retrain as w

LOG = r"C:\TEST\win_pdisp_v2_read_fixed_log.txt"


def main():
    w._logf = open(LOG, "w", encoding="utf-8")
    w.log("=== PDISP_V2_READ_FIXED admin=%d ===" % int(w.is_admin()))
    if not w.is_admin():
        return 2
    created, copied, handles = [], [], []
    wh = th = None
    try:
        w.ensure_drivers(created, copied)
        for _ in range(50):
            try:
                if wh is None:
                    wh = w.open_device(r"\\.\WinRing0_1_2_0"); handles.append(wh)
                if th is None:
                    th = w.open_device(r"\\.\ThrottleStop"); handles.append(th)
                if wh and th:
                    break
            except Exception:
                pass
            time.sleep(0.1)
        gpu = w.find_gpu(wh)
        bar0raw = w.pci_rd32(wh, gpu, 0x10)
        bar0 = (((w.pci_rd32(wh, gpu, 0x14) << 32) | (bar0raw & 0xFFFFFFF0))
                if (bar0raw & 0x6) == 0x4 else (bar0raw & 0xFFFFFFF0))
        w.log("GPU=0x%x BAR0=0x%x" % (gpu, bar0))

        regs = [
            (0x000200, "PMC"),
            (0x0000E808, "DISP_PLL_PWR_0E808"),
            (0x0000E8C0, "DISP_PLL_CTL_0E8C0"),
            (0x0000E8D0, "DISP_PLL_STAT_0E8D0"),
            (0x0000E5C8, "PMGR_E5C8"),
            (0x0000E2E0, "PMGR_E2E0"),
            (0x0000E2E4, "PMGR_E2E4"),
            (0x00118FBC, "SCI_FBC_118FBC"),
            (0x000211A4, "FUSE_OPT_SEC_UPHY_WR_SECURE"),
            (0x00137270, "PMGR_137270"),
            (0x00137180, "PMGR_137180"),
            # Display caps / mirrors / claim
            (0x00610000, "PDISP_MAIN"),
            (0x00610018, "PDISP_IPVER"),
            (0x00610060, "HW_SYS_CAP"),
            (0x00610064, "HW_SYS_CAPB"),
            (0x00610068, "PDISP_68"),
            (0x00610070, "PDISP_70"),
            (0x00610074, "PDISP_74"),
            (0x00610078, "PDISP_78"),
            (0x00640000, "SW_SYS_CAP"),
            (0x00640004, "SW_SYS_CAPB"),
            (0x00640008, "SW_68"),
            (0x0064000C, "SW_70"),
            (0x006254E8, "VGA_CLAIM_6254E8"),
            # UPHY calibration state
            (0x0061171C, "UPHY_CTL_61171C"),
            (0x00611744, "UPHY_SEC_PLM_611744"),
            (0x00611748, "UPHY_SEC_PARAM_611748"),
            (0x00611750, "UPHY_SEC_DATA_611750"),
            (0x00611754, "UPHY_CFG_CTRL_611754"),
            (0x00611758, "UPHY_CFG_STATUS_611758"),
            # Routes (IFPA/IFPC/IFPE link A/B) + head/sor clocks
            (0x00612308, "ROUTE_IFPA_A"),
            (0x00612388, "ROUTE_IFPA_B"),
            (0x00612508, "ROUTE_IFPC_A"),
            (0x00612588, "ROUTE_IFPC_B"),
            (0x00612608, "ROUTE_IFPE_A"),
            (0x00612688, "ROUTE_IFPE_B"),
            (0x00612300, "CLK_SOR0"),
            (0x00612B00, "CLK_SOR1"),
            (0x00613300, "CLK_SOR2"),
            (0x00613B00, "CLK_SOR3"),
            # HDMI SF/GCP for head0..3
            (0x006F00C0, "SF_HDMI_GCP_CTRL_H0"),
            (0x006F00CC, "SF_HDMI_GCP_SUBPACK_H0"),
            (0x006F04C0, "SF_HDMI_GCP_CTRL_H1"),
            (0x006F08C0, "SF_HDMI_GCP_CTRL_H2"),
            (0x006F0CC0, "SF_HDMI_GCP_CTRL_H3"),
        ]
        for off, name in regs:
            try:
                w.log("%-28s 0x%06x = %08x" % (name, off, w.ts_read(th, bar0 + off)))
            except Exception as e:
                w.log("%-28s 0x%06x ERR %r" % (name, off, e))

        # Corrected SOR reads: BAR0 + SOR base + rel (the previous script forgot BAR0 here!)
        for sid in range(4):
            base = 0x61C000 + sid * 0x800
            for rel, nm in [
                (0x000, "CAP"), (0x004, "PWR"), (0x008, "TEST"),
                (0x00C, "PLL0"), (0x010, "PLL1"), (0x014, "PLL2"),
                (0x018, "U18"), (0x01C, "U1C"), (0x028, "U28"), (0x02C, "U2C"),
                (0x030, "U30"), (0x034, "U34"),
                (0x10C, "DP_LINKCTL"), (0x130, "PADCTL_130"), (0x138, "SUB_A_138"),
                (0x1B0, "PADCTL_1B0"), (0x1B8, "PLL4"), (0x1BC, "U1BC"),
                (0x5BC, "HDMI2_CTRL_SCDC"),
            ]:
                try:
                    w.log("SOR%d+%03x %-16s 0x%06x = %08x" % (
                        sid, rel, nm, base + rel, w.ts_read(th, bar0 + base + rel)))
                except Exception as e:
                    w.log("SOR%d+%03x %-16s ERR %r" % (sid, rel, nm, e))

        # Full SOR0 low-window dump 0x000..0x23C step 4 (read-only) to identify TMDS/HDMI/PAD regs
        for rel in range(0x000, 0x240, 4):
            try:
                w.log("SOR0_DUMP +%03x = %08x" % (rel, w.ts_read(th, bar0 + 0x61C000 + rel)))
            except Exception as e:
                w.log("SOR0_DUMP +%03x ERR %r" % (rel, e))

        w.log("=== DONE ===")
    except Exception as e:
        w.log("EXC %r" % (e,))
    finally:
        for h in handles:
            try:
                w.close_handle(h)
            except Exception:
                pass
        if created or copied:
            try:
                w.cleanup_drivers(created, copied)
            except Exception as e:
                w.log("CLEANUP %r" % (e,))
        if w._logf:
            w._logf.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
