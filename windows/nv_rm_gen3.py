#!/usr/bin/env python3
# Minimal Windows helper to query / set NVIDIA RM PCIe speed for CMP 50HX (10de:1e09)
# Ported from Cyridd/cmpunlocker windows/tools/40hxcore/rm_windows.go + rm_wire.go
import ctypes, sys, os, struct, time

LOG_PATH = r"C:\TEST\nv_rm_gen3_log.txt"
def log(msg):
    line = str(msg)
    print(line)
    try:
        with open(LOG_PATH, "a", encoding="utf-8", errors="replace") as f:
            f.write(line + "\n")
    except Exception:
        pass

try:
    if os.path.exists(LOG_PATH): os.remove(LOG_PATH)
except Exception:
    pass

# --- Win32 ---
GENERIC_READ = 0x80000000; GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 1; FILE_SHARE_WRITE = 2; OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateFileW.restype = ctypes.c_void_p
kernel32.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
kernel32.DeviceIoControl.restype = ctypes.c_int
kernel32.DeviceIoControl.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32), ctypes.c_void_p]
kernel32.CloseHandle.argtypes = [ctypes.c_void_p]

IOCTL_ENUM = 0x08DE0004
IOCTL_ESCAPE = 0x08DE0008
NVL_ESC_SIG = 0x4E564441; NVL_ESC_VER = 0x00010002; NVL_CLIENT_SIG = 0x4E562A2A
NVL_HEADER = 0x30; NVADMIN_HEADER = 0x0C
ESC_ALLOC_NVOS21 = 0x05000003
ESC_FREE = 0x0500000C
ESC_CONTROL = 0x05000024
ESC_ALLOC_INLINE = 0x0500002A
ESC_CONTROL_INLINE = 0x0500002B
NV01_ROOT_CLIENT = 0x41; NV01_DEVICE_0 = 0x80; NV20_SUBDEVICE_0 = 0x2080
CMP50_PCI_DEV_ID = 0x1E0910DE
RM_INVALID_GPU_ID = 0xFFFFFFFF; RM_ATTACH_ALL = 0xFFFF
CMD_GET_ATTACHED_IDS = 0x201; CMD_GET_ID_INFO = 0x202; CMD_ATTACH_IDS = 0x215; CMD_GET_PCI_INFO = 0x21B
CMD_BUS_GET_PCI_INFO = 0x20801801; CMD_BUS_SET_PCIE_SPEED = 0x20801805; CMD_BUS_GET_INFO_V2 = 0x20801823
BUS_IDX_LINKCAPS = 3; BUS_IDX_LINKSTATUS = 7; BUS_IDX_GENINFO = 0x2D
TRANSIENT = {0x56, 0x53, 0x0C, 0x5E}

def nvl_header(escape_id, total_len):
    b = bytearray(total_len)
    struct.pack_into("<IIIII", b, 0, NVL_ESC_SIG, NVL_ESC_VER, total_len, NVL_CLIENT_SIG, escape_id)
    return b

def wrap_nvadmin(adapter_id, esc):
    b = bytearray(NVADMIN_HEADER + len(esc))
    struct.pack_into("<III", b, 0, adapter_id, 0, len(esc))
    b[NVADMIN_HEADER:] = esc
    return b

class NvAdminTransport:
    def __init__(self, handle, adapter_id):
        self.handle = handle; self.adapter_id = adapter_id
    def escape(self, esc):
        buf = wrap_nvadmin(self.adapter_id, esc)
        inbuf = (ctypes.c_ubyte * len(buf)).from_buffer(buf)
        returned = ctypes.c_uint32(0)
        ok = kernel32.DeviceIoControl(self.handle, IOCTL_ESCAPE, inbuf, len(buf), inbuf, len(buf), ctypes.byref(returned), None)
        if not ok:
            err = ctypes.get_last_error()
            raise OSError("DeviceIoControl(NvAdminEscape) failed err=%d" % err)
        return bytes(buf[NVADMIN_HEADER:])

def open_nvadmin():
    h = kernel32.CreateFileW(r"\\.\NvAdminDevice", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, None, OPEN_EXISTING, 0, None)
    if h == INVALID_HANDLE_VALUE or not h:
        raise OSError("CreateFile NvAdminDevice failed err=%d" % ctypes.get_last_error())
    ids = []
    for mode in (1, 2):  # WDDM, TCC
        buf = bytearray(0x88)
        struct.pack_into("<I", buf, 0, mode)
        inbuf = (ctypes.c_ubyte * len(buf)).from_buffer(buf)
        returned = ctypes.c_uint32(0)
        ok = kernel32.DeviceIoControl(h, IOCTL_ENUM, inbuf, len(buf), inbuf, len(buf), ctypes.byref(returned), None)
        if not ok:
            continue
        count = struct.unpack_from("<I", buf, 4)[0]
        if count > 32: count = 32
        for i in range(count):
            aid = struct.unpack_from("<I", buf, 8 + i*4)[0]
            if aid and aid not in ids: ids.append(aid)
    return h, ids

