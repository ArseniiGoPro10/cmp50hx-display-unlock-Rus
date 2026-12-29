# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc04_build"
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
block = r'''        /* TPC04 probe: enable GPC4 TPC0 (bit0) via OPT_GPC_DISABLE 0x21350 bit4 clear + TPC shadows. Shadow-only. */
        {
            UINT32 p_gpc_opt = mmio_read32(0x00021350u); /* FUSE_OPT_GPC_DISABLE */
            UINT32 p_gpc_def = mmio_read32(0x000215C4u); /* FUSE_OPT_GPC_DEFECTIVE */
            UINT32 p_stat_gpc = mmio_read32(0x00021C1Cu); /* STATUS_OPT_GPC */
            UINT32 p_gpc_cp   = mmio_read32(0x0002122Cu); /* GPC_DISABLE_CP */
            UINT32 p_ctrl_gpc = mmio_read32(0x0002181Cu); /* CTRL_OPT_GPC */
            UINT32 p_opt  = mmio_read32(0x00021770u); /* FUSE_OPT_TPC_GPC4_DISABLE */
            UINT32 p_cp   = mmio_read32(0x000214C4u); /* TPC_GPC4_DISABLE_CP */
            UINT32 p_ctrl = mmio_read32(0x00021848u); /* CTRL_OPT_TPC_GPC4 */
            UINT32 p_stat = mmio_read32(0x00021C48u); /* STATUS_OPT_TPC_GPC4 */
            UINT32 p_def  = mmio_read32(0x00021564u); /* TPC_GPC4_DEFECTIVE */
            Print(L"[TPC04] PRE gpc_opt21350=%08x gpc_def215c4=%08x stat_gpc21c1c=%08x gpc_cp2122c=%08x ctrl_gpc2181c=%08x\n",
                  p_gpc_opt, p_gpc_def, p_stat_gpc, p_gpc_cp, p_ctrl_gpc);
            Print(L"[TPC04] PRE opt21770=%08x cp214c4=%08x ctrl21848=%08x stat21c48=%08x tpc_def21564=%08x EN=%08x\n",
                  p_opt, p_cp, p_ctrl, p_stat, p_def, mmio_read32(0x00021040u));
            mmio_write32(0x00021350u, p_gpc_opt & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] W_GPC_OPT gpc_opt=%08x stat_gpc=%08x gpc_cp=%08x opt_tpc=%08x stat_tpc4=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x00021C1Cu), mmio_read32(0x0002122Cu),
                  mmio_read32(0x00021770u), mmio_read32(0x00021C48u));
            mmio_write32(0x0002181Cu, p_ctrl_gpc & ~0x10u);
            mmio_write32(0x0002122Cu, p_gpc_cp & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] W_GPC_CTRL gpc_opt=%08x ctrl_gpc=%08x stat_gpc=%08x gpc_cp=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x0002181Cu), mmio_read32(0x00021C1Cu), mmio_read32(0x0002122Cu));
            mmio_write32(0x00021770u, p_opt & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] W_OPT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x00021848u, p_ctrl & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] W_CTRL opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x00021C48u, p_stat & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] W_STAT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021770u), mmio_read32(0x00021848u), mmio_read32(0x00021C48u));
            mmio_write32(0x000214C4u, p_cp & ~0x01u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC04] FINAL gpc_opt=%08x stat_gpc=%08x gpc_cp=%08x opt=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x00021C1Cu), mmio_read32(0x0002122Cu),
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021848u),
                  mmio_read32(0x00021C48u), mmio_read32(0x00021040u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00004.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc04")
