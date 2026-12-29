# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc08_build"
if os.path.exists(dst):
    shutil.rmtree(dst)
shutil.copytree(src, dst)
for f in os.listdir(dst):
    if f.endswith((".o", ".so", ".EFI")):
        try: os.remove(os.path.join(dst, f))
        except OSError: pass
p = os.path.join(dst, "unlock50x_v1.c")
t = open(p, encoding="utf-8", errors="replace").read()
t = t.replace("50hx_log.txt", "tpc_log.txt")
anchor = "        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */\n        hs49_step5b();"
assert anchor in t
block = r'''        /* BOTH: volatile enable TPC01 (GPC2 TPC5 bit5) + TPC02 (GPC5 TPC1 bit1); GPC4 untouched. Shadow-only. */
        {
            UINT32 p2_opt = mmio_read32(0x00021768u), p2_cp = mmio_read32(0x000215F4u), p2_ctrl = mmio_read32(0x00021840u);
            UINT32 p5_opt = mmio_read32(0x00021774u), p5_cp = mmio_read32(0x000214CCu), p5_ctrl = mmio_read32(0x0002184Cu);
            Print(L"[BOTH] PRE G2 opt21768=%08x cp215f4=%08x ctrl21840=%08x stat21c40=%08x | G5 opt21774=%08x cp214cc=%08x ctrl2184c=%08x stat21c4c=%08x EN=%08x\n",
                  p2_opt, p2_cp, p2_ctrl, mmio_read32(0x00021C40u), p5_opt, p5_cp, p5_ctrl, mmio_read32(0x00021C4Cu), mmio_read32(0x00021040u));
            mmio_write32(0x00021768u, p2_opt & ~0x20u);
            mmio_write32(0x00021840u, p2_ctrl & ~0x20u);
            mmio_write32(0x000215F4u, p2_cp & ~0x20u);
            mmio_write32(0x00021774u, p5_opt & ~0x02u);
            mmio_write32(0x0002184Cu, p5_ctrl & ~0x02u);
            mmio_write32(0x000214CCu, p5_cp & ~0x02u);
            uefi_call_wrapper(BS->Stall, 1, 2000);
            Print(L"[BOTH] POST G2 opt=%08x cp=%08x ctrl=%08x stat=%08x | G5 opt=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x G4=%08x/%08x\n",
                  mmio_read32(0x00021768u), mmio_read32(0x000215F4u), mmio_read32(0x00021840u), mmio_read32(0x00021C40u),
                  mmio_read32(0x00021774u), mmio_read32(0x000214CCu), mmio_read32(0x0002184Cu), mmio_read32(0x00021C4Cu),
                  mmio_read32(0x00021040u), mmio_read32(0x00021770u), mmio_read32(0x00021C48u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00008.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc08, log files:", t.count("tpc_log.txt"))
