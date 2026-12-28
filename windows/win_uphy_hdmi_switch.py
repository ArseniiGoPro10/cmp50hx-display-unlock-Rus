import sys,time
sys.path.insert(0, r"C:\TEST")
import win_retrain as w
LOG=r"C:\TEST\win_uphy_hdmi_switch_log.txt"
w._logf=open(LOG,"w",encoding="utf-8")
w.log("=== UPHY_HDMI_SWITCH admin=%d ===" % int(w.is_admin()))
created=[]; copied=[]; handles=[]; wh=th=None
try:
    w.ensure_drivers(created,copied)
    for _ in range(50):
        try:
            if wh is None: wh=w.open_device(r"\\.\WinRing0_1_2_0"); handles.append(wh)
            if th is None: th=w.open_device(r"\\.\ThrottleStop"); handles.append(th)
            if wh and th: break
        except Exception: pass
        time.sleep(0.1)
    gpu=w.find_gpu(wh); bar0raw=w.pci_rd32(wh,gpu,0x10); bar0=(((w.pci_rd32(wh,gpu,0x14)<<32)|(bar0raw&0xFFFFFFF0)) if (bar0raw&0x6)==0x4 else (bar0raw&0xFFFFFFF0))
    def rd(off): return w.ts_read(th,bar0+off)
    def wr(off,val):
        ib=(bar0+off).to_bytes(8,"little")+(val&0xFFFFFFFF).to_bytes(4,"little"); w.ioctl(th,0x8000649C,ib,0)
    old=rd(0x611754); new=(old & 0xFCFFFFFF) | 0x02000001
    w.log("PRE UPHY_CFG_CTRL=%08x -> %08x"%(old,new))
    w.log("PRE E8C0=%08x E8D0=%08x SOR1_SUBA138=%08x"%(rd(0xE8C0),rd(0xE8D0),rd(0x61C938)))
    wr(0x611754,new); time.sleep(0.1)
    w.log("POST UPHY_CFG_CTRL=%08x"%rd(0x611754))
    w.log("POST E8C0=%08x E8D0=%08x SOR1_SUBA138=%08x"%(rd(0xE8C0),rd(0xE8D0),rd(0x61C938)))
    w.log("=== DONE ===")
except Exception as e: w.log("EXC %r"%(e,))
finally:
    for h in handles:
        try: w.close_handle(h)
        except: pass
    if created or copied:
        try: w.cleanup_drivers(created,copied)
        except Exception as e: w.log("CLEANUP %r"%(e,))
    if w._logf: w._logf.close()
