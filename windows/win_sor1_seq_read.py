import sys,time
sys.path.insert(0, r"C:\TEST")
import win_retrain as w
w._logf=open(r"C:\TEST\win_sor1_seq_read_log.txt","w",encoding="utf-8")
w.log("=== SOR1_SEQ_READ admin=%d ===" % int(w.is_admin()))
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
    w.log("GPU=0x%x BAR0=0x%x"%(gpu,bar0))
    def rd(off): return w.ts_read(th,bar0+off)
    for base,name in [(0x61c000,"SOR0"),(0x61c800,"SOR1")]:
        for rel in range(0x40,0x80,4):
            w.log("%s+%03x = %08x"%(name,rel,rd(base+rel)))
    for off,nm in [(0x611754,"UPHY_CFG_CTRL"),(0x611758,"UPHY_CFG_STATUS"),(0x61c938,"SOR1_SUBA138"),(0x61c830,"SOR1_U30"),(0x61c834,"SOR1_U34"),(0x0E8C0,"DISP_PLL_CTL"),(0x0E8D0,"DISP_PLL_STAT")]:
        w.log("%s 0x%06x = %08x"%(nm,off,rd(off)))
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
