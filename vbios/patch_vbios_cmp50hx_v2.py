#!/usr/bin/env python3
"""Offline builder for CMP 50HX (TU102 PG150) software-override VBIOS v1.

Reads the verified SPI dump (1 MiB, active bank starts at file offset 0x28600),
extracts the single active ROM image chain (0x50400 bytes), restores the display
topology/scripts/clocks from TU102 2080 Ti FE/EVGA reference values, recomputes
the per-image sum8 checksums, validates the result, and writes the payload for
the Windows `vbios` REG_BINARY driver override.

NO SPI access, NO flashing, NO registry writes happen here.
"""
from __future__ import annotations

import argparse
import hashlib
import pathlib
import struct
import sys

DUMP = pathlib.Path(r"C:\Users\user\Documents\CMP_50_HX\1.bin")
FE = pathlib.Path(r"C:\Users\user\Documents\Default Project\cmp50hx_research\roms\2080tiFoundersEdition.rom")
OUT_DEFAULT = pathlib.Path(r"C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v2.bin")
DUMP_SHA256 = "a18b1985eb1193c11c93933314b7062d5ef647d4e3c48e1ad708edc064432213"
BANK0_OFF = 0x28600
CHAIN_LEN = 0x50400
LEGACY_LEN = 0xF800
PCI_ID = (0x10DE, 0x1E09)

# Five ROM images of the active bank: (start, end)
SEGMENTS = [
    ("legacy", 0x00000, 0x0F800),
    ("efi", 0x0F800, 0x20800),
    ("data1", 0x20800, 0x2BE00),
    ("data2", 0x2BE00, 0x4E800),
    ("data3", 0x4E800, 0x50400),
]
CHECKSUM_SEGMENTS = [(0x00000, 0x0F800), (0x20800, 0x2BE00), (0x2BE00, 0x4E800)]

# TU102 reference DP_INFO LEVELS table (FE == EVGA == proven TU106 V19 table)
TU102_DP_LEVELS = bytes.fromhex(
    "1501021b0b032116042b29061e0103230e042d1e06280104301306350106"
    "1400021909031f13042924061d0003220c042919062600042d1006330006"
    "0b00020f0603130e041818040e0002120703160f04120003160904170004"
    "0f0022170a331e0f44271266170033210944270e661f0144270866270066"
)
CMP_DP_LEVELS_PLACEHOLDER = bytes.fromhex(
    "140022190a331e14442b28661e0033250f442f21662800443214663c0066"
    "140022190a331e14442b28661e0033250f442f21662800443214663c0066"
    "140022190a331e14442b28661e0033250f442f21662800443214663c0066"
    "0f00221609331d0e44271266170033210944270e661f0044270966270066"
)


def enc_ps6(nom_mhz: int, min_mhz: int, max_mhz: int) -> bytes:
    assert 0 <= nom_mhz <= 0x3FFF and 0 <= min_mhz <= 0x3FFF and 0 <= max_mhz <= 0x3FFF
    return struct.pack("<HI", nom_mhz, (min_mhz & 0x3FFF) | ((max_mhz & 0x3FFF) << 14))


