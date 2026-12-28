#!/usr/bin/env python3
"""OFFLINE / DRY-RUN BY DEFAULT. Experimental Windows-stage display Step 5B replay.

WHY: HS49/HS50 Step 5B runs in UEFI, but full GSP-RM (EnableGpuFirmware=1,
GSP 620.85.01) re-initializes the display subsystem after UEFI and clears
E8C0=0x10 -> 0, E8D0=0x10 -> 0x1, and resets UPHY/PMGR state. This script
replays the same TU102 Step 5B AFTER Windows/GSP is loaded via ThrottleStop
MMIO writes (same path as the proven SS0/SS1 and Gen2 scripts).

SAFETY:
- Does NOT run unless --execute is passed. Default = read-only snapshot.
- Requires Stage A2 VM keys active (GSP=1, RMEnableIMP=0,
  RMDisableDispNotifyCfgCmd=1, RmDisableDisplayMux=17,
  RMDisableOptimalPowerForPadlinkPll=1, ...), never RmDisableGsp=1.
- Takes a full register snapshot before writing; writes are volatile and a
  full reboot always restores the GSP-managed state.
- Clears FUSE_OPT_SEC_UPHY_WR_SECURE (0x211A4) only for the 66-word sequence
  and restores it in `finally`.
- Refuses sentinel values (0xffffffff / 0xbadfxxxx). Logs every step.

RISK: Writing PMGR/DispPLL/UPHY registers while GSP-RM owns the display can
race with RM, cause a display engine hang / Xid / BSOD. Run only with He's GO.
"""
import argparse
import ctypes
import json
import os
import sys
import time

sys.path.insert(0, r"C:\TEST")
import win_retrain as w

LOG_PATH = r"C:\TEST\win_step5b_replay_log.txt"
SNAP_BEFORE = r"C:\TEST\win_step5b_replay_snapshot_before.json"
SNAP_AFTER = r"C:\TEST\win_step5b_replay_snapshot_after.json"

UPHY_SEQ = [
    0x80030000, 0x80040000, 0x8005100c, 0x8006000a, 0x8007000f, 0x80080030,
    0x80092001, 0x800a182b, 0x800b1829, 0x800d6454, 0x800e6454, 0x80240710,
    0x80250710, 0x80260710, 0x8101000f, 0x81060301, 0x81070101, 0x81080112,
    0x810a2215, 0x810b2215, 0x810c2222, 0x810d2222, 0x81208000, 0x81370022,
    0x81380022, 0x814a2001, 0x814b3001, 0x81670633, 0x816800b7, 0x81e40120,
    0x81e50120, 0x81e80002, 0x81e90002, 0x82030000, 0x82040000, 0x82051014,
    0x82061014, 0x82071014, 0x82080031, 0x820920c1, 0x820a1841, 0x820b182b,
    0x820d6454, 0x820e6454, 0x82240620, 0x82250620, 0x82260620, 0x8301000f,
    0x83060133, 0x83070130, 0x830a2207, 0x830b2214, 0x830c2221, 0x830d2232,
    0x830e2400, 0x83208000, 0x83370022, 0x83380022, 0x834a2001, 0x834b2001,
    0x83670633, 0x836800b7, 0x83e40120, 0x83e50120, 0x83e80002, 0x83e90002,
]

