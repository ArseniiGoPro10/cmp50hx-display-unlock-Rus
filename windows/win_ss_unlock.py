#!/usr/bin/env python3
"""Apply the volatile Turing FEAT SM-speed/Tensor override (SS0/SS1) via inpoutx64 BAR0 MMIO.

Keeps PLM=0xFFFFFFFF, writes SS0=0x88888888, SS1=0x00000008, and verifies
READOUT1==0 (same registers win_gen2_kick.py writes via ThrottleStop).
"""
import ctypes
import sys
import time

BAR0 = 0xF3000000
OFF = 0x409000
SIZE = 0x1000
LOG = r"C:\TEST\win_ss_unlock_log.txt"


def log(msg):
    line = time.strftime("%Y-%m-%d %H:%M:%S") + " " + msg
    print(line, flush=True)
    try:
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(line + "\n")
    except Exception:
        pass


def main():
    try:
        dll = ctypes.WinDLL(r"C:\TEST\inpoutx64.dll")
        dll.IsInpOutDriverOpen.restype = ctypes.c_int
        dll.MapPhysToLin.argtypes = [ctypes.c_void_p, ctypes.c_uint32, ctypes.POINTER(ctypes.c_void_p)]
        dll.MapPhysToLin.restype = ctypes.c_void_p
        dll.UnmapPhysicalMemory.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
        dll.UnmapPhysicalMemory.restype = ctypes.c_int
        if not dll.IsInpOutDriverOpen():
            log("SS_UNLOCK_FAIL inpoutx64 driver not open")
            return 2
        h = ctypes.c_void_p()
        p = dll.MapPhysToLin(ctypes.c_void_p(BAR0 + OFF), SIZE, ctypes.byref(h))
        if not p:
            log("SS_UNLOCK_FAIL MapPhysToLin failed")
            return 2
        try:
            def rd(a):
                return ctypes.c_uint32.from_address(p + (a - OFF)).value
            def wr(a, v):
                ctypes.c_uint32.from_address(p + (a - OFF)).value = v & 0xFFFFFFFF
            pre = (rd(0x409650), rd(0x409664), rd(0x40966C), rd(0x409668))
            log("SS_PRE PLM=%08x SS0=%08x SS1=%08x READOUT1=%08x" % pre)
            wr(0x409650, 0xFFFFFFFF)
            time.sleep(0.02)
            wr(0x409664, 0x88888888)
            time.sleep(0.02)
            wr(0x40966C, 0x00000008)
            time.sleep(0.02)
            post = (rd(0x409650), rd(0x409664), rd(0x40966C), rd(0x409668))
            log("SS_POST PLM=%08x SS0=%08x SS1=%08x READOUT1=%08x" % post)
            if post[1] == 0x88888888 and post[2] == 0x00000008 and post[3] == 0:
                log("SS_UNLOCK_PASS")
                return 0
            log("SS_UNLOCK_FAIL")
            return 1
        finally:
            dll.UnmapPhysicalMemory(h, ctypes.c_void_p(p))
    except Exception as e:
        log("SS_UNLOCK_EXCEPTION %r" % (e,))
        return 1


if __name__ == "__main__":
    sys.exit(main())
