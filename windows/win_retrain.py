#!/usr/bin/env python3
"""OS-side minimal PCIe retrain after HS43 EFI seed (Windows, admin).

No PnP disable/enable, no FLR, no Link Disable, no policy writes, no 0x8872C kick.
Only:
  - read PCI config via WinRing0 and BAR0 state via ThrottleStop (read-only)
  - write LnkCtl2 TLS on GPU and root port
  - pulse Retrain Link on root/GPU via 16-bit LnkCtl write (clear bit5 -> 300ms -> set bit5)
  - poll LnkSta / LnkSta2
Stage A: TLS=2 -> Gen2 x16; if pass, Stage B: TLS=3 -> Gen3 x16 (requires EqualizationComplete
on both ends and LinkEqualizationRequest clear).
Temporarily loads ThrottleStop.sys + WinRing0x64.sys from ProgramData\\50HXUnlock\\drivers,
then stops/deletes services and removes only files copied by this run.
"""
import ctypes
from ctypes import wintypes
import hashlib
import os
import shutil
import subprocess
import sys
import time

LOG_PATH = r"C:\TEST\win_retrain_log.txt"
DRV_SRC = r"C:\ProgramData\50HXUnlock\drivers"
DRV_DST = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "drivers")
SERVICES = [("ThrottleStop", "ThrottleStop.sys", r"\\.\ThrottleStop"),
            ("WinRing0_1_2_0", "WinRing0x64.sys", r"\\.\WinRing0_1_2_0")]

IOCTL_RPCI = (40000 << 16) | (1 << 14) | (0x851 << 2)
IOCTL_WPCI = (40000 << 16) | (2 << 14) | (0x852 << 2)
IOCTL_TSR = 0x80006498
IOCTL_TSW = 0x8000649C

INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                            wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD,
                            wintypes.HANDLE]
k32.CreateFileW.restype = wintypes.HANDLE
k32.DeviceIoControl.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPVOID,
                                wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
                                ctypes.POINTER(wintypes.DWORD), wintypes.LPVOID]
k32.DeviceIoControl.restype = wintypes.BOOL
k32.CloseHandle.argtypes = [wintypes.HANDLE]
k32.CloseHandle.restype = wintypes.BOOL

_logf = None


def log(msg):
    line = "%s %s" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg)
    try:
        print(line, flush=True)
    except Exception:
        pass
    if _logf:
        _logf.write(line + "\n")
        _logf.flush()


def is_admin():
    try:
        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def open_device(name):
    h = k32.CreateFileW(name, 0xC0000000, 0, None, 3, 0x80, None)
    if not h or h == INVALID_HANDLE_VALUE:
        raise OSError("open %s failed err=%d" % (name, ctypes.get_last_error()))
    return h


def close_handle(h):
    if h:
        try:
            k32.CloseHandle(h)
        except Exception:
            pass


def ioctl(h, code, in_buf, out_len):
    n = wintypes.DWORD(0)
    in_b = ctypes.create_string_buffer(in_buf, len(in_buf)) if in_buf else None
    out_b = ctypes.create_string_buffer(out_len) if out_len else None
    ok = k32.DeviceIoControl(h, code, in_b, len(in_buf) if in_buf else 0,
                             out_b, out_len, ctypes.byref(n), None)
    if not ok:
        raise OSError("ioctl 0x%x failed err=%d" % (code, ctypes.get_last_error()))
    return bytes(out_b.raw[:n.value]) if out_b else b""


def pci_rd32(wh, bdf, reg):
    ib = bdf.to_bytes(4, "little") + reg.to_bytes(4, "little")
    ob = ioctl(wh, IOCTL_RPCI, ib, 4)
    if len(ob) < 4:
        raise OSError("pci read short %d" % len(ob))
    return int.from_bytes(ob[:4], "little")


def pci_wr(wh, bdf, reg, data):
    ib = bdf.to_bytes(4, "little") + reg.to_bytes(4, "little") + bytes(data)
    ioctl(wh, IOCTL_WPCI, ib, 0)


