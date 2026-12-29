# -*- coding: utf-8 -*-
import os, shutil, sys
sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src = r"C:\TEST\hs54_main_build"
dst = r"C:\TEST\tpc01_build"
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
if anchor not in t:
    print("anchor not found"); sys.exit(1)
block = r'''        /* TPC01 probe: volatile enable GPC2 TPC5 (bit5). Shadow-only writes, no FUSEWDATA/CMD_PROGRAM. */
        {
            UINT32 p_opt  = mmio_read32(0x00021768u); /* FUSE_OPT_TPC_GPC2_DISABLE */
            UINT32 p_cp   = mmio_read32(0x000215F4u); /* TPC_GPC2_DISABLE_CP */
            UINT32 p_ctrl = mmio_read32(0x00021840u); /* CTRL_OPT_TPC_GPC2 */
            UINT32 p_stat = mmio_read32(0x00021C40u); /* STATUS_OPT_TPC_GPC2 */
            Print(L"[TPC01] PRE opt21768=%08x cp215f4=%08x ctrl21840=%08x stat21c40=%08x EN=%08x GPC21c1c=%08x\n",
                  p_opt, p_cp, p_ctrl, p_stat, mmio_read32(0x00021040u), mmio_read32(0x00021C1Cu));
            mmio_write32(0x00021768u, p_opt & ~0x20u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC01] W_OPT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021768u), mmio_read32(0x00021840u), mmio_read32(0x00021C40u));
            mmio_write32(0x00021840u, 0u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC01] W_CTRL opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021768u), mmio_read32(0x00021840u), mmio_read32(0x00021C40u));
            mmio_write32(0x00021C40u, p_stat & ~0x20u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC01] W_STAT opt=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021768u), mmio_read32(0x00021840u), mmio_read32(0x00021C40u));
            mmio_write32(0x000215F4u, p_cp & ~0x20u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[TPC01] W_CP opt=%08x cp=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  mmio_read32(0x00021768u), mmio_read32(0x000215F4u), mmio_read32(0x00021840u),
                  mmio_read32(0x00021C40u), mmio_read32(0x00021040u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();'''
t = t.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", newline="").write(t)
b = open(os.path.join(dst, "build.sh"), encoding="utf-8", errors="replace").read()
b = b.replace("50HXUNLK_HS54.EFI", "TPC00001.EFI")
open(os.path.join(dst, "build.sh"), "w", encoding="utf-8", newline="").write(b)
print("patched tpc01")
