#!/usr/bin/env python3
"""READ-ONLY extra HDMI/TMDS probe for CMP 50HX after Step-5B replay.

Why: the existing win_pdisp_v2_read_fixed.py dump does not cover
  - the J6 route register for DCB or=2 (0x612408/0x612488; the old script read
    0x612508/0x612588, which is the or=4 pad macro block, per nouveau
    gm200_sor_route_set: moff = __ffs(or)*0x100; __ffs(2)=1 -> 0x612308+0x100),
  - head0 HDMI control 0x6165c0 (bit30 = HDMI enable per nouveau
    gv100_sor_hdmi_ctrl, mask 0x401f007f),
  - SF_HDMI AVI/VSI/ACR blocks 0x6f0000.. / 0x6f0080 / 0x6f0100..,
  - head0 timing / line counters (0x616330/0x616334), RG block,
  - the other or=1..4 route registers.

This script only READS MMIO (WinRing0/ThrottleStop are loaded temporarily and
removed in finally, same mechanism as win_pdisp_v2_read_fixed.py). No GPU
writes. Writes only:
  C:\\TEST\\win_hdmi_extra_probe_log.txt
  C:\\TEST\\win_hdmi_extra_probe.json

Run elevated, only with He's GO:
  python C:\\TEST\\win_hdmi_extra_probe.py
"""
import ctypes
import json
import os
import sys
import time

sys.path.insert(0, r"C:\TEST")
import win_retrain as w

LOG = r"C:\TEST\win_hdmi_extra_probe_log.txt"
JSON_OUT = r"C:\TEST\win_hdmi_extra_probe.json"

REGS = [
    # base state
    (0x0000E8C0, "DISP_PLL_CTL"), (0x0000E8D0, "DISP_PLL_STAT"),
    (0x00137270, "PMGR_137270"), (0x0000E5C8, "PMGR_E5C8"),
    (0x00610000, "PDISP_MAIN"), (0x00610078, "PDISP_78"),
    (0x006254E8, "VGA_CLAIM"),
    # all OR route blocks: 0x612308 + or_index*0x100 (+0x80 link B)
    (0x00612308, "ROUTE_OR1_A"), (0x00612388, "ROUTE_OR1_B"),
    (0x00612408, "ROUTE_OR2_A_J6"), (0x00612488, "ROUTE_OR2_B_J6"),
    (0x00612508, "ROUTE_OR4_A"), (0x00612588, "ROUTE_OR4_B"),
    (0x00612608, "ROUTE_OR8_A_J3"), (0x00612688, "ROUTE_OR8_B_J3"),
    (0x00612708, "ROUTE_OR16_A"), (0x00612788, "ROUTE_OR16_B"),
    (0x00612300, "CLK_SOR0"), (0x00612B00, "CLK_SOR1"),
    (0x00613300, "CLK_SOR2"), (0x00613B00, "CLK_SOR3"),
    # SOR1 active block
    (0x0061C800, "SOR1_CAP"), (0x0061C804, "SOR1_PWR"), (0x0061C808, "SOR1_TEST"),
    (0x0061C80C, "SOR1_PLL0"), (0x0061C810, "SOR1_PLL1"), (0x0061C814, "SOR1_PLL2"),
    (0x0061C818, "SOR1_18"), (0x0061C81C, "SOR1_1C"),
    (0x0061C828, "SOR1_28"), (0x0061C830, "SOR1_30"), (0x0061C834, "SOR1_34"),
    (0x0061C930, "SOR1_PADCTL130"), (0x0061C938, "SOR1_SUBA138"),
    (0x0061C9B0, "SOR1_PADCTL1B0"), (0x0061C9B8, "SOR1_PLL4"),
    (0x0061CDBC, "SOR1_HDMI2_CTRL_SCDC"),
    # head0 timing / HDMI control (head0 base 0x616000, hoff=0)
    (0x00616000, "HEAD0_000"), (0x00616004, "HEAD0_004"), (0x00616008, "HEAD0_008"),
    (0x0061600C, "HEAD0_00C"), (0x00616010, "HEAD0_010"), (0x00616014, "HEAD0_014"),
    (0x00616300, "HEAD0_RG_300"), (0x00616304, "HEAD0_RG_304"),
    (0x00616308, "HEAD0_RG_308"), (0x0061630C, "HEAD0_RG_30C"),
    (0x00616310, "HEAD0_RG_310"), (0x0061632C, "HEAD0_RG_32C"),
    (0x00616528, "HEAD0_HDA_528"), (0x00616550, "HEAD0_550"),
    (0x00616560, "HEAD0_560"), (0x00616568, "HEAD0_568"), (0x0061656C, "HEAD0_56C"),
    (0x006165C0, "HEAD0_HDMI_CTRL_5C0"), (0x006165C4, "HEAD0_5C4"),
    (0x006165C8, "HEAD0_5C8"), (0x006165CC, "HEAD0_5CC"),
    # SF_HDMI head0 (hdmi=0)
    (0x006F0000, "HDMI_AVI_CTRL"), (0x006F0004, "HDMI_AVI_004"),
    (0x006F0008, "HDMI_AVI_HDR"), (0x006F000C, "HDMI_AVI_SUB0L"),
    (0x006F0010, "HDMI_AVI_SUB0H"), (0x006F0014, "HDMI_AVI_SUB1L"),
    (0x006F0018, "HDMI_AVI_SUB1H"), (0x006F001C, "HDMI_AVI_01C"),
    (0x006F0080, "HDMI_ACR_080"), (0x006F0084, "HDMI_084"),
    (0x006F00C0, "HDMI_GCP_CTRL"), (0x006F00C4, "HDMI_GCP_0C4"),
    (0x006F00CC, "HDMI_GCP_SUBPACK"),
    (0x006F0100, "HDMI_VSI_CTRL"), (0x006F0104, "HDMI_VSI_104"),
    (0x006F0108, "HDMI_VSI_HDR"), (0x006F010C, "HDMI_VSI_SUB0L"),
    (0x006F0110, "HDMI_VSI_SUB0H"), (0x006F0124, "HDMI_VSI_124"),
    # UPHY state
    (0x0061171C, "UPHY_CTL"), (0x00611744, "UPHY_SEC_PLM"),
    (0x00611748, "UPHY_SEC_PARAM"), (0x00611750, "UPHY_SEC_DATA"),
    (0x00611754, "UPHY_CFG_CTRL"), (0x00611758, "UPHY_CFG_STATUS"),
    (0x000211A4, "FUSE_OPT_SEC_UPHY_WR_SECURE"),
]