def ts_read(th, addr):
    ib = addr.to_bytes(8, "little")
    ob = ioctl(th, IOCTL_TSR, ib, 4)
    if len(ob) < 4:
        raise OSError("ts read short %d" % len(ob))
    return int.from_bytes(ob[:4], "little")


def is_sentinel(v):
    return v == 0xFFFFFFFF or (v & 0xFFFF0000) == 0xBADF0000 or (v & 0xFFFF0000) == 0xBAD00000


def find_gpu(wh):
    for bus in range(8):
        for dev in range(32):
            for fn in range(8):
                bdf = (bus << 8) | (dev << 3) | fn
                try:
                    v = pci_rd32(wh, bdf, 0x00)
                except Exception:
                    continue
                if v != 0xFFFFFFFF and (v & 0xFFFF) == 0x10DE and ((v >> 16) & 0xFFFF) == 0x1E09:
                    return bdf
    return None


def find_root(wh, gpu_bdf):
    gpu_bus = (gpu_bdf >> 8) & 0xFF
    for dev in range(32):
        for fn in range(8):
            bdf = (dev << 3) | fn
            try:
                v = pci_rd32(wh, bdf, 0x00)
                if v in (0, 0xFFFFFFFF):
                    continue
                cls = pci_rd32(wh, bdf, 0x08)
                if ((cls >> 16) & 0xFFFF) != 0x0604:
                    continue
                br = pci_rd32(wh, bdf, 0x18)
                if ((br >> 8) & 0xFF) == gpu_bus:
                    return bdf
            except Exception:
                continue
    return None


def pcie_cap(wh, bdf):
    pos = pci_rd32(wh, bdf, 0x34) & 0xFF
    for _ in range(48):
        if pos < 0x40 or pos > 0xFC:
            return 0
        d = pci_rd32(wh, bdf, pos & ~3)
        off = pos & 3
        cid = (d >> (off * 8)) & 0xFF
        nxt = (d >> (off * 8 + 8)) & 0xFF
        if cid == 0x10:
            return pos
        pos = nxt
    return 0


def read_lnk(wh, bdf, cap):
    cs = pci_rd32(wh, bdf, cap + 0x10)
    c2 = pci_rd32(wh, bdf, cap + 0x30)
    return {
        "lnkcap": pci_rd32(wh, bdf, cap + 0x0C),
        "lnkctl": cs & 0xFFFF,
        "lnksta": (cs >> 16) & 0xFFFF,
        "lnkcap2": pci_rd32(wh, bdf, cap + 0x2C),
        "lnkctl2": c2 & 0xFFFF,
        "lnksta2": (c2 >> 16) & 0xFFFF,
    }


def fmt_lnk(tag, d):
    return ("%s CAP=%08x CTL=%04x STA=%04x CAP2=%08x CTL2=%04x STA2=%04x (speed=%u width=%u train=%u)"
            % (tag, d["lnkcap"], d["lnkctl"], d["lnksta"], d["lnkcap2"], d["lnkctl2"], d["lnksta2"],
               d["lnksta"] & 0xF, (d["lnksta"] >> 4) & 0x3F, (d["lnksta"] >> 11) & 1))


def sc_run(args):
    try:
        r = subprocess.run(["sc.exe"] + args, capture_output=True, text=True,
                           errors="replace", timeout=20)
        return r.returncode, (r.stdout or "") + (r.stderr or "")
    except Exception as e:
        return -1, str(e)


def service_exists(name):
    rc, _ = sc_run(["query", name])
    return rc == 0


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def driver_ready():
    try:
        r = subprocess.run([r"C:\Windows\System32\nvidia-smi.exe",
                            "--query-gpu=name", "--format=csv,noheader"],
                           capture_output=True, text=True, timeout=15)
        smi_ok = r.returncode == 0 and "CMP 50HX" in (r.stdout or "")
    except Exception:
        smi_ok = False
    rc, out = sc_run(["query", "nvlddmkm"])
    svc_ok = (rc == 0 and "RUNNING" in out.upper())
    return smi_ok, svc_ok


