#!/usr/bin/env python3
"""
Host-RM KernelDisplay patch for NVIDIA 621.47 nvlddmkm.sys (CMP 50HX / TU102 PG150).

Offline only: reads the source driver, writes a NEW patched copy, updates the PE
checksum and emits a JSON report. Never touches the installed driver, registry,
ESP or hardware.

Patch sites (RVA = image base 0x140000000):
  P0 0x17823AE  74 14 -> 90 90          [v2+ only]
      pGpu HAL init 0x1781C40: `je 0x17823C4` skipped storing [pGpu+0x150]=0x120BA0
      when the second chip descriptor word == 2. For this GPU class:
        descriptor word 2 -> [pGpu+0x150] is NULL and F88/F89 stay 0.
      Stock code never calls [pGpu+0x150] because its F88/F89 gates skip the
      check; the v1 image forced the call (P3/P4) and crashed with BSOD 0x1E
      (execute AV at address 0). P0 restores the store, so the call is valid.

  P1 0x120D86  0F 95 C0 -> B0 01 90
      gpuCheckEngineWithOrderList: class 0x55952E (KernelDisplay) predicate
      `return [pGpu+0xF89] != 0` becomes `return 1`.

  P2 0x120BDE  74 73 -> EB 73          [v1 / v3 only]
      Force the host engine-order path B (0x120C53, reads
      [pGpu+0x2310]+0x6A430) instead of the GSP client table path A.
      No-op when F88 is already 0 (the descriptor-class-2 case); dropped in v2.

  P3 0x122D32  74 17 -> 90 90
      engine-removal helper 0x122D00: remove the `F89==0 && F88==0 -> skip
      check` gate so gpuCheckEngineWithOrderList is consulted before removal.

  P4 0x1275A8  74 1A -> 90 90
      0x127490 loop: same host-RM gate removed for engines without an object.

Variants:
  v1 = P1 P2 P3 P4   (first test image; KNOWN BAD: boot loop, BSOD 0x1E at call 0)
  v2 = P0 P1 P3 P4   (corrected host-RM candidate; no NULL [pGpu+0x150] call)
  v3 = P0 P1 P2 P3 P4 (v2 plus forced path B; P2 is a no-op if F88==0)

Usage:
  python patch_nvlddmkm_hostrm.py                          # v2 dry-run
  python patch_nvlddmkm_hostrm.py --apply                  # write v2 image
  python patch_nvlddmkm_hostrm.py --variant v1 --check P   # verify old image
  python patch_nvlddmkm_hostrm.py --check PATH             # verify v2 image
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path

import pefile

DEFAULT_SRC = Path(r"C:\TEST\drv62147\Display.Driver\nvlddmkm.sys")
V1_OUT = Path(r"C:\TEST\nvlddmkm_62147_hostrm_patched.sys")
V1_REPORT = Path(r"C:\TEST\nvlddmkm_62147_hostrm_patch_report.json")
V2_OUT = Path(r"C:\TEST\nvlddmkm_62147_hostrm_v2_patched.sys")
V2_REPORT = Path(r"C:\TEST\nvlddmkm_62147_hostrm_v2_patch_report.json")

EXPECTED_SRC_SIZE = 102_275_488
EXPECTED_SRC_SHA256 = "6c2465c631fc70d022aa01dfa0b8a7bf2f54bbee93c3e28d3edab4d9ec10f710"
EXPECTED_IMAGE_BASE = 0x140000000
EXPECTED_DRIVER_VERSION = "32.0.16.2147"


@dataclass(frozen=True)
class Patch:
    key: str
    name: str
    rva: int
    old: bytes
    new: bytes
    note: str


P0 = Patch(
    key="P0",
    name="P0_init_engine_check_slot_always",
    rva=0x17823AE,
    old=bytes.fromhex("74 14"),
    new=bytes.fromhex("90 90"),
    note="0x1781C40 HAL init: je 0x17823C4 -> nop nop; always store [pGpu+0x150]=0x120BA0 (fixes NULL call)",
)
P1 = Patch(
    key="P1",
    name="P1_kerneldisplay_predicate_true",
    rva=0x120D86,
    old=bytes.fromhex("0F 95 C0"),
    new=bytes.fromhex("B0 01 90"),
    note="cmp byte [rdi+0xF89],sil; setne al -> mov al,1; nop (class 0x55952E)",
)
P2 = Patch(
    key="P2",
    name="P2_force_host_engine_order_path",
    rva=0x120BDE,
    old=bytes.fromhex("74 73"),
    new=bytes.fromhex("EB 73"),
    note="je 0x120C53 -> jmp 0x120C53 (always use host path at 0x120C53)",
)
P3 = Patch(
    key="P3",
    name="P3_always_call_engine_check_in_remove_helper",
    rva=0x122D32,
    old=bytes.fromhex("74 17"),
    new=bytes.fromhex("90 90"),
    note="0x122D00: je 0x122D4B (skip check when f89=f88=0) -> nop nop",
)
P4 = Patch(
    key="P4",
    name="P4_always_call_engine_check_in_missing_engine_loop",
    rva=0x1275A8,
    old=bytes.fromhex("74 1A"),
    new=bytes.fromhex("90 90"),
    note="0x127490 loop: je 0x1275C4 (skip check when f89=f88=0) -> nop nop",
)

VARIANTS: dict[str, tuple[Patch, ...]] = {
    "v1": (P1, P2, P3, P4),
    "v2": (P0, P1, P3, P4),
    "v3": (P0, P1, P2, P3, P4),
}
DEFAULT_VARIANT = "v2"


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def pe_checksum(data: bytes, checksum_offset: int) -> int:
    """Standard PE image checksum (zero checksum field, 16-bit one's complement sum + length)."""
    buf = bytearray(data)
    buf[checksum_offset:checksum_offset + 4] = b"\x00\x00\x00\x00"
    if len(buf) & 1:
        buf.append(0)
    total = 0
    for i in range(0, len(buf), 2):
        total += buf[i] | (buf[i + 1] << 8)
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + len(data)) & 0xFFFFFFFF


