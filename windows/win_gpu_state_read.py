#!/usr/bin/env python3
"""Read-only GPU PCI config + key BAR0 state after failed HS boot."""
import os, sys, time
sys.path.insert(0, r"C:\TEST")
import win_retrain as w
LOG = r"C:\TEST\win_gpu_state_read_log.txt"

def main():
    w._logf = open(LOG, "w", encoding="utf-8")
    w.log("=== GPU_STATE_READ admin=%d ===" % int(w.is_admin()))
    if not w.is_admin(): return 2
    created, copied, handles = [], [], []
    wh = th = None
    try:
        w.ensure_drivers(created, copied)
        for _ in range(50):
            try:
                if wh is None: wh = w.open_device(r"\\.\WinRing0_1_2_0"); handles.append(wh)
                if th is None: th = w.open_device(r"\\.\ThrottleStop"); handles.append(th)
                if wh and th: break
            except Exception: pass
            time.sleep(0.1)
        gpu = w.find_gpu(wh)
        w.log("GPU_BDF=0x%x" % gpu)
        if gpu is None: return 3
        for off in range(0x00, 0x44, 4):
            w.log("PCICFG 0x%02x = %08x" % (off, w.pci_rd32(wh, gpu, off)))
        bar0raw = w.pci_rd32(wh, gpu, 0x10)
        bar0 = (((w.pci_rd32(wh, gpu, 0x14) << 32) | (bar0raw & 0xFFFFFFF0)) if (bar0raw & 0x6) == 0x4 else (bar0raw & 0xFFFFFFF0))
        w.log("BAR0=0x%x" % bar0)
        for off, name in [(0x0,"BAR0+0"),(0x110000,"GFW?"),(0x21040,"EN_SW_OVERRIDE"),(0x2137C,"DISPLAY_DISABLE"),
                          (0x21804,"CTRL_OPT"),(0x21C04,"STAT_OPT_DISPLAY"),(0x21C08,"STAT_DISP_HEADS"),
                          (0x409650,"FEAT_PLM"),(0x409664,"SS0"),(0x409668,"READOUT1"),(0x40966C,"SS1"),
                          (0x600000,"PDISP_DECODE?"),(0x610000,"PDISP_MAIN"),(0x61C000,"SOR0")]:
            try: w.log("%-18s 0x%06x = %08x" % (name, off, w.ts_read(th, bar0 + off)))
            except Exception as e: w.log("%-18s 0x%06x ERR %r" % (name, off, e))
        w.log("=== GPU_STATE_READ done ===")
    except Exception as e:
        w.log("EXCEPTION %r" % (e,))
    finally:
        for h in handles:
            try: w.close_handle(h)
            except Exception: pass
        if created or copied:
            try: w.cleanup_drivers(created, copied)
            except Exception as e: w.log("CLEANUP_EXC %r" % (e,))
        if w._logf: w._logf.close()
    return 0

if __name__ == "__main__":
    sys.exit(main())
