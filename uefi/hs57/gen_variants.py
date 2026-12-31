# -*- coding: utf-8 -*-
"""Generate HS57 experimental variant sources from the 68 SM source.
Usage: python gen_variants.py  -> writes variant .c files to ./variants_src/"""
import os
base_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "unlock50x_v1.c")
base = open(base_path, "rb").read()
marker_start = b"            /* GPC2 TPC5 (TPC01) also enabled: clear bit5 in OPT/CP/CTRL */"
marker_end = b'            Print(L"[HS57] PREFLR TOPO'
i = base.index(marker_start); j = base.index(marker_end)
base_no_tpc01 = base[:i] + base[j:]
variants = [
    ("GPC4_TPC0_58SM", 0x01, 0x1000, 0x1, False),
    ("GPC4_TPC1_58SM", 0x02, 0x1000, 0x1, False),
    ("GPC4_TPC3_58SM", 0x08, 0x2000, 0x2, False),
    ("GPC4_TPC4_58SM", 0x10, 0x4000, 0x4, False),
    ("GPC4_TPC5_58SM", 0x20, 0x4000, 0x4, False),
    ("GPC4_TPC0_TPC1_60SM", 0x03, 0x1000, 0x1, False),
    ("GPC4_TPC0_TPC1_TPC3_62SM", 0x0B, 0x3000, 0x3, False),
    ("GPC4_TPC0_TPC1_TPC3_TPC4_64SM", 0x1B, 0x7000, 0x7, False),
    ("GPC4_TPC0_TPC1_TPC3_TPC4_TPC5_66SM", 0x3B, 0x7000, 0x7, False),
    ("ALL_CLEAN_68SM", 0x3B, 0x7000, 0x7, True),
]
out = os.path.join(os.path.dirname(base_path), "variants_src")
os.makedirs(out, exist_ok=True)
for name, tmask, pmask, pctrl, t01 in variants:
    s = base if t01 else base_no_tpc01
    s = s.replace(b"mmio_read32(0x00021690u) & ~0x7000u", ("mmio_read32(0x00021690u) & ~0x%04Xu" % pmask).encode())
    s = s.replace(b"mmio_read32(0x00021694u) & ~0x7000u", ("mmio_read32(0x00021694u) & ~0x%04Xu" % pmask).encode())
    s = s.replace(b"mmio_read32(0x00021698u) & ~0x7000u", ("mmio_read32(0x00021698u) & ~0x%04Xu" % pmask).encode())
    s = s.replace(b"mmio_read32(0x000219CCu) & ~0x7u", ("mmio_read32(0x000219CCu) & ~0x%Xu" % pctrl).encode(), 1)
    s = s.replace(b"mmio_read32(0x00021770u) & ~0x3Bu", ("mmio_read32(0x00021770u) & ~0x%02Xu" % tmask).encode(), 1)
    s = s.replace(b"mmio_read32(0x000214C4u) & ~0x3Bu", ("mmio_read32(0x000214C4u) & ~0x%02Xu" % tmask).encode(), 1)
    open(os.path.join(out, name + ".c"), "wb").write(s)
    print("generated", name)