def load_pe(data: bytes) -> pefile.PE:
    pe = pefile.PE(data=data, fast_load=True)
    if pe.FILE_HEADER.Machine != 0x8664:
        raise SystemExit(f"unexpected PE machine: {pe.FILE_HEADER.Machine:#x}")
    if pe.OPTIONAL_HEADER.Magic != 0x20B:
        raise SystemExit(f"unexpected optional header magic: {pe.OPTIONAL_HEADER.Magic:#x}")
    if pe.OPTIONAL_HEADER.ImageBase != EXPECTED_IMAGE_BASE:
        raise SystemExit(f"unexpected image base: {pe.OPTIONAL_HEADER.ImageBase:#x}")
    return pe


def rva_to_off(pe: pefile.PE, data: bytes, rva: int) -> int:
    """Translate an RVA to a raw file offset using section headers, with bounds checks."""
    for sec in pe.sections:
        va = sec.VirtualAddress
        vsize = max(sec.Misc_VirtualSize, sec.SizeOfRawData)
        if va <= rva < va + vsize:
            delta = rva - va
            if delta >= sec.SizeOfRawData:
                raise SystemExit(f"RVA {rva:#x} lies in zero-filled area of {sec.Name!r}")
            off = sec.PointerToRawData + delta
            if off + 16 > len(data):
                raise SystemExit(f"RVA {rva:#x} maps past EOF ({off:#x})")
            return off
    raise SystemExit(f"RVA {rva:#x} is outside all PE sections")


def checksum_offset(pe: pefile.PE) -> int:
    off = pe.OPTIONAL_HEADER.get_file_offset() + 0x40
    stored = struct.unpack_from("<I", pe.__data__, off)[0]
    if stored != pe.OPTIONAL_HEADER.CheckSum:
        raise SystemExit("internal checksum offset mismatch")
    return off


def verify_source(src: Path) -> bytes:
    if not src.exists():
        raise SystemExit(f"source not found: {src}")
    data = src.read_bytes()
    if len(data) != EXPECTED_SRC_SIZE:
        raise SystemExit(f"source size mismatch: {len(data)} != {EXPECTED_SRC_SIZE}")
    digest = sha256(data)
    if digest != EXPECTED_SRC_SHA256:
        raise SystemExit(f"source sha256 mismatch: {digest} != {EXPECTED_SRC_SHA256}")
    return data


