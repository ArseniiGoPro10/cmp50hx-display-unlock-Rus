# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc03_build"
if os.path.exists(dst):
    shutil.rmtree(dst)
shutil.copytree(src, dst)
for f in os.listdir(dst):
    if f.endswith((".o", ".so", ".EFI")):
        try: os.remove(os.path.join(dst, f))
        except OSError: pass
p = os.path.join(dst, "unlock50x_v1.c")
t = open(p, encoding="utf-8", errors="replace").read()
anchor = "        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */\n        hs49_step5b();"
assert anchor in t
block = r'''        /* TPC03 probe: volatile enable GPC4 TPC0 (bit0) + clear GPC4 disable bit4. Shadow-only writes. */
        {
            UINT32 p_stat_gpc = mmio_read32(0x00021C1Cu); /* STATUS_OPT_GPC */
            UINT32 p_gpc_cp   = mmio_read32(0x0002122Cu); /* GPC_DISABLE_CP */
            UINT32 p_ctrl_gpc = mmio_read32(0x0002181Cu); /* CTRL_OPT_GPC */
            UINT32 p_opt  = mmio_read32(0x00021770u); /* FUSE_OPT_TPC_GPC4_DISABLE */
            UINT32 p_cp   = mmio_read32(0x000214C4u); /* TPC_GPC4_DISABLE_CP */
            UINT32 p_ctrl = mmio_read32(0x00021848u); /* CTRL_OPT_TPC_GPC4 */
            UINT32 p_stat = mmio_read32(0x00021C48u); /* STATUS_OPT_TPC_GPC4 */
            Print(L"[TPC03] PRE gpc21c1c=%08x gpc2122c=%08x gpc2181c=%08x opt21770=%08x cp214c4=%08x ctrl21848=%08x stat21c48=%08x EN=%08x\n",
                  p_stat_gpc, p_gpc_cp, p_ctrl_gpc, p_opt, p_cp, p_ctrl, p_stat, mmio_read32(0x00021040u));
            Print(L"[TPC03] AUX 214c8=%08x 21564=%08x 215c4=%08x\n",
                  mmio_read32(0x000214C8u), mmio_read32(0x00021564u), mmio_read32(0x000215C4u));
            mmio_write32(0x00021770u, p_opt & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC03] W_OPT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x00021848u, p_ctrl & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC03] W_CTRL opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x00021C48u, p_stat & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC03] W_STAT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x000214C4u, p_cp & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC03] W_CP opt=%08x cp=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x0002181Cu, p_ctrl_gpc & ~0x10u);
            mmio_write32(0x00021C1Cu, p_stat_gpc & ~0x10u);
            mmio_write32(0x0002122Cu, p_gpc_cp & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC03] W_GPC gpc21c1c=%08x gpc2122c=%08x gpc2181c=%08x opt=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  mmio_read32(0x00021C1Cu), mmio_read32(0x0002122Cu), mmio_read32(0x0002181Cu),
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021848u),
                  mmio_read32(0x00021C48u), mmio_read32(0x00021040u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00003.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc03")