class Builder:
    def __init__(self, chain: bytes, fe_legacy: bytes):
        self.orig = chain
        self.buf = bytearray(chain)
        self.fe = fe_legacy
        self.patches: list[tuple[int, bytes, str]] = []

    def patch(self, off: int, data: bytes, exp: bytes | None = None, label: str = "") -> None:
        data = bytes(data)
        if exp is not None:
            got = bytes(self.buf[off:off + len(data)])
            if got != bytes(exp):
                raise ValueError(
                    f"EXPECT FAIL [{label}] @0x{off:05x}: got {got.hex()} expected {bytes(exp).hex()}"
                )
        self.patches.append((off, data, label))
        self.buf[off:off + len(data)] = data

    def build(self) -> bytearray:
        self._topology()
        self._bit_and_gpio()
        self._display_scripts()
        self._tmds_table_pll()
        self._dp_padctl()
        self._dp_info()
        self._clocks()
        self._check_overlaps()
        self._fix_checksums()
        return self.buf

    # ------------------------------------------------------------------ topology
    def _topology(self) -> None:
        # DCB 4.1: J6 HDMI on Pad Macro1/link A (IFPC), J3 DP on Pad Macro2/link A (IFPE)
        self.patch(0x53CA, b"\x10", b"\x00", "DCB header count -> 16")
        dcb = [
            # FE DCB idx3: TMDS, OR=2 (Pad Macro1), EDID/CCB5 (i2c5/aux2), heads=0xF,
            # connector=1 (HDMI-A, HPD_C/GPIO27), bus=1, HDMI enable, sub-link A (IFPC)
            (0x02011F52, 0x00020010),
            # FE DCB idx4: DP, OR=4 (Pad Macro2), EDID/CCB7 (i2c7/aux4), heads=0xF,
            # connector=2 (DP_EXT, HPD_E/GPIO18), bus=2, DP link A (IFPE)
            (0x04822F76, 0x04600010),
            (0x0000000E, 0x00000000),  # EOL
        ]
        for i in range(16):
            w0, w1 = dcb[i] if i < len(dcb) else (0x0000000F, 0)  # Skip Entry
            self.patch(0x53EB + i * 8, struct.pack("<II", w0, w1), label=f"DCB[{i}]")
        # Connector table: keep FE numbering (connector 1 = J6 HDMI, connector 2 = J3 DP)
        self.patch(0x55E3, b"\x10", b"\x00", "Connector header count -> 16")
        self.patch(0x55E6, self.fe[0x5455:0x5455 + 16 * 4], label="Connector entries (FE layout)")

    def _bit_and_gpio(self) -> None:
        # BIT 'T' TMDS info pointer, 'U' display scripting pointer + clear NO_DISPLAY_SUBSYSTEM,
        # 'd' DP info pointer.
        self.patch(0x03CC, b"\x4D\x52", b"\x00\x00", "BIT T -> TMDS table 0x524D")
        self.patch(0x03CE, b"\x51\x4F", b"\x00\x00", "BIT U display script -> 0x4F51")
        self.patch(0x03D0, b"\x00", b"\x02", "BIT U flags: clear NO_DISPLAY_SUBSYSTEM")
        self.patch(0x03E1, b"\x35\x68", b"\x00\x00", "BIT d -> DP info table 0x6835")
        # Restore cleared display GPIO entries from FE (lines 1,4,14,17,18,24,27,29)
        for line in (1, 4, 14, 17, 18, 24, 27, 29):
            co = 0x4BC6 + 6 + line * 6
            fo = 0x4A45 + 6 + line * 6
            self.patch(co, self.fe[fo:fo + 6], label=f"GPIO line {line}")

    # -------------------------------------------------------- display scripts
    def _display_scripts(self) -> None:
        # Records idx0..idx4: gutted TMDS IED drive/pre-emphasis and PADCTL TX_PU bytes.
        specs = {
            0: (0x5495, 0x5626, [(0xA1, "3d3e3f3a"), (0xAA, "3d3e3f3a"), (0xB3, "05050505"),
                                 (0xBC, "05050505"), (0xD0, "3f3f3f33"), (0xDD, "0f0f0f00"),
                                 (0xFE, "20"), (0x10B, "20")]),
            1: (0x55A7, 0x5738, [(0x9F, "00"), (0xBD, "20")]),
            2: (0x5673, 0x5804, [(0xA1, "3a3c3a3a"), (0xAA, "3d3e3f3a"), (0xB3, "00020000"),
                                 (0xBC, "05050505"), (0xE0, "00"), (0xFE, "20"), (0x10B, "20")]),
            3: (0x5785, 0x5916, [(0x9F, "00"), (0xBD, "20")]),
            4: (0x5851, 0x59E2, [(0xA1, "3f3f3f3a"), (0xAA, "3f3e3f3a"), (0xB3, "0f0f0f05"),
                                 (0xBC, "0f050505"), (0xD0, "3f3f3f33"), (0xDD, "0f0f0f00"),
                                 (0xFE, "20"), (0x10B, "20")]),
        }
        for idx, (febase, cmpbase, items) in specs.items():
            for rel, new_hex in items:
                new = bytes.fromhex(new_hex)
                assert self.fe[febase + rel:febase + rel + len(new)] == new, (
                    f"reference mismatch idx{idx} rel {rel:#x}"
                )
                self.patch(cmpbase + rel, new, label=f"display idx{idx} +0x{rel:x}")

        # Record idx5: TMDS drive bytes, PADCTL, SOR_SEQ_INST, shared DP before_lt PLL/analog.
        cmp5, fe5 = 0x5AF4, 0x5963
        idx5 = [
            (0x02F, "27" * 5), (0x03C, "00000000"),
            (0x070, "27" * 5), (0x07D, "00000000"),
            (0x0B1, "27" * 5), (0x0BE, "03000004"),
            (0x0F2, "27" * 5), (0x0FF, "06000005"),
            (0x1FF, "03"), (0x203, "02"), (0x207, "02"), (0x20B, "02"),
            (0x223, "03"), (0x227, "03"), (0x22B, "03"), (0x22F, "03"),
            (0x233, "03"), (0x237, "03"), (0x23B, "03"),
            (0x269, "0cf0ffff42040000"),  # 0x61c138 mask 0xFFFFF00C, data 0x442
            (0x278, "0505"),              # SOR_PLL0 data low/high bytes -> 0x05050310
            (0x28B, "38"),                # SOR_PLL4 byte -> 0x38000500
        ]
        for rel, new_hex in idx5:
            new = bytes.fromhex(new_hex)
            assert rel + len(new) <= 0x429
            assert self.fe[fe5 + rel:fe5 + rel + len(new)] == new, f"reference mismatch idx5 +0x{rel:x}"
            self.patch(cmp5 + rel, new, label=f"display idx5 +0x{rel:x}")

    # ------------------------------------------------------------ TMDS table
    def _tmds_table_pll(self) -> None:
        blocks = [0x52E4, 0x5317, 0x534A, 0x537D]
        for bi, b in enumerate(blocks):
            if bi < 3:
                # SOR_PLL0: 0x01000000 -> 0x05050000
                self.patch(b + 8, b"\x05\x05", b"\x00\x01", f"TMDS blk{bi} SOR_PLL0")
            else:
                # SOR_PLL0 @ 340 MHz: 0x01000000 -> 0x03050300
                self.patch(b + 7, b"\x03\x05\x03", b"\x00\x00\x01", "TMDS blk3 SOR_PLL0")
            # SOR_PLL4: 0x00000500 -> 0x58000500 / 0x48000500 / 0x38000500
            # v2 FIX: the 0x6e data dword is at b+0x17..b+0x1A (bytes 00 05 00 XX);
            # v1 wrongly wrote b+0x19, producing 0x00580500 (PLL enable/VCO bits lost).
            self.patch(b + 0x1A, bytes([(0x58, 0x48, 0x38, 0x38)[bi]]), b"\x00", f"TMDS blk{bi} SOR_PLL4")
            # SOR_PLL2: clear bit0: 0x00020001 -> 0x00020000
            self.patch(b + 0x21, b"\x00", b"\x01", f"TMDS blk{bi} SOR_PLL2 bit0")
        # v2 FIX: TMDS table +0x0B max TMDS clock field: 0x57E4 (22500 = 225.0 MHz) -> 0xEA60 (60000 = 600.0 MHz)
        self.patch(0x5258, b"\x60\xea", b"\xe4\x57", "TMDS max clock 22500 -> 60000 (600 MHz)")
        # 0x61C138 analog subA in TMDS table: mask fffffffc/data 1 -> mask fffff00c/data 442
        self.patch(0x53B2, b"\x0c\xf0\xff\xff", b"\xfc\xff\xff\xff", "TMDS 0x61C138 mask")
        self.patch(0x53B6, b"\x42\x04\x00\x00", b"\x01\x00\x00\x00", "TMDS 0x61C138 data")

    # ------------------------------------------------------------- DP scripts
    def _dp_padctl(self) -> None:
        # 20 gutted PADCTL TX_PU writes (5 DP record sets x 4 speed bins): 0x5000/0x4000/0x3000 -> 0x2000
        instrs = [
            0x6027, 0x6038, 0x6049, 0x605A, 0x606B, 0x607C, 0x608D, 0x609E,
            0x6213, 0x6224, 0x6235, 0x6246, 0x6257, 0x6268, 0x6279, 0x628A,
            0x63F6, 0x6407, 0x6418, 0x6429,
        ]
        for c in instrs:
            ins = bytes(self.buf[c:c + 13])
            if not (ins[:10] == bytes.fromhex("6e30c16160ff0fffff00") and ins[11:13] == b"\x00\x00"
                    and ins[10] in (0x30, 0x40, 0x50)):
                raise ValueError(f"unexpected DP TX_PU instruction @0x{c:05x}: {ins.hex()}")
            self.patch(c + 10, b"\x20", label=f"DP PADCTL TX_PU @0x{c + 10:05x}")

    def _dp_info(self) -> None:
        self.patch(0x6840, b"\x28", b"\x19", "DP_INFO header[11] 0x19 -> 0x28")
        self.patch(0x6850, TU102_DP_LEVELS, CMP_DP_LEVELS_PLACEHOLDER, "DP_INFO LEVELS 120B")

    # ---------------------------------------------------------------- clocks
    def _clocks(self) -> None:
        # Clock Domain table entries HUBCLK/DISPCLK (no 27 MHz static lock)
        self.patch(0x75D5, bytes.fromhex("020b0f170200007100ffff"),
                   bytes.fromhex("000b0f1b0000007100ffff"), "Clock Domain HUBCLK")
        self.patch(0x75F6, bytes.fromhex("010004000000008000ffff"),
                   bytes.fromhex("0000041b0000008000ffff"), "Clock Domain DISPCLK")
        # Clock Programming table: DISPCLK entries 0..4, HUBCLK entries 11..15
        cp = 0x20D9B
        for k, src in [(0, 0x11), (1, 0x11), (2, 0x01), (3, 0x01), (4, 0x01),
                       (11, 0x12), (12, 0x12), (13, 0x12), (14, 0x12), (15, 0x12)]:
            self.patch(cp + k * 28, bytes([src]), label=f"ClockProg entry {k} source=0x{src:02x}")
        # P-State 3.5 table: remove 27/27/27 locks in PS0/PS3/PS6
        ps = 0x2BF5F
        lock = bytes.fromhex("1b001bc00600")
        for idx, hub, disp in [
            (0, (202, 202, 202), (1080, 810, 1080)),
            (3, (540, 405, 810), (1080, 810, 1330)),
            (6, (540, 405, 810), (1080, 810, 1330)),
        ]:
            off = ps + idx * 65
            self.patch(off + 29, enc_ps6(*hub), lock, f"P-State {idx} HUBCLK")
            self.patch(off + 47, enc_ps6(*disp), lock, f"P-State {idx} DISPCLK")

    def _check_overlaps(self) -> None:
        ps = sorted(self.patches)
        for (o1, d1, l1), (o2, d2, l2) in zip(ps, ps[1:]):
            if o2 < o1 + len(d1):
                raise ValueError(f"overlapping patches: {l1} and {l2}")

    def _fix_checksums(self) -> None:
        for s, e in CHECKSUM_SEGMENTS:
            self.buf[e - 1] = 0
            self.buf[e - 1] = (-sum(self.buf[s:e - 1])) & 0xFF
            assert sum(self.buf[s:e]) & 0xFF == 0