def ensure_drivers(created_svcs, copied_files):
    # Preflight both backup drivers before any side effect.
    for svc, fname, _ in SERVICES:
        src = os.path.join(DRV_SRC, fname)
        if not os.path.isfile(src) or os.path.getsize(src) == 0:
            raise RuntimeError("backup driver missing/empty: %s" % src)
    # Preflight destinations: missing = copy (and remove later), same hash = reuse,
    # different existing file = abort without overwriting.
    for svc, fname, _ in SERVICES:
        src = os.path.join(DRV_SRC, fname)
        dst = os.path.join(DRV_DST, fname)
        if os.path.isfile(dst):
            if os.path.getsize(dst) != os.path.getsize(src) or sha256_file(dst) != sha256_file(src):
                raise RuntimeError("existing destination differs, refusing overwrite: %s" % dst)
    for svc, fname, _ in SERVICES:
        src = os.path.join(DRV_SRC, fname)
        dst = os.path.join(DRV_DST, fname)
        if not os.path.isfile(dst):
            os.makedirs(DRV_DST, exist_ok=True)
            shutil.copyfile(src, dst)
            copied_files.append(dst)
            log("DRV_COPY %s -> %s sha=%s" % (src, dst, sha256_file(dst)))
        else:
            log("DRV_REUSE %s sha=%s" % (dst, sha256_file(dst)))
        existed = service_exists(svc)
        if not existed:
            rc, out = sc_run(["create", svc, "type=", "kernel", "start=", "demand",
                              "binPath=", r"\SystemRoot\System32\drivers\%s" % fname])
            log("SC_CREATE %s rc=%d out=%s" % (svc, rc, out.strip().replace("\n", " | ")[:300]))
            if rc == 0:
                created_svcs.append(svc)
        else:
            log("SC_PREEXISTING %s" % svc)
        rc, out = sc_run(["start", svc])
        log("SC_START %s rc=%d out=%s" % (svc, rc, out.strip().replace("\n", " | ")[:300]))


def cleanup_drivers(created_svcs, copied_files):
    for svc in created_svcs:
        rc1, _ = sc_run(["stop", svc])
        time.sleep(0.4)
        rc2, _ = sc_run(["delete", svc])
        log("SC_CLEANUP %s stop_rc=%d delete_rc=%d" % (svc, rc1, rc2))
    for p in copied_files:
        try:
            if os.path.isfile(p):
                os.remove(p)
                log("DRV_REMOVED %s" % p)
        except Exception as e:
            log("DRV_REMOVE_FAIL %s: %s" % (p, e))


def set_tls(wh, bdf, cap, tls, tag):
    try:
        d = pci_rd32(wh, bdf, cap + 0x30)
    except Exception as e:
        log("TLS_SET %s read_err=%s" % (tag, e))
        return None
    old16 = d & 0xFFFF
    if old16 in (0xFFFF, 0x0000) or d == 0xFFFFFFFF:
        log("TLS_SET %s invalid_old=%04x raw=%08x" % (tag, old16, d))
        return None
    new16 = (old16 & 0xFFF0) | (tls & 0xF)
    try:
        pci_wr(wh, bdf, cap + 0x30, bytes([new16 & 0xFF, (new16 >> 8) & 0xFF]))
        time.sleep(0.02)
        rb = pci_rd32(wh, bdf, cap + 0x30) & 0xFFFF
    except Exception as e:
        log("TLS_SET %s write/read_err=%s" % (tag, e))
        return None
    log("TLS_SET %s old=%04x want=%04x readback=%04x ok=%d" % (tag, old16, new16, rb, int((rb & 0xF) == tls)))
    return rb


def restore_tls(wh, reason, g_tls, p_tls):
    if not wh or not gcap or not pcap:
        log("RESTORE_TLS skip reason=%s" % reason)
        return
    log("RESTORE_TLS begin reason=%s gpu_want=%x root_want=%x" % (reason, g_tls & 0xF, p_tls & 0xF))
    rg = set_tls(wh, GPU_BDF, gcap, g_tls & 0xF, "GPU_RESTORE")
    rp = set_tls(wh, ROOT_BDF, pcap, p_tls & 0xF, "ROOT_RESTORE")
    log("RESTORE_TLS end gpu=%s root=%s" % (("%04x" % rg) if rg is not None else "ERR",
                                            ("%04x" % rp) if rp is not None else "ERR"))


