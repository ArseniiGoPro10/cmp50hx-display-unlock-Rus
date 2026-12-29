# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc05_build"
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
block = r'''        /* TPC05 control: enable GPC4 (clear OPT_GPC_DISABLE 0x21350 bit4 + OPT_GPC_DEFECTIVE 0x215c4 bit4); all GPC4 TPC masks stay 0x3f. */
        {
            UINT32 p_gpc_opt = mmio_read32(0x00021350u); /* FUSE_OPT_GPC_DISABLE */
            UINT32 p_gpc_def = mmio_read32(0x000215C4u); /* FUSE_OPT_GPC_DEFECTIVE */
            UINT32 p_gpc_cp  = mmio_read32(0x0002122Cu); /* GPC_DISABLE_CP */
            UINT32 p_ctrl_gpc = mmio_read32(0x0002181Cu); /* CTRL_OPT_GPC */
            UINT32 p_stat_gpc = mmio_read32(0x00021C1Cu); /* STATUS_OPT_GPC */
            UINT32 p_opt = mmio_read32(0x00021770u); /* OPT_TPC_GPC4 (unchanged) */
            UINT32 p_stat = mmio_read32(0x00021C48u); /* STATUS_OPT_TPC_GPC4 */
            Print(L"[TPC05] PRE gpc_opt21350=%08x gpc_def215c4=%08x gpc_cp2122c=%08x ctrl_gpc2181c=%08x stat_gpc21c1c=%08x\n",
                  p_gpc_opt, p_gpc_def, p_gpc_cp, p_ctrl_gpc, p_stat_gpc);
            Print(L"[TPC05] PRE opt21770=%08x stat21c48=%08x EN=%08x\n",
                  p_opt, p_stat, mmio_read32(0x00021040u));
            mmio_write32(0x00021350u, p_gpc_opt & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC05] W_GPC_OPT gpc_opt=%08x gpc_def=%08x stat_gpc=%08x gpc_cp=%08x opt_tpc=%08x stat_tpc4=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x00021C1Cu),
                  mmio_read32(0x0002122Cu), mmio_read32(0x00021770u), mmio_read32(0x00021C48u));
            mmio_write32(0x000215C4u, p_gpc_def & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC05] W_GPC_DEF gpc_opt=%08x gpc_def=%08x stat_gpc=%08x gpc_cp=%08x stat_tpc4=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x00021C1Cu),
                  mmio_read32(0x0002122Cu), mmio_read32(0x00021C48u));
            mmio_write32(0x0002181Cu, p_ctrl_gpc & ~0x10u);
            mmio_write32(0x0002122Cu, p_gpc_cp & ~0x10u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC05] FINAL gpc_opt=%08x gpc_def=%08x gpc_cp=%08x ctrl_gpc=%08x stat_gpc=%08x opt=%08x stat=%08x EN=%08x\n",
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x0002122Cu),
                  mmio_read32(0x0002181Cu), mmio_read32(0x00021C1Cu), mmio_read32(0x00021770u),
                  mmio_read32(0x00021C48u), mmio_read32(0x00021040u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00005.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc05, log files:", t.count("tpc_log.txt"))
