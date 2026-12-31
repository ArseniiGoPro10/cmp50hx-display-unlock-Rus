import sys, time, subprocess, ctypes, os
sys.path.insert(0, r"C:\TEST")
import nv_rm_gen3 as rm

LOG = r"C:\TEST\win_gen3_auto_log.txt"

def alog(msg):
    line = "[%s] %s" % (time.strftime("%Y-%m-%d %H:%M:%S"), msg)
    try:
        print(line)
    except Exception:
        pass
    try:
        with open(LOG, "a", encoding="utf-8", errors="replace") as f:
            f.write(line + "\n")
    except Exception:
        pass

rm.log = alog

user32 = ctypes.windll.user32
user32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
user32.PostMessageW.restype = ctypes.c_bool
user32.SendMessageTimeoutW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.POINTER(ctypes.c_size_t)]
user32.SendMessageTimeoutW.restype = ctypes.c_void_p
HWND_BROADCAST = 0xFFFF
WM_SYSCOMMAND = 0x0112
SC_MONITORPOWER = 0xF170

def monitor(state, timeout_ms=0):
    if timeout_ms:
        res = ctypes.c_size_t(0)
        user32.SendMessageTimeoutW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, state, 0x0002, timeout_ms, ctypes.byref(res))
    else:
        user32.PostMessageW(HWND_BROADCAST, WM_SYSCOMMAND, SC_MONITORPOWER, state)

def wake_mouse():
    try:
        user32.mouse_event(0x0001, 1, 0, 0, 0)
        user32.mouse_event(0x0001, -1, 0, 0, 0)
    except Exception:
        pass

def smi(query):
    try:
        r = subprocess.run([r"C:\Windows\System32\nvidia-smi.exe", "--query-gpu=" + query, "--format=csv,noheader"], capture_output=True, text=True, timeout=10)
        return (r.stdout or "").strip().replace("\r", "").replace("\n", "; ")
    except Exception as e:
        return "ERR:%r" % (e,)

def state_now():
    s = smi("pstate,display_active")
    parts = [x.strip() for x in s.split(",")]
    p = parts[0] if len(parts) > 0 else ""
    disp = parts[1] if len(parts) > 1 else ""
    return p, disp, s

