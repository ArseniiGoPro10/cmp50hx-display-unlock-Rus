# Switch the CMP 50HX UPHY PADLINK_F from HDMI to DisplayPort mode (J3).
# Writes UPHY_CFG_CTRL (0x611754): new = (old & 0xFCFFFFFE) | 0x02000000 -> 0xA2000000.
# Read-only after the single UPHY write; logs to C:\TEST\win_uphy_dp_switch_log.txt.
# Run elevated (WinRing0/ThrottleStop drivers are loaded temporarily by win_retrain).
import sys, time
sys.path.insert(0, r"C:\TEST")
import win_retrain as w

LOG = r"C:\TEST\win_uphy_dp_switch_log.txt"
w._logf = open(LOG, "w", encoding="utf-8")
w.log("=== UPHY_DP_SWITCH admin=%d ===" % int(w.is_admin()))
created = []; copied = []; handles = []
wh = th = None
try:
    w.ensure_drivers(created, copied)
    gpu = None
    for attempt in range(60):
        try:
            if wh is None:
                wh = w.open_device(r"\\.\WinRing0_1_2_0"); handles.append(wh)
            if th is None:
                th = w.open_device(r"\\.\ThrottleStop"); handles.append(th)
            if wh and th:
                gpu = w.find_gpu(wh)
                if gpu is not None:
                    break
        except Exception:
            pass
        time.sleep(0.2)
    if gpu is None:
        raise Exception("GPU not found after retries (find_gpu returned None)")
    w.log("GPU bus/dev/fn = %r" % (gpu,))
    bar0raw = w.pci_rd32(wh, gpu, 0x10)
    bar0 = (((w.pci_rd32(wh, gpu, 0x14) << 32) | (bar0raw & 0xFFFFFFF0))
            if (bar0raw & 0x6) == 0x4 else (bar0raw & 0xFFFFFFF0))
    w.log("BAR0 = %08x" % bar0)

    def rd(off):
        return w.ts_read(th, bar0 + off)

    def wr(off, val):
        ib = ((bar0 + off).to_bytes(8, "little") + (val & 0xFFFFFFFF).to_bytes(4, "little"))
        w.ioctl(th, 0x8000649C, ib, 0)

    old = rd(0x611754)
    new = (old & 0xFCFFFFFE) | 0x02000000
    w.log("PRE UPHY_CFG_CTRL=%08x -> %08x" % (old, new))
    w.log("PRE E8C0=%08x E8D0=%08x SOR0_SUBA138=%08x" % (rd(0xE8C0), rd(0xE8D0), rd(0x61C138)))
    wr(0x611754, new)
    time.sleep(0.1)
    w.log("POST UPHY_CFG_CTRL=%08x" % rd(0x611754))
    w.log("POST E8C0=%08x E8D0=%08x SOR0_SUBA138=%08x" % (rd(0xE8C0), rd(0xE8D0), rd(0x61C138)))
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
