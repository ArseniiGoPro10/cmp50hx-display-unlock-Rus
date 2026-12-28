#!/usr/bin/env python3
"""Windows-stage Gen2 policy RMW + single 0x8872C=6 kick + TLS=2/retrain.

Only runs after win_retrain.py Stage A failed with PL rate_field=1 and OVR=0.
Writes 5 BAR0 policy fields via ThrottleStop (RMW, Gen2 values), verifies masked
readbacks, verifies XP3G_OVR0=1 / XP3G_VAL0=0 / OVR=0, writes 0x8872C=6 once,
then sets TLS=2 GPU/root and pulses retrain. No PnP/FLR/LinkDisable, no Gen3 policy.
Cleans up services/files copied by this run.
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import win_retrain as w

LOG_PATH = r"C:\TEST\win_gen2_kick_log.txt"


def ts_write(th, addr, val):
    ib = addr.to_bytes(8, "little") + (val & 0xFFFFFFFF).to_bytes(4, "little")
    w.ioctl(th, w.IOCTL_TSW, ib, 0)


def main():
    w._logf = open(LOG_PATH, "a", encoding="utf-8")
    w.log("=== WIN_GEN2_KICK start pid=%d admin=%d ===" % (os.getpid(), int(w.is_admin())))
    if not w.is_admin():
        w.log("ABORT not elevated")
        return 2
    created_svcs, copied_files, handles = [], [], []
    wh = th = None
    g_orig = p_orig = None
    tls_written = False
    ok = False
    try:
        ready = False
        for attempt in range(40):
            smi_ok, svc_ok = w.driver_ready()
            if smi_ok and svc_ok:
                ready = True
                break
            if attempt in (0, 5, 15, 30):
                w.log("WAIT_DRIVER attempt=%d smi_ok=%s nvlddmkm_running=%s" % (attempt, smi_ok, svc_ok))
            time.sleep(0.5)
        if not ready:
            w.log("ABORT nvlddmkm/nvidia-smi not ready")
            return 3
        w.log("DRIVER_READY nvlddmkm=RUNNING")
        w.nvidia_smi("before")

        w.ensure_drivers(created_svcs, copied_files)
        for _ in range(50):
            try:
                if wh is None:
                    wh = w.open_device(r"\\.\WinRing0_1_2_0")
                    handles.append(wh)
                if th is None:
                    th = w.open_device(r"\\.\ThrottleStop")
                    handles.append(th)
                if wh and th:
                    break
            except Exception:
                pass
            time.sleep(0.1)
        if not wh or not th:
            w.log("ABORT could not open handles wh=%s th=%s" % (bool(wh), bool(th)))
            return 3
        gpu_bdf = w.find_gpu(wh)
        if gpu_bdf is None:
            w.log("ABORT GPU not found")
            return 3
        root_bdf = w.find_root(wh, gpu_bdf)
        if root_bdf is None:
            w.log("ABORT root not found")
            return 3
        w.GPU_BDF, w.ROOT_BDF = gpu_bdf, root_bdf
        gcap = w.pcie_cap(wh, gpu_bdf)
        pcap = w.pcie_cap(wh, root_bdf)
        if not gcap or not pcap:
            w.log("ABORT cap missing")
            return 3
        w.gcap, w.pcap = gcap, pcap
        w.log("BDF gpu=01:00.0 root=00:01.0 caps gpu=0x%x root=0x%x" % (gcap, pcap))

        bar0raw = w.pci_rd32(wh, gpu_bdf, 0x10)
        if (bar0raw & 0x6) == 0x4:
            bar0 = ((w.pci_rd32(wh, gpu_bdf, 0x14) << 32) | (bar0raw & 0xFFFFFFF0))
        else:
            bar0 = bar0raw & 0xFFFFFFF0
        w.log("BAR0=0x%x" % bar0)
        if bar0 == 0 or bar0 >= 0xFFFFFFFFFFFFFFF0:
            w.log("ABORT BAR0 invalid")
            return 3

        # HS49: volatile Turing FEAT SM-speed override (full FP32/Tensor rate).
        # Host writes stick only when FEAT_OVR_PLM is open (HS48 pre-boot leaves it open).
        try:
            ss_plm_pre = w.ts_read(th, bar0 + 0x409650)
            ss0_pre = w.ts_read(th, bar0 + 0x409664)
            ss1_pre = w.ts_read(th, bar0 + 0x40966C)
            ro_pre = w.ts_read(th, bar0 + 0x409668)
            w.log("SS_PRE PLM=%08x SS0=%08x SS1=%08x READOUT1=%08x" % (ss_plm_pre, ss0_pre, ss1_pre, ro_pre))
            if ss_plm_pre != 0xFFFFFFFF:
                ts_write(th, bar0 + 0x409650, 0xFFFFFFFF)
                time.sleep(0.02)
                w.log("SS_PLM_WRITE rb=%08x" % w.ts_read(th, bar0 + 0x409650))
            ts_write(th, bar0 + 0x409664, 0x88888888)
            time.sleep(0.02)
            ts_write(th, bar0 + 0x40966C, 0x00000008)
            time.sleep(0.02)
            ss_plm = w.ts_read(th, bar0 + 0x409650)
            ss0 = w.ts_read(th, bar0 + 0x409664)
            ss1 = w.ts_read(th, bar0 + 0x40966C)
            ro = w.ts_read(th, bar0 + 0x409668)
            w.log("SS_POST PLM=%08x SS0=%08x SS1=%08x READOUT1=%08x" % (ss_plm, ss0, ss1, ro))
            if ss0 == 0x88888888 and ss1 == 0x00000008 and ro == 0x00000000:
                w.log("SS_UNLOCK_PASS")
            else:
                w.log("SS_UNLOCK_FAIL (PLM must be open from EFI; continuing Gen2 path)")
        except Exception as e:
            w.log("SS_UNLOCK_EXCEPTION %r" % (e,))

        regs = [(0x88084, "LCAP"), (0x880A4, "LCAP2"), (0x880A8, "LNKCTL2_MIRROR"),
                (0x8860C, "VSEC"), (0x88610, "HIER"), (0x8841C, "PRIV_MISC_1"),
                (0x8E110, "XP3G_OVR0"), (0x8E120, "XP3G_VAL0"), (0x8C2C0, "CYA0"),
                (0x8C040, "LINK_CFG0"), (0x8C1C0, "PL_LINK_RATE"), (0x8872C, "OVR_LTSSM"),
                (0x8E1B0, "XP3G_PLM"), (0x21040, "EN_SW_OVERRIDE")]
        before = {}
        for off, name in regs:
            before[name] = w.ts_read(th, bar0 + off)
            w.log("PRE %s 0x%05x=%08x" % (name, off, before[name]))

        g0 = w.read_lnk(wh, gpu_bdf, gcap)
        p0 = w.read_lnk(wh, root_bdf, pcap)
        w.log("PRE " + w.fmt_lnk("GPU", g0))
        w.log("PRE " + w.fmt_lnk("ROOT", p0))
        width = (g0["lnksta"] >> 4) & 0x3F
        if width == 0 or width != ((p0["lnksta"] >> 4) & 0x3F):
            w.log("ABORT baseline width mismatch")
            return 3
        if (g0["lnkctl"] & 0x10) or (p0["lnkctl"] & 0x10):
            w.log("ABORT baseline Link Disable set")
            return 3
        if before["EN_SW_OVERRIDE"] != 1:
            w.log("ABORT EN_SW_OVERRIDE != 1")
            return 4
        if before["OVR_LTSSM"] != 0:
            w.log("ABORT OVR_LTSSM already %08x; one-shot not unused" % before["OVR_LTSSM"])
            return 4
        if before["XP3G_OVR0"] != 1 or before["XP3G_VAL0"] != 0:
            w.log("ABORT XP3G readback mismatch ovr0=%08x val0=%08x" % (before["XP3G_OVR0"], before["XP3G_VAL0"]))
            return 4
        if (g0["lnkcap"] & 0xF) < 2 or (p0["lnkcap"] & 0xF) < 2:
            w.log("ABORT config LnkCap <Gen2")
            return 4

        # Gen2 policy RMW (xrip gen2WritePL0), skip XP3G writes.
        plans = []
        old = before["PRIV_MISC_1"]
        clr, val = (1 << 12) | (1 << 14), (1 << 11) | (1 << 13)
        nv = (old & ~clr) | val
        plans.append((0x8841C, "PRIV_MISC_1", old, nv, clr | val, nv & (clr | val)))
        old = before["HIER"]
        clr, val = (1 << 12), 1
        nv = (old & ~clr) | val
        plans.append((0x88610, "HIER", old, nv, clr | val, nv & (clr | val)))
        old = before["CYA0"]
        clr, val = (1 << 2), 0
        nv = (old & ~clr) | val
        plans.append((0x8C2C0, "CYA0", old, nv, clr | val, nv & (clr | val)))
        old = before["LINK_CFG0"]
        clr, val = 0x000C0000, 0x00080000
        nv = (old & ~clr) | val
        plans.append((0x8C040, "LINK_CFG0", old, nv, clr | val, nv & (clr | val)))
        old = before["PL_LINK_RATE"]
        clr, val = 0x00060000, 0x00040000
        nv = (old & ~clr) | val
        plans.append((0x8C1C0, "PL_LINK_RATE", old, nv, clr | val, nv & (clr | val)))

        for off, name, old, nv, mask, want in plans:
            w.log("POLICY_WRITE %s 0x%05x old=%08x new=%08x mask=%08x want=%08x" % (name, off, old, nv, mask, want))
            ts_write(th, bar0 + off, nv)
        time.sleep(0.05)
        verify_ok = True
        after = {}
        for off, name, old, nv, mask, want in plans:
            rb = w.ts_read(th, bar0 + off)
            after[name] = rb
            good = (rb & mask) == want
            verify_ok = verify_ok and good
            w.log("POLICY_READBACK %s off=0x%05x rb=%08x mask=%08x want=%08x ok=%d" % (name, off, rb, mask, want, int(good)))
        for off, name in ((0x8E110, "XP3G_OVR0"), (0x8E120, "XP3G_VAL0"), (0x8E1B0, "XP3G_PLM"),
                          (0x8872C, "OVR_LTSSM"), (0x88084, "LCAP"), (0x880A4, "LCAP2")):
            v = w.ts_read(th, bar0 + off)
            w.log("POLICY_STATE %s 0x%05x=%08x" % (name, off, v))
            if name == "XP3G_OVR0" and v != 1:
                verify_ok = False
            if name == "XP3G_VAL0" and v != 0:
                verify_ok = False
            if name == "OVR_LTSSM" and v != 0:
                verify_ok = False
        if not verify_ok:
            w.log("ABORT policy verify failed; NO KICK")
            # best-effort restore old policy values (no kick performed)
            try:
                for off, name, old, nv, mask, want in plans:
                    ts_write(th, bar0 + off, old)
                w.log("POLICY_RESTORED_OLD")
            except Exception as e:
                w.log("POLICY_RESTORE_ERR %r" % (e,))
            return 4

        w.log("KICK_WRITE 0x8872C=00000006 pre_ovr=%08x" % w.ts_read(th, bar0 + 0x8872C))
        ts_write(th, bar0 + 0x8872C, 6)
        time.sleep(0.05)
        ovr = w.ts_read(th, bar0 + 0x8872C)
        pl = w.ts_read(th, bar0 + 0x8C1C0)
        lcap = w.ts_read(th, bar0 + 0x88084)
        lcap2 = w.ts_read(th, bar0 + 0x880A4)
        w.log("KICK_POST OVR=%08x PL=%08x LCAP=%08x LCAP2=%08x XP3G_OVR0=%08x" % (ovr, pl, lcap, lcap2, w.ts_read(th, bar0 + 0x8E110)))
        if (ovr & 0xF) != 6:
            w.log("ABORT kick readback != 6; no retry")
            return 5

        g_orig, p_orig = g0["lnkctl2"], p0["lnkctl2"]
        w.log("ORIG_TLS gpu=%04x root=%04x" % (g_orig, p_orig))
        tls_written = True
        rg = w.set_tls(wh, gpu_bdf, gcap, 2, "GPU")
        rp = w.set_tls(wh, root_bdf, pcap, 2, "ROOT")
        if rg is None or rp is None or (rg & 0xF) != 2 or (rp & 0xF) != 2:
            w.log("ABORT TLS=2 write failed")
            w.restore_tls(wh, "tls2_write_fail", g_orig, p_orig)
            return 5
        gen2_pass = False
        for i in range(6):
            tag = "ROOT" if (i % 2 == 0) else "GPU"
            bdf, cap = (root_bdf, pcap) if tag == "ROOT" else (gpu_bdf, gcap)
            w.log("GEN2_ROUND %d end=%s" % (i, tag))
            if not w.retrain_pulse(wh, bdf, cap, "KICK_GEN2_%s" % tag):
                break
            saw, saw_speed, mg, mu = w.poll_link(wh, gcap, pcap, "KICK_GEN2_R%d_%s" % (i, tag), width, 2, 2.0)
            if saw:
                gen2_pass = True
                w.log("OS_GEN2_PASS round=%d max_gpu=%d max_up=%d" % (i, mg, mu))
                break
            if mg == 2 or mu == 2 or saw_speed:
                w.log("GEN2_PARTIAL round=%d max_gpu=%d max_up=%d saw_speed=%d" % (i, mg, mu, int(saw_speed)))
        if gen2_pass:
            w.log("RESULT OS_GEN2_PASS_POLICY_KICK")
            ok = True
        else:
            w.log("OS_GEN2_FAIL_POLICY_KICK")
            w.restore_tls(wh, "gen2_kick_fail", g_orig, p_orig)
        w.nvidia_smi("after")
        gf = w.read_lnk(wh, gpu_bdf, gcap)
        pf = w.read_lnk(wh, root_bdf, pcap)
        w.log("FINAL " + w.fmt_lnk("GPU", gf))
        w.log("FINAL " + w.fmt_lnk("ROOT", pf))
        return 0 if ok else 7
    except Exception as e:
        w.log("EXCEPTION %r" % (e,))
        if wh and g_orig is not None and p_orig is not None and tls_written:
            try:
                w.restore_tls(wh, "exception", g_orig, p_orig)
            except Exception as e2:
                w.log("RESTORE_EXCEPTION %r" % (e2,))
        return 9
    finally:
        for h in handles:
            w.close_handle(h)
        try:
            w.cleanup_drivers(created_svcs, copied_files)
        except Exception as e:
            w.log("CLEANUP_EXCEPTION %r" % (e,))
        w.log("=== WIN_GEN2_KICK end ===")
        w._logf.close()


if __name__ == "__main__":
    sys.exit(main())