class RmSession:
    def __init__(self, tr):
        self.tr = tr; self.use_ptr = False; self.hClient = 0
    def alloc(self, hRoot, hParent, hNew, cls, params):
        if not self.use_ptr:
            total = NVL_HEADER + 24 + len(params)
            b = nvl_header(ESC_ALLOC_INLINE, total)
            p = NVL_HEADER
            struct.pack_into("<IIIIII", b, p, hRoot, hParent, hNew, cls, len(params), 0)
            b[p+24:p+24+len(params)] = params
            rep = self.tr.escape(bytes(b))
            if len(rep) < total: raise RuntimeError("short alloc reply")
            esc_res = struct.unpack_from("<i", rep, 0x2C)[0]
            out_h = struct.unpack_from("<I", rep, p+8)[0]
            st = struct.unpack_from("<I", rep, p+0x14)[0]
            out_params = bytearray(rep[p+24:p+24+len(params)])
            if esc_res < 1: raise RuntimeError("RM_ALLOC_INLINE rejected esc=%d" % esc_res)
            if out_h == 0 and cls == NV01_ROOT_CLIENT and len(params) >= 4:
                out_h = struct.unpack_from("<I", out_params, 0)[0]
            return out_h, st, out_params
        # pointer fallback NVOS21
        pbuf = (ctypes.c_ubyte * max(1,len(params))).from_buffer_copy(bytes(params) if params else b"\x00")
        ptr = ctypes.addressof(pbuf) if params else 0
        total = NVL_HEADER + 32
        b = nvl_header(ESC_ALLOC_NVOS21, total)
        p = NVL_HEADER
        struct.pack_into("<IIIIQII", b, p, hRoot, hParent, hNew, cls, ptr, 0, 0)
        rep = self.tr.escape(bytes(b))
        if len(rep) < total: raise RuntimeError("short alloc21 reply")
        esc_res = struct.unpack_from("<i", rep, 0x2C)[0]
        out_h = struct.unpack_from("<I", rep, p+8)[0]
        st = struct.unpack_from("<I", rep, p+0x18)[0]
        if esc_res < 1: raise RuntimeError("RM_ALLOC_NVOS21 rejected esc=%d" % esc_res)
        return out_h, st, params
    def control(self, hObject, cmd, params):
        if not self.use_ptr:
            total = NVL_HEADER + 20 + len(params)
            b = nvl_header(ESC_CONTROL_INLINE, total)
            p = NVL_HEADER
            struct.pack_into("<IIIII", b, p, self.hClient, hObject, cmd, len(params), 0)
            b[p+20:p+20+len(params)] = params
            rep = self.tr.escape(bytes(b))
            if len(rep) < total: raise RuntimeError("short control reply")
            esc_res = struct.unpack_from("<i", rep, 0x2C)[0]
            st = struct.unpack_from("<I", rep, p+0x10)[0]
            out_params = bytearray(rep[p+20:p+20+len(params)])
            if esc_res < 1: raise RuntimeError("RM_CONTROL_INLINE(0x%x) rejected esc=%d" % (cmd, esc_res))
            return st, out_params
        pbuf = (ctypes.c_ubyte * max(1,len(params))).from_buffer_copy(bytes(params) if params else b"\x00")
        ptr = ctypes.addressof(pbuf) if params else 0
        total = NVL_HEADER + 32
        b = nvl_header(ESC_CONTROL, total)
        p = NVL_HEADER
        struct.pack_into("<IIIIQII", b, p, self.hClient, hObject, cmd, 0, ptr, len(params), 0)
        rep = self.tr.escape(bytes(b))
        if len(rep) < total: raise RuntimeError("short control54 reply")
        esc_res = struct.unpack_from("<i", rep, 0x2C)[0]
        st = struct.unpack_from("<I", rep, p+0x1C)[0]
        out_params = bytearray(bytes(pbuf)[:len(params)])
        if esc_res < 1: raise RuntimeError("RM_CONTROL(0x%x) rejected esc=%d" % (cmd, esc_res))
        return st, out_params
    def free(self, hParent, hObj):
        if not self.hClient or not hObj: return
        total = NVL_HEADER + 16
        b = nvl_header(ESC_FREE, total); p = NVL_HEADER
        struct.pack_into("<IIII", b, p, self.hClient, hParent, hObj, 0)
        try: self.tr.escape(bytes(b))
        except Exception: pass