REGS = [
    (0x00000200, "PMC"), (0x0000E5C8, "PMGR_E5C8"), (0x0000E2E0, "PMGR_E2E0"),
    (0x0000E2E4, "PMGR_E2E4"), (0x00118FB8, "SCI_118FB8"), (0x00118FBC, "SCI_118FBC"),
    (0x00137270, "PMGR_137270"), (0x00137180, "PMGR_137180"),
    (0x0000E8C0, "DISP_PLL_CTL"), (0x0000E8D0, "DISP_PLL_STAT"),
    (0x0000E808, "DISP_PLL_PWR"), (0x000211A4, "FUSE_UPHY_WR_SECURE"),
    (0x00610060, "HW_SYS_CAP"), (0x00610064, "HW_SYS_CAPB"),
    (0x00640000, "SW_SYS_CAP"), (0x00640004, "SW_SYS_CAPB"),
    (0x006254E8, "VGA_CLAIM"), (0x0061171C, "UPHY_CTL"),
    (0x00611744, "UPHY_SEC_PLM"), (0x00611748, "UPHY_SEC_PARAM"),
    (0x00611750, "UPHY_SEC_DATA"), (0x00611754, "UPHY_CFG_CTRL"),
    (0x00611758, "UPHY_CFG_STATUS"), (0x00612300, "CLK_SOR0"),
    (0x00612B00, "CLK_SOR1"), (0x00612508, "ROUTE_IFPC_A"), (0x00612588, "ROUTE_IFPC_B"),
    (0x0061C804, "SOR1_PWR"), (0x0061C808, "SOR1_TEST"), (0x0061C80C, "SOR1_PLL0"),
    (0x0061C814, "SOR1_PLL2"), (0x0061C930, "SOR1_PADCTL130"),
    (0x0061C9B8, "SOR1_PLL4"), (0x0061CDBC, "SOR1_HDMI2_CTRL"),
    (0x006F00C0, "GCP_CTRL_H0"), (0x006F00CC, "GCP_SUBPACK_H0"),
    (0x0061C000, "SOR0_CAP"), (0x0061C00C, "SOR0_PLL0"), (0x0061C014, "SOR0_PLL2"),
    (0x0061C1B8, "SOR0_PLL4"),
]
for _i in range(4):
    REGS += [
        (0x0000E9C0 + _i * 4, "E9C0_%d" % _i), (0x0000E900 + _i * 4, "E900_%d" % _i),
        (0x0000E940 + _i * 4, "E940_%d" % _i),
    ]
for _off, _nm in [(0xEBC4, "EBC4"), (0xE9A0, "E9A0"), (0xEAC4, "EAC4"),
                  (0xEAC0, "EAC0"), (0xEB80, "EB80"), (0xEB84, "EB84"),
                  (0xEB8C, "EB8C"), (0xEB90, "EB90"), (0xEB98, "EB98"),
                  (0x61C080, "SOR0_PWM_DIV"), (0x61C084, "SOR0_PWM_CTL"),
                  (0x61C880, "SOR1_PWM_DIV"), (0x61C884, "SOR1_PWM_CTL")]:
    REGS.append((_off, _nm))


def ts_write(th, addr, val):
    ib = addr.to_bytes(8, "little") + (val & 0xFFFFFFFF).to_bytes(4, "little")
    w.ioctl(th, w.IOCTL_TSW, ib, 0)