def locate_sites(pe: pefile.PE, data: bytes, patches: tuple[Patch, ...]) -> list[dict]:
    sites = []
    for p in patches:
        if len(p.old) != len(p.new):
            raise SystemExit(f"{p.name}: old/new length mismatch")
        off = rva_to_off(pe, data, p.rva)
        cur = data[off:off + len(p.old)]
        occurrences = data.count(p.old)
        if cur != p.old:
            raise SystemExit(
                f"{p.name}: bytes at RVA {p.rva:#x} (off {off:#x}) are {cur.hex(' ')} "
                f"not expected {p.old.hex(' ')}"
            )
        # The RVA is explicit; global byte uniqueness is not required (short x86
        # patterns repeat), but keep the occurrence count in the report.
        sites.append(
            {
                "key": p.key,
                "name": p.name,
                "rva": p.rva,
                "file_offset": off,
                "old": p.old.hex(" "),
                "new": p.new.hex(" "),
                "pattern_occurrences_in_image": occurrences,
                "note": p.note,
            }
        )
    return sites


def apply_patches(pe: pefile.PE, data: bytes, patches: tuple[Patch, ...]) -> tuple[bytes, list[dict], dict]:
    sites = locate_sites(pe, data, patches)
    ck_off = checksum_offset(pe)
    old_checksum = struct.unpack_from("<I", data, ck_off)[0]
    computed_old = pe_checksum(data, ck_off)
    if computed_old != old_checksum:
        raise SystemExit(
            f"source PE checksum mismatch: stored {old_checksum:#x} computed {computed_old:#x}"
        )
    buf = bytearray(data)
    for s in sites:
        off = s["file_offset"]
        new = bytes.fromhex(s["new"])
        buf[off:off + len(new)] = new
    new_checksum = pe_checksum(bytes(buf), ck_off)
    struct.pack_into("<I", buf, ck_off, new_checksum)
    out = bytes(buf)

    # Self-verify: diff must contain only patch sites + the checksum field.
    diff = [i for i in range(len(data)) if data[i] != out[i]]
    allowed = set()
    for s in sites:
        allowed.update(range(s["file_offset"], s["file_offset"] + len(bytes.fromhex(s["new"]))))
    allowed.update(range(ck_off, ck_off + 4))
    unexpected = [i for i in diff if i not in allowed]
    if unexpected:
        raise SystemExit(f"unexpected diff bytes at {[hex(x) for x in unexpected[:8]]}")
    if len(out) != len(data):
        raise SystemExit("output size differs from source")

    # Re-parse and verify the checksum field, sections and security directory.
    pe2 = pefile.PE(data=out, fast_load=True)
    if pe2.OPTIONAL_HEADER.CheckSum != new_checksum:
        raise SystemExit("patched PE checksum readback failed")
    if pe_checksum(out, ck_off) != new_checksum:
        raise SystemExit("patched PE checksum verification failed")

    meta = {
        "pe_checksum_offset": ck_off,
        "old_checksum": old_checksum,
        "new_checksum": new_checksum,
        "changed_bytes_excluding_checksum": sum(
            1 for i in diff if not (ck_off <= i < ck_off + 4)
        ),
        "checksum_field_bytes_changed": sum(
            1 for i in diff if ck_off <= i < ck_off + 4
        ),
        "diff_count_total": len(diff),
        "security_dir_rva": pe2.OPTIONAL_HEADER.DATA_DIRECTORY[4].VirtualAddress,
        "security_dir_size": pe2.OPTIONAL_HEADER.DATA_DIRECTORY[4].Size,
    }
    return out, sites, meta