def open_session(tr):
    s = RmSession(tr)
    params = bytes(4)
    try:
        h, st, out = s.alloc(0,0,0,NV01_ROOT_CLIENT, params)
    except Exception as e:
        log("inline alloc root failed (%s); trying pointer fallback" % e)
        s.use_ptr = True
        try:
            h, st, out = s.alloc(0,0,0,NV01_ROOT_CLIENT, params)
        except Exception as e2:
            log("pointer alloc root failed: %s" % e2); return None
    if st != 0 or h == 0:
        log("NV01_ROOT_CLIENT alloc failed st=0x%x h=0x%x use_ptr=%s" % (st,h,s.use_ptr)); return None
    s.hClient = h
    return s

def parse_attached(buf):
    ids=[]
    for i in range(32):
        if len(buf) < (i+1)*4: break
        v=struct.unpack_from("<I",buf,i*4)[0]
        if v in (RM_INVALID_GPU_ID,0): break
        ids.append(v)
    return ids

def query_gpu(s):
    hSub = 0; hDev = 0
    try:
        buf = bytearray(128)
        st, out = s.control(s.hClient, CMD_GET_ATTACHED_IDS, bytes(buf))
        ids = parse_attached(out)
        if st != 0 or not ids:
            attach = bytearray(132); struct.pack_into("<II", attach, 0, RM_ATTACH_ALL, RM_INVALID_GPU_ID)
            s.control(s.hClient, CMD_ATTACH_IDS, bytes(attach))
            buf = bytearray(128)
            st, out = s.control(s.hClient, CMD_GET_ATTACHED_IDS, bytes(buf))
            ids = parse_attached(out)
        log("attached gpu ids: %s (st=0x%x)" % (ids, st))
        res=[]
        for idx, gpuID in enumerate(ids):
            pci = bytearray(12); struct.pack_into("<I", pci, 0, gpuID)
            st_p, out_p = s.control(s.hClient, CMD_GET_PCI_INFO, bytes(pci))
            domain=0; bus=0; slot=0
            if st_p == 0 and len(out_p)>=12:
                domain = struct.unpack_from("<I", out_p, 4)[0]
                bus, slot = struct.unpack_from("<HH", out_p, 8)
            idb = bytearray(40); struct.pack_into("<I", idb, 0, gpuID)
            st_id, out_id = s.control(s.hClient, CMD_GET_ID_INFO, bytes(idb))
            if st_id != 0 or len(out_id)<16:
                log("gpu 0x%x GET_ID_INFO failed st=0x%x" % (gpuID, st_id)); continue
            devInst, subInst = struct.unpack_from("<II", out_id, 8)
            hDev = 0x10000001 + idx; hSub = 0x20000001 + idx
            devp = bytearray(56); struct.pack_into("<II", devp, 0, devInst, s.hClient)
            ah, ast, _ = s.alloc(s.hClient, s.hClient, hDev, NV01_DEVICE_0, bytes(devp))
            if ast != 0:
                log("gpu 0x%x NV01_DEVICE_0 alloc failed st=0x%x" % (gpuID, ast)); hDev=0; continue
            subp = bytearray(4); struct.pack_into("<I", subp, 0, subInst)
            ah2, ast2, _ = s.alloc(s.hClient, hDev, hSub, NV20_SUBDEVICE_0, bytes(subp))
            if ast2 != 0:
                log("gpu 0x%x NV20_SUBDEVICE_0 alloc failed st=0x%x" % (gpuID, ast2)); continue
            dpci = bytearray(16)
            st_d, out_d = s.control(hSub, CMD_BUS_GET_PCI_INFO, bytes(dpci))
            did = struct.unpack_from("<I", out_d, 0)[0] if len(out_d)>=4 else 0
            log("gpu 0x%x pci %04x:%02x:%02x.0 devid=0x%08x st=0x%x" % (gpuID, domain, bus, slot, did, st_d))
            if did == CMP50_PCI_DEV_ID:
                res.append((s, hDev, hSub, gpuID, domain, bus, slot))
            else:
                s.free(hDev, hSub); s.free(s.hClient, hDev)
        return res
    except Exception as e:
        log("query_gpu exception: %s" % e)
        if hDev and hSub:
            try: s.free(hDev, hSub); s.free(s.hClient, hDev)
            except Exception: pass
        return []