def snap(th, bar0):
    out = {}
    for off, name in REGS:
        try:
            v = w.ts_read(th, bar0 + off)
        except Exception as e:
            out[name] = "ERR:%r" % (e,)
            continue
        out[name] = "%08x" % v
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--execute", action="store_true",
                    help="actually perform MMIO writes (default: read-only snapshot)")
    args = ap.parse_args()

    w._logf = open(LOG_PATH, "a", encoding="utf-8")
    w.log("=== WIN_STEP5B_REPLAY %s execute=%d admin=%d ===" % (
        time.strftime("%Y-%m-%d %H:%M:%S"), int(args.execute), int(w.is_admin())))
    if not w.is_admin():
        w.log("ABORT not elevated")
        return 2
    created, copied, handles = [], [], []
    wh = th = None
    bar0 = None
    fuse_orig = None
    fuse_touched = False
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

        before = snap(th, bar0)
        with open(SNAP_BEFORE, "w", encoding="utf-8") as f:
            json.dump(before, f, indent=2)
        w.log("SNAPSHOT_BEFORE " + json.dumps(before, sort_keys=True))
        if not args.execute:
            w.log("DRY_RUN: no writes. Re-run with --execute after He's GO.")
            return 0

        # Preflight refusal on sentinel reads
        for k in ("PMC", "E8C0", "E8D0", "SOR1_PWR", "ROUTE_IFPC_A"):
            v = before.get(k, "")
            if isinstance(v, str) and (v.startswith("ERR") or v in ("ffffffff", "badf0000")):
                w.log("ABORT sentinel read %s=%s" % (k, v))
                return 4

        def wr(off, val, name):
            ts_write(th, bar0 + off, val & 0xFFFFFFFF)
            rb = w.ts_read(th, bar0 + off)
            w.log("WR %-18s 0x%06x <= %08x rb=%08x" % (name, off, val & 0xFFFFFFFF, rb))
            return rb

        def rmw(off, andmask, ordata, name):
            old = w.ts_read(th, bar0 + off)
            new = ((old & andmask) | ordata) & 0xFFFFFFFF
            return old, wr(off, new, name)

        # 1) TU102 FE/EVGA PMGR safe registers (skipped in stock CMP ROM)
        wr(0x0000E5C8, 1, "PMGR_E5C8")
        wr(0x0000E2E0, 0xFFFF0000, "PMGR_E2E0")
        wr(0x0000E2E4, 0xFFFF0000, "PMGR_E2E4")
        wr(0x00118FB8, 0, "SCI_118FB8")
        wr(0x00118FBC, 0, "SCI_118FBC")
        time.sleep(0.005)

        # 2) DispPLL init (TU102 FE/EVGA values)
        wr(0x00137270, 0x8710000E, "PMGR_137270")
        rmw(0x00137180, 0xdffffefc, 0x20000003, "PMGR_137180")
        for i in range(4):
            wr(0x0000E9C0 + i * 4, 0x87100000, "E9C0_%d" % i)
            wr(0x0000E900 + i * 4, 0x20000000, "E900_%d" % i)
        wr(0x0000EBC4, 0x87100000, "EBC4")
        for i in range(4):
            wr(0x0000E940 + i * 4, 0x20000000, "E940_%d" % i)
        wr(0x0000E9A0, 0x20000000, "E9A0")
        wr(0x0000EAC4, 0x87100001, "EAC4")
        wr(0x0000EAC0, 0x20000000, "EAC0")
        rmw(0x0000EB80, 0xFFFFFFFC, 0, "EB80_clr01")
        time.sleep(0.001)
        wr(0x0000EB90, 0xF0000000, "EB90")
        rmw(0x0000EB8C, 0xFFFFF4FF, 0x00000900, "EB8C")
        wr(0x0000EB84, 0x00012801, "EB84")
        wr(0x0000EB98, 0x00000608, "EB98")
        rmw(0x0000EB80, 0xFFFFFFEE, 0x00000011, "EB80_set11")
        time.sleep(0.001)
        rmw(0x0000EB80, 0xFFFFFFF7, 0, "EB80_clr8")
        rmw(0x0000E8C0, 0xFFFFFFEF, 0x00000010, "E8C0_set4")

        lock = False
        for i in range(500):
            e8d0 = w.ts_read(th, bar0 + 0xE8D0)
            if e8d0 & 0x10:
                lock = True
                break
            time.sleep(0.001)
        w.log("DISPLL first E8C0=%08x E8D0=%08x lock=%d iter=%d" % (
            w.ts_read(th, bar0 + 0xE8C0), w.ts_read(th, bar0 + 0xE8D0), int(lock), i))

        if not lock:
            w.log("DISPLL first failed, retry CMP50HX stock VBIOS values")
            wr(0x00137270, 0x86100004, "PMGR_137270_cmp")
            for i in range(4):
                wr(0x0000E9C0 + i * 4, 0x86100000, "E9C0_cmp_%d" % i)
            wr(0x0000EBC4, 0x86100000, "EBC4_cmp")
            wr(0x0000E9A0, 0x00000000, "E9A0_cmp")
            wr(0x0000EAC4, 0x86100101, "EAC4_cmp")
            wr(0x0000EB98, 0x00000000, "EB98_cmp")
            rmw(0x0000E8C0, 0xFFFFFFEF, 0x00000010, "E8C0_set4_retry")
            for i in range(500):
                e8d0 = w.ts_read(th, bar0 + 0xE8D0)
                if e8d0 & 0x10:
                    lock = True
                    break
                time.sleep(0.001)
            w.log("DISPLL retry E8C0=%08x E8D0=%08x lock=%d iter=%d" % (
                w.ts_read(th, bar0 + 0xE8C0), w.ts_read(th, bar0 + 0xE8D0), int(lock), i))

        if not lock:
            w.log("DISPLL LOCK FAILED; best-effort restore E8C0/E8D0/PMGR; reboot if unstable")
            # restore original PMGR values
            for off, name in [(0xE5C8, "PMGR_E5C8"), (0xE2E0, "PMGR_E2E0"),
                              (0xE2E4, "PMGR_E2E4"), (0x118FB8, "SCI_118FB8"),
                              (0x118FBC, "SCI_118FBC"), (0x137270, "PMGR_137270"),
                              (0xE8C0, "DISP_PLL_CTL")]:
                try:
                    ts_write(th, bar0 + off, int(before[name], 16))
                    w.log("RESTORE %s=%s" % (name, before[name]))
                except Exception as e:
                    w.log("RESTORE_ERR %s %r" % (name, e))
            return 5

        # 3) mirrors / VGA claim (usually already done by Windows; harmless if set)
        for i in range(4):
            v = w.ts_read(th, bar0 + 0x610060 + i * 4)
            if v != 0xFFFFFFFF:
                ts_write(th, bar0 + 0x640000 + i * 4, v)
        for i in range(4):
            v = w.ts_read(th, bar0 + 0x61C000 + i * 0x800)
            if v != 0xFFFFFFFF:
                ts_write(th, bar0 + 0x640144 + i * 8, v)
        v = w.ts_read(th, bar0 + 0x6254E8)
        if v != 0xFFFFFFFF and (v & 1):
            ts_write(th, bar0 + 0x6254E8, v & ~1)

        # 4) UPHY 66-step sequence, fuse cleared only around writes
        fuse_orig = w.ts_read(th, bar0 + 0x211A4)
        if fuse_orig == 1:
            wr(0x000211A4, 0, "FUSE_UPHY_WR_SECURE_clear")
            fuse_touched = True
        post_clear = w.ts_read(th, bar0 + 0x211A4)
        w.log("UPHY fuse_pre=%08x post_clear=%08x" % (fuse_orig, post_clear))
        if post_clear != 0:
            w.log("UPHY ABORT: fuse did not clear; leaving DispPLL locked, restoring fuse")
            return 6
        rmw(0x0061171C, 0xFFFFFF80, 0x0000007F, "UPHY_CTL")
        wr(0x0061C080, 0, "SOR0_PWM_DIV")
        wr(0x0061C084, 0, "SOR0_PWM_CTL")
        wr(0x0061C880, 0, "SOR1_PWM_DIV")
        wr(0x0061C884, 0, "SOR1_PWM_CTL")
        rmw(0x00611750, 0x1FFFFFFF, 0x20000000, "UPHY_SEC_DATA_start")
        for idx, val in enumerate(UPHY_SEQ):
            ts_write(th, bar0 + 0x611750, val)
        rb = w.ts_read(th, bar0 + 0x611750)
        w.log("UPHY wrote %d words; 611750 rb=%08x" % (len(UPHY_SEQ), rb))
        rmw(0x00611750, 0x1FFFFFFF, 0x40000000, "UPHY_SEC_DATA_commit")
        time.sleep(0.001)
        w.log("UPHY CTL=%08x PLM=%08x PARAM=%08x DATA=%08x CFGCTL=%08x STATUS=%08x" % (
            w.ts_read(th, bar0 + 0x61171C), w.ts_read(th, bar0 + 0x611744),
            w.ts_read(th, bar0 + 0x611748), w.ts_read(th, bar0 + 0x611750),
            w.ts_read(th, bar0 + 0x611754), w.ts_read(th, bar0 + 0x611758)))

        after = snap(th, bar0)
        with open(SNAP_AFTER, "w", encoding="utf-8") as f:
            json.dump(after, f, indent=2)
        w.log("SNAPSHOT_AFTER " + json.dumps(after, sort_keys=True))
        w.log("STEP5B_REPLAY_DONE lock=%d E8C0=%08x E8D0=%08x" % (
            int(lock), w.ts_read(th, bar0 + 0xE8C0), w.ts_read(th, bar0 + 0xE8D0)))
        w.log("Rollback: state is volatile; full reboot restores GSP-managed state.")
        return 0
    except Exception as e:
        w.log("EXCEPTION %r; full reboot is the safe rollback" % (e,))
        return 7
    finally:
        if fuse_touched and th and bar0 and fuse_orig is not None:
            try:
                ts_write(th, bar0 + 0x211A4, fuse_orig)
                w.log("FUSE_RESTORED 0x211A4=%08x (readback=%08x)" % (
                    fuse_orig, w.ts_read(th, bar0 + 0x211A4)))
            except Exception as e:
                w.log("FUSE_RESTORE_ERR %r" % (e,))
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
