/*
 * unlock50x_v1.c вЂ” NVIDIA CMP 50HX (TU102) compute unlock вЂ” UEFI application
 *
 * Ported from unlock40x_v70.c of the CMP40HX-Unlock project
 * (https://github.com/PZH1gdmu/CMP40HX-Unlock, MIT License, Copyright (c) 2026),
 * which itself descends from the CMP 90HX (GA102) unlock work and the V67
 * canary exploit published by Jon Pry, "A Canary in the Crypto Mine",
 * DOI 10.5281/zenodo.20916112. Their MIT license and this notice carry over.
 *
 * What this build changes relative to the 40HX v70 baseline:
 *   - target device 10de:1e09 only (CMP 50HX, TU102 = NV162);
 *   - chipId0 (FALCON_RM) 0x166000A1 -> 0x162000A1 (BOOT_0 of TU102);
 *   - fbSize in the fake WPR meta 8 GB -> 10 GB (0x280000000);
 *   - FWSEC blob: native TU102 FWSEC extracted from the board PROM dump
 *     CMP50HX.90.02.60.00.1A (see extract_fwsec.py; V2 desc geometry is
 *     identical to the 40HX blob, only FRTS/WPR2 use 10 GB values);
 *   - step [8b] runs the manual FWSEC boot only when WPR2 is down after
 *     the GFW kill: on CMP 50HX the VBIOS POST already latched WPR2
 *     (live dmesg FWSEC_COMPLETE_GSP_UNTOUCHED / WPR=027fee00:027fe000);
 *   - chainload ladder targets Linux (Debian/Ubuntu shim/grub,
 *     systemd-boot, generic \EFI\BOOT) and Windows bootmgfw.efi, never
 *     chainloads itself, and falls back to returning to firmware
 *     (BDS continues BootOrder). No SimpleFileSystem anywhere: OpenVolume
 *     from a loaded app hard-hangs whole firmware families.
 *   - optional --return-to-grub load option skips that ladder and returns
 *     EFI_SUCCESS to the caller, allowing GRUB to chainload the OS next.
 *
 * Unlock protocol is unchanged (ported from open-gpu-kernel-modules
 * 610.43.03 init flow, proved on hardware by the 40HX project):
 *   find card -> BAR0 -> GFW wait + PTIMER seed -> alloc >4GB
 *   -> fake GSP fw image + radix3 + WPR meta (V67 payload as signature)
 *   -> kill GFW -> [FWSEC fallback] -> SEC2 Booter load (TU102 image,
 *   SIG_PROD patched at 0x8700) -> canary ROP opens FECS PLM
 *   -> SS0=0x88888888 / SS1=0x8 -> SEC2 sanitize -> chainload OS
 *   with no POST in between.
 *
 * Build flags: DIRECT_SEC2 RELEASE_BUILD VBIOS_DUMP (see build.sh).
 * Runtime messages are English-only: the UEFI console has no Cyrillic
 * font, and Russian strings rendered as boxes in user logs.
 */

#include <efi.h>
#include <efilib.h>
#include <efipciio.h>
#include <efiprot.h>
#include <efifs.h>
#include <efidevp.h>

/* ---- v1.50 (Linux build): gnu-efi's real uefi_call_wrapper is RESTORED. ----
 * The 40HX project overrode uefi_call_wrapper with a direct call because
 * their MSYS2/mingw toolchain builds everything ms_abi natively. On a Linux
 * ELF build that override breaks the SysV->MS-ABI switch and crashes at the
 * first protocol call (proved in QEMU/OVMF: #GP at efi_main start). The
 * stock wrapper is correct here, so the override is gone. */

/* ---- v34: log-to-file (40HX port) ---- */
#define FORCE_LOG 1
#if FORCE_LOG
#include <stdarg.h>
static EFI_FILE_PROTOCOL *u40x_log;
static EFI_GUID u40x_fs_guid = {0x0964E5B22,0x6459,0x11D2,{0x8E,0x39,0x00,0xA0,0xC9,0x69,0x72,0x3B}};
static CHAR16 u40x_wide[512];
static UINTN u40x_w2c(CHAR16 *src, char *dst, UINTN cap) {
    UINTN i = 0;
    while (src[i] && i + 1 < cap) { dst[i] = (char)src[i]; i++; }
    dst[i] = 0;
    return i;
}
/* v1.50 (Linux build): the upstream persistent-handle write produced a
 * 0-byte log on the real AMI 2.3.1 firmware while the same-boot VBIOS dump
 * (open->write->flush->close) worked. Write each line with that proven
 * pattern: open, seek to end, write, flush, close. Slower, but reliable. */
extern EFI_GUID u40x_li_guid;
static EFI_HANDLE g_IH;            /* defined with the other globals below */
static char u40x_logbuf[65536];
static UINTN u40x_loglen;
static void u40x_log_dump(void) {
    EFI_FILE_PROTOCOL *root = NULL, *f = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    EFI_STATUS st;
    UINTN wl;
    if (!u40x_loglen || !BS || !g_IH) return;
    if (uefi_call_wrapper(BS->HandleProtocol, 3, g_IH, &u40x_li_guid, (void**)&li)) return;
    if (!li || !li->DeviceHandle) return;
    if (uefi_call_wrapper(BS->HandleProtocol, 3, li->DeviceHandle, &u40x_fs_guid, (void**)&fs) || !fs) return;
    if (uefi_call_wrapper(fs->OpenVolume, 2, fs, &root) || !root) return;
    st = uefi_call_wrapper(root->Open, 5, root, &f, L"\\hs58_log.txt",
                           EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (EFI_ERROR(st) || !f) { uefi_call_wrapper(root->Close, 1, root); return; }
    uefi_call_wrapper(f->SetPosition, 2, f, 0);
    wl = u40x_loglen;
    uefi_call_wrapper(f->Write, 3, f, &wl, u40x_logbuf);
    uefi_call_wrapper(f->Flush, 1, f);
    uefi_call_wrapper(f->Close, 1, f);
    uefi_call_wrapper(root->Close, 1, root);
}
static void u40x_flush(void) {
    UINTN l = 0, cl;
    char tmp[512];
    static CHAR16 last[512];
    static BOOLEAN first = TRUE;
    while (u40x_wide[l]) l++;
    if (!l) return;
    if (!first && CompareMem(last, u40x_wide, (l + 1) * sizeof(CHAR16)) == 0) return;
    CopyMem(last, u40x_wide, (l + 1) * sizeof(CHAR16));
    first = FALSE;
    cl = u40x_w2c(u40x_wide, tmp, sizeof(tmp));
    if (!cl) return;
    if (u40x_loglen + cl + 2 >= sizeof(u40x_logbuf)) return;
    CopyMem(u40x_logbuf + u40x_loglen, tmp, cl);
    u40x_loglen += cl;
    u40x_logbuf[u40x_loglen++] = '\r';
    u40x_logbuf[u40x_loglen++] = '\n';
}
extern EFI_HANDLE ImageHandle;
EFI_GUID u40x_li_guid = {0x5B1B31A1,0x9562,0x11D2,{0x8E,0x3F,0x00,0xA0,0xC9,0x69,0x72,0x3B}};
static void u40x_open_log(EFI_HANDLE IH) {
    /* black-box proven method: LoadedImage -> DeviceHandle -> FS (direct
     * calls, no uefi_call_wrapper - LocateHandleBuffer hung on this board) */
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    EFI_FILE_PROTOCOL *root = NULL, *f = NULL;
    EFI_STATUS st;
    if (!BS || !IH) return;
    st = uefi_call_wrapper(BS->HandleProtocol, 3, IH, &u40x_li_guid, (void**)&li);
    if (EFI_ERROR(st) || !li || !li->DeviceHandle) return;
    st = uefi_call_wrapper(BS->HandleProtocol, 3, li->DeviceHandle, &u40x_fs_guid, (void**)&fs);
    if (EFI_ERROR(st) || !fs) return;
    st = uefi_call_wrapper(fs->OpenVolume, 2, fs, &root);
    if (EFI_ERROR(st) || !root) return;
    uefi_call_wrapper(root->Open, 5, root, &f, L"\\hs58_log.txt",
               EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (f) { uefi_call_wrapper(f->Delete, 1, f); f = NULL; }
    st = uefi_call_wrapper(root->Open, 5, root, &u40x_log, L"\\hs58_log.txt",
                    EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ |
                    EFI_FILE_MODE_WRITE, 0);
    if (EFI_ERROR(st)) u40x_log = NULL;
    u40x_loglen = 0;
    uefi_call_wrapper(root->Close, 1, root);
}

/* GRUB's EFI chainloader passes arguments as the loaded image's UTF-16
 * LoadOptions. Match a complete whitespace-delimited token without assuming
 * the firmware supplied a trailing NUL (LoadOptionsSize is authoritative).
 *
 * All options are deliberately opt-in: a BootNext/BootOrder launch with no
 * optional data keeps the historical unlock, Gen2, and chainload behavior. */
static BOOLEAN u40x_has_load_option(EFI_HANDLE IH, const CHAR16 *Option) {
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    const CHAR16 *opts;
    UINTN chars, optionLen = 0, i = 0;

    if (!BS || !IH || !Option)
        return FALSE;
    if (uefi_call_wrapper(BS->HandleProtocol, 3, IH, &u40x_li_guid,
                          (void **)&li) ||
        !li || !li->LoadOptions || li->LoadOptionsSize < sizeof(CHAR16))
        return FALSE;

    while (Option[optionLen])
        optionLen++;
    if (!optionLen)
        return FALSE;

    opts = (const CHAR16 *)li->LoadOptions;
    chars = li->LoadOptionsSize / sizeof(CHAR16);
    while (i < chars && opts[i]) {
        UINTN start;
        while (i < chars && opts[i] &&
               (opts[i] == L' ' || opts[i] == L'\t' ||
                opts[i] == L'\r' || opts[i] == L'\n'))
            i++;
        start = i;
        while (i < chars && opts[i] &&
               opts[i] != L' ' && opts[i] != L'\t' &&
               opts[i] != L'\r' && opts[i] != L'\n')
            i++;
        if (i - start == optionLen &&
            CompareMem(opts + start, Option,
                       optionLen * sizeof(CHAR16)) == 0)
            return TRUE;
    }
    return FALSE;
}
/* v1.50 (Linux build): NO EFIAPI here. This is called as a plain C function
 * through the Print macro (SysV ABI on Linux ELF builds); the upstream
 * EFIAPI/ms_abi attribute comes from the MSYS2/mingw world where every
 * function is ms_abi and the attribute is a no-op. With it, the first
 * Print call reads its arguments from the wrong registers and faults. */
static void u40x_print(const CHAR16 *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    {
        UINTN w = 0;
        const CHAR16 *fptr = fmt;
        while (*fptr && w < 480) {
            if (*fptr == L'\n') {   /* EFI ConOut needs \r\n */
                u40x_wide[w++] = L'\r';
                if (w < 480) u40x_wide[w++] = L'\n';
                fptr++;
                continue;
            }
            if (*fptr != L'%') { u40x_wide[w++] = *fptr++; continue; }
            fptr++;
            if (*fptr == L'%') { u40x_wide[w++] = L'%'; fptr++; continue; }
            int zero = 0, width = 0;
            while (*fptr == L'0' || (*fptr >= L'1' && *fptr <= L'9')) {
                if (*fptr == L'0') zero = 1; else width = width * 10 + (*fptr - L'0');
                fptr++;
            }
            int is64 = 0;
            while (*fptr == L'l') { is64 = 1; fptr++; }
            if (*fptr == L'x' || *fptr == L'X') {
                unsigned long long v = is64 ? va_arg(ap, unsigned long long)
                                            : (unsigned)va_arg(ap, unsigned int);
                CHAR16 tmp[24]; int i = 0;
                do { int d = (int)(v & 0xF); tmp[i++] = d < 10 ? L'0'+d : L'a'+d-10; v >>= 4; } while (v);
                while (i < (zero ? width : 0)) tmp[i++] = L'0';
                while (i > 0 && w < 480) u40x_wide[w++] = tmp[--i];
                fptr++;
            } else if (*fptr == L'u' || *fptr == L'd') {
                unsigned long long v = is64 ? va_arg(ap, unsigned long long)
                                            : (unsigned)va_arg(ap, unsigned int);
                CHAR16 tmp[24]; int i = 0;
                do { tmp[i++] = L'0' + (v % 10); v /= 10; } while (v);
                while (i > 0 && w < 480) u40x_wide[w++] = tmp[--i];
                fptr++;
            } else if (*fptr == L's') {
                const CHAR16 *s = va_arg(ap, const CHAR16 *);
                if (!s) s = L"(null)";
                while (*s && w < 480) u40x_wide[w++] = *s++;
                fptr++;
            } else if (*fptr == L'r') {
                unsigned long long v = va_arg(ap, unsigned long long);
                CHAR16 tmp[24]; int i = 0;
                do { int d = (int)(v & 0xF); tmp[i++] = d < 10 ? L'0'+d : L'a'+d-10; v >>= 4; } while (v);
                while (i > 0 && w < 480) u40x_wide[w++] = tmp[--i];
                fptr++;
            } else {
                u40x_wide[w++] = *fptr ? *fptr : L'?';
                if (*fptr) fptr++;
            }
        }
        u40x_wide[w] = 0;
    }
    va_end(ap);
    /* ConOut disabled for boot speed; log is buffered and dumped to file */
    u40x_flush();
}
#define Print u40x_print
#endif


/* ---- v36: crt0 replacement ----
 * gnu-efi normally has crt0-efi-x86_64.o set ST/BS/ImageHandle globals +
 * call efi_main. Our mingw chain has no crt0 -> globals were NULL ->
 * Print crashed immediately (flash-and-exit). Provide them + entry. */
extern EFI_SYSTEM_TABLE *ST;
extern EFI_BOOT_SERVICES *BS;
EFI_HANDLE ImageHandle = NULL; /* crt0 global - provided by ourselves */

EFI_STATUS efi_main(EFI_HANDLE, EFI_SYSTEM_TABLE *);

/* ============================================================================
 * HS49: display Step 5B (DispPLL + SW_SYS_CAP mirrors + 66-step UPHY calib)
 * TU102 values taken from 2080 Ti FE/EVGA VBIOS DEVINIT display subroutines
 * (BIT I, cond 0x4f). MUST run before E0_CLOSE because 0x211A4 needs the open
 * gate state; HS48 skipped this entirely. No writes to 0xE1B8/0xE288/0x132A00/
 * 0x610800. All values logged to hs56_log.txt.
 * ========================================================================== */
static UINT32 mmio_read32(UINTN offset);
static void mmio_write32(UINTN offset, UINT32 value);

static void hs49_rmw(UINTN off, UINT32 andmask, UINT32 ordata)
{
    UINT32 v = mmio_read32(off);
    mmio_write32(off, (v & andmask) | ordata);
}

static void hs49_step5b(void)
{
    static const UINT32 uphy_seq[66] = {
        0x80030000u, 0x80040000u, 0x8005100cu, 0x8006000au, 0x8007000fu, 0x80080030u,
        0x80092001u, 0x800a182bu, 0x800b1829u, 0x800d6454u, 0x800e6454u, 0x80240710u,
        0x80250710u, 0x80260710u, 0x8101000fu, 0x81060301u, 0x81070101u, 0x81080112u,
        0x810a2215u, 0x810b2215u, 0x810c2222u, 0x810d2222u, 0x81208000u, 0x81370022u,
        0x81380022u, 0x814a2001u, 0x814b3001u, 0x81670633u, 0x816800b7u, 0x81e40120u,
        0x81e50120u, 0x81e80002u, 0x81e90002u, 0x82030000u, 0x82040000u, 0x82051014u,
        0x82061014u, 0x82071014u, 0x82080031u, 0x820920c1u, 0x820a1841u, 0x820b182bu,
        0x820d6454u, 0x820e6454u, 0x82240620u, 0x82250620u, 0x82260620u, 0x8301000fu,
        0x83060133u, 0x83070130u, 0x830a2207u, 0x830b2214u, 0x830c2221u, 0x830d2232u,
        0x830e2400u, 0x83208000u, 0x83370022u, 0x83380022u, 0x834a2001u, 0x834b2001u,
        0x83670633u, 0x836800b7u, 0x83e40120u, 0x83e50120u, 0x83e80002u, 0x83e90002u
    };
    UINT32 v, i, e8d0 = 0, fuse_pre, fuse_post;

    Print(L"[HS49] STEP5B enter E8C0=%08x E8D0=%08x 137270=%08x E808=%08x 211A4=%08x\n",
          mmio_read32(0x0000E8C0u), mmio_read32(0x0000E8D0u),
          mmio_read32(0x00137270u), mmio_read32(0x0000E808u),
          mmio_read32(0x000211A4u));

    /* HS50: TU102 FE/EVGA PMGR safe regs skipped by the CMP mining DEVINIT.
     * FE/EVGA scripts write E5C8=1, E2E0=E2E4=0xFFFF0000, 118FB8=118FBC=0;
     * the stock CMP ROM has E5C8=0 and 118FBC=0x10000 (display-clock gutted). */
    mmio_write32(0x0000E5C8u, 0x00000001u);
    mmio_write32(0x0000E2E0u, 0xFFFF0000u);
    mmio_write32(0x0000E2E4u, 0xFFFF0000u);
    mmio_write32(0x00118FB8u, 0x00000000u);
    mmio_write32(0x00118FBCu, 0x00000000u);
    uefi_call_wrapper(BS->Stall, 1, 500);
    Print(L"[HS49] PMGR E5C8=%08x E2E0=%08x E2E4=%08x 118FB8=%08x 118FBC=%08x\n",
          mmio_read32(0x0000E5C8u), mmio_read32(0x0000E2E0u),
          mmio_read32(0x0000E2E4u), mmio_read32(0x00118FB8u),
          mmio_read32(0x00118FBCu));
    Print(L"[HS51] GATES_OPEN E0=%08x FS=%08x XVE=%08x XP3G=%08x E5C4=%08x E2B0=%08x E2B4=%08x\n",
          mmio_read32(0x000210E0u), mmio_read32(0x000210DCu),
          mmio_read32(0x00088AB4u), mmio_read32(0x0008E1B0u),
          mmio_read32(0x0000E5C4u), mmio_read32(0x0000E2B0u),
          mmio_read32(0x0000E2B4u));

    /* HS50: explicit PDISP pulse 0->1 (CMP40HX 7-gate Step 5 order: 1 ms low, 2 ms high). */
    v = mmio_read32(0x00000200u);
    if (v != 0xFFFFFFFFu && (v & 0xFFFF0000u) != 0xBADF0000u && (v & 0xFFFF0000u) != 0xBAD00000u) {
        mmio_write32(0x00000200u, v & ~0x40000000u);
        uefi_call_wrapper(BS->Stall, 1, 1000);
        mmio_write32(0x00000200u, v | 0x40000000u);
        uefi_call_wrapper(BS->Stall, 1, 2000);
        Print(L"[HS49] PMC_PULSE pre=%08x post=%08x\n",
              v, mmio_read32(0x00000200u));
    }

    /* --- DispPLL / display clock tree: TU102 FE==EVGA DEVINIT values --- */
    mmio_write32(0x00137270u, 0x8710000Eu);
    hs49_rmw(0x00137180u, 0xdffffefcu, 0x20000003u);
    for (i = 0; i < 4u; i++) {
        mmio_write32(0x0000E9C0u + i * 4u, 0x87100000u);
        mmio_write32(0x0000E900u + i * 4u, 0x20000000u);
    }
    mmio_write32(0x0000EBC4u, 0x87100000u);
    for (i = 0; i < 4u; i++)
        mmio_write32(0x0000E940u + i * 4u, 0x20000000u);
    mmio_write32(0x0000E9A0u, 0x20000000u);
    mmio_write32(0x0000EAC4u, 0x87100001u);
    mmio_write32(0x0000EAC0u, 0x20000000u);
    hs49_rmw(0x0000EB80u, 0xffffffFCu, 0x00000000u);
    uefi_call_wrapper(BS->Stall, 1, 5);
    mmio_write32(0x0000EB90u, 0xF0000000u);
    hs49_rmw(0x0000EB8Cu, 0xFFFFF4FFu, 0x00000900u);
    mmio_write32(0x0000EB84u, 0x00012801u);
    mmio_write32(0x0000EB98u, 0x00000608u);
    hs49_rmw(0x0000EB80u, 0xFFFFFFEEu, 0x00000011u);
    uefi_call_wrapper(BS->Stall, 1, 64);
    hs49_rmw(0x0000EB80u, 0xFFFFFFF7u, 0x00000000u);
    hs49_rmw(0x0000E8C0u, 0xFFFFFFEFu, 0x00000010u);

    for (i = 0; i < 500u; i++) {
        e8d0 = mmio_read32(0x0000E8D0u);
        if ((e8d0 & 0x10u) == 0x10u) break;
        uefi_call_wrapper(BS->Stall, 1, 100);
    }
    Print(L"[HS49] DISPLL first E8C0=%08x E8D0=%08x lock=%u iter=%u\n",
          mmio_read32(0x0000E8C0u), e8d0, (e8d0 & 0x10u) ? 1u : 0u, i);

    /* Fallback if FE/EVGA TU102 values did not lock: CMP 50HX stock VBIOS values. */
    if ((e8d0 & 0x10u) == 0u) {
        Print(L"[HS49] DISPLL retry with CMP50HX VBIOS values\n");
        mmio_write32(0x00137270u, 0x86100004u);
        for (i = 0; i < 4u; i++)
            mmio_write32(0x0000E9C0u + i * 4u, 0x86100000u);
        mmio_write32(0x0000EBC4u, 0x86100000u);
        mmio_write32(0x0000E9A0u, 0x00000000u);
        mmio_write32(0x0000EAC4u, 0x86100101u);
        mmio_write32(0x0000EB98u, 0x00000000u);
        hs49_rmw(0x0000E8C0u, 0xFFFFFFEFu, 0x00000010u);
        for (i = 0; i < 500u; i++) {
            e8d0 = mmio_read32(0x0000E8D0u);
            if ((e8d0 & 0x10u) == 0x10u) break;
            uefi_call_wrapper(BS->Stall, 1, 100);
        }
        Print(L"[HS49] DISPLL retry E8C0=%08x E8D0=%08x lock=%u iter=%u\n",
              mmio_read32(0x0000E8C0u), e8d0, (e8d0 & 0x10u) ? 1u : 0u, i);
    }

    /* --- SW_SYS_CAP / SOR / HEAD / WIN capability mirrors + VGA claim --- */
    for (i = 0; i < 4u; i++) {
        v = mmio_read32(0x00610060u + i * 4u);
        if (v != 0xFFFFFFFFu)
            mmio_write32(0x00640000u + i * 4u, v);
    }
    for (i = 0; i < 4u; i++) {
        v = mmio_read32(0x0061C000u + i * 0x800u);
        if (v != 0xFFFFFFFFu)
            mmio_write32(0x00640144u + i * 8u, v);
        v = mmio_read32(0x00616140u + i * 0x800u);
        if (v != 0xFFFFFFFFu)
            mmio_write32(0x00640680u + i * 0x20u, v);
        v = mmio_read32(0x0061614Cu + i * 0x800u);
        if (v != 0xFFFFFFFFu)
            mmio_write32(0x0064068Cu + i * 0x20u, v);
    }
    for (i = 0; i < 8u; i++) {
        v = mmio_read32(0x00630104u + i * 0x800u);
        if (v != 0xFFFFFFFFu)
            mmio_write32(0x00640784u + i * 0x20u, v);
    }
    v = mmio_read32(0x006254E8u);
    if (v != 0xFFFFFFFFu && (v & 1u) != 0u) {
        mmio_write32(0x006254E8u, v & ~1u);
        for (i = 0; i < 500u; i++) {
            if ((mmio_read32(0x006254E8u) & 2u) == 0u) break;
            uefi_call_wrapper(BS->Stall, 1, 10);
        }
    }

    /* --- 66-step UPHY calibration (temporarily clear 0x211A4) --- */
    fuse_pre = mmio_read32(0x000211A4u);
    if (fuse_pre != 0u && fuse_pre != 0xFFFFFFFFu &&
        (fuse_pre & 0xFFFF0000u) != 0xBADF0000u && (fuse_pre & 0xFFFF0000u) != 0xBAD00000u) {
        mmio_write32(0x000211A4u, 0u);
        uefi_call_wrapper(BS->Stall, 1, 100);
    }
    fuse_post = mmio_read32(0x000211A4u);
    Print(L"[HS49] UPHY fuse_pre=%08x post_clear=%08x\n", fuse_pre, fuse_post);

    hs49_rmw(0x0061171Cu, 0xFFFFFF80u, 0x0000007Fu);
    mmio_write32(0x0061C080u, 0u);
    mmio_write32(0x0061C084u, 0u);
    mmio_write32(0x0061C880u, 0u);
    mmio_write32(0x0061C884u, 0u);
    hs49_rmw(0x00611750u, 0x1FFFFFFFu, 0x20000000u);
    for (i = 0; i < 66u; i++)
        mmio_write32(0x00611750u, uphy_seq[i]);
    hs49_rmw(0x00611750u, 0x1FFFFFFFu, 0x40000000u);
    uefi_call_wrapper(BS->Stall, 1, 100);
    Print(L"[HS49] UPHY CTL=%08x PLM=%08x PARAM=%08x DATA=%08x CFGCTL=%08x STATUS=%08x\n",
          mmio_read32(0x0061171Cu), mmio_read32(0x00611744u),
          mmio_read32(0x00611748u), mmio_read32(0x00611750u),
          mmio_read32(0x00611754u), mmio_read32(0x00611758u));

    if (fuse_pre != 0u && fuse_pre != 0xFFFFFFFFu &&
        (fuse_pre & 0xFFFF0000u) != 0xBADF0000u && (fuse_pre & 0xFFFF0000u) != 0xBAD00000u) {
        mmio_write32(0x000211A4u, fuse_pre);
        uefi_call_wrapper(BS->Stall, 1, 100);
    }
    Print(L"[HS49] STEP5B done 211A4=%08x E8D0=%08x 6254E8=%08x\n",
          mmio_read32(0x000211A4u), mmio_read32(0x0000E8D0u),
          mmio_read32(0x006254E8u));

    /* HS51: close all 7 PLM gates with canonical closed values (like CMP40HX/Cyridd restore_gates). */
    mmio_write32(0x000210E0u, 0xFFFFFF8Fu);
    mmio_write32(0x000210DCu, 0xFFFFFF8Fu);
    mmio_write32(0x00088AB4u, 0xFFFFFF8Fu);
    mmio_write32(0x0008E1B0u, 0xFFFFFF8Fu);
    mmio_write32(0x0000E5C4u, 0xFFFFFFCFu);
    mmio_write32(0x0000E2B0u, 0xFFFFFFCCu);
    mmio_write32(0x0000E2B4u, 0xFFFFFFCFu);
    uefi_call_wrapper(BS->Stall, 1, 200);
    Print(L"[HS51] GATES_CLOSED E0=%08x FS=%08x XVE=%08x XP3G=%08x E5C4=%08x E2B0=%08x E2B4=%08x\n",
          mmio_read32(0x000210E0u), mmio_read32(0x000210DCu),
          mmio_read32(0x00088AB4u), mmio_read32(0x0008E1B0u),
          mmio_read32(0x0000E5C4u), mmio_read32(0x0000E2B0u),
          mmio_read32(0x0000E2B4u));
}

EFI_STATUS EFIAPI
u40x_entry(EFI_HANDLE ImageHandle_, EFI_SYSTEM_TABLE *SystemTable_)
{
    static const CHAR16 ok1[] = L"\r\n[v37] entry OK, setting globals...\r\n";
    if (SystemTable_ && SystemTable_->ConOut)
        uefi_call_wrapper(SystemTable_->ConOut->OutputString, 2, SystemTable_->ConOut, (CHAR16*)ok1);
    ImageHandle = ImageHandle_;
    ST = SystemTable_;
    BS = SystemTable_ ? SystemTable_->BootServices : NULL;
    {
        static const CHAR16 ok2[] = L"[v37] globals set, opening log...\r\n";
        if (ST && ST->ConOut)
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, (CHAR16*)ok2);
    }
#if FORCE_LOG
    u40x_open_log(ImageHandle_);
#endif
    {
        static const CHAR16 ok3[] = L"[v41] log open done, calling efi_main...\r\n";
        if (ST && ST->ConOut)
            uefi_call_wrapper(ST->ConOut->OutputString, 2, ST->ConOut, (CHAR16*)ok3);
    }
    return efi_main(ImageHandle_, SystemTable_);
}

/* ==== CMP 50HX (TU102/TU10x) registers (BAR0 MMIO) ====
 * PLM/SS0/SS1 are the actual lock bits; the rest is referenced by the
 * unlock flow or diagnostics. Values verified against open-gpu-kernel-
 * modules GA102 regmaps. */
#define REG_FEAT_OVR_PLM       0x00409650UL   /* PLM (TU10x): 0xffffffff = open */
#define REG_FEAT_OVR_SM_SPD    0x00409664UL   /* SS0 (TU10x): 0x88888888 = full */
#define REG_FEAT_OVR_SM_SPD_1  0x0040966CUL   /* SS1 (TU10x): 0x00000008 = full */
#define REG_PCIE_FUSE_OVR       0x00823810UL
#define REG_PFB_MMU_WPR2_LO     0x001FA824UL
#define REG_PFB_MMU_WPR2_HI     0x001FA828UL
#define REG_PCIE_LINK_CTRL      0x0008C000UL
#define REG_GFW_BOOT_OK         0x00118234UL   /* 0xff == GFW booted */

#define VAL_PLM_OPEN            0xFFFFFFFFUL
#define VAL_SS0_UNLOCKED        0x88888888UL
#define VAL_SS1_UNLOCKED        0x00000008UL

/* ==== SEC2 Falcon microcontroller вЂ” hosts the signed "booter" ucode ====
 * This is where the exploit runs: we craft its IMEM/DMEM via DMA and let
 * its own signature check trip the canary bug (V67 payload). */
#define NV_PSEC_BASE            0x00840000UL
#define NV_PSEC_FBIF_BASE       0x00840600UL
#define NV_FALCON2_SEC_BASE     0x00841000UL

#define SEC2_MAILBOX0           (NV_PSEC_BASE + 0x040)
#define SEC2_MAILBOX1           (NV_PSEC_BASE + 0x044)
#define SEC2_IRQSTAT            (NV_PSEC_BASE + 0x008)
#define SEC2_IRQSCLR            (NV_PSEC_BASE + 0x004)
#define SEC2_DEBUGINFO          (NV_PSEC_BASE + 0x094)
#define SEC2_CPUCTL             (NV_PSEC_BASE + 0x100)
#define SEC2_BOOTVEC            (NV_PSEC_BASE + 0x104)
#define SEC2_DMACTL             (NV_PSEC_BASE + 0x10C)
#define SEC2_DMATRFBASE         (NV_PSEC_BASE + 0x110)
#define SEC2_DMATRFMOFFS        (NV_PSEC_BASE + 0x114)
#define SEC2_DMATRFCMD          (NV_PSEC_BASE + 0x118)
#define SEC2_DMATRFFBOFFS       (NV_PSEC_BASE + 0x11C)
#define SEC2_DMATRFBASE1        (NV_PSEC_BASE + 0x128)
#define SEC2_ENGINE             (NV_PSEC_BASE + 0x3C0)
#define SEC2_FBIF_CTL           (NV_PSEC_FBIF_BASE + 0x24)
#define SEC2_FBIF_TRANSCFG0     (NV_PSEC_FBIF_BASE + 0x00)
#define SEC2_BCR_CTRL           (NV_FALCON2_SEC_BASE + 0x668)  /* CORE_SELECT: 0=FALCON, 1=RISCV */
#define SEC2_RM                 (NV_PSEC_BASE + 0x084)  /* chipId0 (v2.24) */
/* IMEM/DMEM read/write ports (v2.17 DMA diagnostics; v56 TU102 load use) */
#define SEC2_IMEMT0             (NV_PSEC_BASE + 0x188)  /* IMEM block tag port (driver IMEMT(0)) */
#define SEC2_IMEMC0             (NV_PSEC_BASE + 0x180)
#define SEC2_IMEMD0             (NV_PSEC_BASE + 0x184)
#define SEC2_DMEMC0             (NV_PSEC_BASE + 0x1C0)
#define SEC2_DMEMD0             (NV_PSEC_BASE + 0x1C4)

/* ==== GSP Falcon registers ====
 * The kernel driver resets GSP before the SEC2 booter load:
 * The driver before SEC2 booter load RESETS GSP (kflcnReset in _kgspBootGspRm) -
 * the live GFW from POST holds SEC2 locked (0xBADF5620). ENGINE (0x1103C0)
 * is accessible from EFI -> kill GFW in the same way the driver does. */
#define GSP_BASE                0x00110000UL
#define GSP_ENGINE              (GSP_BASE + 0x3C0)
#define GSP_MAILBOX0            (GSP_BASE + 0x040)
#define GSP_MAILBOX1            (GSP_BASE + 0x044)
#define SEC2_MOD_SEL            (NV_FALCON2_SEC_BASE + 0x180)
#define SEC2_BROM_CURR_UCODE_ID (NV_FALCON2_SEC_BASE + 0x198)
#define SEC2_BROM_ENGIDMASK     (NV_FALCON2_SEC_BASE + 0x19C)
#define SEC2_BROM_PARAADDR0     (NV_FALCON2_SEC_BASE + 0x210)

#define NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE   0x2   /* bit 1 */
#define NV_PFALCON_FALCON_CPUCTL_HALTED_TRUE     0x10  /* bit 4 */
#define NV_PFALCON_FALCON_ENGINE_RESET_TRUE      0x1   /* bit 0 */
#define NV_PFALCON_FALCON_DMATRFCMD_SEC_SHIFT    2
#define NV_PFALCON_FALCON_DMATRFCMD_IMEM_SHIFT   4
#define NV_PFALCON_FALCON_DMATRFCMD_WRITE_SHIFT  5
#define NV_PFALCON_FALCON_DMATRFCMD_SIZE_SHIFT   8
#define NV_PFALCON_FALCON_DMATRFCMD_CTXDMA_SHIFT 12
#define NV_PFALCON_FALCON_DMATRFCMD_SIZE_256B    6
#define NV_PFALCON_FALCON_DMATRFCMD_SET_DMTAG    0x10000
#define FLCN_BLK_ALIGNMENT                       256

#define NV_PTIMER_TIME_0        0x00009400UL
#define NV_PTIMER_TIME_1        0x00009410UL

/* ==== Boot (SEC2) ucode layout constants - ground truth from bindata ====
 *
 * v55 fix: these geometric values are CHIP-dependent! unlock_v2 original values
 * (imem 0x8900 @+0x100, data 0x8A00/0x6200, patchLoc 0x8A10, ucodeId=3) come from
 * the 90HX GA102. The 40HX is TU106, and the driver uses the TU102 archive
 * (kgspGetBinArchiveBooterLoadUcode_TU102). The real geometry of nv616 booter
 * (md5 52a65b17) = the HEADER_PROD in the local 610.43.03 source code
 * g_bindata_...TU102.c (raw-deflate decompress 36B):
 *   osCodeOffset=0x0   osCodeSize=0x100
 *   osDataOffset=0x8500 osDataSize=0x6200     <- 0x8500+0x6200 = 0xE700 = full blob length (exactly filled)
 *   appCodeOffset=0x100 appCodeSize=0x8400    <- IMEM = image[0x100..0x8500)
 * PATCH_META={fuseVer=0,engineId=1,ucodeId=0xD=13}; PATCH_LOC=0x8700
 *   -> hsSigDmemAddr = patchLoc - dataOffset = 0x8700-0x8500 = 0x200
 * The old values 0x8900/0x8A00/0x6200 are GA102's; applied to the 0xE700 TU102
 * blob they would read DMEM past the end of the file (0x8A00+0x6200=0xEC00 > 0xE700)
 * -- the SIG bit is wrong and the DMEM contents are all wrong, so the booter's
 * signature verification will inevitably fail.
 */
#define BOOTER_UCODE_SIZE       0x0000E700UL   /* nv616 TU102 booter (full blob length, md5 52a65b17) */
#define BOOTER_APP_CODE_OFFSET  0x00000100UL  /* header.appCodeOffset (imemVa/src offset) */
#define BOOTER_APP_CODE_SIZE    0x00008400UL  /* header.appCodeSize  (IMEM DMA length, TU102) */
#define BOOTER_OS_DATA_OFFSET   0x00008500UL  /* header.osDataOffset (DMEM src offset, TU102) */
#define BOOTER_OS_DATA_SIZE     0x00006200UL  /* header.osDataSize   (DMEM DMA length, TU102) */
#define BOOTER_SIG_PATCH_LOC    0x00008700UL  /* bindata PATCH_LOC (signature landing slot inside DMEM = 0x200) */
#define BOOTER_HS_SIG_DMEM_ADDR 0x00000200UL  /* patchLoc(0x8700) - dataOffset(0x8500), TU102 */
#define BOOTER_UCODE_ID         13            /* PATCH_META.ucodeId (TU102 = 0xD; GA102 = 3) */
#define BOOTER_ENGINE_ID_MASK   1             /* PATCH_META.engineId */

/* ==== V67 payload вЂ” oversized "signature" that trips the canary ====
 * 0xFA00 bytes vs stock 0x1000; overflow -> ROP chain -> priv writes. */
#define V67_SIZE                0x0000FA00UL

/* ==== WPR meta (256 B) вЂ” boot argument block for the GSP bootloader ====
 * Field-for-field replica of GspFwWprMeta; geometry formulas live in
 * build_wpr_meta() further below. */
#define WPR_META_SIZE           256
#define GSP_FW_WPR_META_MAGIC   0xdc3aae21371a60b3ULL
#define GSP_FW_WPR_META_REVISION 1
#define GSP_FW_WPR_META_VERIFIED 0xa0a0a0a0a0a0a0a0ULL

typedef struct {
    UINT64 magic;
    UINT64 revision;
    UINT64 sysmemAddrOfRadix3Elf;
    UINT64 sizeOfRadix3Elf;
    UINT64 sysmemAddrOfBootloader;
    UINT64 sizeOfBootloader;
    UINT64 bootloaderCodeOffset;
    UINT64 bootloaderDataOffset;
    UINT64 bootloaderManifestOffset;
    union {
        struct { UINT64 sysmemAddrOfSignature; UINT64 sizeOfSignature; };
        struct { UINT32 gspFwHeapFreeListWprOffset; UINT32 unused0; UINT64 unused1; };
    };
    UINT64 gspFwRsvdStart;
    UINT64 nonWprHeapOffset;
    UINT64 nonWprHeapSize;
    UINT64 gspFwWprStart;
    UINT64 gspFwHeapOffset;
    UINT64 gspFwHeapSize;
    UINT64 gspFwOffset;
    UINT64 bootBinOffset;
    UINT64 frtsOffset;
    UINT64 frtsSize;
    UINT64 gspFwWprEnd;
    UINT64 fbSize;
    UINT64 vgaWorkspaceOffset;
    UINT64 vgaWorkspaceSize;
    UINT64 bootCount;
    union {
        struct {
            UINT64 partitionRpcAddr;
            UINT16 partitionRpcRequestOffset;
            UINT16 partitionRpcReplyOffset;
            UINT32 elfCodeOffset;
            UINT32 elfDataOffset;
            UINT32 elfCodeSize;
            UINT32 elfDataSize;
            UINT32 lsUcodeVersion;
        };
        struct {
            UINT32 partitionRpcPadding[4];
            UINT64 sysmemAddrOfCrashReportQueue;
            UINT32 sizeOfCrashReportQueue;
            UINT32 lsUcodeVersionPadding;
        };
    };
    UINT8  gspFwHeapVfPartitionCount;
    UINT8  flags;
    UINT8  padding[2];
    UINT32 pmuReservedSize;
    UINT64 verified;
} GspFwWprMeta;

/* radix3 */
#define RADIX_PAGE_LOG2  12
#define RADIX_PAGE_SIZE  (1ULL << RADIX_PAGE_LOG2)
#define RADIX_ENTRIES_LOG2 (RADIX_PAGE_LOG2 - 3)
#define RADIX_ENTRIES    (1ULL << RADIX_ENTRIES_LOG2)  /* 512 */

/* ==== Embedded blobs (linked by build.sh via objcopy --redefine-sym) ====
 * The extern symbol names MUST match --redefine-sym targets in build.sh,
 * otherwise references stay unresolved and the code dereferences NULL.
 * Blob provenance and extraction: see BUILDING.md. */
extern const UINT8 v67_payload_bin[];
extern const UINT8 v67_payload2_bin[];
extern const UINT8 booter_ucode_dbg[];      /* DBG (РѕС‚РІРµСЂРіР°РµС‚СЃСЏ PROD-С„РёР·Р°РјРё: 0x780009) */
extern const UINT8 booter_ucode_prod[];     /* PROD (СЃС‚РѕРєРѕРІС‹Р№, sig 0x303c3b1f вЂ” v2.57) */
extern const UINT8 gsp_rm_boot_dbg[];      /* BL (GspRmBoot GA102), 0x6000 */
#define GSP_RM_BOOT_SIZE  0x6000UL

/* v66: 40HX (TU106) native FWSEC - extracted from 40HX_board_rom.bin (2026-08-24 local
 * PROM dump). V2 desc: code imemLoad=0x9a00 + data dmemLoad=0x3f0 contiguous
 * (stored=0x9df0). prod (md5 582d0377) / dbg (md5 f0e22c2c) differ only in the sig area.
 * In the data segment: interface@0xe0 -> DMEMMAPPER(id4)@0x360 -> cmd_in@0x3b0 (size 0x40).
 * compile-time stamp "Dec 18 2019 13:15:43". See research/FWSEC_40HX_EXTRACT_20260903.md */
extern const UINT8 fwsec_50hx_prod_bin[];
extern const UINT8 fwsec_50hx_dbg_bin[];

/* v2.54: SEC2 ucode РёР· VBIOS (appid 0x49 DBG / 0x89 PROD): ucodeId=10,
 * engmask=1, imemLoad=0x4400, dmemLoad=0x8F4, pkc=0x6DC; sig[2] РїР°С‚С‡РµРЅ. */
extern const UINT8 sec2_ucode_vbios_49[];
extern const UINTN sec2_ucode_vbios_49_size;
extern const UINT8 sec2_ucode_vbios_89[];
extern const UINTN sec2_ucode_vbios_89_size;

/* v70: generic falcon bootloader (sec2_bl_gp10x) - extracted from OpenRM bindata
 * g_bindata_ksec2GetBinArchiveBlUcode_TU102.c (lz4/deflate 768B,
 * "works for both SEC2 and GSP"). FWSEC is a WITH_LOADER-type ucode
 * (kernel_gsp_fwsec.c:741 bootType=WITH_LOADER); secure code must be DMA'd
 * from host memory into secure IMEM by the generic BL - direct host writes to secure IMEM
 * were empirically disproven across v66-v69 (always scrubbed). See research/FWSEC_40HX_LOADER_20260903.md */
extern const UINT8 gsp_bl_tu102[];
#define GSP_BL_TU102_SIZE       0x00000300UL   /* image 768B = code 0x200 + data 0x100 */
#define GSP_BL_TU102_CODE_SIZE  0x00000200UL   /* blImgHeader.blCodeSize (code only) */
#define GSP_BL_TU102_START_TAG  0x000000FDUL   /* blStartTag (BOOTVEC = tag<<8 = 0xfd00) */

/* ==== GSP Falcon2/BROM registers + FWSEC constants (boot-rom params) ==== */
#define GSP_FALCON2_BASE        0x00111000UL   /* NV_FALCON2_GSP_BASE (GA102) */
#define GSP_BCR                 (GSP_FALCON2_BASE + 0x668)
#define GSP_BROM_PARAADDR0      (GSP_FALCON2_BASE + 0x210)
#define GSP_BROM_ENGIDMASK      (GSP_FALCON2_BASE + 0x19C)
#define GSP_BROM_CURR_UCODE_ID  (GSP_FALCON2_BASE + 0x198)
#define GSP_MOD_SEL             (GSP_FALCON2_BASE + 0x180)
#define GSP_CPUCTL              (GSP_BASE + 0x100)
#define GSP_BOOTVEC             (GSP_BASE + 0x104)
#define GSP_DMATRFBASE          (GSP_BASE + 0x110)
#define GSP_DMATRFBASE1         (GSP_BASE + 0x128)
#define GSP_DMATRFMOFFS         (GSP_BASE + 0x114)
#define GSP_DMATRFFBOFFS        (GSP_BASE + 0x11C)
#define GSP_DMATRFCMD           (GSP_BASE + 0x118)
#define GSP_FBIF_TRANSCFG0      (GSP_BASE + 0x600)
#define GSP_FBIF_CTL            (GSP_BASE + 0x624)
#define GSP_DMACTL              (GSP_BASE + 0x10C)
#define GSP_RM                  (GSP_BASE + 0x084)

#define FWSEC_SIZE              0x0000EA00UL
#define FWSEC_CODE_SIZE         0x0000E200UL   /* imemSize */
#define FWSEC_DATA_OFF          0x0000E200UL   /* dataOffset */
#define FWSEC_DMEM_SIZE         0x00000800UL   /* dmemSize */
#define FWSEC_SIG_DMEM_ADDR     0x000005A4UL   /* hsSigDmemAddr */
#define FWSEC_IFACE_OFF         0x0000001CUL   /* interfaceOffset */
#define FWSEC_UCORE_ID          9
#define FWSEC_ENGID_MASK        0x400
#define FWSEC_FRTS_OFFSET       0x27FE00000ULL /* frtsOffset (10GB FB - 2MB) */
#define FWSEC_CMD_FRTS          0x15           /* DMEM_MAPPER_V3_CMD_FRTS */
#define FWSEC_SIG_SIZE          0x180

/* ==== 40HX (TU106) FWSEC load constants (v66 40HX real measurement; 50HX blob has the same geometry, extract_fwsec.py verified) ==== */
#define FW50_CODE_SIZE          0x00009A00UL   /* imemLoad */
#define FW50_DATA_OFF           0x00009A00UL   /* data start inside the blob */
#define FW50_DMEM_SIZE          0x000003F0UL   /* dmemLoad */
#define FW50_BLOB_SIZE          0x00009DF0UL   /* code+data */
#define FW50_IFACE_OFF          0x000000E0UL   /* interface header inside data */
#define FW50_MAPPER_OFF         0x00000360UL   /* DMEMMAPPER v3 (id4 entry) */
#define FW50_CMDIN_OFF          0x000003B0UL   /* cmd_in_buffer */
#define FW50_FRTS_OFFSET        0x27FE00000ULL /* frtsOffset (10GB FBпј›live dmesg WPR=027fee00:027fe000) */
#define FW50_WPR2_LO_UP         0x027FE000UL
#define FW50_WPR2_HI_UP         0x027FEE00UL
static UINT64 g_fbSize     = 0x280000000ULL;
static UINT64 g_frtsOffset = FW50_FRTS_OFFSET;
static UINT32 g_wpr2LoUp   = FW50_WPR2_LO_UP;
static UINT32 g_wpr2HiUp   = FW50_WPR2_HI_UP;

/* Forward decl required by GCC 14: -Wimplicit-function-declaration is an
 * error, and detect_fb_size() below uses mmio_read32() before it is defined
 * further down. */
static UINT32 mmio_read32(UINTN offset);

/* fb=20g override (issue #39): some modified 20 GB cards latch a WPR2 that
 * lies (seen: 0x1ffffe00 в‰€ 8 GiB), so the SKU heuristic picks 10 GiB and
 * half the VRAM is lost. The override arrives either as the "fb=20g"
 * LoadOptions token (efibootmgr -u / GRUB) or as the 50HXFB="20G" UEFI
 * variable (Windows installer: bcdedit firmware entries carry no load
 * options). */
static BOOLEAN
u40x_force_fb20g(EFI_HANDLE IH)
{
    static EFI_GUID gvGuid = EFI_GLOBAL_VARIABLE;
    UINTN sz = 8;
    CHAR16 buf[4] = {0, 0, 0, 0};
    UINT32 attr = 0;
    EFI_STATUS st;

    if (IH && u40x_has_load_option(IH, L"fb=20g"))
        return TRUE;
    st = uefi_call_wrapper(RT->GetVariable, 5, L"50HXFB", &gvGuid,
                           &attr, &sz, buf);
    return !EFI_ERROR(st) && sz >= 6 &&
           buf[0] == L'2' && buf[1] == L'0' && buf[2] == L'G';
}

static VOID
detect_fb_size(EFI_HANDLE IH)
{
    UINT32 lo = mmio_read32(REG_PFB_MMU_WPR2_LO) & 0xFFFFFFF0U;
    UINT32 hi = mmio_read32(REG_PFB_MMU_WPR2_HI) & 0xFFFFFFF0U;
    UINT32 span = hi - lo;

    if (u40x_force_fb20g(IH)) {
        /* Mirror the proven 10 GiB layout: FRTS 2 MiB below top-of-FB,
         * WPR2 window (span 0xE00) right at it. */
        g_fbSize     = 0x500000000ULL;
        g_frtsOffset = g_fbSize - 0x200000ULL;
        g_wpr2LoUp   = (UINT32)(g_frtsOffset >> 8);
        g_wpr2HiUp   = g_wpr2LoUp + 0xE00U;
        Print(L"[50HX] fb=20g override: forcing 20 GiB geometry "
              L"(latched WPR2_LO=0x%08x ignored)\n", lo);
        return;
    }
    if (span == 0xE00U && lo >= 0x04000000U && lo < 0x06000000U) {
        g_fbSize     = 0x500000000ULL;
        g_frtsOffset = (UINT64)lo << 8;
        g_wpr2LoUp   = lo;
        g_wpr2HiUp   = hi;
        Print(L"[50HX] detected 20 GiB card (WPR2_LO=0x%08x, fbSize=0x%llx)\n",
              lo, g_fbSize);
    } else {
        Print(L"[50HX] using 10 GiB geometry (WPR2_LO=0x%08x)\n", lo);
    }
}
/* v68: real values for the 40HX FWSEC descriptor (V2 @0x3ec28) - on Turing it is an NS+SEC
 * split-segment load, not a whole-block SEC=1 DMA like GA102:
 *   +0x18 imemLoad=0x9a00  +0x20 imemSecBase=0x400  +0x24 imemSecSize=0x9600
 *   +0x30 dmemLoad=0x3f0   +0x34 dmemOff=0x9a00     +0x10 iface_off=0xe0
 * Inside the image: code = [NS 0x0..0x400][SEC 0x400..0x9a00] laid back-to-back;
 * Loaded to IMEM: NS@0 (sec=0) -> SEC@0x400 (sec=1), tag each 256B with IMEMT
 * (same semantics as the TU102 driver s_prepareHsFalconDirect / s_imemCopyTo_TU102). */
#define FW50_NS_SIZE            0x00000400UL   /* image[0..0x400) NS segment */
#define FW50_SEC_BASE           0x00000400UL   /* secure segment IMEM / image start */
#define FW50_SEC_SIZE           0x00009600UL   /* image[0x400..0x9a00) SEC segment */
#define FW50_TAG_NS             0x00000000UL   /* NS tag start (target>>8) */
#define FW50_TAG_SEC            0x00000004UL   /* SEC tag start (0x400>>8) */

/* v70: WITH_LOADER load constants (matches driver s_setupLoader / s_prepareHsFalconWithLoader)
 *   Load generic BL at the top of GSP IMEM (tag=0xfd -> BOOTVEC=0xfd00, 256B alignment);
 *   Copy BL DMEM DESC (RM_FLCN_BL_DMEM_DESC, 4B-align, sizeof=0x54) to DMEM 0x0;
 *   ctxDma=4 -> TRANSCFG(4) = GSP FBIF base(0x600) + 4*4 = 0x610 */
#define GSP_HWCFG               (GSP_BASE + 0x108)   /* NV_PFALCON_FALCON_HWCFG */
#define GSP_FBIF_TRANSCFG4      (GSP_BASE + 0x610)   /* TRANSCFG(dmaIdx=4) */
#define BL_DESC_SIZE            0x00000054UL   /* sizeof(RM_FLCN_BL_DMEM_DESC) */
#define BL_DESC_DMEM_LOAD_OFF   0x00000000UL   /* desc copy-DMEM offset (driver hard-codes 0) */
/* BL DMEM DESC wordsegmentoffset (4B-align u64@0x24/0x40): */
#define BL_DESC_CTXDMA          0x20
#define BL_DESC_CODEDMA_LO      0x24
#define BL_DESC_CODEDMA_HI      0x28
#define BL_DESC_NSOFF           0x2C
#define BL_DESC_NSSIZE          0x30
#define BL_DESC_SECOFF          0x34
#define BL_DESC_SECSIZE         0x38
#define BL_DESC_ENTRY           0x3C
#define BL_DESC_DATADMA_LO      0x40
#define BL_DESC_DATADMA_HI      0x44
#define BL_DESC_DATASIZE        0x48
#define BL_DESC_ARGC            0x4C
#define BL_DESC_ARGV            0x50

/* ==== Tiny hand-written RISC-V program (dev experiments only) ====
 * Writes through the SEC2 core's CSB mechanism (same primitive the V67
 * chain uses): csrrw 0x7c8 = data port, csrrw 0x7cc = address + commit.
 * Used by riscv_direct_start(); not part of the release path.
 * РџСЂСЏРјР°СЏ Р·Р°РїРёСЃСЊ С‡РµСЂРµР· CSB-РјРµС…Р°РЅРёР·Рј СЏРґСЂР° SEC2 (РєР°Рє V67-С†РµРїРѕС‡РєР° РІ Linux):
 *   csrrw zero, 0x7c8, data_reg   вЂ” РґР°РЅРЅС‹Рµ
 *   csrrw zero, 0x7cc, addr_reg   вЂ” Р°РґСЂРµСЃ BAR0 + commit
 * РџСЂРѕРіСЂР°РјРјР°: PLM=0xffffffff @0x823804, SS0=0x88888888 @0x409664,
 * SS1=0x8 @0x823820, Р·Р°С‚РµРј self-loop. 17 СЃР»РѕРІ (68 Р±Р°Р№С‚). */
static const UINT32 own_code_67[] = {
    0xfff00513,  /* addi a0, zero, -1        x10 = 0xffffffff */
    0x7c851073,  /* csrw 0x7c8, a0           data */
    0x008245b7,  /* lui  a1, 0x824           x11 = 0x824000 */
    0xe0458593,  /* addi a1, a1, -0x7fc      x11 = 0x409650 */
    0x7cc59073,  /* csrw 0x7cc, a1           commit -> PLM = 0xffffffff */
    0x88889537,  /* lui  a0, 0x88889         x10 = 0x88889000 */
    0x88850513,  /* addi a0, a0, -0x778      x10 = 0x88888888 */
    0x7c851073,  /* csrw 0x7c8, a0 */
    0x008245b7,  /* lui  a1, 0x824 */
    0xe1c58593,  /* addi a1, a1, -0x7e4      x11 = 0x82381c */
    0x7cc59073,  /* csrw 0x7cc, a1           commit -> SS0 = 0x88888888 */
    0x00800513,  /* addi a0, zero, 8         x10 = 0x8 */
    0x7c851073,  /* csrw 0x7c8, a0 */
    0x008245b7,  /* lui  a1, 0x824 */
    0xe2058593,  /* addi a1, a1, -0x7e0      x11 = 0x40966C */
    0x7cc59073,  /* csrw 0x7cc, a1           commit -> SS1 = 0x8 */
    0x0000006f   /* j 0                       self-loop */
};

/* ==== PCI access layer: root-bridge config space + BAR0 MMIO ====
 * The firmware does NOT expose EFI_PCI_IO_PROTOCOL for a GPU that has
 * no UEFI driver bound (no GOP here), so config space is reached via
 * PCI Root Bridge IO protocols. gRb/gBus/gDev/gFn = current card;
 * gBar0Base = BAR0 base used by mmio_read32/mmio_write32.
 * EFI_PCI_IO_PROTOCOL РќР• РІС‹СЃС‚Р°РІР»СЏРµС‚СЃСЏ РґР»СЏ GPU Р±РµР· UEFI-РґСЂР°Р№РІРµСЂР° (РЅРµС‚ GOP)
 * РЅР° СЂРµР°Р»СЊРЅС‹С… РїСЂРѕС€РёРІРєР°С… в†’ СЃРєР°РЅРёСЂСѓРµРј config space С‡РµСЂРµР· root bridge.
 */
static EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *gRb = NULL;
static UINTN gBus = 0, gDev = 0, gFn = 0;
static UINT32 gBar0Base = 0;

/* v1.50: WPR2 state captured before the GFW engine reset (step [7.6]),
 * used by step [8b] to decide whether the manual FWSEC boot is needed. */
static EFI_HANDLE g_IH = NULL;   /* real image handle under the crt0 entry */
static UINTN     g_ourImageSize = 0; /* size of our loaded EFI binary, used by
                                      * is_our_binary() for content-based check
                                      * when the path differs (issue #36) */
static UINT32 g_Wpr2LoPreKill = 0;
static UINT32 g_Wpr2HiPreKill = 0;

static EFI_STATUS
pci_cfg_read(UINTN Reg, UINT32 *Out)
{
    /* BDF-Р°РґСЂРµСЃ РїРѕ СЃРїРµС†РёС„РёРєР°С†РёРё UEFI: reg:12, fn:3<<12, dev:5<<15, bus:8<<20 */
    UINT64 Addr = ((UINT64)gBus << 20) | ((UINT64)gDev << 15) |
                  ((UINT64)gFn << 12) | ((UINT64)Reg & 0xFFF);
    return uefi_call_wrapper(gRb->Pci.Read, 5, gRb,
        EfiPciIoWidthUint32, Addr, 1, Out);
}

static EFI_STATUS
pci_cfg_write(UINTN Reg, UINT32 Value)
{
    UINT64 Addr = ((UINT64)gBus << 20) | ((UINT64)gDev << 15) |
                  ((UINT64)gFn << 12) | ((UINT64)Reg & 0xFFF);
    return uefi_call_wrapper(gRb->Pci.Write, 5, gRb,
        EfiPciIoWidthUint32, Addr, 1, &Value);
}

static UINT32
mmio_read32(UINTN offset)
{
    volatile UINT32 *p = (volatile UINT32 *)(UINTN)(gBar0Base + offset);
    return *p;
}
/* ---- v35: runtime VBIOS dump (branch-A prep) ---- */
#ifdef VBIOS_DUMP
static void u40x_vbios_dump(void) {
    /* v65: fs via LoadedImage->DeviceHandle (LocateHandleBuffer hangs on this
     * board вЂ” same as u40x_open_log); read via gBar0Base AFTER BAR enable.
     * NVIDIA PROM/vBIOS window: try BAR0+0x11000 (legacy), verify 55aa. */
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    EFI_FILE_PROTOCOL *root = NULL, *f = NULL;
    EFI_STATUS st;
    UINT32 base;
    static UINT8 rom[0x100000] __attribute__((aligned(16)));
    UINTN wrote = sizeof(rom), i;
    if (!BS || !g_IH) return;
    st = uefi_call_wrapper(BS->HandleProtocol, 3, g_IH, &u40x_li_guid, (void**)&li);
    if (EFI_ERROR(st) || !li || !li->DeviceHandle) return;
    st = uefi_call_wrapper(BS->HandleProtocol, 3, li->DeviceHandle, &u40x_fs_guid, (void**)&fs);
    if (EFI_ERROR(st) || !fs) return;
    st = uefi_call_wrapper(fs->OpenVolume, 2, fs, &root);
    if (EFI_ERROR(st) || !root) return;
    uefi_call_wrapper(root->Open, 5, root, &f, L"\\50hx_vbios.bin",
               EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
    if (f) { uefi_call_wrapper(f->Delete, 1, f); f = NULL; }
    st = uefi_call_wrapper(root->Open, 5, root, &f, L"\\50hx_vbios.bin",
                    EFI_FILE_MODE_CREATE | EFI_FILE_MODE_READ |
                    EFI_FILE_MODE_WRITE, 0);
    if (EFI_ERROR(st) || !f) { Print(L"[vbios] open fail %r\n", st); uefi_call_wrapper(root->Close, 1, root); return; }
    base = gBar0Base ? gBar0Base : 0xF6000000U;
    Print(L"[vbios] dump 1MB from BAR0+0x11000 (bar=0x%x)...\n", base);
    for (i = 0; i < sizeof(rom); i += 4)
        *(UINT32*)(rom + i) = mmio_read32((base + 0x11000U + (UINT32)i) & 0xFFFFFFFFU);
    Print(L"[vbios] head=%02x%02x%02x%02x (55aa=PCI-ROM ok)\n",
          rom[0], rom[1], rom[2], rom[3]);
    uefi_call_wrapper(f->Write, 3, f, &wrote, rom);
    uefi_call_wrapper(f->Flush, 1, f);
    uefi_call_wrapper(f->Close, 1, f);
    Print(L"[vbios] dump 1MB OK -> \\50hx_vbios.bin\n");
    uefi_call_wrapper(root->Close, 1, root);
}
#endif


static void
mmio_write32(UINTN offset, UINT32 value)
{
    volatile UINT32 *p = (volatile UINT32 *)(UINTN)(gBar0Base + offset);
    *p = value;
}

static int
hs41_pcie_sentinel(UINT32 v)
{
    if (v == 0xFFFFFFFFu || (v & 0xFFFF0000u) == 0xBADF0000u ||
        (v & 0xFFFF0000u) == 0xBAD00000u)
        return 1;
    return 0;
}

static UINT32 hs41_pcie_base[7];

static int
hs41_pcie_snap(const CHAR16 *tag, int is_base, int require_base)
{
    UINT32 v[7];
    int i;
    v[0] = mmio_read32(0x00088084u);
    v[1] = mmio_read32(0x000880A4u);
    v[2] = mmio_read32(0x0008860Cu);
    v[3] = mmio_read32(0x00088610u);
    v[4] = mmio_read32(0x0008C040u);
    v[5] = mmio_read32(0x0008C1C0u);
    v[6] = mmio_read32(0x0008C2C0u);
    Print(L"[HS48] %s 88084=%08x 880A4=%08x 8860C=%08x 88610=%08x 8C040=%08x 8C1C0=%08x 8C2C0=%08x\n",
          tag, v[0], v[1], v[2], v[3], v[4], v[5], v[6]);
    for (i = 0; i < 7; i++) {
        if (hs41_pcie_sentinel(v[i])) {
            Print(L"[HS48] ABORT PCIE_MIRROR_BAD idx=%d val=%08x\n", i, v[i]);
            return -1;
        }
        if (i != 3 && v[i] == 0u) {
            Print(L"[HS48] ABORT PCIE_MIRROR_ZERO idx=%d\n", i);
            return -1;
        }
    }
    if (is_base) {
        for (i = 0; i < 7; i++) hs41_pcie_base[i] = v[i];
    }
    if (require_base) {
        for (i = 0; i < 7; i++) {
            if (v[i] != hs41_pcie_base[i]) {
                Print(L"[HS48] ABORT PCIE_MISMATCH idx=%d base=%08x now=%08x\n",
                      i, hs41_pcie_base[i], v[i]);
                return -1;
            }
        }
    }
    return 0;
}

static UINT32
cfg_read32(UINTN offset)
{
    UINT32 val = 0;
    if (gRb)
        pci_cfg_read(offset, &val);
    return val;
}

static void
cfg_write32(UINTN offset, UINT32 val)
{
    if (gRb)
        pci_cfg_write(offset, val);
}

/* ==== Config-space access to ARBITRARY BDF + PCIe capability helpers ====
 * Needed by the gen2 phase: retraining the link requires setting target
 * speed AND issuing Retrain Link on the UPSTREAM BRIDGE, not just GPU.
 * РќСѓР¶РЅС‹ РґР»СЏ phase3 СЂРµС„РµСЂРµРЅСЃР°: РїРµСЂРµРѕР±СѓС‡РµРЅРёРµ Р»РёРЅРєР° С‚СЂРµР±СѓРµС‚ target speed
 * Рё Retrain Link РЅР° РђРџРЎРўР РРњ-Р‘Р РР”Р–Р•, РЅРµ С‚РѕР»СЊРєРѕ РЅР° СЃС‚РѕСЂРѕРЅРµ GPU. */
static UINT32
pci_cfg_rd_bdf(UINTN bus, UINTN dev, UINTN fn, UINTN Reg)
{
    UINT32 val = 0xFFFFFFFFU;
    UINT64 Addr;
    if (!gRb) return val;
    Addr = ((UINT64)bus << 20) | ((UINT64)dev << 15) |
           ((UINT64)fn << 12) | ((UINT64)Reg & 0xFFF);
    uefi_call_wrapper(gRb->Pci.Read, 5, gRb,
        EfiPciIoWidthUint32, Addr, 1, &val);
    return val;
}

static void
pci_cfg_wr_bdf(UINTN bus, UINTN dev, UINTN fn, UINTN Reg, UINT32 v)
{
    UINT64 Addr;
    if (!gRb) return;
    Addr = ((UINT64)bus << 20) | ((UINT64)dev << 15) |
           ((UINT64)fn << 12) | ((UINT64)Reg & 0xFFF);
    uefi_call_wrapper(gRb->Pci.Write, 5, gRb,
        EfiPciIoWidthUint32, Addr, 1, &v);
}

/* ==== Multi-root-bridge support ====
 * On real HW bus 0 (home of the GPU's upstream bridge) may belong to a
 * DIFFERENT root bridge than the card's own bus; probing only gRb made
 * the bridge invisible. rb_collect() gathers up to 8 RBs; reads try
 * each until one answers non-0xFFFFFFFF, writes go to the RB index
 * recorded at discovery (a write through the wrong RB can alias
 * another device!).
 * РќР° СЂРµР°Р»СЊРЅРѕРј HW С€РёРЅР° 0 (Р°РїСЃС‚СЂРёРј-Р±СЂРёРґР¶ GPU) РјРѕР¶РµС‚ РїСЂРёРЅР°РґР»РµР¶Р°С‚СЊ Р”Р РЈР“РћРњРЈ
 * RB, С‡РµРј С€РёРЅР° РєР°СЂС‚С‹. v2.99l РЅР° СЂРµР°Р»СЊРЅРѕРј Р¶РµР»РµР·Рµ Р±СЂРёРґР¶ РЅРµ РЅР°С€С‘Р»СЃСЏ РёРјРµРЅРЅРѕ
 * РїРѕСЌС‚РѕРјСѓ вЂ” find_bridge_to С…РѕРґРёР» С‚РѕР»СЊРєРѕ С‡РµСЂРµР· gRb. */
#define V2100_RB_MAX 8
static EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *gRbAll[V2100_RB_MAX];
static UINTN gRbAllN = 0;
static INTN  gBrIdx = -1;   /* РёРЅРґРµРєСЃ RB, РѕС‚РІРµС‡Р°СЋС‰РµРіРѕ Р·Р° С€РёРЅСѓ Р±СЂРёРґР¶Р° */


/* ---- v47: dual SBR (black-box proven requirement on CMP50HX) ---- */
static void u40x_dual_sbr(UINTN bus, UINTN dev, UINTN fn)
{
    UINTN i;
    if (!gRb) return;
    for (i = 0; i < 2; i++) {
        UINT64 CB = ((UINT64)bus << 20) | ((UINT64)dev << 15) | ((UINT64)fn << 12);
        UINT64 BB = ((UINT64)(bus >= 1 ? bus - 1 : 0) << 20);
        UINT32 bctl = 0, bc = 0;
        gRb->Pci.Read(gRb, EfiPciIoWidthUint32, BB | 0x3E, 1, &bctl);
        Print(L"[sbr %d] bridge ctl before=0x%x\n", (int)i, bctl);
        bctl |= 0x40;
        gRb->Pci.Write(gRb, EfiPciIoWidthUint32, BB | 0x3E, 1, &bctl);
        gRb->Pci.Read(gRb, EfiPciIoWidthUint32, BB | 0x3E, 1, &bc);
        Print(L"[sbr %d] asserted (ctl=0x%x)\n", (int)i, bc);
        uefi_call_wrapper(BS->Stall, 1, 200000);
        bctl &= ~0x40;
        gRb->Pci.Write(gRb, EfiPciIoWidthUint32, BB | 0x3E, 1, &bctl);
        uefi_call_wrapper(BS->Stall, 1, 2000000);
        gRb->Pci.Read(gRb, EfiPciIoWidthUint32, CB, 1, &bc);
        Print(L"[sbr %d] post-reset id=0x%08x\n", (int)i, bc);
    }
}

static void
rb_collect(void)
{
    EFI_HANDLE *H = NULL;
    UINTN N = 0, i;
    EFI_STATUS st;
    if (gRbAllN) return;
    /* v43: direct BS calls (black-box proven; uefi_call_wrapper path
     * returned 0 bridges on this board) */
    st = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol, &gEfiPciRootBridgeIoProtocolGuid,
                                NULL, &N, &H);
    if (EFI_ERROR(st)) {
        Print(L"[rb] LocateHandleBuffer status=%r (N=%d)\n", st, (int)N);
        return;
    }
    Print(L"[rb] found %d root bridge handle(s)\n", (int)N);
    for (i = 0; i < N && gRbAllN < V2100_RB_MAX; i++) {
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *rb = NULL;
        st = uefi_call_wrapper(BS->HandleProtocol, 3, H[i], &gEfiPciRootBridgeIoProtocolGuid,
                                (void**)&rb);
        if (!EFI_ERROR(st) && rb)
            gRbAll[gRbAllN++] = rb;
    }
    Print(L"[rb] collected %d bridges\n", (int)gRbAllN);
}

/* С‡С‚РµРЅРёРµ С‡РµСЂРµР· РїРµСЂРІС‹Р№ RB, РєРѕС‚РѕСЂС‹Р№ РѕС‚РІРµС‡Р°РµС‚ РќР• FFFFFFFF Р±РµР· РѕС€РёР±РєРё */
static UINT32
pci_cfg_rd_any(UINTN bus, UINTN dev, UINTN fn, UINTN Reg)
{
    UINTN i;
    for (i = 0; i < gRbAllN; i++) {
        UINT64 Addr = ((UINT64)bus << 20) | ((UINT64)dev << 15) |
                      ((UINT64)fn << 12) | ((UINT64)Reg & 0xFFF);
        UINT32 val = 0xFFFFFFFFU;
        if (!EFI_ERROR(gRbAll[i]->Pci.Read(gRbAll[i], EfiPciIoWidthUint32,
                Addr, 1, &val)) && val != 0xFFFFFFFFU)
            return val;
    }
    return 0xFFFFFFFFU;
}

/* Р·Р°РїРёСЃСЊ РїРѕ Р—РђР РђРќР•Р• РЅР°Р№РґРµРЅРЅРѕРјСѓ РёРЅРґРµРєСЃСѓ RB (РЅРµ В«РїРµСЂРІРѕРјСѓ РѕС‚РІРµС‡Р°СЋС‰РµРјСѓВ» вЂ”
 * Р·Р°РїРёСЃСЊ С‡РµСЂРµР· С‡СѓР¶РѕР№ RB РјРѕР¶РµС‚ Р°Р»РёР°СЃРёС‚СЊСЃСЏ РЅР° РґСЂСѓРіРѕРµ СѓСЃС‚СЂРѕР№СЃС‚РІРѕ!) */
static BOOLEAN
pci_cfg_wr_idx(INTN idx, UINTN bus, UINTN dev, UINTN fn, UINTN Reg, UINT32 v)
{
    UINT64 Addr;
    if (idx < 0 || (UINTN)idx >= gRbAllN) return FALSE;
    Addr = ((UINT64)bus << 20) | ((UINT64)dev << 15) |
           ((UINT64)fn << 12) | ((UINT64)Reg & 0xFFF);
    return !EFI_ERROR(uefi_call_wrapper(gRbAll[idx]->Pci.Write, 5, gRbAll[idx],
        EfiPciIoWidthUint32, Addr, 1, &v));
}

static UINT32
pci_cfg_rd_idx(INTN idx, UINTN bus, UINTN dev, UINTN fn, UINTN Reg)
{
    UINT64 Addr;
    if (idx < 0 || (UINTN)idx >= gRbAllN) return 0xFFFFFFFFU;
    Addr = ((UINT64)bus << 20) | ((UINT64)dev << 15) |
           ((UINT64)fn << 12) | ((UINT64)Reg & 0xFFF);
    {
        UINT32 val = 0xFFFFFFFFU;
        if (EFI_ERROR(uefi_call_wrapper(gRbAll[idx]->Pci.Read, 5, gRbAll[idx],
                EfiPciIoWidthUint32, Addr, 1, &val)))
            return 0xFFFFFFFFU;
        return val;
    }
}

/* РЅР°Р№С‚Рё PCI Express Capability (ID 0x10) Сѓ СѓСЃС‚СЂРѕР№СЃС‚РІР°; 0 = РЅРµС‚ */
static UINTN
find_pcie_cap(UINTN bus, UINTN dev, UINTN fn)
{
    UINTN pos, guard = 0;
    if (pci_cfg_rd_bdf(bus, dev, fn, 0x00) == 0xFFFFFFFFU)
        return 0;
    /* v2.99i FIX: CapPtr вЂ” Р±Р°Р№С‚ 0x07 (СЃС‚Р°СЂС€РёР№ Р±Р°Р№С‚ dword@0x04);
     * СЂР°РЅСЊС€Рµ Р±СЂР°Р»Рё >>8 (Р±Р°Р№С‚ 0x05) Рё РІСЃРµРіРґР° РїСЂРѕРјР°С…РёРІР°Р»РёСЃСЊ */
    pos = (pci_cfg_rd_bdf(bus, dev, fn, 0x04) >> 24) & 0xFF;
    while (pos >= 0x40 && guard++ < 48) {
        UINT32 cdw = pci_cfg_rd_bdf(bus, dev, fn, pos & ~3U);
        UINTN off = pos & 3;
        UINTN id = (cdw >> (off * 8)) & 0xFF;
        UINTN next = (cdw >> (off * 8 + 8)) & 0xFF;
        if (id == 0x10) return pos;
        pos = next;
    }
    return 0;
}

/* РЅР°Р№С‚Рё РјРѕСЃС‚, С‡СЊСЏ secondary bus == target_bus (РґР»СЏ Р°РїСЃС‚СЂРёРјР° GPU).
 * v2.100: СЃРєР°РЅРёСЂСѓРµРј Р’РЎР• root bridges вЂ” РЅР° СЂРµР°Р»СЊРЅРѕРј HW С€РёРЅР° 0 РјРѕР¶РµС‚ Р¶РёС‚СЊ
 * РІ РґСЂСѓРіРѕРј RB, С‡РµРј С€РёРЅР° GPU (v2.99l: В«Р±СЂРёРґР¶ РЅРµ РЅР°С€С‘Р»СЃСЏВ»). РРЅРґРµРєСЃ RB,
 * С‡РµСЂРµР· РєРѕС‚РѕСЂС‹Р№ РЅР°Р№РґРµРЅ Р±СЂРёРґР¶, СЃРѕС…СЂР°РЅСЏРµС‚СЃСЏ РІ gBrIdx РґР»СЏ Р·Р°РїРёСЃРµР№ phase3. */
static BOOLEAN
find_bridge_to(UINTN target_bus, UINTN *ob, UINTN *od, UINTN *of)
{
    static const struct { UINTN d, f; } cand[] = {
        {1,0}, {28,0}, {28,1}, {28,2}, {28,3},
        {28,4}, {28,5}, {28,6}, {28,7}, {2,0}, {3,0}
    };
    UINTN ri, ci, b, d, f;
    rb_collect();
    if (!gRbAllN) {
        Print(L"gen2: no root bridge found!\n");
        return FALSE;
    }
    Print(L"gen2: probe 00:01.0=%08x 00:1c.0=%08x (%d RB)\n",
          pci_cfg_rd_any(0, 1, 0, 0x00), pci_cfg_rd_any(0, 28, 0, 0x00),
          (INTN)gRbAllN);
    /* Р±С‹СЃС‚СЂС‹Рµ РєР°РЅРґРёРґР°С‚С‹ (q35 root port 00:01.0, PCH 00:1c.x) РЅР° bus 0 */
    for (ri = 0; ri < gRbAllN; ri++)
        for (ci = 0; ci < sizeof(cand)/sizeof(cand[0]); ci++) {
            UINT64 A = ((UINT64)cand[ci].d << 15) | ((UINT64)cand[ci].f << 12);
            UINT32 dv = 0xFFFFFFFFU, ht = 0xFFFFFFFFU, br = 0xFFFFFFFFU;
            if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5, gRbAll[ri],
                    EfiPciIoWidthUint32, A, 1, &dv)) || dv == 0xFFFFFFFFU || dv == 0)
                continue;
            if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5, gRbAll[ri],
                    EfiPciIoWidthUint32, A | 0x0C, 1, &ht)) ||
                ((ht >> 16) & 0x7F) != 1)
                continue;                       /* header type 1 = РјРѕСЃС‚ */
            if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5, gRbAll[ri],
                    EfiPciIoWidthUint32, A | 0x18, 1, &br)) ||
                ((br >> 16) & 0xFF) != target_bus)
                continue;
            *ob = 0; *od = cand[ci].d; *of = cand[ci].f;
            gBrIdx = (INTN)ri;
            return TRUE;
        }
    /* РїРѕР»РЅС‹Р№ СЃРєР°РЅ РїРѕ РєР°Р¶РґРѕРјСѓ RB */
    for (ri = 0; ri < gRbAllN; ri++)
        for (b = 0; b < 256; b++)
            for (d = 0; d < 32; d++)
                for (f = 0; f < 8; f++) {
                    UINT64 A = ((UINT64)b << 20) | ((UINT64)d << 15) |
                               ((UINT64)f << 12);
                    UINT32 dv = 0xFFFFFFFFU, ht = 0xFFFFFFFFU, br = 0xFFFFFFFFU;
                    if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5,
                            gRbAll[ri], EfiPciIoWidthUint32, A, 1, &dv)) ||
                        dv == 0xFFFFFFFFU || dv == 0)
                        continue;
                    if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5,
                            gRbAll[ri], EfiPciIoWidthUint32, A | 0x0C, 1, &ht)) ||
                        ((ht >> 16) & 0x7F) != 1)
                        continue;
                    if (EFI_ERROR(uefi_call_wrapper(gRbAll[ri]->Pci.Read, 5,
                            gRbAll[ri], EfiPciIoWidthUint32, A | 0x18, 1, &br)) ||
                        ((br >> 16) & 0xFF) != target_bus)
                        continue;
                    *ob = b; *od = d; *of = f;
                    gBrIdx = (INTN)ri;
                    return TRUE;
                }
    return FALSE;
}

/* Р’С‹РґРµР»РµРЅРёРµ СЃС‚СЂР°РЅРёС† РЅРёР¶Рµ 4Р“Р‘ РґР»СЏ DMA.
 * Р’РђР–РќРћ: РґР»СЏ AllocateMaxAddress РІС…РѕРґРЅРѕРµ Р·РЅР°С‡РµРЅРёРµ *Phys = РњРђРљРЎРРњРђР›Р¬РќР«Р™ Р°РґСЂРµСЃ,
 * РёРЅР°С‡Рµ (0) в†’ EFI_OUT_OF_RESOURCES. */
static EFI_STATUS
alloc_below_4g(UINTN Pages, EFI_PHYSICAL_ADDRESS *Phys)
{
    *Phys = 0xFFFFFFFFULL;
    return uefi_call_wrapper(BS->AllocatePages, 4, AllocateMaxAddress,
                             EfiReservedMemoryType, Pages, Phys);
}

/* v2.62: Р±СѓС„РµСЂ FWSEC Р’Р«РЁР• 4Р“Р‘ вЂ” РґСЂР°Р№РІРµСЂ РіСЂСѓР·РёС‚ СЃ 0x110BB0000 (>4GB,
 * memdesc NV_MEMORY_CACHED). РќР°С€ РЅРёР¶Рµ-4Р“Р‘ (0x7FB15000) вЂ” РµРґРёРЅСЃС‚РІРµРЅРЅРѕРµ
 * РѕСЃС‚Р°РІС€РµРµСЃСЏ СЂР°Р·Р»РёС‡РёРµ СЃ СЌС‚Р°Р»РѕРЅРЅС‹Рј С‚СЂРµР№СЃРѕРј. РљР°РЅРґРёРґР°С‚С‹ 16MB-aligned,
 * С„РѕР»Р±СЌРє вЂ” РЅРёР¶Рµ 4Р“Р‘. */
static UINT64 cmp90_next_high_slot = 0x110000000ULL;   /* v2.63: СЃР»РµРґ. СЃРІРѕР±. СЃР»РѕС‚ */
static EFI_STATUS
alloc_fwsec_buffer(UINTN Pages, EFI_PHYSICAL_ADDRESS *Phys)
{
    /* v2.63: Р”РРќРђРњРР§Р•РЎРљРР• СЃР»РѕС‚С‹ вЂ” РєР°Р¶РґС‹Р№ РІС‹Р·РѕРІ РїРѕР»СѓС‡Р°РµС‚ РЎР’РћР™ Р°РґСЂРµСЃ
     * (С€Р°Рі 16РњР‘), С‡С‚РѕР±С‹ Р’РЎР• SEC-Р±СѓС„РµСЂС‹ (fwsec/v67/ucode/bl/wprmeta)
     * СЂР°Р·РјРµСЃС‚РёР»РёСЃСЊ РІС‹С€Рµ 4Р“Р‘. РќР° Р·Р°Р»РѕС‡РµРЅРЅРѕР№ РєР°СЂС‚Рµ Р±РѕС‚РµСЂ СЃР°Рј С‡РёС‚Р°РµС‚
     * WPR meta/V67 РёР· sysmem вЂ” РёР· <4Р“Р‘ С‡С‚РµРЅРёРµ Р±Р»РѕРєРёСЂРѕРІР°РЅРѕ (exit 0x91)! */
    EFI_STATUS st;
    UINTN i;
    for (i = 0; i < 12; i++) {
        *Phys = cmp90_next_high_slot + i * 0x1000000ULL;
        st = uefi_call_wrapper(BS->AllocatePages, 4, AllocateAddress,
                               EfiReservedMemoryType, Pages, Phys);
        if (!EFI_ERROR(st)) {
            cmp90_next_high_slot = *Phys + ((UINT64)Pages << 12) + 0x1000000ULL;
            Print(L"alloc_high: OK @0x%lx (%d pages)\n", *Phys, (UINT32)Pages);
            return EFI_SUCCESS;
        }
    }
    {
        static const UINT64 cand[] = {
            0x1A0000000ULL, 0x1C0000000ULL, 0x1E0000000ULL,
        };
        for (i = 0; i < sizeof(cand)/sizeof(cand[0]); i++) {
            *Phys = cand[i];
            if (!EFI_ERROR(uefi_call_wrapper(BS->AllocatePages, 4, AllocateAddress,
                                             EfiReservedMemoryType, Pages, Phys))) {
                Print(L"alloc_high: OK (static) @0x%lx\n", *Phys);
                return EFI_SUCCESS;
            }
        }
    }
    Print(L"alloc_high: above 4GB failed - falling back below 4GB\n");
    return alloc_below_4g(Pages, Phys);
}

/* Р’РєР»СЋС‡РёС‚СЊ MEM_EN + BUS_MASTER РІ command-СЂРµРіРёСЃС‚СЂРµ GPU.
 * РЈ СѓСЃС‚СЂРѕР№СЃС‚РІР° Р±РµР· UEFI-РґСЂР°Р№РІРµСЂР° (РЅРµС‚ GOP) РїСЂРѕС€РёРІРєР° РјРѕР¶РµС‚ РѕСЃС‚Р°РІРёС‚СЊ
 * command=0 в†’ РІСЃРµ MMIO-С‡С‚РµРЅРёСЏ BAR0 РІРѕР·РІСЂР°С‰Р°СЋС‚ 0xFFFFFFFF. */
static void
enable_mem_decode(void)
{
    UINT32 cmd = cfg_read32(0x04);
    Print(L"cfg 0x04 (command) before= 0x%08x\n", cmd);
    cfg_write32(0x04, cmd | 0x6);   /* bit1=Memory Space, bit2=Bus Master */
    cmd = cfg_read32(0x04);
    Print(L"cfg 0x04 (command) after = 0x%08x\n", cmd);
}

/* ==== Quick state snapshot + "already unlocked" check ==== */
static void
dump_regs(const CHAR16 *Tag)
{
    Print(L"%s: PLM=0x%08x SS0=0x%08x SS1=0x%08x GFW=0x%08x WPR2lo=0x%08x\n",
        Tag,
        mmio_read32(REG_FEAT_OVR_PLM),
        mmio_read32(REG_FEAT_OVR_SM_SPD),
        mmio_read32(REG_FEAT_OVR_SM_SPD_1),
        mmio_read32(REG_GFW_BOOT_OK),
        mmio_read32(REG_PFB_MMU_WPR2_LO));
}

static BOOLEAN
is_unlocked(void)
{
    return (mmio_read32(REG_FEAT_OVR_SM_SPD) == VAL_SS0_UNLOCKED &&
            mmio_read32(REG_FEAT_OVR_SM_SPD_1) == VAL_SS1_UNLOCKED);
}

/* ==== Read-only diagnostics dump (dev builds pause between sections) ====
 * Never touches file protocols here (they hang some AMI firmwares);
 * RELEASE_BUILD/EFI_AUTOTEST compile out the key waits:
 * Р‘Р•Р— С„Р°Р№Р»РѕРІРѕРіРѕ РїСЂРѕС‚РѕРєРѕР»Р° (РІРёСЃРёС‚ РЅР° Р»СЋР±С‹С… РїСЂРѕС€РёРІРєР°С… СЃ СЌС‚РѕР№ С„Р»РµС€РєРѕР№).
 * РўРѕР»СЊРєРѕ С‡С‚РµРЅРёСЏ, РїРѕСЌС‚Р°РїРЅРѕ; РјРµР¶РґСѓ СЃРµРєС†РёСЏРјРё вЂ” РѕР¶РёРґР°РЅРёРµ РєР»Р°РІРёС€Рё. */
static void
pause_screen(EFI_SYSTEM_TABLE *ST)
{
#if defined(EFI_AUTOTEST) || defined(RELEASE_BUILD)
    Print(L"[pauses disabled]\n");
#else
    Print(L"\n[Enter] - continue...\n");
    uefi_call_wrapper(ST->ConIn->Reset, 2, ST->ConIn, FALSE);
    WaitForSingleEvent(ST->ConIn->WaitForKey, 0);
    uefi_call_wrapper(ST->ConIn->Reset, 2, ST->ConIn, FALSE);
#endif
}

static void
diag_one(const CHAR16 *name, UINT32 addr)
{
    UINT32 v;
    Print(L"rd %s (0x%08x)...", name, addr);
    v = mmio_read32(addr);
    Print(L" = 0x%08x\n", v);
}

static void
diag_regs(EFI_SYSTEM_TABLE *ST)
{
    Print(L"\n--- DIAG v2.10 SEC2 ---\n");
    diag_one(L"SEC2_MBOX0", 0x840040);
    diag_one(L"SEC2_MBOX1", 0x840044);
    diag_one(L"SEC2_IRQSTAT", 0x840008);
    diag_one(L"SEC2_DEBUGINFO", 0x840094);
    diag_one(L"SEC2_CPUCTL", 0x840100);
    diag_one(L"SEC2_DMACTL", 0x84010c);
    diag_one(L"SEC2_DMATRFCMD", 0x840118);
    diag_one(L"SEC2_ENGINE", 0x8403c0);
    diag_one(L"SEC2_FBIF_CTL", 0x840624);
    pause_screen(ST);

    Print(L"--- DIAG v2.10 GSP (read-only) ---\n");
    diag_one(L"GSP_MBOX0", 0x110040);
    diag_one(L"GSP_MBOX1", 0x110044);
    diag_one(L"GSP_CPUCTL", 0x110100);
    diag_one(L"GSP_ENGINE", 0x1103c0);
    diag_one(L"PGSP_MAILBOX", 0x110804);
    diag_one(L"GSP_0x110c38", 0x110c38);
    diag_one(L"GSP_0x110c3c", 0x110c3c);
    diag_one(L"PTIMER0", 0x9400);
    diag_one(L"PLM", REG_FEAT_OVR_PLM);
    diag_one(L"SS0", REG_FEAT_OVR_SM_SPD);
    diag_one(L"SS1", REG_FEAT_OVR_SM_SPD_1);
    diag_one(L"GFW", REG_GFW_BOOT_OK);
    Print(L"--- DIAG v2.10 DONE ---\n");
    pause_screen(ST);
}

static BOOLEAN cmp90_eqi(const CHAR16 *a, const CHAR16 *b);

#ifdef ENDGAME_WARMRESET
/* v2.90-WR: РЅР°Р№С‚Рё Boot#### СЃ РѕРїРёСЃР°РЅРёРµРј "Windows Boot Manager" Рё РІС‹СЃС‚Р°РІРёС‚СЊ
 * BootNext. TRUE = РїРµСЂРµРјРµРЅРЅР°СЏ Р·Р°РїРёСЃР°РЅР° (РґР°Р»РµРµ ResetSystem Warm). */
static BOOLEAN set_bootnext_windows(void)
{
    static EFI_GUID gvGuid = EFI_GLOBAL_VARIABLE;
    UINT16 opt;

    Print(L"v2.90-WR: scanning Boot#### (Windows Boot Manager)...\n");
    for (opt = 0; opt < 0xFFFF; opt++) {
        CHAR16 name[12];
        static UINT8 buf[2048];
        UINTN sz = sizeof(buf);
        UINT32 attr = 0;
        EFI_STATUS st;

        UnicodeSPrint(name, sizeof(name), L"Boot%04X", opt);
        st = uefi_call_wrapper(RT->GetVariable, 5, name, &gvGuid,
                               &attr, &sz, buf);
        /* v2.99o: РїСЂРѕРіСЂРµСЃСЃ РєР°Р¶РґС‹Рµ 256 СЃР»РѕС‚РѕРІ вЂ” РІРёРґРЅРѕ, РіРґРµ Р·Р°СЃС‚СЂСЏР»Рё */
        if ((opt & 0xFF) == 0)
            Print(L"v2.90-WR: scan %04X...\n", opt);
        if (EFI_ERROR(st) || sz < 6) continue;
        {
            /* EFI_LOAD_OPTION: u32 Attributes, u16 FilePathListLength,
             * Description (CHAR16, NUL-С‚РµСЂРјРёРЅРёСЂРѕРІР°РЅРЅР°СЏ) */
            CHAR16 *desc = (CHAR16 *)(buf + 6);
            if (cmp90_eqi(desc, L"Windows Boot Manager")) {
                Print(L"v2.90-WR: found Boot%04X, writing BootNext...\n", opt);
                st = uefi_call_wrapper(RT->SetVariable, 6, L"BootNext", &gvGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS |
                    EFI_VARIABLE_RUNTIME_ACCESS, 2, &opt);
                Print(L"v2.90-WR: Boot%04X = Windows Boot Manager; BootNext: %r\n",
                      opt, st);
                return !EFI_ERROR(st);
            }
        }
    }
    Print(L"v2.90-WR: Boot#### with Windows Boot Manager not found\n");
    return FALSE;
}
#endif

/* ==== GPU wall-clock (PTIMER) ====
 * PLM anti-replay validation needs sane GPU time: seed PTIMER from RTC
 * (constant fallback) BEFORE touching any protected register. */
static void
set_gpu_time(void)
{
    EFI_TIME t;
    UINT64 ns;
    BOOLEAN bOk = FALSE;

    if (uefi_call_wrapper(ST->RuntimeServices->GetTime, 2, &t, NULL) == EFI_SUCCESS &&
        t.Year >= 2015 && t.Year < 2100)
    {
        Print(L"time: RTC %d-%02d-%02d %02d:%02d:%02d\n",
              t.Year, t.Month, t.Day, t.Hour, t.Minute, t.Second);
        bOk = TRUE;
    }
    else
    {
        /* RTC РјС‘СЂС‚РІ/РЅРµ Р·Р°РґР°РЅ РІ EFI-РєРѕРЅС‚РµРєСЃС‚Рµ в†’ РєРѕРЅСЃС‚Р°РЅС‚Р° 2026-08-19 00:00 UTC */
        Print(L"time: GetTime unavailable/garbage - constant 2026-08-19\n");
        t.Year = 2026; t.Month = 8; t.Day = 19;
        t.Hour = 0; t.Minute = 0; t.Second = 0;
    }

    if (bOk) {
        /* EFI_TIME в†’ unix ns (РїСЂРёРјРµСЂРЅРѕРµ: Р±РµР· РІРёСЃРѕРєРѕСЃРЅС‹С… РїРѕРїСЂР°РІРѕРє вЂ” РґРѕСЃС‚Р°С‚РѕС‡РЅРѕ) */
        UINTN days = 0;
        static const UINTN mdays[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
        UINTN y, m;
        for (y = 1970; y < t.Year; y++)
            days += 365 + (((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0));
        for (m = 0; m < t.Month - 1; m++)
            days += mdays[m];
        if (t.Month > 2 && (((t.Year % 4 == 0) && (t.Year % 100 != 0)) || (t.Year % 400 == 0)))
            days++;
        ns = ((UINT64)days * 86400ULL + (UINT64)t.Hour * 3600ULL +
              (UINT64)t.Minute * 60ULL + t.Second) * 1000000000ULL;
    } else {
        ns = 1787011200000000000ULL;  /* 2026-08-19 00:00:00 UTC РІ РЅР°РЅРѕСЃРµРєСѓРЅРґР°С… */
    }
    mmio_write32(NV_PTIMER_TIME_1, (UINT32)(ns >> 32));
    mmio_write32(NV_PTIMER_TIME_0, (UINT32)(ns & 0xFFFFFFFF));
    Print(L"time: GPU time set (ns>>32=0x%08x)\n", (UINT32)(ns >> 32));
}

/* ==== Falcon DMA engine primitives (SEC2) ====
 * 256-byte block transfers through DMATRF registers; wait helpers poll
 * the FULL/IDLE bits of DMATRFCMD. */
static void
falcon_dma_wait_not_full(void)
{
    UINTN i;
    for (i = 0; i < 1000000; i++) {
        if (!(mmio_read32(SEC2_DMATRFCMD) & 0x1))  /* FULL bit 0 */
            return;
    }
}

static void
falcon_dma_wait_idle(void)
{
    UINTN i;
    for (i = 0; i < 1000000; i++) {
        if (mmio_read32(SEC2_DMATRFCMD) & 0x2)  /* IDLE bit 1 */
            return;
    }
}

/* ==== Post-reset scrub wait (driver-equivalent, MANDATORY) ====
 * Mirrors kflcnPreResetWait/kflcnWaitForScrubbingToFinish: after an
 * ENGINE reset the Falcon scrubs IMEM/DMEM with DEAD5EC* patterns;
 * DMA issued during scrubbing races the scrubber and gets erased
 * ("DEAD5EC1 everywhere", halts). Wait for DMACTL[2:1]==0 && HWCFG2[12]==0:
 * Р”СЂР°Р№РІРµСЂ: kflcnPreResetWait_GA102 (HWCFG2.RESET_READY РґРѕ СЃР±СЂРѕСЃР°) +
 * kflcnWaitForResetToFinish_GA102 + _kflcnWaitForScrubbingToFinish
 * (DMACTL[2:1]=IMEM/DMEM СЃРєСЂР°Р±Р±РёРЅРі РёРґС‘С‚, HWCFG2[12]=MEM_SCRUBBING РёРґС‘С‚;
 * 0 = РіРѕС‚РѕРІРѕ). РџРѕСЃР»Рµ СЃР±СЂРѕСЃР° Р¤Р°Р»РєРѕРЅ Р—РђР§РР©РђР•Рў IMEM/DMEM РїР°С‚С‚РµСЂРЅРѕРј DEAD5EC* вЂ”
 * Р±РµР· РѕР¶РёРґР°РЅРёСЏ DMA-Р·Р°РїРёСЃРё СЃРѕСЂРµРІРЅСѓСЋС‚СЃСЏ СЃРѕ СЃРєСЂР°Р±Р±РµСЂРѕРј Рё СЃС‚РёСЂР°СЋС‚СЃСЏ!
 * РРјРµРЅРЅРѕ СЌС‚Рѕ РґР°РІР°Р»Рѕ В«DEAD5EC1 РІРµР·РґРµВ», В«SEC=1 DMA РЅРµ РґРѕСЃС‚Р°РІР»СЏРµС‚В» Рё halt'С‹. */
#define SEC2_HWCFG2             (NV_PSEC_BASE + 0x0F4)
#define GSP_HWCFG2              (GSP_BASE  + 0x0F4)
static BOOLEAN
falcon_wait_scrub_done(UINT32 dmactlReg, UINT32 hwcfg2Reg, const CHAR16 *tag)
{
    UINTN i;
    UINT32 dct = 0xFFFFFFFF, hcfg = 0xFFFFFFFF;
    for (i = 0; i < 30000; i++) {                 /* РґРѕ ~3СЃ */
        dct = mmio_read32(dmactlReg);
        if ((dct & 0x6) == 0) {                   /* IMEM[2]+DMEM[1] СЃРєСЂР°Р± Р·Р°РІРµСЂС€С‘РЅ */
            hcfg = mmio_read32(hwcfg2Reg);
            if (!(hcfg & (1 << 12)))              /* HWCFG2.MEM_SCRUBBING РіРѕС‚РѕРІ */
                return TRUE;
        }
        uefi_call_wrapper(BS->Stall, 1, 100);
    }
    Print(L"%s: scrub-wait TIMEOUT dmactl=0x%08x hwcfg2=0x%08x\n", tag, dct, hcfg);
    return FALSE;
}

/* Р¶РґР°С‚СЊ RESET_READY (HWCFG2[31]) Р”Рћ СЃР±СЂРѕСЃР° вЂ” РєР°Рє kflcnPreResetWait_GA102 */
static void
falcon_wait_reset_ready(UINT32 hwcfg2Reg)
{
    UINTN i;
    for (i = 0; i < 10000; i++) {
        if (mmio_read32(hwcfg2Reg) & (1u << 31))
            return;
        uefi_call_wrapper(BS->Stall, 1, 100);
    }
}

static void
falcon_dma_transfer(UINT32 dest, UINT32 memOff, UINT64 srcPhys, UINT32 size, UINT32 dmaCmd)
{
    UINT32 bytesXfered = 0;

    falcon_dma_wait_not_full();
    mmio_write32(SEC2_DMATRFBASE, (UINT32)(srcPhys >> 8));
    mmio_write32(SEC2_DMATRFBASE1, (UINT32)((srcPhys >> 8) >> 32) & 0x1FF);

    while (bytesXfered < size) {
        falcon_dma_wait_not_full();
        mmio_write32(SEC2_DMATRFMOFFS, dest);
        mmio_write32(SEC2_DMATRFFBOFFS, memOff);
        mmio_write32(SEC2_DMATRFCMD, dmaCmd);
        bytesXfered += FLCN_BLK_ALIGNMENT;
        dest       += FLCN_BLK_ALIGNMENT;
        memOff     += FLCN_BLK_ALIGNMENT;
    }
    falcon_dma_wait_idle();
}

/* ==== Kill GFW вЂ” the GPU-firmware instance booted by VBIOS at POST ====
 * kgspResetHw_TU102 replica: ENGINE._RESET=TRUE -> reads -> FALSE.
 * While GFW lives, SEC2 answers 0xBADF5620 (priv lockdown); the driver
 * kills it right before the booter load:
 * kgspResetHw_TU102: NV_PGSP_FALCON_ENGINE._RESET=TRUE в†’ С‡С‚РµРЅРёСЏ в†’ FALSE.
 * Р–РёРІРѕР№ GFW (Р·Р°РіСЂСѓР¶РµРЅРЅС‹Р№ VBIOS РїСЂРё POST) РґРµСЂР¶РёС‚ SEC2 РІ priv-lock
 * (0xBADF5620 РЅР° CPUCTL/DMATRF/FBIF). Р”СЂР°Р№РІРµСЂ СѓР±РёРІР°РµС‚ РµРіРѕ РґРѕ booter load. */
static void
gsp_engine_reset(void)
{
    UINTN i;

    Print(L"gsp: ENGINE reset (0x1103C0) - killing GFW from POST...\n");
    mmio_write32(GSP_ENGINE, NV_PFALCON_FALCON_ENGINE_RESET_TRUE);
    for (i = 0; i < 16; i++) mmio_read32(GSP_ENGINE);
    mmio_write32(GSP_ENGINE, 0);
    for (i = 0; i < 16; i++) mmio_read32(GSP_ENGINE);
}

/* ==== v66/v68: 40HX (TU106) еЋџз”џ FWSEC HS-boot on GSP в†’ FRTS в†’ WPR2 up ====
 * еЇ№з…§driver s_prepareForFwsec_TU102 + kgspExecuteFwsec (frts_tu102.c):
 *  GSP kflcnReset в†’ patch data(iface@0xe0 в†’ DMEMMAPPER@0x360 в†’ cmd_in@0x3b0,
 *  init_cmd=0x15) в†’ portload IMEM NS(0x400)+SEC(0x9600@0x400, TU102 иЇ­д№‰) в†’
 *  BROM(PARAADDR= sig DMEM еќЂ) в†’ BOOTVEC=0 в†’ STARTCPU в†’ poll WPR2.
 * v70: loadж”№ WITH_LOADER вЂ” FWSEC жЇ WITH_LOADER ећ‹ ucode (driver
 * kernel_gsp_fwsec.c:741 bootType=WITH_LOADER), secure code еї…йЎ»з”± generic
 * falcon BL (bindata sec2_bl_gp10x, 768B) д»Ћ host memory DMA ж‹‰иї› secure IMEM.
 * v68/v69 portе†™ NS+SEC (DIRECT иЇ­д№‰) дёЋ v66/v67 DMA SEC=1 ењЁ TU106 дёЉ
 * secure IMEM е…Ё scrub иў«е®ћжњєиЇЃдјЄ вЂ” host ж—  secure е†™permission, BL жњ‰.
 * 40HX FWSEC sig positionеЃ‡и®ѕ data@0x10 (prod зњџеЂј/dbg 0xff padding; 0x180=RSA3K). */
static BOOLEAN
fwsec_boot_gsp_50hx(UINT64 fwsecPhys)
{
    UINTN i;
    UINT32 data;
    UINT8 *blob = (UINT8 *)(UINTN)fwsecPhys;
    UINT8 *dmem = blob + FW50_DATA_OFF;
    UINT32 *mapper;
    UINT32 *c;
    UINT32 blBootVec = GSP_BL_TU102_START_TAG << 8;  /* updated per real IMEM size */

    Print(L"\n--- v66: 40HX FWSEC HS-boot on GSP (blob 0x9a00+0x3f0) ---\n");

    /* 1. kflcnReset(GSP): ENGINE reset в†’ BCR=FALCON(0x0) в†’ RM=chipId0(40HX=
     *    0x162000A1). IRQMSET=0 еђЊ E1 BL load.
     *    Turing ж— жѕејЏ core switch (kflcnSwitchToFalcon_TU102 д»…иЅЇstatus),
     *    reset еђЋеЌі FALCON mode; BCR 1=RISCV жЇ GA102 иЇ­д№‰ вЂ” TU102 driverењЁ
     *    FWSEC loadе‰ЌдёЌе€‡ж ё, ж•…е†™ 0x0 (FALCON). иЇ»е›ћжЃ’ 0x0 е±ћж­Јеёё. */
    Print(L"fwsec50: kflcnReset(GSP)...\n");
    mmio_write32(0x110080, 0x0);          /* IRQMSET=0 (E1 trace) */
    falcon_wait_reset_ready(GSP_HWCFG2);
    mmio_write32(GSP_ENGINE, 0x1);
    for (i = 0; i < 16; i++) mmio_read32(GSP_ENGINE);
    mmio_write32(GSP_ENGINE, 0x0);
    for (i = 0; i < 16; i++) mmio_read32(GSP_ENGINE);
    falcon_wait_scrub_done(GSP_DMACTL, GSP_HWCFG2, L"gsp40-reset");
    uefi_call_wrapper(BS->Stall, 1, 50000);
    mmio_write32(GSP_BCR, 0x0);           /* CORE_SELECT=FALCON (TU102) */
    for (i = 0; i < 16; i++) mmio_read32(GSP_BCR);
    mmio_write32(GSP_RM, 0x162000A1);          /* chipId0 50HX (TU102) */
    for (i = 0; i < 16; i++) mmio_read32(GSP_RM);
    Print(L"fwsec50: GSP reset: cpuctl=0x%x bcr=0x%x hwcfg2=0x%08x\n",
          mmio_read32(GSP_CPUCTL), mmio_read32(GSP_BCR),
          mmio_read32(GSP_HWCFG2));
    if ((mmio_read32(GSP_CPUCTL) & 0xBADF0000u) == 0xBADF0000u) {
        Print(L"fwsec50: GSP locked (0xBADF) вЂ” abort\n");
        return FALSE;
    }

    /* 2. patch data: mapper.init_cmd=FRTS(0x15), cmd_in = readVbiosDesc +
     *    frtsRegionDesc(40HX 8GB frtsOffset) вЂ” еђЊdriver s_vbiosPatchInterfaceData */
    mapper = (UINT32 *)(dmem + FW50_MAPPER_OFF);
    c = (UINT32 *)(dmem + FW50_CMDIN_OFF);
    Print(L"fwsec50: data iface@0x%x hdr={%d,%d,%d,%d} mapper@0x%x "
          L"sig=0x%08x ver=%d cmd_in_off=0x%x size=0x%x\n",
          FW50_IFACE_OFF, dmem[FW50_IFACE_OFF], dmem[FW50_IFACE_OFF+1],
          dmem[FW50_IFACE_OFF+2], dmem[FW50_IFACE_OFF+3],
          FW50_MAPPER_OFF, mapper[0],
          (UINT16)((mapper[0]>>16) & 0xFFFF),
          mapper[2], mapper[3]);
    /* и‹Ґе®ћжµ‹ mapper layoutoffsetдёЋconstantдёЌз¬¦пј€mapper[2]=cmd_in_off йќћ 0x3b0пј‰пјЊ
     * е€™жЊ‰ mapper и‡Єиї°зљ„ cmd_in_buffer_offset й‡Ќе®љbitпј€driverејЏпј‰ */
    if (mapper[2] < FW50_DMEM_SIZE && mapper[2] != FW50_CMDIN_OFF) {
        Print(L"fwsec50: mapper.cmd_in_off=0x%x (!=0x3b0) вЂ” з”Ё mapper еЂј\n",
              mapper[2]);
    }
    /* readVbiosDesc (24B): ver=1 size=24 gfwOff=0 gfwSize=0 flags=2 */
    c[0] = 1; c[1] = 24;
    c[2] = 0; c[3] = 0;
    c[4] = 0; c[5] = 2;
    /* frtsRegionDesc (20B): ver=1 size=20 off4k=frts>>12 size=0x100 media=2 */
    c[6] = 1; c[7] = 20;
    c[8] = (UINT32)(g_frtsOffset >> 12);
    c[9] = 0x100;
    c[10] = 2;
    mapper[11] = FWSEC_CMD_FRTS;           /* init_cmd = 0x15 (FRTS) */
    __asm__ volatile("wbinvd" ::: "memory");
    Print(L"fwsec50: mapper.init_cmd=0x%x frts4k=0x%x (frts=0x%llx)\n",
          mapper[11], c[8], g_frtsOffset);

    /* 3. kflcnDisableCtxReq + TRANSCFG (host DMA е€° falcon йњЂи¦Ѓ):
     *    v70 BL з”Ё ctxDma=4 (PHYS_SYS_NCOH, BL firmwareе›єе®љ) в†’ TRANSCFG(4).
     *    0x5 = COHERENT_SYSMEM(1) | MEM_TYPE_PHYSICAL(bit2) вЂ” еђЊdriver
     *    s_setupLoaderAperture(ADDR_SYSMEM+CACHED); v66 DMA з”ЁеђЊеЂјverify
     *    еЏЇ DMA иЇ» >4GB host memory (fwsecPhys=0x11982c000). */
    data = mmio_read32(GSP_FBIF_CTL);
    data |= (1 << 7);
    mmio_write32(GSP_FBIF_CTL, data);
    mmio_write32(GSP_DMACTL, 0);
    /* v1.52: driver writes TARGET=COHERENT_SYSMEM(5) | MEM_TYPE=PHYSICAL
     * (bit4) = 0x15 (s_setupLoaderAperture). The bare 0x5 left MEM_TYPE
     * virtual and the BL never completed its DMA on the live card. */
    mmio_write32(GSP_FBIF_TRANSCFG0, 0x15);
    mmio_write32(GSP_FBIF_TRANSCFG4, 0x15);
    Print(L"fwsec50: FBIF_CTL=0x%08x TRANSCFG4=0x%08x (want 0x15) DMACTL=%x\n",
          mmio_read32(GSP_FBIF_CTL), mmio_read32(GSP_FBIF_TRANSCFG4),
          mmio_read32(GSP_DMACTL));

    /* 4. v70 WITH_LOADER вЂ” TU102 FWSEC жќѓеЁЃload (kernel_gsp_fwsec.c:741
     *    bootType=WITH_LOADER; s_setupLoader + s_prepareHsFalconWithLoader):
     *    FWSEC code/data з•™ењЁ host memory, з”± generic falcon BL (768B, ns) ењЁ
     *    secure contextй‡Њ DMA ж‹‰иї› IMEM вЂ” host з›ґе†™ secure IMEM (v66-v69 port
     *    SECURE / DMA SEC=1) е…Ё scrub иў«е®ћжњєиЇЃдјЄ, ж­¤и·ЇдёЌе†Ќиµ°.
     *    (a) BL DMEM DESC (RM_FLCN_BL_DMEM_DESC, 0x54B, 4B-align) в†’ DMEM 0x0
     *    (b) generic BL code (0x200B) в†’ GSP IMEM йЎ¶ (s_setupLoader е…¬ејЏ),
     *        tag=blStartTag(0xfd), BOOTVEC=0xfd00
     *    (c) STARTCPU: BL DMA code(ns@0в†’IMEM0, sec@0x400в†’secure IMEM) +
     *        dataв†’DMEM0, и·і codeEntryPoint=0 в†’ FWSEC FRTS в†’ WPR2 up. */
    {
        UINT8  desc[BL_DESC_SIZE];          /* е…Ё 0 = reserved/sig/argc/argv=0 */
        UINT32 *d = (UINT32 *)desc;
        UINT32 imemSizeBlk, imemDstBlk, blDstAddr, v;
        UINT32 codePaLo = (UINT32)(fwsecPhys & 0xFFFFFFFF);
        UINT32 codePaHi = (UINT32)(fwsecPhys >> 32);
        UINT64 dataPhys = fwsecPhys + FW50_DATA_OFF;

        for (i = 0; i < BL_DESC_SIZE / 4; i++) d[i] = 0;
        d[BL_DESC_CTXDMA / 4]     = 4;      /* ctxDma (BL з”Ё TRANSCFG index 4) */
        d[BL_DESC_CODEDMA_LO / 4] = codePaLo;
        d[BL_DESC_CODEDMA_HI / 4] = codePaHi;
        d[BL_DESC_NSOFF / 4]      = 0;      /* imemNsPa (desc: nonSecureCodeOff) */
        d[BL_DESC_NSSIZE / 4]     = FW50_NS_SIZE;
        d[BL_DESC_SECOFF / 4]     = FW50_SEC_BASE;   /* imemSecPa */
        d[BL_DESC_SECSIZE / 4]    = FW50_SEC_SIZE;
        d[BL_DESC_ENTRY / 4]      = 0;      /* codeEntryPoint (IMEM 0) */
        d[BL_DESC_DATADMA_LO / 4] = (UINT32)(dataPhys & 0xFFFFFFFF);
        d[BL_DESC_DATADMA_HI / 4] = (UINT32)(dataPhys >> 32);
        d[BL_DESC_DATASIZE / 4]   = FW50_DMEM_SIZE;
        Print(L"fwsec50: BL DESC ctxDma=4 code=0x%llx(ns0x%x@0+sec0x%x@0x400)"
              L" data=0x%llx(0x%x)\n",
              fwsecPhys, FW50_NS_SIZE, FW50_SEC_SIZE, dataPhys, FW50_DMEM_SIZE);

        /* (a) BL DMEM DESC в†’ DMEM 0x0 (AINCW portе†™) */
        mmio_write32(GSP_BASE + 0x1C0, (BL_DESC_DMEM_LOAD_OFF) | (1u << 24));
        for (i = 0; i < BL_DESC_SIZE / 4; i++)
            mmio_write32(GSP_BASE + 0x1C4, d[i]);
        __asm__ volatile("wbinvd" ::: "memory");
        mmio_write32(GSP_BASE + 0x1C0, 0);

        /* (b) generic BL code в†’ IMEM йЎ¶. driver s_setupLoader е…¬ејЏ:
         *     imemSizeBlk = HWCFG.IMEM_SIZE[8:0] (GSP IMEM block ж•°, 256B/blk)
         *     imemDstBlk  = imemSizeBlk - blCodeSize/256; load @imemDstBlk<<8
         *     tag = blStartTag иµ· (0xfd), BOOTVEC = 0xfd00 (BL firmwarecompileжњџ). */
        imemSizeBlk = mmio_read32(GSP_HWCFG) & 0x1FF;
        imemDstBlk  = imemSizeBlk - (GSP_BL_TU102_CODE_SIZE / 256);
        blDstAddr   = imemDstBlk << 8;
        Print(L"fwsec50: BL load IMEM top: hwcfg.IMEM_SIZE=%d blk "
              L"dst=0x%x (BOOTVEC=0x%x)%s\n",
              imemSizeBlk, blDstAddr, (UINT32)(GSP_BL_TU102_START_TAG << 8),
              (blDstAddr == (GSP_BL_TU102_START_TAG << 8)) ? L"" :
              L"  <== WARN dst!=0xfd00");
        mmio_write32(GSP_BASE + 0x180, blDstAddr | (1u << 24)); /* IMEMC0 AINCW */
        {
            /* v1.51: driver-faithful semantics (kernel_gsp_falcon_tu102.c
             * s_setupLoader): BL is written at IMEM top (imemDst) but tagged
             * and started at its LINK address blStartTag<<8 (bindata
             * RM_FLCN_BL_DESC: blStartTag=0xfd, blCodeSize=0x200). */
            UINT32 tag = GSP_BL_TU102_START_TAG;
            blBootVec = GSP_BL_TU102_START_TAG << 8;
            for (i = 0; i < GSP_BL_TU102_CODE_SIZE / 4; i++) {
                if ((i & 63u) == 0u) {
                    mmio_write32(GSP_BASE + 0x188, tag);   /* IMEMT0 */
                    tag++;
                }
                mmio_write32(GSP_BASE + 0x184,
                             *(UINT32 *)(UINTN)((UINTN)gsp_bl_tu102 + i * 4));
            }
        }
        __asm__ volatile("wbinvd" ::: "memory");
        mmio_write32(GSP_BASE + 0x180, 0);

        /* (c) readback: BL[0] иђЅbit + desc.ctxDma иђЅbit */
        mmio_write32(GSP_BASE + 0x180, blDstAddr);
        v = mmio_read32(GSP_BASE + 0x184);
        Print(L"fwsec50: rb IMEM[0x%x]=0x%08x (exp BL[0]=0x%08x)%s\n",
              blDstAddr, v, *(UINT32 *)(UINTN)gsp_bl_tu102,
              (v == *(UINT32 *)(UINTN)gsp_bl_tu102) ? L"  <== OK" :
              L"  <== MISMATCH");
        mmio_write32(GSP_BASE + 0x1C0, BL_DESC_CTXDMA);
        Print(L"fwsec50: rb DMEM[0x20]=0x%08x (exp ctxDma 0x4)%s\n",
              mmio_read32(GSP_BASE + 0x1C4),
              (mmio_read32(GSP_BASE + 0x1C4) == 4) ? L"" : L"  <== MISMATCH");
        mmio_write32(GSP_BASE + 0x1C0, 0);
    }

    /* 5. BOOTVEC = blStartTag<<8 (BL и‡Єе®љbit) + STARTCPU.
     *    ж—  BROM params (WITH_LOADER ж—  PARAADDR/ENGIDMASK/ucodeId иЇ­д№‰ вЂ”
     *    kgspExecuteHsFalcon_TU102 д»… prepare+mailbox+start). */
    mmio_write32(GSP_BOOTVEC, blBootVec);
    __asm__ volatile("wbinvd" ::: "memory");
    /* v1.53: enable the execution trace ring before start (same recipe the
     * port uses for the SEC2 RISC-V booter) and probe whether a CPUCTL
     * write sticks at all. */
    mmio_write32(GSP_FALCON2_BASE + 0x400, 0x10B0FF00);
    mmio_write32(GSP_CPUCTL, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);
    Print(L"fwsec50: STARTCPU (BL@0x%x -> DMA FWSEC), poll WPR2 up 5s...\n",
          blBootVec);

    /* v1.51 diagnostics: did the start request stick at all? */
    Print(L"fwsec50: post-STARTCPU cpuctl=0x%08x hwcfg=0x%08x hwcfg2=0x%08x irqstat=0x%08x irqmask=0x%08x dbg=0x%08x mbox0=0x%08x mbox1=0x%08x\n",
          mmio_read32(GSP_CPUCTL), mmio_read32(GSP_HWCFG),
          mmio_read32(GSP_HWCFG2), mmio_read32(GSP_BASE + 0x008),
          mmio_read32(GSP_BASE + 0x140), mmio_read32(GSP_BASE + 0x094),
          mmio_read32(GSP_MAILBOX0), mmio_read32(GSP_MAILBOX1));
    {   /* v1.53: execution trace ring (rdidx/wtidx at FALCON2+0x404/+0x408) */
        UINT32 rdidx = mmio_read32(GSP_FALCON2_BASE + 0x404) & 0xFF;
        UINT32 wtidx = mmio_read32(GSP_FALCON2_BASE + 0x408) & 0xFF;
        INT32 ti;
        Print(L"fwsec50: trace rdidx=0x%x wtidx=0x%x\n", rdidx, wtidx);
        for (ti = 0; ti < 8; ti++) {
            UINT32 ent;
            mmio_write32(GSP_FALCON2_BASE + 0x404, (UINT32)(((rdidx - ti - 1) & 0xFF)));
            ent = mmio_read32(GSP_FALCON2_BASE + 0x40C);
            Print(L"fwsec50: trace[-%d] ent=0x%08x\n", ti + 1, ent);
        }
    }
    {   /* v1.52: per-word desc readback with explicit DMEMC offset each
         * word (the port has no auto-increment-read) */
        UINT32 k;
        Print(L"fwsec50: desc rb:");
        for (k = 0; k < 0x54; k += 4) {
            mmio_write32(GSP_BASE + 0x1C0, k);
            Print(L" %08x", mmio_read32(GSP_BASE + 0x1C4));
        }
        Print(L"\n");
    }

    /* 7. poll WPR2 в†’ FRTS succeededе€™ upпј›иЇ» GSP cpu/dbg/scratch е€¤failedеЋџе›  */
    for (i = 0; i < 5000; i++) {
        UINT32 lo = mmio_read32(REG_PFB_MMU_WPR2_LO);
        UINT32 hi = mmio_read32(REG_PFB_MMU_WPR2_HI);
        if ((lo & 0xFFFFFFF0u) == g_wpr2LoUp &&
            (hi & 0xFFFFFFF0u) == g_wpr2HiUp) {
            Print(L"fwsec50: *** WPR2 UP lo=0x%08x hi=0x%08x after %dms ***\n",
                  lo, hi, (INTN)i);
            return TRUE;
        }
        if ((i % 500) == 0) {
            UINT32 vIM, vD;
            /* BL DMA succeededзљ„е€¤жЌ®: IMEM[0]=FWSEC ns code[0], DMEM[0x10]=data sig */
            mmio_write32(GSP_BASE + 0x180, 0);
            vIM = mmio_read32(GSP_BASE + 0x184);
            mmio_write32(GSP_BASE + 0x1C0, 0x10);
            vD  = mmio_read32(GSP_BASE + 0x1C4);
            mmio_write32(GSP_BASE + 0x1C0, 0);
            mmio_write32(GSP_BASE + 0x180, 0);
            Print(L"fwsec50: t=%dms wpr2lo=0x%08x wpr2hi=0x%08x gspcpu=0x%x "
                  L"dbg=0x%x mbox0=0x%x IMEM[0]=0x%08x(exp 0x%08x) "
                  L"DMEM[0x10]=0x%08x(exp 0x%08x)\n",
                  (INTN)i, lo, hi, mmio_read32(GSP_CPUCTL),
                  mmio_read32(GSP_BASE + 0x94), mmio_read32(GSP_MAILBOX0),
                  vIM, *(UINT32 *)(UINTN)fwsecPhys,
                  vD, *(UINT32 *)(UINTN)(fwsecPhys + FW50_DATA_OFF + 0x10));
        }
        uefi_call_wrapper(BS->Stall, 1, 1000);
    }
    Print(L"fwsec50: WPR2 NOT up: lo=0x%08x hi=0x%08x gspcpu=0x%x dbg=0x%x "
          L"mbox0=0x%x scratch0e=0x%x\n",
          mmio_read32(REG_PFB_MMU_WPR2_LO), mmio_read32(REG_PFB_MMU_WPR2_HI),
          mmio_read32(GSP_CPUCTL), mmio_read32(GSP_BASE + 0x94),
          mmio_read32(GSP_MAILBOX0), mmio_read32(0x001438));
    return FALSE;
}

/* ==== THE EXPLOIT PRIMITIVE: SEC2 booter load with V67 signature ====
 * Full driver-equivalent sequence: pre-reset-wait -> ENGINE reset ->
 * scrub wait -> switch core to Falcon (BCR) -> FBIF/DMA setup -> DMA
 * IMEM(SEC=1)+DMEM -> PKC/BROM params (RSA3K) -> BOOTVEC/mailboxes
 * (WPR meta phys addr, <4GB copy!) -> STARTCPU. Returns EFI_SUCCESS the
 * moment PLM reads back open; on failure dumps DMEM/IMEM and the
 * RISC-V trace ring (last executed PCs) to serial. */
/* v2.64: WPR meta РєРѕРїРёСЏ РЅРёР¶Рµ 4Р“Р‘ (РµРґРёРЅР°СЏ РґР»СЏ Р’РЎР•РҐ mailbox-СЃР°Р№С‚РѕРІ).
 * Р‘РѕС‚РµСЂ/LibosBootArgs С‡РёС‚Р°СЋС‚ mailbox0 РєР°Рє 32-Р±РёС‚РЅС‹Р№ Р°РґСЂРµСЃ; meta РЅР° >4Р“Р‘
 * РґР°С‘С‚ РјСѓСЃРѕСЂ (exit 0x91). РљРѕРїРёСЏ РЎР’Р•Р–РђРЇ РїСЂРё РєР°Р¶РґРѕРј РІС‹Р·РѕРІРµ (РєРѕРЅС‚РµРЅС‚ РјРѕРі
 * РѕР±РЅРѕРІРёС‚СЊСЃСЏ РјРµР¶РґСѓ СЃС‚Р°РґРёСЏРјРё). */
static UINT64 cmp90_metaLowPhys = 0;
static UINT64
cmp90_meta_low(UINT64 wprMetaPhys)
{
    if (cmp90_metaLowPhys == 0) {
        if (EFI_ERROR(alloc_below_4g(1, &cmp90_metaLowPhys))) {
            Print(L"meta-low: alloc FAIL - using original\n");
            return wprMetaPhys;
        }
    }
    CopyMem((VOID*)(UINTN)cmp90_metaLowPhys,
            (VOID*)(UINTN)wprMetaPhys, WPR_META_SIZE);
    __asm__ volatile("wbinvd" ::: "memory");
    {
        /* v2.64: РІРµСЂРёС„РёРєР°С†РёСЏ РєРѕРЅС‚РµРЅС‚Р° вЂ” magic + heap + sig + flags */
        UINT64 *m = (UINT64*)(UINTN)cmp90_metaLowPhys;
        /* РїРѕР»СЏ: [9]=sigAddr [10]=sigSize [15]=heapOff [16]=heapSize
         * [17]=gspFwOffset [19]=frtsOff [20]=frtsSize; flags @Р±Р°Р№С‚ 0xB4 */
        Print(L"meta-low @0x%lx: magic ok=%d sig@0x%llx sz=0x%llx "
              L"heapOff=0x%llx heapSz=0x%llx fwOff=0x%llx flags=0x%x\n",
              cmp90_metaLowPhys,
              (m[0] == 0xDC3AAE21371A60B3ULL),
              m[9], m[10], m[15], m[16], m[17],
              *(UINT32*)((UINT8*)cmp90_metaLowPhys + 0xB4));
    }
    return cmp90_metaLowPhys;
}

/* ==================== v2.69: РїРѕР»Р»РёРЅРі mbox0 Р’Рћ Р’Р Р•РњРЇ РёСЃРїРѕР»РЅРµРЅРёСЏ Р±РѕС‚РµСЂР° =====
 * РџРѕСЃС‚-halt СЃРєСЂР°Р± (v2.67) СѓРЅРёС‡С‚РѕР¶Р°РµС‚ IMEM/DMEM, Р° РїСЂРѕРјРµР¶СѓС‚РѕС‡РЅС‹Рµ РєРѕРґС‹ mbox0
 * РїРµСЂРµР·Р°РїРёСЃС‹РІР°СЋС‚СЃСЏ С„РёРЅР°Р»СЊРЅС‹Рј 0x91 РµС‰С‘ Р”Рћ halt. Р•РґРёРЅСЃС‚РІРµРЅРЅРѕРµ РѕРєРЅРѕ вЂ” РѕРїСЂРѕСЃ
 * СЂРµРіРёСЃС‚СЂРѕРІ РІ СЂРµР°Р»СЊРЅРѕРј РІСЂРµРјРµРЅРё: РёСЃС‚РѕСЂРёСЏ РёР·РјРµРЅРµРЅРёР№ РїРёС€РµС‚СЃСЏ РІ RAM С…РѕСЃС‚Р°
 * (СЃРєСЂР°Р± С‚СѓРґР° РЅРµ РґРѕСЃС‚Р°С‘С‚) СЃ PTIMER-С‚Р°Р№РјС€С‚Р°РјРїР°РјРё. */
typedef struct {
    UINT32 t_lo, t_hi;              /* PTIMER (РЅСЃ) РІ РјРѕРјРµРЅС‚ РёР·РјРµРЅРµРЅРёСЏ */
    UINT32 cpuctl, irqstat, dbg;
    UINT32 mbox0, mbox1;
    /* v2.72: СЂР°СЃС€РёСЂРµРЅРЅС‹Р№ СЃСЂРµР· СЃРѕСЃС‚РѕСЏРЅРёСЏ РІРѕ РІСЂРµРјСЏ РёСЃРїРѕР»РЅРµРЅРёСЏ Р±РѕС‚РµСЂР° */
    UINT32 wpr2lo, dmatrfcmd, gspmbox0;
    UINT32 dFF4c, dFF50, d10;       /* DMEM: canary 0xff4c/0xff50 (sec) + [0x10] ns */
} CMP90_MBOX_ENT;
#define CMP90_MBOX_HIST_MAX 4096

static UINT64 cmp90_ptimer64(void)
{
    /* С‡С‚РµРЅРёРµ TIME_1 Р·Р°С‰С‘Р»РєРёРІР°РµС‚ TIME_0 вЂ” РїРѕСЂСЏРґРѕРє РєР°Рє РІ РґСЂР°Р№РІРµСЂРµ NV */
    UINT32 hi = mmio_read32(NV_PTIMER_TIME_1);
    UINT32 lo = mmio_read32(NV_PTIMER_TIME_0);
    return ((UINT64)hi << 32) | lo;
}

/* v2.69b: РїСЂРѕР±Р° Р·РґРѕСЂРѕРІСЊСЏ SEC2 вЂ” Р»РёРїРЅСѓС‚ Р»Рё Р·Р°РїРёСЃРё РІ Р±Р»РѕРє СЂРµРіРёСЃС‚СЂРѕРІ.
 * Canary РїРёС€РµС‚СЃСЏ РІ Р±РµР·РІСЂРµРґРЅС‹Рµ MAILBOX0/DMATRFBASE, С‡РёС‚Р°РµС‚СЃСЏ РѕР±СЂР°С‚РЅРѕ,
 * РІРѕСЃСЃС‚Р°РЅР°РІР»РёРІР°РµС‚СЃСЏ. РќР°Р±Р»СЋРґРµРЅРёРµ v2.69: Рє РјРѕРјРµРЅС‚Сѓ Р±РѕС‚РµСЂР° Р·Р°РїРёСЃРё РќР• Р»РёРїРЅСѓС‚
 * (mbox0=0x91 РїРµСЂРµР¶РёР» РЅР°С€ write 0x7FB38000), Р±РѕС‚РµСЂ РЅРµ РёСЃРїРѕР»РЅСЏР»СЃСЏ РІРѕРІСЃРµ.
 * HWCFG2=0 РЅР° GA102 SEC2 вЂ” РќРћР РњРђ (С‚Р°Рє Рё РІ Р¶РёРІРѕРј unlocked-СЃРІРёРїРµ). */
static void sec2_health(const CHAR16 *tag)
{
    UINT32 m0old = mmio_read32(SEC2_MAILBOX0);
    UINT32 dbold = mmio_read32(SEC2_DMATRFBASE);
    UINT32 m0wr, dbwr;

    mmio_write32(SEC2_MAILBOX0, 0xA5A5C3C3);
    m0wr = mmio_read32(SEC2_MAILBOX0);
    mmio_write32(SEC2_DMATRFBASE, 0xDEADBEEF);
    dbwr = mmio_read32(SEC2_DMATRFBASE);
    mmio_write32(SEC2_MAILBOX0, m0old);
    mmio_write32(SEC2_DMATRFBASE, dbold);
    Print(L"[health %s] hwcfg2=0x%08x cpu=0x%08x irq=0x%08x "
          L"mbox0 0x%08x->wr=0x%08x dmabase 0x%08x->wr=0x%08x "
          L"| gsp cpu=0x%08x mbox0=0x%08x\n",
          tag, mmio_read32(0x84001C), mmio_read32(SEC2_CPUCTL),
          mmio_read32(SEC2_IRQSTAT), m0old, m0wr, dbold, dbwr,
          mmio_read32(GSP_CPUCTL), mmio_read32(GSP_MAILBOX0));
}

static EFI_STATUS
booter_load_v67(UINT64 wprMetaPhys, UINT64 ucodePhys)
{
    UINT32 data;
    UINTN i;

    sec2_health(L"7-booter-entry");

    /* v64: РќР• РєРѕРїРёСЂСѓРµРј meta РЅРёР¶Рµ 4Р“Р‘ (v2.63 GA102-РїСЂРµРґРїРѕР»РѕР¶РµРЅРёРµ). TU102
     * booter Р°РґСЂРµСЃСѓРµС‚ mailbox0/1 = LO32/HI32 (64-Р±РёС‚, kernel_gsp_booter_tu102.c);
     * cmp90_meta_low() РІ РїСЂРѕР»РѕРіРµ HANG'Р°Р» (EFI alloc/CopyMem/wbinvd) вЂ” С‚Рѕ Р¶Рµ,
     * С‡С‚Рѕ v59. Meta РѕСЃС‚Р°С‘С‚СЃСЏ РЅР° >4Р“Р‘, mailbox РїРёС€РµС‚СЃСЏ РЅРёР¶Рµ 64-Р±РёС‚РЅРѕ. */
    wprMetaPhys = wprMetaPhys;

    /* kflcnReset (SEC2) вЂ” РѕР±СЏР·Р°С‚РµР»РµРЅ РїРµСЂРµРґ Р·Р°РіСЂСѓР·РєРѕР№ ucode (kgspExecuteBooterLoad):
     * ENGINE._RESET=TRUE в†’ С‡С‚РµРЅРёСЏ в†’ _FALSE в†’ С‡С‚РµРЅРёСЏ.
     * РџРћРўРћРњ kflcnSwitchToFalcon: BCR CORE_SELECT=FALCON вЂ” СЃРЅРёРјР°РµС‚ priv lockdown.
     * (v2.12: CPUCTL 0xBADF5620 в†’ 0x10 СЃСЂР°Р·Сѓ РїРѕСЃР»Рµ Р·Р°РїРёСЃРё BCR=1; РќРћ РµСЃР»Рё BCR
     * РїРёСЃР°С‚СЊ Р”Рћ ENGINE reset вЂ” reset СЃР±СЂР°СЃС‹РІР°РµС‚ BCR РѕР±СЂР°С‚РЅРѕ РІ RISC-V+BRFETCH
     * (0x110) Рё lockdown РІРѕР·РІСЂР°С‰Р°РµС‚СЃСЏ. РџРѕСЂСЏРґРѕРє РґСЂР°Р№РІРµСЂР°: reset в†’ BCR!) */
    /* v2.34: kflcnPreResetWait вЂ” Р¶РґР°С‚СЊ HWCFG2 RESET_READY (bit31), РєР°Рє РґСЂР°Р№РІРµСЂ */
    for (i = 0; i < 100000; i++) {
        data = mmio_read32(0x84001C);   /* SEC2 HWCFG2 */
        if (data & 0x80000000) break;
        if (i == 99999)
            Print(L"booter: WARNING RESET_READY did not arrive (HWCFG2=0x%08x)\n", data);
    }
    Print(L"booter: SEC2 HWCFG2=0x%08x (RESET_READY=bit31)\n", data);

    Print(L"booter: SEC2 reset (ENGINE 0x8403C0)...\n");
    falcon_wait_reset_ready(SEC2_HWCFG2);
    mmio_write32(SEC2_ENGINE, 0x1);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
    mmio_write32(SEC2_ENGINE, 0x0);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
    falcon_wait_scrub_done(SEC2_DMACTL, SEC2_HWCFG2, L"sec2-reset");
    uefi_call_wrapper(BS->Stall, 1, 50000);   /* РґР°С‚СЊ СЂРµСЃРµС‚Сѓ РґРѕР№С‚Рё РґРѕ РєРѕРЅС†Р° */

    /* v2.41: kflcnSwitchToFalcon вЂ” РўР Р•Р™РЎ РґСЂР°Р№РІРµСЂР°: BCR_CTRL=0x0 (РќР• 0x1!).
     * VALID СЃС‚Р°РІРёС‚ HW. (РўСЂРµР№СЃ 2026-08-21: 0x841668 = 0x00000000.) */
    mmio_write32(SEC2_BCR_CTRL, 0x0);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_BCR_CTRL);
    uefi_call_wrapper(BS->Stall, 1, 10000);

    data = mmio_read32(SEC2_CPUCTL);
    Print(L"booter: CPUCTL after BCR=0 = 0x%08x (0xBADF = lockdown not lifted)\n", data);
    if ((data & 0xBADF0000) == 0xBADF0000) {
        /* Р·Р°РїР°СЃРЅРѕР№ РІР°СЂРёР°РЅС‚: BCR=0x1 (РєР°Рє РІ v2.12 вЂ” С‚РѕР¶Рµ СЃРЅРёРјР°Р» lockdown) */
        Print(L"booter: trying BCR=0x1...\n");
        mmio_write32(SEC2_BCR_CTRL, 0x1);
        uefi_call_wrapper(BS->Stall, 1, 10000);
        data = mmio_read32(SEC2_CPUCTL);
        Print(L"booter: CPUCTL after BCR=1 = 0x%08x\n", data);
        if ((data & 0xBADF0000) == 0xBADF0000) {
            Print(L"booter: SEC2 lockdown NOT lifted - aborting booter load\n");
            return EFI_DEVICE_ERROR;
        }
    }

    /* Р¶РґР°С‚СЊ Р·Р°РІРµСЂС€РµРЅРёРµ СЃРєСЂР°Р±Р±РёРЅРіР° (DMACTL С‚РµРїРµСЂСЊ С‡РёС‚Р°РµС‚СЃСЏ) */
    for (i = 0; i < 100000; i++) {
        data = mmio_read32(SEC2_DMACTL);
        if ((data & 0xBADF0000) != 0xBADF0000) {
            if (!(data & 0x6)) break;   /* DMEM/IMEM scrubbing done */
        }
    }
    Print(L"booter: reset ok (dmactl=0x%x)\n", mmio_read32(SEC2_DMACTL));
    sec2_health(L"8-booter-post-reset");

    /* v2.16: WPR2 = frtsOffset (СЌС„С„РµРєС‚ FWSEC/FRTS). Р’ СЂР°Р±РѕС‡РµРј С„Р»РѕСѓ РїРµСЂРµРґ
     * booter load РґСЂР°Р№РІРµСЂ РёРјРµРµС‚ WPR2=0x27FE00000 (СЃС‹СЂС‹Рµ: lo=0x027fe000,
     * hi=0x027fee00 вЂ” РёР· FRTS_DIAG Р¶РёРІРѕР№ СЃРёСЃС‚РµРјС‹). РЈ РЅР°СЃ РїРѕСЃР»Рµ POST
     * WPR2=0x1FFFFE00 вЂ” booter РјРѕР¶РµС‚ РІР°Р»РёРґРёСЂРѕРІР°С‚СЊ WPR2 Рё РІС‹С…РѕРґРёС‚СЊ. */
    Print(L"booter: WPR2 before write: lo=0x%08x hi=0x%08x\n",
          mmio_read32(REG_PFB_MMU_WPR2_LO), mmio_read32(REG_PFB_MMU_WPR2_HI));
    mmio_write32(REG_PFB_MMU_WPR2_LO, 0x027fe000);
    mmio_write32(REG_PFB_MMU_WPR2_HI, 0x027fee00);
    uefi_call_wrapper(BS->Stall, 1, 10000);
    Print(L"booter: WPR2 after write: lo=0x%08x hi=0x%08x (unchanged = locked)\n",
          mmio_read32(REG_PFB_MMU_WPR2_LO), mmio_read32(REG_PFB_MMU_WPR2_HI));

    /* kflcnDisableCtxReq: FBIF_CTL ALLOW_PHYS_NO_CTX + DMACTL=0 */
    data = mmio_read32(SEC2_FBIF_CTL);
    data |= (1 << 7);
    mmio_write32(SEC2_FBIF_CTL, data);
    data = mmio_read32(SEC2_FBIF_CTL);
    if ((data & 0xBADF0000) == 0xBADF0000)
        Print(L"booter: WARNING FBIF_CTL still locked (0x%08x)\n", data);
    mmio_write32(SEC2_DMACTL, 0);

    /* v2.41: RM = chipId0 вЂ” РёР· РўР Р•Р™РЎРђ РґСЂР°Р№РІРµСЂР°: 0xb72000a1 (РќР• PMC_BOOT_0!).
     * kflcnReset_TU102: kflcnRegWrite(RM, pGpu->chipId0). */
    mmio_write32(SEC2_RM, 0xb72000a1);
    Print(L"booter: RM written = 0xb72000a1 (chipId0 from driver trace)\n");

    /* TRANSCFG(0): TARGET=COHERENT_SYSMEM(1) | MEM_TYPE=PHYSICAL(1<<2)
     * (РЅСѓР¶РµРЅ Рё РґР»СЏ РІРЅСѓС‚СЂРµРЅРЅРµРіРѕ DMA booter'Р° РїСЂРё С‡С‚РµРЅРёРё WPR meta) */
    data = mmio_read32(SEC2_FBIF_TRANSCFG0);
    data = (data & ~0x7) | 0x5;
    mmio_write32(SEC2_FBIF_TRANSCFG0, data);

    /* v2.21: РўР•РЎРў РґРѕСЃС‚СѓРїРЅРѕСЃС‚Рё DMATRF (Р·Р°РїРёСЃСЊ+readback). v2.17: DMA В«РЅРµ
     * РїРµСЂРµРґР°Р»В» (IMEM=DEAD5EC1 С‡РµСЂРµР· РќР•-secure РїРѕСЂС‚) вЂ” РЅРѕ SEC=1 РїРµСЂРµРґР°С‡Р°
     * РјРѕРіР»Р° РїРёСЃР°С‚СЊ РІ SECURE IMEM (РЅРµРІРёРґРёРјС‹Р№ РЅРµ-secure С‡С‚РµРЅРёСЋ), Р° Р±Р»РѕР±С‹ С‚РѕРіРґР°
     * Р±С‹Р»Рё РјСѓСЃРѕСЂРѕРј (РґРѕ --redefine-sym). РўРµРїРµСЂСЊ Р±Р»РѕР±С‹ РЅР°СЃС‚РѕСЏС‰РёРµ. */
    Print(L"booter: DMATRFBASE before = 0x%08x\n", mmio_read32(SEC2_DMATRFBASE));
    mmio_write32(SEC2_DMATRFBASE, 0xDEADBEEF);
    Print(L"booter: DMATRFBASE after = 0x%08x (DEADBEEF = writable; 0xBADF = locked)\n",
          mmio_read32(SEC2_DMATRFBASE));

    /* v2.71b comment retained; v55: TU102 (nv616) geometry replaces the GA102
     * numbers here вЂ” see BOOTER_* defines above. IMEM = image[0x100..0x8500)
     * (0x8400 B, SEC=1), DMEM = image[0x8500..0xE700) (0x6200 B, SEC=0);
     * signature patch site image[0x8700] lands on DMEM[0x200]=hsSigDmemAddr. */
    Print(L"booter: DMA IMEM SEC=1 (dest=0, src+0x100, 0x8400 bytes)...\n");
    falcon_dma_transfer(0, BOOTER_APP_CODE_OFFSET, ucodePhys,
                        BOOTER_APP_CODE_SIZE,
                        0 | (6 << 8) | (0 << 12) | (1 << 4) | (1 << 2));
    Print(L"booter: DMA DMEM SEC=0 (dest=0, src+0x8500, 0x6200 bytes)...\n");
    falcon_dma_transfer(0, 0, ucodePhys + BOOTER_OS_DATA_OFFSET,
                        BOOTER_OS_DATA_SIZE,
                        0 | (6 << 8) | (0 << 12));
    mmio_write32(SEC2_DMEMC0, BOOTER_HS_SIG_DMEM_ADDR);
    Print(L"booter: DMEM[0x%x]=0x%08x (expecting sig @image+0x%x = 0x%08x)\n",
          BOOTER_HS_SIG_DMEM_ADDR, mmio_read32(SEC2_DMEMD0),
          BOOTER_SIG_PATCH_LOC,
          *(UINT32*)((UINTN)ucodePhys + BOOTER_SIG_PATCH_LOC));

    /* PKC (RSA3K) РїР°СЂР°РјРµС‚СЂС‹ */
    mmio_write32(SEC2_BROM_PARAADDR0, BOOTER_HS_SIG_DMEM_ADDR);
    mmio_write32(SEC2_BROM_ENGIDMASK, BOOTER_ENGINE_ID_MASK);
    mmio_write32(SEC2_BROM_CURR_UCODE_ID, BOOTER_UCODE_ID);
    data = mmio_read32(SEC2_MOD_SEL);
    data = (data & ~0xFF) | 0x1;   /* RSA3K */
    mmio_write32(SEC2_MOD_SEL, data);

    /* BOOTVEC=0x100 (РёР· РўР Р•Р™РЎРђ РґСЂР°Р№РІРµСЂР°!) + mailboxes (WPR meta phys) + start */
    mmio_write32(SEC2_BOOTVEC, 0x100);
    mmio_write32(SEC2_MAILBOX0, (UINT32)(wprMetaPhys & 0xFFFFFFFF));
    mmio_write32(SEC2_MAILBOX1, (UINT32)((wprMetaPhys >> 32) & 0xFFFFFFFF));

    /* РєРѕРїРёСЂСѓРµРј booter ucode РІ РєСЌС€-Р±РµР·РѕРїР°СЃРЅСѓСЋ РѕР±Р»Р°СЃС‚СЊ: DMA РёР· sysmem РёРґС‘С‚ РЅР°РїСЂСЏРјСѓСЋ,
     * РїРѕСЌС‚РѕРјСѓ flush РєСЌС€Р° РїРµСЂРµРґ СЃС‚Р°СЂС‚РѕРј РѕР±СЏР·Р°С‚РµР»РµРЅ */
    __asm__ volatile("wbinvd" ::: "memory");

    /* v2.82: Р’РљР›Р®Р§РђР•Рњ RISC-V РўР РђРЎРЎРР РћР’РљРЈ РґРѕ СЃС‚Р°СЂС‚Р° (dev_riscv_pri.h):
     * TRACECTL(+0x400): MMODE_ENABLE(bit23) + MODE=FULL(25:24=0) +
     * РґРµС„РѕР»С‚РЅС‹Рµ РїРѕСЂРѕРіРё HIGH_THSHD=0xFF/LOW_THSHD=0x00.
     * РџРѕСЃР»Рµ halt РєРѕР»СЊС†Рѕ RDIDX/WTIDX(+404/+408) РѕС‚РґР°СЃС‚ РїРѕСЃР»РµРґРЅРёРµ PC! */
    mmio_write32(NV_FALCON2_SEC_BASE + 0x400, 0x10B0FF00);

    /* СЃС‚Р°СЂС‚ CPU */
    mmio_write32(SEC2_CPUCTL, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);

    Print(L"booter: CPU started, v2.72 deep-poll...\n");

    /* v2.72: СЂР°СЃС€РёСЂРµРЅРЅС‹Р№ РїРѕР»Р»РёРЅРі Р’Рћ Р’Р Р•РњРЇ РёСЃРїРѕР»РЅРµРЅРёСЏ Р±РѕС‚РµСЂР°. Р‘С‹СЃС‚СЂС‹Р№ РЅР°Р±РѕСЂ
     * (mbox0/IRQSTAT/CPUCTL/DEBUGINFO) вЂ” РєР°Р¶РґСѓСЋ РёС‚РµСЂР°С†РёСЋ; РјРµРґР»РµРЅРЅС‹Р№ СЃСЂРµР·
     * (WPR2, DMATRFCMD, GSP mbox0, DMEM canary 0xff4c/0xff50 ns|sec,
     * DMEM[0x10] ns) вЂ” РєР°Р¶РґСѓСЋ 32-СЋ РёС‚РµСЂР°С†РёСЋ. Р—Р°РїРёСЃСЊ РІ РёСЃС‚РѕСЂРёСЋ: Р»СЋР±РѕРµ
     * РёР·РјРµРЅРµРЅРёРµ РР›Р РєР°Р¶РґС‹Рµ 256 РёС‚РµСЂР°С†РёР№ (РІСЂРµРјРµРЅРЅС‹Рµ СЂСЏРґС‹). */
    {
        CMP90_MBOX_ENT *hist = NULL;
        UINTN hist_n = 0;
        UINT64 t0 = cmp90_ptimer64();
        UINT32 pm0 = mmio_read32(SEC2_MAILBOX0);
        UINT32 pir = mmio_read32(SEC2_IRQSTAT);
        UINT32 pcu = mmio_read32(SEC2_CPUCTL);
        UINT32 pdg = mmio_read32(SEC2_DEBUGINFO);
        UINT32 pw2 = mmio_read32(REG_PFB_MMU_WPR2_LO);
        UINT32 pdm = mmio_read32(SEC2_DMATRFCMD);
        UINT32 pgm = mmio_read32(GSP_MAILBOX0);
        UINT32 pd4n, pd4s, pd5n, pd5s, pd10;
        BOOLEAN plmOpen = FALSE, halted = FALSE;
        UINT64 elapsed;
        UINTN j, it = 0, lastRec = 0;

        uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                          CMP90_MBOX_HIST_MAX * sizeof(CMP90_MBOX_ENT),
                          (VOID **)&hist);

#define CMP90_DREAD(addr, sec) ({ \
    mmio_write32(SEC2_DMEMC0, (addr) | ((sec) ? (1u << 28) : 0)); \
    mmio_read32(SEC2_DMEMD0); })
        pd4n = CMP90_DREAD(0xFF4C, 0); pd4s = CMP90_DREAD(0xFF4C, 1);
        pd5n = CMP90_DREAD(0xFF50, 0); pd5s = CMP90_DREAD(0xFF50, 1);
        pd10 = CMP90_DREAD(0x10, 0);

        Print(L"booter: baseline m0=0x%08x irq=0x%x cpu=0x%x dbg=0x%x "
              L"w2=0x%08x dma=0x%08x gsp=0x%08x d[ff4c]=%08x/%08x "
              L"d[ff50]=%08x/%08x d[10]=%08x\n",
              pm0, pir, pcu, pdg, pw2, pdm, pgm, pd4n, pd4s, pd5n, pd5s, pd10);

        /* v2.77: С‚СЂР°СЃСЃРёСЂРѕРІРєР° РёСЃРїРѕР»РЅРµРЅРёСЏ С‡РµСЂРµР· RISC-V wtidx (FALCON2+0x408):
         * РёРЅРґРµРєСЃ СЂР°СЃС‚С‘С‚, РїРѕРєР° Р±РѕС‚РµСЂ РёСЃРїРѕР»РЅСЏРµС‚СЃСЏ; Р·Р°РјРёСЂР°РЅРёРµ = С‚РѕС‡РєР° СЃРјРµСЂС‚Рё.
         * MMIO-С‡РёС‚ ~0.65РјСЃ, РїРѕСЌС‚РѕРјСѓ РїРѕР»Р»РёРј С‚РѕР»СЊРєРѕ wtidx; mbox0/halt вЂ” СЂРµР¶Рµ.
         * РџРѕСЃР»Рµ РѕСЃС‚Р°РЅРѕРІРєРё вЂ” РѕР±С…РѕРґ РєРѕР»СЊС†Р° РЅР°Р·Р°Рґ РґР°С‘С‚ РїРѕСЃР»РµРґРЅРёРµ PC! */
        {
            UINT32 lastWt = mmio_read32(NV_FALCON2_SEC_BASE + 0x408);
            UINTN stable = 0;
            for (it = 0; it < 200000; it++) {
                UINT32 wt = mmio_read32(NV_FALCON2_SEC_BASE + 0x408);
                if (wt != lastWt) {
                    if (hist && hist_n < CMP90_MBOX_HIST_MAX &&
                        (it - lastRec) >= 24) {
                        UINT64 t = cmp90_ptimer64();
                        hist[hist_n].t_lo = (UINT32)t;
                        hist[hist_n].t_hi = (UINT32)(t >> 32);
                        hist[hist_n].cpuctl = mmio_read32(SEC2_CPUCTL);
                        hist[hist_n].irqstat = mmio_read32(SEC2_IRQSTAT);
                        hist[hist_n].dbg = mmio_read32(SEC2_DEBUGINFO);
                        hist[hist_n].mbox0 = mmio_read32(SEC2_MAILBOX0);
                        hist[hist_n].mbox1 = mmio_read32(SEC2_MAILBOX1);
                        hist[hist_n].wpr2lo = pw2;
                        hist[hist_n].dmatrfcmd = pdm;
                        hist[hist_n].gspmbox0 = pgm;
                        hist[hist_n].dFF4c = wt;      /* wtidx РІ РјРѕРјРµРЅС‚ СЃСЂРµР·Р° */
                        hist[hist_n].dFF50 = pd5s;
                        hist[hist_n].d10 = pd10;
                        hist_n++;
                        lastRec = it;
                    }
                    lastWt = wt; stable = 0;
                } else {
                    stable++;
                    if (stable >= 6) break;   /* РёСЃРїРѕР»РЅРµРЅРёРµ Р·Р°РјРµСЂР»Рѕ */
                }
                if ((it & 7) == 7) {
                    UINT32 irx = mmio_read32(SEC2_IRQSTAT);
                    if (irx & 0x10) { pir = irx; halted = TRUE; break; }
                    if ((it & 31) == 31 &&
                        mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN) {
                        plmOpen = TRUE; break;
                    }
                }
            }
        }
        /* С„Р°Р·Р° B: СЂРµРґРєРёР№ РѕРїСЂРѕСЃ РґРѕ 5СЃ (halt/PLM/mbox) */
        for (;;) {
            UINT32 ir = mmio_read32(SEC2_IRQSTAT);
            UINT32 m0;
            if (ir & 0x10) { pir = ir; halted = TRUE; break; }
            m0 = mmio_read32(SEC2_MAILBOX0);
            if (m0 != pm0) {
                if (hist && hist_n < CMP90_MBOX_HIST_MAX) {
                    UINT64 t = cmp90_ptimer64();
                    hist[hist_n].t_lo = (UINT32)t;
                    hist[hist_n].t_hi = (UINT32)(t >> 32);
                    hist[hist_n].mbox0 = m0;
                    hist[hist_n].irqstat = ir;
                    hist[hist_n].dbg = mmio_read32(SEC2_DEBUGINFO);
                    hist[hist_n].cpuctl = mmio_read32(SEC2_CPUCTL);
                    hist[hist_n].mbox1 = mmio_read32(SEC2_MAILBOX1);
                    hist[hist_n].wpr2lo = pw2;
                    hist[hist_n].dmatrfcmd = pdm;
                    hist[hist_n].gspmbox0 = pgm;
                    hist[hist_n].dFF4c = pd4s;
                    hist[hist_n].dFF50 = pd5s;
                    hist[hist_n].d10 = pd10;
                    hist_n++;
                }
                pm0 = m0;
            }
            if (mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN) {
                plmOpen = TRUE; break;
            }
            elapsed = cmp90_ptimer64() - t0;
            if (elapsed > 5000000000ULL) break;
            uefi_call_wrapper(BS->Stall, 1, 1000);
        }
#undef CMP90_DREAD

        elapsed = cmp90_ptimer64() - t0;
        Print(L"booter: hist %u entries in %u.%03u ms, iters=%u (%s)\n",
              (UINT32)hist_n,
              (UINT32)(elapsed / 1000000ULL),
              (UINT32)((elapsed / 1000ULL) % 1000ULL),
              (UINT32)it,
              plmOpen ? L"PLM OPEN" : halted ? L"HALT" : L"timeout 5s");
        for (j = 0; j < hist_n; j++) {
            UINT64 tj = ((UINT64)hist[j].t_hi << 32) | hist[j].t_lo;
            UINT64 d = tj - t0;
            if (hist_n > 240 && j == 120) {
                Print(L"  ... skipped %u entries ...\n", (UINT32)(hist_n - 240));
                j = hist_n - 121;   /* РїРѕСЃР»Рµ j++ РїСЂРѕРґРѕР»Р¶РёРј СЃ n-120 */
            }
            Print(L"  hist[%03u] +%u.%03ums cpu=0x%08x irq=0x%08x dbg=0x%08x "
                  L"m0=0x%08x w2=0x%08x dma=0x%08x gsp=0x%08x "
                  L"d[ff4c]=%08x d[ff50]=%08x d[10]=%08x\n",
                  (UINT32)j,
                  (UINT32)(d / 1000000ULL), (UINT32)((d / 1000ULL) % 1000ULL),
                  hist[j].cpuctl, hist[j].irqstat, hist[j].dbg,
                  hist[j].mbox0, hist[j].wpr2lo, hist[j].dmatrfcmd,
                  hist[j].gspmbox0, hist[j].dFF4c, hist[j].dFF50,
                  hist[j].d10);
        }
        Print(L"booter: final: cpu=0x%x irq=0x%x dbg=0x%x m0=0x%08x m1=0x%08x\n",
              mmio_read32(SEC2_CPUCTL), mmio_read32(SEC2_IRQSTAT),
              mmio_read32(SEC2_DEBUGINFO),
              mmio_read32(SEC2_MAILBOX0), mmio_read32(SEC2_MAILBOX1));

        if (plmOpen) {
            Print(L"booter: PLM OPEN (cpu_ctl=0x%x irq=0x%x mbox0=0x%x)\n",
                  mmio_read32(SEC2_CPUCTL), mmio_read32(SEC2_IRQSTAT),
                  mmio_read32(SEC2_MAILBOX0));
            if (hist) uefi_call_wrapper(BS->FreePool, 1, hist);
            return EFI_SUCCESS;
        }
        if (hist) uefi_call_wrapper(BS->FreePool, 1, hist);
    }

    /* v2.67: Р”РњРџ DMEM Р±РѕС‚РµСЂР° РїРѕСЃР»Рµ halt вЂ” РµРіРѕ СЂР°Р±РѕС‡РµРµ СЃРѕСЃС‚РѕСЏРЅРёРµ!
     * 0x00-0x1F: СЃРёРіРЅР°С‚СѓСЂР° (hsSigDmemAddr=0x10); РґР°Р»СЊС€Рµ вЂ” РїРµСЂРµРјРµРЅРЅС‹Рµ. */
    Print(L"booter: === DMEM DUMP (0x000-0x1FF, ns|sec) ===\n");
    {
        UINTN a;
        for (a = 0; a < 0x200; a += 4) {
            UINT32 vn, vs;
            mmio_write32(SEC2_DMEMC0, a);
            vn = mmio_read32(SEC2_DMEMD0);
            mmio_write32(SEC2_DMEMC0, a | (1 << 28));
            vs = mmio_read32(SEC2_DMEMD0);
            Print(L"booter: dmem %04x: %08x %08x\n", a, vn, vs);
        }
    }
    /* v2.67: IMEM РїРµСЂРІС‹Рµ 0x100 Р±Р°Р№С‚ вЂ” РґРѕСЃС‚Р°РІРёР»СЃСЏ Р»Рё РєРѕРґ? (С€РёС„СЂС‚РµРєСЃС‚ РёР»Рё СЃРєСЂР°Р±) */
    Print(L"booter: === IMEM DUMP (0x000-0x0FF, ns|sec) ===\n");
    {
        UINTN a;
        for (a = 0; a < 0x100; a += 4) {
            UINT32 vn, vs;
            mmio_write32(SEC2_IMEMC0, a);
            vn = mmio_read32(SEC2_IMEMD0);
            mmio_write32(SEC2_IMEMC0, a | (1 << 28));
            vs = mmio_read32(SEC2_IMEMD0);
            Print(L"booter: imem %04x: %08x %08x\n", a, vn, vs);
        }
    }

    /* v2.16: РґР°РјРї RISC-V trace вЂ” РіРґРµ РѕСЃС‚Р°РЅРѕРІРёР»СЃСЏ booter (РґРёР°РіРЅРѕСЃС‚РёРєР°) */
    {
        UINTN t;
        UINT32 rdidx, wtidx;

        Print(L"booter: riscv: cpuctl=0x%x tracectl=0x%x rdidx=0x%x wtidx=0x%x bcr=0x%x\n",
              mmio_read32(NV_FALCON2_SEC_BASE + 0x388),
              mmio_read32(NV_FALCON2_SEC_BASE + 0x400),
              mmio_read32(NV_FALCON2_SEC_BASE + 0x404),
              mmio_read32(NV_FALCON2_SEC_BASE + 0x408),
              mmio_read32(NV_FALCON2_SEC_BASE + 0x668));
        rdidx = mmio_read32(NV_FALCON2_SEC_BASE + 0x404) & 0xFF;
        wtidx = mmio_read32(NV_FALCON2_SEC_BASE + 0x408) & 0xFF;
        Print(L"booter: trace rdidx=%d wtidx=%d (0xBADF = riscv block locked)\n",
              rdidx, wtidx);
        for (t = 0; t < 16; t++) {
            UINT32 idx = (wtidx + 0x100 - t) & 0xFF;
            UINT32 pcLo, pcHi;
            mmio_write32(NV_FALCON2_SEC_BASE + 0x404, idx);
            pcLo = mmio_read32(NV_FALCON2_SEC_BASE + 0x40C);
            pcHi = mmio_read32(NV_FALCON2_SEC_BASE + 0x410);
            Print(L"booter: trace[-%d] pc=0x%x%08x\n", t, pcHi, pcLo);
        }
    }
    return EFI_TIMEOUT;
}

/* ==== EARLY PATH вЂ” run the booter FIRST, on a fresh SEC2 (MAIN PATH) ====
 * Measured behaviour: only the FIRST booter start after POST actually
 * executes вЂ” afterwards the SEC2 register block wedges (writes stop
 * sticking, engine reset does NOT heal) and every later attempt runs a
 * corpse. Release order is therefore: BL(GSP) -> FWSEC(GSP) sets WPR2
 * -> ResetIntoRiscv + LibosBootArgs -> booter_load_v67 immediately.
 * Р”РёР°РіРЅРѕСЃС‚РёРєР° v2.69b (canary-РїСЂРѕР±С‹ [health]): РџР•Р Р’Р«Р™ Р¶Рµ СЃС‚Р°СЂС‚ Р±РѕС‚РµСЂР° РЅР° SEC2
 * (v251 С€Р°Рі [3]) РёСЃРїРѕР»РЅСЏРµС‚СЃСЏ (dbg 0x8C00FFв†’0xDA550000), РїРёС€РµС‚ mbox0=0x91 вЂ”
 * Рё РљР›РРќРРў Р±Р»РѕРє СЂРµРіРёСЃС‚СЂРѕРІ SEC2: Р·Р°РїРёСЃРё Р±РѕР»СЊС€Рµ РЅРµ Р»РёРїРЅСѓС‚, engine reset РќР•
 * Р»РµС‡РёС‚. Р’СЃРµ РїРѕСЃР»РµРґСѓСЋС‰РёРµ РїРѕРїС‹С‚РєРё (РІРєР»СЋС‡Р°СЏ РіР»Р°РІРЅС‹Р№ booter_load_v67) РёСЃРїРѕР»РЅСЏР»Рё
 * В«С‚СЂСѓРїВ» Рё С‡РёС‚Р°Р»Рё С‡СѓР¶РѕР№ 0x91. РќРѕРІС‹Р№ РїРѕСЂСЏРґРѕРє: BL(GSP) в†’ FWSEC(GSP) в†’ WPR2 в†’
 * ResetIntoRiscv+libos args в†’ booter_load_v67 РЅР° Р–РР’РћРњ SEC2 (РїРѕР»Р»РёРЅРі v2.69). */
/* =====================================================================
 * v56: TU102 BOOT_DIRECT booter loader вЂ”вЂ” е®Ње…ЁжЊ‰ OpenRM 610.43.03 driver
 * пј€kernel_gsp_booter_tu102.c / kernel_gsp_falcon_tu102.cпј‰е¤Ќе€»гЂ‚
 *
 * е…ій”®з‚№пј€дёЋ 90HX/GA102 зљ„ DMA loadе®Ње…ЁдёЌеђЊпјЃпј‰пјљ
 *  - Turing зљ„ SEC2/GSP falcon жЇ **BOOT_DIRECT**пј€kgspExecuteHsFalcon_TU102
 *    ж–­иЁЂ !bBootFromHsпј›s_allocateUcodeFromBinArchive йЂ‰ BOOT_DIRECT branchпј‰пјЊ
 *    loadиµ° **IMEMC/IMEMD + IMEMT block tag port**пј€дёЌжЇ DMATRF DMAпј‰гЂ‚
 *  - s_prepareHsFalconDirect()пјљ
 *      kflcnDisableCtxReq (FBIF_CTL bit7 + DMACTL=0)
 *      IMEM NS : dst=0x000 src=image+imemNsPa(0x0)   size=imemNsSize(0x100)  SEC=0 tag=0
 *      IMEM SEC: dst=0x100 src=image+imemSecPa(0x100) size=imemSecSize(0x8400) SEC=1 tag=1
 *      DMEM    : dst=0     src=image+dataOffset(0x8500) size=dmemSize(0x6200)пј€signature patchпј‰
 *      **BOOTVEC = 0**пј€GA102 ж‰ЌжЇ 0x100 вЂ”вЂ” v55 з”Ёй”™еЂјпјЃпј‰
 *  - kflcnReset_TU102 е†™ RM = pGpu->chipId0пј›chipId0 = еЋџе§‹ NV_PMC_BOOT_0
 *    пј€gpu_mgr.c: osDevReadReg032(NV_PMC_BOOT_0)пј‰пјЊ40HX = 0x166000A1пјЊ
 *    дёЌжЇ GA102 зљ„ 0xb72000a1пј€v55 д№џз”Ёй”™еЂјпј‰гЂ‚
 *  - startпјљMAILBOX0/1 = WPR meta physicaladdressпјЊSTARTCPU=2пјЊз­‰ HALTпјЊmbox0==0 succeededгЂ‚
 * ===================================================================== */

/* IMEM portloadпјљAINCW=1 + жЇЏ 256B(64 word) ж‰“дёЂж¬Ў IMEMT tag */
static void
u40x_imem_write(UINT32 dst, BOOLEAN sec, const UINT32 *src,
                UINT32 sizeBytes, UINT32 virtAddr)
{
    UINT32 words = sizeBytes >> 2;
    UINT32 tag = virtAddr >> 8;
    UINT32 i;

    mmio_write32(SEC2_IMEMC0,
                 (dst & 0xFFFFFCu) | (1u << 24) | (sec ? (1u << 28) : 0u));
    for (i = 0; i < words; i++) {
        if ((i & 63u) == 0u) {
            mmio_write32(SEC2_IMEMT0, tag & 0xFFFFu);
            tag++;
        }
        mmio_write32(SEC2_IMEMD0, src[i]);
    }
}

/* DMEM portloadпјљAINCW=1пјЊиїћз»­е†™ DMEMD */
static void
u40x_dmem_write(UINT32 dst, const UINT32 *src, UINT32 sizeBytes)
{
    UINT32 words = sizeBytes >> 2;
    UINT32 i;

    mmio_write32(SEC2_DMEMC0, (dst & 0xFFFFFCu) | (1u << 24));
    for (i = 0; i < words; i++)
        mmio_write32(SEC2_DMEMD0, src[i]);
}

#define SEC2_RESET_PLM_REG      0x008403C4UL  /* SEC2 RESET_PRIV_LEVEL_MASK (cyridd CMP40_SEC2_RESET_PLM) */

/* =====================================================================
 * v58пј€еЏ‚иЂѓ cmpunlocker 0001 patch еђЋй‡Ќе†™loadе™Ёentryпј‰пјљ
 *   driver exploit runењЁ FWSEC еђЋ **з»Џ halted зљ„ SEC2** дёЉпјЊ_kgspCmp40
 *   ExecuteBooterFreshMeta в†’ kgspExecuteBooterLoad зљ„ native-probe path
 *   **дёЌе†ЌеЃљ engine reset**пј€reset дјљжЉЉ RESET_PLM д»Ћ 0xff ж”№ж€ђ 0x8f дё”иў«
 *   driverе€¤ж­»пј‰гЂ‚е› ж­¤ v58 е…€иЇ• attempt A = дёЌе¤Ќbitз›ґжЋҐportload+startпј€driverеђЊж¬ѕпј‰пј›
 *   и‹ҐжњЄеѕ— mbox0==0 е†Ќ attempt B = engine reset з‰€пј€v56/57 еђЊж¬ѕпј‰е…њеє•гЂ‚
 *   е‰ЌзЅ®жЋўжµ‹print RESET_PLM/WPR2пјЊеЇ№з…§driver CMP40_STOCKFLOW_V551 е€¤е®љгЂ‚
 * ===================================================================== */
static EFI_STATUS
booter_load_tu102_direct(UINT64 wprMetaPhys, UINT64 ucodePhys)
{
    UINT8 *img = (UINT8 *)(UINTN)ucodePhys;
    UINT64 metaLow = 0;
    UINT32 data;
    UINT32 cpu = 0, dbg = 0, irq = 0, m0 = 0, m1 = 0;
    UINTN attempt;
    UINTN i;

    Print(L"\n=== v67: TU102 BOOT + 40HX FWSEC (BCR=1, port-load code) ===\n");
    /* v60: pre жЋўжµ‹йЂђregisterеЌ•еЏ‘иЇ»пј€жЇЏиЎЊеЏЄиЇ»иЇЃsecurityзљ„registerпј›иЇ»жЊ‚ж—¶log
     * иѓЅзІѕзЎ®е®љbitпј‰гЂ‚RESET_PLM(0x8403C4) ењЁ kill-GFW еђЋзљ„иЈё SEC2 дёЉreadдјљ
     * жЊ‚ж­»пј€v59 е®ћжµ‹пјљlogеЃњењЁcallз‚№пјЊpre parameterж±‚еЂјй¶segmentеЌЎж­»пј‰вЂ”вЂ”ж•…д»Ћ pre
     * дёЋ RESULT жЋўжµ‹дё­з§»й™¤пјЊж”№з”± attempt еђЋ WPR2/SS е€¤е®љгЂ‚ */
    Print(L"tu102 pre: hwcfg2...\n");
    data = mmio_read32(SEC2_HWCFG2);
    Print(L"tu102 pre:   hwcfg2=0x%08x\n", data);
    Print(L"tu102 pre: cpuctl/dmatrf...\n");
    data = mmio_read32(SEC2_CPUCTL);
    Print(L"tu102 pre:   cpuctl=0x%08x\n", data);
    data = mmio_read32(SEC2_DMATRFCMD);
    Print(L"tu102 pre:   dmatrf=0x%08x\n", data);
    Print(L"tu102 pre: wpr2...\n");
    data = mmio_read32(REG_PFB_MMU_WPR2_HI);
    Print(L"tu102 pre:   wpr2hi=0x%08x\n", data);
    data = mmio_read32(REG_PFB_MMU_WPR2_LO);
    Print(L"tu102 pre:   wpr2lo=0x%08x\n", data);
    u40x_log_dump();
    /* v62: е°ќиЇ•жЉЉ WPR2 ж‹‰ upпј€40HX 8GB еЂјпјЊlog53 зњџи§Ј dmesgпјљ
     * POST_FWSEC_PRE_GSP_ENTRY WPR=01ffee00:01ffe000пј‰гЂ‚90HX еЏ‚иЂѓ
     * (unlock_v2.c v2.16) booter е‰ЌжѕејЏе†™ WPR2=frtsOffsetпј›
     * REFERENCE_FLOW В§3.1 жЋЁи®є 1пјљbooter еЏЇиѓЅverify WPR2 еђЋexit(=0x91)гЂ‚
     * host з›ґе†™еЏЇиѓЅиў«lockвЂ”вЂ”е†™еђЋиЇ»е›ћverifyе№¶printз»“жћњгЂ‚ */
    Print(L"tu102 v62: set WPR2 up (lo=0x01ffe000 hi=0x01ffee00)...\n");
    mmio_write32(REG_PFB_MMU_WPR2_LO, 0x01ffe000u);
    mmio_write32(REG_PFB_MMU_WPR2_HI, 0x01ffee00u);
    __asm__ volatile("wbinvd" ::: "memory");
    uefi_call_wrapper(BS->Stall, 1, 5000);
    Print(L"tu102 v62: rb wpr2hi=0x%08x wpr2lo=0x%08x\n",
          mmio_read32(REG_PFB_MMU_WPR2_HI), mmio_read32(REG_PFB_MMU_WPR2_LO));
    Print(L"tu102 v62: read SEC2_RESET_PLM(0x8403C4)...\n");
    data = mmio_read32(SEC2_RESET_PLM_REG);
    Print(L"tu102 v62:   reset_plm=0x%08x (cyridd жњџжњ› 0xff)\n", data);

    for (attempt = 0; attempt < 2; attempt++) {
        BOOLEAN bReset = (attempt == 1);
        UINT32 rbNs = 0, rbSec = 0;

        Print(L"\n--- tu102 attempt %d/%d: %s ---\n", (INTN)attempt + 1, 2,
              bReset ? L"engine-reset" : L"no-reset (driver-style)");

        /* е‡†е¤‡engineпј€A: дёЌеЉ е¤ЌbitвЂ”вЂ”driver exploit з”Ё FWSEC еђЋ halted зљ„engineпј›
         *  B: kflcnReset_TU102 = pre-waitв†’resetв†’scrub waitв†’BCR=0в†’RM=chipId0пј‰ */
        if (bReset) {
            Print(L"tu102: B-reset: pre-wait hwcfg2...\n");
            for (i = 0; i < 100000; i++) {
                data = mmio_read32(SEC2_HWCFG2);
                if (data & 0x80000000u)
                    break;
            }
            Print(L"tu102: B-reset: ENGINE reset...\n");
            mmio_write32(SEC2_ENGINE, 0x1);
            for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
            mmio_write32(SEC2_ENGINE, 0x0);
            for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
            falcon_wait_scrub_done(SEC2_DMACTL, SEC2_HWCFG2, L"tu102-reset");
            uefi_call_wrapper(BS->Stall, 1, 50000);
            mmio_write32(SEC2_BCR_CTRL, 0x0);
            for (i = 0; i < 16; i++) mmio_read32(SEC2_BCR_CTRL);
            uefi_call_wrapper(BS->Stall, 1, 10000);
            Print(L"tu102: B-reset: RM=chipId0...\n");
            mmio_write32(SEC2_RM, 0x162000A1u);   /* chipId0 = PMC_BOOT_0(40HX) */
            Print(L"tu102: B-reset: readback cpuctl...\n");
            cpu = mmio_read32(SEC2_CPUCTL);
            Print(L"tu102: B-reset: readback hwcfg2...\n");
            data = mmio_read32(SEC2_HWCFG2);
            Print(L"tu102: reset done RM=0x162000A1 CPUCTL=0x%x HWCFG2=0x%x\n",
                  cpu, data);
        } else {
            Print(L"tu102: A-no-reset: read cpuctl...\n");
            cpu = mmio_read32(SEC2_CPUCTL);
            Print(L"tu102:   cpuctl=0x%x (halted?=%d)\n", cpu,
                  (cpu & NV_PFALCON_FALCON_CPUCTL_HALTED_TRUE) ? 1 : 0);
        }

        /* kflcnDisableCtxReq */
        data = mmio_read32(SEC2_FBIF_CTL);
        data |= (1u << 7);
        mmio_write32(SEC2_FBIF_CTL, data);
        mmio_write32(SEC2_DMACTL, 0);

        /* IMEM/DMEM portloadпј€signatureз”±дё»зєї patch е€° image+0x8700 = DMEM+0x200пј‰ */
        Print(L"tu102: port load IMEM ns+sec + DMEM...\n");
        u40x_imem_write(0x000u, FALSE, (const UINT32 *)(img + 0x0u), 0x100u, 0x0u);
        u40x_imem_write(0x100u, TRUE, (const UINT32 *)(img + 0x100u), 0x8400u, 0x100u);
        u40x_dmem_write(0x0u, (const UINT32 *)(img + 0x8500u), 0x6200u);
        __asm__ volatile("wbinvd" ::: "memory");

        /* readback verify */
        mmio_write32(SEC2_IMEMC0, 0x0u);
        rbNs = mmio_read32(SEC2_IMEMD0);
        mmio_write32(SEC2_IMEMC0, 0x100u | (1u << 28));
        rbSec = mmio_read32(SEC2_IMEMD0);
        mmio_write32(SEC2_DMEMC0, 0x200u);
        Print(L"tu102: rb IMEM[0]=0x%08x(exp 0x%08x) IMEM_S[0x100]=0x%08x "
              L"DMEM[0x200]=0x%08x(exp sig 0x%08x)\n",
              rbNs, *(UINT32 *)(img + 0x0u), rbSec, mmio_read32(SEC2_DMEMD0),
              *(UINT32 *)(img + 0x8700u));
        u40x_log_dump();

        /* BOOTVEC=0пј€TU102 BOOT_DIRECTпј‰ */
        /* v61: meta з›ґдј  >4GB еЋџеќЂпј€wprMetaPhysпј‰пјЊ**дёЌеЃљ low-copy**гЂ‚
         * driver kgspExecuteBooterLoad_TU102: mailbox0/1 = LO32/HI32(sysmemAddr)
         * = 64 bitеЇ»еќЂпјЊmeta з”± RM memdesc allocateењЁ >4GBпј€е®ћжµ‹ 0x110BB0000пј‰гЂ‚
         * v55 зљ„ cmp90_meta_low(<4GB) жЇ 90HX/GA102 иЂЃеЃ‡и®ѕпј›TU102 lockеЌЎдёЉ
         * <4GB иЇ»еЏЌиЂЊиў«lockпј€869 иЎЊ v2.63 commentпјљexit 0x91пј‰гЂ‚ */
        Print(L"tu102: mailbox=wprMetaPhys>4G (no low copy)...\n");
        metaLow = wprMetaPhys;
        Print(L"tu102: BOOTVEC=0, mailbox0=0x%08x mailbox1=0x%08x, STARTCPU...\n",
              (UINT32)(metaLow & 0xFFFFFFFFu), (UINT32)(metaLow >> 32));
        mmio_write32(SEC2_BOOTVEC, 0x0u);
        mmio_write32(SEC2_MAILBOX0, (UINT32)(metaLow & 0xFFFFFFFFu));
        mmio_write32(SEC2_MAILBOX1, (UINT32)(metaLow >> 32));
        __asm__ volatile("wbinvd" ::: "memory");
        mmio_write32(SEC2_CPUCTL, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);
        Print(L"tu102: started; hold 3s WITHOUT reg reads (v57 lesson)\n");
        u40x_log_dump();
        uefi_call_wrapper(BS->Stall, 1, 3000000);

        /* зЁЂз–ЏеЌ•еЏ‘иЇ»пј€жЇЏж­Ґе…€ж‰“з‚№е†ЌиЇ»вЂ”вЂ”иЇ»жЊ‚ж—¶logиѓЅе®љbitпј‰ */
        Print(L"tu102: read#1 cpu...\n");
        cpu = mmio_read32(SEC2_CPUCTL);
        Print(L"tu102:   cpu=0x%x\n", cpu);
        uefi_call_wrapper(BS->Stall, 1, 1000000);
        Print(L"tu102: read#2 irq...\n");
        irq = mmio_read32(SEC2_IRQSTAT);
        Print(L"tu102:   irq=0x%x\n", irq);
        Print(L"tu102: read#3 dbg...\n");
        dbg = mmio_read32(SEC2_DEBUGINFO);
        Print(L"tu102:   dbg=0x%x\n", dbg);
        Print(L"tu102: read#4 mbox...\n");
        m0  = mmio_read32(SEC2_MAILBOX0);
        m1  = mmio_read32(SEC2_MAILBOX1);
        Print(L"tu102:   m0=0x%x m1=0x%x\n", m0, m1);
        u40x_log_dump();
        Print(L"tu102: RESULT: PLM=0x%08x SS0=0x%08x SS1=0x%08x\n",
              mmio_read32(REG_FEAT_OVR_PLM), mmio_read32(REG_FEAT_OVR_SM_SPD),
              mmio_read32(REG_FEAT_OVR_SM_SPD_1));
        Print(L"tu102: RESULT: WPR2=0x%08x:0x%08x\n",
              mmio_read32(REG_PFB_MMU_WPR2_HI), mmio_read32(REG_PFB_MMU_WPR2_LO));

        if (m0 == 0u) {
            Print(L"tu102: *** mbox0=0 в†’ booter OK (attempt %d) ***\n",
                  (INTN)attempt + 1);
            return EFI_SUCCESS;
        }
        Print(L"tu102: attempt %d not-OK (m0=0x%x halted=%d)\n",
              (INTN)attempt + 1, m0,
              (cpu & NV_PFALCON_FALCON_CPUCTL_HALTED_TRUE) ? 1 : 0);
        if (attempt == 0) {
            Print(L"tu102: -> retry with engine reset (attempt B)\n");
            continue;
        }
        break;
    }
    return EFI_DEVICE_ERROR;
}

/* ==== Dev experiment: drive the VBIOS-preloaded SEC2 ucode directly ====
 * Preloaded ucode (ucodeId=10) is FWSEC-family: DMAP v3 mapper at
 * DMEM[0x698], init_cmd@0x6C4, cmd_in@0x23D0, sig@0x6DC (accepted by
 * BROM). Pokes FRTS(0x15)/SB(0x19) commands via port writes and watches
 * WPR2/privmask. Skipped by default (cmp90_skipMapper=1) вЂ” not part of
 * the real driver flow.
 * SEC2-ucode (ucodeId=10, РїСЂРµРґР·Р°РіСЂСѓР¶РµРЅ VBIOS РїСЂРё POST) = FWSEC-СЃРµРјСЊСЏ:
 * mapper "DMAP" v3 @DMEM[0x698] (init_cmd@+44=0x6C4, cmd_in@0x23D0,
 * cmd_out@0x2410), sig@DMEM[0x6DC] (fuse-РІС‹Р±РѕСЂ, РїСЂРµРґР·Р°РіСЂСѓР¶РµРЅ вЂ” BROM РµРіРѕ
 * РїСЂРёРЅРёРјР°РµС‚: СЃС‚Р°РґРёСЏ 4 РґР°Р»Р° dbg=0x0 РІРјРµСЃС‚Рѕ 0x780009!). РЎС‚Р°РґРёСЏ 4 РќР• СЃС‚Р°РІРёР»Р°
 * РєРѕРјР°РЅРґСѓ в†’ ucode Р¶РґР°Р» (cpu=0x10 halt). Р”СЂР°Р№РІРµСЂ РґР»СЏ FWSEC РїР°С‚С‡РёС‚
 * init_cmd=0x15 (FRTS)/0x19 (SB) РІ DMEM-РѕР±СЂР°Р· Р”Рћ DMA вЂ” РЅРѕ SEC2
 * DMEM[0x600..0x700] secure-Р·Р°С‰РёС‰С‘РЅ, NS-DMA С‚СѓРґР° РќР• РїРёС€РµС‚ (v2.54).
 * РџР РћР’Р•Р РЇР•Рњ: (a) С‡РёС‚Р°РµРј Р¶РёРІРѕР№ mapper (NS+SEC), (b) РїРёС€РµРј cmd_in @0x23D0
 * (РЅРµ-secure!) РїРѕСЂС‚Р°РјРё, (c) РїСЂРѕР±СѓРµРј РџРћР РўРћР’РЈР® Р·Р°РїРёСЃСЊ init_cmd @0x6C4
 * (РЅРёРєРѕРіРґР° РЅРµ С‚РµСЃС‚РёСЂРѕРІР°Р»Р°СЃСЊ!), (d) STARTCPU ucodeId=10 в†’ FRTS СЃС‚Р°РІРёС‚ WPR2,
 * SB РѕС‚РєСЂС‹РІР°РµС‚ privmask (0x118128). РџРѕС‚РѕРј booter load (PROD sig!) в†’ V67. */
static BOOLEAN
sec2_ucode_mapper_cmd(UINT64 wprMetaPhys)
{
    UINTN i, p;
    UINT32 data;
    BOOLEAN wpr2set = FALSE;
    BOOLEAN sbChanged = FALSE;

    /* FRTS cmd (44Р‘): readVbiosDesc{ver=1,size=24,gfwOff=0,gfwSize=0,flags=2}
     * + frtsRegionDesc{ver=1,size=20,offset4K=0x27fe00,size=0x100,media=2} */
    static const UINT32 frtsCmd[11] = {
        1, 24, 0, 0, 0, 2,
        1, 20, 0x27fe00, 0x100, 2
    };
    /* SB cmd (24Р‘): readVbiosDesc{ver=1,size=24,gfwOff=0,gfwSize=0,flags=2} */
    static const UINT32 sbCmd[6] = { 1, 24, 0, 0, 0, 2 };

    Print(L"\n=== v2.57: SEC2 ucode mapper init_cmd (FRTS/SB) ===\n");

    /* ---------- РїРѕРґРіРѕС‚РѕРІРєР° SEC2 (reset + unlock, РєР°Рє СЃС‚Р°РґРёСЏ 4) ---------- */
    falcon_wait_reset_ready(SEC2_HWCFG2);
    mmio_write32(SEC2_ENGINE, 0x1);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
    mmio_write32(SEC2_ENGINE, 0x0);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_ENGINE);
    falcon_wait_scrub_done(SEC2_DMACTL, SEC2_HWCFG2, L"sec2-reset");
    uefi_call_wrapper(BS->Stall, 1, 50000);
    mmio_write32(SEC2_BCR_CTRL, 0x0);
    for (i = 0; i < 16; i++) mmio_read32(SEC2_BCR_CTRL);
    uefi_call_wrapper(BS->Stall, 1, 10000);

    data = mmio_read32(SEC2_FBIF_CTL);
    data |= (1 << 7);
    mmio_write32(SEC2_FBIF_CTL, data);
    mmio_write32(SEC2_DMACTL, 0);
    mmio_write32(SEC2_RM, 0xb72000a1);
    data = mmio_read32(SEC2_FBIF_TRANSCFG0);
    data = (data & ~0x7) | 0x5;
    mmio_write32(SEC2_FBIF_TRANSCFG0, data);

    /* ---------- 1. РґР°РјРї Р¶РёРІРѕРіРѕ mapper (DMEM 0x680..0x710, NS | SEC) ---------- */
    Print(L"[5] mapper region (DMEM 0x680..0x710) NS | SEC:\n");
    for (i = 0x680; i < 0x710; i += 4) {
        UINT32 vn, vs;
        mmio_write32(SEC2_DMEMC0, i);
        vn = mmio_read32(SEC2_DMEMD0);
        mmio_write32(SEC2_DMEMC0, i | (1 << 28));
        vs = mmio_read32(SEC2_DMEMD0);
        Print(L"[5]   %04x: ns=0x%08x sec=0x%08x\n", i, vn, vs);
    }

    /* ---------- 2. cmd_in Р±СѓС„РµСЂ @0x23D0 (РЅРµ-secure!) в†ђ FRTS cmd ---------- */
    Print(L"[5] cmd_in @0x23D0 <- FRTS cmd (44B, explicit addressing)...\n");
    for (i = 0; i < 11; i++) {
        mmio_write32(SEC2_DMEMC0, 0x23D0 + i * 4);
        mmio_write32(SEC2_DMEMD0, frtsCmd[i]);
    }
    Print(L"[5]   cmd_in[0..5]: ");
    for (i = 0; i < 6; i++) {
        mmio_write32(SEC2_DMEMC0, 0x23D0 + i * 4);
        Print(L"%08x ", mmio_read32(SEC2_DMEMD0));
    }
    Print(L"\n");

    /* ---------- 3. РїРѕСЂС‚-Р·Р°РїРёСЃСЊ init_cmd @0x6C4 (secure-Р·РѕРЅР°!?) ---------- */
    Print(L"[5] port-write init_cmd DMEM[0x6C4] <- 0x15 (FRTS)...\n");
    mmio_write32(SEC2_DMEMC0, 0x6C4);
    mmio_write32(SEC2_DMEMD0, 0x15);
    mmio_write32(SEC2_DMEMC0, 0x6C4);
    Print(L"[5]   ns =0x%08x", mmio_read32(SEC2_DMEMD0));
    mmio_write32(SEC2_DMEMC0, 0x6C4 | (1 << 28));
    Print(L" sec=0x%08x (0x15 = port writes the secure zone!)\n", mmio_read32(SEC2_DMEMD0));

    /* ---------- 4. BROM params + STARTCPU (ucodeId=10, РєР°Рє СЃС‚Р°РґРёСЏ 4) ----- */
    mmio_write32(SEC2_BROM_PARAADDR0, 0x6DC);
    mmio_write32(SEC2_BROM_ENGIDMASK, 1);
    mmio_write32(SEC2_BROM_CURR_UCODE_ID, 10);
    data = mmio_read32(SEC2_MOD_SEL);
    data = (data & ~0xFF) | 0x1;               /* RSA3K */
    mmio_write32(SEC2_MOD_SEL, data);
    mmio_write32(SEC2_BOOTVEC, 0);
    mmio_write32(SEC2_MAILBOX0, (UINT32)(cmp90_meta_low(wprMetaPhys) & 0xFFFFFFFF));
    mmio_write32(SEC2_MAILBOX1, (UINT32)((cmp90_meta_low(wprMetaPhys) >> 32) & 0xFFFFFFFF));
    __asm__ volatile("wbinvd" ::: "memory");
    mmio_write32(SEC2_CPUCTL, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);

    Print(L"[5] STARTCPU (ucodeId=10), polling WPR2 up to 5s (FRTS)...\n");
    for (p = 0; p < 5000; p++) {
        UINT32 lo = mmio_read32(REG_PFB_MMU_WPR2_LO);
        UINT32 hi = mmio_read32(REG_PFB_MMU_WPR2_HI);
        if ((lo & 0xFFFFFFF0) == 0x027FE000 && (hi & 0xFFFFFFF0) == 0x027FEE00) {
            Print(L"[5] *** WPR2 UP lo=0x%08x hi=0x%08x after %d ms - "
                  L"SEC2 ucode executed FRTS! ***\n", lo, hi, p);
            wpr2set = TRUE;
            break;
        }
        if ((p % 1000) == 0)
            Print(L"[5] t=%dms wpr2lo=0x%08x cpu=0x%x dbg=0x%x bcr=0x%x\n",
                  p, lo, mmio_read32(SEC2_CPUCTL), mmio_read32(SEC2_DEBUGINFO),
                  mmio_read32(SEC2_BCR_CTRL));
        uefi_call_wrapper(BS->Stall, 1, 1000);
    }
    Print(L"[5] FRTS result: WPR2=%s lo=0x%08x hi=0x%08x cpu=0x%x dbg=0x%x\n",
          wpr2set ? L"UP" : L"NO",
          mmio_read32(REG_PFB_MMU_WPR2_LO), mmio_read32(REG_PFB_MMU_WPR2_HI),
          mmio_read32(SEC2_CPUCTL), mmio_read32(SEC2_DEBUGINFO));
    /* cmd_out @0x2410 вЂ” ucode РїРёС€РµС‚ СЃСЋРґР° СЂРµР·СѓР»СЊС‚Р°С‚ РєРѕРјР°РЅРґС‹ (РґРёР°РіРЅРѕСЃС‚РёРєР°) */
    Print(L"[5] cmd_out @0x2410: ");
    for (i = 0; i < 4; i++) {
        mmio_write32(SEC2_DMEMC0, 0x2410 + i * 4);
        Print(L"%08x ", mmio_read32(SEC2_DMEMD0));
    }
    Print(L"\n");
    dump_regs(L"[5-frts]");

    /* ---------- 5. SB (init_cmd=0x19 + cmd @0x23D0) ---------- */
    Print(L"[5] SB: init_cmd=0x19 @0x6C4, cmd 24B @0x23D0...\n");
    /* cmd_in <- SB cmd (readVbiosDesc) */
    for (i = 0; i < 6; i++) {
        mmio_write32(SEC2_DMEMC0, 0x23D0 + i * 4);
        mmio_write32(SEC2_DMEMD0, sbCmd[i]);
    }
    mmio_write32(SEC2_DMEMC0, 0x6C4);
    mmio_write32(SEC2_DMEMD0, 0x19);
    mmio_write32(SEC2_BOOTVEC, 0);
    __asm__ volatile("wbinvd" ::: "memory");
    mmio_write32(SEC2_CPUCTL, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);

    {
        UINT32 priv0 = mmio_read32(0x00118128);
        UINT32 privA;
        uefi_call_wrapper(BS->Stall, 1, 500000);
        privA = mmio_read32(0x00118128);
        sbChanged = (privA != priv0);
        Print(L"[5] SB (0x19): privmask 0x%08x -> 0x%08x%s\n",
              priv0, privA, sbChanged ? L" <<< CHANGED (SB fired!)" : L"");
    }
    dump_regs(L"[5-sb]");

    Print(L"[5] result: WPR2=%s SB=%s PLM=0x%08x\n",
          wpr2set ? L"OK" : L"no", sbChanged ? L"OK" : L"no",
          mmio_read32(REG_FEAT_OVR_PLM));

    return wpr2set || sbChanged || is_unlocked();
}

/* ==== Register monitor: key-register snapshots + block sweeps ====
 * Р’С‹РІРѕРґ РґРѕСЃС‚СѓРїРµРЅ РЅР°РїСЂСЏРјСѓСЋ (serial в†’ С„Р°Р№Р») вЂ” СЂРµРіСѓР»СЏСЂРЅРѕ С‡РёС‚Р°РµРј Р’РЎР• РєР»СЋС‡РµРІС‹Рµ
 * СЂРµРіРёСЃС‚СЂС‹: СЃР»РµРїРѕРє + СЃРІРёРїС‹ Р±Р»РѕРєРѕРІ РЅР° РєР°Р¶РґРѕР№ С„Р°Р·Рµ, РїРѕР»Р»РёРЅРі РєР°Р¶РґС‹Рµ 500РјСЃ. */
static void
dump_key_regs(const CHAR16 *tag)
{
    Print(L"\n--- REGS [%s] ---\n", tag);
    Print(L"PLM=0x%08x SS0=0x%08x SS1=0x%08x GFW=0x%08x WPR2lo=0x%08x WPR2hi=0x%08x\n",
        mmio_read32(REG_FEAT_OVR_PLM), mmio_read32(REG_FEAT_OVR_SM_SPD),
        mmio_read32(REG_FEAT_OVR_SM_SPD_1), mmio_read32(REG_GFW_BOOT_OK),
        mmio_read32(REG_PFB_MMU_WPR2_LO), mmio_read32(REG_PFB_MMU_WPR2_HI));
    Print(L"SEC2: cpuctl=0x%08x irq=0x%08x dbg=0x%08x dmactl=0x%08x dmatrfcmd=0x%08x engine=0x%08x bcr=0x%08x\n",
        mmio_read32(SEC2_CPUCTL), mmio_read32(SEC2_IRQSTAT),
        mmio_read32(SEC2_DEBUGINFO), mmio_read32(SEC2_DMACTL),
        mmio_read32(SEC2_DMATRFCMD), mmio_read32(SEC2_ENGINE),
        mmio_read32(SEC2_BCR_CTRL));
    Print(L"RV:   cpuctl=0x%08x tracectl=0x%08x rdidx=0x%08x wtidx=0x%08x\n",
        mmio_read32(NV_FALCON2_SEC_BASE + 0x388),
        mmio_read32(NV_FALCON2_SEC_BASE + 0x400),
        mmio_read32(NV_FALCON2_SEC_BASE + 0x404),
        mmio_read32(NV_FALCON2_SEC_BASE + 0x408));
    Print(L"GSP:  cpuctl=0x%08x engine=0x%08x mbox0=0x%08x mbox1=0x%08x\n",
        mmio_read32(GSP_BASE + 0x100), mmio_read32(GSP_ENGINE),
        mmio_read32(GSP_MAILBOX0), mmio_read32(GSP_MAILBOX1));
    Print(L"PTIMER=0x%08x PMC_BOOT0=0x%08x FBsz=0x%08x\n",
        mmio_read32(NV_PTIMER_TIME_0), mmio_read32(0x00100000),
        mmio_read32(0x00100440));
}

static void
sweep_regs(const CHAR16 *name, UINTN base, UINTN count)
{
    UINTN r;
    Print(L"SWEEP %s (0x%06x, %d regs):\n", name, (UINTN)base, (INTN)count);
    for (r = 0; r < count; r++) {
        UINT32 v = mmio_read32(base + r * 4);
        if (v != 0)
            Print(L"  0x%06x = 0x%08x\n", (UINTN)(base + r * 4), v);
    }
}

static void
sweep_all(const CHAR16 *tag)
{
    Print(L"\n######## SWEEPS [%s] ########\n", tag);
    sweep_regs(L"FEAT_OVR", 0x00823800, 12);
    sweep_regs(L"SEC2", 0x00840000, 256);
    sweep_regs(L"SEC2_FBIF", 0x00840600, 16);
    sweep_regs(L"FALCON2", 0x00841000, 192);
    sweep_regs(L"GSP", 0x00110000, 64);
    sweep_regs(L"GSP_MBOX", 0x00110800, 8);
    sweep_regs(L"PFB_WPR", 0x001FA800, 8);
    sweep_regs(L"GFW", 0x00118200, 16);
    sweep_regs(L"PTIMER", 0x00009400, 8);
}

/* ==== Preload probe: read GSP/SEC2 IMEM+DMEM (NS|SEC views) FIRST ====
 * Must run before ANY engine reset or DMA. Shows whether the VBIOS
 * preload (FWSEC in GSP secure IMEM, SEC2 ucode) is still alive:
 * Р§РёС‚Р°РµРј GSP/SEC2 IMEM+DMEM (NS Рё SEC-РІРёРґС‹) РџР•Р Р’Р«РњР РґРµР№СЃС‚РІРёСЏРјРё РїСЂРёР»РѕР¶РµРЅРёСЏ вЂ”
 * РґРѕ engine-reset'РѕРІ Рё DMA. РћС‚РІРµС‚: Р¶РёРІС‘С‚ Р»Рё РїСЂРµРґР·Р°РіСЂСѓР·РєР° VBIOS (FWSEC РІ GSP
 * secure IMEM, SEC2 ucode) РІРЅСѓС‚СЂРё QEMU/vfio, РёР»Рё vfio/FLR РµС‘ СѓР±РёР». */
#define GSP_IMEMC0   (GSP_BASE + 0x180)
#define GSP_IMEMD0   (GSP_BASE + 0x184)
#define GSP_DMEMC0   (GSP_BASE + 0x1C0)
#define GSP_DMEMD0   (GSP_BASE + 0x1C4)
static void
probe_preload(void)
{
    UINTN i;
    Print(L"\n=== v2.57-4: PRELOAD PROBE (GSP+SEC2 IMEM/DMEM, NS|SEC) ===\n");
    Print(L"[pre] GSP IMEM[0x00..0x2F]:\n");
    for (i = 0; i < 0x30; i += 4) {
        UINT32 vn, vs;
        mmio_write32(GSP_IMEMC0, i);
        vn = mmio_read32(GSP_IMEMD0);
        mmio_write32(GSP_IMEMC0, i | (1 << 28));
        vs = mmio_read32(GSP_IMEMD0);
        Print(L"[pre]   gsp-imem %04x: ns=0x%08x sec=0x%08x\n", i, vn, vs);
    }
    Print(L"[pre] GSP DMEM[0x00..0x2F]:\n");
    for (i = 0; i < 0x30; i += 4) {
        UINT32 vn, vs;
        mmio_write32(GSP_DMEMC0, i);
        vn = mmio_read32(GSP_DMEMD0);
        mmio_write32(GSP_DMEMC0, i | (1 << 28));
        vs = mmio_read32(GSP_DMEMD0);
        Print(L"[pre]   gsp-dmem %04x: ns=0x%08x sec=0x%08x\n", i, vn, vs);
    }
    Print(L"[pre] SEC2 IMEM[0x00..0x2F]:\n");
    for (i = 0; i < 0x30; i += 4) {
        UINT32 vn, vs;
        mmio_write32(SEC2_IMEMC0, i);
        vn = mmio_read32(SEC2_IMEMD0);
        mmio_write32(SEC2_IMEMC0, i | (1 << 28));
        vs = mmio_read32(SEC2_IMEMD0);
        Print(L"[pre]   sec2-imem %04x: ns=0x%08x sec=0x%08x\n", i, vn, vs);
    }
    Print(L"[pre] SEC2 DMEM[0x00..0x2F]:\n");
    for (i = 0; i < 0x30; i += 4) {
        UINT32 vn, vs;
        mmio_write32(SEC2_DMEMC0, i);
        vn = mmio_read32(SEC2_DMEMD0);
        mmio_write32(SEC2_DMEMC0, i | (1 << 28));
        vs = mmio_read32(SEC2_DMEMD0);
        Print(L"[pre]   sec2-dmem %04x: ns=0x%08x sec=0x%08x\n", i, vn, vs);
    }
    Print(L"[pre] GSP BCR=0x%x SEC2 BCR=0x%x (CORE_SELECT: 0=FALCON 1=RISCV)\n",
          mmio_read32(GSP_BASE + 0x668), mmio_read32(SEC2_BCR_CTRL));
}

/* ==== Shortcut probe: do plain host MMIO writes stick? ====
 * If PLM accepts 0xFFFFFFFF written directly from the host side, the
 * whole booter path is unnecessary (unlock = 3 writes). On a locked
 * card the writes bounce back as RO patterns вЂ” costs nothing, saves
 * the full sequence on warm re-runs:
 * РќР• РўР•РЎРўРР РћР’РђР›РћРЎР¬: РїСЂРёР»РёРїР°СЋС‚ Р»Рё Р·Р°РїРёСЃРё PLM/SS0/SS1 СЃ С…РѕСЃС‚Р° (BAR0 MMIO)
 * РЅР°РїСЂСЏРјСѓСЋ, Р±РµР· GSP/booter (V67-С†РµРїРѕС‡РєРё). Р•СЃР»Рё PLM=0xFFFFFFFF РїСЂРёР»РёРїР°РµС‚ вЂ”
 * РІРµСЃСЊ BROM/FWSEC/WPR2 РїСѓС‚СЊ РЅРµ РЅСѓР¶РµРЅ: Р°РЅР»РѕРє = 3 Р·Р°РїРёСЃРё.
 * РџРѕСЂСЏРґРѕРє: open (0xFFFFFFFF) в†’ РµСЃР»Рё РїСЂРёР»РёРїР»Рѕ, SS0/SS1 в†’ РїРѕР»РЅС‹Р№ Р°РЅР»РѕРє.
 * Р•СЃР»Рё РЅРµС‚ вЂ” РґРёР°РіРЅРѕСЃС‚РёС‡РµСЃРєРёРµ Р·РЅР°С‡РµРЅРёСЏ (0x0, 0xFFFFFFFE, 0x11111111) РїСЂРё
 * Р·Р°РєСЂС‹С‚РѕРј PLM вЂ” РЅРёС‡РµРіРѕ РЅРµ С‚РµСЂСЏРµРј. */
static BOOLEAN
direct_write_probe(void)
{
    UINT32 v;

    Print(L"\n--- v2.26: direct FEAT_OVR write (host probe) ---\n");
    mmio_write32(REG_FEAT_OVR_PLM, VAL_PLM_OPEN);
    v = mmio_read32(REG_FEAT_OVR_PLM);
    Print(L"probe: PLM=0x%08x after writing 0xFFFFFFFF (0xFFFFFF8F = write ignored)\n", v);

    mmio_write32(REG_FEAT_OVR_SM_SPD, VAL_SS0_UNLOCKED);
    mmio_write32(REG_FEAT_OVR_SM_SPD_1, VAL_SS1_UNLOCKED);
    Print(L"probe: SS0=0x%08x SS1=0x%08x after writing 0x88888888/0x8\n",
          mmio_read32(REG_FEAT_OVR_SM_SPD), mmio_read32(REG_FEAT_OVR_SM_SPD_1));

    if (is_unlocked()) {
        Print(L"probe: *** DIRECT WRITES WORK - GPU open without booter ***\n");
        return TRUE;
    }

    Print(L"probe: diagnostics (register locked?):\n");
    mmio_write32(REG_FEAT_OVR_PLM, 0x00000000);
    Print(L"probe:   PLM=0x%08x after 0x0 (close)\n", mmio_read32(REG_FEAT_OVR_PLM));
    mmio_write32(REG_FEAT_OVR_PLM, 0xFFFFFFFE);
    Print(L"probe:   PLM=0x%08x after 0xFFFFFFFE (bit0 flip)\n", mmio_read32(REG_FEAT_OVR_PLM));
    mmio_write32(REG_FEAT_OVR_SM_SPD, 0x11111111);
    Print(L"probe:   SS0=0x%08x after 0x11111111\n", mmio_read32(REG_FEAT_OVR_SM_SPD));
    mmio_write32(REG_FEAT_OVR_SM_SPD_1, 0x00000000);
    Print(L"probe:   SS1=0x%08x after 0x0\n", mmio_read32(REG_FEAT_OVR_SM_SPD_1));
    return FALSE;
}

/* ==== Dev experiment: start the RISC-V core directly, bypassing BROM ====
 * Writes BCR CORE_SELECT=RISCV itself and starts the CPU without BROM
 * verification (no FWSEC/WPR2/signature), placing own_code_67 at several
 * IMEM addresses. Historically never opened PLM alone; diagnostic value.
 * v2.11-v2.24: BROM-С…РµРЅРґРѕС„С„ (BOOTVEC+STARTCPU в†’ BROM СЃР°Рј РїРµСЂРµРєР»СЋС‡Р°РµС‚ СЏРґСЂРѕ
 * РІ RISC-V). BROM РѕС‚РєР°Р·С‹РІР°РµС‚СЃСЏ (dbg=0x0, bcr=FALCON) вЂ” РЅРµ РёР·-Р·Р° RM (v2.24),
 * РЅРµ РёР·-Р·Р° РєРѕРЅС‚РµРЅС‚Р° IMEM (v2.23). РќРћР’РђРЇ РіРёРїРѕС‚РµР·Р°: РїРёС€РµРј BCR CORE_SELECT=
 * RISCV РЎРђРњР Рё СЃС‚Р°СЂС‚СѓРµРј СЏРґСЂРѕ РЅР°РїСЂСЏРјСѓСЋ, РјРёРЅСѓСЏ BROM-РІРµСЂРёС„РёРєР°С†РёСЋ (Р±РµР· FWSEC/
 * WPR2/СЃРёРіРЅР°С‚СѓСЂС‹). РќР°С€ CSB-РєРѕРґ СЂР°Р·Р»РѕР¶РµРЅ РїРѕ IMEM (0/0x100/0x1000/0x2000/
 * 0x4000/0x8000). РЎС‚Р°СЂС‚: cpuctl SEC2 (0x840100) Рё/РёР»Рё cpuctl RISC-V (0x841388).
 * РќР°Р±Р»СЋРґР°РµРј РєР°Р¶РґС‹Рµ 500РјСЃ: PLM/SS0/SS1 + trace (0x841404/40C/410). */
static BOOLEAN
riscv_direct_start(void)
{
    UINTN a;
    BOOLEAN opened = FALSE;

    /* (bcr, bootvec, cpu: 0=SEC2 0x840100, 1=RV 0x841388) */
    static const UINT32 try_bcr[] = { 0x111, 0x110, 0x111, 0x110 };
    static const UINT32 try_vec[] = { 0x100, 0x000, 0x100, 0x000 };
    static const UINT32 try_cpu[] = {    0,    0,    1,    1 };

    Print(L"\n--- v2.25: direct RISC-V start (BROM bypass) ---\n");
    for (a = 0; a < 4; a++) {
        UINT32 cpuAddr = try_cpu[a] ? (NV_FALCON2_SEC_BASE + 0x388) : SEC2_CPUCTL;
        UINTN  p;
        UINT32 bcrNow;

        mmio_write32(SEC2_BCR_CTRL, try_bcr[a]);
        {
            UINTN j;
            for (j = 0; j < 16; j++) mmio_read32(SEC2_BCR_CTRL);
        }
        bcrNow = mmio_read32(SEC2_BCR_CTRL);
        mmio_write32(SEC2_BOOTVEC, try_vec[a]);
        mmio_write32(cpuAddr, NV_PFALCON_FALCON_CPUCTL_STARTCPU_TRUE);
        Print(L"riscv: attempt %d: BCR=0x%x (reads 0x%x) BOOTVEC=0x%x cpu=0x%x STARTCPU\n",
              (INTN)a + 1, try_bcr[a], bcrNow, try_vec[a], cpuAddr);

        for (p = 0; p < 4; p++) {   /* 4 Г— 500РјСЃ = 2СЃ */
            uefi_call_wrapper(BS->Stall, 1, 500000);
            dump_key_regs(L"riscv-poll");
            if (mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN) break;
        }
        if (mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN) { opened = TRUE; break; }
    }
    return opened;
}

/* ==== Legacy: GSP-mailbox booter-load command path ====
 * Driver protocol: mailboxes 0x110040/44 = phys(WPR meta), command port
 * 0x110804 (0x554 init, 0x57c booter load; 0x65 = OK, 0x55 = busy).
 * Superseded by direct falcon loading; retained for diagnostics.
 * РџСЂРѕС‚РѕРєРѕР» Windows-РґСЂР°Р№РІРµСЂР° (booter_load 0xb74240):
 *   GSP mailboxes 0x110040/0x110044 = phys(WPR meta) вЂ” Р°СЂРіСѓРјРµРЅС‚ РєРѕРјР°РЅРґС‹
 *   PGSP_MAILBOX 0x110804 = РєРѕРјР°РЅРґР° (0x554 init, 0x57c booter load)
 *   СЃС‚Р°С‚СѓСЃС‹ РІ 0x110804: 0x65 = OK, 0x55 = busy
 * GSP-Р±Р»РѕРє РґРѕСЃС‚СѓРїРµРЅ СЃ С…РѕСЃС‚Р° (v2.10: СЂРµР°Р»СЊРЅС‹Рµ Р·РЅР°С‡РµРЅРёСЏ, РЅРµ 0xBADF),
 * РІ РѕС‚Р»РёС‡РёРµ РѕС‚ SEC2 (Р·Р°Р»РѕС‡РµРЅ PLM). */
static EFI_STATUS
gsp_mailbox_booter_load(UINT64 wprMetaPhys)
{
    UINTN i;
    UINT32 st = 0;

    Print(L"gspmail: WPR meta @0x%lx\n", wprMetaPhys);
    mmio_write32(0x110040, (UINT32)(wprMetaPhys & 0xFFFFFFFF));
    mmio_write32(0x110044, (UINT32)(wprMetaPhys >> 32));

    /* 0x554 вЂ” init */
    Print(L"gspmail: cmd 0x554 (init)...\n");
    mmio_write32(0x110804, 0x554);
    for (i = 0; i < 5000; i++) {
        st = mmio_read32(0x110804);
        if (st == 0x65 || st == 0x55) break;
        uefi_call_wrapper(BS->Stall, 1, 1000);
    }
    Print(L"gspmail: init -> status 0x%08x after %d ms (mbox0=0x%x mbox1=0x%x)\n",
          st, i, mmio_read32(0x110040), mmio_read32(0x110044));
    if (st != 0x65 && st != 0x55)
        Print(L"gspmail: WARNING - init status not 0x65/0x55\n");

    /* 0x57c вЂ” booter load (V67-СЃРёРіРЅР°С‚СѓСЂР° РІ WPR meta) */
    Print(L"gspmail: cmd 0x57c (booter load, V67)...\n");
    mmio_write32(0x110804, 0x57c);
    for (i = 0; i < 5000; i++) {
        st = mmio_read32(0x110804);
        if (st == 0x65 || st == 0x55) break;
        if (mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN) break;
        uefi_call_wrapper(BS->Stall, 1, 1000);
    }
    Print(L"gspmail: load -> status 0x%08x after %d ms (mbox0=0x%x mbox1=0x%x PLM=0x%x)\n",
          st, i, mmio_read32(0x110040), mmio_read32(0x110044),
          mmio_read32(REG_FEAT_OVR_PLM));

    if (mmio_read32(REG_FEAT_OVR_PLM) == VAL_PLM_OPEN)
        return EFI_SUCCESS;
    return EFI_TIMEOUT;
}

/* ==== PCIe Function Level Reset ====
 * Walks the capability list, sets Device Control bit 15. FLR is the ONLY
 * reset that clears a latched WPR2 (direct writes bounce even with PLM
 * open); the unlocked masks/selectors survive it. */
static EFI_STATUS
do_flr(void)
{
    UINT32 capPtr = cfg_read32(0x34) & 0xFF;
    while (capPtr && capPtr < 0x100) {
        UINT32 hdr = cfg_read32(capPtr);
        if ((hdr & 0xFF) == 0x10) {           /* PCIe Express capability */
            UINT16 devctl;                    /* Device Control = cap+0x08 */
            devctl = (UINT16)cfg_read32(capPtr + 0x08);
            cfg_write32(capPtr + 0x08, devctl | (1 << 15));  /* Initiate FLR */
            uefi_call_wrapper(BS->Stall, 1, 200000);  /* 200ms */
            Print(L"FLR: issued (pcie cap @0x%x)\n", capPtr);
            return EFI_SUCCESS;
        }
        capPtr = (hdr >> 8) & 0xFF;
    }
    Print(L"FLR: PCIe capability not found\n");
    return EFI_NOT_FOUND;
}

/* ==== PCIe gen unlock experiments (flag PCIE_GEN_EXPERIMENT) ====
 * Method verified on CMP 170HX/GA100 (cmp170hx-gen2): phase 1 publishes
 * capabilities GPU-side (XVE window, BAR0 base 0x88000), phase 2
 * retrains the link. Offsets cross-checked against upstream regmap
 * dev_nv_pcfg_xve_regmap.h. Retrain happens naturally when the link
 * comes back, so this runs strictly BEFORE any FLR; no MMIO after.
 * Stand finding: a LIVE GSP guards link regs and discards writes вЂ”
 * on real HW phase3 runs pre-OS, before any GSP exists.
 * РњРµС‚РѕРґ РІРµСЂРёС„РёС†РёСЂРѕРІР°РЅ РЅР° CMP 170HX/GA100 (luannanxian/cmp170hx-gen2,
 * upstream amoghmunikote/cmpunlocker РІРµС‚РєР° Gen2): С„Р°Р·Р° 1 вЂ” РїСѓР±Р»РёРєР°С†РёСЏ
 * capability РЅР° GPU-СЃС‚РѕСЂРѕРЅРµ, С„Р°Р·Р° 2 вЂ” СЂРµС‚СЂРµР№РЅ. РЈ РЅРёС… РєР°Р¶РґР°СЏ Р·Р°РїРёСЃСЊ С€Р»Р°
 * С‡РµСЂРµР· РїРµСЂРµР·Р°РїСѓСЃРє SEC2-Р±РѕС‚РµСЂР° (Сѓ RM РЅРµС‚ priv); Сѓ РЅР°СЃ PLM СѓР¶Рµ РѕС‚РєСЂС‹С‚ вЂ”
 * РїРёС€РµРј РЅР°РїСЂСЏРјСѓСЋ РІ XVE-РѕРєРЅРѕ BAR0. РЎРјРµС‰РµРЅРёСЏ СЃРІРµСЂРµРЅС‹ СЃ РѕС„РёС†РёР°Р»СЊРЅРѕР№ regmap:
 * open-gpu-kernel-modules ampere/ga102/dev_nv_pcfg_xve_regmap.h
 * (XVE-РѕРєРЅРѕ GA102 = Р±Р°Р·Р° 0x88000; LINK_CAP@0x84, LC_STATUS@0x88 speed[19:16]
 * width[9:4], CAP2@0xA4, LC2@0xA8 target[3:0], PRIV_MISC_1@0x41C,
 * VSEC@0x60C/0x610, XVE_D0/D4/D8@0xFE8/EC/F0).
 * Р РµС‚СЂРµР№РЅ РїСЂРѕРёСЃС…РѕРґРёС‚ СЃР°Рј РїСЂРё РІРѕСЃСЃС‚Р°РЅРѕРІР»РµРЅРёРё Р»РёРЅРєР° РїРѕСЃР»Рµ FLR вЂ” РїРѕСЌС‚РѕРјСѓ
 * СЃС‚Р°РґРёСЏ СЃС‚СЂРѕРіРѕ Р”Рћ FLR (BAR Р¶РёРІРѕР№), РїРѕСЃС‚-FLR MMIO РЅРµ С‚СЂРѕРіР°РµРј (СѓСЂРѕРєРё v2.87). */
#ifdef PCIE_GEN_EXPERIMENT
#ifndef PCIE_GEN_TARGET
#define PCIE_GEN_TARGET 3   /* 2=Gen2, 3=Gen3, 4=Gen4 вЂ” Р»РµСЃС‚РЅРёС†Р° С‚РµСЃС‚РѕРІ */
#endif

#define XVE_LINK_CAP         0x00088084u
#define XVE_LINK_CTRL_STATUS 0x00088088u
#define XVE_LINK_CAP2        0x000880a4u
#define XVE_LINK_CTRL_2      0x000880a8u
#define XVE_PRIV_MISC_1      0x0008841cu
#define XVE_VSEC_DEVICE      0x0008860cu
#define XVE_VSEC_HIERARCHY   0x00088610u
#define XVE_LTSSM_OVR        0x0008872cu
#define XVE_D0               0x00088fe8u
#define XVE_D4               0x00088fecu
#define XVE_D8               0x00088ff0u

/* v2.93: priv-РґРѕРјРµРЅС‹ PCIe-Р±Р»РѕРєР°. FEAT_OVR вЂ” Р РћР”РќРћР• СЃРµРјРµР№СЃС‚РІРѕ РЅР°С€РёС…
 * PLM(0x823804)/SS0(0x82381C)/SS1(0x823820); Сѓ GA100 РІ СЌС‚РѕР№ Р¶Рµ СЃС‚СЂР°РЅРёС†Рµ
 * СЃРёРґРёС‚ FEAT_OVR_ECC_PLM=0x00823800. OPT_* вЂ” fuse-shadow СЂРµРіРёСЃС‚СЂС‹
 * СЃ Р±РёС‚Р°РјРё РїРѕРґРґРµСЂР¶РёРІР°РµРјС‹С… gen (РёРјРµРЅР° РёР· РїР°С‚С‡Р° 0007 GA100).
 * XP3G вЂ” РїСЂРёРІР°С‚РЅС‹Р№ РґРѕРјРµРЅ PCIe IP (СЃРјРµС‰РµРЅРёСЏ GA100, СЂРµРіРёРѕРЅ РІР°Р»РёРґРµРЅ РЅР°
 * GA102 РїРѕ regmap 0x8E000-0x8EFFC). */
#define PCIE_FEAT_OVR_ECC    0x00823800u
#define PCIE_OPT_MAGIC       0x00820520u
#define PCIE_OPT_GEN23       0x0082057cu
#define PCIE_OPT_GEN3        0x00820580u
/* v2.95: OPTB вЂ” priv-РґРѕРјРµРЅ СЃС‚СЂР°РЅРёС†С‹ 0x82xxxx (Сѓ GA100: 10 СЂРµРіРѕРІ D0..F4=FF) */
#define PCIE_OPTB_BASE       0x008200d0u
#define PCIE_OPTB_COUNT      10u
/* v2.96: СЂРµРіРёСЃС‚СЂС‹ РёР· СЂР°Р±РѕС‡РµРіРѕ CMP90-РїР°С‚С‡Р° (GA102, device 0x20B0):
 * FUSE_OVERRIDE вЂ” СЃРЅСЏС‚РёРµ fuse-Р»РѕРєР° PCIe gen (С‚Р° Р¶Рµ FEAT_OVR-СЃС‚СЂР°РЅРёС†Р°,
 * С‡С‚Рѕ PLM/SS0/SS1!), LINK_CONTROL/LINK_SPEED вЂ” PL-Р±Р»РѕРє РєР°Рє Сѓ GA100 */
#define PCIE_FUSE_OVERRIDE   0x00823810u
#define PCIE_LINK_CONTROL    0x0008c000u
#define PCIE_LINK_SPEED_CFG  0x0008c040u
#define PCIE_XP3G_PLM0       0x0008e1b0u
#define PCIE_XP3G_OVR0       0x0008e110u
#define PCIE_XP3G_VAL0       0x0008e120u
#define PCIE_XP3G_OVR3       0x0008e11cu
#define PCIE_XP3G_VAL3       0x0008e12cu

static int pcie_gen_fails;

static void
pcie_gen_status(const CHAR16 *tag)
{
    UINT32 st = mmio_read32(XVE_LINK_CTRL_STATUS);
    Print(L"pcie-gen %s: LNKSTA=0x%08x speed=%d width=%d CAP=0x%08x CAP2=0x%08x LC2=0x%08x\n",
          tag, st, (st >> 16) & 0xF, (st >> 4) & 0x3F,
          mmio_read32(XVE_LINK_CAP), mmio_read32(XVE_LINK_CAP2),
          mmio_read32(XVE_LINK_CTRL_2));
}

static void
pcie_gen_wr_verify(UINTN off, UINT32 want, const CHAR16 *name)
{
    UINT32 rd;
    mmio_write32(off, want);
    rd = mmio_read32(off);
    if (rd != want) {
        pcie_gen_fails++;
        Print(L"pcie-gen: FAIL %s(0x%06x): want=0x%08x got=0x%08x\n",
              name, off, want, rd);
    } else {
        Print(L"pcie-gen: ok %s=0x%08x\n", name, rd);
    }
}

static void
pcie_gen_unlock_debug(UINT64 wprMetaPhys, UINT64 ucodePhys, UINT64 v67Phys)
{
    UINT32 v;
    EFI_STATUS st;

    Print(L"\n=== pcie-gen: PCIe Gen%d unlock (v2.97 booter-write) ===\n",
          PCIE_GEN_TARGET);
    pcie_gen_fails = 0;
    pcie_gen_status(L"pre ");

    /* РЁР°Рі 0 (v2.97): СЃРЅСЏС‚РёРµ fuse-Р»РѕРєР° Р§Р•Р Р•Р— Р‘РћРўР•Р  (falcon priv, РєР°Рє
     * kgspCmp90RefillPayload Сѓ РґСЂР°Р№РІРµСЂР°): РїР°С‚С‡РёРј {value@0xf948,
     * addr@0xf960} РІ РєРѕРїРёРё V67-payload РІ РћР—РЈ Рё РіРѕРЅРёРј РІС‚РѕСЂРѕР№ РїСЂРѕРіРѕРЅ Р±РѕС‚РµСЂР°.
     * booter_load_v67 СЃР°Рј РґРµР»Р°РµС‚ РїРѕР»РЅС‹Р№ СЂРµСЃРµС‚ SEC2 РЅР° РІС…РѕРґРµ. */
    if (v67Phys && ucodePhys) {
        volatile UINT32 *pv = (volatile UINT32 *)(UINTN)(v67Phys + 0xf948);
        volatile UINT32 *pa = (volatile UINT32 *)(UINTN)(v67Phys + 0xf960);
        Print(L"pcie-gen: v97: payload value@0xf948=0x%08x addr@0xf960=0x%08x\n",
              *pv, *pa);
        *pv = 0x00000000u;
        *pa = PCIE_FUSE_OVERRIDE;
        Print(L"pcie-gen: booter#2 (PCIE_FUSE=0)...\n");
        st = booter_load_v67(wprMetaPhys, ucodePhys);
        Print(L"pcie-gen: booter#2: %r, FUSE_OVR=0x%08x (want 0)\n",
              st, mmio_read32(PCIE_FUSE_OVERRIDE));
    } else {
        Print(L"pcie-gen: v97: no payload context - booter write skipped\n");
    }

    /* v2.93: РґР°РјРї fuse-shadow СЃС‚СЂР°РЅРёС†С‹ FEAT_OVR/OPT (СЂРѕРґРЅСЏ PLM/SS0/SS1).
     * OPT_MAGIC РґРѕР»Р¶РµРЅ РїРѕРєР°Р·Р°С‚СЊ СЃРёРіРЅР°С‚СѓСЂСѓ, РµСЃР»Рё OPT-space Р¶РёРІС‘С‚ С‚СѓС‚ Р¶Рµ. */
    Print(L"pcie-gen: FEAT_OVR[0x823800..04]=0x%08x/0x%08x  SS0=0x%08x SS1=0x%08x\n",
          mmio_read32(PCIE_FEAT_OVR_ECC), mmio_read32(REG_FEAT_OVR_PLM),
          mmio_read32(REG_FEAT_OVR_SM_SPD), mmio_read32(REG_FEAT_OVR_SM_SPD_1));
    Print(L"pcie-gen: OPT_MAGIC(0x820520)=0x%08x GEN23(0x82057c)=0x%08x GEN3(0x820580)=0x%08x\n",
          mmio_read32(PCIE_OPT_MAGIC), mmio_read32(PCIE_OPT_GEN23),
          mmio_read32(PCIE_OPT_GEN3));

    /* РЁР°Рі 1 (v2.95): OPTB priv-РґРѕРјРµРЅ СЃС‚СЂР°РЅРёС†С‹ 0x82xxxx вЂ” РєР°Рє Сѓ GA100,
     * 10 СЂРµРіРёСЃС‚СЂРѕРІ 0x8200D0..F4 = FF. РћС‚РєСЂС‹РІР°РµС‚ OPT/fuse-shadow Р·Р°РїРёСЃРё. */
    {
        UINTN i;
        for (i = 0; i < PCIE_OPTB_COUNT; i++)
            pcie_gen_wr_verify(PCIE_OPTB_BASE + i * 4, 0xFFFFFFFFu, L"OPTB");
    }
    /* РЁР°Рі 1b: FEAT_OVR ECC-СЃС‚СЂР°РЅРёС†Р° + XP3G PCIe IP (v2.93, СЂРµС‚СЂР°Р№) */
    pcie_gen_wr_verify(PCIE_FEAT_OVR_ECC, 0xFFFFFFFFu, L"FEAT_OVR_ECC");
    {
        int i;
        for (i = 0; i < 4; i++)
            pcie_gen_wr_verify(PCIE_XP3G_PLM0 + i * 4, 0xFFFFFFFFu, L"XP3G_PLM");
    }
    /* XP3G overrides РєР°Рє Сѓ GA100: OVR0=1/VAL0=0, OVR3=4/VAL3=0x00200000 */
    pcie_gen_wr_verify(PCIE_XP3G_VAL0, 0x00000000u, L"XP3G_VAL0");
    pcie_gen_wr_verify(PCIE_XP3G_OVR0, 0x00000001u, L"XP3G_OVR0");
    pcie_gen_wr_verify(PCIE_XP3G_VAL3, 0x00200000u, L"XP3G_VAL3");
    pcie_gen_wr_verify(PCIE_XP3G_OVR3, 0x00000004u, L"XP3G_OVR3");

    /* РЁР°Рі 2 (v2.95): OPT-Р±РёС‚С‹ gen вЂ” GA100 РєР»Р°Р» GEN23=0; РїСЂРѕР±СѓРµРј Рё GEN3=0.
     * Р­С‚Рѕ fuse-shadow вЂ” С‚Р° Р¶Рµ СЃРµРјСЊСЏ, С‡С‚Рѕ SS0/SS1, РјРѕР¶РµС‚ РїСЂРёРЅСЏС‚СЊ Р·Р°РїРёСЃСЊ. */
    pcie_gen_wr_verify(PCIE_OPT_GEN23, 0x00000000u, L"OPT_GEN23");
    pcie_gen_wr_verify(PCIE_OPT_GEN3, 0x00000000u, L"OPT_GEN3");

    /* РЁР°Рі 2: priv-РґРѕРјРµРЅС‹ XVE (РєР°Рє Сѓ GA100: XVE_D0/D4/D8 = FF) вЂ” РїРѕРІС‚РѕСЂРЅРѕ,
     * СѓР¶Рµ РїРѕСЃР»Рµ РѕС‚РєСЂС‹С‚РёСЏ РґРѕРјРµРЅРѕРІ С€Р°РіР° 1 */
    mmio_write32(XVE_D0, 0xFFFFFFFFu);
    mmio_write32(XVE_D4, 0xFFFFFFFFu);
    mmio_write32(XVE_D8, 0xFFFFFFFFu);
    Print(L"pcie-gen: XVE_D0/D4/D8 = 0x%x/0x%x/0x%x\n",
          mmio_read32(XVE_D0), mmio_read32(XVE_D4), mmio_read32(XVE_D8));

    /* PRIV_MISC_1: set bits(11|13), clear bits(12|14) вЂ” СЃРµРјР°РЅС‚РёРєР° GA100 */
    v = mmio_read32(XVE_PRIV_MISC_1);
    pcie_gen_wr_verify(XVE_PRIV_MISC_1,
                       (v | (1u << 11) | (1u << 13)) & ~((1u << 12) | (1u << 14)),
                       L"PRIV_MISC_1");

    /* VSEC_HIERARCHY: clear bit12, set bit0 */
    v = mmio_read32(XVE_VSEC_HIERARCHY);
    pcie_gen_wr_verify(XVE_VSEC_HIERARCHY, (v & ~(1u << 12)) | 1u,
                       L"VSEC_HIERARCHY");

    /* VSEC_DEVICE: set bit0 */
    v = mmio_read32(XVE_VSEC_DEVICE);
    pcie_gen_wr_verify(XVE_VSEC_DEVICE, v | 1u, L"VSEC_DEVICE");

    /* LINK_CAP: MAX_LINK_SPEED[3:0] = target */
    v = mmio_read32(XVE_LINK_CAP);
    pcie_gen_wr_verify(XVE_LINK_CAP, (v & ~0xFu) | PCIE_GEN_TARGET, L"LINK_CAP");

    /* LINK_CAP2: РєР°Рє GA100 0x2в†’0x6 (set bits 1|2) */
    v = mmio_read32(XVE_LINK_CAP2);
    pcie_gen_wr_verify(XVE_LINK_CAP2, v | 0x6u, L"LINK_CAP2");

    /* LINK_CTRL_2: TARGET_LINK_SPEED = target + Р±РёС‚С‹ [19:16]=F РєР°Рє Сѓ GA100 */
    v = mmio_read32(XVE_LINK_CTRL_2);
    pcie_gen_wr_verify(XVE_LINK_CTRL_2,
                       (v & ~0xFu) | PCIE_GEN_TARGET | 0x000F0000u,
                       L"LINK_CTRL_2");

    /* РЁР°Рі 2b (v2.96): Р“Р›РђР’РќРђРЇ РџР РћР‘Рђ вЂ” СЂРµРіРёСЃС‚СЂС‹ РёР· СЂР°Р±РѕС‡РµРіРѕ CMP90-РїР°С‚С‡Р°.
     * FUSE_OVERRIDE=0 СЃРЅРёРјР°РµС‚ fuse-Р»РѕРє gen; LINK_CONTROL=target РІС‹Р±РёСЂР°РµС‚
     * СЃРєРѕСЂРѕСЃС‚СЊ. РћР±Р° РїРёС€СѓС‚СЃСЏ С…РѕСЃС‚РѕРј РџРћРЎР›Р• РѕС‚РєСЂС‹С‚РёСЏ PLM (Сѓ РЅР°СЃ РѕРЅ РѕС‚РєСЂС‹С‚). */
    pcie_gen_wr_verify(PCIE_FUSE_OVERRIDE, 0x00000000u, L"PCIE_FUSE_OVR");
    pcie_gen_wr_verify(PCIE_LINK_CONTROL, (UINT32)PCIE_GEN_TARGET,
                       L"LINK_CONTROL");
    Print(L"pcie-gen: LINK_SPEED_CFG(0x8c040)=0x%08x\n",
          mmio_read32(PCIE_LINK_SPEED_CFG));

    /* РЁР°Рі 3 (v2.95): С„РѕР»Р±СЌРє вЂ” Р·Р°РїРёСЃСЊ Link Cap С‡РµСЂРµР· РҐРћРЎРўРћР’РћР• РєРѕРЅС„РёРі-
     * РїСЂРѕСЃС‚СЂР°РЅСЃС‚РІРѕ. XVE-Р·РµСЂРєР°Р»Рѕ С€Р°СЂРёС‚ СЃРјРµС‰РµРЅРёСЏ СЃ cfg (Link Cap = pcie_cap
     * +0x0C); РІРґСЂСѓРі cfg-Р·Р°РїРёСЃСЊ С…РѕСЃС‚Р° РѕР±СЃР»СѓР¶РёРІР°РµС‚СЃСЏ РјРёРЅСѓСЏ MMIO-РіРµР№С‚. */
    {
        UINT32 capPtr = cfg_read32(0x34) & 0xFF, lnkcapOff = 0, cur;
        while (capPtr && capPtr < 0x100) {
            UINT32 hdr = cfg_read32(capPtr);
            if ((hdr & 0xFF) == 0x10) { lnkcapOff = capPtr + 0x0C; break; }
            capPtr = (hdr >> 8) & 0xFF;
        }
        if (lnkcapOff) {
            cur = cfg_read32(lnkcapOff);
            Print(L"pcie-gen: host-cfg LNKCAP(0x%02x)=0x%08x\n", lnkcapOff, cur);
            cfg_write32(lnkcapOff, (cur & ~0xFu) | PCIE_GEN_TARGET);
            Print(L"pcie-gen: host-cfg LNKCAP post=0x%08x (want max_speed=%d)\n",
                  cfg_read32(lnkcapOff), PCIE_GEN_TARGET);
        } else {
            Print(L"pcie-gen: host-cfg: PCIe capability not found\n");
        }
    }

    Print(L"pcie-gen: LTSSM_OVR(0x8872c)=0x%08x (read-only)\n",
          mmio_read32(XVE_LTSSM_OVR));

    pcie_gen_status(L"post");
    Print(L"pcie-gen: done, fail=%d (retrain - on link recovery after FLR)\n",
          pcie_gen_fails);
}
#endif /* PCIE_GEN_EXPERIMENT */

/* ==== gsp_ga10x.bin loader via SimpleFileSystem (LEGACY helper) ====
 * The main flow reads the firmware with raw BlockIo instead вЂ” SFS
 * operations hang on some AMI firmwares (see preload_bootmgfw). */
static EFI_STATUS
read_fwimage(EFI_HANDLE DeviceHandle, UINT8 **pOut, UINTN *pSize)
{
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FS = NULL;
    EFI_FILE_PROTOCOL *Root = NULL, *File = NULL;
    EFI_STATUS Status;
    UINT8 *Buf = NULL;
    UINTN BufSize = 0;
    static EFI_GUID FsGuid = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    static EFI_GUID FileInfoGuid = EFI_FILE_INFO_ID;

    Status = uefi_call_wrapper(BS->HandleProtocol, 3, DeviceHandle,
                               &FsGuid, (VOID**)&FS);
    if (EFI_ERROR(Status)) { Print(L"fw: no FS: %r\n", Status); return Status; }

    Status = uefi_call_wrapper(FS->OpenVolume, 2, FS, &Root);
    if (EFI_ERROR(Status)) { Print(L"fw: OpenVolume: %r\n", Status); return Status; }

    Status = uefi_call_wrapper(Root->Open, 5, Root, &File, L"\\gsp_ga10x.bin", EFI_FILE_MODE_READ, 0);
    if (EFI_ERROR(Status)) { Print(L"fw: \\gsp_ga10x.bin: %r\n", Status); return Status; }

    /* СЂР°Р·РјРµСЂ С„Р°Р№Р»Р° */
    {
        EFI_FILE_INFO *Info = NULL;
        UINTN InfoSize = sizeof(EFI_FILE_INFO) + 256;
        Info = AllocatePool(InfoSize);
        if (!Info) return EFI_OUT_OF_RESOURCES;
        Status = uefi_call_wrapper(File->GetInfo, 4, File, &FileInfoGuid, &InfoSize, Info);
        if (EFI_ERROR(Status)) { FreePool(Info); return Status; }
        BufSize = Info->FileSize;
        FreePool(Info);
    }
    if (BufSize == 0 || BufSize > 0x6000000ULL) {  /* РґРѕ 96MB */
        Print(L"fw: suspicious size %d\n", BufSize);
        return EFI_LOAD_ERROR;
    }

    Buf = AllocatePool(BufSize);
    if (!Buf) { Print(L"fw: no mem\n"); return EFI_OUT_OF_RESOURCES; }

    /* Р§РёС‚Р°РµРј С‡Р°РЅРєР°РјРё РїРѕ 2РњР‘ (РЅРµРєРѕС‚РѕСЂС‹Рµ РїСЂРѕС€РёРІРєРё СЂРµР¶СѓС‚ Read РґРѕ РјР°Р»РѕРіРѕ СЂР°Р·РјРµСЂР°;
     * 84РњР‘ РѕРґРЅРёРј РІС‹Р·РѕРІРѕРј РјРѕР¶РµС‚ РІРёСЃРµС‚СЊ). РџСЂРѕРіСЂРµСЃСЃ РєР°Р¶РґС‹Рµ 16РњР‘. */
    {
        UINTN total = 0;
        UINTN chunk = 0x200000;   /* 2MB */
        while (total < BufSize) {
            UINTN rd = (BufSize - total < chunk) ? (BufSize - total) : chunk;
            Status = uefi_call_wrapper(File->Read, 3, File, &rd, Buf + total);
            if (EFI_ERROR(Status)) {
                Print(L"fw: read err @%d: %r\n", total, Status);
                return EFI_LOAD_ERROR;
            }
            if (rd == 0) {
                Print(L"fw: EOF before end of file (%d/%d)\n", total, BufSize);
                return EFI_LOAD_ERROR;
            }
            total += rd;
            if ((total & 0xFFFFFF) == 0 || total >= BufSize)
                Print(L"fw: ... %d / %d MB\n", (total >> 20), (BufSize >> 20));
        }
    }
    uefi_call_wrapper(File->Close, 1, File);
    *pOut = Buf;
    *pSize = BufSize;
    Print(L"fw: read %d bytes gsp_ga10x.bin\n", BufSize);
    return EFI_SUCCESS;
}

/* ==== radix3 page-table builder (generic form) ====
 * NOTE: efi_main() builds the table inline following the exact driver
 * layout (root + L1 + nL2 pages + data); this generic variant is kept
 * for reference/experiments only. */
static UINT64
build_radix3(UINT8 *Buf, UINT64 physBase, const UINT8 *Data, UINT64 size)
{
    /* 4 СѓСЂРѕРІРЅСЏ; СЂР°Р·РјРµСЂ РґР°РЅРЅС‹С… СЃС‚СЂР°РЅРёС†Р°РјРё */
    UINT64 n3 = (size + RADIX_PAGE_SIZE - 1) >> RADIX_PAGE_LOG2;
    UINT64 n2 = (n3 - 1) / RADIX_ENTRIES + 1;
    UINT64 n1 = (n2 - 1) / RADIX_ENTRIES + 1;
    UINT64 off1 = (1ULL) << RADIX_PAGE_LOG2;                 /* L1 PDEs (L0=1 СЃС‚СЂР°РЅРёС†Р°) */
    UINT64 off2 = (1ULL + n1) << RADIX_PAGE_LOG2;            /* L2 PTEs */
    UINT64 off3 = (1ULL + n1 + n2) << RADIX_PAGE_LOG2;       /* РґР°РЅРЅС‹Рµ */
    UINT64 i;

    if (n1 != 1) { Print(L"radix3: n1=%d (expected 1)\n", n1); return 0; }

    /* L0 PDE в†’ СЃС‚СЂР°РЅРёС†Р° L1 */
    *(UINT64*)(Buf + 0) = physBase + off1;
    /* L1 PDEs в†’ СЃС‚СЂР°РЅРёС†С‹ L2 */
    for (i = 0; i < n2; i++)
        *(UINT64*)(Buf + off1 + i*8) = physBase + off2 + i * RADIX_PAGE_SIZE;
    /* L2 PTEs в†’ СЃС‚СЂР°РЅРёС†С‹ РґР°РЅРЅС‹С… */
    for (i = 0; i < n3; i++)
        *(UINT64*)(Buf + off2 + i*8) = physBase + off3 + i * RADIX_PAGE_SIZE;
    /* РґР°РЅРЅС‹Рµ */
    CopyMem(Buf + off3, Data, size);

    Print(L"radix3: n3=%d n2=%d off3=0x%x total=0x%x\n", n3, n2, off3,
          off3 + (n3 << RADIX_PAGE_LOG2));
    return off3 + (n3 << RADIX_PAGE_LOG2);
}

/* ==== WPR meta construction вЂ” exact driver geometry ====
 * Formulas replicated from kgspPopulateWprMeta_TU102 (610.43.03).
 * fbSize proof: a working unlock's dmesg shows frts_offset=0x27fe00000,
 * back-solving to fbSize=0x280000000 (10 GB) with 1 MB PRAMIN and 1 MB
 * FRTS. An earlier fbSize 16x smaller gave garbage layout and the
 * booter bailed before touching the signature (halt 0x780009). Heap
 * size must be EXACTLY 0x7F00000 per live-driver dump вЂ” recomputing it
 * after alignment inflated the value and broke the layout (exit 0x91).=
 * Р¤РѕСЂРјСѓР»С‹ РёР· kgspPopulateWprMeta_TU102 (610.43.03).
 * Р”РћРљРђР—РђРўР•Р›Р¬РЎРўР’Рћ fbSize: dmesg СЂР°Р±РѕС‡РµРіРѕ Р°РЅР»РѕРєР° frts_offset=0x27fe00000 в†’
 * gspFwWprEnd=frtsOffset+frtsSize=0x27FF00000, vgaWorkspaceOffset+PRAMIN:
 * fbSize = 0x280000000 (10GB), PRAMIN = 1MB, frtsSize = 1MB (GA102).
 * РЎС‚Р°СЂС‹Р№ fbSize=0x28000000 (640MB!) Р±С‹Р» РІ 16 СЂР°Р· РјРµРЅСЊС€Рµ вЂ” СЂР°СЃРєР»Р°РґРєР° РјСѓСЃРѕСЂРЅР°СЏ,
 * booter РІР°Р»РёР»СЃСЏ (v2.13: halt СЃ DEBUGINFO=0x780009 РґРѕ РѕР±СЂР°Р±РѕС‚РєРё СЃРёРіРЅР°С‚СѓСЂС‹). */
/* v2.78: 1 = РЎРўРћРљРћР’Р«Р™ С‚РµСЃС‚ (РЅР°СЃС‚РѕСЏС‰Р°СЏ РїРѕРґРїРёСЃСЊ .fwsignature_ga10x РёР· fw-РєРѕРЅС‚РµР№РЅРµСЂР°,
 * sizeOfSignature=0x1000); 0 = V67-СЌРєСЃРїР»РѕР№С‚ (0xFA00). РћРґРёРЅ РїСЂРѕРіРѕРЅ = РѕРґРЅР° РїРµСЂРµРјРµРЅРЅР°СЏ. */
static UINTN cmp90_stockSig = 0;
/* v2.79: 1 = РїСЂРѕРїСѓСЃРєР°С‚СЊ mapper-СЃС‚Р°РґРёСЋ [5] (ucodeId=10 РЅР° SEC2 вЂ” РќР•Рў РІ СЂРµР°Р»СЊРЅРѕРј
 * С„Р»РѕСѓ РґСЂР°Р№РІРµСЂР°; РµС‘ abort-РїСЂРѕРіРѕРЅС‹ РјРѕРіСѓС‚ РѕСЃС‚Р°РІР»СЏС‚СЊ РѕСЃС‚Р°С‚РєРё РІ BROM-Р±Р»РѕРєРµ) */
static UINTN cmp90_skipMapper = 1;
/* v2.81: Р±РёСЃРµРєС†РёСЏ abort-С‚РѕС‡РєРё. 1 = РїРѕСЂС‚РёС‚СЊ magic РІ meta (РµСЃР»Рё exit-РєРѕРґ
 * РёР·РјРµРЅРёС‚СЃСЏ СЃ 0x2 вЂ” Р±РѕС‚РµСЂ Р”РћРҐРћР”РРў РґРѕ С‡С‚РµРЅРёСЏ meta Рё 0x2 РІРѕР·РЅРёРєР°РµС‚ РїРѕР·Р¶Рµ) */
static UINTN cmp90_corruptMeta = 0;

static void
build_wpr_meta(GspFwWprMeta *m, UINT64 elfPhys, UINT64 elfSize,
               UINT64 sigPhys, UINT64 fbSize, UINT64 blPhys, UINT64 blSize)
{
    UINT64 wprEnd;
    const UINT64 MB = 0x100000ULL;

    SetMem(m, sizeof(*m), 0);
    m->magic    = GSP_FW_WPR_META_MAGIC;
    m->revision = GSP_FW_WPR_META_REVISION;

    m->sysmemAddrOfRadix3Elf = elfPhys;
    m->sizeOfRadix3Elf       = elfSize;

    m->sysmemAddrOfSignature = sigPhys;
    m->sizeOfSignature = cmp90_stockSig ? 0x1000ULL : (UINT64)V67_SIZE;

    /* --- BL (GspRmBoot): СЃРёРіРЅР°С‚СѓСЂР° (V67) РІРµСЂРёС„РёС†РёСЂСѓРµС‚СЃСЏ РџР Р Р·Р°РіСЂСѓР·РєРµ BL! ---
     * РћС„С„СЃРµС‚С‹ РџРћР”РўР’Р•Р Р–Р”Р•РќР« Р¶РёРІС‹Рј РґСЂР°Р№РІРµСЂРѕРј (2026-08-21, WPR meta РґР°РјРї):
     * bootloaderCodeOffset=0x1800, bootloaderDataOffset=0x800,
     * bootloaderManifestOffset=0x0. (РџСЂР°РІРєР° v2.47 РЅР° 0x1000 Р±С‹Р»Р° РЅРµРІРµСЂРЅР° вЂ”
     * РґРµРєРѕРґ desc РґР°Р» СЃРґРІРёРі; Р¶РёРІРѕР№ РґР°РјРї вЂ” РёСЃС‚РёРЅР°.) */
    m->sysmemAddrOfBootloader = blPhys;
    m->sizeOfBootloader       = blSize;
    m->bootloaderCodeOffset   = 0x1800;
    m->bootloaderDataOffset   = 0x800;
    m->bootloaderManifestOffset = 0x0;

    /* --- FB layout (kgspPopulateWprMeta_TU102) --- */
    m->fbSize = fbSize;

    /* CMP90HX: РЅРµС‚ display-fuse в†’ vgaWorkspaceOffset = fbSize - PRAMIN(1MB) */
    m->vgaWorkspaceOffset = fbSize - 0x100000ULL;
    m->vgaWorkspaceSize   = fbSize - m->vgaWorkspaceOffset;   /* 1MB */

    /* End of WPR region, 128KB aligned (wprEndMargin=0 вЂ” РїРѕ frts-РјР°С‚РµРјР°С‚РёРєРµ dmesg) */
    wprEnd = m->vgaWorkspaceOffset & ~0x1FFFFULL;
    m->gspFwWprEnd = wprEnd;

    /* FRTS: 1MB РЅР° GA102 (kgspGetFrtsSize). FWSEC-С€Р°Рі РЅРµ РІС‹РїРѕР»РЅСЏРµРј, РЅРѕ СЂРµРіРёРѕРЅ
     * Р·Р°СЏРІР»СЏРµРј РІ meta вЂ” booter РІР°Р»РёРґРёСЂСѓРµС‚ СЂР°СЃРєР»Р°РґРєСѓ РїРѕ СЌС‚РёРј РїРѕР»СЏРј */
    m->frtsSize   = 0x100000ULL;
    m->frtsOffset = m->gspFwWprEnd - m->frtsSize;    /* 0x27FE00000 */

    m->bootBinOffset = (m->frtsOffset - blSize) & ~0xFFFULL;  /* ALIGN_DOWN(4K) */

    /* Start of ELF (radix3), 64KB align */
    m->gspFwOffset = (m->bootBinOffset - elfSize) & ~0xFFFFULL;

    /* v2.63: РўРћР§РќР«Р• С„РѕСЂРјСѓР»С‹ kgspPopulateWprMeta_TU102 (РґР°РјРї Р¶РёРІРѕРіРѕ РґСЂР°Р№РІРµСЂР°:
     * heap 0x272e00000-0x27acfffff size 0x7f00000, wprStart 0x272d00000,
     * nonWpr 0x272c00000/0x100000, flags=CLOCK_BOOST|0x1). Р Р°РЅСЊС€Рµ heap Р±С‹Р»
     * 1MB РІРјРµСЃС‚Рѕ 127MB в†’ Р±РѕС‚РµСЂ РѕС‚Р±СЂР°РєРѕРІС‹РІР°Р» meta в†’ exit 0x91!
     * v2.73: heapSize = Р РћР’РќРћ 0x7f00000 (Р¶РёРІРѕР№ РґР°РјРї), Р‘Р•Р— РїРµСЂРµС‡РµС‚Р° РїРѕСЃР»Рµ
     * РІС‹СЂР°РІРЅРёРІР°РЅРёСЏ offset вЂ” Сѓ РґСЂР°Р№РІРµСЂР° РјРµР¶РґСѓ heap-end (0x27ad00000) Рё
     * gspFwOffset (0x27ada0000) РіСЌРї 0xA0000; РЅР°С€ РїРµСЂРµС‡РµС‚ СЂР°Р·РґСѓРІР°Р» heap РґРѕ
     * 0x7fa0000 Рё Р»РѕРјР°Р» СЂР°СЃРєР»Р°РґРєСѓ.
     * v62: heap дѕќиµ– FB size вЂ” 0x7F00000 жЇ 10GB(CMP90HX) е®ћжµ‹пј›40HX 8GB
     * зљ„ log53 зњџи§Ј dmesg жѕз¤є gspFwHeap=0x1f7900000+0x6900000 в†’ 8GB еЌЎ
     * heap = 0x6900000гЂ‚жЊ‰ fbSize йЂ‰еЂјгЂ‚ */
    m->gspFwHeapSize   = (fbSize == 0x280000000ULL) ? 0x7F00000ULL   /* 10 GiB */
                       : (fbSize == 0x500000000ULL) ? 0xFE00000ULL   /* 20 GiB */
                                                   : 0x6900000ULL;   /* 8 GiB */
    m->gspFwHeapOffset = (m->gspFwOffset - m->gspFwHeapSize) & ~(MB - 1);
    m->gspFwWprStart   = m->gspFwHeapOffset - MB;     /* wprMetaSize = 1MB */
    m->nonWprHeapSize  = MB;
    m->nonWprHeapOffset = m->gspFwWprStart - MB;
    m->gspFwRsvdStart  = m->nonWprHeapOffset;

    m->bootCount = 0;
    m->verified  = 0;
    m->pmuReservedSize = 0;
    m->gspFwHeapVfPartitionCount = 0;
    m->flags = 0x1;                    /* GSP_FW_FLAGS_CLOCK_BOOST */
}

/* Loader ladder for the BlockIo preload. Windows first: most reporters boot
 * Windows; Debian next вЂ” a v1.1.19 reporter (issue #25, X299/Debian 12)
 * hung because the ladder had Ubuntu but not Debian, and the preload fell
 * through to the (removed) SFS fallback. Paths the firmware itself knows
 * (BootOrder) are tried before this list. */
static const CHAR16 *os_loader_paths[] = {
    L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi",
    L"\\EFI\\debian\\shimx64.efi",
    L"\\EFI\\debian\\grubx64.efi",
    L"\\EFI\\ubuntu\\shimx64.efi",
    L"\\EFI\\ubuntu\\grubx64.efi",
    L"\\EFI\\systemd\\systemd-bootx64.efi",
    L"\\EFI\\BOOT\\bootx64.efi",
};
#define OS_LOADER_PATH_CNT (sizeof(os_loader_paths)/sizeof(os_loader_paths[0]))

/* ==== SFS-free OS loader preload вЂ” own FAT parser over BlockIo ====
 * Some AMI firmwares (X570 GAMING X F37d, X99-E WS) HANG inside
 * SimpleFileSystem calls made from a loaded application вЂ” plain file reads
 * unrelated to the unlock hang there too. BlockIo ReadBlocks is stable
 * (the 84 MB firmware read goes through it). So the OS loader is read into
 * RAM BEFORE the unlock with our own FAT16/FAT32 parser (partition or
 * MBR/GPT -> ESP -> path with LFN); afterwards LoadImage(SourceBuffer) +
 * StartImage hands over without touching SimpleFileSystem at all. */

static UINT8 *g_bmBuf = NULL;
static UINTN g_bmSize = 0;
static EFI_DEVICE_PATH *g_bmDp = NULL;
static const CHAR16 *g_bmPath = NULL;   /* loader path that won, for the log */

static EFI_GUID cmp90BioGuid = EFI_BLOCK_IO_PROTOCOL_GUID;
static UINT8 cmp90EspGuid[16] = { 0x28,0x73,0x2A,0xC1, 0x1F,0xF8, 0xD2,0x11,
                                  0xBA,0x4B, 0x00,0xA0,0xC9,0x3E,0xC9,0x3B };

/* Р°Р»Р»РѕРєР°С‚РѕСЂ-РѕР±С‘СЂС‚РєР° (gnu-efi AllocatePool РёРјРµРµС‚ РґСЂСѓРіСѓСЋ Р°СЂРЅРѕСЃС‚СЊ) */
static VOID *cmp90_alloc(UINTN size)
{
    VOID *p = NULL;
    if (!size) return NULL;
    if (EFI_ERROR(uefi_call_wrapper(BS->AllocatePool, 3, EfiBootServicesData,
                                    size, &p)))
        return NULL;
    return p;
}

static void cmp90_free(VOID *p)
{
    if (p) uefi_call_wrapper(BS->FreePool, 1, p);
}

/* С‡С‚РµРЅРёРµ Р±Р°Р№С‚РѕРІРѕРіРѕ РґРёР°РїР°Р·РѕРЅР° РІРЅСѓС‚СЂРё СЂР°Р·РґРµР»Р° С‡РµСЂРµР· BlockIo */
static EFI_STATUS
cmp90_bio_read(EFI_BLOCK_IO_PROTOCOL *bio, UINT64 lbaPartStart,
               UINT64 byteOff, UINTN size, VOID *dest)
{
    STATIC UINT8 bounce[4096];
    UINT32 bs = bio->Media->BlockSize;
    UINT64 off = byteOff;
    UINT8 *dst = (UINT8 *)dest;

    if (bs == 0 || bs > sizeof(bounce)) return EFI_INVALID_PARAMETER;
    while (size) {
        UINT64 lba = lbaPartStart + off / bs;
        UINTN inBlk = (UINTN)(off % bs);
        UINTN chunk = bs - inBlk;
        EFI_STATUS st;
        if (chunk > size) chunk = size;
        st = uefi_call_wrapper(bio->ReadBlocks, 5, bio, bio->Media->MediaId,
                               lba, bs, bounce);
        if (EFI_ERROR(st)) return st;
        CopyMem(dst, bounce + inBlk, chunk);
        dst += chunk; off += chunk; size -= chunk;
    }
    return EFI_SUCCESS;
}

static BOOLEAN cmp90_eqi(const CHAR16 *a, const CHAR16 *b)
{
    while (*a && *b) {
        CHAR16 ca = *a, cb = *b;
        if (ca >= L'a' && ca <= L'z') ca -= 0x20;
        if (cb >= L'a' && cb <= L'z') cb -= 0x20;
        if (ca != cb) return FALSE;
        a++; b++;
    }
    return *a == *b;
}

/* Geometry of one FAT volume, parsed once from the BPB. FAT16 ESPs are
 * common on Linux installs (mkfs.vfat picks FAT16 below ~260 MB), FAT32 is
 * what Windows setup creates вЂ” both must work or the preload silently
 * gives up and the hangy SFS fallback runs instead. */
typedef struct {
    EFI_BLOCK_IO_PROTOCOL *bio;
    UINT64 lba;             /* partition start LBA */
    UINT32 bps, spc;
    UINT32 fatOff;          /* byte offset of FAT #0 */
    UINT32 dataOff;         /* byte offset of cluster 2 */
    UINT32 rootOff;         /* FAT16 only: fixed root directory region */
    UINT32 rootEnts;        /* FAT16 only: entries in that region */
    UINT32 rootClus;        /* FAT32 only: first cluster of the root dir */
    UINT32 eocMark;         /* end-of-chain marker (0xFFF8 / 0x0FFFFFF8) */
    BOOLEAN fat32;
} Cmp90Fat;

static EFI_STATUS
cmp90_fat_open(EFI_BLOCK_IO_PROTOCOL *bio, UINT64 lbaPartStart, Cmp90Fat *f)
{
    UINT8 bpb[512];
    UINT32 rsvd, nfats, fatsz, rootEnts, rootDirSz;
    EFI_STATUS st = cmp90_bio_read(bio, lbaPartStart, 0, 512, bpb);

    if (EFI_ERROR(st)) return st;
    if (bpb[510] != 0x55 || bpb[511] != 0xAA) return EFI_UNSUPPORTED;

    f->bio = bio;
    f->lba = lbaPartStart;
    f->bps = bpb[11] | (bpb[12] << 8);
    f->spc = bpb[13];
    rsvd     = bpb[14] | (bpb[15] << 8);
    nfats    = bpb[16];
    rootEnts = bpb[17] | (bpb[18] << 8);
    fatsz    = bpb[22] | (bpb[23] << 8);                  /* FAT12/16 */
    if (fatsz == 0) {
        fatsz = bpb[36] | (bpb[37]<<8) | (bpb[38]<<16) | (bpb[39]<<24);
        f->fat32 = TRUE;
    } else {
        f->fat32 = FALSE;
    }
    if (f->bps < 512 || f->bps > 4096 || (f->bps & (f->bps - 1)) ||
        f->spc == 0 || f->spc > 128 || nfats == 0 || nfats > 4 || fatsz == 0)
        return EFI_UNSUPPORTED;

    f->fatOff = rsvd * f->bps;
    rootDirSz = f->fat32 ? 0 : ((rootEnts * 32 + f->bps - 1) / f->bps) * f->bps;
    f->rootOff  = f->fatOff + nfats * fatsz * f->bps;
    f->dataOff  = f->rootOff + rootDirSz;
    f->rootEnts = f->fat32 ? 0 : rootEnts;
    f->rootClus = f->fat32 ? (bpb[44] | (bpb[45]<<8) | (bpb[46]<<16) |
                              (bpb[47]<<24)) : 0;
    f->eocMark  = f->fat32 ? 0x0FFFFFF8u : 0xFFF8u;
    if (f->fat32 && f->rootClus < 2) return EFI_UNSUPPORTED;
    if (!f->fat32 && rootEnts == 0) return EFI_UNSUPPORTED;
    return EFI_SUCCESS;
}

/* next cluster in the chain (FAT32: 32-bit entries, FAT16: 16-bit) */
static EFI_STATUS
cmp90_fat_next(Cmp90Fat *f, UINT32 clus, UINT32 *next)
{
    UINT32 v = 0;
    UINTN w = f->fat32 ? 4 : 2;
    EFI_STATUS st = cmp90_bio_read(f->bio, f->lba, f->fatOff + clus * w,
                                   w, &v);
    if (!EFI_ERROR(st)) *next = f->fat32 ? (v & 0x0FFFFFFFu) : (v & 0xFFFFu);
    return st;
}

/* РїРµСЂРµС‡РёСЃР»РµРЅРёРµ Р·Р°РїРёСЃРµР№ РєР°С‚Р°Р»РѕРіР°: cb РїРѕР»СѓС‡Р°РµС‚ РёРјСЏ (LFN, РёРЅР°С‡Рµ SFN), Р°С‚СЂРёР±СѓС‚,
 * РїРµСЂРІС‹Р№ РєР»Р°СЃС‚РµСЂ Рё СЂР°Р·РјРµСЂ; cb == FALSE вЂ” РѕСЃС‚Р°РЅРѕРІРёС‚СЊ РѕР±С…РѕРґ. dirClus==0 вЂ”
 * РїР»РѕСЃРєРёР№ РєРѕСЂРµРЅСЊ FAT16. */
typedef BOOLEAN (*cmp90_ent_cb)(Cmp90Fat *f, const CHAR16 *name, UINT8 attr,
                                UINT32 firstClus, UINT64 size, VOID *ctx);

static EFI_STATUS
cmp90_fat_dir_enum(Cmp90Fat *f, UINT32 dirClus, cmp90_ent_cb cb, VOID *ctx)
{
    UINT32 clus = dirClus;
    UINTN guard;

    for (guard = 0; guard < 65536; guard++) {
        /* clus == 0 is the FAT16 fixed root directory: a flat region outside
         * the cluster area, so this walk runs exactly once for it. */
        UINTN csz = clus ? (UINTN)f->spc * f->bps : (UINTN)f->rootEnts * 32;
        UINT64 cOff = clus ? f->dataOff + (UINT64)(clus - 2) * f->spc * f->bps
                           : f->rootOff;
        UINT8 *buf;
        UINTN e;
        EFI_STATUS st;
        if (clus && (clus < 2 || clus >= f->eocMark)) return EFI_NOT_FOUND;
        if (!csz) return EFI_NOT_FOUND;
        buf = cmp90_alloc(csz);
        if (!buf) return EFI_OUT_OF_RESOURCES;
        st = cmp90_bio_read(f->bio, f->lba, cOff, csz, buf);
        if (EFI_ERROR(st)) { cmp90_free(buf); return st; }

        {
            CHAR16 lfn[260]; BOOLEAN haveLfn = FALSE;
            for (e = 0; e + 32 <= csz; e += 32) {
                UINT8 *ent = buf + e;
                UINT8 attr = ent[11];
                if (ent[0] == 0x00) { cmp90_free(buf); return EFI_SUCCESS; }
                if (ent[0] == 0xE5) { haveLfn = FALSE; continue; }
                if (attr == 0x0F) {
                    /* LFN-С„СЂР°РіРјРµРЅС‚: seq N С…СЂР°РЅРёС‚ СЃРёРјРІРѕР»С‹ (N-1)*13 .. N*13-1.
                     * Р¤РёР·РёС‡РµСЃРєРёР№ РїРѕСЂСЏРґРѕРє N|0x40, N-1, ..., 1 вЂ” СЂР°СЃРєР»Р°РґРєР°
                     * base=(seq-1)*13 РєРѕСЂСЂРµРєС‚РЅР° РїСЂРё Р»СЋР±РѕРј РїРѕСЂСЏРґРєРµ РїСЂРёС…РѕРґР°.
                     * РџРѕСЃР»Рµ РёРјРµРЅРё РІ С‡Р°РЅРєРµ РёРґС‘С‚ 0x0000, РґР°Р»СЊС€Рµ 0xFFFF вЂ”
                     * cmp90_eqi РѕСЃС‚Р°РЅРѕРІРёС‚СЃСЏ РЅР° С‚РµСЂРјРёРЅР°РЅС‚Рµ РІРЅСѓС‚СЂРё. */
                    UINTN seq = ent[0] & 0x1F;
                    UINTN base, ci;
                    if (seq == 0 || seq > 20) { haveLfn = FALSE; continue; }
                    base = (seq - 1) * 13;
                    for (ci = 0; ci < 13; ci++) {
                        UINTN src;
                        UINT16 ch;
                        if (ci < 5) src = 1 + ci * 2;
                        else if (ci < 11) src = 14 + (ci - 5) * 2;
                        else src = 28 + (ci - 11) * 2;
                        ch = ent[src] | (ent[src + 1] << 8);
                        if (base + ci < 259) lfn[base + ci] = ch;
                    }
                    haveLfn = TRUE;
                    continue;
                }
                /* РѕР±С‹С‡РЅР°СЏ Р·Р°РїРёСЃСЊ РєР°С‚Р°Р»РѕРіР° */
                {
                    CHAR16 nm[260]; BOOLEAN haveName = FALSE;
                    if (haveLfn) {
                        UINTN i;
                        for (i = 0; i < 259 && lfn[i] && lfn[i] != 0xFFFF; i++)
                            nm[i] = lfn[i];
                        nm[i] = 0;
                        haveName = TRUE;
                    }
                    if (!haveName && !(attr & 0x08)) {   /* 0x08 = РјРµС‚РєР° С‚РѕРјР° */
                        UINTN si, sj = 0;
                        for (si = 0; si < 8; si++) {
                            UINT8 c = ent[si];
                            if (c == ' ') break;
                            nm[sj++] = (CHAR16)c;
                        }
                        if (ent[8] != ' ') {
                            nm[sj++] = L'.';
                            for (si = 8; si < 11; si++) {
                                UINT8 c = ent[si];
                                if (c == ' ') break;
                                nm[sj++] = (CHAR16)c;
                            }
                        }
                        nm[sj] = 0;
                        haveName = TRUE;
                    }
                    haveLfn = FALSE;
                    if (!haveName) continue;   /* РјРµС‚РєР° С‚РѕРјР° Р±РµР· LFN */
                    if (!cb(f, nm, attr,
                            (UINT32)(ent[26] | (ent[27] << 8)) |
                            ((UINT32)(ent[20] | (ent[21] << 8)) << 16),
                            ent[28] | (ent[29]<<8) | (ent[30]<<16) |
                            ((UINT64)ent[31] << 24),
                            ctx)) {
                        cmp90_free(buf);
                        return EFI_SUCCESS;    /* РѕСЃС‚Р°РЅРѕРІР»РµРЅРѕ РєРѕР»Р±СЌРєРѕРј */
                    }
                }
            }
        }
        cmp90_free(buf);
        if (!clus) return EFI_SUCCESS;         /* flat root: one pass only */
        {
            EFI_STATUS st = cmp90_fat_next(f, clus, &clus);
            if (EFI_ERROR(st)) return st;
        }
    }
    return EFI_NOT_FOUND;
}

/* РїРѕРёСЃРє РєРѕРјРїРѕРЅРµРЅС‚Р° РїСѓС‚Рё РІ РєР°С‚Р°Р»РѕРіРµ (РѕР±С‘СЂС‚РєР° РЅР°Рґ РїРµСЂРµС‡РёСЃР»РµРЅРёРµРј);
 * РёРјСЏ СЃСЂР°РІРЅРёРІР°РµС‚СЃСЏ Р±РµР· СЂРµРіРёСЃС‚СЂР° */
typedef struct {
    const CHAR16 *name;
    UINT32 clus;
    UINT64 size;
    BOOLEAN found;
} Cmp90FindCtx;

static BOOLEAN
cmp90_find_cb(Cmp90Fat *f, const CHAR16 *name, UINT8 attr,
              UINT32 firstClus, UINT64 size, VOID *p)
{
    Cmp90FindCtx *c = (Cmp90FindCtx *)p;
    (void)f; (void)attr;
    if (!cmp90_eqi(name, c->name)) return TRUE;
    c->clus = firstClus;
    c->size = size;
    c->found = TRUE;
    return FALSE;
}

static EFI_STATUS
cmp90_fat_dir_find(Cmp90Fat *f, UINT32 dirClus,
                   const CHAR16 *name, UINT32 *outClus, UINT64 *outSize)
{
    Cmp90FindCtx c = { name, 0, 0, FALSE };
    EFI_STATUS st = cmp90_fat_dir_enum(f, dirClus, cmp90_find_cb, &c);
    if (EFI_ERROR(st)) return st;
    if (!c.found) return EFI_NOT_FOUND;
    *outClus = c.clus;
    *outSize = c.size;
    return EFI_SUCCESS;
}

/* С‡С‚РµРЅРёРµ С„Р°Р№Р»Р° С†РµР»РёРєРѕРј РїРѕ РєР»Р°СЃС‚РµСЂРЅРѕР№ С†РµРїРѕС‡РєРµ */
static EFI_STATUS
cmp90_fat_read_file(Cmp90Fat *f, UINT32 firstClus, UINT64 size, UINT8 *dest)
{
    UINT32 clus = firstClus;
    UINT64 done = 0;
    UINTN guard;

    for (guard = 0; guard < 4000000 && done < size && clus >= 2 &&
                    clus < f->eocMark; guard++) {
        UINT64 cOff = f->dataOff + (UINT64)(clus - 2) * f->spc * f->bps;
        UINTN take = f->spc * f->bps;
        if ((UINT64)take > size - done) take = (UINTN)(size - done);
        {
            EFI_STATUS st = cmp90_bio_read(f->bio, f->lba,
                                           cOff, take, dest + done);
            if (EFI_ERROR(st)) return st;
        }
        done += take;
        {
            EFI_STATUS st = cmp90_fat_next(f, clus, &clus);
            if (EFI_ERROR(st)) return st;
        }
    }
    return (done == size) ? EFI_SUCCESS : EFI_END_OF_FILE;
}

/* read "\DIR\SUB\FILE.EFI" from a FAT volume: BPB -> directory walk -> data */
static EFI_STATUS
cmp90_fat_load_path(Cmp90Fat *f, const CHAR16 *path,
                    UINT8 **fileBuf, UINTN *fileSize)
{
    UINT32 cur = f->fat32 ? f->rootClus : 0;   /* 0 = FAT16 flat root */
    UINT64 sz = 0;
    const CHAR16 *p = path;
    UINT8 *buf = NULL;
    EFI_STATUS st;
    BOOLEAN last = FALSE;

    while (!last) {
        CHAR16 comp[64];
        UINTN n = 0;
        while (*p == L'\\') p++;
        while (p[n] && p[n] != L'\\' && n < sizeof(comp)/sizeof(comp[0]) - 1)
            n++;
        if (!n || (p[n] && p[n] != L'\\'))      /* empty or oversized name */
            return EFI_INVALID_PARAMETER;
        CopyMem(comp, (VOID *)p, n * sizeof(CHAR16));
        comp[n] = 0;
        p += n;
        last = (*p == 0);

        st = cmp90_fat_dir_find(f, cur, comp, &cur, &sz);
        if (EFI_ERROR(st)) return st;
        if (!last && sz != 0) return EFI_NOT_FOUND;   /* expected a directory */
    }
    if (sz == 0 || sz > 0x02000000ull) return EFI_BAD_BUFFER_SIZE;

    buf = cmp90_alloc((UINTN)sz);
    if (!buf) return EFI_OUT_OF_RESOURCES;
    st = cmp90_fat_read_file(f, cur, sz, buf);
    if (EFI_ERROR(st)) { cmp90_free(buf); return st; }

    /* PE-СЃР°РЅРёС‚Рё: 'MZ' Рё e_lfanew в†’ 'PE\0\0' */
    if (!(buf[0] == 'M' && buf[1] == 'Z')) { cmp90_free(buf); return EFI_LOAD_ERROR; }

    *fileBuf = buf;
    *fileSize = (UINTN)sz;
    return EFI_SUCCESS;
}

/* ==== #25: СЂРµРєСѓСЂСЃРёРІРЅС‹Р№ РїРѕРёСЃРє Р»РѕР°РґРµСЂР° РџРћ РРњР•РќР С„Р°Р№Р»Р° ====
 * When every BootOrder path and hardcoded path misses (a distro we did not
 * list, an unusual ESP layout), walk the whole FAT tree and match by file
 * name вЂ” Windows first, then Linux вЂ” instead of giving up (and, in older
 * builds, falling into the removed SFS path that hangs some boards). */
static const CHAR16 *scan_loader_names[] = {
    L"bootmgfw.efi",             /* Windows Boot Manager */
    L"shimx64.efi",              /* secure-boot Linux entry point */
    L"grubx64.efi",
    L"systemd-bootx64.efi",
    L"bootx64.efi",              /* generic removable fallback */
};
#define SCAN_LOADER_CNT (sizeof(scan_loader_names)/sizeof(scan_loader_names[0]))
#define SCAN_MAX_DEPTH 6
#define SCAN_MAX_DIRS  2048

typedef struct {
    INT32 bestPrio;              /* -1 = РЅРёС‡РµРіРѕ РЅРµ РЅР°Р№РґРµРЅРѕ */
    CHAR16 bestPath[160];
    UINT32 bestClus;
    UINT64 bestSize;
    CHAR16 path[160];            /* С‚РµРєСѓС‰Р°СЏ С†РµРїРѕС‡РєР° РєР°С‚Р°Р»РѕРіРѕРІ */
    UINTN pathLen, depth, dirs;
} Cmp90ScanCtx;

static BOOLEAN
cmp90_scan_cb(Cmp90Fat *f, const CHAR16 *name, UINT8 attr,
              UINT32 firstClus, UINT64 size, VOID *p)
{
    Cmp90ScanCtx *c = (Cmp90ScanCtx *)p;
    UINTN i, nlen = StrLen(name);

    if (attr & 0x10) {           /* РїРѕРґРєР°С‚Р°Р»РѕРі вЂ” СЂРµРєСѓСЂСЃРёСЏ */
        if (name[0] == L'.' &&
            (nlen == 1 || (nlen == 2 && name[1] == L'.')))
            return TRUE;         /* ".", ".." */
        if (c->depth >= SCAN_MAX_DEPTH || c->dirs >= SCAN_MAX_DIRS)
            return TRUE;
        if (c->pathLen + nlen + 2 >= sizeof(c->path)/sizeof(CHAR16))
            return TRUE;         /* РЅРµ РІР»РµР·Р°РµС‚ вЂ” РїСЂРѕРїСѓСЃРєР°РµРј РІРµС‚РєСѓ */
        c->path[c->pathLen++] = L'\\';
        CopyMem(c->path + c->pathLen, name, nlen * sizeof(CHAR16));
        c->pathLen += nlen;
        c->path[c->pathLen] = 0;
        c->depth++; c->dirs++;
        cmp90_fat_dir_enum(f, firstClus, cmp90_scan_cb, c);
        c->depth--;
        c->pathLen -= nlen + 1;
        c->path[c->pathLen] = 0;
        return TRUE;
    }

    for (i = 0; i < SCAN_LOADER_CNT; i++)
        if (cmp90_eqi(name, scan_loader_names[i])) break;
    if (i == SCAN_LOADER_CNT) return TRUE;           /* РЅРµ Р»РѕР°РґРµСЂ */
    if (c->bestPrio >= 0 && (INT32)i >= c->bestPrio) return TRUE;
    if (c->pathLen + nlen + 2 >= sizeof(c->bestPath)/sizeof(CHAR16))
        return TRUE;
    c->bestPrio = (INT32)i;                          /* РЅРѕРІС‹Р№ Р»СѓС‡С€РёР№ */
    c->bestClus = firstClus;
    c->bestSize = size;
    CopyMem(c->bestPath, c->path, c->pathLen * sizeof(CHAR16));
    c->bestPath[c->pathLen] = L'\\';
    CopyMem(c->bestPath + c->pathLen + 1, name, nlen * sizeof(CHAR16));
    c->bestPath[c->pathLen + 1 + nlen] = 0;
    return TRUE;             /* РёРґС‘Рј РґР°Р»СЊС€Рµ: РјРѕР¶РµС‚ РІСЃС‚СЂРµС‚РёС‚СЊСЃСЏ Р±РѕР»РµРµ РїСЂРёРѕСЂРёС‚РµС‚РЅС‹Р№ */
}

static BOOLEAN
preload_scan_volume(EFI_HANDLE h, Cmp90Fat *f)
{
    Cmp90ScanCtx c;
    UINT8 *buf;
    CHAR16 *keep;
    EFI_STATUS st;

    SetMem(&c, sizeof(c), 0);
    c.bestPrio = -1;
    c.path[0] = L'\\';
    c.pathLen = 1;

    cmp90_fat_dir_enum(f, f->fat32 ? f->rootClus : 0, cmp90_scan_cb, &c);
    if (c.bestPrio < 0) {
        Print(L"[preload] scan: no known loader name on this volume\n");
        return FALSE;
    }
    Print(L"[preload] scan: best candidate %s (priority %d)\n",
          c.bestPath, (INT32)c.bestPrio);
    if (c.bestSize == 0 || c.bestSize > 0x02000000ull) {
        Print(L"[preload] scan: bad size %llu - skipped\n", c.bestSize);
        return FALSE;
    }
    /* issue #36: our own binary deployed as \EFI\Boot\bootx64.efi */
    if ((UINTN)c.bestSize == g_ourImageSize) {
        Print(L"[preload] scan: %s is our own image - skipped\n", c.bestPath);
        return FALSE;
    }
    buf = cmp90_alloc((UINTN)c.bestSize);
    if (!buf) return FALSE;
    st = cmp90_fat_read_file(f, c.bestClus, c.bestSize, buf);
    if (EFI_ERROR(st) || !(buf[0] == 'M' && buf[1] == 'Z')) {
        Print(L"[preload] scan: read/PE check failed (%r)\n", st);
        cmp90_free(buf);
        return FALSE;
    }
    keep = StrDuplicate(c.bestPath);
    if (!keep) { cmp90_free(buf); return FALSE; }
    g_bmBuf = buf;
    g_bmSize = (UINTN)c.bestSize;
    g_bmPath = keep;
    g_bmDp = FileDevicePath(h, keep);
    Print(L"[preload] OK %s, %d bytes in RAM (scan)\n", keep, (UINTN)c.bestSize);
    return TRUE;
}

/* Candidate loaders the firmware itself boots: BootOrder -> Boot#### -> the
 * FILEPATH node of each entry. Read-only GetVariable calls, so none of the
 * NVRAM-write hangs seen on these boards apply. This is what lets custom
 * installs (rEFInd, fedora/debian shim, renamed Windows entries) hand over
 * without us guessing paths; our own entry is skipped. */
#define BOOT_PATH_MAX 8
static CHAR16 *g_bootPaths[BOOT_PATH_MAX];
static UINTN   g_bootPathCnt;

static BOOLEAN path_is_our_efi(const CHAR16 *p)
{
    const CHAR16 *base = p, *q;
    for (q = p; *q; q++)
        if (*q == L'\\') base = q + 1;
    return cmp90_eqi(base, L"50HXUNLK.EFI");
}

static void collect_boot_order_paths(void)
{
    static EFI_GUID gvGuid = EFI_GLOBAL_VARIABLE;
    static UINT8 opt[1024];
    UINT16 order[64], current = 0xFFFF;
    UINTN sz = sizeof(current), i;
    UINTN nVar = 0, nAct = 0;      /* per-skip counters for the #25 mystery */
    EFI_STATUS st;

    uefi_call_wrapper(RT->GetVariable, 5, L"BootCurrent", &gvGuid,
                      NULL, &sz, &current);
    sz = sizeof(order);
    st = uefi_call_wrapper(RT->GetVariable, 5, L"BootOrder", &gvGuid,
                           NULL, &sz, order);
    if (EFI_ERROR(st)) { Print(L"[preload] BootOrder: %r\n", st); return; }

    for (i = 0; i < sz / sizeof(UINT16) && g_bootPathCnt < BOOT_PATH_MAX; i++) {
        CHAR16 name[9];
        UINTN osz = sizeof(opt), off;
        UINT32 attr = 0;
        EFI_DEVICE_PATH *dp;

        if (order[i] == current) continue;          /* that entry is us */
        SPrint(name, sizeof(name), L"Boot%04X", order[i]);
        if (EFI_ERROR(uefi_call_wrapper(RT->GetVariable, 5, name, &gvGuid,
                                        NULL, &osz, opt)))
            continue;
        nVar++;
        if (osz < 8) continue;
        CopyMem(&attr, opt, 4);
        if (!(attr & 1)) continue;                  /* LOAD_OPTION_ACTIVE off */
        nAct++;
        /* EFI_LOAD_OPTION: attributes, path list length, description, path */
        off = 6;
        while (off + 1 < osz && (opt[off] || opt[off + 1])) off += 2;
        off += 2;
        dp = (EFI_DEVICE_PATH *)(opt + off);
        while ((UINT8 *)dp + 4 <= opt + osz && !IsDevicePathEnd(dp) &&
               DevicePathNodeLength(dp) >= 4) {
            if (DevicePathType(dp) == MEDIA_DEVICE_PATH &&
                DevicePathSubType(dp) == MEDIA_FILEPATH_DP) {
                CHAR16 *fp = ((FILEPATH_DEVICE_PATH *)dp)->PathName;
                CHAR16 *keep = (*fp && !path_is_our_efi(fp)) ? StrDuplicate(fp)
                                                             : NULL;
                if (keep) {
                    Print(L"[preload] %s -> %s\n", name, keep);
                    g_bootPaths[g_bootPathCnt++] = keep;
                }
                break;
            }
            dp = NextDevicePathNode(dp);
        }
    }
    /* #25 (X299/Debian): zero lines above although Debian boots from
     * BootOrder вЂ” one line that names the culprit: entries minus nVar =
     * GetVariable failures (size?), nVar minus nAct = inactive entries,
     * nAct minus collected = device path without a usable FILEPATH node. */
    Print(L"[preload] BootOrder: %d entries, %d readable, %d active, %d loader path(s)\n",
          (INT32)(sz / sizeof(UINT16)), (INT32)nVar, (INT32)nAct,
          (INT32)g_bootPathCnt);
}

/* try every candidate loader on one FAT volume; the first hit is taken */
static BOOLEAN preload_try_volume(EFI_HANDLE h, EFI_BLOCK_IO_PROTOCOL *bio,
                                  UINT64 lbaStart)
{
    Cmp90Fat f;
    UINTN i;

    if (EFI_ERROR(cmp90_fat_open(bio, lbaStart, &f)))
        return FALSE;

    for (i = 0; i < g_bootPathCnt + OS_LOADER_PATH_CNT; i++) {
        const CHAR16 *path = (i < g_bootPathCnt)
                           ? g_bootPaths[i]
                           : os_loader_paths[i - g_bootPathCnt];
        UINT8 *fb = NULL;
        UINTN fsz = 0;

        if (EFI_ERROR(cmp90_fat_load_path(&f, path, &fb, &fsz)))
            continue;
        /* issue #36: the Windows installer also copies our EFI to
         * \EFI\Boot\bootx64.efi вЂ” loading that would restart us in a loop */
        if (fsz == g_ourImageSize) { cmp90_free(fb); continue; }
        g_bmBuf = fb;
        g_bmSize = fsz;
        g_bmPath = path;
        g_bmDp = FileDevicePath(h, (CHAR16 *)path);
        Print(L"[preload] OK %s, %d bytes in RAM\n", path, fsz);
        return TRUE;
    }
    /* FAT parsed fine but every path missed вЂ” walk the tree by file name
     * (#25: Debian was missing from the ladder; the scan catches any distro) */
    Print(L"[preload] ladder miss - scanning the volume by loader name...\n");
    return preload_scan_volume(h, &f);
}

/* Walk every BlockIo volume вЂ” our own boot volume first, since that ESP
 * holds the OS loader on virtually every install вЂ” and keep the loader in
 * RAM. The DevicePath is kept too: LoadImage hands the real ESP to the
 * loader, which Windows Boot Manager needs to find its BCD. */
static void preload_os_loader(EFI_HANDLE ImageHandle)
{
    EFI_HANDLE *H = NULL, self = NULL;
    UINTN n = 0, k;
    EFI_STATUS st;

    collect_boot_order_paths();
    {
        EFI_LOADED_IMAGE *li = NULL;
        if (!uefi_call_wrapper(BS->HandleProtocol, 3, ImageHandle,
                               &LoadedImageProtocol, (VOID **)&li) && li)
            self = li->DeviceHandle;
    }

    Print(L"[preload] BlockIo enumeration (SFS not used)...\n");
    st = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol,
                           &cmp90BioGuid, NULL, &n, &H);
    if (EFI_ERROR(st)) { Print(L"[preload] LocateHandleBuffer: %r\n", st); return; }
    Print(L"[preload] block devices: %d\n", n);

    for (k = 0; k < n; k++)
        if (H[k] == self) { H[k] = H[0]; H[0] = self; break; }

    for (k = 0; k < n && !g_bmBuf; k++) {
        EFI_BLOCK_IO_PROTOCOL *bio = NULL;
        BOOLEAN isPart;

        if (uefi_call_wrapper(BS->HandleProtocol, 3, H[k], &cmp90BioGuid,
                              (VOID **)&bio) || !bio || !bio->Media)
            continue;
        isPart = bio->Media->LogicalPartition;
        Print(L"[preload] handle %d%s: bs=%d last=%llu removable=%d logical=%d\n",
              k, (H[k] == self) ? L" (ours)" : L"", bio->Media->BlockSize,
              (UINT64)bio->Media->LastBlock,
              bio->Media->RemovableMedia, isPart);

        /* every handle is tried as a FAT volume directly: partition handles
         * map to LBA 0 of their own partition, which covers MBR disks,
         * GPT ESPs without parsing tables, and superfloppy media */
        if (preload_try_volume(H[k], bio, 0))
            break;

        /* whole disks additionally: find the ESP through the GPT */
        if (!isPart) {
            STATIC UINT8 hdr[512];
            UINT64 partEntLba, espLba = 0;
            UINT32 num, esz;

            if (EFI_ERROR(cmp90_bio_read(bio, 0, 512, 512, hdr)) ||
                CompareMem(hdr, "EFI PART", 8) != 0)
                continue;   /* РЅРµ GPT (РёР»Рё protective-MBR) вЂ” direct СѓР¶Рµ РїСЂРѕР±РѕРІР°РЅ */
            CopyMem(&partEntLba, hdr + 72, 8);
            CopyMem(&num,  hdr + 80, 4);
            CopyMem(&esz,  hdr + 84, 4);
            if (num == 0 || num > 128 || esz < 128 || esz > 1024) continue;

            {
                STATIC UINT8 ents[128 * 1024];
                UINTN cnt, j;
                UINT64 rdBytes = (UINT64)num * esz;
                if (rdBytes > sizeof(ents)) rdBytes = sizeof(ents);
                st = cmp90_bio_read(bio, 0, partEntLba * 512, (UINTN)rdBytes, ents);
                if (EFI_ERROR(st)) { Print(L"[preload] GPT entries: %r\n", st); continue; }
                cnt = (UINTN)(rdBytes / esz);
                for (j = 0; j < cnt && !espLba; j++) {
                    UINT8 *e = ents + j * esz;
                    UINT64 first;
                    if (CompareMem(e, cmp90EspGuid, 16) != 0) continue;
                    CopyMem(&first, e + 32, 8);
                    if (first) espLba = first;
                }
            }
            if (!espLba) { Print(L"[preload] ESP not found in GPT\n"); continue; }
            Print(L"[preload] ESP @LBA %llu - looking for a loader...\n", espLba);
            preload_try_volume(H[k], bio, espLba);
        }
    }
    if (H) FreePool(H);
    if (!g_bmBuf)
        Print(L"[preload] no OS loader found on any volume\n");
}

/* С„РёРЅР°Р»СЊРЅС‹Р№ СЃС‚Р°СЂС‚: РёР· РћР—РЈ (SourceBuffer), DevicePath = СЂРµР°Р»СЊРЅС‹Р№ ESP */
/* EFI_DEVICE_PATH_PROTOCOL вЂ” for the "which volume am I on / booting from"
 * chainload diagnostics (issue #43/#47: identify the ESP in the log). */
static EFI_GUID u40x_dp_guid = {0x09576e91,0x6d3f,0x11d2,
    {0x8e,0x39,0x00,0xa0,0xc9,0x69,0x72,0x3b}};

static EFI_STATUS chainload_preloaded(EFI_HANDLE ImageHandle)
{
    EFI_HANDLE h = NULL;
    EFI_STATUS st;

    /* which volume WE were loaded from - correlates with the FS#N list below */
    {
        EFI_LOADED_IMAGE *li = NULL;
        EFI_DEVICE_PATH *dp = NULL;
        if (!EFI_ERROR(uefi_call_wrapper(BS->HandleProtocol, 3, ImageHandle,
                &LoadedImageProtocol, (VOID**)&li)) && li &&
            !EFI_ERROR(uefi_call_wrapper(BS->HandleProtocol, 3,
                li->DeviceHandle, &u40x_dp_guid, (VOID**)&dp)) && dp) {
            CHAR16 *vol = DevicePathToStr(dp);
            CHAR16 *fp  = li->FilePath ? DevicePathToStr(li->FilePath) : NULL;
            if (vol) {
                Print(L"chainload: we were loaded from volume: %s\n", vol);
                FreePool(vol);
            }
            if (fp) {
                Print(L"chainload: our path: %s\n", fp);
                FreePool(fp);
            }
        }
    }

    /* ===== v2.99m: Р»РµСЃС‚РЅРёС†Р° Р·Р°РіСЂСѓР·РєРё РћРЎ Р‘Р•Р— РµРґРёРЅРѕРіРѕ СЂРµСЃРµС‚Р° =====
     * РўС‘РїР»С‹Р№ СЂРµСЃРµС‚ = POST = VBIOS РїРµСЂРµРёРЅРёС†РёР°Р»РёР·РёСЂСѓРµС‚ GPU Рё Р°РЅР»РѕРє РіРёР±РЅРµС‚
     * (РїРѕРґС‚РІРµСЂР¶РґРµРЅРѕ СЋР·РµСЂРѕРј РЅР° СЂРµР°Р»СЊРЅРѕРј HW 2026-08-23). Р”РІРµ СЃС‚СѓРїРµРЅРё:
     *   1) StartImage Р»РѕР°РґРµСЂР° РёР· РћР—РЈ (BlockIo-preload РґРѕ Р°РЅР»РѕРєР° вЂ” РЅРё
     *      РѕРґРЅРѕРіРѕ РІС‹Р·РѕРІР° SimpleFileSystem РІРѕ РІСЃРµР№ РїСЂРѕРіСЂР°РјРјРµ)
     *   2) РјРёРјРѕ -> РІРѕР·РІСЂР°С‚ РёР· РїСЂРёР»РѕР¶РµРЅРёСЏ: BDS РїСЂРѕРґРѕР»Р¶РёС‚ boot-order Рё
     *      СЃР°Рј СЃС‚Р°СЂС‚СѓРµС‚ СЃР»РµРґСѓСЋС‰РёР№ РїСѓРЅРєС‚ Р‘Р•Р— POST, Р°РЅР»РѕРє СЃРѕС…СЂР°РЅСЏРµС‚СЃСЏ.
     *      SFS-СЃС‚СѓРїРµРЅРё Р±РѕР»СЊС€Рµ РќР•Рў: OpenVolume РёР· Р·Р°РіСЂСѓР¶РµРЅРЅРѕРіРѕ РїСЂРёР»РѕР¶РµРЅРёСЏ
     *      РЅР°РіР»СѓС…Рѕ РІРµС€Р°РµС‚ С†РµР»С‹Рµ СЃРµРјРµР№СЃС‚РІР° РїСЂРѕС€РёРІРѕРє (X570/X99-E WS AMI,
     *      X299 вЂ” Р»РѕРі #25 РѕР±СЂС‹РІР°РµС‚СЃСЏ РЅР° РїРµСЂРІРѕРј Р¶Рµ SFS-РїСЂРѕР±Рµ). */

    if (!g_bmBuf || !g_bmSize || !g_bmDp)
        Print(L"chainload-pre: preload empty\n");
    else {
        Print(L"chainload-pre: LoadImage %s from RAM (%d bytes)...\n",
              g_bmPath, g_bmSize);
        st = uefi_call_wrapper(BS->LoadImage, 6, FALSE, ImageHandle,
                               g_bmDp, g_bmBuf, g_bmSize, &h);
        if (EFI_ERROR(st)) {
            Print(L"chainload-pre: LoadImage: %r\n", st);
        } else {
            Print(L"chainload-pre: StartImage %s...\n", g_bmPath);
            st = uefi_call_wrapper(BS->StartImage, 3, h, NULL, NULL);
            Print(L"chainload-pre: StartImage returned: %r\n", st);
            if (!EFI_ERROR(st))
                return EFI_SUCCESS;
        }
    }

    /* РїРѕСЃР»РµРґРЅСЏСЏ СЃС‚СѓРїРµРЅСЊ: РІРѕР·РІСЂР°С‚ РІ РїСЂРѕС€РёРІРєСѓ. РќРРљРђРљРћР“Рћ ResetSystem Рё
     * РќРРљРђРљРћР“Рћ BootNext (NVRAM-Р·Р°РїРёСЃРё РЅР° СЌС‚РѕР№ РїР»Р°С‚Рµ РІРµС€Р°СЋС‚ СЃРёСЃС‚РµРјСѓ). */
    Print(L"chainload-pre: returning to firmware (no POST)\n");
    return EFI_NOT_FOUND;
}

/* ==== Application entry point вЂ” release flow map (v3.03) ====
 * banner -> locate card(s) -> gen2 fire-mode decision (NVRAM counter
 * CMP90G2; quick-check whether masks are already open) -> BAR0 + MEM_EN ->
 * preload bootmgfw into RAM (skipped on intermediate fire iterations) ->
 * preload probe / sweeps / diag -> shortcut if ALREADY unlocked -> shortcut
 * if direct MMIO probe sticks -> seed GPU time -> allocate payloads
 * (v67/booter/BL/fwsec above 4GB; <4GB copies of meta+v67 for 32-bit
 * readers) -> read ~84MB firmware via raw BlockIo -> build radix3 table +
 * WPR meta -> kill GFW -> verify SEC2 unlocked -> [mapper skipped] ->
 * EARLY PATH (BL->FWSEC->WPR2->booter#1) opens PLM; fallbacks if not:
 * v251 -> v246 -> fwsec retries x3 -> plain booter -> riscv-direct ->
 * then EITHER the gen2/fire multipass table (when armed) OR the plain
 * finish: SS0/SS1 -> kill SEC2 spinner -> final FLR -> return to firmware
 * (BDS boots Windows with NO POST; the unlock survives).
 * Every failure path also returns to firmware вЂ” release never resets.
 * ============================================================
 * v55: дёЉйќўиї™д»Ѕ 90HX е…Ёflowиў« #if U40X_LEGACY_FULL ж”¶зј–пј€й»и®¤closeпј‰гЂ‚
 * 40HX/TU106 е®ћжњєдё»зєїж”№з”Ёfileжњ«е°ѕй‡Ќе†™зљ„ efi_mainпј€DIRECT_SEC2пјљ
 * й»‘з›’з‰€еђЊж¬ѕenum/BAR + skip GSP-BL/FWSEC/зЈЃз›йў„иЅЅ/иЇЉж–­ж‰«жЏЏпјЊз›ґиїћ
 * SEC2 booterпјЊе‡ дЅ•жЊ‰ TU102 bindata дї®ж­Јпј‰гЂ‚и§ЃfiletailгЂ‚ */

/* =====================================================================
 * v55пјљ40HX (TU106, 10de:1f0b) DIRECT-SEC2 дё»зєїпј€й‡Ќе†™пјЊ2026-09-03пј‰
 * ---------------------------------------------------------------------
 * дёєд»Ђд№€й»‘з›’hybridз‰€пј€CMP50HX-WindowsUnlock-v0.2.1пјЊmain.c+coreпј‰ењЁиї™block
 * дё»жќїдёЉиѓЅдёЂи·Їи·‘е®Њenum/BAR/SBR/booter executeе™ЁпјЊиЂЊжњ¬sourceз Ѓз‰€ж­¤е‰ЌдёЌиЎЊпјљ
 *   1) configspaceaddressencodeдёЌеђЊ вЂ”вЂ” hybridз‰€ rb->Pci.Read з”Ё
 *      EFI_PCI_ADDRESS = bus<<24|dev<<16|fn<<8|regпј€жњ¬дё»жќїfirmwareжЋҐеЏ—пј‰пј›
 *      unlock_v2 з§»ж¤Ќз‰€жІїз”Ё GA102 е·ҐзЁ‹зљ„ bus<<20|dev<<15|fn<<12|regпјЊ
 *      ењЁиї™blockдё»жќїдёЉиЇ»е€°зљ„ж №жњ¬дёЌжЇеђЊдёЂdeviceпј€find/BAR е…Ёд№±пј‰гЂ‚
 *   2) BAR0 жњЄе…€ command|=MEMORY|BUS_MASTER е°± MMIO з›ґиЇ» в†’ registerе…Ё 0гЂ‚
 *   3) з§»ж¤Ќз‰€дё»flowж··е…Ґе¤§й‡Џ 90HX дё“е±ћй¶segmentпј€NVRAM fire е†із­–гЂЃbootmgfw
 *      зЈЃз›йў„иЅЅгЂЃprobe/sweep/DIAG е…Ёж‰«гЂЃGSP-BL+FWSEC(GA102) е‰ЌзЅ®пј‰пјЊ
 *      ењЁжњ¬жќїдёЉи¦Ѓд№€жЊ‚ж­»и¦Ѓд№€executeиЇ­д№‰дёЌеЇ№зљ„ GA102 firmwareгЂ‚
 *   4) booter е‡ дЅ•пјљеЋџз§»ж¤ЌжЉЉ GA102 зљ„ imem 0x8900@+0x100 / data
 *      0x8A00/0x6200 / ucodeId=3 / hsSig=0x10 еҐ—ењЁ TU102(nv616) зљ„
 *      0xE700 blob дёЉпј€data иЇ»е€°fileе°ѕе¤–пј‰гЂ‚зњџе®ћеЂји§Ѓ BOOTER_* macroгЂ‚
 *
 * жњ¬дё»зєї = й»‘з›’hybridз‰€пј€ж‰ѕеЌЎ/BAR/иЇ» BOOT0пј‰+ DIRECT_SEC2пј€дёЌи·‘ GSP
 * BL/FWSEC/зЈЃз›йў„иЅЅпјЊз›ґжЋҐ SEC2 booter жіЁе…Ґпј‰пјЊе‡ дЅ•з”Ё TU102 зњџеЂјгЂ‚
 * compileпјљи§Ѓ tools/unlock40x/build40x.shпј€-DDIRECT_SEC2 -DRELEASE_BUILD
 * дёЌејЂ U40X_LEGACY_FULLгЂЃдёЌејЂ EFI_FUNCTION_WRAPPERпј‰гЂ‚
 * ===================================================================== */

/* configspaceaddressпјљUEFI specificationlayoutпј€=hybridз‰€ uefi_min.h зљ„ EFI_PCI_ADDRESSпј‰ */
#define U40X_CFG_ADDR(bus, dev, fn, reg) \
    ((((UINT64)(UINTN)(bus)) << 24) | (((UINT64)(UINTN)(dev)) << 16) | \
     (((UINT64)(UINTN)(fn)) << 8) | ((UINT64)(reg)))
/* зґ§е‡‘layoutпј€unlock_v2/GA102 е·ҐзЁ‹з”Ёпј›д»…ж‰ѕеЌЎз¬¬дєЊйЃЌе…њеє•пј‰ */
#define U40X_CFG_ADDR_COMPACT(bus, dev, fn, reg) \
    ((((UINT64)(UINTN)(bus)) << 20) | (((UINT64)(UINTN)(dev)) << 15) | \
     (((UINT64)(UINTN)(fn)) << 12) | ((UINT64)(reg)))

static UINT32 u40x_pci_rbdf(UINTN bus, UINTN dev, UINTN fn, UINTN off, INTN enc)
{
    UINT32 v = 0xFFFFFFFFu;
    UINT64 A;
    if (enc == 2) {              /* CF8/CFC з›ґиЇ»е…њеє•пј€дёЋ WinRing0 еђЊpathпј‰ */
        UINT32 a = 0x80000000u | ((UINT32)bus << 16) |
                   ((UINT32)dev << 11) | ((UINT32)fn << 8) | ((UINT32)off & 0xFCu);
        __asm__ __volatile__("outl %0, %w1" : : "a"(a), "Nd"(0xCF8));
        __asm__ __volatile__("inl %w1, %0" : "=a"(v) : "Nd"(0xCFC));
        return v;
    }
    if (!gRb)
        return v;
    A = enc ? U40X_CFG_ADDR_COMPACT(bus, dev, fn, off)
            : U40X_CFG_ADDR(bus, dev, fn, off);
    /* з›ґи°ѓ rb->Pciпј€й»‘з›’verifyпјљжњ¬дё»жќїfirmwareеЏЄеђѓз›ґи°ѓ + specificationaddressпј‰ */
    if (EFI_ERROR(gRb->Pci.Read(gRb, EfiPciIoWidthUint32, A, 1, &v)))
        v = 0xFFFFFFFFu;
    return v;
}

static void u40x_pci_wbdf(UINTN bus, UINTN dev, UINTN fn, UINTN off,
                          UINT32 val, INTN enc)
{
    UINT64 A;
    if (enc == 2) {              /* CF8/CFC з›ґе†™е…њеє•пј€дёЋ WinRing0 еђЊpathпј‰ */
        UINT32 a = 0x80000000u | ((UINT32)bus << 16) |
                   ((UINT32)dev << 11) | ((UINT32)fn << 8) | ((UINT32)off & 0xFCu);
        __asm__ __volatile__("outl %0, %w1" : : "a"(a), "Nd"(0xCF8));
        __asm__ __volatile__("outl %0, %w1" : : "a"(val), "Nd"(0xCFC));
        return;
    }
    if (!gRb)
        return;
    A = enc ? U40X_CFG_ADDR_COMPACT(bus, dev, fn, off)
            : U40X_CFG_ADDR(bus, dev, fn, off);
    gRb->Pci.Write(gRb, EfiPciIoWidthUint32, A, 1, &val);
}

/* ж‰ѕе€°еЌЎж—¶з”Ёзљ„addressencodeпј€0=specification bus<<24пјЊ1=зґ§е‡‘ bus<<20пј‰вЂ”вЂ”BAR/command
 * зљ„еђЋз»­configиЇ»еї…йЎ»жІїз”ЁеђЊдёЂencodeпјЊеђ¦е€™ењЁйќћspecificationfirmwareдёЉдјљиЇ»й”™deviceгЂ‚ */
static INTN u40x_enc_found = 0;

/* issue #24: on AGESA / Ryzen APU boards the spec/compact RootBridgeIo
 * paths corrupt the stack (AGESA bug on unmodelled Type-0 devices вЂ”
 * typically the APU iGPU).
 * Detect via CF8 only вЂ” the detection itself must not use the
 * unsafe RootBridgeIo path.
 *
 * v1.1.1 only scanned bus 0 and missed hosts where AGESA puts the
 * iGPU elsewhere. v1.1.2 widened to bus 0..255 вЂ” still misses hosts
 * where AGESA hides the iGPU from CF8 enumeration entirely (user on
 * issue #24: iGPU at 0xB per Windows, but CF8 reads at bus 0xB return
 * 0xFFFFFFFF, same way enc=0/1 couldn't see the cmp50). v1.1.3
 * switches the primary check to CPUID вЂ” the only path that doesn't
 * go through AGESA вЂ” and keeps CF8 as a fallback for exotic topologies.
 *
 * Trade-off: every AMD CPU triggers the APU path, including Threadripper
 * / EPYC (which have no iGPU). The cost is small вЂ” we only skip the
 * per-bridge RootBridgeIo fallback (CF8 stays the primary find path) вЂ”
 * and the upside (no hangs on real Ryzen APU hosts) is much larger. */
static BOOLEAN g_ryzenApu = FALSE;

static BOOLEAN u40x_is_ryzen_apu(void)
{
    UINT32 eax, ebx, ecx, edx;

    /* Primary: CPUID leaf 0 returns a 12-char vendor string in
     * EBX, EDX, ECX. "AuthenticAMD" = 0x68747541 0x69746E65 0x444D4163.
     * Modern Ryzen desktop CPUs all have iGPU, so AMD в‰€ APU here. */
    __asm__ __volatile__("cpuid"
        : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
        : "a"(0));
    if (ebx == 0x68747541u && edx == 0x69746E65u && ecx == 0x444D4163u)
        return TRUE;

    /* Non-AMD CPU. CF8 fallback for exotic topologies where an
     * AMD iGPU sits on an Intel host (rare, but free to check). */
    {
        UINTN bus, d, f;
        for (bus = 0; bus < 256; bus++) {
            for (d = 0; d < 32; d++) {
                for (f = 0; f < 8; f++) {
                    UINT32 id = u40x_pci_rbdf(bus, d, f, 0, 2);
                    UINT32 cc;
                    if (id == 0xFFFFFFFFu || (id & 0xFFFFu) == 0u)
                        continue;
                    if ((id & 0xFFFFu) != 0x1022u)
                        continue;
                    cc = u40x_pci_rbdf(bus, d, f, 0x08, 2);
                    if (((cc >> 24) & 0xFFu) == 0x03u)
                        return TRUE;
                }
            }
        }
    }
    return FALSE;
}

/* ж‰ѕеЌЎпјљfast-probeпј€bus 2/1/3/0/4/5пј‰+ е€ќж‰« bus 0..16пј€AGESA е®ћжµ‹жЉЉ
 * PEG ж§Ѕзј–е€° bus 0x10гЂЃж ёжѕе€° 0x30пјЊ0..16 еђ«иЇҐжћЃз«ЇеЂјпј‰пј›enc=2(CF8) е…Ё
 * 0..255 е…њеє•гЂ‚е…€specificationaddress(enc=0)е†Ќзґ§е‡‘address(enc=1)е†Ќ CF8(enc=2)гЂ‚ */
static int u40x_find_gpu_pass(INTN enc)
{
    static const UINT8 fastL[][3] = {
        {1, 0, 0}, {0, 0, 0}, {3, 0, 0},
        {2, 0, 0}, {4, 0, 0}, {5, 0, 0}
    };
    UINTN k, b, d, f;
    const UINTN maxBus = (enc == 2) ? 256u : 17u;
    Print(L"[50HX f] pass enc=%d begin\n", (INTN)enc);   /* е€ќж‰« 0..16пј›CF8 е…Ёж‰« */

    for (k = 0; k < sizeof(fastL) / sizeof(fastL[0]); k++) {
        Print(L"[50HX f] fast probe enc=%d %02x:%02x.%x\n", (INTN)enc, (INTN)fastL[k][0], (INTN)fastL[k][1], (INTN)fastL[k][2]);
        UINT32 id = u40x_pci_rbdf(fastL[k][0], fastL[k][1], fastL[k][2], 0, enc);
        Print(L"[50HX f] fast id enc=%d %02x:%02x.%x = 0x%08x\n", (INTN)enc, (INTN)fastL[k][0], (INTN)fastL[k][1], (INTN)fastL[k][2], id);
        if (id == 0xFFFFFFFFu)
            continue;
        if ((id & 0xFFFFu) == 0x10DEu &&
            ((id >> 16) & 0xFFFFu) == 0x1E09u) {
            gBus = fastL[k][0]; gDev = fastL[k][1]; gFn = fastL[k][2];
            u40x_enc_found = enc;
            Print(L"[50HX f] fast hit enc=%d %02x:%02x.%x id=0x%08x\n",
                  (INTN)enc, (INTN)gBus, (INTN)gDev, (INTN)gFn, id);
            return 1;
        }
    }
    for (b = 0; b < maxBus; b++) {
        Print(L"[50HX f] scan bus %d\n", (INTN)b);
        for (d = 0; d < 32; d++) {
            UINT32 id0 = u40x_pci_rbdf(b, d, 0, 0, enc);
            UINTN maxf = 1;
            UINT32 hdr;
            if (id0 == 0xFFFFFFFFu || (id0 & 0xFFFFu) == 0u)
                continue;                       /* з©єж§Ѕе…€skipпјЊдёЌе†Ќе¤љиЇ» hdr */
            hdr = u40x_pci_rbdf(b, d, 0, 0x0C, enc);
            if (hdr & 0x800000u)    /* multifunction: HT bit7 = dword bit23 */
                maxf = 8;
            for (f = 0; f < maxf; f++) {
                UINT32 id = (f == 0) ? id0 : u40x_pci_rbdf(b, d, f, 0, enc);
                if (id == 0xFFFFFFFFu)
                    continue;
                if ((id & 0xFFFFu) == 0x10DEu &&
                    ((id >> 16) & 0xFFFFu) == 0x1E09u) {
                    gBus = b; gDev = d; gFn = f;
                    u40x_enc_found = enc;
                    Print(L"[50HX f] sweep hit enc=%d %02x:%02x.%x id=0x%08x\n",
                          (INTN)enc, (INTN)b, (INTN)d, (INTN)f, id);
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int u40x_probe_bus1_rb(EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *rb)
{
    UINTN d; INTN enc;
    if (!rb) return 0;
    gRb = rb;
    for (d = 0; d < 32; d++) {
        Print(L"[50HX f] rb bus1 dev %d\n", (INTN)d);
        for (enc = 0; enc <= 1; enc++) {
            UINT32 id = u40x_pci_rbdf(1, d, 0, 0, enc);
            if (id != 0xFFFFFFFFu) {
                Print(L"[50HX f] rb hit enc=%d 01:%02x.0 id=0x%08x\n", enc, (INTN)d, id);
                if ((id & 0xFFFFu) == 0x10DEu && ((id >> 16) & 0xFFFFu) == 0x1E09u) {
                    gBus = 1; gDev = d; gFn = 0; u40x_enc_found = enc;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int u40x_find_gpu(void)
{
    EFI_HANDLE *H = NULL;
    UINTN N = 0, i;
    EFI_STATUS st;

    g_ryzenApu = u40x_is_ryzen_apu();
    if (g_ryzenApu)
        Print(L"[50HX f] Ryzen APU detected (AMD iGPU on bus 0) вЂ” "
              L"skipping enc=0,1 (AGESA RootBridgeIo unsafe)\n");

    st = uefi_call_wrapper(BS->LocateHandleBuffer, 5, ByProtocol,
            &gEfiPciRootBridgeIoProtocolGuid, NULL, &N, &H);
    if (EFI_ERROR(st)) {
        Print(L"[50HX f] RB LocateHandleBuffer: %r\n", st);
        N = 0;      /* ж‹їдёЌе€° RB handleд№џcontinueиµ° CF8 з›ґиЇ»е…њеє• */
        H = NULL;
    } else {
        Print(L"[50HX f] %d root bridge(s)\n", (INTN)N);
    }

    /* issue #25: try CF8 (enc=2) FIRST. enc=2 uses raw CPU CF8/CFC port I/O,
     * never goes through RootBridgeIo->Pci.Read, and covers bus 0..255
     * globally вЂ” so it doesn't depend on a working per-bridge enumeration.
     * On Intel X99 / X299 firmware the RootBridgeIo Pci.Read path can hang
     * mid-scan (user-reported: hang right after "[50HX f] N root bridge(s)"
     * with no further log lines), which corrupts the unlock. By trying
     * enc=2 first, on systems where CF8 sees the dGPU (the common case вЂ”
     * the existing comment at u40x_find_gpu_pass explicitly notes "X79
     * boards need the CF8 path") we never touch RootBridgeIo and never
     * hit that hang. enc=0/1 stays as a fallback for the rare firmware
     * where CF8 can't reach the card but a working RootBridgeIo can.
     * On AGESA / AMD Ryzen APU hosts (g_ryzenApu == TRUE) RootBridgeIo
     * is also unsafe (issue #24 stack corruption), so the fallback
     * is skipped in that case too. */
    for (i = 0; i < N; i++) {
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *rb = NULL;
        st = uefi_call_wrapper(BS->HandleProtocol, 3, H[i], &gEfiPciRootBridgeIoProtocolGuid,
                                (VOID **)&rb);
        if (EFI_ERROR(st) || !rb)
            continue;
        Print(L"[50HX f] probing RB %d for bus1\n", (INTN)i);
        if (u40x_probe_bus1_rb(rb)) { if (H) uefi_call_wrapper(BS->FreePool, 1, H); return 1; }
    }

    if (u40x_find_gpu_pass(2)) {
        if (H)
            uefi_call_wrapper(BS->FreePool, 1, H);
        return 1;
    }

    if (g_ryzenApu) {
        if (H)
            uefi_call_wrapper(BS->FreePool, 1, H);
        Print(L"[50HX f] CF8 didn't find the card on Ryzen APU host; "
              L"RootBridgeIo is unsafe, aborting\n");
        return 0;
    }

    for (i = 0; i < N; i++) {
        EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL *rb = NULL;
        st = uefi_call_wrapper(BS->HandleProtocol, 3, H[i], &gEfiPciRootBridgeIoProtocolGuid,
                                (VOID **)&rb);
        if (EFI_ERROR(st) || !rb)
            continue;
        gRb = rb;
        if (u40x_find_gpu_pass(0)) { uefi_call_wrapper(BS->FreePool, 1, H); return 1; }
        if (u40x_find_gpu_pass(1)) { uefi_call_wrapper(BS->FreePool, 1, H); return 1; }
    }
    if (H)
        uefi_call_wrapper(BS->FreePool, 1, H);
    /* е…ЁfailedпјљCF8 еЏЄиЇ»ж‰«дёЂйЃЌпјЊжЉЉеЏЇи§Ѓdevicemappingе†™иї› hs56_log.txtпј€в‰¤96 жќЎпј‰пјЊ
     * дё‹ж¬Ўе®љbitвЂњеЌЎе€°еє•ењЁдёЌењЁ PCI дёЉ / ењЁе“ЄдёЄ BDFвЂќдёЂз›®дє†з„¶гЂ‚ */
    {
        UINTN b2, d2, f2, cnt = 0;
        Print(L"[50HX f] diag: CF8 visible devices (VEN:DEV @ BDF):\n");
        for (b2 = 0; b2 < 256; b2++) {
            for (d2 = 0; d2 < 32; d2++) {
                for (f2 = 0; f2 < 8; f2++) {
                    UINT32 id = u40x_pci_rbdf(b2, d2, f2, 0, 2);
                    if (id == 0xFFFFFFFFu || (id & 0xFFFFu) == 0u)
                        continue;
                    Print(L"%02x:%02x.%x  %04x:%04x\n",
                          (UINT32)b2, (UINT32)d2, (UINT32)f2,
                          (UINT32)(id & 0xFFFFu),
                          (UINT32)((id >> 16) & 0xFFFFu));
                    if (++cnt >= 96)
                        goto diag_done;
                }
            }
        }
diag_done: ;
    }
    Print(L"[50HX f] 40HX/90HX not found (both encodings)\n");
    return 0;
}

/* BAR0 decode + command|=MEMORY|BUS_MASTERпј€й»‘з›’ prepare_pci_resources з®ЂеЊ–з‰€пј‰ */
static int u40x_enable_bar(void)
{
    INTN enc = u40x_enc_found;
    UINT32 cmd = u40x_pci_rbdf(gBus, gDev, gFn, 0x04, enc);
    UINT32 bar0 = u40x_pci_rbdf(gBus, gDev, gFn, 0x10, enc);
    UINT32 bar0hi = 0;
    UINT32 type;

    if (cmd == 0xFFFFFFFFu || bar0 == 0xFFFFFFFFu) {
        Print(L"[40HX bar] config read failed (cmd=0x%08x bar0=0x%08x)\n",
              cmd, bar0);
        return -1;
    }
    if ((bar0 & 1u) != 0) {          /* I/O BAR? */
        Print(L"[40HX bar] BAR0 is I/O (0x%08x) вЂ” unexpected\n", bar0);
        return -2;
    }
    type = (bar0 >> 1) & 3u;
    if (type == 2u) {                /* 64-bit */
        bar0hi = u40x_pci_rbdf(gBus, gDev, gFn, 0x14, enc);
        if (bar0hi != 0) {
            Print(L"[40HX bar] WARNING BAR0 64-bit @0x%08x%08x (>4G MMIO not "
                  L"supported by 32-bit gBar0Base)\n", bar0hi, bar0 & ~0xFu);
            return -3;
        }
    }
    gBar0Base = bar0 & ~0xFu;
    Print(L"[40HX bar] cmd=0x%08x BAR0=0x%08x gBar0Base=0x%08x (enc=%d)\n",
          cmd, bar0, gBar0Base, (INTN)enc);
    u40x_pci_wbdf(gBus, gDev, gFn, 0x04, cmd | 0x6u, enc);  /* MEM | BUS_MASTER */
    cmd = u40x_pci_rbdf(gBus, gDev, gFn, 0x04, enc);
    Print(L"[40HX bar] command after |=0x6 = 0x%08x\n", cmd);
    return (cmd & 0x6u) == 0x6u ? 0 : -4;
}

/* 84MB е…Ёй›¶ dummy fwпј€ж— зЈЃз›дѕќиµ–пј›unlock_v2 еђЊж¬ѕ fallbackпј‰ */
static EFI_STATUS u40x_build_dummy_fw(UINT64 *dataPhys, UINT64 *dataSize)
{
    EFI_STATUS st;
    /* v63: ELF size еї…йЎ» = log53 зњџи§Јпј€Linux 40HX succeeded dmesgпј‰пјљ
     * "40HX GSP_FW: fwOffset=0x1fe200000 size=0x1bfadc8 ..."
     * = linux/firmware/gsp_tu10x.bin .fwimage е°єеЇё = 28.9MB зњџ GSP-RMгЂ‚
     * gspFwOffset = bootBinOffset - elfSize в†’ ELF size е†іе®љж•ґжќЎ WPR layoutпј›
     * ж—§еЂј 0x5053000(80MB dummy) и®© gspFwOffset/heap е…Ёй”™bit в†’ booter
     * verify meta layoutfailed в†’ exit 0x91пј€4166-4169 commentиЇ­д№‰пј‰гЂ‚ */
    UINT64 sz = 0x1bfadc8ULL;    /* зњџ GSP-RM ELF е°єеЇёпј€log53/gsp_tu10x .fwimageпј‰ */

    st = alloc_fwsec_buffer((UINTN)((sz + 0xFFF) >> 12), dataPhys);
    if (EFI_ERROR(st)) {
        Print(L"[40HX fw] alloc dummy: %r\n", st);
        return st;
    }
    SetMem((VOID *)(UINTN)*dataPhys, (UINTN)sz, 0);
    *dataSize = sz;
    Print(L"[40HX fw] dummy %dMB @0x%lx (ELF sz=0x%lx = log53 зњџеЂј)\n",
          (INTN)(sz >> 20), *dataPhys, sz);
    return EFI_SUCCESS;
}

/* radix-3 pageиЎЁпј€rootв†’L1в†’L2в†’dataпјЊv2.86 ж•™и®­пјљbooter и¦ЃpageиЎЁйќћ raw ELFпј‰ */
static EFI_STATUS u40x_build_radix(UINT64 dataPhys, UINT64 dataSize,
                                   UINT64 *tabPhysOut)
{
    UINT64 nData = (dataSize + 0xFFFu) >> 12;
    UINT64 nL2 = ((nData - 1) >> 9) + 1;
    UINT64 ptSize = (2 + nL2) << 12;
    UINT64 dataOff = ptSize;
    UINT64 allocSz = dataOff + dataSize;
    UINT64 tab = 0;
    UINT64 i;
    EFI_STATUS st;

    st = alloc_fwsec_buffer((UINTN)((allocSz + 0xFFFu) >> 12), &tab);
    if (EFI_ERROR(st)) {
        Print(L"[40HX rt] alloc radix-table: %r\n", st);
        return st;
    }
    SetMem((VOID *)(UINTN)tab, (UINTN)ptSize, 0);
    CopyMem((VOID *)(UINTN)(tab + dataOff), (VOID *)(UINTN)dataPhys,
            (UINTN)dataSize);
    for (i = 0; i < nData; i++)
        *(UINT64 *)(UINTN)(tab + 0x2000 + i * 8) = tab + dataOff + (i << 12);
    for (i = 0; i < nL2; i++)
        *(UINT64 *)(UINTN)(tab + 0x1000 + i * 8) = tab + 0x2000 + (i << 12);
    *(UINT64 *)(UINTN)tab = tab + 0x1000;
    __asm__ volatile("wbinvd" ::: "memory");
    Print(L"[40HX rt] radix-3 @0x%lx (L2=%d, data@+0x%lx)\n",
          tab, (INTN)nL2, dataOff);
    *tabPhysOut = tab;
    return EFI_SUCCESS;
}

/* ===== [11] best-effort ReBAR activation (BAR1, 16 or 32 GiB) =====
 * GPU-side port of the Linux 03-cmp50-rebar.patch: unlock the TU102 XVE
 * CYA and set the BAR1 size selector (8 = 16 GiB default; 9 = 32 GiB
 * via the rebar=32g override, proven on 20/22 GB mods in issue #47).
 * We run AFTER firmware
 * enumeration, so the enlarged BAR1 sticks only when the upstream bridge's
 * prefetchable window already covers a 16 GiB-aligned span вЂ” on other
 * boards every write is reverted and the boot continues stock
 * ("activated вЂ” lucky; failed вЂ” exactly as it was"). The kernel-side
 * pci_resize_resource equivalent is done directly: spec sizing probe via
 * CF8 (no ECAM dependency вЂ” works on CF8-only hosts) + base reassignment
 * inside the existing window. */
#define XVE_CYA_OFF      0x88724UL   /* CYA unlock (write 0x30 to unlock) */
#define XVE_CAP_OFF      0x88bbcUL   /* size mask (0x400 stock -> 0x7fc00) */
#define XVE_CFG_OFF      0x88dccUL   /* size selector (0 stock -> 8) */
#define XVE_CFG_SEL_MASK 0x0000000FU
#define XVE_CFG_ENABLE   0x80000000U

/* Config access MUST reuse the GPU's discovery encode: cfg_read/write32 go
 * through gRb with one fixed layout and return zeros on CF8-found (enc=2)
 * hosts вЂ” the issue #47 log showed cmd=0x0 / BAR1=0x0 on a live card. */
static UINT32 rebar_rd(UINTN reg)
{
    return u40x_pci_rbdf(gBus, gDev, gFn, reg, u40x_enc_found);
}

static VOID rebar_wr(UINTN reg, UINT32 v)
{
    u40x_pci_wbdf(gBus, gDev, gFn, reg, v, u40x_enc_found);
}

static VOID
u40x_rebar_revert(UINT32 cfg, UINT32 cya, UINT32 cmd, UINT32 b1lo, UINT32 b1hi)
{
    rebar_wr(0x14, b1lo);
    rebar_wr(0x18, b1hi);
    rebar_wr(0x04, cmd);             /* decode back on first... */
    mmio_write32(XVE_CFG_OFF, cfg);  /* ...then XVE via BAR0 MMIO */
    mmio_write32(XVE_CYA_OFF, cya);
    (void)mmio_read32(XVE_CYA_OFF);
}

/* rebar=32g override (issue #47: selector 9 proven on 20/22 GB mods).
 * Same two channels as fb=20g: the "rebar=32g" LoadOptions token
 * (efibootmgr -u / GRUB) or the 50HXRB="32G" UEFI variable (Windows).
 * Default stays the proven selector 8 (16 GiB). */
static BOOLEAN
u40x_rebar32(EFI_HANDLE IH)
{
    static EFI_GUID gvGuid = EFI_GLOBAL_VARIABLE;
    UINTN sz = 8;
    CHAR16 buf[4] = {0, 0, 0, 0};
    UINT32 attr = 0;
    EFI_STATUS st;

    if (IH && u40x_has_load_option(IH, L"rebar=32g"))
        return TRUE;
    st = uefi_call_wrapper(RT->GetVariable, 5, L"50HXRB", &gvGuid,
                           &attr, &sz, buf);
    return !EFI_ERROR(st) && sz >= 6 &&
           buf[0] == L'3' && buf[1] == L'2' && buf[2] == L'G';
}

static VOID
u40x_rebar_try(UINT64 want, UINT32 selector)
{
    UINT32 cya, cfg, cap, cmd, b1lo, b1hi, rlo, rhi, dw;
    UINT64 b1base, wbase, wlim, cand;
    UINTN bb = 0, bd = 0, bf = 0;

    cya    = mmio_read32(XVE_CYA_OFF);
    cfg    = mmio_read32(XVE_CFG_OFF);
    cap    = mmio_read32(XVE_CAP_OFF);
    cmd    = rebar_rd(0x04);
    b1lo   = rebar_rd(0x14);
    b1hi   = rebar_rd(0x18);
    b1base = (UINT64)(b1lo & 0xFFFFFFF0U) | ((UINT64)b1hi << 32);
    Print(L"[rebar] XVE cya=0x%08x cfg=0x%08x cap=0x%08x\n", cya, cfg, cap);
    Print(L"[rebar] BAR1 base=0x%llx flags=0x%x cmd=0x%08x\n",
          b1base, b1lo & 0xFU, cmd);

    if ((b1lo & 0xFU) != 0xCU) {
        Print(L"[rebar] BAR1 is not 64-bit prefetchable вЂ” skip\n");
        return;
    }
    if (!find_bridge_to(gBus, &bb, &bd, &bf)) {
        Print(L"[rebar] upstream bridge not found вЂ” skip\n");
        return;
    }
    /* prefetchable window of the upstream bridge (type-1 regs 0x24..0x2C) */
    dw    = pci_cfg_rd_idx(gBrIdx, bb, bd, bf, 0x24);
    wbase = (UINT64)(((dw >> 4) & 0xFFFU) << 20) |
            ((UINT64)pci_cfg_rd_idx(gBrIdx, bb, bd, bf, 0x28) << 32);
    wlim  = (UINT64)(((dw >> 20) & 0xFFFU) << 20) |
            ((UINT64)pci_cfg_rd_idx(gBrIdx, bb, bd, bf, 0x2C) << 32) |
            0xFFFFFULL;
    Print(L"[rebar] bridge %02x:%02x.%x pref window 0x%llx..0x%llx\n",
          (UINT32)bb, (UINT32)bd, (UINT32)bf, wbase, wlim);
    if (((dw >> 4) & 0xFFFU) == 0 && ((dw >> 20) & 0xFFFU) == 0) {
        Print(L"[rebar] prefetch window disabled вЂ” skip\n");
        return;
    }

    /* keep the current base when it is already size-aligned and fits;
     * otherwise relocate to the lowest aligned span in the window
     * (the prefetchable window hosts only the GPU BAR1 on these hosts) */
    if ((b1base & (want - 1)) == 0 && b1base + want - 1 <= wlim) {
        cand = b1base;
    } else {
        cand = (wbase + want - 1) & ~(want - 1);
        if (cand + want - 1 > wlim) {
            Print(L"[rebar] no %d GiB-aligned span in window вЂ” skip\n",
                  (INT32)(want >> 30));
            return;
        }
        Print(L"[rebar] relocating BAR1 0x%llx -> 0x%llx\n", b1base, cand);
    }

    /* activate: CYA unlock + size selector, verified by readback */
    mmio_write32(XVE_CYA_OFF, 0x30U);
    mmio_write32(XVE_CFG_OFF, (cfg & ~XVE_CFG_SEL_MASK) | XVE_CFG_ENABLE | selector);
    if ((mmio_read32(XVE_CFG_OFF) & (XVE_CFG_ENABLE | XVE_CFG_SEL_MASK))
        != (XVE_CFG_ENABLE | selector)) {
        Print(L"[rebar] XVE readback failed (cfg now 0x%08x) вЂ” revert\n",
              mmio_read32(XVE_CFG_OFF));
        u40x_rebar_revert(cfg, cya, cmd, b1lo, b1hi);
        return;
    }

    /* resize + reassign BAR1 with decode off (spec sizing sequence) */
    rebar_wr(0x04, cmd & ~0x2U);
    rebar_wr(0x14, 0xFFFFFFFFU);
    rebar_wr(0x18, 0xFFFFFFFFU);
    rlo = rebar_rd(0x14);
    rhi = rebar_rd(0x18);
    if (rlo != 0xFFFFFFFCU || rhi != (UINT32)((want - 1) >> 32)) {
        Print(L"[rebar] size probe 0x%08x/0x%08x (want FFFFFFFC/%08x)"
              L" вЂ” revert\n", rlo, rhi, (UINT32)((want - 1) >> 32));
        u40x_rebar_revert(cfg, cya, cmd, b1lo, b1hi);
        return;
    }
    rebar_wr(0x14, (UINT32)cand | 0xCU);
    rebar_wr(0x18, (UINT32)(cand >> 32));
    rebar_wr(0x04, cmd);                 /* original cmd = decode on */

    /* verify the assignment and that VRAM really answers through it */
    {
        UINT32 vlo = rebar_rd(0x14), vhi = rebar_rd(0x18);
        volatile UINT32 *p0 = (volatile UINT32 *)(UINTN)cand;
        volatile UINT32 *p1 = (volatile UINT32 *)(UINTN)(cand + want / 2);
        UINT32 v0 = *p0, v1 = *p1;
        if ((((UINT64)(vlo & 0xFFFFFFF0U)) | ((UINT64)vhi << 32)) != cand ||
            (v0 == 0xFFFFFFFFU && v1 == 0xFFFFFFFFU)) {
            Print(L"[rebar] aperture verify failed (base %08x_%08x, "
                  L"v0=0x%08x v1=0x%08x) вЂ” revert\n", vhi, vlo, v0, v1);
            u40x_rebar_revert(cfg, cya, cmd, b1lo, b1hi);
            return;
        }
        Print(L"[rebar] aperture ok: [+0]=0x%08x [+mid]=0x%08x\n", v0, v1);
    }
    Print(L"[rebar] BAR1 %d GiB active @ 0x%llx (was 0x%llx) вЂ” lucky!\n",
          (INT32)(want >> 30), cand, b1base);
}

/* ===== v55 дё»entryпј€DIRECT_SEC2пјЊ40HXпј‰ ===== */

/* ===== HS53: dynamic free MMIO hole search for HDA BAR relay =====
 * Finds a free 32 MiB window below 4 GiB using the UEFI memory map plus a
 * PCI config scan of buses 0..31 (bridge windows + endpoint BARs), locates
 * the GPU's upstream root port by secondary bus number, and relays the
 * root-port non-prefetchable window there: GPU BAR0 -> hole, HDA fn1 BAR0 ->
 * hole+16 MiB. No hardcoded board IDs or addresses.
 * First pass treats all memory-map entries as occupied; if no hole is found
 * (firmware that marks the whole PCI aperture as EfiMemoryMappedIO), retries
 * ignoring EfiMemoryMappedIO / EfiMemoryMappedIOPortSpace entries. */
typedef struct { UINT64 lo, hi; } HS53_RANGE;
#define HS53_MAX_RANGES 512
static HS53_RANGE hs53_occ[HS53_MAX_RANGES];
static UINTN hs53_occ_n = 0;

static void hs53_add(UINT64 lo, UINT64 hi)
{
    if (hi <= lo || lo >= 0x100000000ULL) return;
    if (hi > 0x100000000ULL) hi = 0x100000000ULL;
    if (hs53_occ_n < HS53_MAX_RANGES) {
        hs53_occ[hs53_occ_n].lo = lo;
        hs53_occ[hs53_occ_n].hi = hi;
        hs53_occ_n++;
    }
}

static int hs53_hit(UINT64 lo, UINT64 hi)
{
    UINTN i;
    for (i = 0; i < hs53_occ_n; i++)
        if (lo < hs53_occ[i].hi && hi > hs53_occ[i].lo) return 1;
    return 0;
}

static UINT32 hs53_rd(UINTN bus, UINTN dev, UINTN fn, UINTN reg)
{
    return u40x_pci_rbdf(bus, dev, fn, reg, 2);
}

static void hs53_wr(UINTN bus, UINTN dev, UINTN fn, UINTN reg, UINT32 val)
{
    u40x_pci_wbdf(bus, dev, fn, reg, val, 2);
}

static void hs53_collect_mmap(int include_mmio, int do_log)
{
    UINTN mapSize = 0, mapKey = 0, descSize = 0, i;
    UINT32 descVer = 0;
    EFI_MEMORY_DESCRIPTOR *map = NULL;
    EFI_STATUS st;
    UINTN logged = 0;
    st = uefi_call_wrapper(BS->GetMemoryMap, 5, &mapSize, NULL, &mapKey, &descSize, &descVer);
    if (st != EFI_BUFFER_TOO_SMALL || mapSize == 0 || descSize == 0) {
        if (do_log) Print(L"[HS53] MMAP probe st=%r size=%lu dsz=%lu\n", st, (UINT64)mapSize, (UINT64)descSize);
        return;
    }
    mapSize += 4096;
    st = uefi_call_wrapper(BS->AllocatePool, 3, EfiLoaderData, mapSize, (VOID **)&map);
    if (EFI_ERROR(st) || !map) return;
    st = uefi_call_wrapper(BS->GetMemoryMap, 5, &mapSize, map, &mapKey, &descSize, &descVer);
    if (EFI_ERROR(st)) { uefi_call_wrapper(BS->FreePool, 1, map); return; }
    for (i = 0; i + descSize <= mapSize; i += descSize) {
        EFI_MEMORY_DESCRIPTOR *d = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)map + i);
        UINT64 lo = d->PhysicalStart;
        UINT64 hi = lo + d->NumberOfPages * 4096ULL;
        if (do_log && lo >= 0x80000000ULL && lo < 0x100000000ULL && logged < 24) {
            Print(L"[HS53] MMAP t=%u %lx-%lx\n", (UINT64)d->Type, lo, hi);
            logged++;
        }
        if (!include_mmio && (d->Type == EfiMemoryMappedIO || d->Type == EfiMemoryMappedIOPortSpace))
            continue;
        if (lo < 0x100000000ULL) hs53_add(lo, hi);
    }
    uefi_call_wrapper(BS->FreePool, 1, map);
}

static void hs53_collect_pci(UINTN gpu_bus, UINTN *rb, UINTN *rd, UINTN *rf, UINTN *rfound)
{
    UINTN bus, dev, fn;
    for (bus = 0; bus < 32; bus++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                UINT32 id = hs53_rd(bus, dev, fn, 0x00);
                UINT32 basecls;
                if (id == 0xFFFFFFFFu || id == 0) continue;
                basecls = (hs53_rd(bus, dev, fn, 0x08) >> 16) & 0xFFFF;
                if (basecls == 0x0604) {
                    UINT32 h18 = hs53_rd(bus, dev, fn, 0x18);
                    UINT32 sec = (h18 >> 8) & 0xFF;
                    UINT32 pri = h18 & 0xFF;
                    UINT32 v20 = hs53_rd(bus, dev, fn, 0x20);
                    UINT32 lo20 = v20 & 0xFFF0u, hi20 = (v20 >> 16) & 0xFFF0u;
                    if (sec == gpu_bus && pri <= gpu_bus && !*rfound) {
                        *rb = bus; *rd = dev; *rf = fn; *rfound = 1;
                    }
                    if (lo20 != 0 && lo20 <= hi20) {
                        UINT64 lo = ((UINT64)lo20) << 16;
                        UINT64 hi = (((UINT64)hi20) << 16) | 0xFFFFFULL;
                        if (lo < 0x100000000ULL) hs53_add(lo, hi + 1);
                    }
                    {
                        UINT32 v24 = hs53_rd(bus, dev, fn, 0x24);
                        UINT32 ub = hs53_rd(bus, dev, fn, 0x28);
                        UINT32 ul = hs53_rd(bus, dev, fn, 0x2C);
                        UINT32 lo24 = v24 & 0xFFF0u, hi24 = (v24 >> 16) & 0xFFF0u;
                        if (lo24 != 0 && lo24 <= hi24) {
                            UINT64 lo = (((UINT64)ub) << 32) | (((UINT64)lo24) << 16);
                            UINT64 hi = (((UINT64)ul) << 32) | (((UINT64)hi24) << 16) | 0xFFFFFULL;
                            if (lo < 0x100000000ULL) hs53_add(lo, hi + 1);
                        }
                    }
                } else {
                    UINTN b = 0x10;
                    int is_disp = (basecls == 0x0300 || basecls == 0x0380);
                    while (b <= 0x24) {
                        UINT32 bar = hs53_rd(bus, dev, fn, b);
                        UINT64 base;
                        if (bar == 0 || bar == 0xFFFFFFFFu) { b += 4; continue; }
                        if (bar & 1u) { b += 4; continue; }
                        base = (UINT64)(bar & ~0xFu);
                        if ((bar & 0x6u) == 4u) {
                            UINT32 hi = hs53_rd(bus, dev, fn, b + 4);
                            base |= ((UINT64)hi) << 32;
                            b += 8;
                        } else {
                            b += 4;
                        }
                        if (base != 0 && base < 0x100000000ULL) {
                            UINT64 sz = is_disp ? 0x1000000ULL : 0x100000ULL;
                            hs53_add(base, base + sz);
                        }
                    }
                }
            }
        }
    }
}

static UINT64 hs53_find_hole(void)
{
    UINT64 cand = 0xFA000000ULL;
    for (;;) {
        if (!hs53_hit(cand, cand + 0x02000000ULL)) return cand;
        if (cand == 0x80000000ULL) break;
        cand -= 0x01000000ULL;
    }
    return 0;
}

static void hs53_audio_dynamic(void)
{
    UINT32 a15c0 = mmio_read32(0x0008A15Cu);
    UINT32 fn1id;
    UINTN rb = 0, rd = 0, rf = 0, rfound = 0;
    UINT64 hole;
    UINT32 root_reg, old_root_reg;
    int pass;

    Print(L"[HS53] PRE a15c=%08x pcfg0_hdr=%08x pcfg1_id=%08x fn1=%08x\n",
          a15c0, mmio_read32(0x0008800Cu), mmio_read32(0x0008A000u),
          u40x_pci_rbdf(gBus, gDev, 1, 0x00u, 2));
    mmio_write32(0x0008A15Cu, 0x0000000Fu);
    uefi_call_wrapper(BS->Stall, 1, 50000);
    fn1id = u40x_pci_rbdf(gBus, gDev, 1, 0x00u, 2);
    Print(L"[HS53] AUDIO_EN a15c=%08x fn0_cfg0c=%08x fn1=%08x\n",
          mmio_read32(0x0008A15Cu), u40x_pci_rbdf(gBus, gDev, 0, 0x0Cu, 2), fn1id);
    if (fn1id != 0x10f710deu) { Print(L"[HS53] AUDIO_SKIP no_fn1\n"); return; }

    hole = 0;
    for (pass = 0; pass < 2 && !hole; pass++) {
        hs53_occ_n = 0;
        hs53_collect_mmap((pass == 0) ? 1 : 0, pass == 0);
        hs53_collect_pci(gBus, &rb, &rd, &rf, &rfound);
        Print(L"[HS53] PASS=%d ROOT_FOUND=%lu bus=%lu dev=%lu fn=%lu occ=%lu\n",
              (UINT64)(pass + 1), (UINT64)rfound, (UINT64)rb, (UINT64)rd, (UINT64)rf, (UINT64)hs53_occ_n);
        if (!rfound) return;
        hole = hs53_find_hole();
    }
    Print(L"[HS53] HOLE=%lx\n", hole);
    if (hole == 0) return;
    {
        UINT32 bf = (UINT32)((hole >> 16) & 0xFFF0u);
        UINT32 lf = (UINT32)(((hole + 0x01FFFFFFULL) >> 16) & 0xFFF0u);
        root_reg = (lf << 16) | bf;
    }
    old_root_reg = hs53_rd(rb, rd, rf, 0x20);
    Print(L"[HS53] ROOT_MEM old=%08x new=%08x hole=%lx\n", old_root_reg, root_reg, hole);
    hs53_wr(rb, rd, rf, 0x20, root_reg);
    hs53_wr(gBus, gDev, 0, 0x10, (UINT32)hole);
    hs53_wr(gBus, gDev, 1, 0x10, (UINT32)(hole + 0x01000000ULL));
    hs53_wr(gBus, gDev, 1, 0x04, 0x00000006u);
    Print(L"[HS53] RELAY root_mem=%08x fn0_bar0=%08x fn1_bar0=%08x fn1_cmd=%08x\n",
          hs53_rd(rb, rd, rf, 0x20), hs53_rd(gBus, gDev, 0, 0x10),
          hs53_rd(gBus, gDev, 1, 0x10), hs53_rd(gBus, gDev, 1, 0x04));
}

static BOOLEAN g_flr_done = FALSE;
static UINT32 flr_cfg_rd(UINTN off) { return u40x_pci_rbdf(gBus, gDev, gFn, off, 2); }
static void flr_cfg_wr(UINTN off, UINT32 v) { u40x_pci_wbdf(gBus, gDev, gFn, off, v, 2); }
static EFI_STATUS flr_issue(void)
{
    UINT32 capPtr = flr_cfg_rd(0x34) & 0xFFu;
    UINT32 guard = 0;
    while (capPtr && capPtr < 0x100u && guard++ < 64u) {
        UINT32 hdr = flr_cfg_rd(capPtr);
        if ((hdr & 0xFFu) == 0x10u) {
            UINT32 devctl = flr_cfg_rd(capPtr + 0x08u) & 0xFFFFu;
            Print(L"[HS57] CF8 FLR cap=0x%x devctl=%04x\n", capPtr, devctl);
            flr_cfg_wr(capPtr + 0x08u, devctl | (1u << 15));
            uefi_call_wrapper(BS->Stall, 1, 200000);
            Print(L"[HS57] CF8 FLR issued\n");
            return EFI_SUCCESS;
        }
        capPtr = (hdr >> 8) & 0xFFu;
    }
    Print(L"[HS57] CF8 FLR PCIe cap not found cap=0x%x\n", capPtr);
    return EFI_NOT_FOUND;
}

EFI_STATUS
efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
    EFI_STATUS Status = EFI_SUCCESS;
    BOOLEAN returnToGrub;
    UINT64 v67Phys = 0, v67LowPhys = 0;
    UINT64 ucodePhys = 0, blPhys = 0;
    UINT64 radixPhys = 0, radixTabPhys = 0, radixSize = 0;
    UINT64 fwPhys = 0, fwSize = 0;
    UINT64 wprMetaPhys = 0;
    GspFwWprMeta *wprMeta = NULL;
    UINT32 boot0 = 0;
    UINTN i;

    InitializeLib(ImageHandle, SystemTable);
    /* v1.50 (Linux build): with the stock crt0 entry the u40x_entry wrapper
     * never runs, so open the ESP log here instead (same effect: all later
     * Print output lands in \hs56_log.txt on our boot device). The gnu-efi
     * ImageHandle global is also unset under crt0 (u40x_entry used to set
     * it), so record the real handle for the VBIOS dumper as well. */
    g_IH = ImageHandle;
    /* issue #36: capture our loaded binary size for the chainload
     * self-detection fallback. The Windows installer deploys our
     * binary to two paths (\EFI\50HX\50HXUNLK.EFI + \EFI\Boot\bootx64.efi);
     * a path-only "is this me" check misses the second copy and lets
     * the chainload load it (which restarts the EFI = loop). */
    {
        EFI_LOADED_IMAGE *li0 = NULL;
        if (!uefi_call_wrapper(BS->HandleProtocol, 3, ImageHandle,
                &LoadedImageProtocol, (VOID**)&li0) && li0)
            g_ourImageSize = (UINTN)li0->ImageSize;
    }
    u40x_open_log(ImageHandle);
    Print(L"\n=== CMP50HX Unlock HS57 (TU102 GSP WITH_LOADER, 68SM two-pass FLR) ===\n");
    returnToGrub = u40x_has_load_option(ImageHandle, L"--return-to-grub");
    if (returnToGrub)
        Print(L"[50HX] GRUB handoff mode: internal chainload disabled\n");
    else
        /* Read the OS loader into RAM BEFORE the unlock: the SFS fallback in
         * chainload_preloaded() hangs on some AMI firmwares, so this is the
         * path that must succeed. The call was lost when the 90HX branch was
         * dropped (fffb5b9), which left every boot on the hangy fallback. */
        preload_os_loader(ImageHandle);

    /* ---------- [1] ж‰ѕеЌЎпј€й»‘з›’ fast-probe + жњ‰з•Њпј‰ ---------- */
    if (!u40x_find_gpu()) {
        Print(L"[50HX] GPU not found; abort\n");
        return returnToGrub ? EFI_SUCCESS : EFI_NOT_FOUND;
    }

    /* ---------- [2] BAR0 enable ---------- */
    if (u40x_enable_bar()) {
        Print(L"[50HX] BAR enable failed; abort\n");
        return returnToGrub ? EFI_SUCCESS : EFI_DEVICE_ERROR;
    }
    /* Detect the card SKU from the WPR2 the VBIOS POST latched (10 GiB vs 20 GiB).
     * Must happen before any code path that consumes g_fbSize / g_frtsOffset
     * (build_wpr_meta below, fwsec_boot_gsp_50hx in step [8b]). Cold POST with
     * no VBIOS FWSEC keeps the 10 GiB defaults вЂ” same fallback as before. */
    detect_fb_size(ImageHandle);
#ifdef VBIOS_DUMP
    u40x_vbios_dump();          /* v65: after BAR enable; -> \50hx_vbios.bin */
#endif

    /* ---------- [3] BOOT0 иЉЇз‰‡verify ---------- */
    boot0 = mmio_read32(0x00000000UL);
    Print(L"[50HX] BOOT0=0x%08x (expect arch 0x16<<24 = TU10x)\n", boot0);
    if ((boot0 & 0xFF000000u) != 0x16000000u && boot0 != 0x0FFFFFFFu) {
        Print(L"[50HX] BOOT0 unexpected вЂ” continue anyway (readback may be "
              L"gated); dumping key regs\n");
    }
    dump_regs(L"[v55 boot]");

    /* ---------- [4] еї«жЌ·pathпјљunlock / з›ґе†™еЏЇзІ ---------- */
    if (is_unlocked()) {
        Print(L"[50HX] already unlocked (SS0/SS1 exact) вЂ” skip injection\n");
        goto done;
    }
    if (direct_write_probe()) {
        Print(L"[50HX] direct MMIO probe succeeded вЂ” skip booter\n");
        goto done;
    }

pass2_restart:
    /* ---------- [5] GFW status + timeseed ---------- */
    if ((mmio_read32(REG_GFW_BOOT_OK) & 0xFFu) != 0xFFu) {
        Print(L"[50HX] GFW not ready (0x%08x), waiting...\n",
              mmio_read32(REG_GFW_BOOT_OK));
        for (i = 0; i < 200; i++) {
            uefi_call_wrapper(BS->Stall, 1, 50000);
            if ((mmio_read32(REG_GFW_BOOT_OK) & 0xFFu) == 0xFFu)
                break;
        }
        Print(L"[50HX] GFW after wait = 0x%08x\n", mmio_read32(REG_GFW_BOOT_OK));
    } else {
        Print(L"[50HX] GFW OK (0x%08x)\n", mmio_read32(REG_GFW_BOOT_OK));
    }
    set_gpu_time();

    /* ---------- [6] иЅЅиЌ·/ucode/BL allocateпј€>4G й«ж§ЅпјЊдёЋ unlock_v2 еђЊpolicyпј‰ ---------- */
    Status = alloc_fwsec_buffer((V67_SIZE + 0xFFFu) >> 12, &v67Phys);
    if (EFI_ERROR(Status)) { Print(L"[50HX] alloc v67: %r\n", Status); goto done; }
    CopyMem((VOID *)(UINTN)v67Phys, v67_payload_bin, V67_SIZE);
    /* v61: **дёЌе†Ќ low-copy е€° <4GB**гЂ‚869 иЎЊcommentпј€v2.63 е®ћжµ‹пјЊlockеЌЎ 40HXпј‰пјљ
     * "booter д»Ћ sysmem иЇ» WPR meta/V67вЂ”вЂ”<4GB readиў«lock (exit 0x91)"гЂ‚
     * driver TU102 (kgspExecuteBooterLoad_TU102) з”Ё mailbox0/1 = LO32/HI32
     * дј  64 bitphysicaladdressпјЊmeta жњ¬дЅ“ењЁ >4GB (driver 0x110BB0000)гЂ‚v55 еј•е…Ґзљ„
     * "signaturebuffer <4Gпј€booter 32 bitиЇ»пј‰" жЇ 90HX иЂЃеЃ‡и®ѕпјЊењЁ TU102 дёЉеЏЌдє†гЂ‚
     * v60 е®ћжњє mbox0=0x91 еЏЇе¤ЌзЋ° в†’ v67/meta йѓЅењЁ <4GBпјЊbooter иЇ»иў«lockгЂ‚ */
    __asm__ volatile("wbinvd" ::: "memory");
    Print(L"[50HX] v67 payload @0x%lx (0x%x B, >4GB)\n", v67Phys, V67_SIZE);

    Status = alloc_fwsec_buffer((BOOTER_UCODE_SIZE + 0xFFFu) >> 12, &ucodePhys);
    if (EFI_ERROR(Status)) { Print(L"[50HX] alloc ucode: %r\n", Status); goto done; }
    CopyMem((VOID *)(UINTN)ucodePhys, booter_ucode_prod, BOOTER_UCODE_SIZE);
    Print(L"[50HX] booter ucode @0x%lx (0x%x B, TU102 geom)\n",
          ucodePhys, BOOTER_UCODE_SIZE);

    Status = alloc_fwsec_buffer((GSP_RM_BOOT_SIZE + 0xFFFu) >> 12, &blPhys);
    if (EFI_ERROR(Status)) { Print(L"[50HX] alloc bl: %r\n", Status); goto done; }
    CopyMem((VOID *)(UINTN)blPhys, gsp_rm_boot_dbg, GSP_RM_BOOT_SIZE);

    /* ---------- [7] dummy fw + radix-3 иЎЁ + WPR meta (fbSize=8GB) ---------- */
    if (EFI_ERROR(u40x_build_dummy_fw(&fwPhys, &fwSize)))
        goto done;
    if (EFI_ERROR(u40x_build_radix(fwPhys, fwSize, &radixTabPhys)))
        goto done;
    radixPhys = radixTabPhys;
    radixSize = fwSize;

    Status = alloc_fwsec_buffer((WPR_META_SIZE + 0xFFFu) >> 12, &wprMetaPhys);
    if (EFI_ERROR(Status)) { Print(L"[50HX] alloc meta: %r\n", Status); goto done; }
    wprMeta = (GspFwWprMeta *)(UINTN)wprMetaPhys;
    Print(L"[50HX] build_wpr_meta (fbSize=0x%llx)\n", g_fbSize);
    build_wpr_meta(wprMeta, radixPhys, radixSize, v67Phys,
                   g_fbSize, blPhys, GSP_RM_BOOT_SIZE);
    __asm__ volatile("wbinvd" ::: "memory");
    Print(L"[50HX] meta@0x%lx radix@0x%lx ucode@0x%lx v67@0x%lx fb=0x%lx\n",
          wprMetaPhys, radixPhys, ucodePhys, v67Phys, wprMeta->fbSize);

    /* ---------- [7.5] v69: йў„иЅЅжЋўжµ‹пј€еї…йЎ»ењЁд»»дЅ• engine reset д№‹е‰Ќпј‰ ----------
     * log53: FWSEC_COMPLETE_GSP_UNTOUCHED вЂ” Linux succeededpathй‡Њ FWSEC з”±
     * POST/VBIOS йў„иЅЅењЁ GSP secure IMEMпјЊdriverеЏЄtriggerдёЌй‡ЌиЈ…гЂ‚и‹Ґ 40HX еђЊж ·
     * йў„иЅЅпјЊе€™ [8b] зљ„ code loadзєЇе±ће¤љдЅ™пј€дё” SEC е†™дёЌе…Ґзљ„еЋџе› =hardwarelock
     * иЇҐеЊєпј‰гЂ‚жЋўжµ‹ж”ѕењЁ kill GFW е‰ЌпјЊеЇ№жЇ” kill еђЋе·®еј‚гЂ‚ */
    /* probe_preload() skipped in slim build (diagnostic only) */

    /* ---------- [7.6] v1.50: WPR2 snapshot before any engine reset ----------
     * On CMP 50HX the VBIOS POST already ran FWSEC (GFW), so WPR2 is up
     * before we touch anything (live proof: dmesg
     * FWSEC_COMPLETE_GSP_UNTOUCHED / WPR=027fee00:027fe000). Capture it so
     * step [8b] can skip the manual FWSEC boot when the state survives. */
    g_Wpr2LoPreKill = mmio_read32(REG_PFB_MMU_WPR2_LO);
    g_Wpr2HiPreKill = mmio_read32(REG_PFB_MMU_WPR2_HI);
    Print(L"[50HX] WPR2 pre-kill: hi=0x%08x lo=0x%08x\n",
          g_Wpr2HiPreKill, g_Wpr2LoPreKill);

    /* ---------- [8] kill GFW + SEC2 unlockжЈЂжџҐ ---------- */
    gsp_engine_reset();
    uefi_call_wrapper(BS->Stall, 1, 200000);
    {
        UINT32 cpuctl = mmio_read32(SEC2_CPUCTL);
        UINT32 dmatrf = mmio_read32(SEC2_DMATRFCMD);
        UINT32 fbictl = mmio_read32(SEC2_FBIF_CTL);
        UINT32 bcr    = mmio_read32(SEC2_BCR_CTRL);
        Print(L"[50HX] SEC2 post-kill: CPUCTL=0x%08x DMATRFCMD=0x%08x "
              L"FBIF_CTL=0x%08x BCR=0x%08x\n", cpuctl, dmatrf, fbictl, bcr);
        if (((cpuctl & 0xBADF0000u) == 0xBADF0000u) ||
            ((dmatrf & 0xBADF0000u) == 0xBADF0000u)) {
            Print(L"[50HX] SEC2 locked вЂ” BCR CORE_SELECT=FALCON (0x841668=0)...\n");
            mmio_write32(SEC2_BCR_CTRL, 0x0);
            for (i = 0; i < 16; i++) mmio_read32(SEC2_BCR_CTRL);
            uefi_call_wrapper(BS->Stall, 1, 10000);
            cpuctl = mmio_read32(SEC2_CPUCTL);
            Print(L"[50HX] SEC2 CPUCTL after BCR=0: 0x%08x\n", cpuctl);
        }
        if ((cpuctl & 0xBADF0000u) == 0xBADF0000u) {
            Print(L"[50HX] SEC2 still locked вЂ” stop\n");
            goto done;
        }
        Print(L"[50HX] SEC2 unlocked вЂ” direct booter load (DIRECT_SEC2)\n");
    }

    /* ---------- [8b] FWSEC on GSP в†’ FRTS в†’ WPR2 up (fallback only) ---------
     * v1.50: 50HX native FWSEC (extracted from the board ROM 90.02.60.00.1A,
     * geometry identical to the 40HX blob). Run it ONLY when WPR2 is down
     * after the GFW kill: our dmesg evidence shows POST leaves WPR2 up, and
     * if that state survives the kill the manual FWSEC boot is redundant.
     * Failure is not fatal: step [9] proceeds as a control either way. */
    {
        EFI_PHYSICAL_ADDRESS fwsecPhys = 0;
        BOOLEAN wprUp = FALSE;
        BOOLEAN wpr2UpNow =
            (mmio_read32(REG_PFB_MMU_WPR2_LO) == g_wpr2LoUp &&
             mmio_read32(REG_PFB_MMU_WPR2_HI) == g_wpr2HiUp);
        if (wpr2UpNow) {
            Print(L"[50HX fwsec50] WPR2 up after GFW kill вЂ” skip FWSEC\n");
        } else {
        if (g_Wpr2LoPreKill == g_wpr2LoUp)
            Print(L"[50HX fwsec50] WPR2 was up pre-kill but dropped вЂ” re-run FWSEC\n");
        Status = alloc_fwsec_buffer((UINTN)((FW50_BLOB_SIZE + 0xFFFu) >> 12),
                                    &fwsecPhys);
        if (!EFI_ERROR(Status) && fwsecPhys) {
            CopyMem((VOID *)(UINTN)fwsecPhys, fwsec_50hx_prod_bin,
                    FW50_BLOB_SIZE);
            __asm__ volatile("wbinvd" ::: "memory");
            Print(L"[50HX fwsec50] prod blob @0x%lx (0x%x B, 50HX native)\n",
                  fwsecPhys, FW50_BLOB_SIZE);
            wprUp = fwsec_boot_gsp_50hx(fwsecPhys);
        } else {
            Print(L"[50HX fwsec50] alloc fail %r\n", Status);
        }
        } /* WPR2 was down: manual FWSEC path */
        Print(L"[50HX fwsec50] WPR2 now: hi=0x%08x lo=0x%08x %s\n",
              mmio_read32(REG_PFB_MMU_WPR2_HI), mmio_read32(REG_PFB_MMU_WPR2_LO),
              wprUp ? L"(UP!)" : L"(still down)");
    }

    /* ---------- [9] DIRECT_SEC2пјљSEC2 booterпј€V67 canaryпј‰ ---------- */
    /* slim: wait for GSP falcon halted (FWSEC done) before SEC2 booter - timing-independent */
    for (i = 0; i < 2000u; i++) {
        if (mmio_read32(0x00110100u) & 0x10u) break;
        uefi_call_wrapper(BS->Stall, 1, 1000);
    }
    Print(L"[SLIM] GSP cpuctl wait i=%u val=%08x\n", (UINT32)i, mmio_read32(0x00110100u));
    sec2_health(L"v55-pre-booter");
    CopyMem((VOID *)(UINTN)ucodePhys, booter_ucode_prod, BOOTER_UCODE_SIZE);
    /* driverloadе‰ЌжЉЉ SIG_PROD(16B AES) write image[PATCH_LOC=0x8700]
     * (= DMEM[hsSigDmemAddr=0x200])вЂ”вЂ”BROM verify signatureе°±д»Ћиї™дёЄ DMEM bitиЇ»signatureпј›
     * дёЌе†™е€™ booter иµ°verify signatureз›ґжЋҐfailedгЂ‚byteеЏ–и‡Єdecompress bindata
     * kgspGetBinArchiveBooterLoadUcode_TU102 ...SIG_PROD.binгЂ‚ */
    {
        static const UINT8 u40x_booter_sig_prod[16] = {
            0x32,0x60,0x43,0x67, 0x98,0x89,0x7b,0x06,
            0xe8,0x5f,0x1a,0xa8, 0x71,0x43,0x5d,0xcb
        };
        CopyMem((VOID *)(UINTN)(ucodePhys + BOOTER_SIG_PATCH_LOC),
                u40x_booter_sig_prod, sizeof(u40x_booter_sig_prod));
    }
    __asm__ volatile("wbinvd" ::: "memory");
    u40x_log_dump();
    Print(L"[50HX] booter_load_tu102_direct (ports, BOOTVEC=0, RM=0x162000A1)...\n");
    Status = booter_load_tu102_direct(wprMetaPhys, ucodePhys);
    Print(L"[50HX] booter_load_tu102_direct returned %r\n", Status);
    u40x_log_dump();
    if (EFI_ERROR(Status)) {
        Print(L"[HS48] direct booter failed %r; STOP, no burn.\n", Status);
        for (;;) { __asm__ volatile("hlt"); }
    }
    sec2_health(L"v55-post-booter");
    uefi_call_wrapper(BS->Stall, 1, 500000);
    dump_regs(L"[v55 post-booter]");

    /* ---------- [10] е€¤е®љ + cleanup ---------- */
    {
        UINT32 plm = mmio_read32(REG_FEAT_OVR_PLM);
        UINT32 ss0 = mmio_read32(REG_FEAT_OVR_SM_SPD);
        UINT32 ss1 = mmio_read32(REG_FEAT_OVR_SM_SPD_1);
        Print(L"[50HX] RESULT: PLM=0x%08x SS0=0x%08x SS1=0x%08x\n", plm, ss0, ss1);
        if (is_unlocked())
            Print(L"[50HX] *** UNLOCKED (SS0=0x88888888 SS1=0x8) ***\n");
        else if (plm == VAL_PLM_OPEN || plm == 0xFFFFFF8Fu)
            Print(L"[50HX] PLM %s вЂ” SS0 still gated\n",
                  plm == VAL_PLM_OPEN ? L"OPEN" : L"STAGED");
        else
            Print(L"[50HX] PLM closed вЂ” no booter effect observed\n");
    }
    Print(L"\n[HS48] non-burning Gen3+display shadow/policy -> Row0 restore -> PMC bit30/PDISP wake -> sanitize -> chainload Windows (NO FUSEWDATA, NO CMD_PROGRAM)\n");
    {
        static UINT32 pre[960];
        static UINT32 post[960];
        UINT32 i, changed = 0;
        UINT32 e0, e4, f4, f8, fc, ctl, fw, dbg, en, sb, wds;
        UINT32 v, p4;
        UINT32 r2137c, r21804, r21c04, r21c08, r215d8, r2124c, r21250, r2157c, r21580, r214d8, r2156c, r210dc;
        UINT32 pmc0, pmc1, misc1100, misc1c0000;
        UINT32 hier, cya, cfg, pl, x8841c, x8e110, x8e120, lnksta, lnkctl2;
        UINT32 pd0, pd18, pd60, pd74, pdc000, pd64, pd68, pd78, sor0, sor1, sor2, sor3, own, win, pintr;
        UINT32 e0c, scp_sec, scp_gsp;
        int restored = 0;

        e0 = mmio_read32(0x000210E0);
        e4 = mmio_read32(0x000210E4);
        f4 = mmio_read32(0x000210F4);
        f8 = mmio_read32(0x000210F8);
        fc = mmio_read32(0x000210FC);
        ctl = mmio_read32(0x00021000);
        fw = mmio_read32(0x0002100C);
        dbg = mmio_read32(0x00021060);
        en = mmio_read32(0x00021040);
        sb = mmio_read32(0x00021108);
        wds = mmio_read32(0x0002148C);
        Print(L"[HS48] PRE E0=%08x E4=%08x F4=%08x F8=%08x FC=%08x CTL=%08x FWDATA=%08x DBG=%08x EN=%08x SB=%08x WDS=%08x\n",
              e0, e4, f4, f8, fc, ctl, fw, dbg, en, sb, wds);
        if (e0 != 0xFFFFFFFFu || f4 != 0xFFFFFF8Fu || f8 != 0xFFFFFFFFu || fc != 0xFFFFFFFFu) {
            Print(L"[HS48] ABORT pre PLM/gate mismatch; no writes, halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        if (fw != 0u || dbg != 0u || (ctl & 0x1Fu) != 0u || ((ctl >> 16) & 0x1Fu) != 4u) {
            Print(L"[HS48] ABORT bus not clean (fwdata/ctrl/dbg); no writes, halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        /* HS58: snapshot ALL shadows while EN=1 (GPC4/TPC/RT/codec/display shadows intact from Pass1/FLR)
           so the restore loop after EN=0 sense puts back the GPC4-cleared shadows, not fuse defaults. */
        for (i = 0; i < 960u; i++)
            pre[i] = mmio_read32(0x00021100u + i * 4u);
        Print(L"[HS48] SNAP pre=960 ok\n");
        /* HS58: force EN_SW_OVERRIDE=0 before Row-0 re-sense (Pass2 arrives with EN=1 from Pass1/FLR).
           HS46-style EN=0 sense clears the silicon DISABLE_SW_OVERRIDE latch; EN=1 is restored below. */
        if (en != 0u) {
            mmio_write32(0x00021040u, 0u);
            uefi_call_wrapper(BS->Stall, 1, 200);
            en = mmio_read32(0x00021040u);
            Print(L"[HS58] EN forced 0 -> %08x\n", en);
            u40x_log_dump();
            if (en != 0u) { Print(L"[HS58] ABORT EN did not clear; halt\n"); u40x_log_dump(); for (;;) { __asm__ volatile("hlt"); } }
        }

        mmio_write32(0x00021060u, 0x20u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        dbg = mmio_read32(0x00021060u);
        Print(L"[HS48] DBG_SET=%08x (want 00000020)\n", dbg);
        if (dbg != 0x20u) {
            Print(L"[HS48] ABORT DEBUGCTRL bit5 did not stick; no sense, halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        ctl = mmio_read32(0x00021000u);
        fw = mmio_read32(0x0002100Cu);
        if (fw != 0u || (ctl & 0x1Fu) != 0u || ((ctl >> 16) & 0x1Fu) != 4u) {
            Print(L"[HS48] ABORT pre-sense state changed CTL=%08x FWDATA=%08x; halt\n", ctl, fw);
            for (;;) { __asm__ volatile("hlt"); }
        }

        mmio_write32(0x00021000u, 3u);
        uefi_call_wrapper(BS->Stall, 1, 5);
        {
            int ok = 0, fault = 0;
            for (i = 0; i < 5000u; i++) {
                ctl = mmio_read32(0x00021000u);
                if ((ctl & 0xFFFF0000u) == 0xBADF0000u || ctl == 0xFFFFFFFFu) { fault = 1; break; }
                if (i > 5u && ((ctl >> 16) & 0x1Fu) == 4u) { ok = 1; break; }
                uefi_call_wrapper(BS->Stall, 1, 10);
            }
            Print(L"[HS48] SENSE_LOOP ok=%d fault=%d CTL=%08x it=%u\n", ok, fault, ctl, i);
            if (!ok) {
                if (!fault) {
                    mmio_write32(0x00021000u, 0u);
                    mmio_write32(0x00021060u, 0u);
                }
                Print(L"[HS48] SENSE_FAIL halt; no further MMIO if fault\n");
                for (;;) { __asm__ volatile("hlt"); }
            }
        }
        mmio_write32(0x00021000u, 0u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        mmio_write32(0x00021060u, 0u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        dbg = mmio_read32(0x00021060u);
        fw = mmio_read32(0x0002100Cu);
        ctl = mmio_read32(0x00021000u);
        Print(L"[HS48] POST_SENSE DBG=%08x FWDATA=%08x CTL=%08x\n", dbg, fw, ctl);
        if (dbg != 0u || fw != 0u) {
            Print(L"[HS48] ABORT post-sense dirty DBG/FWDATA; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        for (i = 0; i < 960u; i++) {
            post[i] = mmio_read32(0x00021100u + i * 4u);
            if (post[i] != pre[i]) {
                changed++;
                Print(L"[HS48] CHG 0x%06x pre=%08x post=%08x\n",
                      0x00021100u + i * 4u, pre[i], post[i]);
            }
        }
        Print(L"[HS48] DIFFCOUNT=%u\n", changed);
        Print(L"[HS48] POSTKEY F4=%08x F8=%08x FC=%08x SB=%08x WDS=%08x GEN3SPD=%08x GEN23=%08x GEN3BOOT=%08x DISP=%08x STATDISP=%08x HEADS=%08x EN=%08x\n",
              mmio_read32(0x000210F4u), mmio_read32(0x000210F8u), mmio_read32(0x000210FCu),
              mmio_read32(0x00021108u), mmio_read32(0x0002148Cu), mmio_read32(0x00021250u),
              mmio_read32(0x0002157Cu), mmio_read32(0x00021580u), mmio_read32(0x0002137Cu),
              mmio_read32(0x00021C04u), mmio_read32(0x00021C08u), mmio_read32(0x00021040u));

        f4 = mmio_read32(0x000210F4u);
        wds = mmio_read32(0x0002148Cu);
        if (wds == 0u && f4 == 0xFFFFFFFFu) {
            Print(L"[HS48] WINDOW_OPEN=1 STOP_NO_BURN (post-sense)\n");
            for (;;) { __asm__ volatile("hlt"); }
        }

        mmio_write32(0x00021040u, 1u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        en = mmio_read32(0x00021040u);
        Print(L"[HS48] EN_SET=%08x\n", en);
        if (en != 1u) {
            Print(L"[HS48] ABORT EN_SW_OVERRIDE did not read 1; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }

        /* HS43: clear Gen3 shadows, apply policy, restore Row-0/security shadows, close E0, sanitize, chainload Windows. */
        mmio_write32(0x00021250u, 0u);
        mmio_write32(0x0002157Cu, 0u);
        mmio_write32(0x00021580u, 0u);
        mmio_write32(0x0002137Cu, 0u);
        mmio_write32(0x00021804u, 0u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        r21250 = mmio_read32(0x00021250u);
        r2157c = mmio_read32(0x0002157Cu);
        r21580 = mmio_read32(0x00021580u);
        r2137c = mmio_read32(0x0002137Cu);
        r21804 = mmio_read32(0x00021804u);
        Print(L"[HS48] GEN3_SHADOWS_CLR RB=%08x/%08x/%08x DISP=%08x/%08x\n", r21250, r2157c, r21580, r2137c, r21804);
        if (r21250 != 0u || r2157c != 0u || r21580 != 0u || r2137c != 0u || r21804 != 0u) { Print(L"[HS48] ABORT Gen3/display shadows clear; halt\n"); for (;;) { __asm__ volatile("hlt"); } }
        if (hs41_pcie_snap(L"GEN3_SHADOWS_CLR", 0, 0)) { Print(L"[HS48] ABORT GEN3 mirrors; halt\n"); for (;;) { __asm__ volatile("hlt"); } }
        lnksta = mmio_read32(0x00088088u);
        lnkctl2 = mmio_read32(0x000880A8u);
        Print(L"[HS48] GEN3_SHADOWS_CLR2 LNKSTA=%08x LNKCTL2=%08x\n", lnksta, lnkctl2);

        hier = mmio_read32(0x00088610u);
        x8841c = mmio_read32(0x0008841Cu);
        x8e110 = mmio_read32(0x0008E110u);
        x8e120 = mmio_read32(0x0008E120u);
        cya = mmio_read32(0x0008C2C0u);
        cfg = mmio_read32(0x0008C040u);
        pl = mmio_read32(0x0008C1C0u);
        Print(L"[HS48] POLICY_PRE 88610=%08x 8841C=%08x 8E110=%08x 8E120=%08x 8C2C0=%08x 8C040=%08x 8C1C0=%08x\n",
              hier, x8841c, x8e110, x8e120, cya, cfg, pl);
        if (hs41_pcie_sentinel(hier) || hs41_pcie_sentinel(x8841c) || hs41_pcie_sentinel(x8e110) ||
            hs41_pcie_sentinel(x8e120) || hs41_pcie_sentinel(cya) || hs41_pcie_sentinel(cfg) ||
            hs41_pcie_sentinel(pl)) {
            Print(L"[HS48] ABORT policy baseline sentinel; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        mmio_write32(0x00088610u, (hier & ~(1u << 12)) | 1u);
        mmio_write32(0x0008841Cu, 0x60B4AD00u);
        mmio_write32(0x0008E120u, 0u);
        mmio_write32(0x0008E110u, 1u);
        mmio_write32(0x0008C2C0u, cya & ~((1u << 2) | (1u << 3)));
        mmio_write32(0x0008C040u, (cfg & ~0x000C0000u) | 0x000C0000u);
        mmio_write32(0x0008C1C0u, (pl & ~0x00060000u) | 0x00060000u);
        uefi_call_wrapper(BS->Stall, 1, 200);
        Print(L"[HS48] POLICY_POST 88610=%08x 8841C=%08x 8E110=%08x 8E120=%08x 8C2C0=%08x 8C040=%08x 8C1C0=%08x\n",
              mmio_read32(0x00088610u), mmio_read32(0x0008841Cu), mmio_read32(0x0008E110u),
              mmio_read32(0x0008E120u), mmio_read32(0x0008C2C0u), mmio_read32(0x0008C040u),
              mmio_read32(0x0008C1C0u));
        if (hs41_pcie_snap(L"GEN3_POLICY", 0, 0)) { Print(L"[HS48] ABORT GEN3 policy mirrors; halt\n"); for (;;) { __asm__ volatile("hlt"); } }
        v = mmio_read32(0x00088084u);
        Print(L"[HS48] GEN3_POLICY2 LCAP=%08x LNKSTA=%08x LNKCTL2=%08x\n",
              v, mmio_read32(0x00088088u), mmio_read32(0x000880A8u));
        if ((v & 0xFu) != 3u) { Print(L"[HS48] ABORT LCAP not Gen3; halt\n"); for (;;) { __asm__ volatile("hlt"); } }
        u40x_log_dump();

        /* Restore all non-target Row-0/security shadows from the pre-sense snapshot. */
        for (i = 0; i < 960u; i++) {
            UINT32 addr = 0x00021100u + i * 4u;
            UINT32 want = pre[i];
            if (addr == 0x00021250u || addr == 0x0002157Cu || addr == 0x00021580u ||
                addr == 0x0002137Cu || addr == 0x00021804u)
                continue;
            if (want == 0xFFFFFFFFu || (want & 0xFFFF0000u) == 0xBADF0000u)
                continue;
            if (mmio_read32(addr) != want) {
                mmio_write32(addr, want);
                restored++;
            }
        }
        /* HS58: HS57 FLR resets two Row-0 shadows (21324=4, 215a8=1) to 0; HS46 kept them and its
           Windows driver preserved Gen3 capability. Restore them explicitly after the EN=0 sense. */
        if (mmio_read32(0x00021324u) != 4u) mmio_write32(0x00021324u, 4u);
        if (mmio_read32(0x000215A8u) != 1u) mmio_write32(0x000215A8u, 1u);
        Print(L"[HS58] ROW0_KEYS 21324=%08x 215a8=%08x\n", mmio_read32(0x00021324u), mmio_read32(0x000215A8u));
        u40x_log_dump();
        uefi_call_wrapper(BS->Stall, 1, 200);
        Print(L"[HS48] RESTORE attempted=%d\n", restored);
        Print(L"[HS48] RESTORE_SEC 21410=%08x 21434=%08x 2163C=%08x 21640=%08x 21644=%08x 216FC=%08x 2174C=%08x 21778=%08x\n",
              mmio_read32(0x00021410u), mmio_read32(0x00021434u), mmio_read32(0x0002163Cu),
              mmio_read32(0x00021640u), mmio_read32(0x00021644u), mmio_read32(0x000216FCu),
              mmio_read32(0x0002174Cu), mmio_read32(0x00021778u));
        if (mmio_read32(0x00021410u) != 1u || mmio_read32(0x00021434u) != 1u ||
            mmio_read32(0x0002163Cu) != 1u || mmio_read32(0x00021640u) != 1u ||
            mmio_read32(0x00021644u) != 1u || mmio_read32(0x000216FCu) != 1u ||
            mmio_read32(0x0002174Cu) != 1u || mmio_read32(0x00021778u) != 1u) {
            Print(L"[HS48] ABORT security shadow restore failed; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        scp_sec = mmio_read32(0x00840408u);
        scp_gsp = mmio_read32(0x00110408u);
        Print(L"[HS48] SCP sec2=%08x gsp=%08x debug_bits=%08x/%08x\n",
              scp_sec, scp_gsp, (scp_sec >> 20) & 1u, (scp_gsp >> 20) & 1u);
        if ((scp_sec & (1u << 20)) != 0u || (scp_gsp & (1u << 20)) != 0u) {
            Print(L"[HS48] ABORT SCP DEBUG_MODE still set; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        Print(L"[HS48] TARGET_SHADOWS 21250=%08x 2157C=%08x 21580=%08x DISP=%08x/%08x\n",
              mmio_read32(0x00021250u), mmio_read32(0x0002157Cu), mmio_read32(0x00021580u),
              mmio_read32(0x0002137Cu), mmio_read32(0x00021804u));
        if (mmio_read32(0x00021250u) != 0u || mmio_read32(0x0002157Cu) != 0u || mmio_read32(0x00021580u) != 0u ||
            mmio_read32(0x0002137Cu) != 0u || mmio_read32(0x00021804u) != 0u) {
            Print(L"[HS48] ABORT target shadows lost; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }

        /* HS54 RT test: volatile OPT_SM_TTU_EN shadow 0x21168 = 1 while gates/EN_SW_OVERRIDE open */
        {
            UINT32 old168 = mmio_read32(0x00021168u);
            mmio_write32(0x00021168u, 1u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[HS54] RT_TTU_EN old=%08x new=%08x EN=%08x\n", old168, mmio_read32(0x00021168u), mmio_read32(0x00021040u));
        }
        /* HS56 codec step: volatile enable NVDEC/NVENC/NVJPG shadows (HS55 slim + TPC01 + RT). No OTP/SPI. */
        {
            UINT32 dv = mmio_read32(0x00021378u), dcp = mmio_read32(0x00021458u), ddef = mmio_read32(0x000215E0u), dctrl = mmio_read32(0x00021824u);
            UINT32 ev = mmio_read32(0x00021414u), ecp = mmio_read32(0x0002145Cu), edef = mmio_read32(0x000215DCu), ectrl = mmio_read32(0x00021968u);
            UINT32 jv = mmio_read32(0x00021370u), jcp = mmio_read32(0x00021488u), jdef = mmio_read32(0x000215BCu), jctrl = mmio_read32(0x0002180Cu);
            Print(L"[HS56] CODEC PRE NVDEC dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x\n", dv, dcp, ddef, dctrl, mmio_read32(0x00021C24u));
            Print(L"[HS56] CODEC PRE NVENC dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x\n", ev, ecp, edef, ectrl, mmio_read32(0x00021D68u));
            Print(L"[HS56] CODEC PRE NVJPG dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x EN=%08x\n", jv, jcp, jdef, jctrl, mmio_read32(0x00021C0Cu), mmio_read32(0x00021040u));
            mmio_write32(0x00021378u, 0u);
            mmio_write32(0x00021458u, 0u);
            mmio_write32(0x000215E0u, 0u);
            mmio_write32(0x00021824u, 0u);
            mmio_write32(0x00021414u, 0u);
            mmio_write32(0x0002145Cu, 0u);
            mmio_write32(0x000215DCu, 0u);
            mmio_write32(0x00021968u, 0u);
            mmio_write32(0x00021370u, 0u);
            mmio_write32(0x00021488u, 0u);
            mmio_write32(0x000215BCu, 0u);
            mmio_write32(0x0002180Cu, 0u);
            uefi_call_wrapper(BS->Stall, 1, 2000);
            Print(L"[HS56] CODEC POST NVDEC dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021378u), mmio_read32(0x00021458u), mmio_read32(0x000215E0u), mmio_read32(0x00021824u), mmio_read32(0x00021C24u));
            Print(L"[HS56] CODEC POST NVENC dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x\n",
                  mmio_read32(0x00021414u), mmio_read32(0x0002145Cu), mmio_read32(0x000215DCu), mmio_read32(0x00021968u), mmio_read32(0x00021D68u));
            Print(L"[HS56] CODEC POST NVJPG dis=%08x cp=%08x def=%08x ctrl=%08x stat=%08x EN=%08x\n",
                  mmio_read32(0x00021370u), mmio_read32(0x00021488u), mmio_read32(0x000215BCu), mmio_read32(0x0002180Cu), mmio_read32(0x00021C0Cu), mmio_read32(0x00021040u));
        }
        /* FLRG4W: Pass1 GPC4 TPC0+PES0 + FLR -> Pass2 continue to Windows (one-shot). */
        if (!g_flr_done) {
            UINT32 sc, sb0, sb1, sb2, sb3, sb4, sb5, srom, cap, caph, post_cmd, post_bar0, post_devcap, post_devctl;
            EFI_STATUS fr;
            Print(L"[HS57] PASS1 PRE EN=%08x RT=%08x TOPO gr=%08x ring=%08x ptopfs=%08x st=%08x/%08x/%08x\n",
                  mmio_read32(0x00021040u), mmio_read32(0x00021168u), mmio_read32(0x00409604u), mmio_read32(0x00120078u), mmio_read32(0x00022470u),
                  mmio_read32(0x00021C1Cu), mmio_read32(0x00021DCCu), mmio_read32(0x00021C48u));
            /* GPC4 layer */
            mmio_write32(0x00021350u, mmio_read32(0x00021350u) & ~0x10u);
            mmio_write32(0x000215C4u, mmio_read32(0x000215C4u) & ~0x10u);
            mmio_write32(0x0002122Cu, mmio_read32(0x0002122Cu) & ~0x10u);
            mmio_write32(0x0002181Cu, 0u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[HS57] GPC st=%08x sh=%08x/%08x/%08x\n", mmio_read32(0x00021C1Cu),
                  mmio_read32(0x00021350u), mmio_read32(0x000215C4u), mmio_read32(0x0002122Cu));
            /* PES all (GPC4 bits12..14) + combo TPC0,1,3,4,5 */
            mmio_write32(0x00021690u, mmio_read32(0x00021690u) & ~0x7000u);
            mmio_write32(0x00021694u, mmio_read32(0x00021694u) & ~0x7000u);
            mmio_write32(0x00021698u, mmio_read32(0x00021698u) & ~0x7000u);
            mmio_write32(0x000219CCu, mmio_read32(0x000219CCu) & ~0x7u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[HS57] PES st=%08x sh=%08x/%08x/%08x ctrl=%08x\n", mmio_read32(0x00021DCCu),
                  mmio_read32(0x00021690u), mmio_read32(0x00021694u), mmio_read32(0x00021698u), mmio_read32(0x000219CCu));
            /* TPC combo bits {0,1,3,4,5} (bit2 stays disabled), leave DEF bits */
            mmio_write32(0x00021770u, mmio_read32(0x00021770u) & ~0x3Bu);
            mmio_write32(0x000214C4u, mmio_read32(0x000214C4u) & ~0x3Bu);
            mmio_write32(0x00021848u, 0u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[HS57] TPC st=%08x sh=%08x/%08x/%08x ctrl=%08x\n", mmio_read32(0x00021C48u),
                  mmio_read32(0x00021770u), mmio_read32(0x000214C4u), mmio_read32(0x00021564u), mmio_read32(0x00021848u));
            /* GPC2 TPC5 (TPC01) also enabled: clear bit5 in OPT/CP/CTRL */
            mmio_write32(0x00021768u, mmio_read32(0x00021768u) & ~0x20u);
            mmio_write32(0x000215F4u, mmio_read32(0x000215F4u) & ~0x20u);
            mmio_write32(0x00021840u, 0u);
            uefi_call_wrapper(BS->Stall, 1, 1000);
            Print(L"[HS57] TPC01 st21c40=%08x sh=%08x/%08x/%08x\n", mmio_read32(0x00021C40u),
                  mmio_read32(0x00021768u), mmio_read32(0x000215F4u), mmio_read32(0x00021840u));
            Print(L"[HS57] PREFLR TOPO gr=%08x ring=%08x ptopfs=%08x EN=%08x\n",
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u), mmio_read32(0x00022470u), mmio_read32(0x00021040u));
            sc = flr_cfg_rd(0x04);
            sb0 = flr_cfg_rd(0x10); sb1 = flr_cfg_rd(0x14); sb2 = flr_cfg_rd(0x18);
            sb3 = flr_cfg_rd(0x1C); sb4 = flr_cfg_rd(0x20); sb5 = flr_cfg_rd(0x24);
            srom = flr_cfg_rd(0x30);
            Print(L"[HS57] CFG save cmd=%08x bar0=%08x bar1=%08x bar2=%08x bar3=%08x bar4=%08x bar5=%08x rom=%08x\n",
                  sc, sb0, sb1, sb2, sb3, sb4, sb5, srom);
            flr_cfg_wr(0x04, sc & ~0x4u);
            uefi_call_wrapper(BS->Stall, 1, 20000);
            fr = flr_issue();
            Print(L"[HS57] flr_issue=%r\n", fr);
            uefi_call_wrapper(BS->Stall, 1, 500000);
            flr_cfg_wr(0x10, sb0); flr_cfg_wr(0x14, sb1); flr_cfg_wr(0x18, sb2);
            flr_cfg_wr(0x1C, sb3); flr_cfg_wr(0x20, sb4); flr_cfg_wr(0x24, sb5);
            flr_cfg_wr(0x30, srom);
            flr_cfg_wr(0x04, sc | 0x6u);
            uefi_call_wrapper(BS->Stall, 1, 300000);
            post_cmd = flr_cfg_rd(0x04);
            post_bar0 = flr_cfg_rd(0x10);
            cap = flr_cfg_rd(0x34) & 0xFFu;
            post_devcap = 0; post_devctl = 0;
            while (cap && cap < 0x100u) {
                caph = flr_cfg_rd(cap);
                if ((caph & 0xFFu) == 0x10u) { post_devcap = flr_cfg_rd(cap + 0x04u); post_devctl = flr_cfg_rd(cap + 0x08u) & 0xFFFFu; break; }
                cap = (caph >> 8) & 0xFFu;
            }
            Print(L"[HS57] CFG post id=%08x cmd=%08x bar0=%08x cap=%02x devcap=%08x devctl=%04x gBar0Base=%08x\n",
                  flr_cfg_rd(0x00), post_cmd, post_bar0, cap, post_devcap, post_devctl, gBar0Base);
            Print(L"[HS57] POSTFLR EN=%08x DBG=%08x RT=%08x TOPO gr=%08x ring=%08x ptopfs=%08x st=%08x/%08x/%08x FEAT=%08x\n",
                  mmio_read32(0x00021040u), mmio_read32(0x00021060u), mmio_read32(0x00021168u),
                  mmio_read32(0x00409604u), mmio_read32(0x00120078u), mmio_read32(0x00022470u),
                  mmio_read32(0x00021C1Cu), mmio_read32(0x00021DCCu), mmio_read32(0x00021C48u), mmio_read32(0x00409650u));
            u40x_log_dump();
            g_flr_done = TRUE;
            goto pass2_restart;
        } else {
            Print(L"[HS57] PASS2 continue: EN=%08x TOPO gr=%08x ring=%08x ptopfs=%08x st=%08x/%08x/%08x\n",
                  mmio_read32(0x00021040u), mmio_read32(0x00409604u), mmio_read32(0x00120078u), mmio_read32(0x00022470u),
                  mmio_read32(0x00021C1Cu), mmio_read32(0x00021DCCu), mmio_read32(0x00021C48u));
        }
        /* HS49: display Step 5B (DispPLL + mirrors + UPHY calib) while gates open. */
        hs49_step5b();

        /* Close DEBUGCTRL_PLM E0 before chainload. */
        mmio_write32(0x000210E0u, 0xFFFFFF8Fu);
        uefi_call_wrapper(BS->Stall, 1, 200);
        e0c = mmio_read32(0x000210E0u);
        Print(L"[HS48] E0_CLOSE 210E0=%08x\n", e0c);
        if (e0c == 0xFFFFFFFFu || hs41_pcie_sentinel(e0c) || (e0c & 0x10u) != 0u) {
            Print(L"[HS48] ABORT E0 still open; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }
        fw = mmio_read32(0x0002100Cu);
        dbg = mmio_read32(0x00021060u);
        Print(L"[HS48] PRE_CHAIN FWDATA=%08x DBG=%08x EN=%08x SB=%08x WDS=%08x F4=%08x\n",
              fw, dbg, mmio_read32(0x00021040u), mmio_read32(0x00021108u),
              mmio_read32(0x0002148Cu), mmio_read32(0x000210F4u));
        if (fw != 0u || dbg != 0u) { Print(L"[HS48] ABORT FWDATA/DEBUGCTRL dirty; halt\n"); for (;;) { __asm__ volatile("hlt"); } }

        /* SEC2 sanitize (base efi-unlock proven cleanup). */
        Print(L"[HS48] SEC2 sanitize start\n");
        {
            UINTN it;
            for (it = 0; it < 100000u; it++) {
                if (mmio_read32(SEC2_CPUCTL) & NV_PFALCON_FALCON_CPUCTL_HALTED_TRUE) break;
            }
            mmio_write32(SEC2_ENGINE, 0x1u);
            for (it = 0; it < 16u; it++) (void)mmio_read32(SEC2_ENGINE);
            mmio_write32(SEC2_ENGINE, 0x0u);
            for (it = 0; it < 16u; it++) (void)mmio_read32(SEC2_ENGINE);
            uefi_call_wrapper(BS->Stall, 1, 100000);
            mmio_write32(SEC2_MAILBOX0, 0u);
            mmio_write32(SEC2_MAILBOX1, 0u);
            mmio_write32(SEC2_ENGINE, 0x1u);
            for (it = 0; it < 16u; it++) (void)mmio_read32(SEC2_ENGINE);
            mmio_write32(SEC2_ENGINE, 0x0u);
            for (it = 0; it < 16u; it++) (void)mmio_read32(SEC2_ENGINE);
        }
        scp_sec = mmio_read32(SEC2_CPUCTL);
        scp_gsp = mmio_read32(SEC2_MAILBOX0);
        Print(L"[HS48] SANITIZE_DONE CPUCTL=%08x MB0=%08x\n", scp_sec, scp_gsp);
        if (scp_sec == 0xFFFFFFFFu || hs41_pcie_sentinel(scp_sec) || scp_gsp != 0u) {
            Print(L"[HS48] ABORT sanitize check failed; halt\n");
            for (;;) { __asm__ volatile("hlt"); }
        }

        /* HS48: wake PDISP via NV_PMC_ENABLE bit30, verify, then chainload. */
        pmc0 = mmio_read32(0x00000200u);
        pmc1 = pmc0 | 0x40000000u;
        Print(L"[HS48] PMC_PRE 200=%08x want=%08x\n", pmc0, pmc1);
        if (hs41_pcie_sentinel(pmc0)) { Print(L"[HS48] ABORT PMC unreadable; halt\n"); for (;;) { __asm__ volatile("hlt"); } }
        if ((pmc0 & 0x40000000u) == 0u) {
            mmio_write32(0x00000200u, pmc1);
            uefi_call_wrapper(BS->Stall, 1, 200);
            pmc1 = mmio_read32(0x00000200u);
            Print(L"[HS48] PMC_WRITE 200=%08x want=%08x\n", pmc1, pmc0 | 0x40000000u);
            if ((pmc1 & 0x40000000u) == 0u || pmc1 != (pmc0 | 0x40000000u)) {
                Print(L"[HS48] ABORT PMC bit30 did not stick; halt\n");
                for (;;) { __asm__ volatile("hlt"); }
            }
        }
        uefi_call_wrapper(BS->Stall, 1, 200);
        Print(L"[HS48] PDISP_AFTER_PMC 610000=%08x 610018=%08x 610060=%08x 610074=%08x 61C000=%08x 610064=%08x 610068=%08x 610078=%08x\n",
              mmio_read32(0x00610000u), mmio_read32(0x00610018u), mmio_read32(0x00610060u),
              mmio_read32(0x00610074u), mmio_read32(0x0061C000u), mmio_read32(0x00610064u),
              mmio_read32(0x00610068u), mmio_read32(0x00610078u));
        v = mmio_read32(0x00610000u);
        if (v == 0xBADF1301u || v == 0xBADF1201u || v == 0xFFFFFFFFu)
            Print(L"[HS48] PDISP_ALIVE=0 610000=%08x\n", v);
        else
            Print(L"[HS48] PDISP_ALIVE=1 610000=%08x\n", v);

        hs53_audio_dynamic();
        Print(L"[HS48] CHAINLOAD Windows Boot Manager now\n");
        u40x_log_dump();
        {
            EFI_STATUS cst = chainload_preloaded(ImageHandle);
            Print(L"[HS48] chainload result: %r\n", cst);
        }
        Print(L"[HS48] CHAINLOAD_RETURNED halt\n");
        for (;;) { __asm__ volatile("hlt"); }
        Print(L"[HS48] TEST_DONE halt; power off manually; no chainload\n");
        for (;;) { __asm__ volatile("hlt"); }
    }
done:
    for (;;) { __asm__ volatile("hlt"); }
}