def get_info_v2(s, hSub):
    buf = bytearray(4 + 0x34*8)
    struct.pack_into("<I", buf, 0, 3)
    struct.pack_into("<I", buf, 4, BUS_IDX_LINKCAPS)
    struct.pack_into("<I", buf, 12, BUS_IDX_LINKSTATUS)
    struct.pack_into("<I", buf, 20, BUS_IDX_GENINFO)
    st, out = s.control(hSub, CMD_BUS_GET_INFO_V2, bytes(buf))
    if st != 0 or len(out) < 4+3*8:
        raise RuntimeError("BUS_GET_INFO_V2 failed st=0x%x len=%d" % (st, len(out)))
    caps = struct.unpack_from("<I", out, 8)[0]
    sta = struct.unpack_from("<I", out, 16)[0]
    gen = struct.unpack_from("<I", out, 24)[0]
    info = {
        "MaxSpeed": caps & 0xF, "MaxWidth": (caps>>4)&0x3F,
        "CurSpeed": (sta>>16)&0xF, "CurWidth": (sta>>20)&0x3F,
        "CapGen": ((gen>>12)&0xF)+1, "CurrGen": ((gen>>16)&0xF)+1, "GpuGen": ((gen>>20)&0xF)+1,
        "raw_caps": caps, "raw_sta": sta, "raw_gen": gen
    }
    return info

def set_speed(s, hSub, speed):
    params = struct.pack("<I", speed)
    st, out = s.control(hSub, CMD_BUS_SET_PCIE_SPEED, params)
    return st

def main():
    mode = sys.argv[1] if len(sys.argv) > 1 else "query"
    max_attempts = int(sys.argv[2]) if len(sys.argv) > 2 else 15
    log("=== nv_rm_gen3 mode=%s max_attempts=%d %s ===" % (mode, max_attempts, time.strftime("%Y-%m-%d %H:%M:%S")))
    try:
        h, ids = open_nvadmin()
    except Exception as e:
        log("open_nvadmin failed: %s" % e); return 1
    log("NvAdminDevice open; adapter ids: %s" % ["0x%x"%i for i in ids])
    try:
        for aid in ids:
            tr = NvAdminTransport(h, aid)
            s = open_session(tr)
            if not s:
                log("adapter 0x%x: session open failed" % aid); continue
            log("adapter 0x%x: session opened hClient=0x%x use_ptr=%s" % (aid, s.hClient, s.use_ptr))
            gpus = query_gpu(s)
            for (sess, hDev, hSub, gpuID, domain, bus, slot) in gpus:
                try:
                    info = get_info_v2(sess, hSub)
                    log("GPU %04x:%02x:%02x.0 GEN_INFO before: cur=Gen%d x%d max=Gen%d x%d cap=Gen%d cur=Gen%d gpu=Gen%d raw caps=%08x sta=%08x gen=%08x" % (
                        domain,bus,slot,info["CurSpeed"],info["CurWidth"],info["MaxSpeed"],info["MaxWidth"],info["CapGen"],info["CurrGen"],info["GpuGen"],info["raw_caps"],info["raw_sta"],info["raw_gen"]))
                    if mode == "set3":
                        st = set_speed(sess, hSub, 3)
                        log("SET_PCIE_SPEED(3) one-shot -> status=0x%x" % st)
                        info2 = get_info_v2(sess, hSub)
                        log("GPU %04x:%02x:%02x.0 GEN_INFO after3: cur=Gen%d x%d max=Gen%d x%d" % (domain,bus,slot,info2["CurSpeed"],info2["CurWidth"],info2["MaxSpeed"],info2["MaxWidth"]))
                    elif mode == "set":
                        if info["CurSpeed"] < 3:
                            for i, sp in enumerate((2,3)):
                                attempt = 0
                                while True:
                                    st = set_speed(sess, hSub, sp)
                                    log("SET_PCIE_SPEED(%d) -> status=0x%x" % (sp, st))
                                    if st == 0 or attempt >= (max_attempts - 1) or st not in TRANSIENT:
                                        break
                                    attempt += 1; time.sleep(1.0)
                                if st != 0:
                                    log("SET_PCIE_SPEED(%d) failed" % sp); break
                                if i == 0: time.sleep(0.2)
                        else:
                            log("already Gen3 or higher")
                        info2 = get_info_v2(sess, hSub)
                        log("GPU %04x:%02x:%02x.0 GEN_INFO after: cur=Gen%d x%d max=Gen%d x%d cap=Gen%d cur=Gen%d gpu=Gen%d" % (
                            domain,bus,slot,info2["CurSpeed"],info2["CurWidth"],info2["MaxSpeed"],info2["MaxWidth"],info2["CapGen"],info2["CurrGen"],info2["GpuGen"]))
                finally:
                    sess.free(hDev, hSub); sess.free(sess.hClient, hDev)
            s.free(s.hClient, s.hClient)
    finally:
        kernel32.CloseHandle(h)
    log("done")
    return 0

if __name__ == "__main__":
    sys.exit(main())