def retrain_pulse(wh, bdf, cap, tag):
    try:
        d = pci_rd32(wh, bdf, cap + 0x10)
    except Exception as e:
        log("PULSE_ABORT %s first_read_err=%s" % (tag, e))
        return False
    ctl = d & 0xFFFF
    sta = (d >> 16) & 0xFFFF
    if ctl in (0xFFFF, 0x0000) or sta == 0xFFFF:
        log("PULSE_ABORT %s bad ctl/sta=%04x/%04x" % (tag, ctl, sta))
        return False
    if (ctl & 0x0010) != 0:
        log("PULSE_ABORT %s link_disable_set ctl=%04x" % (tag, ctl))
        return False
    lo = ctl & ~0x0020
    try:
        pci_wr(wh, bdf, cap + 0x10, bytes([lo & 0xFF, (lo >> 8) & 0xFF]))
        time.sleep(0.3)
        d2 = pci_rd32(wh, bdf, cap + 0x10)
    except Exception as e:
        log("PULSE_ABORT %s mid_err=%s" % (tag, e))
        return False
    ctl2 = d2 & 0xFFFF
    sta2 = (d2 >> 16) & 0xFFFF
    if ctl2 in (0xFFFF, 0x0000) or (ctl2 & 0x0010) != 0:
        log("PULSE_ABORT %s second_read_bad ctl=%04x sta=%04x" % (tag, ctl2, sta2))
        return False
    hi = ctl2 | 0x0020
    try:
        pci_wr(wh, bdf, cap + 0x10, bytes([hi & 0xFF, (hi >> 8) & 0xFF]))
        time.sleep(0.02)
        d3 = pci_rd32(wh, bdf, cap + 0x10)
    except Exception as e:
        log("PULSE_ABORT %s post_err=%s" % (tag, e))
        return False
    log("PULSE %s pre_ctl=%04x pre_sta=%04x after_clear_ctl=%04x sta=%04x wrote=%04x post_ctl=%04x post_sta=%04x"
        % (tag, ctl, sta, ctl2, sta2, hi, d3 & 0xFFFF, (d3 >> 16) & 0xFFFF))
    return True


