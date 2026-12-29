# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc07_build"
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
block = r'''        /* TPC07: coherent minimal GPC4 slice = GPC4 + PES0 + TPC0+TPC1 (Variant B). Chainload Windows. */
        {
            UINT32 g_dis = mmio_read32(0x00021350u), g_def = mmio_read32(0x000215C4u);
            UINT32 g_cp = mmio_read32(0x0002122Cu), g_ctrl = mmio_read32(0x0002181Cu);
            UINT32 p_dis = mmio_read32(0x00021690u), p_cp = mmio_read32(0x00021694u), p_def = mmio_read32(0x00021698u);
            UINT32 t_dis = mmio_read32(0x00021770u), t_cp = mmio_read32(0x000214C4u), t_def = mmio_read32(0x00021564u), t_ctrl = mmio_read32(0x00021848u);
            Print(L"[TPC07] PRE GPC dis=%08x def=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  g_dis, g_def, g_cp, g_ctrl, mmio_read32(0x00021C1Cu), mmio_read32(0x00021040u));
            Print(L"[TPC07] PRE PES dis=%08x cp=%08x def=%08x stat4=%08x\n",
                  p_dis, p_cp, p_def, mmio_read32(0x00021DCCu));
            Print(L"[TPC07] PRE TPC dis=%08x cp=%08x def=%08x ctrl=%08x stat4=%08x TOPO=%08x RING=%08x\n",
                  t_dis, t_cp, t_def, t_ctrl, mmio_read32(0x00021C48u),
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u));
            mmio_write32(0x00021350u, g_dis & ~0x10u);
            mmio_write32(0x000215C4u, g_def & ~0x10u);
            mmio_write32(0x0002122Cu, g_cp & ~0x10u);
            mmio_write32(0x0002181Cu, g_ctrl & ~0x10u);
            mmio_write32(0x00021690u, p_dis & ~0x00001000u);
            mmio_write32(0x00021694u, p_cp & ~0x00001000u);
            mmio_write32(0x00021698u, p_def & ~0x00001000u);
            mmio_write32(0x00021770u, t_dis & ~0x03u);
            mmio_write32(0x000214C4u, t_cp & ~0x03u);
            mmio_write32(0x00021564u, t_def & ~0x03u);
            mmio_write32(0x00021848u, t_ctrl & ~0x03u);
            uefi_call_wrapper(BS->Stall, 1, 2000);
            Print(L"[TPC07] POST GPC dis=%08x def=%08x cp=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x0002122Cu),
                  mmio_read32(0x0002181Cu), mmio_read32(0x00021C1Cu));
            Print(L"[TPC07] POST PES dis=%08x cp=%08x def=%08x stat4=%08x\n",
                  mmio_read32(0x00021690u), mmio_read32(0x00021694u), mmio_read32(0x00021698u), mmio_read32(0x00021DCCu));
            Print(L"[TPC07] POST TPC dis=%08x cp=%08x def=%08x ctrl=%08x stat4=%08x TOPO=%08x RING=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021564u),
                  mmio_read32(0x00021848u), mmio_read32(0x00021C48u),
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00007.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc07, log files:", t.count("tpc_log.txt"))