def main():
    w._logf = open(LOG, "w", encoding="utf-8")
    w.log("=== HDMI_EXTRA_PROBE %s admin=%d (read-only) ===" % (
        time.strftime("%Y-%m-%d %H:%M:%S"), int(w.is_admin())))
    if not w.is_admin():
        w.log("ABORT not elevated")
        return 2
    created, copied, handles = [], [], []
    wh = th = None
    out = {}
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
        if not wh or not th:
            w.log("ABORT cannot open WinRing0/ThrottleStop")
            return 3
        gpu = w.find_gpu(wh)
        if gpu is None:
            w.log("ABORT GPU not found")
            return 3
        bar0raw = w.pci_rd32(wh, gpu, 0x10)
        bar0 = (((w.pci_rd32(wh, gpu, 0x14) << 32) | (bar0raw & 0xFFFFFFF0))
                if (bar0raw & 0x6) == 0x4 else (bar0raw & 0xFFFFFFF0))
        w.log("GPU=0x%x BAR0=0x%x" % (gpu, bar0))
        for off, name in REGS:
            try:
                v = w.ts_read(th, bar0 + off) & 0xFFFFFFFF
            except Exception as e:
                out[name] = "ERR:%r" % (e,)
                w.log("%-28s 0x%06x = ERR %r" % (name, off, e))
                continue
            out[name] = "%08x" % v
            w.log("%-28s 0x%06x = %08x" % (name, off, v))

        # line counters sampled twice to prove HEAD0 raster is running
        try:
            v1 = w.ts_read(th, bar0 + 0x616330) & 0xFFFFFFFF
            h1 = w.ts_read(th, bar0 + 0x616334) & 0xFFFFFFFF
            time.sleep(0.2)
            v2 = w.ts_read(th, bar0 + 0x616330) & 0xFFFFFFFF
            h2 = w.ts_read(th, bar0 + 0x616334) & 0xFFFFFFFF
            out["HEAD0_VLINE_1"] = "%08x" % v1
            out["HEAD0_HLINE_1"] = "%08x" % h1
            out["HEAD0_VLINE_2"] = "%08x" % v2
            out["HEAD0_HLINE_2"] = "%08x" % h2
            w.log("HEAD0 line counters: v=%08x->%08x h=%08x->%08x (changed=%s)" % (
                v1, v2, h1, h2, (v1 != v2 or h1 != h2)))
        except Exception as e:
            w.log("HEAD0 line counters ERR %r" % (e,))

        # derived hints
        try:
            r2 = int(out.get("ROUTE_OR2_A_J6", "0"), 16) & 0x1F
            r2b = int(out.get("ROUTE_OR2_B_J6", "0"), 16) & 0x1F
            hd = int(out.get("HEAD0_HDMI_CTRL_5C0", "0"), 16)
            w.log("HINT J6(or=2) route A low5=0x%02x B low5=0x%02x (SOR1 linkA expected 0x02)" % (r2, r2b))
            w.log("HINT HEAD0_HDMI_CTRL bit30(HDMI enable)=%d max_ac_packet=0x%02x rekey=0x%02x" % (
                (hd >> 30) & 1, (hd >> 16) & 0x1F, hd & 0x7F))
            avi = int(out.get("HDMI_AVI_CTRL", "0"), 16) & 1
            vsi = int(out.get("HDMI_VSI_CTRL", "0"), 16) & 1
            w.log("HINT AVI_enable bit0=%d VSI_enable bit0=%d ACR=%s" % (
                avi, vsi, out.get("HDMI_ACR_080")))
        except Exception as e:
            w.log("HINT parse ERR %r" % (e,))
        with open(JSON_OUT, "w", encoding="utf-8") as f:
            json.dump(out, f, indent=2, sort_keys=True)
        return 0
    except Exception as e:
        w.log("EXCEPTION %r" % (e,))
        return 7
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


if __name__ == "__main__":
    sys.exit(main())