def poll_link(wh, gcap, pcap, label, width, want_speed, seconds):
    max_g = 0
    max_u = 0
    saw_pass = False
    saw_speed = False
    eq_pending_logged = False
    t0 = time.time()
    n = 0
    while time.time() - t0 < seconds:
        try:
            g = read_lnk(wh, GPU_BDF, gcap)
            p = read_lnk(wh, ROOT_BDF, pcap)
        except Exception as e:
            log("POLL %s n=%02d LINK_READ_ERR %s" % (label, n, e))
            time.sleep(0.05)
            n += 1
            continue
        valid = True
        for d in (g, p):
            if d["lnksta"] in (0x0000, 0xFFFF) or d["lnkctl"] in (0x0000, 0xFFFF) or \
               d["lnkctl2"] in (0x0000, 0xFFFF) or d["lnksta2"] == 0xFFFF:
                valid = False
        if not valid:
            log("POLL %s n=%02d LINK_DOWN_OR_INVALID gpu_sta=%04x up_sta=%04x gpu_ctl=%04x up_ctl=%04x gpu_ctl2=%04x up_ctl2=%04x"
                % (label, n, g["lnksta"], p["lnksta"], g["lnkctl"], p["lnkctl"], g["lnkctl2"], p["lnkctl2"]))
            time.sleep(0.05)
            n += 1
            continue
        gs = g["lnksta"] & 0xF
        ps = p["lnksta"] & 0xF
        gw = (g["lnksta"] >> 4) & 0x3F
        pw = (p["lnksta"] >> 4) & 0x3F
        max_g = max(max_g, gs)
        max_u = max(max_u, ps)
        if gs >= 2 or ps >= 2 or n < 5 or (n % 10 == 0):
            log("POLL %s n=%02d gpu_speed=%u width=%u sta=%04x sta2=%04x ctl2=%04x | up_speed=%u width=%u sta=%04x sta2=%04x ctl2=%04x"
                % (label, n, gs, gw, g["lnksta"], g["lnksta2"], g["lnkctl2"],
                   ps, pw, p["lnksta"], p["lnksta2"], p["lnkctl2"]))
        basic_ok = (gs == want_speed and ps == want_speed and gw == width and pw == width and
                    (g["lnksta"] & 0x0800) == 0 and (p["lnksta"] & 0x0800) == 0 and
                    (g["lnkctl"] & 0x0010) == 0 and (p["lnkctl"] & 0x0010) == 0 and
                    (g["lnkctl2"] & 0xF) == want_speed and (p["lnkctl2"] & 0xF) == want_speed)
        if gs == want_speed and ps == want_speed and gw == width and pw == width:
            saw_speed = True
        eq_ok = True
        if want_speed == 3:
            eq_ok = bool(g["lnksta2"] & 0x0002) and bool(p["lnksta2"] & 0x0002) and \
                    not bool(g["lnksta2"] & 0x0020) and not bool(p["lnksta2"] & 0x0020)
            if basic_ok and not eq_ok and not eq_pending_logged:
                eq_pending_logged = True
                log("SPEED_OK_EQ_INCOMPLETE %s gpu_sta2=%04x up_sta2=%04x eq_gpu=%d eq_up=%d req_gpu=%d req_up=%d"
                    % (label, g["lnksta2"], p["lnksta2"], int(bool(g["lnksta2"] & 2)), int(bool(p["lnksta2"] & 2)),
                       int(bool(g["lnksta2"] & 0x20)), int(bool(p["lnksta2"] & 0x20))))
        if basic_ok and eq_ok:
            saw_pass = True
            log("POLL_LIVE_PASS %s n=%02d gpu_sta=%04x gpu_sta2=%04x up_sta=%04x up_sta2=%04x"
                % (label, n, g["lnksta"], g["lnksta2"], p["lnksta"], p["lnksta2"]))
        time.sleep(0.05)
        n += 1
    log("POLL_SUMMARY %s samples=%d max_gpu_speed=%u max_up_speed=%u want=%u saw_speed=%d saw_pass=%d"
        % (label, n, max_g, max_u, want_speed, int(saw_speed), int(saw_pass)))
    return saw_pass, saw_speed, max_g, max_u


def nvidia_smi(tag):
    try:
        r = subprocess.run([r"C:\Windows\System32\nvidia-smi.exe",
                            "--query-gpu=name,pcie.link.gen.max,pcie.link.gen.current,pcie.link.width.current,pcie.link.width.max",
                            "--format=csv"], capture_output=True, text=True, timeout=20)
        log("NVIDIA_SMI %s rc=%d %s" % (tag, r.returncode, (r.stdout or "").strip().replace("\n", " | ")))
        return r.returncode == 0
    except Exception as e:
        log("NVIDIA_SMI %s err=%s" % (tag, e))
        return False


GPU_BDF = None
ROOT_BDF = None
gcap = None
pcap = None