# ---------------------------------------------------------------- validation
def u16(d: bytes, o: int) -> int:
    return struct.unpack_from("<H", d, o)[0]


def chain_end(rom: bytes) -> int:
    at = 0
    seen = 0
    while True:
        sig = u16(rom, at)
        hdr = at + u16(rom, at + 0x18)
        expected = b"PCIR" if sig == 0xAA55 else b"NPDS"
        if rom[hdr:hdr + 4] != expected:
            raise ValueError(f"missing PCI/NPDS structure at 0x{at:x}")
        blocks = u16(rom, hdr + 0x10)
        last = bool(rom[hdr + 0x15] & 0x80)
        npde = (hdr + u16(rom, hdr + 0x0A) + 0xF) & ~0xF
        if rom[npde:npde + 4] == b"NPDE" and u16(rom, npde + 4) in (0x100, 0x101):
            blocks = u16(rom, npde + 8)
            if u16(rom, npde + 6) >= 0x0B:
                last = bool(rom[npde + 0x0A] & 0x80)
        at += blocks * 512
        seen += 1
        if last:
            return at
        if seen > 16:
            raise ValueError("unterminated image chain")


def validate(chain: bytes, require_display: bool = True) -> dict:
    if len(chain) != CHAIN_LEN:
        raise ValueError(f"wrong chain length {len(chain):#x}")
    pcir = u16(chain, 0x18)
    if chain[pcir:pcir + 4] != b"PCIR":
        raise ValueError("legacy PCIR missing")
    vid, did = struct.unpack_from("<HH", chain, pcir + 4)
    if (vid, did) != PCI_ID:
        raise ValueError(f"wrong PCI ID {vid:04x}:{did:04x}")
    if u16(chain, pcir + 0x10) * 512 != LEGACY_LEN:
        raise ValueError("unexpected legacy image length")
    if chain[0x190:0x194] != b"NPDE" or u16(chain, 0x194) not in (0x100, 0x101):
        raise ValueError("legacy NPDE header missing")
    # exactly one legacy image: scan 512-byte steps for 55aa + PCIR + reserved 0
    legacy = []
    for off in range(0, len(chain) - 0x200 + 1, 0x200):
        if chain[off:off + 2] != b"\x55\xAA":
            continue
        rel = u16(chain, off + 0x18)
        h = off + rel
        if h + 0x18 <= len(chain) and chain[h:h + 4] == b"PCIR" and chain[h + 0x14] == 0:
            length = u16(chain, h + 0x10) * 512
            if struct.unpack_from("<I", chain, h + 4)[0] == (0x10DE | (0x1E09 << 16)) and length:
                legacy.append(off)
    if legacy != [0]:
        raise ValueError(f"legacy image list != [0]: {legacy}")
    if chain_end(chain) != len(chain):
        raise ValueError(f"chain end {chain_end(chain):#x} != {len(chain):#x}")
    if len(chain) > 512 * 1024:
        raise ValueError("over Turing 512 KiB limit")
    for name, s, e in SEGMENTS:
        if sum(chain[s:e]) & 0xFF:
            raise ValueError(f"sum8 {name} != 0")
        print(f"  segment {name:6s} 0x{s:05x}..0x{e:05x} size=0x{e - s:x} sum8=00")
    if not require_display:
        return {"pcir": pcir, "ssha": hashlib.sha256(chain).hexdigest(), "len": len(chain)}
    # BIT table and restored pointers
    bit = 0x1B0
    if chain[bit:bit + 12] != bytes.fromhex("ffb84249540000010c061146"):
        raise ValueError("BIT header invalid")
    if u16(chain, 0x3CC) != 0x524D or u16(chain, 0x3CE) != 0x4F51 or chain[0x3D0] != 0 or u16(chain, 0x3E1) != 0x6835:
        raise ValueError("BIT display pointers wrong")
    if chain[0x4F51:0x4F55] != bytes.fromhex("2205020e") or chain[0x6835:0x6839] != bytes.fromhex("420d0207"):
        raise ValueError("display scripting / DP info headers wrong")
    if chain[0x524D:0x524D + 4] != bytes.fromhex("200d0400"):
        raise ValueError("TMDS table header wrong")
    # DCB / connectors
    if chain[0x53C8:0x53CC] != bytes.fromhex("41231008"):
        raise ValueError("DCB header wrong")
    dcbs = [struct.unpack_from("<II", chain, 0x53EB + i * 8) for i in range(16)]
    if dcbs[0] != (0x02011F52, 0x00020010) or dcbs[1] != (0x04822F76, 0x04600010):
        raise ValueError("DCB entries wrong")
    if chain[0x55E1:0x55E6] != bytes.fromhex("4005100400"):
        raise ValueError("connector header wrong")
    if chain[0x55E6:0x55EA] != bytes.fromhex("46000200") or chain[0x55EA:0x55EE] != bytes.fromhex("61010100"):
        raise ValueError("connector entries wrong")
    # known fixed fields
    if chain[0x68C7 - 0] != TU102_DP_LEVELS[-1]:
        raise ValueError("DP LEVELS tail wrong")
    if bytes(chain[0x6850:0x68C8]) != TU102_DP_LEVELS:
        raise ValueError("DP LEVELS wrong")
    if chain[0x6840] != 0x28:
        raise ValueError("DP info header[11] wrong")
    if bytes(chain[0x75D5:0x75E0]) != bytes.fromhex("020b0f170200007100ffff"):
        raise ValueError("Clock HUBCLK wrong")
    if bytes(chain[0x75F6:0x7601]) != bytes.fromhex("010004000000008000ffff"):
        raise ValueError("Clock DISPCLK wrong")
    # v2 TMDS fixes: 600 MHz max field and enabled SOR_PLL4 values (00 05 00 58/48/38/38)
    if bytes(chain[0x5258:0x525A]) != bytes.fromhex("60ea"):
        raise ValueError("TMDS max clock field wrong (expected 60000 = 0xEA60)")
    for bi, (b, pll4) in enumerate(zip((0x52E4, 0x5317, 0x534A, 0x537D), (0x58, 0x48, 0x38, 0x38))):
        if bytes(chain[b + 0x17:b + 0x1B]) != bytes([0x00, 0x05, 0x00, pll4]):
            raise ValueError(f"TMDS blk{bi} SOR_PLL4 wrong: {chain[b + 0x17:b + 0x1B].hex()}")
    # all PADCTL TX_PU gutted writes normalized
    for c in [0x6027, 0x6038, 0x6049, 0x605A, 0x606B, 0x607C, 0x608D, 0x609E,
              0x6213, 0x6224, 0x6235, 0x6246, 0x6257, 0x6268, 0x6279, 0x628A,
              0x63F6, 0x6407, 0x6418, 0x6429]:
        if chain[c + 10] != 0x20:
            raise ValueError(f"DP TX_PU @0x{c + 10:05x} not fixed")
    return {"pcir": pcir, "ssha": hashlib.sha256(chain).hexdigest(), "len": len(chain)}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dump", type=pathlib.Path, default=DUMP)
    ap.add_argument("--fe", type=pathlib.Path, default=FE)
    ap.add_argument("--out", type=pathlib.Path, default=OUT_DEFAULT)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    raw_dump = args.dump.read_bytes()
    if hashlib.sha256(raw_dump).hexdigest() != DUMP_SHA256:
        print(f"WARNING: dump SHA256 differs from known reference: {hashlib.sha256(raw_dump).hexdigest()}", file=sys.stderr)
    chain = raw_dump[BANK0_OFF:BANK0_OFF + CHAIN_LEN]
    fe = args.fe.read_bytes()
    fe_legacy = fe[BANK0_OFF:BANK0_OFF + LEGACY_LEN]
    print(f"dump: {args.dump} ({len(raw_dump)} B, sha256={hashlib.sha256(raw_dump).hexdigest()})")
    print(f"active bank: file 0x{BANK0_OFF:x}..0x{BANK0_OFF + CHAIN_LEN:x}, payload {CHAIN_LEN} B")
    validate(chain, require_display=False)
    print("source validation OK")

    b = Builder(chain, fe_legacy)
    out = b.build()
    out_b = bytes(out)
    print(f"patches applied: {len(b.patches)}; diff bytes: {sum(1 for x, y in zip(chain, out_b) if x != y)}")
    info = validate(out_b)
    print(f"output validation OK; sha256={info['ssha']}")
    if args.dry_run:
        print("dry-run: not writing")
        return 0
    if args.out.exists():
        print(f"refusing to overwrite existing {args.out}", file=sys.stderr)
        return 2
    args.out.write_bytes(out_b)
    print(f"WROTE {args.out} ({len(out_b)} B, sha256={hashlib.sha256(out_b).hexdigest()})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
