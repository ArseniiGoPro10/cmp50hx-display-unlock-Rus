# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc06_build"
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
block = r'''        /* TPC06 / D0: readback-only GPC4 all-layer probe (GPC+PES+TPC); NO Windows chainload; halt after logging. */
        {
            UINT32 g_dis = mmio_read32(0x00021350u), g_def = mmio_read32(0x000215C4u);
            UINT32 g_cp  = mmio_read32(0x0002122Cu), g_ctrl = mmio_read32(0x0002181Cu);
            UINT32 pes_dis = mmio_read32(0x00021690u), pes_cp = mmio_read32(0x00021694u), pes_def = mmio_read32(0x00021698u);
            UINT32 t_dis = mmio_read32(0x00021770u), t_cp = mmio_read32(0x000214C4u), t_def = mmio_read32(0x00021564u), t_ctrl = mmio_read32(0x00021848u);
            Print(L"[D0] PRE GPC dis=%08x def=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  g_dis, g_def, g_cp, g_ctrl, mmio_read32(0x00021C1Cu), mmio_read32(0x00021040u));
            Print(L"[D0] PRE PES dis=%08x cp=%08x def=%08x stat4=%08x\n",
                  pes_dis, pes_cp, pes_def, mmio_read32(0x00021DCCu));
            Print(L"[D0] PRE TPC dis=%08x cp=%08x def=%08x ctrl=%08x stat4=%08x\n",
                  t_dis, t_cp, t_def, t_ctrl, mmio_read32(0x00021C48u));
            Print(L"[D0] PRE TOPO gr409604=%08x ring120078=%08x gpc_units522608=%08x gpc_pes520c50=%08x\n",
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u),
                  mmio_read32(0x00522608u), mmio_read32(0x00520C50u));
            Print(L"[D0] PRE PTOP num_gpcs=%08x num_pes=%08x fs=%08x\n",
                  mmio_read32(0x00022430u), mmio_read32(0x00022460u), mmio_read32(0x00022470u));

            mmio_write32(0x00021350u, g_dis & ~0x10u);
            mmio_write32(0x000215C4u, g_def & ~0x10u);
            mmio_write32(0x0002122Cu, g_cp & ~0x10u);
            mmio_write32(0x0002181Cu, g_ctrl & ~0x10u);
            mmio_write32(0x00021690u, pes_dis & ~0x00007000u);
            mmio_write32(0x00021694u, pes_cp & ~0x00007000u);
            mmio_write32(0x00021698u, pes_def & ~0x00007000u);
            mmio_write32(0x00021770u, t_dis & ~0x3Fu);
            mmio_write32(0x000214C4u, t_cp & ~0x3Fu);
            mmio_write32(0x00021564u, t_def & ~0x3Fu);
            mmio_write32(0x00021848u, t_ctrl & ~0x3Fu);
            uefi_call_wrapper(BS->Stall, 1, 2000);

            Print(L"[D0] POST GPC dis=%08x def=%08x cp=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x0002122Cu),
                  mmio_read32(0x0002181Cu), mmio_read32(0x00021C1Cu));
            Print(L"[D0] POST PES dis=%08x cp=%08x def=%08x stat4=%08x\n",
                  mmio_read32(0x00021690u), mmio_read32(0x00021694u), mmio_read32(0x00021698u), mmio_read32(0x00021DCCu));
            Print(L"[D0] POST TPC dis=%08x cp=%08x def=%08x ctrl=%08x stat4=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021564u),
                  mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            Print(L"[D0] POST TOPO gr409604=%08x ring120078=%08x gpc_units522608=%08x gpc_pes520c50=%08x\n",
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u),
                  mmio_read32(0x00522608u), mmio_read32(0x00520C50u));
            Print(L"[D0] POST PTOP num_gpcs=%08x num_pes=%08x fs=%08x\n",
                  mmio_read32(0x00022430u), mmio_read32(0x00022460u), mmio_read32(0x00022470u));

            /* close 7 PLM gates with canonical closed values */
            mmio_write32(0x000210E0u, 0xFFFFFF8Fu);
            mmio_write32(0x000210DCu, 0xFFFFFF8Fu);
            mmio_write32(0x00088AB4u, 0xFFFFFF8Fu);
            mmio_write32(0x0008E1B0u, 0xFFFFFF8Fu);
            mmio_write32(0x0000E5C4u, 0xFFFFFFCFu);
            mmio_write32(0x0000E2B0u, 0xFFFFFFCCu);
            mmio_write32(0x0000E2B4u, 0xFFFFFFCFu);
            uefi_call_wrapper(BS->Stall, 1, 200);
            Print(L"[D0] GATES_CLOSED E0=%08x FS=%08x XVE=%08x XP3G=%08x E5C4=%08x E2B0=%08x E2B4=%08x\n",
                  mmio_read32(0x000210E0u), mmio_read32(0x000210DCu), mmio_read32(0x00088AB4u),
                  mmio_read32(0x0008E1B0u), mmio_read32(0x0000E5C4u), mmio_read32(0x0000E2B0u), mmio_read32(0x0000E2B4u));
            Print(L"[D0] HALT_NO_CHAINLOAD power cycle to return to HS54\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00006.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc06 (D0), log files:", t.count("tpc_log.txt"))