def main():
    global GPU_BDF, ROOT_BDF, gcap, pcap, _logf
    _logf = open(LOG_PATH, "a", encoding="utf-8")
    log("=== WIN_RETRAIN start pid=%d admin=%d ===" % (os.getpid(), int(is_admin())))
    if not is_admin():
        log("ABORT not elevated")
        return 2
    created_svcs = []
    copied_files = []
    handles = []
    wh = None
    th = None
    tls_written = False
    g_orig = None
    p_orig = None
    ok = False
    try:
        # Require nvlddmkm RUNNING and nvidia-smi OK before touching anything.
        ready = False
        for attempt in range(40):
            smi_ok, svc_ok = driver_ready()
            if smi_ok and svc_ok:
                ready = True
                break
            if attempt in (0, 5, 15, 30):
                log("WAIT_DRIVER attempt=%d smi_ok=%s nvlddmkm_running=%s" % (attempt, smi_ok, svc_ok))
            time.sleep(0.5)
        if not ready:
            log("ABORT nvlddmkm/nvidia-smi not ready")
            return 3
        log("DRIVER_READY nvlddmkm=RUNNING")
        nvidia_smi("before")

        ensure_drivers(created_svcs, copied_files)
        for _ in range(50):
            try:
                if wh is None:
                    wh = open_device(r"\\.\WinRing0_1_2_0")
                    handles.append(wh)
                if th is None:
                    th = open_device(r"\\.\ThrottleStop")
                    handles.append(th)
                if wh and th:
                    break
            except Exception:
                pass
            time.sleep(0.1)
        if not wh or not th:
            log("ABORT could not open WinRing0/ThrottleStop handles wh=%s th=%s" % (bool(wh), bool(th)))
            return 3
        GPU_BDF = find_gpu(wh)
        log("GPU_BDF=%s" % (("%02x:%02x.%x" % ((GPU_BDF >> 8) & 0xFF, (GPU_BDF >> 3) & 0x1F, GPU_BDF & 7)) if GPU_BDF is not None else None))
        if GPU_BDF is None:
            log("ABORT GPU 10de:1e09 not found")
            return 3
        ROOT_BDF = find_root(wh, GPU_BDF)
        log("ROOT_BDF=%s" % (("%02x:%02x.%x" % ((ROOT_BDF >> 8) & 0xFF, (ROOT_BDF >> 3) & 0x1F, ROOT_BDF & 7)) if ROOT_BDF is not None else None))
        if ROOT_BDF is None:
            log("ABORT root port not found")
            return 3
        gcap = pcie_cap(wh, GPU_BDF)
        pcap = pcie_cap(wh, ROOT_BDF)
        log("PCIE_CAP gpu=0x%x root=0x%x" % (gcap, pcap))
        if not gcap or not pcap:
            log("ABORT PCIe cap missing")
            return 3

        bar0raw = pci_rd32(wh, GPU_BDF, 0x10)
        if (bar0raw & 0x6) == 0x4:
            hi = pci_rd32(wh, GPU_BDF, 0x14)
            bar0 = ((hi << 32) | (bar0raw & 0xFFFFFFF0))
        else:
            bar0 = bar0raw & 0xFFFFFFF0
        log("BAR0=0x%x raw=0x%08x" % (bar0, bar0raw))
        if bar0 == 0 or bar0 >= 0xFFFFFFFFFFFFFFF0:
            log("ABORT BAR0 invalid")
            return 3

        bar_regs = [(0x88084, "LCAP"), (0x88088, "LNKSTA_MIRROR"), (0x880A4, "LCAP2"),
                    (0x880A8, "LNKCTL2_MIRROR"), (0x8860C, "VSEC"), (0x88610, "HIER"),
                    (0x8841C, "PRIV_MISC_1"), (0x8E110, "XP3G_OVR0"), (0x8E120, "XP3G_VAL0"),
                    (0x8C2C0, "CYA0"), (0x8C040, "LINK_CFG0"), (0x8C1C0, "PL_LINK_RATE"),
                    (0x8872C, "OVR_LTSSM"), (0x8E1B0, "XP3G_PLM"), (0x21040, "EN_SW_OVERRIDE"),
                    (0x21250, "OPT_GEN3_SPEED"), (0x2157C, "OPT_GEN23"), (0x21580, "OPT_GEN3_BOOT")]
        bar_vals = {}
        for off, name in bar_regs:
            try:
                v = ts_read(th, bar0 + off)
                bar_vals[name] = v
                log("BAR %s 0x%05x=%08x" % (name, off, v))
            except Exception as e:
                log("BAR %s 0x%05x read_err=%s" % (name, off, e))
        pl = bar_vals.get("PL_LINK_RATE")
        cfg = bar_vals.get("LINK_CFG0")
        if pl is not None and cfg is not None:
            rate_field = (pl >> 17) & 0x3
            log("PL_DECODE pl=%08x bits23_20=%x bit20=%u bit16=%u rate_field18_17=%u cfg=%08x cfg_rate19_18=%u"
                % (pl, (pl >> 20) & 0xF, (pl >> 20) & 1, (pl >> 16) & 1, rate_field, cfg, (cfg >> 18) & 0x3))
            if rate_field < 2:
                log("WARN PL_TARGET_LOW rate_field=%u" % rate_field)
        if bar_vals.get("EN_SW_OVERRIDE") != 1:
            log("ABORT EN_SW_OVERRIDE != 1 (%s)" % bar_vals.get("EN_SW_OVERRIDE"))
            return 4
        if bar_vals.get("LCAP") is None or is_sentinel(bar_vals["LCAP"]) or (bar_vals["LCAP"] & 0xF) < 2:
            log("ABORT BAR LCAP invalid/not >=Gen2 (%s)" % bar_vals.get("LCAP"))
            return 4

        g0 = read_lnk(wh, GPU_BDF, gcap)
        p0 = read_lnk(wh, ROOT_BDF, pcap)
        log("INIT " + fmt_lnk("GPU", g0))
        log("INIT " + fmt_lnk("ROOT", p0))
        width = (g0["lnksta"] >> 4) & 0x3F
        if width == 0 or width != ((p0["lnksta"] >> 4) & 0x3F):
            log("ABORT bad baseline width gpu=%u root=%u" % (width, (p0["lnksta"] >> 4) & 0x3F))
            return 3
        if (g0["lnkctl"] & 0x0010) != 0 or (p0["lnkctl"] & 0x0010) != 0:
            log("ABORT baseline Link Disable set gpu_ctl=%04x root_ctl=%04x" % (g0["lnkctl"], p0["lnkctl"]))
            return 3
        if (g0["lnkcap"] & 0xF) < 2 or (p0["lnkcap"] & 0xF) < 2:
            log("ABORT config LnkCap <Gen2 gpu=%x root=%x" % (g0["lnkcap"] & 0xF, p0["lnkcap"] & 0xF))
            return 4
        gen3_capable = ((g0["lnkcap"] & 0xF) == 3 and (p0["lnkcap"] & 0xF) == 3 and
                        (bar_vals.get("LCAP", 0) & 0xF) == 3)
        if gen3_capable:
            log("SEED_CONFIG_GEN3_OK width=%u" % width)
        else:
            log("CONFIG_GE2_ONLY gpu_cap=%x root_cap=%x bar_lcap=%s gen3_capable=0; Stage A Gen2 only"
                % (g0["lnkcap"] & 0xF, p0["lnkcap"] & 0xF, bar_vals.get("LCAP")))

        g_orig = g0["lnkctl2"]
        p_orig = p0["lnkctl2"]
        log("ORIG_TLS gpu=%04x root=%04x" % (g_orig, p_orig))

        # Stage A: TLS=2 -> Gen2
        tls_written = True
        rg = set_tls(wh, GPU_BDF, gcap, 2, "GPU")
        rp = set_tls(wh, ROOT_BDF, pcap, 2, "ROOT")
        if rg is None or rp is None or (rg & 0xF) != 2 or (rp & 0xF) != 2:
            log("ABORT TLS=2 write failed")
            restore_tls(wh, "tls2_write_fail", g_orig, p_orig)
            return 5
        gen2_pass = False
        for i in range(3):
            tag = ["ROOT", "GPU", "ROOT"][i]
            bdf, cap = (ROOT_BDF, pcap) if tag == "ROOT" else (GPU_BDF, gcap)
            log("GEN2_ROUND %d end=%s" % (i, tag))
            if not retrain_pulse(wh, bdf, cap, "GEN2_%s" % tag):
                break
            saw, saw_speed, mg, mu = poll_link(wh, gcap, pcap, "GEN2_R%d_%s" % (i, tag), width, 2, 2.0)
            if saw:
                gen2_pass = True
                log("OS_GEN2_PASS round=%d max_gpu=%d max_up=%d" % (i, mg, mu))
                break
            if mg == 2 or mu == 2 or saw_speed:
                log("GEN2_PARTIAL round=%d max_gpu=%d max_up=%d saw_speed=%d" % (i, mg, mu, int(saw_speed)))
        if not gen2_pass:
            log("OS_GEN2_FAIL")
            restore_tls(wh, "gen2_fail", g_orig, p_orig)
            nvidia_smi("after_gen2_fail")
            return 6

        # Stage B: TLS=3 -> Gen3 (only if Gen3 capability is actually present)
        if not gen3_capable:
            log("GEN3_SKIPPED_NO_GEN3_CAP")
            log("RESULT OS_GEN2_PASS_GEN3_NOT_AVAILABLE")
            nvidia_smi("after_gen2_pass")
            gf = read_lnk(wh, GPU_BDF, gcap)
            pf = read_lnk(wh, ROOT_BDF, pcap)
            log("FINAL " + fmt_lnk("GPU", gf))
            log("FINAL " + fmt_lnk("ROOT", pf))
            return 0
        rg = set_tls(wh, GPU_BDF, gcap, 3, "GPU")
        rp = set_tls(wh, ROOT_BDF, pcap, 3, "ROOT")
        if rg is None or rp is None or (rg & 0xF) != 3 or (rp & 0xF) != 3:
            log("ABORT TLS=3 write failed")
            restore_tls(wh, "tls3_write_fail", g_orig, p_orig)
            return 5
        gen3_pass = False
        gen3_speed_only = False
        for i in range(6):
            tag = "ROOT" if (i % 2 == 0) else "GPU"
            bdf, cap = (ROOT_BDF, pcap) if tag == "ROOT" else (GPU_BDF, gcap)
            log("GEN3_ROUND %d end=%s" % (i, tag))
            if not retrain_pulse(wh, bdf, cap, "GEN3_%s" % tag):
                break
            saw, saw_speed, mg, mu = poll_link(wh, gcap, pcap, "GEN3_R%d_%s" % (i, tag), width, 3, 2.0)
            if saw:
                gen3_pass = True
                log("OS_GEN3_PASS round=%d max_gpu=%d max_up=%d" % (i, mg, mu))
                break
            if saw_speed:
                gen3_speed_only = True
                log("GEN3_PARTIAL_EQ round=%d max_gpu=%d max_up=%d saw_speed=1" % (i, mg, mu))
        if gen3_pass:
            log("RESULT OS_GEN2_PASS_OS_GEN3_PASS")
            ok = True
        elif gen3_speed_only:
            log("OS_GEN3_EQ_INCOMPLETE_RESULT OS_GEN2_PASS_OS_GEN3_EQ_INCOMPLETE")
            restore_tls(wh, "gen3_eq_incomplete", g_orig, p_orig)
        else:
            log("OS_GEN3_FAIL")
            log("RESULT OS_GEN2_PASS_OS_GEN3_FAIL")
            restore_tls(wh, "gen3_fail", g_orig, p_orig)
        nvidia_smi("after")
        gf = read_lnk(wh, GPU_BDF, gcap)
        pf = read_lnk(wh, ROOT_BDF, pcap)
        log("FINAL " + fmt_lnk("GPU", gf))
        log("FINAL " + fmt_lnk("ROOT", pf))
        return 0 if ok else 7
    except Exception as e:
        log("EXCEPTION %r" % (e,))
        if wh and g_orig is not None and p_orig is not None and tls_written:
            try:
                restore_tls(wh, "exception", g_orig, p_orig)
            except Exception as e2:
                log("RESTORE_EXCEPTION %r" % (e2,))
        return 9
    finally:
        for h in handles:
            close_handle(h)
        try:
            cleanup_drivers(created_svcs, copied_files)
        except Exception as e:
            log("CLEANUP_EXCEPTION %r" % (e,))
        log("=== WIN_RETRAIN end ===")
        if _logf:
            _logf.close()


if __name__ == "__main__":
    sys.exit(main())