def cmd_check(path: Path, patches: tuple[Patch, ...], variant: str) -> int:
    data = path.read_bytes()
    pe = load_pe(data)
    print(f"file        : {path}")
    print(f"variant     : {variant} ({', '.join(p.key for p in patches)})")
    print(f"size        : {len(data)}")
    print(f"sha256      : {sha256(data)}")
    print(f"checksum    : stored={pe.OPTIONAL_HEADER.CheckSum:#x}")
    ck_off = checksum_offset(pe)
    computed = pe_checksum(data, ck_off)
    print(f"checksum calc: {computed:#x} ({'OK' if computed == pe.OPTIONAL_HEADER.CheckSum else 'MISMATCH'})")
    sec = pe.OPTIONAL_HEADER.DATA_DIRECTORY[4]
    print(f"security dir: rva={sec.VirtualAddress:#x} size={sec.Size:#x}")
    ok = computed == pe.OPTIONAL_HEADER.CheckSum
    for p in patches:
        off = rva_to_off(pe, data, p.rva)
        cur = data[off:off + len(p.new)]
        status = "NEW" if cur == p.new else ("OLD" if cur == p.old else "UNKNOWN")
        print(f"patch {p.name:<52} rva={p.rva:#x} off={off:#x} bytes={cur.hex(' ')} -> {status}")
        ok = ok and status == "NEW"
    print("RESULT:", "PATCHED_IMAGE_OK" if ok else "NOT_THE_EXPECTED_PATCHED_IMAGE")
    return 0 if ok else 2


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--src", type=Path, default=DEFAULT_SRC)
    ap.add_argument("--variant", choices=sorted(VARIANTS), default=DEFAULT_VARIANT)
    ap.add_argument("--out", type=Path, default=None)
    ap.add_argument("--report", type=Path, default=None)
    ap.add_argument("--apply", action="store_true", help="write patched image (default: dry-run)")
    ap.add_argument("--force", action="store_true", help="overwrite existing --out/--report")
    ap.add_argument("--check", type=Path, help="verify an existing (possibly signed) image and exit")
    args = ap.parse_args(argv)

    patches = VARIANTS[args.variant]
    if args.out is None:
        args.out = V1_OUT if args.variant == "v1" else V2_OUT
    if args.report is None:
        args.report = V1_REPORT if args.variant == "v1" else V2_REPORT

    if args.check:
        return cmd_check(args.check, patches, args.variant)

    data = verify_source(args.src)
    pe = load_pe(data)
    out, sites, meta = apply_patches(pe, data, patches)
    out_sha = sha256(out)

    summary = {
        "generated_utc": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "variant": args.variant,
        "patch_keys": [p.key for p in patches],
        "source": str(args.src),
        "source_size": len(data),
        "source_sha256": sha256(data),
        "driver_version": EXPECTED_DRIVER_VERSION,
        "image_base": hex(EXPECTED_IMAGE_BASE),
        "patches": sites,
        "meta": meta,
        "output": str(args.out),
        "output_size": len(out),
        "output_sha256": out_sha,
        "applied": bool(args.apply),
    }

    print(f"variant     : {args.variant} ({', '.join(p.key for p in patches)})")
    print(f"source      : {args.src}")
    print(f"size        : {len(data)}")
    print(f"sha256      : {sha256(data)}")
    print(f"PE checksum : old={meta['old_checksum']:#x} new={meta['new_checksum']:#x} (offset {meta['pe_checksum_offset']:#x})")
    print(
        f"diff bytes  : {meta['changed_bytes_excluding_checksum']} code byte(s); "
        f"checksum field 4 B ({meta['checksum_field_bytes_changed']} B changed); "
        f"total differing bytes {meta['diff_count_total']}"
    )
    for s in sites:
        print(f"  {s['name']:<52} RVA {s['rva']:#06x}  off {s['file_offset']:#08x}  {s['old']} -> {s['new']}")
        print(f"    {s['note']}")
    print(f"output sha256 (pre-sign): {out_sha}")

    if not args.apply:
        print("DRY-RUN: nothing written. Re-run with --apply to emit the patched image.")
        return 0

    if (args.out.exists() or args.report.exists()) and not args.force:
        raise SystemExit("output/report already exists; use --force to overwrite")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(out)
    args.report.write_text(json.dumps(summary, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    if sha256(args.out.read_bytes()) != out_sha:
        raise SystemExit("written file readback hash mismatch")
    print(f"written     : {args.out}")
    print(f"report      : {args.report}")
    print("PATCH_APPLIED_OFFLINE (installed driver / registry untouched)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