def main():
    alog("=== win_gen3_auto start ===")
    try:
        h, ids = rm.open_nvadmin()
    except Exception as e:
        alog("open_nvadmin failed: %r" % (e,))
        return 1
    rc = 1
    try:
        for aid in ids:
            tr = rm.NvAdminTransport(h, aid)
            s = rm.open_session(tr)
            if not s:
                alog("adapter 0x%x: session open failed" % aid)
                continue
            try:
                gpus = rm.query_gpu(s)
                for (sess, hDev, hSub, gpuID, domain, bus, slot) in gpus:
                    screen_off = False
                    try:
                        info = rm.get_info_v2(sess, hSub)
                        alog("GPU %04x:%02x:%02x.0 before: cur=Gen%d x%d max=Gen%d x%d cap=Gen%d curGen=Gen%d gpuGen=Gen%d" % (
                            domain, bus, slot, info["CurSpeed"], info["CurWidth"], info["MaxSpeed"], info["MaxWidth"], info["CapGen"], info["CurrGen"], info["GpuGen"]))
                        if info["CurSpeed"] >= 3:
                            alog("already Gen3; no action")
                            rc = 0
                            return rc
                        if info["MaxSpeed"] < 3 and info["CapGen"] < 3:
                            alog("GPU does not advertise Gen3 (max=Gen%d cap=Gen%d); abort" % (info["MaxSpeed"], info["CapGen"]))
                            rc = 1
                            return rc
                        gen2_ready = (info["CurSpeed"] >= 2)
                        p, disp, smis = state_now()
                        alog("SMI before=[%s]" % smis)
                        st2 = 0 if gen2_ready else None
                        if gen2_ready:
                            alog("already Gen2 or higher; skipping SET_PCIE_SPEED(2)")
                        if not (p == "P8" and disp == "Disabled"):
                            screen_off = True
                            monitor(2, 0)
                            alog("monitor_off posted")
                            t0 = time.time()
                            last_blank = time.time()
                            fell_back = False
                            attempts = 0
                            last_state = ""
                            while time.time() - t0 < 35.0:
                                p, disp, smis = state_now()
                                if smis != last_state:
                                    alog("state [%s] t=%.1fs" % (smis, time.time() - t0))
                                    last_state = smis
                                if not fell_back and (time.time() - t0) >= 0.8:
                                    monitor(2, 80)
                                    fell_back = True
                                if disp != "Disabled":
                                    if time.time() - last_blank >= 1.0:
                                        monitor(2, 0)
                                        last_blank = time.time()
                                    time.sleep(0.15)
                                    continue
                                if gen2_ready:
                                    if p == "P8":
                                        break
                                else:
                                    can_try = (attempts < 3) and (attempts == 0 or p == "P8")
                                    if can_try:
                                        attempts += 1
                                        st2 = rm.set_speed(sess, hSub, 2)
                                        alog("SET_PCIE_SPEED(2) attempt %d -> status=0x%x (state=%s)" % (attempts, st2, smis))
                                        if st2 == 0:
                                            break
                                        if st2 not in rm.TRANSIENT:
                                            break
                                time.sleep(0.2)
                        else:
                            alog("already P8+display_disabled; no monitor-off needed")
                            time.sleep(0.2)
                            if not gen2_ready:
                                attempts = 1
                                st2 = rm.set_speed(sess, hSub, 2)
                                alog("SET_PCIE_SPEED(2) attempt 1 -> status=0x%x" % st2)
                        if st2 != 0:
                            alog("RESULT FAIL SET_PCIE_SPEED(2) not accepted (status=%s)" % ("0x%x" % st2 if st2 is not None else "none"))
                            rc = 1
                            continue
                        if not gen2_ready:
                            alog("waiting 6s after Gen2 request before SET_PCIE_SPEED(3)")
                            time.sleep(6.0)
                        else:
                            time.sleep(0.5)
                        alog("mid SMI=[%s]" % smi("pstate,display_active,pcie.link.gen.max,pcie.link.gen.current"))
                        st3 = None
                        for attempt in range(1, 13):
                            st3 = rm.set_speed(sess, hSub, 3)
                            alog("SET_PCIE_SPEED(3) attempt %d -> status=0x%x" % (attempt, st3))
                            if st3 == 0:
                                break
                            if st3 not in rm.TRANSIENT:
                                break
                            time.sleep(1.0)
                        time.sleep(0.5)
                        info2 = rm.get_info_v2(sess, hSub)
                        alog("after: cur=Gen%d x%d max=Gen%d x%d cap=Gen%d curGen=Gen%d gpuGen=Gen%d" % (
                            info2["CurSpeed"], info2["CurWidth"], info2["MaxSpeed"], info2["MaxWidth"], info2["CapGen"], info2["CurrGen"], info2["GpuGen"]))
                        if info2["CurSpeed"] >= 3:
                            alog("RESULT SUCCESS Gen3 x%d" % info2["CurWidth"])
                            rc = 0
                        else:
                            alog("RESULT FAIL link not Gen3 after SET(3) status=0x%x" % (st3 if st3 is not None else 0xFFFFFFFF))
                            rc = 1
                    finally:
                        if screen_off:
                            monitor(-1, 0)
                            wake_mouse()
                            time.sleep(0.12)
                            monitor(-1, 60)
                            alog("monitor_wake sent")
                        sess.free(hDev, hSub)
                        sess.free(sess.hClient, hDev)
                    if rc == 0:
                        return rc
            finally:
                s.free(s.hClient, s.hClient)
    finally:
        try:
            rm.kernel32.CloseHandle(h)
        except Exception:
            pass
    alog("=== win_gen3_auto done rc=%d ===" % rc)
    return rc

if __name__ == "__main__":
    try:
        sys.exit(main())
    except SystemExit:
        raise
    except Exception as e:
        alog("EXCEPTION %r" % (e,))
        sys.exit(1)
