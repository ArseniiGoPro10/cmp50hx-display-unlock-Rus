# CMP 50HX (TU102, PG150) display bring-up — глубокое исследование и план (финал, 2026-12-28)

> **Статус:** offline/read-only исследование завершено. Подготовлены патчер VBIOS, готовый payload для Windows registry override, read-only снимок реестра и обратимые скрипты эксперимента. **Никакие изменения реестра, драйверов, SPI или железа не выполнялись.** Все аппаратные/регистровые шаги — только проект для одобрения He.

---

## 1. Краткий итог

1. **Найден и проверен по публичным источникам route без SPI-флеша, без патча `nvlddmkm.sys` и без не-подписанных драйверов:** официальный Windows registry override `vbios` (`REG_BINARY`) + официальные RM-ключи реестра + уже сделанный HS48 volatile display-unlock. На CMP 40HX (TU106) этот route доказан публично (cat3399/cmp40hx-display-unlock + Cyridd/cmpunlocker issue #44); для TU102 CMP 50HX он адаптирован ниже.
2. **HS48 уже прошёл аппаратный слой:** после него `0x21C04=0`, `0x21C08=0`, `0x2137C=0`, `0x21804=0`, PDISP живой (`0x610000=0xc5700400`, 4 HEAD / 4 SOR / 8 Window, SOR CAP `0x0b004b00`). Для TU102 CMP отдельные тени `0x215D8/0x2124C/0x21418` уже нулевые; `FLOORSWEEP_PLM` не требуется.
3. **Установленный «modded» драйвер 621.47 не содержит display-патчей**: от оригинала он отличается только PE timestamp/checksum, 23 записями device-ID в таблице `isNvidiaDeviceId` (0xEC121C..0xEC16E8 → 0xFFFF) и подписью. Сейчас активен **GSP-режим** (`GSP Firmware Version 620.85.01`, `Display Active: Disabled`).
4. **Оригинальный VBIOS CMP 50HX не «вырезан», а отключён:** BIT-указатели `T/U/d` нулевые, `flags=0x02`, DCB/Connector count=0, 8 GPIO display-линий = 0xFF; при этом валидные orphan-таблицы display scripting @0x4F51, DP info @0x6835 и TMDS table @0x524D в ROM присутствуют. Дополнительно найдены gutted-поля: TMDS/DP PLL/аналоговые скрипты, `PADCTL TX_PU`, `SOR_SEQ_INST`, 120-байтная DP LEVELS, HUBCLK/DISPCLK 27 MHz lock и P-State 3.5 PS0/3/6.
5. **Собран offline-патчер** `patch_vbios_cmp50hx.py` и готовый payload `cmp50hx_vbios_override_v1.bin` (0x50400 = 328 704 B, SHA256 `ac36a1c0c935296aa8da7baf8698a09ce378c60490176be2c1930a96fdb850f8`), 134 патча / 353 изменённых байта, sum8 всех 5 образов = 0, PCIR 10de:1e09, ровно один legacy image, цепочка заканчивается ровно на 0x50400 (<512 KiB limit Turing GSP).
6. **Плата PG150:** J6 = HDMI-C на **IFPC (Pad Macro1, link A)**, HPD = **GPIO27 (HOTPLUG_C, func 0x51)**, DDC = **I2C5 / CCB[5] (i2c5, aux2)**; J3 = DP-E на **IFPE (Pad Macro2, link A)**, HPD = **GPIO18 (HOTPLUG_E, func 0x5E)**, AUX = **AUX4 / CCB[7] (i2c7, aux4)**.
7. **Ключевой вывод по J6 DDC:** R1524/R1536 (0Ω) на CMP DNP, но DDC J6 **может работать через Q839** (dual N-MOSFET 2N7002DW, pass-ключ I2C5), если gate `IFPC_MODE_Q*` высокий. Q840 при этом соединяет I2CW с узлами `IFPC_AUX_Q/Q*`; после снятия Q841 они изолированы от GPU AUX-пэдов, а C2046/C2055 оказываются включены между узлами, замкнутыми через Q839/Q840 (не дают 0.1 µF на землю). Нужно измерить напряжение на Q839 pin2/5 (ожидается >2.5–3 В; при R1566/R4030 без R1559 — ~10.9 В от 12V_F). Если gate низкий — populate R1536/R1524 0Ω либо R1559 0Ω / проверить цепь.
8. **Q841 нужен только для AUX IFPC (J2 DP), для J6 HDMI не нужен**; его снятие, а также снятие R1520/R1546 не мешают J6 DDC. **R1644 (10k на 1V8_AON для GPIO27_IFPC_HPD) снят — без него HPD_C, скорее всего, не будет читаться; его нужно восстановить** (это не часть boot-проблемы Q841). Q858/DP_AUX_PROT для HDMI не нужны; они относятся к AUX-защите IFPE (J3) и должны остаться для будующего DP.

---

## 2. Внешние источники (live-verified)

- **cat3399/cmp40hx-display-unlock** — README, `docs/01..07`, `poc/uebos/patch_vbios.py`, `poc/uefi/cmpunlocker-v3.0.0-pdisp-7gate.patch`, `poc/windows/apply_registry_overrides.ps1`. Подтверждает:
  - 4-слойную схему: UEFI volatile unlock → VBIOS registry override → official RM registry keys → HDMI/DP output.
  - Windows key `vbios` (`REG_BINARY` в class-key GPU) реально читается драйвером 616.56–621.x; CMP 40HX `EnableGpuFirmware=0`, `RmDisableGspLoad=1`, `RMEnableIMP=0`, `RmDisableDisplayMux=17`, `RMDisableDispNotifyCfgCmd=1`, `RMDisableOptimalPowerForPadlinkPll=1`, `RMI2cValidatedPortMask=0x3FF`, `RMI2cRevalidateDdcPortWAR=1`.
  - VBIOS mine-gutting: 27 MHz HUBCLK/DISPCLK lock, обрезанные TMDS `BIT 'U'`, DP `BIT 'd'`, заглушки `DP_INFO LEVELS` (`22/33/44/66`), `BIT` указатели и DCB/Connector/GPIO.
  - Опасные ключи: **никогда `RmDisableGsp=1`** (BSOD 0x3B); только `RmDisableGspLoad=1`; `RMEnableIMP=1` на 40HX даёт Code 43; `RMDisableOptimalPowerForPadlinkPll=1` обязателен для TMDS.
- **Panchovix/nvidia-windows-vbios-vix-loader** (`src/payload.rs`, `src/image.rs`, README): формат значения `vbios` — цепочка образов от legacy image до конца последнего image; драйвер требует ровно один legacy image PCI ID 10de:xxxx с sum8=0; Turing TU10x/TU11x лимит 512 KiB от legacy image; проверка через `NvAPI_GPU_GetVbiosImage`; поддержка 616.x/617.x/621.x, в т.ч. Turing TU102 (RTX 2080 Ti 617.70, экспериментально) и Quadro RTX 8000 621.47.
- **nvdriver/nvdriver issue #189** и `FIELD-REPORT-cmp-50hx-tu102.md`: DCB 4.x parser contract (`0xe` EOL / `0xf` skip в 580, DCB header +0x36 legacy word, connector enumeration), а также подтверждение, что CMP 50HX TU102 работает с GSP-RM 580/620 (headless, 56 SM).
- **NVIDIA open-gpu-doc:** BIT spec (`BIT_TMDS_PTRS`, `BIT_DISPLAY_PTRS`, `BIT_DP_PTRS`), DCB 4.x spec (device entry bitfields, OR = Pad Macro bits 0..3, Connector table bitfields, CCB 0x41, GPIO functions Hotplug A..G = 7,8,81,82,94,95,96; GPIO function 0x51 = Hotplug C, 0x5E = Hotplug E, 0x52 = Hotplug D, 0x5F = Hotplug F, 0x07 = Hotplug A).
- **Linux nouveau** `nvkm/subdev/bios/{disp,dp,conn}.c`, `bit.c`: подтверждена структура display scripting table (`0x22 05 02 ...`), DP info table v0x42, connector entries v0x40.
- **NVIDIA PG180-A02 schematic (manualmachine.com/nvidia/geforcertx2080/24425665-schematic)** — страница «IFPC HDMI 2.0/DP»: подтверждает HPD-транзистор Q661 MMBT3904WT1G + подтяжку R1431 10k к `1V8_AON` на `GPIO27_IFPC_HPD`, а также dual N-MOSFET 2N7002DW в цепях DDC/AUX/HDMI.

---

## 3. Текущее состояние и что уже сделано HS48

### 3.1 Подтверждённые факты
- `1.bin` (SPI dump, 1 MiB) = два банка NVGI; активный банк начинается с file offset `0x28600`; цепочка активного банка `0x28600..0x78A00` = **0x50400 B**, 5 образов:
  - legacy x86 `0x00000..0x0F800` (0xF800)
  - EFI `0x0F800..0x20800` (0x11000)
  - data1/NPDS `0x20800..0x2BE00` (0xB600)
  - data2 `0x2BE00..0x4E800` (0x22A00)
  - data3 `0x4E800..0x50400` (0x1C00)
- оригинальные sum8 каждого из 5 образов = 0x00.
- После HS48 (`fresh_hs_log.txt` 27.12 19:54 + `win_pdisp_read_log.txt` 24.12):
  - `0x21040 EN_SW_OVERRIDE=1`, `0x2148C WDS=1`, `0x210F4=0xffffff8f`, `SB=0x82` (нет OTP-окна);
  - `0x2137C=0`, `0x21804=0`, `0x21C04=0`, `0x21C08=0` в Windows;
  - `0x2124C=0`, `0x215D8=0`, `0x21418=0`, `0x21808=0` (CMP TU102 уже нулевые);
  - `PMC_ENABLE` bit30 установлен (`0x200=0x40000101`);
  - `0x610000=0xc5700400`, `0x610018=0x04000000`, `0x610060=0x00000f0f`, `0x610064=0x000000ff`, `0x610074=0x00800404`, `SOR0..3 CAP=0x0b004b00`.
- Windows: `nvidia-smi -q`: `Product Name NVIDIA CMP 50HX`, `Driver 621.47`, `GSP Firmware Version 620.85.01`, `Display Active Disabled`, `Display Attached No`, `VBIOS 90.02.60.00.01`.

### 3.2 Вывод по аппаратному слою
На TU102 CMP 50HX HS48 уже закрывает fuse/PDISP-часть (в отличие от TU106 CMP 40HX, где нужны были 7 gates + FLOORSWEEP + UPHY). Поэтому главная задача — дать RM/GSP корректную VBIOS-топологию/скрипты/часы и ключи драйвера, не ломая boot.

---

## 4. Драйвер 621.47 — детальный разбор

### 4.1 Установленный бинарь vs оригинал
- Установленный: `C:\Windows\System32\DriverStore\FileRepository\nvaci.inf_amd64_cad4e9b44386c2c7\nvlddmkm.sys` = `C:\TEST\drv62147\Display.Driver\nvlddmkm.sys`, len **102 275 488**, SHA256 `6c2465c631fc70d022aa01dfa0b8a7bf2f54bbee93c3e28d3edab4d9ec10f710`.
- Оригинал из инсталлятора `621.47-desktop-win10-win11-64bit-international-dch-whql.exe`: len **102 285 544**, SHA256 `65d6a3f5d8af3955a3e7026fe650343c9c3101b94c14224164a9d27af6e03774`.
- Различия до security directory — **51 байт**: PE TimeDateStamp/CheckSum; **23 u32-записи** в отсортированном массиве device-ID (`RVA 0xEC121C..0xEC16E8`, массив из 308 u32, используется `isNvidiaDeviceId` @0x190FE90) заменены на `0x0000FFFF`: `0x2205, 0x2501, 0x26af, 0x2785, 0x2c2c, 0x1b07, 0x1b87, 0x1bc7, 0x1c07, 0x1c09, 0x1e09, 0x1e49, 0x1ebc, 0x1efc, 0x1f0b, 0x2081, 0x2082, 0x2083, 0x20c2, 0x2189, 0x220d, 0x224d, 0x248a`; плюс подпись/сертификат (security dir 0x27A0 вместо 0x4EE8).
- **Никаких изменений кода драйвера, display/fuse/VBIOS проверок в установленном 621.47 нет.**

### 4.2 Проверенные RVA 621.47 (свежие, не 1714)

| Функция / объект | RVA 621.47 | Подтверждение |
|---|---:|---|
| `gpuFuseSupportsDisplay` | **0x2D86D0** | `add rcx,0x4510; r9d=0x21C04; call 0x12ED00; not al; and al,1` |
| fuse-read wrapper | 0x12ED00 | если `pGpu+0xA66` (FW/GSP client), читает fuse через GSP RPC; иначе host-путь |
| `gpuCheckEngineWithOrderList_KERNEL` | **0x120BA0..0x1210B4** | switch по `engDesc>>8`, класс 0x55952E |
| `gpuCheckEngine` thunk | 0x1210C0 | `41 B0 01 E9 D8 FA FF FF` (`mov r8b,1; jmp 0x120BA0`) |
| KernelDisplay predicate | **0x120D7F / 0x120D86** | `cmp byte [rdi+0xF89],sil` (IS_FW_CLIENT); `setne al` |
| `gpuFuseSupportsDisplay` caller-слот в pGpu | `[pGpu+0x3A8]` | видно в kdispPreInit @0x178B24 |
| `kdispConstructEngine_IMPL` | **0x176CD0** | `cmp byte [rdx+0x58],0; ... mov eax,0x56`; далее objCreate instmem + 8 Khead |
| `kdispStatePreInitLocked_IMPL` | **0x178B00..0x178CB7** | вызов `[pGpu+0x3A8]` @0x178B3E; `test al; jne`; return `0x56`; `Control(0x20800A4B)` @0x178B66; `gpuInitDispIpHal` @0x178BA9 (call 0x125740) |
| `kdispStateInitLocked_IMPL` | **0x178870..0x178AA3** | `Control(0x20800A01)` @0x1788DA; `pStaticInfo` → `[rdi+0x2A8]`, numHeads → `[+0x340]`, numDispChannels → `[+0x380]`, `pClientChannelTable` → `[+0x388]` |
| `kdispStateDestroy_IMPL` | **0x178770** | освобождает staticInfo/client table, common handle |
| `kdispStateLoad_IMPL` | **0x178AB0** | вызывает `0x3FC150` + `[KernelDisplay+0x1F0]` |
| `kdispStateUnload_IMPL` | **0x178CC0** | вызывает `0x3FC190` + `[KernelDisplay+0x1F8]` |
| KernelDisplay class def / metadata | 0xF0DE48 / 0xF0DEB0 | size 0x398, classId 0x55952E |
| Display SKU aggregate check (аналог old 0x56B740) | **0x584DC0** | читает 0x21C04, 0x212FC, 0x2163C, 0x216F4, 0x213F4, 0x21434, 0x2167C, 0x21584, 0x212A4 |
| `dispStateLoad` (registry parser) | **0x149A70..0x14ADA2** | `call 0x171220` (osReadRegistryDword) для десятков ключей |
| `RMDisableOptimalPowerForPadlinkPll` RVA | 0xD855E0 | xref `lea rdx` @0x14A2AF → если значение==1, `mov byte [pDisp+0x1752],1` @0x14A2D0 |
| `dispSetPadlinkPllPower_TU102` (0xE808 powerdown) | **0x755E90..0x756185** (pdata fragment 0x755EF0) | читает/пишет `0xE808` через `[pDisp aperture+0x28/0x40]`; бит `(padlink-10)&31`; `padlink>=10` |
| Проверка флага Padlink PLL у callers | `[pDisp+0x1752]` | 0x34E77D, 0x34ECAB, 0x36F345, 0x36F572, 0x74B2DF: `cmp byte [pDisp+0x1752],0; jne skip` |
| `RMI2cValidatedPortMask` RVA | 0xD8E370 | xref @0x35AF77: читается в `[pI2c+0x1180]`; если `[pGpu+0x5D8B]!=0`, обнуляется |
| `RMI2cRevalidateDdcPortWAR` RVA | 0xD8E390 | xref @0x35AFAA: если значение==1, `mov byte [pI2c+0x322],1` |
| I2C port validation | 0x35B6E0, 0x35C920 | проверяют valid bit 0x10 в `[pI2c+0x1180 + port*4]`; при необходимости OR 0x10 и запись маски через 0xF4100 (0x35B770, 0x35CB5D) |

### 4.3 GSP-режим vs host-RM — критично для выбора стратегии
- Сейчас `EnableGpuFirmware=1`, `GSP Firmware Version 620.85.01`; в GSP-режиме `IS_FW_CLIENT(pGpu)=1`, поэтому host-проверка `gpuCheckEngineWithOrderList` (0x120D7F) возвращает true для KernelDisplay; сам дисплей инициализирует GSP-RM.
- В host-RM (`EnableGpuFirmware=0`) `IS_FW_CLIENT=0`, значит **stock 621.47 удаляет KernelDisplay** (и, тем более, не имеет полного OBJDISP); CMP40-style host-RM без бинарного патча `nvlddmkm.sys` на TU102 CMP не даст дисплей. Поэтому **Stage A делать в GSP=1**; host-RM рассматривать только как отдельный эксперимент с патчем P1/KernelDisplay, не как первый шаг.
- `gpuFuseSupportsDisplay` в GSP-режиме читает 0x21C04 через GSP RPC (`pGpu+0xA66`), но HS48 уже делает 0x21C04=0; остаётся VBIOS-топология/скрипты.

### 4.4 Текущее состояние реестра (read-only, 28.12.2026)
Активный ключ устройства `PCI\VEN_10DE&DEV_1E09&SUBSYS_155410DE&REV_A1\4&25438c51&0&0008` → **`HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003`** (ключ `0008` — старый/phatom-инстанс с `SUBSYS_00000000`, его не трогать).
В `0003` сейчас:
- `MatchingDeviceId = pci\ven_10de&dev_1e09`
- `DriverDesc = NVIDIA GeForce RTX 2080 Ti`, `DriverVersion = 32.0.16.2147`, `InfPath = oem197.inf`, `InfSection = Section017`
- `AdapterType = 1`, `EnableMsHybrid = 1`, `EnableGpuFirmware = 1`, `RmGspBootInitialShift = 2`, `RMPcieLinkSpeed = 5`
- `vbios`, `romOverride*` и все display/RM-ключи **отсутствуют**.
- Полный снимок: `cmp50hx_research\registry_gpu_0003_snapshot_20261228_pre_override_baseline.json`.

---

## 5. VBIOS CMP 50HX — полный список исправлений v1

Все оффсеты ниже — относительно legacy image / активной цепочки (0x50400 B). Второй банк SPI не затрагивается. Исходник патчера содержит точные expected/old/new байты для каждого изменения.

### 5.1 BIT-указатели (0x1B0 header, checksum 0x0)
| Оффсет | Old | New | Смысл |
|---|---:|---:|---|
| 0x3CC | `00 00` | `4D 52` | BIT `'T'` → TMDS table 0x524D |
| 0x3CE | `00 00` | `51 4F` | BIT `'U'` → display scripting table 0x4F51 |
| 0x3D0 | `02` | `00` | BIT `'U'` flags: снять `NO_DISPLAY_SUBSYSTEM` |
| 0x3E1 | `00 00` | `35 68` | BIT `'d'` → DP info table 0x6835 |

### 5.2 GPIO (0x4BC6 header, 32×6 B; значения из TU102 FE, совпадают EVGA)
Восстановлены 8 дисплейных линий (CMP func=0xFF):
- line 1 `01 b6 00 00 6f 00`
- line 4 `84 c9 00 00 cf 00`
- line 14 `0e 07 00 41 bf 01` (HOTPLUG_A)
- line 17 `11 52 00 44 bf 01` (HOTPLUG_D)
- line 18 `12 5e 00 45 bf 01` (HOTPLUG_E → J3)
- line 24 `18 5f 00 06 ef 01` (HOTPLUG_F)
- line 27 `1b 51 00 43 bf 01` (HOTPLUG_C → J6 HDMI)
- line 29 `1d cf 00 00 4f 00`
Линии 3 (`03 d1 5e 80 ef 01`) и 7 (`07 d2 00 4c ef 01`) уже были корректны.

### 5.3 DCB 4.1 и Connector table
- DCB header @0x53C8 `41 23 10 08 6b 54 cb bd dc 4e ...` (count 0x10); entries @0x53EB:
  - `DCB[0] = 0x02011F52 / 0x00020010`: TMDS, EDID/CCB5 (i2c5/aux2), heads 0xF, connector 1, bus 1, OR=2 (Pad Macro1 → IFPC, link A), HDMI enable, single-link A → **J6 HDMI**.
  - `DCB[1] = 0x04822F76 / 0x04600010`: DP, EDID/CCB7 (i2c7/aux4), heads 0xF, connector 2, bus 2, OR=4 (Pad Macro2 → IFPE, link A) → **J3 DP**.
  - `DCB[2] = 0x0000000E / 0`: EOL.
  - `DCB[3..15] = 0x0000000F / 0`: Skip Entry.
- Connector header @0x55E1 `40 05 10 04 00` (count 0x10); entries @0x55E6 скопированы из FE (16×4 B): Conn[0] DP `46 00 02 00`, **Conn[1] HDMI-A `61 01 01 00` (loc1, HPD_C)**, **Conn[2] DP_EXT `46 02 00 01` (loc2, HPD_E)**, Conn[3] `71 03 00 02`, Conn[4] `46 14 00 00`, остальные FF.
- I2C @0x555C и CCB @0x546B не менялись (идентичны FE): CCB[5]=i2c5/aux2, CCB[7]=i2c7/aux4.

### 5.4 Display scripting table @0x4F51 (14 записей; records idx0..5)
- **idx0..4** (TMDS IED drive/pre-emphasis/PADCTL, байты сверены с FE==EVGA):
  - idx0 @0x5626: `+0xA1: 3d 3e 3f 3a`, `+0xAA: 3d 3e 3f 3a`, `+0xB3: 05×4`, `+0xBC: 05×4`, `+0xD0: 3f 3f 3f 33`, `+0xDD: 0f 0f 0f 00`, `+0xFE: 20`, `+0x10B: 20`.
  - idx1 @0x5738: `+0x9F: 00`, `+0xBD: 20`.
  - idx2 @0x5804: `+0xA1: 3a 3c 3a 3a`, `+0xAA: 3d 3e 3f 3a`, `+0xB3: 00 02 00 00`, `+0xBC: 05×4`, `+0xE0: 00`, `+0xFE: 20`, `+0x10B: 20`.
  - idx3 @0x5916: `+0x9F: 00`, `+0xBD: 20`.
  - idx4 @0x59E2: `+0xA1: 3f 3f 3f 3a`, `+0xAA: 3f 3e 3f 3a`, `+0xB3: 0f 0f 0f 05`, `+0xBC: 0f 05 05 05`, `+0xD0: 3f 3f 3f 33`, `+0xDD: 0f 0f 0f 00`, `+0xFE: 20`, `+0x10B: 20`.
- **idx5 @0x5AF4** (TMDS+DP shared scripts):
  - `+0x2F: 27×5`, `+0x3C: 00 00 00 00`, `+0x70: 27×5`, `+0x7D: 00 00 00 00`, `+0xB1: 27×5`, `+0xBE: 03 00 00 04`, `+0xF2: 27×5`, `+0xFF: 06 00 00 05`;
  - `SOR_SEQ_INST`: `+0x1FF: 03`, `+0x203/207/20B: 02`; `+0x223/227/22B/22F/233/237/23B: 03` (было 0x1F/0x06);
  - shared DP before_lt: `+0x269: 0c f0 ff ff 42 04 00 00` (0x61C138 mask 0xFFFFF00C, data 0x442), `+0x278: 05 05` (SOR_PLL0 → 0x05050310), `+0x28B: 38` (SOR_PLL4 → 0x38000500).

### 5.5 TMDS table @0x524D (4 частотных блока: 0x52E4, 0x5317, 0x534A, 0x537D)
- Блоки 0..2 (SOR_PLL0): `block+8/+9: 05 05` (0x01000000 → 0x05050000).
- Блок 3: `block+7/+8/+9: 03 05 03` (0x01000000 → 0x03050300).
- SOR_PLL4: `block+0x19: 58 / 48 / 38 / 38` (0x00000500 → 0x58000500 / 0x48000500 / 0x38000500 / 0x38000500).
- SOR_PLL2: `block+0x21: 00` (0x00020001 → 0x00020000).
- `0x61C138` @0x53B2/0x53B6: mask `0c f0 ff ff`, data `42 04 00 00` (было `fc ff ff ff` / `01 00 00 00`).

### 5.6 DP PADCTL TX_PU (20 gutted-инструкций, 5 наборов × 4 скоростных бина)
Инструкции `6e 30 c1 61 60 ff 0f ff ff 00 <val> 00 00`: CMP значения `0x50/0x50/0x40/0x30` → **0x20** во всех 20. Адреса инструкций:
`0x6027, 0x6038, 0x6049, 0x605A, 0x606B, 0x607C, 0x608D, 0x609E, 0x6213, 0x6224, 0x6235, 0x6246, 0x6257, 0x6268, 0x6279, 0x628A, 0x63F6, 0x6407, 0x6418, 0x6429` (байт значения = адрес+10). Набор @0x63F6..0x6429 относится к DP record 4 (mask 0x0F44 = Pad Macro2 link A → J3).

### 5.7 DP info table @0x6835
- Header[11] @0x6840: `0x19 → 0x28`.
- 120-байтная LEVELS table @0x6850..0x68C7: placeholder `14002219...` → TU102 FE/EVGA (идентична TU106 V19): `1501021b0b032116042b29061e0103230e042d1e062801043013063501061400021909031f13042924061d0003220c042919062600042d10063300060b00020f0603130e041818040e0002120703160f041200031609041700040f0022170a331e0f44271266170033210944270e661f0144270866270066`.

### 5.8 Часы и P-State
- Clocks table @0x75A0 (header 9 B, entries 11 B):
  - entry4 HUBCLK @0x75D5: `00 0b 0f 1b 00 00 00 71 00 ff ff → 02 0b 0f 17 02 00 00 71 00 ff ff`.
  - entry7 DISPCLK @0x75F6: `00 00 04 1b 00 00 00 80 00 ff ff → 01 00 04 00 00 00 00 80 00 ff ff`.
- Clock Programming Table @0x20D91 (header 10 B, entries 28 B, start 0x20D9B; entry source byte at +0):
  - entries 0..4 (DISPCLK 810/810/945/1080/1330 МГц): `1f,1f,0f,0f,0f → 11,11,01,01,01`;
  - entries 11..15 (HUBCLK 202/405/540/648/810 МГц): `1f×5 → 12×5`;
  - записи 6..9 и 17..20 (память/core) не трогались.
- P-State 3.5 @0x2BF5F (entries 65 B):
  - PS0 HUB 27/27/27 → `(202,202,202)`; DISP → `(1080,810,1080)`;
  - PS3 и PS6 HUB → `(540,405,810)`; DISP → `(1080,810,1330)`.
  - (кодировка `<u16 nom><u16 min | max<<14>`; выключенные PS1/2/4/5 не включались).
- Образы data1/data2, затронутые патчами часов: sum8 пересчитаны (0x2BDFF, 0x4E7FF), legacy checksum 0xF7FF = 0x33.

### 5.9 Чего патч НЕ делает (осознанно)
- Не трогает devinit/PMC bit30 (HS48 уже будит PDISP; лишний devinit не нужен).
- Не меняет power/memory/fan/voltage/board-ID таблицы, не меняет PCI ID/subsystem.
- Не затрагивает второй банк SPI и не предназначен для SPI-флеша.

---

## 6. Созданные артефакты и валидация

| Файл | Назначение | SHA256 / размер |
|---|---|---|
| `C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v1.bin` | payload для registry `vbios` (один активный банк 0x50400 B) | **328704 B**, `ac36a1c0c935296aa8da7baf8698a09ce378c60490176be2c1930a96fdb850f8` |
| `C:\Users\user\Documents\Default Project\cmp50hx_research\patch_vbios_cmp50hx.py` (копия `...\CMP_50_HX\patch_vbios_cmp50hx.py`) | offline-патчер/валидатор | 134 патча, 353 diff-байта |
| `...\cmp50hx_research\registry_gpu_0003_snapshot_20261228_pre_override_baseline.json` | read-only снимок активного ключа GPU | 9 049 B JSON |
| `...\cmp50hx_research\apply_vbios_override_test.ps1` | backup + apply Stage A (dry-run по умолчанию; требует `-Execute`) | не запускался с `-Execute` |
| `...\cmp50hx_research\rollback_vbios_override_test.ps1` | rollback ключа/добавленных DWORD (dry-run по умолчанию) | не запускался с `-Execute` |

Валидация `cmp50hx_vbios_override_v1.bin` (независимый разбор + встроенный валидатор):
- длина 328 704 B = 0x50400; ровно один legacy image (10de:1e09), PCIR header/длины не изменены;
- 5 образов: sum8 = 0x00 у всех, chain end = 0x50400, PCIR checksum = 0x33;
- BIT header `ff b8 42 49 54 00 00 01 0c 06 11 46` sum=0; `T→0x524D`, `U→0x4F51 flags=0`, `d→0x6835`;
- display scripting header `22 05 02 0e 0c`, 14 pointers; TMDS header `20 0d 04 00 00`; DP info header `42 0d 02 07 13 04 03 0a 04 28 23 28 23` (header[11]=0x28);
- DCB count 16, entries J6/J3 + EOL + 13 skip; connector count 16; GPIO 8 lines restored; I2C/CCB differ from original by 0 bytes;
- Clocks/P-State/TX_PU/LEVELS проверены по значениям; 20/20 TX_PU = 0x20.
- `patch_vbios_cmp50hx.py` повторно запускаем: при существующем output отказывается перезаписывать; dry-run `apply_vbios_override_test.ps1` проверяет SHA и ключ `0003` без записи.

---

## 7. Точный обратимый эксперимент (только после GO He)

### 7.1 Предварительные условия (без записи в реестр)
1. Убедиться, что активен ключ `...\0003` (`MatchingDeviceId=pci\ven_10de&dev_1e09`, `Subsys=155410DE`); `0008` не трогать.
2. Сделать backup: `reg export "HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003" C:\TEST\reg_backup_gpu_0003_before_overrides.reg /y`.
3. Проверить, что payload на месте и его SHA256 = `AC36A1C0...50F8`.
4. Закрыть все приложения, использующие GPU; понимать, что при Code 43/проблеме загрузки откат делается через Safe Mode / WinRE.

### 7.2 Stage A (минимальный, GSP=1) — `apply_vbios_override_test.ps1 -Execute`
Пишем в ключ `0003`:
- `vbios` = REG_BINARY содержимое `cmp50hx_vbios_override_v1.bin`
- `AdapterType` = 1 (уже 1)
- `EnableMsHybrid` = 0 (было 1) — отключает iGPU/MsHybrid-передачу кадра, включает WDDM-дисплей NVIDIA.
- `EnableGpuFirmware` = 1 (не менять; GSP-RM владелец дисплея)
- `RMDisableOptimalPowerForPadlinkPll` = 1 (критично для TMDS; иначе 0xE808 гасит Padlink PLL)
- `RMDisableDispClkDisablement` = 1
- `RmDispLowPowerFeatures` = 0
- `RmDispInitLatencyDispclkOptimization` = 0
- `RMI2cValidatedPortMask` = 0x3FF
- `RMI2cRevalidateDdcPortWAR` = 1

Затем полный reboot Windows (не Fast Startup; лучше `shutdown /r /t 0` / кнопка перезагрузки; He одобряет).

**Критерии успеха Stage A:**
- устройство в диспетчере без Code 43 (`CM_PROB_NONE`), `nvidia-smi` работает, CUDA не сломана;
- `nvidia-smi -q`: `Display Active` = Enabled / `Display Attached` = Yes (или в Windows появляется второй монитор / EDID `KG277R` на NVIDIA output);
- в идеале изображение на J6 HDMI (2K120/1080p60 — по EDID).
- Проверить, что драйвер реально принял override: через `NvAPI_GPU_GetVbiosImage` (Panchovix loader `verify` или собственный read-only NVAPI-вызов) — образ должен совпасть с `cmp50hx_vbios_override_v1.bin`. Если драйвер отверг override — он продолжит работать на SPI-копии; это видно по verify.

**Если Stage A не дал изображения, но устройство OK:** переходить к Stage B (добавить `RmDisableDisplayMux=17`; при необходимости проверить `RMDisableDispNotifyCfgCmd=1`; не трогать `RmDisableGsp`). Если Code 43/зависание — немедленный rollback.

### 7.3 Rollback (Safe Mode / WinRE / нормальная Windows)
- **Не загружая драйвер:** Advanced Startup → Troubleshoot → Advanced options → Startup Settings → Restart → 4 (Safe Mode) (или WinRE Command Prompt).
- Запустить `rollback_vbios_override_test.ps1 -Execute` (или вручную `reg delete "...\0003" /v vbios /f` + удалить добавленные ключи; восстановить `EnableMsHybrid=1`, `EnableGpuFirmware=1`, `AdapterType=1`, `RmGspBootInitialShift=2`, `RMPcieLinkSpeed=5`).
- Либо импортировать `.reg` backup, созданный apply-скриптом: `reg import C:\TEST\reg_backup_gpu_0003_before_overrides_<timestamp>.reg`.
- После rollback — полный reboot; убедиться, что `nvidia-smi` и CUDA-производительность вернулись.
- Никаких изменений в SPI при этом нет; `vbios` — обычное значение реестра, удаляется одной командой.

### 7.4 Почему НЕ Stage «EnableGpuFirmware=0» сейчас
- На 621.47 `gpuCheckEngineWithOrderList` для KernelDisplay возвращает `IS_FW_CLIENT(pGpu)`. При `EnableGpuFirmware=0` это 0 → stock 621.47 удалит KernelDisplay в `gpuRemoveMissingEngines`; без бинарного патча драйвера host-RM не даст полноценный дисплей (в отличие от CMP 40HX / другого драйвера). Поэтому host-RM с `RmDisableGspLoad=1`, `RMEnableIMP=0`, `RMDisableDispNotifyCfgCmd=1` — только отдельный поздний эксперимент с патчем KernelDisplay, после Stage A/B.

### 7.5 Что смотреть после Stage A, если монитор не определился
- Проверить `GPIO27`/`HDMI_C_HPD_R` (HPD) и `I2C5`/`I2CW_*` (DDC): см. §8.
- Read-only регистры (существующим методом He/ThrottleStop, без записи): `0x21C04`, `0x610000`, `0x610060`, `0x61C000..`, `0x21C08`, `0x8A15C` (HDA/SOR strap).
- `nvidia-smi -q` `Display Active`; журнал Windows/Event Viewer; NVIDIA ETW при необходимости.

---

## 8. Плата PG150: J6, J3, DDC/HPD/AUX — детальный разбор

Источник: `boardview2080ti\PG150C03.cad` (эталон PG150; CMP — та же разводка) + PG180-A02 schematic стр. «IFPC HDMI 2.0/DP».

### 8.1 J6 HDMI (IFPC)
- **Топология:** J6 — `CON_HDMI_019_SMT_RA_F`; данные `IFPC_TXC/TXD0..2`; Pad Macro1, sub-link A (IFPC). В DCB: TMDS OR=2, config `0x00020010` (HDMI enable, SL/DPL=1), EDID/CCB5, connector 1, HPD_C.
- **HPD:** J6 pin19 `HDMI_C_HPD_C` → R1634 0Ω → `HDMI_C_HPD_R` → R1647/R1648 100k → `HDMI_C_HPD_R_Q` → Q860 (SOT323, pin1 R_Q, pin2 GND, pin3 `GPIO27_IFPC_HPD`) → **GPU GPIO27 (ball BM15, HOTPLUG_C, func 0x51)**; R1644 10k подтяжка `GPIO27_IFPC_HPD` → **1V8_AON**. C2114/C2122 220pF.
  - **R1644 сейчас снят.** Без подтяжки коллектор Q860 (открытый) не поднимает GPIO27 в 1.8 В; HPD_C не читается. **Восстановить R1644 10k на 1V8_AON** (это не связано с boot-проблемой Q841; в PG180 аналогичная R1431 10k на 1V8_AON).
- **DDC:** J6 pin15/16 `I2CW_SCL_R_Q`/`I2CW_SDA_R_Q`; подтяжки R1582/R1583 2k на `DDC_5V` (U825 SOT23-5 load switch: pin5=5V, pin1=DDC_5V, pin4=DDC5V_EN ← R1612 0Ω `PS_NV3V3_EN` + R1605 10k на 5V; C2116 10uF, C2112 4.7uF, C2108 220pF, C2121 100pF); R1589 100k на DP_PWR, R1590 100k на GND; ESD D816/D817.
  - `I2CW_SDA_Q/SCL_Q` (GPU I2C5) → **Q839** (SC70-6, 2N7002DW dual N-ch) → `I2CW_SDA_R_Q/SCL_R_Q` (connector).
  - Q839 pinout 2N7002DW: pin1=S1, pin2=G1, pin3=D2, pin4=S2, pin5=G2, pin6=D1. Значит:
    - FET1: I2CW_SDA_R_Q (pin1) ↔ I2CW_SDA_Q (pin6), gate pin2=`IFPC_MODE_Q*`;
    - FET2: I2CW_SCL_R_Q (pin4) ↔ I2CW_SCL_Q (pin3), gate pin5=`IFPC_MODE_Q*`.
  - **R1536 (0Ω SDA_Q↔SDA_R_Q) и R1524 (0Ω SCL_Q↔SCL_R_Q) на CMP DNP.** Это не смертельно: Q839 является параллельным pass-ключом; при высоком gate `IFPC_MODE_Q*` DDC идёт через открытые каналы Q839.
  - **Q840** (такой же 2N7002DW): pin1=`IFPC_AUX_Q*`, pin6=`I2CW_SDA_Q`; pin4=`IFPC_AUX_Q`, pin3=`I2CW_SCL_Q`; gates pin2/5=`IFPC_MODE_Q*`. При высоком gate Q840 соединяет `IFPC_AUX_Q/Q*` с I2CW_Q.
  - **Q841** (2N7002DW): pin1/4 = `IFPC_AUX*/IFPC_AUX` (GPU balls BU21/BT21), pin2/5=`DP_AUX_PROT`, pin3/6=`IFPC_AUX_Q / IFPC_AUX_Q*`. Q841 — AUX-защита/level-shift для IFPC (J2 DP), к J6 HDMI DDC не относится.
  - `IFPC_AUX_Q*`/`IFPC_AUX_Q` имеют R1526/R1543 10k pull-up на NV3V3 и C2046/C2055 0.1uF к `I2CW_SDA_R_Q`/`I2CW_SCL_R_Q`; R1520/R1546 100k на GND (сняты).
  - **Управление `IFPC_MODE_Q*`:** R1559 0Ω NV3V3→Q*; R1566 10k 12V_F→Q*; R4030 100k GND; Q845 (NPN-инвертор от `IFPC_MODE*`) — **DNP**; R1575 10k 12V_F→IFPC_MODE* — DNP; `IFPC_MODE*` формируется Q852 от `DPC_MODE_R` (J2 pin13). При DNP Q845 узел `IFPC_MODE_Q*` постоянно подтянут высоко: либо NV3V3 через R1559 (если запаян), либо ~10.9 В делителем R1566/R4030 от 12V_F. В обоих случаях Q839/Q840 должны быть открыты.
  - **Вывод по DDC:** R1524/R1536 не обязательны, если Q839 открыт (gate >2.5–3 В). После снятия Q841 и при открытых Q839+Q840 узлы `IFPC_AUX_Q/Q*` изолированы от GPU AUX-пэдов и `DP_AUX_PROT`; C2046/C2055 оказываются между узлами, которые Q840+Q839 замыкают между собой, поэтому 0.1uF не висит на DDC относительно земли; R1526/R1543 10k → 3.3V лишь параллельны R1582/R1583 2k → 5V. DDC должен работать.
  - **Если `IFPC_MODE_Q*` низкий/обрыв:** populate R1536/R1524 0Ω (простой прямой обход) или R1559 0Ω / проверить R1566/R4030/Q852. Также проверить, что Q839/Q840 реально 2N7002DW и исправны.
  - **Q858/DP_AUX_PROT для HDMI не нужны:** Q858 (pin1/4 GND, pin2=DP_AUX_PROT_R, pin3=DP_AUX_PROT, pin5/6=DP_AUX_PROT_Q, R1642 10k→12V_F, R1629 10k→PS_NV3V3_EN) относится к общей AUX-защите; Q853 — защита IFPE AUX (J3). Их не трогать.

### 8.2 J3 DP (IFPE) — будующий этап
- J3 = DP-E на **IFPE (Pad Macro2, link A)**: 4 пары `IFPE_L0..L3`, AUX `IFPE_AUX_CON/_CON*`, HPD `DP_E_HPD_C`, `DPE_MODE_C`, `DP_PWR2`.
- HPD: J3 pin18 `DP_E_HPD_C` → R1632 0Ω → `DP_E_HPD_R` → R1641/R1640 100k → `DP_E_HPD_R_Q` → Q861 → **GPIO18 (ball BM14, HOTPLUG_E, func 0x5E)**; R1646 10k → 1V8_AON; C2110/C2123 220pF.
- AUX: J3 pin15/17 `IFPE_AUX_CON/CON*` → C2109/C2111 0.1uF → Q856/Q857 → `IFPE_AUX_RQ/RQ*` → Q853 → `IFPE_AUX_GPU/GPU*` (GPU BR21/BP21, AUX4); ESD D822/D823; R1619/R1608/R1636/R1639 100k.
- **BOM для J3 (по PG150C03, проверить наличие на CMP):**
  - 8× lane AC caps 0.1uF: C46/C47 (L0-/L0+), C40/C41 (L1), C38/C39 (L2), C35/C36 (L3);
  - AUX caps C2109/C2111 0.1uF; Q853/Q856/Q857/Q858, D822/D823, R1619/R1608/R1636/R1639 100k, R1631/R1642/R1629 10k, C2054/C2095 10nF;
  - HPD: Q861, R1640/R1641 100k, R1646 10k, R1632 0Ω, C2110/C2123 220pF;
  - DP_PWR2: C2120 0.1uF, R1639 (к DP_PWR2), load switch/предохранитель DP_PWR2 (в boardview цепь общая с J4/J7, проверить фактическую запайку на CMP);
  - CEC/режим: R1584 10k, R1599 1M, Q844, DPE_CEC; connector J3.
- В VBIOS v1 J3 уже объявлен в DCB[1]/Connector[2] и DP record 4 (Pad Macro2 link A), DP script PADCTL/LEVELS исправлены — так что после запайки J3 и проверки AUX/HPD он должен быть готов аппаратно/программно.

---

## 9. Пошаговый план J6 → J3 (для одобрения He)

### Этап 0 — бесплатные проверки без записи (рекомендуется до Stage A)
1. Визуально/мультиметром проверить цепь DDC J6:
   - R1582/R1583 2k на месте, DDC_5V присутствует при работе (U825 pin1 ~5V, EN через R1612 0Ω/R1605 10k); при выключенном GPU проверить отсутствие КЗ на `I2CW_SDA_R_Q/SCL_R_Q` (ожидается подтяжка к DDC_5V через 2k, не 0Ω на GND).
   - Q839/Q840 populate; измерить напряжение на Q839 pin2/5 (`IFPC_MODE_Q*`) при включённой карте: ожидается >2.5–3 В (если R1566/R4030 без R1559 — до ~10.9 В, но не выше 20 В; полевик выдержит). Если 0 В — populate R1536/R1524 0Ω или разобраться с R1559/R1566/R4030.
2. Восстановить **R1644 10k (1V8_AON → GPIO27_IFPC_HPD)**; при сомнении — сначала временно запаять/поднять и проверить, что boot не ломается (Q841 уже снят). Проверить Q860: при подключённом HDMI-кабеле и включённом мониторе напряжение на GPIO27 должно меняться (обычно низкий уровень при HPD=high из-за NPN-инвертора; проверить по DCB polarity).
3. Убедиться, что Q841, R1520, R1546 остаются снятыми; Q858/Q853 не трогать (они для J3).
4. Проверить, что J6 pin18 5V/DDC_5V и pin19 HPD не звонятся на GND; прозвонить J6 pin15/16 до R1582/R1583 и до Q839 pin4/1.
5. Зафиксировать исходные `nvidia-smi` (Display Active/Attached), состояние устройства, реестр (уже есть snapshot).

### Этап 1 — Stage A (registry override + official RM keys, GSP=1)
- Только после явного GO He: `apply_vbios_override_test.ps1 -Execute` (бэкап + запись `vbios` + 9 DWORD), полный reboot.
- Ожидание: устройство OK, `Display Active: Enabled`; при удаче — изображение/EDID KG277R через J6 HDMI (2560x1440@120/1080p и т.д.).
- Если устройство OK, но display disabled: проверить, принят ли `vbios` override (NvAPI verify); проверить `nvidia-smi`/ETW/логи; перейти к Stage B или Этапу 0.

### Этап 2 — Stage B (если Stage A принят, но изображения/детекта нет)
- Добавить `RmDisableDisplayMux=17`; при необходимости `RMDisableDispNotifyCfgCmd=1` (но не отключать GSP); проверить `RmDpLowPowerFeatures`/`RMDisableDispClkDisablement`.
- Диагностика DDC/HPD: замер `GPIO27_IFPC_HPD`, `I2C5` обмена (осциллограф/лог анализатора), `I2CW_SDA_Q/SCL_Q`, проверить `RMI2cValidatedPortMask` эффект (0x3FF уже задан), `DevicesConnected` не использовать как постоянное решение (только диагностика).
- Если детект EDID есть, но нет картинки: проверить `RMDisableOptimalPowerForPadlinkPll=1` (уже), `0xE808` bit22 (IFPA) после старта GSP (read-only), SOR/HEAD статус; при необходимости ETW.

### Этап 3 — J3 DP1.4 (2K245)
- После стабильного J6 HDMI:
  1. Закупить/запаять BOM J3 (см. §8.2): 8 lane caps 0.1uF, AUX caps, Q853/Q856/Q857/Q858 (если каких-то нет), ESD, HPD транзистор/резисторы, J3, DP_PWR2.
  2. Проверить цепи AUX4/HPD_E/DP_PWR2 мультиметром; AUX-защиту Q853/Q858 не снимать; pin15/17 AUX+/- прозвонить до C2109/C2111.
  3. В VBIOS override v1 J3 уже присутствует (DCB[1], Connector[2], DP record 4, LEVELS, PADCTL). После reboot проверить `RMI2cValidatedPortMask=0x3FF` (AUX4 = port4/CCB7), `RMDisableDispClkDisablement=1`; ожидать HBR3 4×8.1 Гбит/с.
  4. Для 2K@245 Гц: проверить DP link training HBR3, DSC (если нужен), DISPCLK/UPHY (на TU102 CMP UPHY может требовать дополнительной инициализации, как в CMP40 66-write sequence; в v1 не добавляли — сначала проверить native DP, затем при необходимости добавить UPHY init в UEFI/HS48 v2 по аналогии с CMP40 docs 02).

### Этап 4 — fallback (только если registry route не сработает)
- **SPI flash tables-only/full hybrid:** ранее провал объясняется снятым Q841/J6-цепью, а не tables-only VBIOS; но флеш требует снятия SPI и несёт риск. Если He всё же решит: использовать **полный патченный банк 0x79000** (не только legacy 0xF800, т.к. clock/P-state находятся в образах 2/3), с обоими банками и проверкой; J6 AUX-цепь (Q841) не восстанавливать до первого boot. Но registry override предпочтительнее: 0 пайки SPI, 1 команда отката.
- **Host-RM с патчем KernelDisplay:** только если GSP=1 принципиально не принимает override/дисплей; требует патча `nvlddmkm.sys` (P1/KernelDisplay) и теряет GSP-часть; не первый выбор.

---

## 10. Риски и ограничения

- **Главный риск Stage A:** неизвестно, примет ли GSP-RM 620.85.01 registry override и поднимет ли дисплей при живом PDISP; на TU102 CMP это первый такой тест. Откат — удаление `vbios` + ключей через Safe Mode; SPI не меняется.
- **Ключ `EnableMsHybrid=0`:** меняет режим адаптера; обратим. Если iGPU-вывод используется для рабочего стола, после Stage A основной монитор может переместиться/исчезнуть до перезагрузки/отката; держать iGPU/второй монитор или Safe Mode доступ.
- **Ключ `RMDisableOptimalPowerForPadlinkPll`:** в 621.47 подтверждён xref и поле `[pDisp+0x1752]`; значение 1 предотвращает powerdown 0xE808. Не влияет на SPI/CPU.
- **`RMDisableGsp=1` запрещён** (BSOD 0x3B); в скриптах его нет.
- **R1644:** восстановление подтяжки HPD безопасно, но если вдруг boot-проблема вернётся — снять R1644 и проверить; Q841 остаётся снятым.
- **DDC без R1524/R1536:** работает только если Q839/Q840 открыты; без замера gate есть риск, что DDC нет. Измерение gate — обязательный шаг Этапа 0.
- **J3 BOM:** часть компонентов может отсутствовать на CMP (как и на J6); нужна фактическая проверка платы; 2K245 (HBR3+DSC/высокий DISPCLK) может потребовать UPHY-инициализации и дополнительных исследований.
- **VBIOS override и подпись:** `vbios` — официальный механизм NVIDIA для Windows 616–621; при обновлении драйвера ключ может быть потерян/пересоздан; Panchovix loader verify покажет, применён ли override.

---

## 11. Открытые вопросы (что проверить после GO)

1. Принял ли 621.47/GSP 620.85.01 `vbios` override (NvAPI verify) и взлетел ли `Display Active`.
2. Реальное напряжение `IFPC_MODE_Q*` (Q839 pin2/5) и наличие R1559/R1566/R4030 на CMP.
3. Не сбросил ли GSP/драйвер PDISP в Windows (read-only `0x610000/0x610060` после Stage A).
4. Работает ли I2C5 DDC на J6 (EDID 256 B) с R1644 восстановленным и Q841 снятым.
5. Нужны ли `RmDisableDisplayMux=17` / `RMDisableDispNotifyCfgCmd=1` на 50HX (Stage B).
6. Для J3: наличие/запайка BOM, AUX4/HPD_E, DP link training, DSC/2K245.

---

## 12. Манифест созданных файлов

- `C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v1.bin` — итоговый payload `vbios` (0x50400 B, SHA256 `ac36a1c0c935296aa8da7baf8698a09ce378c60490176be2c1930a96fdb850f8`).
- `C:\Users\user\Documents\CMP_50_HX\patch_vbios_cmp50hx.py` — копия offline-патчера.
- `C:\Users\user\Documents\Default Project\cmp50hx_research\patch_vbios_cmp50hx.py` — offline-патчер + валидатор (134 патча; 353 diff-байта).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\registry_gpu_0003_snapshot_20261228_pre_override_baseline.json` — read-only снимок активного ключа GPU.
- `C:\Users\user\Documents\Default Project\cmp50hx_research\apply_vbios_override_test.ps1` — обратимый apply Stage A (dry-run по умолчанию, требует `-Execute`).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\rollback_vbios_override_test.ps1` — rollback (dry-run по умолчанию, требует `-Execute`).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\DISPLAY_DEEP_RESEARCH_20261228.md` — этот отчёт.
- `C:\Users\user\Documents\Default Project\cmp50hx_research\apply_vbios_override_stageA2_test.ps1` — Stage A2 (dry-run по умолчанию, требует `-Execute`): тот же VBIOS v1 + полный набор официальных RM-ключей CMP40HX для GSP-пути.

---

## 13. Code 43 после Stage A — разбор (28.12.2026, 00:20) и следующий безопасный шаг

### 13.1. Состояние на момент написания
- Stage A применён в 00:14:59; полный ребут Windows произошёл в 00:16:28.
- После ребута с override: HS48 отработал (`GFW=0x3ff`, PDISP `0xc5700400`, chainload), но NVIDIA-адаптер `SUBSYS_155410DE` получил **Code 43 / `CM_PROB_FAILED_POST_START`**; `nvidia-smi` не работал, `NvAPI_InitializeEx` падал, событий `nvlddmkm`/BSOD/WER нет.
- Rollback-скрипт выполнен He в 00:19:01: `vbios`, `romOverride00` и все тестовые RM-ключи удалены; baseline восстановлен (`AdapterType=1`, `EnableMsHybrid=1`, `EnableGpuFirmware=1`, `RmGspBootInitialShift=2`, `RMPcieLinkSpeed=5`).
- **Windows после rollback ещё не перезагружен**: `LastBootUpTime = 00:16:28` < `rollback log = 00:19:01`, поэтому текущий `Status=Error / Problem=43` — это состояние от неудачного Stage A-боота, а не подтверждение того, что rollback не сработал.

### 13.2. Проверка payload и VBIOS v1 (offline, read-only)
- Официальный `vbios-loader.exe` v0.5.1 (SHA256 `716E3749…7A38`) `load ... --gpu 0 --dry-run` вернул `ok: true`, `family: turing`, `size: 328704`, `sha256 ac36a1c0…50f8`, `dropped_prefix=0`, `dropped_trailing=0`. Проверка `extract_chain`: ровно один legacy image `10de:1e09`, sum8=0, NPDS/NPDE-цепочка заканчивается на `0x50400`, лимит Turing 512 KiB соблюдён. **Формат/размер override не являются причиной Code 43.**
- Независимая сверка таблиц с TU102 FE/EVGA:
  - Clock Domain HUBCLK/DISPCLK, Clock Programming (source-байты 0x11/0x01/0x12), P-State 3.5 PS0/PS3/PS6 (HUBCLK/DISPCLK) совпадают с FE/EVGA;
  - DCB[0]/Connector[1] = J6 HDMI (`0x02011F52/0x00020010`, HPD_C=GPIO27), DCB[1]/Connector[2] = J3 DP (`0x04822F76/0x04600010`, HPD_E=GPIO18), остальные — skip;
  - IED records и DP INFO LEVELS совпадают с FE/EVGA по всем патченным полям; отличия `rec5 +0x145/+0x2da/+0x3bd` (`0x45/0x1c` против `0x3f/0x15` FE и `0x42/0x18` EVGA) — заводские board-specific trim-значения, не gutted-поля;
  - сумма sum8 всех 5 образов = 0x00.
- Вывод: VBIOS v1 структурно валиден и не выглядит причиной немедленного отказа; остаётся вероятность, что GSP-дисплейный init не переваривает конкретную комбинацию таблиц/GPIO, но это проверяется только Stage A2.

### 13.3. Наиболее вероятная причина Code 43
- Stage A шёл в **GSP-режиме** (`EnableGpuFirmware=1`), тогда как рабочий рецепт CMP40HX (`docs/03`, `docs/04`, `poc/windows/apply_registry_overrides.ps1`) требует официальные RM-ключи, которых в Stage A **не было**:
  - `RMEnableIMP=0` — в CMP40HX даже при `RMDisableDispNotifyCfgCmd=1` значение IMP=1/default стабильно даёт Code 43;
  - `RMDisableDispNotifyCfgCmd=1` — без него GSP-Lite/RM display notify возвращает `NV_ERR_NOT_READY (0x6D)` → Code 43;
  - `RmDisableDisplayMux=17 (0x11)` — отключает display mux logic (в CMP40HX обязателен);
  - `RmDpuHdcpOffload=0`, `RmDisableHdcp22=1`, `RMHdcpOffload=0` — снимают DPU/HDCP-зависимости.
- В baseline со стоковым mining VBIOS дисплейный путь не активировался, поэтому отсутствие этих ключей не мешало. С override v1 драйвер пошёл в display init и упал на непройденном IMP/notify/mux/HDCP-барьере — отсюда `CM_PROB_FAILED_POST_START` без BSOD.
- Дополнительные факторы: `EnableGpuFirmware=1` (0x01) — GSP без fallback-бита 0x10; в Stage A2 пока оставляем 1, чтобы не менять режим, но при повторном Code 43 проверить `0x11`/`0x12` и host-RM сценарий.

### 13.4. Следующий безопасный шаг (только после GO He)
1. **Сначала перезагрузить Windows после rollback** и подтвердить восстановление: `Status=OK`, `Problem=None`, `nvidia-smi` снова видит CMP 50HX (56 SM), CUDA не сломана, в `0003` нет `vbios`/RM-ключей.
2. **Stage A2** (скрипт `apply_vbios_override_stageA2_test.ps1`, dry-run уже проверен): тот же VBIOS v1 + полный набор ключей CMP40HX для GSP-пути — добавлены `RMEnableIMP=0`, `RMDisableDispNotifyCfgCmd=1`, `RmDisableDisplayMux=17`, HDCP offload keys; `RmDisableGspLoad=1` и `RmDisableGsp=1` **не выставляются** (первый отключил бы полный GSP, второй вызывает BSOD 0x3B).
   - Запуск после GO: `powershell -NoProfile -ExecutionPolicy Bypass -File "C:\Users\user\Documents\Default Project\cmp50hx_research\apply_vbios_override_stageA2_test.ps1" -Execute`, затем полный ребут.
   - После ребута: Device Manager (`Status/Problem`), `nvidia-smi`, `vbios-loader.exe verify --gpu 0` (exe лежит в `C:\Users\user\AppData\Local\Temp\opencode\vixloader\vbios-loader.exe`) — должен показать `override-active`; затем read-only `verify_display_state.py` / `Display Active`, EDID, попытка J6 HDMI.
3. **Если Stage A2 снова даст Code 43**: rollback, затем диагностический Stage A2b (host-RM/default-матрица CMP40HX: `EnableGpuFirmware=0`, `RmDisableGspLoad=1` + те же RM-ключи) для проверки, принят ли override вообще; отдельно — VBIOS v2 с минимальным GPIO (только линии 27 и 18, без лишних FE-линий 1/4/14/17/24/29) для исключения конфликта GPIO. `RmDisableGsp=1` не использовать никогда.

### 13.5. Что изменено в этом шаге
- Реестр, драйвер, SPI и железо **не менялись**.
- Создан только offline-скрипт `apply_vbios_override_stageA2_test.ps1` (dry-run по умолчанию) и обновлён этот отчёт.

---

## 14. Stage A2: display активен, но нет TMDS на J6 — найден баг VBIOS v1 (28.12.2026, 00:45)

### 14.1. Live-факты после Stage A2
- `vbios-loader verify --gpu 0` = `override-active` (v1, `ac36a1c0…50f8`), GPU `Status=OK / Problem=0`, `nvidia-smi`: `Display Attached=Yes`, `Display Active=Enabled`, GSP `620.85.01`.
- `verify_display_state.py`:
  - NVAPI: `allOut=0x300`, `conn=0x100`, `active=0x100`; EDID/J6 читается (`rc=0`, 256 B, производство `0x9252`, продукт `0x91e8`, имя `KG277R`).
  - QDC: два активных пути HDMI. Intel-путь: `2560x1440@60.000`, pclk `241.700 MHz`, total `2720x1481`. NVIDIA-путь: `2560x1440@144`, pclk `581.640 MHz`, total `2720x1485`, HSync `213.838 kHz`, VSync `143.999 Hz`; `D3DKMTGetScanLine` показывает реально идущую развёртку (47 уникальных scanline за 761 мс).
  - EDID KG277R: HDMI Forum VSDB `d85dc401788003`: max TMDS `0x78*5 = 600 MHz`, SCDC present (`0x80`). Монитор умеет 600 MHz + SCDC, т.е. 1440p144 по HDMI 2.0 допустим.
- Значит head/VPLL/scanout работают, HPD/DDC/EDID на J6 работают; отсутствует именно физический TMDS-сигнал на падах IFPC.

### 14.2. Маппинг J6/J3 в VBIOS v1 против PG150C03 (boardview)
- **J6 HDMI**:
  - DCB[0] = `0x02011F52 / 0x00020010`: type=2 (TMDS), i2c=5 (DDC J6: `I2CW_SDA/SCL_R_Q`), heads=0xF, connector index=1, bus=1, `or=2`, `link=1`.
  - Connector[1] = `0x00010161`: type `0x61` HDMI-A, location=1, HPD=4 (HOTPLUG_C → GPIO27 → Q860 → `HDMI_C_HPD_C` → J6 pin 19).
  - `gm200_sor_route_set`: `moff = __ffs(or)*0x100 = 0x200` → route register `0x612508` (Pad Macro1 / IFPC link A). Это совпадает с boardview: G1 шары `BL26/BM26` (TXC±), `BN27/BM27` (TXD0±), `BM29/BL29` (TXD1±), `BP29/BN29` (TXD2±) выходят на `IFPC_*`.
  - IED outp entry: mask `0x02010f42` (type 2, or=2, link=1) @ `0x5804` (rec idx2), scripts `0x5ccd/0x5cce/0x5ccf`. В v1 эти записи патчились из FE-аналога (or=2, link=1).
- **J3 DP**:
  - DCB[1] = `0x04822F76 / 0x04600010`: type=6 (DP), i2c=7 (AUX4/CCB7), heads=0xF, connector=2, `or=4`, `link=1`.
  - Connector[2] = `0x01000246`: DP_EXT, HPD=8 (HOTPLUG_E → GPIO18 → J3 pin 18).
  - Route `0x612608` = Pad Macro2 / IFPE link A. Boardview: `IFPE_L0..L3` на J3, совпадает.
- **Вывод по маппингу**: DCB/Connector/OR/link/GPIO/IED для J6 и J3 выбраны правильно; EDID/HPD на J6 это также подтверждают. Причина отсутствия сигнала не в том, что драйвер шлёт TMDS «не на тот пад».

### 14.3. Найденные ошибки VBIOS v1 (подтверждены побайтовым сравнением с FE/EVGA)
1. **Критично: SOR_PLL4 записан не в тот байт во всех 4 TMDS PLL-блоках.**
   - В TMDS-таблице (0x524D) четыре PLL-блока: `0x52E4`, `0x5317`, `0x534A`, `0x537D`. Инструкция `6e b8 c1 61 40 <mask> <data32>` пишет `0x4061c1b8` (SOR_PLL4). Data32 лежит в `b+0x17..b+0x1A`.
   - FE/EVGA: `00 05 00 58`, `00 05 00 48`, `00 05 00 38`, `00 05 00 38` = `0x58000500 / 0x48000500 / 0x38000500 / 0x38000500` (бит 27 PLL enable + VCO band [30:28]).
   - v1 патчил `b+0x19` вместо `b+0x1A`, поэтому получилось `00 05 58 00` и т.д. = `0x00580500 / 0x00480500 / 0x00380500 / 0x00380500`: **бит 27 (PLL enable) сброшен, VCO band не выставлен**. SOR_PLL4 остаётся фактически старым `0x00000500` с мусором в битах 23:21.
   - Следствие: TMDS PLL не включается/не настраивается ни на одном диапазоне (включая 0–65 и 65–165 МГц), поэтому на J6 нет TMDS clock/data при любом режиме, хотя HEAD/VPLL сканирует и EDID читается. Это полностью объясняет «Display Active + scanline идёт + чёрный экран/нет сигнала».
2. **Второе: урезанное поле max TMDS clock в заголовке TMDS-таблицы.**
   - `0x5258..0x5259` (TMDS table +0x0B): в CMP ROM `e4 57` = `0x57E4` = `22500` (225.0 МГц), у FE/EVGA `60 ea` = `0xEA60` = `60000` (600.0 МГц). В v1 не патчилось. Для 1440p144 (581.64 МГц) и HDMI 2.0 нужно 600 МГц.
3. Остальные поля TMDS/IED/DP:
   - после исправления п.1 TMDS-таблица v2 совпадает с FE во всех data-полях; оставшиеся отличия — только 16-битные адреса вызовов внутри IED (`+0x191` из-за сдвига раскладки CMP относительно FE);
   - DP before_lt `SOR_PLL0 0x05050310`, `SOR_PLL4 0x38000500`, `0x61c138` data `0x442`, 20× PADCTL TX_PU=`0x2000`, DP_INFO header[11]=0x28, LEVELS 120 B — в v1 уже исправлены и совпадают с FE/EVGA/рецептом CMP40HX.

### 14.4. VBIOS v2 собран (offline, не применён)
- Патчер: `C:\Users\user\Documents\Default Project\cmp50hx_research\patch_vbios_cmp50hx_v2.py`.
- Payload: `C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v2.bin` — `328704 B`, SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`.
- Отличия v1→v2 (11 байт):
  - `0x05258..0x05259`: `e4 57` → `60 ea` (max TMDS 600 МГц);
  - `0x052FD: 58→00`, `0x052FE: 00→58`; `0x05330: 48→00`, `0x05331: 00→48`; `0x05363: 38→00`, `0x05364: 00→38`; `0x05396: 38→00`, `0x05397: 00→38` (перенос байта SOR_PLL4 в правильную позицию b+0x1A);
  - `0x0F7FF: 0x33→0x24` (checksum legacy-сегмента).
- Валидация v2: 135 патчей / 355 diff-байт; sum8 всех 5 образов = `0x00`; `vbios-loader.exe load ... --dry-run` → `ok: true`, `family: turing`, `size: 328704`, `dropped_prefix=0`, `dropped_trailing=0`. Реестр и GPU не трогались.

### 14.5. Аппаратная часть J6 (PG150C03) — что реально можно проверить мультиметром
- Цепочка каждой из 8 линий (по boardview):
  `GPU G1 ball` → `C208x pin1` → AC-cap `0.1 µF` → `_C1` node (тут же `R159x pin1` и `R162x pin1`) → `R162x` (перемычка) → `J6 pin` (`TXC±`: J6.10/12, `TXD0±`: J6.7/9, `TXD1±`: J6.4/6, `TXD2±`: J6.1/3).
  - `R1591..R1598` (499 Ω / установлены 510 Ω): от `_C1` узла к `LB805..LB812 pin2`.
  - `LB805..LB812`: феррит-бусины (DCR < 1 Ω; не резисторы 600 Ω!), pin1 → `HDMI_PD_1`.
  - `Q851` (SOT323): pin1=`NV3V3`, pin2=`GND`, pin3=`HDMI_PD_1`. **ИСПРАВЛЕНО (см. §15): это N-MOS (2N7002), pin1=Gate, pin2=Source(GND), pin3=Drain(HDMI_PD_1).** При NV3V3=3.3 В N-MOS открыт и **тянет `HDMI_PD_1` к GND (≈0 В)**; это цепь pull-down (499 Ω ×8 к GND), а не источник 3.3 В. DC-смещение на линии со стороны монитора создаёт его 50 Ω терминация к 3.3 В (HDMI sink).
- **Важно:** `Q841/R1520/R1546` — это только цепь `IFPC_AUX` (DP AUX), к HDMI TMDS отношения не имеет; `R1566/R4030` — gate `IFPC_MODE_Q*` для DDC-ключей Q839/Q840 (EDID работает → DDC ок). `Q860/R1644` — HPD (работает). `J2` — альтернативный DP-футпринт на том же месте, его `C2070..C2077` идут на J2 и для J6 не используются.
- Конкретные проверки (на выключенном ПК, J6 отсоединён):
  1. `HDMI_PD_1` на Q851.3 / LB805..LB812.1 при включённом ПК должно быть **≈0 В** (N-MOS открыт, gate Q851.1=NV3V3=3.3 В, source Q851.2=GND); 3.3 В там быть не должно — если 3.3 В, проверить тип/цоколёвку Q851 или пробой сток-исток. На J6 pins 1/3/4/6/7/9/10/12 с подключённым монитором ожидается ~2.8–3.1 В (50 Ω терминация монитора к 3.3 В + 510 Ω к GND); без монитора ~0 В.
  2. Прозвонка `J6 pin` ↔ `R162x.2`: < 1 Ω; `R162x.1` ↔ `C208x.2` ↔ `R159x.1`: < 1 Ω; убедиться, что перемычки R1621–R1628 не холодные и не замкнуты между соседними линиями.
  3. `LB80x.1` ↔ `LB80x.2`: < 1 Ω (если ~600 Ω — стоят резисторы вместо бусин, это заблокирует TMDS); `R159x.1` ↔ `R159x.2`: ≈510 Ω.
  4. `C2080..C2087`: ёмкость ~0.1 µF, нет КЗ на GND; проверить качество пайки (особенно pin1 со стороны GPU).
  5. На включённом ПК с подключённым монитором измерить DC на J6 pins 1/3/4/6/7/9/10/12 относительно GND: ожидается ~2.8–3.1 В от терминации монитора (50 Ω к 3.3 В); без монитора ~0 В через 510 Ω pull-down. Если с монитором на всех 0 В — проверить кабель/вход/монитор; если на части 0 — обрыв C208x/LB/R162x по линии.
  6. Механика/кабель: протереть/проверить J6, попробовать заведомо рабочий HDMI-кабель и переключить CMP в HDMI-2 (вход, где сейчас работает Intel), а Intel — в HDMI-1; исключить окисление контактов J6.
- **Низкий режим 1080p60 / 1440p60:** полезен для отделения high-speed/scrambling/SCDC от «нет сигнала вообще», но с v1 он тоже будет чёрным, потому что SOR_PLL4 сломан во всех четырёх диапазонах (включая 0–65 и 65–165 МГц). Поэтому тест 1080p60/1440p60 корректен **после** загрузки v2; если v2 в 1080p60 работает, а 1440p144 нет — копать SCDC/scrambling/600MHz/целостность линий.

### 14.6. Что снять read-only с GPU на живом драйвере (после ребута с v2)
Нужен доступ к BAR0 (существующий путь: `C:\TEST\win_retrain.py` + `WinRing0x64.sys`/`ThrottleStop.sys` из `C:\ProgramData\50HXUnlock\drivers`; временно создаёт/удаляет сервисы — запускать только с GO He). Ключевые регистры:
- `0x610000` PDISP main → ожидается `0xC5700400`; `0x610060` → `0x00000F0F`; `0x610074`/`0x610078` — статус head/display.
- `0x0000E808` (NV_PVTRIM_SYS_SPPLL0_CFG2): биты 22..25 (IFPA..IFPD) должны быть 0; **бит24 (IFPC) = 0** обязателен; если 1 — padlink PLL IFPC в powerdown.
- `0x0000E8D0` — статус/лок DispPLL (в CMP40HX успешный lock читался как `0x10`).
- `0x612508` (route IFPC linkA, `or=2`): low5 = `(link<<4)|(sor_id+1)`; для link A ожидается `0x01..0x04` (какой SOR назначен — видно по значению); `0x612588` — IFPC linkB; `0x612408/0x612608` — IFPA/IFPE linkA.
- Для каждого SOR `id=0..3`, база `SORn = 0x61C000 + id*0x800`; у назначенного SOR прочитать:
  - `SORn+0x000` cap (ожидается `0x0B004B00`);
  - `SORn+0x00C` SOR_PLL0 — для 1440p144 (581.64 МГц, >340 МГц блок) ожидается `0x03050300`;
  - `SORn+0x014` SOR_PLL2 — `0x00020000`;
  - `SORn+0x1B8` **SOR_PLL4** — с v2 ожидается `0x38000500` (бит27=1); с v1 там будет `0x00380500` (бит27=0) — прямое подтверждение диагноза;
  - `SORn+0x130` PADCTL: `(val & 0xF000) == 0x2000` (TX_PU=2);
  - `SORn+0x138` analog subA: поле data `0x442` (маска `0xFFFFF00C`);
  - `SORn+0x5BC` SCDC/scrambling control (`0x61c5bc + id*0x800`): для >340 МГц ожидается low2 = `0x3` (scrambling + high-speed);
  - `0x6F00C0 + head*0x400`/`0x6F00CC + head*0x400` — GCP/HDMI control для активного head.
- Также снять `0x616000 + head*0x800` блок (head/RG/VPLL) и QDC pixel clock/scanline для подтверждения, что head синхронно выдаёт 581.64 МГц. NVIDIA ETW (`{10de00f0-50fe-4d0e-a83d-bae3f58c94aa}`) — по желанию, для проверки SCDC/scrambling и HPD-событий.

### 14.7. Следующий шаг (только по GO He)
1. **Загрузить v2 override** (ключи Stage A2 оставить как есть): `C:\Users\user\AppData\Local\Temp\opencode\vixloader\vbios-loader.exe load "C:\Users\user\Documents\CMP_50_HX\cmp50hx_vbios_override_v2.bin" --gpu 0` → полный reboot.
2. Проверить: `vbios-loader verify --gpu 0` (`override-active`, SHA `bfc04dd4…fdab`), Device Manager OK, `nvidia-smi Display Active=Enabled`, затем J6 HDMI — ожидается появление изображения на 1440p144 (или хотя бы на 1080p60/1440p60).
3. Если изображения всё ещё нет: read-only снять регистры §14.6 (подтвердить `SOR_PLL4=0x38000500`, `0xE808 bit24=0`, route/SOR, SCDC) и выполнить прозвонки §14.5; отдельно переключить NVIDIA на 1920x1080@60 и проверить наличие сигнала (низкий режим без scrambling).
4. Rollback v2: `vbios-loader.exe unload --gpu 0` либо `rollback_vbios_override_test.ps1 -Execute` + reboot.

### 14.8. Что изменено в этом шаге
- Реестр, драйвер, SPI и железо **не менялись**.
- Созданы: `patch_vbios_cmp50hx_v2.py`, `cmp50hx_vbios_override_v2.bin` (не применён), обновлён отчёт (раздел 14).

---

## 15. Холодный старт с v2: разбор регистров (28.12.2026, 01:00) и главный новый подозреваемый — отсутствует UEFI Step 5B (DispPLL/UPHY)

### 15.1. Что реально показывают регистры из `win_pdisp_v2_read_log.txt`
- **`0xE808 = 0x90000000`**: биты 22..25 (`(padlink-10)&31` для IFPA..IFPD) все **0** → Padlink PLL **не в powerdown**. Ключ `RMDisableOptimalPowerForPadlinkPll=1` сработал; биты 31/28 — посторонние поля/страпы, к powerdown не относятся. Это НЕ причина отсутствия сигнала.
- **`0xE8D0 = 0x00000001`**: бит 4 (`0x10`) = **0**. По CMP40HX `docs/02` именно бит 4 — лок DispPLL; 7-gate UEFI поллит `0xE8D0` до `(val & 0x10)==0x10` и получает `0x10`. Значит **DispPLL не залочен** (бит 0 = 1 — какой-то другой статус/канал).
- **`ROUTE_IFPC_A 0x612508 = 0x00000801`**: low5 = `1` = `(link=0 << 4) | (sor_id+1=1)` → **IFPC link A назначен на SOR0** (link A). **`ROUTE_IFPC_B 0x612588 = 0x01000800`**: low5 = `0` → link B ни на какой SOR не роутится (биты 0x01000800 — не route-поле). Роутинг IFPC→SOR0 корректный.
- **Почему SOR0..3 прочитались «мусором/ASCII»**: баг скрипта `win_pdisp_v2_read.py`, а не GPU. В цикле SOR он вызвал `w.ts_read(th, base + rel)`, где `base = 0x61C000 + sid*0x800`, **забыв прибавить `bar0` (0xf6000000)**. То есть читалась физическая память по адресу `0x61C000` (RAM), откуда и ASCII `"hbin"`, `"C:"`, `"Program Files"`, `"00-C-...` и т.д. Валидный лог `win_pdisp_active_read_log.txt` (00:44, там `bar0 + off` был) даёт нормальные SOR: `SOR0 CAP=0x0B004B00`, `SOR0+0x0C=0x050503F0`, `SOR1+0x0C=0x05050000`, `SOR1+0x14=0x00020000` и т.д. — SOR-блок жив.
- **Чего не хватало в валидном логе 00:44**: не читались `SOR0+0x1B8` (SOR_PLL4), `SOR0+0x5BC` (HDMI2_CTRL/SCDC), `SOR0+0x130/0x138`, `0xE8C0`, `0x640000..`, UPHY-регистры.

### 15.2. v2-байты SOR_PLL4 проверены — но нужно подтвердить, что RM/GSP их реально пишет
- В `cmp50hx_vbios_override_v2.bin` (SHA `bfc04dd4…fdab`) все 4 TMDS PLL-блока теперь байт-в-байт как FE:
  - `0x52E4`: SOR_PLL4 data `00 05 00 58` (`0x58000500`);
  - `0x5317`: `00 05 00 48` (`0x48000500`);
  - `0x534A`: `00 05 00 38` (`0x38000500`);
  - `0x537D`: `00 05 00 38` (`0x38000500`);
  - `0x5258`: max TMDS `60 ea` = 600.00 МГц.
- После корректного чтения `SOR0+0x1B8`:
  - если там `0x58000500` (720x480, диапазон 0–65 МГц) или `0x38000500` (1440p144, >340 МГц) — драйвер/GSP скрипт применяет, v2 дошёл до железа; тогда причина чёрного экрана почти наверняка в неинициализированном `DispPLL/UPHY` (см. §15.3) или аппаратуре;
  - если там `0x00000500` / `0x00580500` / иное — GSP-RM не исполняет TMDS-скрипт из override (или пишет своими значениями); тогда нужен VBIOS v3/другой путь (RM-таблицы/GTF), а не слепой патч.

### 15.3. Главный новый подозреваемый: HS48 не выполняет UEFI Step 5B (DispPLL + SW_SYS_CAP mirror + 66-step UPHY calibration)
- Исходник `efi-unlock-hs48\unlock50x_v1.c` **не содержит** ни одного из:
  - `0xE5C8=1`, `0xE2E0=0xFFFFFFFF`, `0xE2E4=0xFFFFFFFF`, `0x118FBC=0`;
  - `FUSE_OPT_SEC_UPHY_WR_SECURE (0x211A4)` clear/restore;
  - DispPLL init (`0x137270`, `0x137180`, `0xE9C0..CC`, `0xE900..0C`, `0xEBC4`, `0xE940..4C`, `0xE9A0`, `0xEAC4`, `0xEAC0`, `0xEB80..98`, `0xE8C0`) и poll `0xE8D0 & 0x10`;
  - mirror `0x610060/64/68/70` → `0x640000/04/08/0C`, SOR/HEAD/WIN caps → `0x640144/0x640680/0x640784`;
  - release VGA claim `0x6254E8` bit0;
  - 66-step UPHY calibration (`0x61171C` low7=0x7F, `0x611750` bit29=1, 66 words, bit30=1 commit, `0x611744` PLM, `0x611758` status).
- HS48 делает только: очистку display fuse shadow (`0x2137C=0`, `0x21804=0`) + `PMC_ENABLE` bit30 wake (`0xE808` bits22..25=0) + `PDISP_ALIVE`. Этого достаточно для `PDISP 0xC5700400`, `SOR CAP=0x0B004B00`, но **не для физического выхода**.
- CMP40HX `docs/02` прямо пишет: Windows `nvlddmkm.sys` **не переписывает 66-шаговую UPHY-калибровку**, её надо делать в UEFI; их 7-gate (включая Step 5B) применялся во всех успешных Boot 30–41 (J5 HDMI и J1 DP). Наш `0xE8D0=0x1` (lock bit4=0) — прямое подтверждение, что Step 5B на этой загрузке не выполнен.
- Важно: значения Step 5B в CMP40HX-патче — от TU106 RTX 2070. Для CMP 50HX (TU102) нужно извлечь **TU102-версию DEVINIT display-подпрограмм** из `2080tiFoundersEdition.rom` / `2080tiEvga.rom` (BIT 'I' init table, condition `0x4f` / FUSE_STATUS_OPT_DISPLAY), а не слепо копировать TU106 UPHY 66-word sequence. Опасные регистры `0xE1B8`, `0xE288`, `0x132A00`, `0x610800` не трогать.

### 15.4. Исправление по Q851/HDMI_PD_1 (проверено по топологии)
- Ранее в §14.5 ошибочно указано, что Q851 — P-MOS и на `HDMI_PD_1` должно быть 3.3 В. **Правильно:** Q851 — N-MOS (2N7002/SOT323: pin1=Gate, pin2=Source, pin3=Drain), pin1=`NV3V3` (3.3 В, gate), pin2=`GND` (source), pin3=`HDMI_PD_1` (drain). При наличии NV3V3 N-MOS открыт → **`HDMI_PD_1` ≈ 0 В (GND)**.
- `R1591..R1598` (499/510 Ω) + `LB805..LB812` — это **pull-down цепочки к GND**, а не pull-up к 3.3 В. Поэтому на `HDMI_PD_1`/Q851.3 должно быть ~0 В, а не 3.3 В; если там 3.3 В — проверить тип/цоколёвку Q851 или пробой.
- С подключённым монитором на J6 pins 1/3/4/6/7/9/10/12 ожидается ~2.8–3.1 В (50 Ω терминация HDMI-приёмника к 3.3 В + 510 Ω к GND); без монитора — ~0 В. Проверять: Q851.1=3.3 В, Q851.3≈0 В; J6 pin ↔ R162x.2 <1 Ω; R162x.1 ↔ C208x.2 ↔ R159x.1 <1 Ω; R159x.1↔.2 ≈510 Ω; LB80x.1↔.2 <1 Ω (DCR бусины, не 600 Ω резистор); C208x ~0.1 µF без КЗ; кабель/вход HDMI-2/чистка J6.
- `Q841/R1520/R1546` — только `IFPC_AUX`, к TMDS не относятся.

### 15.5. Точный следующий шаг (без изменений реестра/железа)
1. Запустить (по GO He, read-only, временно поднимает WinRing0/ThrottleStop и удаляет их) исправленный скрипт: `C:\TEST\win_pdisp_v2_read_fixed.py` → лог `C:\TEST\win_pdisp_v2_read_fixed_log.txt`. В нём исправлен `bar0 + base + rel` и добавлены:
   - `SOR0..3` `PLL4 (+0x1B8)`, `PLL0 (+0x0C)`, `PLL2 (+0x14)`, `PADCTL +0x130/0x1B0`, `SUB_A +0x138`, `HDMI2_CTRL +0x5BC`, полный дамп SOR0 `0x000..0x23C`;
   - `0xE8C0`, `0xE8D0`, `0xE5C8`, `0xE2E0`, `0xE2E4`, `0x118FBC`, `0x211A4`;
   - `0x640000..0x64000C` (SW_SYS_CAP mirror vs `0x610060/64`), `0x6254E8`;
   - `0x61171C/744/748/750/754/758` (UPHY calib state), route regs 0x612308.., `CLK_SOR0..3`, GCP head0..3.
2. По результату:
   - если `0x640000` ≠ `0x610060` / `0x61171C` не `0x7F` / `0xE8D0 bit4=0` → Step 5B точно не выполнялся; строим **HS49** (или отдельный UEFI pre-boot шаг) с DispPLL init + SW_SYS_CAP mirrors + UPHY calibration **на TU102-значениях из FE/EVGA DEVINIT**, с сохранением HS48 как fallback; после включения проверить `E8D0=0x10`, `0x61171C & 0x7F == 0x7F`, затем Windows.
   - если `SOR0+0x1B8` не равен `0x58000500`/`0x38000500` → RM/GSP не применяет v2 TMDS script; тогда исследовать, какие SOR_PLL4/SOR_PLL0 значения реально пишет GSP 620.85.01 (ETW/сравнение с Linux nouveau на том же VBIOS), и только после этого делать v3.
   - если `SOR0+0x1B8` корректен и SCDC/route корректны, а Step 5B уже стоит — переходить к аппаратным прозвонкам §15.4 и тесту 1080p60/720x480 с осциллографом/частотомером на J6 clock pair (TXC± J6.10/12).
3. Файлы: создан только `C:\TEST\win_pdisp_v2_read_fixed.py` (не запускался); реестр, драйвер, SPI, железо не менялись; отчёт обновлён (раздел 15 + исправление §14.5).

---

## 16. Разбор корректного read-only лога v2 (28.12.2026, 01:00): v2 применён, SOR1 активен, DispPLL не залочен; HS49 собран

### 16.1. Регистры: что реально происходит
- **SOR0/2/3 — idle/safe**: `PWR=0x10000001` (bit28 MODE=SAFE, bit0=PU), `TEST=0x00800000` (owner=none, opmode=sleep), `PADCTL130=0`, `PADCTL1B0=0`, `PADCTL1B8=0x00000500`. Одинаковые значения — это не активные SOR, а reset/idle-состояние.
- **SOR1 — единственный активный SOR**:
  - `PWR=0x00000001` (MODE=NORMAL, bit0=PU);
  - `TEST=0x00800600` → `OWNER_MASK` bits13:10 = 1 (HEAD0), `ACT_HEAD_OPMODE` bits9:8 = 2 (AWAKE);
  - `CLK_SOR1=0x00AB0040` (MODE=NORMAL, бит6) vs `0x00180080` (SAFE) у SOR0/2/3;
  - `SOR1+0x00C=0x05050000`, `+0x014=0x00020000`, `+0x1B8=0xD8000500`, `+0x130=0x00402600`, `+0x1B0=0x00C02600`.
- **v2 TMDS-скрипт применился именно к SOR1** (720x480@60 → блок 0–65 МГц):
  - v2 block0: SOR_PLL0=`0x05050000` → SOR1+0x0C=`0x05050000` (точное совпадение);
  - v2 block0: SOR_PLL2=`0x00020000` → SOR1+0x14=`0x00020000` (точное совпадение);
  - v2 block0: SOR_PLL4=`0x58000500` → SOR1+0x1B8=`0xD8000500` = `0x58000500 | 0x80000000` (биты 30,28,27 присутствуют; **bit27 PLL enable = 1**; bit31 добавил драйвер);
  - `PADCTL130/1B0`: TX_PU bits15:12 = 2 (`0x2000`), как в v2/FE.
  - Вывод: **v2 не просто корректен по байтам, он реально исполнен GSP/RM на SOR1**. `SOR0+1B8=0x500` — это не «не применилось», а неактивный SOR0.
- **`ROUTE_IFPC_A 0x612508=0x00000801`**: поле FRONTEND bits3:0 = 1; по факту железа этот код соответствует активному блоку **SOR1 (0x61C800)** — драйвер сам пишет и route, и SOR1, они согласованы. `ROUTE_IFPC_B=0x01000800` low5=0 → link B не используется. Маппинг SOR/head/pad исправен (SOR1 owner HEAD0, IFPC link A).
- **`0xE808=0x90000000`**: биты 22..25 = 0 → Padlink PLL не в powerdown (норм).
- **`0xE8C0=0x00000010`** (бит4=1: DispPLL включён), но **`0xE8D0=0x00000001`** (бит4=0): **DispPLL не залочен**. `0x137270=0x01100002` — не соответствует значениям TU102 DEVINIT (`0x8710000E` у FE/EVGA; `0x86100004` у стокового CMP 50HX ROM).
- **Прочие registers**:
  - `SW_SYS_CAP 0x640000=0x00000F0F`, `0x640004=0xFF`, `VGA_CLAIM 0x6254E8=0` — Windows-драйвер (или часть init) их уже выставил;
  - `UPHY_CTL 0x61171C=0x7F`, `UPHY_SEC_PLM 0x611744=0x8F`, `UPHY_SEC_DATA 0x611750=0`, `UPHY_CFG_STATUS 0x611758=0` — 66-шаговая UPHY-калибровка не записана (или не завершена), `FUSE_OPT_SEC_UPHY_WR_SECURE 0x211A4=1`;
  - `E5C8=0`, `E2E0/E2E4=0xFFFF0000`, `118FBC=0x00010000` — **это нормальные значения для TU102 CMP/FE VBIOS init** (в CMP/FE ROM скрипты пишут именно `E2E0/E2E4=0xffff0000`, `118FB8=0`, `118FBC=0x10000`, `E5C8=0`); не путать с TU106 CMP40HX-рецептом (`E5C8=1`, `E2E0/E2E4=0xFFFFFFFF`, `118FBC=0`).
- **Итог**: цифровой/аналоговый SOR1-путь настроен (PLL4 bit27=1, PADCTL TX_PU=2, PWR normal, HEAD0 owner, SOR1 PLL0/PLL2, GCP H0 ctrl=1/subpack=0x10, SCDC low2=0 для 27 МГц), но **глобальный DispPLL не залочен (E8D0 bit4=0) и 66-step UPHY calibration не записана**. Это согласуется с тем, что HS48 не выполняет Step 5B, а Windows, по данным CMP40HX, не переписывает UPHY-калибровку.

### 16.2. Что нужно дальше: HS49 UEFI (Step 5B) — уже собран, не развёрнут
- Создан `efi-unlock-hs49` (копия HS48) с функцией `hs49_step5b()`, вызываемой **после TARGET_SHADOWS и до E0_CLOSE** (пока fuse-тени/PLM доступны для записи), с ранним пробуждением `PMC_ENABLE` bit30:
  1. DispPLL init по **TU102 FE/EVGA DEVINIT** значениям: `0x137270=0x8710000E`, `0x137180=(r&0xdffffefc)|0x20000003`, `0xE9C0..CC=0x87100000`, `0xE900..0C=0x20000000`, `0xEBC4=0x87100000`, `0xE940..4C=0x20000000`, `0xE9A0=0x20000000`, `0xEAC4=0x87100001`, `0xEAC0=0x20000000`, `0xEB80 &= ~3`, задержка 5 мкс, `0xEB90=0xF0000000`, `0xEB8C=(r&0xfffff4ff)|0x900`, `0xEB84=0x00012801`, `0xEB98=0x00000608`, `0xEB80=(r&0xffffffee)|0x11`, задержка 64 мкс, `0xEB80 &= ~8`, `0xE8C0=(r&~0x10)|0x10`, poll `0xE8D0 & 0x10` до 50 мс.
  2. Fallback: если FE/EVGA-значения не дали lock, повтор с **CMP 50HX stock VBIOS** значениями (`0x137270=0x86100004`, `0xE9C0..CC=0x86100000`, `0xEBC4=0x86100000`, `0xE9A0=0`, `0xEAC4=0x86100101`, `0xEB98=0`, переустановить `E8C0` bit4 и снова poll).
  3. Зеркала `SW_SYS_CAP/SOR/HEAD/WIN` (`0x610060/64/68/70 → 0x640000/04/08/0C`, SOR caps `→0x640144`, HEAD `0x616140/4C → 0x640680/68C`, WIN `0x630104 → 0x640784`), release `0x6254E8` bit0 (как в CMP40HX 7-gate).
  4. UPHY: временно `0x211A4=0`, `0x61171C=(r&0xffffff80)|0x7F`, `0x61C080/84/C880/C884=0`, `0x611750=(r&0x1fffffff)|0x20000000`, **66 слов TU102 FE==EVGA** (извлечены из ROM, совпадают у FE и EVGA), `0x611750=(r&0x1fffffff)|0x40000000`, лог статусов, восстановить `0x211A4`.
  5. В лог `\50hx_log.txt` пишутся строки `[HS49] STEP5B enter ...`, `[HS49] DISPLL first ...`, `[HS49] DISPLL retry ...` (если нужен), `[HS49] UPHY ...`, `[HS49] STEP5B done ...`.
- Собран EFI: `C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs49\50HXUNLK_HS49.EFI` — `1,727,877 B`, SHA256 `D29175BC55FB3A7B930F784195A9AA67F79102F4EA549827B9052CC2AFDE1013`; строки `[HS49]` в бинарнике подтверждены. HS48 не перезаписан, ESP не тронут.
- Подготовлен (не запускался) `deploy_hs49_only.ps1` (dry-run по умолчанию, требует `-Execute`): архивирует `S:\50hx_log.txt`, бэкапит текущий `S:\EFI\50HX\50HXUNLK.EFI` в `C:\TEST\esp_backups`, копирует HS49, проверяет SHA, dismount; без reboot.

### 16.3. План следующего шага (только после GO He)
1. Развернуть HS49: `powershell -NoProfile -ExecutionPolicy Bypass -File "...\deploy_hs49_only.ps1" -Execute`, затем полный reboot с обычным входом через BootNext/HS49.
2. Считать `S:\50hx_log.txt`: проверить `[HS49] DISPLL first ... lock=1` и `[HS49] UPHY ...`, `[HS49] STEP5B done`.
3. После Windows: read-only снять `win_pdisp_v2_read_fixed.py` (лог) — ожидается `0xE8D0 bit4=1` (0x10), `0x137270=0x8710000E` или `0x86100004`, `0x611750/611758` не нулевые/статус калибровки, `SOR1` по-прежнему активен; проверить J6 HDMI (сначала 720x480/1080p60, затем 1440p144).
4. Если после HS49 `E8D0` всё ещё bit4=0: проверить, не блокирует ли запись `0x211A4` (в логе `post_clear`), и при необходимости перенести Step 5B ещё раньше (до restore security shadows) или открыть PLM; также проверить `0x137270` оба варианта.
5. Аппаратные проверки параллельно (по §15.4, с исправленной полярностью Q851: `HDMI_PD_1≈0 В`, на J6 с монитором ~2.8–3.1 В; прозвонка C208x/LB/R162x/J6).
6. Откат: вернуть бэкап `C:\TEST\esp_backups\50HXUNLK.before_hs49_*.efi` на `S:\EFI\50HX\50HXUNLK.EFI` (или HS48), ребут.

### 16.4. VBIOS v3?
- По текущим регистрам **VBIOS v3 не нужен**: v2 SOR1 PLL0/PLL2/PLL4/PADCTL применены, `SOR_PLL4=0xD8000500` содержит bit27 enable. Проблема не в VBIOS-таблице, а в невыполненном UEFI Step 5B (DispPLL lock/UPHY calibration). Если после HS49 `SOR1 PLL4` изменится/сбросится — тогда вернёмся к v3; пока не патчить.

### 16.5. Файлы, созданные в этом шаге (реестр/железо не менялись)
- `C:\TEST\win_pdisp_v2_read_fixed.py` + `win_pdisp_v2_read_fixed_log.txt` (лог от He).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs49\unlock50x_v1.c` (HS49 source).
- `...\efi-unlock-hs49\50HXUNLK_HS49.EFI` (SHA `D29175…1013`).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\deploy_hs49_only.ps1` (dry-run, не запускался).
- Обновлён этот отчёт (раздел 16).

---

## 17. HS49 загружен: DispPLL лочится в UEFI, но GSP-RM сбрасывает его после старта Windows; HS50 + Windows-replay (28.12.2026, 01:40)

### 17.1. Что показал лог HS49
- `[HS49] STEP5B enter E8C0=00000000 E8D0=00000000 137270=01100000 E808=90000000 211A4=00000001`
- `[HS49] DISPLL first E8C0=00000010 E8D0=00000010 lock=1 iter=1` — **Step 5B в UEFI сработал: DispPLL залочился с первой попытки** на TU102 FE/EVGA значениях.
- `[HS49] UPHY fuse_pre=00000001 post_clear=00000000`, `UPHY CTL=0x7f PLM=0xff PARAM=0x73f DATA=0 CFGCTL=0xa0000000 STATUS=0`, затем `STEP5B done 211A4=1 E8D0=0x10`.
  - `SEC_DATA=0` и `STATUS=0` после commit **не являются ошибкой**: VBIOS FE/EVGA/CMP scripts после записи 66 слов и bit30 тоже не читают эти регистры; `0x611750` — shift/command-регистр, `0x611758` — status (0 = нет pending/error). `0x611744` после восстановления fuse снова `0x8F` (при снятом fuse `0xFF`). UPHY-последовательность в HS49 выполнена корректно.
- После Windows/GSP (`EnableGpuFirmware=1`, GSP 620.85.01):
  - `0xE8C0=0` (HS49 оставлял `0x10`), `0xE8D0=0x1` (bit4=0), `0x137270=0x87100006` (HS49 ставил `0x8710000E`);
  - `UPHY_SEC_PLM 0x611744=0x8F`, `SEC_DATA=0`, `STATUS=0`, `0x211A4=1`;
  - SOR1 при этом остаётся активным и настроенным (`PLL4=0xD8000500`, PADCTL, PWR normal, TEST owner HEAD0).
- Причина: **полный GSP-RM при инициализации заново сбрасывает/переинициализирует display-подсистему** и затирает UEFI-состояние DispPLL (E8C0/E8D0) и UPHY/PMGR. В рабочем рецепте CMP40HX использовался **host-RM**: `EnableGpuFirmware=0` + `RmDisableGspLoad=1`, поэтому их UEFI 7-gate (DispPLL/UPHY) сохранялся до Windows. Мы же в Stage A2 вынужденно остались в GSP-режиме (`EnableGpuFirmware=1`), т.к. в 621.47 host-RM, по статическому анализу, удаляет host `KernelDisplay`.
- Дополнительно HS49 **не записал 4 PMGR safe-регистра**, которые есть в TU102 FE/EVGA DEVINIT (и в CMP40HX 7-gate):
  - FE/EVGA: `0xE5C8=1`, `0x118FB8=0`, `0x118FBC=0` (и `E2E0=E2E4=0xFFFF0000`);
  - стоковый CMP ROM: `0xE5C8=0`, `0x118FB8=0`, `0x118FBC=0x00010000` (то есть mining DEVINIT их урезал).
  - В Windows после HS49 как раз наблюдались урезанные CMP-значения (`E5C8=0`, `118FBC=0x10000`). Это реальный пропуск HS49.

### 17.2. HS50 UEFI собран (не развёрнут)
- Каталог: `C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs50\`
- EFI: `50HXUNLK_HS50.EFI`, `1,728,389 B`, SHA256 `1A0FB9A030B94E25FB394A1C98B152EA3114AFABD2FD314045A16B337B45EBB6`.
- Отличия от HS49:
  1. перед PDISP pulse пишутся TU102 FE/EVGA PMGR-значения: `0xE5C8=1`, `0xE2E0=0xFFFF0000`, `0xE2E4=0xFFFF0000`, `0x118FB8=0`, `0x118FBC=0`, затем Stall 500 мкс и лог `[HS49] PMGR ...`;
  2. **явный PDISP pulse 0→1**: `PMC_ENABLE &= ~bit30` → 1 мс → `|= bit30` → 2 мс, лог `[HS49] PMC_PULSE`;
  3. остальное как HS49: DispPLL TU102 FE/EVGA init + poll E8D0 bit4 + fallback CMP-значений, mirrors/claim, UPHY 66-step с `0x211A4` clear/restore.
- Подготовлен `deploy_hs50_only.ps1` (dry-run уже проверен, требует `-Execute`, бэкапит ESP EFI/лог, без reboot). **Не разворачивался.**

### 17.3. Вариант: выполнить Step 5B из Windows после загрузки GSP (offline-скрипт готов)
- Скрипт: `C:\TEST\win_step5b_replay.py` (dry-run по умолчанию; запись только с `--execute`; лог `C:\TEST\win_step5b_replay_log.txt`; снапшоты `win_step5b_replay_snapshot_before/after.json`).
- Логика: read-only снапшот → проверка sentinel’ов → запись PMGR safe regs (`E5C8=1`, `E2E0=E2E4=0xFFFF0000`, `118FB8=118FBC=0`) → DispPLL TU102 FE/EVGA init + poll `E8D0 & 0x10` (при неудаче fallback CMP-значений) → mirrors/claim → `0x211A4=0` → 66-step UPHY (та же TU102 FE==EVGA последовательность) → readback/снапшот → восстановление `0x211A4` в `finally`. При неудачном lock — best-effort восстановление PMGR/E8C0 из снапшота.
- **Оценка безопасности: экспериментально, средне-высокий риск.** GSP-RM уже владеет дисплеем; запись PMGR/DispPLL/UPHY/fuse из-под работающего драйвера может вызвать гонку с RM, Xid/hang дисплея, Code 43 или BSOD. Восстановление после сбоя — полный reboot (состояние вольтаильное; reboot возвращает GSP-конфигурацию). Ключи `RmDisableGsp=1` и `RmDisableGspLoad=1` НЕ нужны и НЕ должны стоять; должны оставаться текущие Stage A2 ключи (`EnableGpuFirmware=1`, `RMEnableIMP=0`, `RMDisableDispNotifyCfgCmd=1`, `RmDisableDisplayMux=17`, `RMDisableOptimalPowerForPadlinkPll=1`, `RMDisableDispClkDisablement=1`, `RmDispLowPowerFeatures=0`, `RmDispInitLatencyDispclkOptimization=0`, `RMI2cValidatedPortMask=0x3ff`, `RMI2cRevalidateDdcPortWAR=1`).
- **Почему может сработать:** после загрузки GSP больше не трогает DispPLL/UPHY до следующего сброса GPU; Windows/RM, по данным CMP40HX, не переписывает 66-step UPHY, а DispPLL lock можно проверить сразу readback’ом. Если `E8D0` залочится и J6 даст сигнал (хотя бы 720x480/1080p60), это докажет, что единственная проблема — сброс GSP, и тогда можно думать о logon-task/автозапуске replay или о постоянном исправлении (host-RM/driver patch).
- **Почему не постоянное решение:** состояние пропадает после ребута/перезагрузки драйвера/сброса GPU; запуск из Windows в активном драйвере остаётся рискованным; для постоянной работы потребуется либо host-RM с KernelDisplay, либо патч драйвера/GSP, либо UEFI-подход, который GSP не затирает.

### 17.4. Host-RM (без GSP) — безопасное отключение GSP
- Допустимые ключи: `EnableGpuFirmware=0`, `RmDisableGspLoad=1` + текущие RM display-ключи (`RMEnableIMP=0`, `RMDisableDispNotifyCfgCmd=1`, `RmDisableDisplayMux=17`, `RMDisableOptimalPowerForPadlinkPll=1`, ...). **Никогда не ставить `RmDisableGsp=1`** (BSOD 0x3B).
- Это именно режим CMP40HX, в котором UEFI Step 5B (DispPLL/UPHY) не затирается GSP. Но на 621.47 наш статический анализ `gpuCheckEngineWithOrderList` (0x120D7F) показывает, что host `KernelDisplay` проходит только при `[pGpu+0xf89] != 0` (FW-client/GSP); в host-RM ветке он, вероятно, будет удалён из engine-list → без патча драйвера дисплей может не появиться (возможен Code 43/только compute). Это отдельный диагностический Stage B, не первый шаг.

### 17.5. Порядок следующего шага (ничего не меняем без GO He)
1. **HS50**: `deploy_hs50_only.ps1 -Execute` → полный reboot. В логе проверить `[HS49] PMGR ...`, `[HS49] PMC_PULSE`, `[HS49] DISPLL first ... lock=1`, `[HS49] STEP5B done`.
2. После Windows — read-only `win_pdisp_v2_read_fixed.py`: проверить `E5C8=1`, `118FB8=0`, `118FBC=0`, `E8C0/E8D0`, SOR1. Проверить J6 HDMI (720x480/1080p60). Если E8C0/E8D0 снова сброшены и сигнала нет — переходить к п.3.
3. **Windows replay (опционально, только по GO, без нагрузки на GPU, с готовым ребутом):** сначала `python C:\TEST\win_step5b_replay.py` (dry-run), затем `--execute`; проверить лог: `DISPLL first ... lock=1`, `UPHY fuse_pre=1 post_clear=0`, `STEP5B_REPLAY_DONE`. Если lock=1 — проверить J6 HDMI. При зависании/BSOD/нестабильности — полный reboot (безопасный откат).
4. Если и это не даёт изображения / нужно постоянное решение — Stage B host-RM (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`, без `RmDisableGsp=1`) как диагностика; при подтверждении, что host-RM режет KernelDisplay, минимальный патч — либо в host-RM predicate `0x120D7F`/`[pGpu+0xf89]`, либо в GSP/display-init, чтобы не сбрасывал DispPLL/UPHY; это уже бинарный патч драйвера/GSP, применять только осознанно.
5. Аппаратные прозвонки J6/Q851/C208x/LB/R162x остаются в силе (Q851.3≈0 В; J6 с монитором ~2.8–3.1 В).

### 17.6. Файлы, созданные в этом шаге
- `C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs50\unlock50x_v1.c`, `50HXUNLK_HS50.EFI` (SHA `1A0FB9A0…EBB6`).
- `C:\Users\user\Documents\Default Project\cmp50hx_research\deploy_hs50_only.ps1` (dry-run, не запускался).
- `C:\TEST\win_step5b_replay.py` (dry-run по умолчанию, не запускался).
- Обновлён отчёт (раздел 17). Реестр, драйвер, SPI, железо и ESP не менялись.

---

## 18. Изучение первоисточников (cat3399 / Cyridd / Panchovix, 28.12.2026): почему HS50 не сработал и чем это лечится

Клонированы в temp (read-only исследование, ничего не менялось):
- `C:\Users\user\AppData\Local\Temp\opencode\research_repos\cmp40hx-display-unlock` (cat3399, 4 коммита, последний `4312b98`, issues: только #1 «IS It work?» — про отсутствие вывода в BIOS, не про DispPLL; релизов нет).
- `...\research_repos\nvidia-windows-vbios-vix-loader` (Panchovix 0.5.1).
- `...\research_repos\cmpunlocker` (Cyridd/cmpunlocker v3.2.1, куда cat3399-исследование интегрировано по issue #44).

### 18.1. Главное: мы не открывали 4 из 7 PLM-гейтов, поэтому PMGR-запись HS50 не применилась
- В `cmp40hx-display-unlock\poc\uefi\cmpunlocker-v3.0.0-pdisp-7gate.patch` (`GATE_COUNT=7`) и в `cmpunlocker\windows\efi-rust\core\src\fuse.rs` (`DISPLAY_GATES`) список гейтов:
  - `DEBUGCTRL_PLM 0x0210e0` (closed `0xffffff8f`)
  - `XVE_B_PLM 0x088ab4` (closed `0xffffff8f`)
  - `XP3G_PLM0 0x08e1b0` (closed `0xffffff8f`)
  - **`FLOORSWEEP_PLM 0x0210dc`** (closed `0xffffff8f`)
  - **`PMGR_E5C4_PLM 0x00e5c4`** (closed `0xffffffcf`)
  - **`PMGR_E2B0_PLM 0x00e2b0`** (closed `0xffffffcc`)
  - **`PMGR_E2B4_PLM 0x00e2b4`** (closed `0xffffffcf`)
- HS48/HS49/HS50 используют стандартный 4-гейтный payload (`v67_payload.bin` открывает только DEBUGCTRL/FLOORSWEEP/XVE/XP3G), **без PMGR_E5C4/E2B0/E2B4**. В логе HS50 видно прямое доказательство: после записи `0xE5C8=1` читается **`[HS49] PMGR E5C8=00000000`** — запись заблокирована закрытым гейтом. По той же причине `E2E0/E2E4` (гейты E2B0/E2B4) не приняли значения.
- В `cmpunlocker\windows\efi-rust\core\src\fuse.rs` (строки 292-338) показано, как строится 7-гейтный payload: берётся `v67_payload.bin`, блоки гейтов лежат с `0xbc3c` шагом `0x30`; блок = 12 u32 `[0xffffffff,0xcbd,0x10aa,0xcbd,0,0,0,gate.addr,0xcbd,0x1f89,0,0]`, после 7 блоков копируется tail `0xbc3c..0xbcb0`. Блоки в `HS48/blobs/v67_payload.bin` сoffset `0xbc0c` совпадают с Cyridd-форматом (различия самого payload всего 21 байт), поэтому 7-гейтный блок можно вставить в TU102 payload.
- `cmpunlocker\windows\efi-rust\core\src\fuse\display.rs` (строки 307-525) порядок: проверить UPHY fuse → очистить 5 display shadows → снять `0x211a4` и проверить readback → записать PMGR (`E5C8=1`, `E2E0=E2E4=0xFFFFFFFF`, `0x118FBC=0`) → **пульс PDISP 0→1 (1 мс/2 мс)** → Step 5B (DispPLL + poll E8D0 + SW_SYS_CAP mirrors + 66-write UPHY) → восстановить/проверить `0x211A4` → Step 5C GPIO/AUX. Всё это выполняется **внутри `execute_body`, пока все 7 гейтов открыты**; `restore_gates` (canonical closed values) вызывается уже после.

### 18.2. Какой режим GSP/host-RM используют в рабочих рецептах
- **cat3399 / CMP40HX** (`poc/windows/apply_registry_overrides.ps1`, `docs/04`): `EnableGpuFirmware=0`, `RmDisableGspLoad=1`, `RMDisableDispNotifyCfgCmd=1`, `RMEnableIMP=0`, `RmDisableDisplayMux=17`, HDCP offload выкл, `RMDisableOptimalPowerForPadlinkPll=1`, `RMDisableDispClkDisablement=1`, `RmDispLowPowerFeatures=0`, `RmDispInitLatencyDispclkOptimization=0`, `RMI2cValidatedPortMask=0x3FF`, `RMI2cRevalidateDdcPortWAR=1`, `EnableMsHybrid=0`, `AdapterType=1`. **Никакого патча `nvlddmkm.sys`, никаких logon-task/replay, никакого `RmDisableGsp=1`**. Host-RM не перезапускает display-инициализацию GSP, поэтому UEFI-состояние DispPLL/UPHY сохраняется.
- **Cyridd/cmpunlocker v3.2.1** (`windows/tools/40hxcore/display/profile.go`): default V19 profile — те же 13+ ключей с `EnableGpuFirmware=0` + `RmDisableGspLoad=1`; для DEVID-swapped `1F06/1F07` есть опциональный «GSP on»: `EnableGpuFirmware=1`, `RmDisableGspLoad` удаляется (issue #55, #50; драйвер 621.01, GSP 620.67.01). Подтверждено, что **GSP-режим тоже может работать**, если UEFI 7-гейт выполнен полноценно (открыты PMGR-гейты, PMGR-регистры записаны и читаются обратно). Для неперепрошитого `1F0B` дефолт — GSP off.
- **Panchovix loader** (`README.md`): 0.3.2 и старше принудительно ставили `EnableGpuFirmware=0x11` (GSP firmware mode), что вызывало сбросы display-драйвера; 0.4.0+ ничего не форсирует, рабочий default — `EnableGpuFirmware` отсутствует или `0x12` (в этом режиме драйвер сам читает override). Turing 2080 Ti/2070/2060 и Quadro RTX 8000 (621.47, MCDM) работают с override без GSP-принуждения. Наш `EnableGpuFirmware=1` — не дефолт Panchovix и не рецепт cat3399.
- **Вывод по сбросу DispPLL:** GSP-RM действительно сбрасывает display-состояние после UEFI. У cat3399 этого нет из-за host-RM; у Cyridd GSP-on работает, потому что их 7-гейт реально записал PMGR (`E5C8=1`, `E2E0/E2E4=0xFFFFFFFF`, `118FBC=0`) и открыл PMGR-гейты. У нас HS50 не открыл PMGR-гейты → `E5C8=0` → GSP/RM переинициализирует display/PLL.

### 18.3. Отличия TU102 CMP 50HX от TU106 CMP 40HX (важно для HS51)
- FE/EVGA TU102 DEVINIT в тех же местах пишет: `E5C8=1`, `E2E0=0xFFFF0000`, `E2E4=0xFFFF0000`, `118FB8=0`, `118FBC=0`; стоковый CMP 50HX ROM урезан: `E5C8=0`, `118FBC=0x00010000`. CMP40HX/TU106 пишет `E2E0/E2E4=0xFFFFFFFF`; для TU102 корректнее FE/EVGA `0xFFFF0000`.
- `DispPLL` значения: CMP stock `0x137270=0x86100004`, FE/EVGA `0x8710000E`; HS49/50 использовали FE/EVGA значения и получили lock=1 в UEFI. `E8D0=0x10`, `UPHY_SEC_PLM=0xFF` при снятом fuse — корректно; `UPHY_SEC_DATA=0/STATUS=0` не ошибка (VBIOS-скрипты их не читают).

### 18.4. HS51: 7-гейтный payload + PMGR-записи (собран, не развёрнут)
- Каталог: `C:\Users\user\Documents\Default Project\cmp50hx_research\cmp50hx-unlock\efi-unlock-hs51\`
- В `blobs\v67_payload.bin` (копия HS48) вставлены 7 гейт-блоков по формату Cyridd: `[DEBUGCTRL, FLOORSWEEP, XVE_B, XP3G, PMGR_E5C4, PMGR_E2B0, PMGR_E2B4]` (offset `0xbc3c`, stride `0x30`, tail `0xbcb0`); оригинал сохранён как `blobs\v67_payload_4gate_orig.bin`. В `unlock50x_v1.c` добавлены логи `[HS51] GATES_OPEN ...`, `[HS51] GATES_CLOSED ...` и закрытие всех 7 гейтов canonical closed значениями после Step 5B (как `restore_gates` у Cyridd); PMGR-запись `E5C8=1, E2E0/E2E4=0xFFFF0000, 118FB8=118FBC=0` осталась из HS50; пульс PDISP 1мс/2мс; DispPLL/UPHY как HS49.
- Собран EFI: `50HXUNLK_HS51.EFI`, `1,729,413 B`, SHA256 `AEA68A0A9111502EB5D7A27568FB66613CE660F33D4FF5DB5B7176C1321537F8`; в бинарнике подтверждены 7 gate-блоков (E5C4/E2B0/E2B4) и строки `[HS51] GATES_OPEN/CLOSED`.
- Скрипт развёртывания (dry-run, не запускался): `C:\Users\user\Documents\Default Project\cmp50hx_research\deploy_hs51_only.ps1`. Бэкап ESP EFI/лога как у HS50.

### 18.5. Stage C (смена GSP-политики) — скрипт подготовлен, не запускался
`C:\Users\user\Documents\Default Project\cmp50hx_research\apply_stageC_gsp_modes_test.ps1` (dry-run по умолчанию):
- `-Mode Default`: `EnableGpuFirmware=0x12`, удалить `RmDisableGspLoad` (режим Panchovix default; драйвер сам читает override).
- `-Mode HostRM`: `EnableGpuFirmware=0`, `RmDisableGspLoad=1` (рецепт cat3399/Cyridd default V19; host-RM, UEFI Step5B не затирается GSP).
- `-Mode GSP`: `EnableGpuFirmware=1`, удалить `RmDisableGspLoad` (стиль Cyridd GSP-on для swapped ID; сейчас у нас так и есть).
- Всегда сохраняет `vbios` и Stage A2 RM-ключи; никогда не пишет `RmDisableGsp=1`; делает backup `.reg`.
- Прогноз для 621.47: `HostRM` может упереться в удаление host KernelDisplay (`gpuCheckEngineWithOrderList` predicate f89 в host-RM); тогда смотреть `Default 0x12` или GSP-on после HS51. `RmDisableGsp=1` запрещён (BSOD 0x3B).

### 18.6. Внешние обсуждения (GitHub issues)
- `https://github.com/cat3399/cmp40hx-display-unlock/issues/1` — «only has video on motherboard» (BIOS/GOP не выводит; в Windows работает). Других issues/релизов нет.
- `https://github.com/Cyridd/cmpunlocker/issues/44` — cat3399 делится PoC; Cyridd интегрирует display output в v3.2.0 (25.12.2026).
- `https://github.com/Cyridd/cmpunlocker/issues/50` — 7-gate PDISP + DEVID swap 1F07 + NVIDIA 621.01 + **GSP ON** — display работает (DP 2560x1440@165); logon-task там только для PCIe Gen3 `SET_PCIE_SPEED` (P8/DPMS workaround), **не для display/DispPLL**.
- `https://github.com/Cyridd/cmpunlocker/issues/55` — официальный v3.2.0 V19 на 1F07 с GSP off сначала без изображения; после `EnableGpuFirmware=1` + удаления `RmDisableGspLoad` (GSP 620.67.01, 621.01) вывод появился (2560x1440@75, EDID 256B, Gen3). Оговорка: отличалась последовательность подключения монитора; Cyridd добавил V19 GSP-on только для swapped 1F06/1F07, для stock 1F0B default остался GSP off.
- Reddit/TechPowerUp/DTF по «DispPLL resets after Windows / host-RM» поиском не найдено; первоисточники — GitHub issues выше и `cmpunlocker\docs\research\CMP40_DISPLAY_OUTPUT_PROBE.md`.

### 18.7. Точный следующий шаг
1. **HS51** (7 гейтов + PMGR): `deploy_hs51_only.ps1 -Execute` → полный reboot. В `S:\50hx_log.txt` проверить:
   - `[HS51] GATES_OPEN ...` — у E5C4/E2B0/E2B4 и остальных бит4 (`&0x10`) = 1 (open);
   - `[HS49] PMGR E5C8=00000001` (не 0!), `E2E0/E2E4=FFFF0000`, `118FB8/FBC=0`;
   - `[HS49] DISPLL first ... lock=1`, `[HS49] STEP5B done`, `[HS51] GATES_CLOSED ...` (бит4=0).
2. После Windows — `win_pdisp_v2_read_fixed.py`: проверить `E8C0/E8D0` (не сброшены ли снова), `E5C8=1`, `118FBC=0`, SOR1; тест J6 720x480/1080p60. Если GSP всё ещё сбрасывает E8C0/E8D0:
3. **Stage C** по GO: сначала `-Mode Default -Execute` (0x12, без RmDisableGspLoad) → reboot → проверить GPU/Display Active/E8D0/J6. Если не взлетит/Code 43 — `-Mode HostRM -Execute` (0 + RmDisableGspLoad=1) → reboot → проверить, сохраняется ли UEFI DispPLL/UPHY и есть ли KernelDisplay; откат на `-Mode GSP -Execute` или rollback script.
4. Windows replay `C:\TEST\win_step5b_replay.py` оставить как последний диагностический вариант (вольтаильный, рискованный, не постоянный), если HS51 и Stage C не помогут.
5. Аппаратные прозвонки Q851/C208x/LB/R162x/J6 остаются в силе.

### 18.8. Файлы, созданные в этом шаге
- `...\efi-unlock-hs51\unlock50x_v1.c`, `...\efi-unlock-hs51\50HXUNLK_HS51.EFI` (SHA `AEA68A0A…37F8`), `...\blobs\v67_payload.bin` (7-гейт) и `v67_payload_4gate_orig.bin`.
- `...\cmp50hx_research\deploy_hs51_only.ps1` (dry-run, не запускался).
- `...\cmp50hx_research\apply_stageC_gsp_modes_test.ps1` (dry-run, не запускался).
- Обновлён этот отчёт (раздел 18). Реестр, драйвер, SPI, железо и ESP не менялись.

---

## 19. Host-RM патч `nvlddmkm.sys` 621.47 (KernelDisplay / engine check), подписанный тестовый образ и план проверки (28.12.2026, 03:45)

### 19.1. Что произошло после раздела 18 (Stage C)
- `03:08:48` применён Stage C **Default** (`EnableGpuFirmware=0x12`, `RmDisableGspLoad` удалён; backup `C:\TEST\reg_backup_gpu_0003_before_stageC_Default_20261228_030848.reg`), boot `03:10:43` → GPU **Code 43**.
- `03:14:02` применён Stage C **HostRM** (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`; backup `..._HostRM_20261228_031401.reg`), boot `03:15:34` → GPU **Code 43** (`CM_PROB_FAILED_POST_START`).
- `03:23:57` применён откат `-Mode GSP` (`EnableGpuFirmware=1`, `RmDisableGspLoad` удалён; backup `..._GSP_20261228_032357.reg`); после отката **cold boot ещё не было**, поэтому сейчас GPU всё ещё Code 43 — это ожидаемо.
- Вывод: на 621.47 без бинарного патча host-RM (и `0x12`) не поднимает GPU. Следующий шаг — тестовый образ с минимальным патчем движков.

### 19.2. Статический разбор: почему одного `0x120D86` может быть недостаточно
`gpuCheckEngineWithOrderList` (`0x120BA0..0x1210B4`):
- `0x120BD8`: `cmp byte [pGpu+0xF88], al`; `0x120BDE: 74 73` → `je 0x120C53` (host-ветка).
- **Path A** (`F88 != 0`, `0x120BE0..`): `eax=[pGpu+0xDF4]` → `table[eax]` (BSS-таблица `0x1432980`) → `obj+0x4A0` → qword `[obj+0xAF78]` (2 dword); если `table[eax]==0` → log `0x201E`, `return false`.
- **Path B** (`F88 == 0`, `0x120C53..`): `rcx=[pGpu+0x2310]`; если null → log `0x202C`, `return false`; иначе `[rcx+0x6A430]` + dword `+0x52C/+0x530/+0x534` (3 dword). `[pGpu+0x2310]` — engine-объект класса `0x311D4E` (создаётся в `0x121CA0..0x121CB2`).
- Далее `call 0x2D56F0(desc, 3, &mask96)`; `switch(engineType >> 8)`; `KernelDisplay` (`0x55952E`) на `0x120D7F`: `cmp byte [rdi+0xF89], sil; 0x120D86: 0F 95 C0 (setne al)` → `return [pGpu+0xF89] != 0`.
- **Кто удаляет движки:**
  - `0x122D00..0x122E1B` (helper удаления): `0x122D22..0x122D32` — `if (F89==0 && F88==0) skip check → 0x122D4B`; иначе check через `[pGpu+0x150]` (= `0x120BA0`) и при false → `call 0x282F30` (удаление из active-list `[pGpu+0xF50]`/count `[+0xF60]`, `byte [pGpu+0x28E0]=0`); затем перезапись типа движка в массивах `+0xF28/+0xF30/+0xF38/+0xF40` на `0xB33B1500`.
  - `0x127340..0x1276ED` (pdata-фрагменты `0x127340/0x127368/0x127382/0x12747B/0x127490`): часть 1 (`0x127382`) идёт по `[pGpu+0xF28]`/`[pGpu+0xF48]` и вызывает `0x122D00`; часть 2 (`0x127490`) идёт по `[pGpu+0xF18]`/`[pGpu+0xF20]`, сначала ищет RM-объект (`0x123A90`; особые классы `0xB02365`→`+0x2678/+0x120`, `0xF3E155`→`+0x2670/+0x110`), а если объекта нет: `0x127598..0x1275A8` — `if (F89==0 && F88==0) skip check → 0x1275C4 (call 0x282F30)`, иначе `call [pGpu+0x150]` и при false → `0x282F30`.
  - Итог: при `F88=F89=0` stock-драйвер удаляет движок **без вызова** `0x120BA0` — один только патч предиката `0x120D86` в этом случае не сработает.
- **Откуда `F88/F89`:** прямые записи в `pGpu` — только `0x178138C` (`mov [r8+0xF88], r9b`), `0x178146E` (`mov [r8+0xF88], r11b=0`), `0x178148D` (`mov [r8+0xF89], al`) в pGpu-capability init (`0x1780B50…`, вызывается из `0x178A840`, фабрика `0x1780AB0`; дескрипторы `pGpu+0x40`/`pGpu+0x58`, поле `word +0x10`). Это инициализационные capability-байты (соседние флаги), а не обязательно динамический `IS_FW_CLIENT`; пометка в 4.3/17.4 была интерпретацией. Точное значение для TU102 без runtime-дампа не доказано, поэтому патч не зависит от того, равны они 0 или нет.
  - `F89` также переключает host/GSP-подобные ветки в других местах: `0x12121D` (`F89==0` → `[pGpu+0x2430]` + `0x18A230`, иначе `[pGpu+0x2310]+0x6A430`), `0x1276F0` (`F89==0` → `return 0x56`, иначе `[pGpu+0x2310]` + `0x1B9F40`), `0x178431` (per-head callback `[rdx+0x60]` только при `F89!=0`). В этот образ они **не** патчились — watch-list на случай, если host-RM всё равно не поднимется.
- **`gpuFuseSupportsDisplay` / fuse path:**
  - `0x2D86D0`: `rcx=pGpu+0x4510; edx=0; r8d=0; r9d=0x21C04; call 0x12ED00; not al; and al,1` → `true`, если low byte возвращённого значения `== 0`.
  - `0x12ED00`: если `[pGpu+0xA66]!=0` и есть `[pGpu+0x22C0]` → GSP RPC; иначе host-путь (`0x32BED0` / `0x12D9D0` / `0x32C4B0` / `0xEFE70`, fuse `0x21C04`).
  - Слот `[pGpu+0x3A8]` получает `0x2D86D0` безусловно (PAGE `0x17842DB`: `mov [r8+0x3A8], rax`), `kdispStatePreInitLocked` (`0x178B24..0x178B46`) вызывает его и при false возвращает `0x56`. В host-RM fuse читается host-путём через регистры; при HS51 `0x21C04=0` (и host-RM не сбрасывается GSP) — проверка должна пройти. Отдельный патч fuse не нужен; если J6 молчит — сверять `0x21C04` в дампе.

### 19.3. Патч-сет P1–P4 (тестовый образ)
| Сайт | RVA | File offset | Old | New | Смысл |
|---|---:|---:|---|---|---|
| P1 `kerneldisplay_predicate_true` | `0x120D86` | `0x120586` | `0F 95 C0` | `B0 01 90` | `cmp [rdi+0xF89],sil; setne al` → `mov al,1; nop` (класс `0x55952E` всегда true) |
| P2 `force_host_engine_order_path` | `0x120BDE` | `0x1203DE` | `74 73` | `EB 73` | `je 0x120C53` → `jmp 0x120C53` (всегда host-ветка B; при `F88==0` — no-op) |
| P3 `always_call_engine_check_in_remove_helper` | `0x122D32` | `0x122532` | `74 17` | `90 90` | `0x122D00`: убран skip-check при `F89=F88=0` |
| P4 `always_call_engine_check_in_missing_engine_loop` | `0x1275A8` | `0x126DA8` | `74 1A` | `90 90` | `0x127490`-цикл: убран skip-check при `F89=F88=0` |

- Меняется **8 байт кода + 4 байта PE checksum** (11 отличий до подписи), размер файла не меняется (`102 275 488 B`).
- PE checksum: `0x6195F80` → **`0x618BBA1`** (алгоритм сверен с оригиналом: stored == computed).
- Логика: P3/P4 гарантируют вызов check в host-RM (если `F88/F89` уже ненулевые — no-op); P2 форсирует host-путь B (если `F88` уже 0 — no-op); P1 гарантирует `true` для KernelDisplay. Если в host-RM `[pGpu+0x2310]` (класс `0x311D4E`) валиден, остальные движки оцениваются по реальному host engine-order mask из `+0x6A430`.

### 19.4. Инструменты и артефакты
- Патчер: `C:\TEST\patch_nvlddmkm_hostrm.py` (dry-run по умолчанию; `--apply`; `--check PATH`). Проверки: SHA256 источника `6c2465c6…f710`, размер, RVA→file offset по секциям, expected-байты на сайте, PE checksum, аудит diff (только сайты + checksum), readback-парсинг PE.
- Артефакты:
  - `C:\TEST\nvlddmkm_62147_hostrm_patched.sys` (до подписи): `102 275 488 B`, SHA256 `6CC0348DB30800C9441C7F2D476643466456F14AE8A775A92E9EC9536D3EBA26`, checksum `0x618BBA1`.
  - `C:\TEST\nvlddmkm_62147_hostrm_patch_report.json` — JSON-отчёт патчера (сайты, offsets, checksums, hashes).
  - `C:\TEST\nvlddmkm_62147_hostrm_patch_disasm.txt` — дизасм-аудит сайтов после патча.
  - **Подписанный тестовый образ:** `C:\TEST\nvlddmkm_62147_hostrm_patched_signed.sys`, `102 266 784 B`, SHA256 **`FAA455CA59A6E0AEC5130440F0745D778A5A1360EE781567BB9FD78A9CED3C26`**, PE checksum `0x6193EC9` (OK), security dir RVA `0x6187200` size `0x5A0` (signtool заменил старую подпись `0x27A0`), `Get-AuthenticodeSignature` = **Valid**, `signtool verify /pa /v` = Successfully verified; подписант `CN=WormShadow Test Code Signing`, thumbprint `AFA5DDF6BADAD17871DD26561ED074AA0E7EAD65`, срок до `2031-11-16`; без timestamp; подписано `signtool.exe 10.0.26100.0 x64 sign /f worm_test.pfx /p <redacted> /fd SHA256 /v`. `--check` на подписанном файле: все 4 сайта `NEW`, checksum `OK`.
  - `C:\TEST\nvlddmkm_62147_hostrm_signed_info.json` — метаданные подписи/хэши.
- Скрипты (dry-run по умолчанию, без `-Execute` ничего не пишут):
  - `...\cmp50hx_research\install_nvlddmkm_hostrm_test.ps1` (`-Execute`, опц. `-DriverOnly`): требует admin; отказ при Secure Boot ON; сверяет SHA256 образа, thumbprint подписи, `MatchingDeviceId`, версию драйвера, размер `vbios` (328704); делает backup service-key и class 0003 (`C:\TEST\reg_backup_*_before_hostrm_*.reg`); сохраняет `nvlddmkm_hostrm_test_state.json`; копирует подписанный образ в `C:\Windows\Temp\nvlddmkm_62147_hostrm_test.sys`; импортирует `worm_test.cer` в `LocalMachine\Root` и `TrustedPublisher` (если нет); ставит `ImagePath=\??\C:\Windows\Temp\nvlddmkm_62147_hostrm_test.sys` (ExpandString) и `bcdedit testsigning on`; запускает `apply_stageC_gsp_modes_test.ps1 -Mode HostRM -Execute` (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`; `vbios` и RM-ключи сохраняются; `RmDisableGsp` никогда не пишется). Без reboot.
  - `...\cmp50hx_research\rollback_nvlddmkm_hostrm_test.ps1` (`-Execute`, опц. `-KeepTestsigning`, `-RemoveTestCert`): backup reg, `ImagePath` → оригинальный DriverStore-файл, Stage C `-Mode GSP` (`EnableGpuFirmware=1`, `RmDisableGspLoad` удаляется), `testsigning off`, удаление temp-драйвера (best-effort), опционально удаление тест-сертификата. Без reboot.
  - `...\cmp50hx_research\check_nvlddmkm_hostrm_state.ps1` — read-only проверка после загрузки (BCD, ImagePath/хэш/подпись файла, служба, ключи 0003, GPU status/ErrCode, PnP).
  - Dry-run всех трёх скриптов проверен `03:38–03:39`; с `-Execute` ничего не запускалось; state-файл не создавался.

### 19.5. План проверки (только по GO He; каждый шаг обратим)
0. **Сейчас:** реестр в Mode GSP, GPU Code 43 до cold boot; ничего не менять.
1. **HS51 (GO):** `...\deploy_hs51_only.ps1 -Execute` → полный cold boot. В `S:\50hx_log.txt`: `[HS51] GATES_OPEN` (все 7, бит4=1), `[HS49] PMGR E5C8=00000001`, `E2E0/E2E4=FFFF0000`, `118FB8/FBC=0`, `[HS49] DISPLL first ... lock=1`, `STEP5B done`, `[HS51] GATES_CLOSED` (бит4=0). После Windows: read-only `python C:\TEST\win_pdisp_v2_read_fixed.py` → проверить `E5C8=1`, `118FB8/118FBC=0`, `E8C0/E8D0` (GSP может снова сбросить — зафиксировать baseline), SOR1; попробовать J6 (HS51+GSP без патча тоже может дать картинку, как GSP-on у Cyridd).
2. **Установка тестового образа (GO, elevated):** `...\install_nvlddmkm_hostrm_test.ps1 -Execute` → проверить вывод (hash/ImagePath/testsigning/backups) → полный reboot (лучше cold boot).
3. **После загрузки (elevated, read-only):** `...\check_nvlddmkm_hostrm_state.ps1` и `python C:\TEST\win_pdisp_v2_read_fixed.py`. Ожидаем:
   - `testsigning` on; `ImagePath = \??\C:\Windows\Temp\nvlddmkm_62147_hostrm_test.sys`; файл `102 266 784 B`, SHA256 `FAA455CA…3C26`, подпись Valid / `WormShadow Test Code Signing`;
   - GPU `Status OK`, `ConfigManagerErrorCode=0` (нет Code 43); `EnableGpuFirmware=0`, `RmDisableGspLoad=1`, `RmDisableGsp` отсутствует, `vbios=328704 B`;
   - `E5C8=1`, `118FB8=118FBC=0`; **`E8C0/E8D0` не сброшены** (`E8C0=0x10`, `E8D0 & 0x10 != 0`); SOR1 активен (`PLL4=0xD8000500` и т.п.); EDID/HPD J6.
4. **Дисплей:** J6 HDMI — 720x480/1080p60, затем 2K120; J3 DP — 2K245. Проверить Windows display settings / NVIDIA panel и OSD монитора.
5. **Критерий успеха:** GPU без Code 43, `E8D0` сохраняется после Windows, SOR1 активен, J6/J3 дают сигнал. Результат внести в отчёт.

**Если не сработало:**
- **Code 43:** `check_nvlddmkm_hostrm_state.ps1`; откат → reboot. Если и после отката Code 43 — cold boot. Следующая итерация: проверить валидность path B (`[pGpu+0x2310]` / `+0x6A430` в host-RM) и `F89`-гейты `0x1276F0`, `0x178431`; при необходимости — вариант патча, форсирующий `F89/F88` на init (`0x1780B50`) или возвращающий true для известных классов.
- **Code 52 / драйвер не загружен:** проверить `bcdedit` testsigning, наличие cert в `LocalMachine\Root` и `TrustedPublisher`, Secure Boot OFF.
- **BSOD/зависание:** выключить/холодный boot; при необходимости — restore из `C:\TEST\reg_backup_*` или rollback-скрипт.
- **GPU OK, но сигнала нет:** смотреть дамп: если `E8D0=0x10`, а TMDS нет — аппаратный путь J6/Q851; если `E8D0` сброшен — GSP/режим не отключился (проверить `EnableGpuFirmware`, service ImagePath; `RmDisableGsp=1` не использовать).

**Откат в любой момент:** `...\rollback_nvlddmkm_hostrm_test.ps1 -Execute` → полный reboot → `check_nvlddmkm_hostrm_state.ps1` должен показать оригинальный `ImagePath` из DriverStore, `EnableGpuFirmware=1`, отсутствие `RmDisableGspLoad`, `testsigning off`, GPU OK.

### 19.6. Файлы, созданные в этом шаге
- `C:\TEST\patch_nvlddmkm_hostrm.py`, `C:\TEST\nvlddmkm_62147_hostrm_patch_report.json`, `C:\TEST\nvlddmkm_62147_hostrm_patch_disasm.txt`.
- `C:\TEST\nvlddmkm_62147_hostrm_patched.sys`, `C:\TEST\nvlddmkm_62147_hostrm_patched_signed.sys`, `C:\TEST\nvlddmkm_62147_hostrm_signed_info.json`, `C:\TEST\nvlddmkm_62147_hostrm_final_verify.txt` (аудит diff source ↔ patched ↔ signed; в подписанном файле, кроме 8 байт кода и checksum, меняется только размер security directory `0x27A0 → 0x5A0`).
- `...\cmp50hx_research\install_nvlddmkm_hostrm_test.ps1`, `rollback_nvlddmkm_hostrm_test.ps1`, `check_nvlddmkm_hostrm_state.ps1`.
- Обновлён этот отчёт (раздел 19). Реестр, установленный драйвер, ESP, SPI и железо не менялись; `-Execute` нигде не запускался.

---

## 20. Тест V1-образа host-RM: boot loop / BSOD 0x1E, разбор причины, исправленный кандидат V2 и безопасный план (28.12.2026, 04:15)

### 20.1. Что произошло (логи)
- `03:48:47–49` He запустил `install_nvlddmkm_hostrm_test.ps1 -Execute`: V1-образ (`FAA455CA…3C26`) скопирован в `C:\Windows\Temp\nvlddmkm_62147_hostrm_test.sys`, `ImagePath` переключён, `testsigning on`, Stage C HostRM (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`), бэкапы `reg_backup_*_before_hostrm_20261228_034847.reg` и `..._before_stageC_HostRM_20261228_034849.reg`.
- `03:49:30` штатная перезагрузка (EventLog 6006, User32 1074). Далее до `03:54:44` в System/Application **нет записей EventLog** — Windows не доходил до запуска службы журнала; WMI-логи (`Diagtrack-Listener`, `bootstat.dat` и др.) показывают несколько коротких попыток загрузки (`03:50:23`, `03:50:59`, `03:51:00`, `03:52:43`) → boot loop.
- `03:54:45` **Kernel-Power 41** (RecordId `893056`) с данными bugcheck от предыдущего краха:
  - `BugcheckCode = 30 (0x1E)` — **KMODE_EXCEPTION_NOT_HANDLED**;
  - `BugcheckParameter1 = 0xFFFFFFFFC0000005` — STATUS_ACCESS_VIOLATION;
  - `BugcheckParameter2 = 0x0` — адрес исключения (IP = 0);
  - `BugcheckParameter3 = 0x8` — ExceptionInformation[0] = 8 (**execute/DEP violation**);
  - `BugcheckParameter4 = 0x0` — ExceptionInformation[1] = адрес 0.
  - Расшифровка: **прыжок/вызов на адрес 0** (NULL function pointer).
- `03:54:51` boot (6005), `03:55:52` штатное завершение/reboot (6006/1074), `03:56:19` текущая загрузка (He зашёл в Safe Mode и отключил GPU), `04:05:03` выполнен `rollback_nvlddmkm_hostrm_test.ps1 -Execute` (ImagePath → DriverStore, Mode GSP `EnableGpuFirmware=1`, `RmDisableGspLoad` удалён, `testsigning off`, temp удалён; бэкапы `..._before_rollback_20261228_040503.reg`), `04:05:11` GPU включён обратно — **Status OK, ErrCode 0**.
- Дампов нет: `C:\Windows\Minidump` пуст, `MEMORY.DMP` отсутствует, `LiveKernelReports` пуст, WER `ReportArchive/ReportQueue` пусты, события BugCheck 1001 нет. `CrashControl`: `CrashDumpEnabled=3` (small dump), `AutoReboot=1`, `MinidumpDir=C:\WINDOWS\Minidump`, pagefile `C:` 12 ГБ; `WerSvc` Manual/Stopped. Крах произошёл в ранней загрузке до EventLog/дампа; `AutoReboot=1` превратил его в boot loop. Параметры bugcheck всё же сохранены в Kernel-Power 41 (`C:\TEST\hostrm_v1_bootloop_analysis.json`).

### 20.2. Перепроверка V1-патча: байты корректны, ошибка логическая
- Кодирование сайтов V1 корректно (RVA → file offset, границы инструкций, смещения переходов, PE checksum, подпись):
  - `0x120D86` → `0x120586`: `0F 95 C0 → B0 01 90` (3 Б, `mov al,1; nop`);
  - `0x120BDE` → `0x1203DE`: `74 73 → EB 73` (2 Б, цель `0x120C53` та же);
  - `0x122D32` → `0x122532`: `74 17 → 90 90` (2 Б, fallthrough на `0x122D34`);
  - `0x1275A8` → `0x126DA8`: `74 1A → 90 90` (2 Б, fallthrough на `0x1275AA`).
- **Причина краха:** `gpuCheckEngineWithOrderList` (`0x120BA0`) вызывается косвенно через `[pGpu+0x150]` в `0x122D34` (helper `0x122D00`) и `0x1275B0` (цикл `0x127490`).
  - Единственная запись `[pGpu+0x150]` — в pGpu HAL init `0x1781C40`: `0x17823B0 lea rax,[0x120BA0]; 0x17823B7 mov [r8+0x150],rax`, но перед этим `0x17823A5..AE`: `eax=(r9d&0x1f)-2; je 0x17823C4` (r9d = слово второго chip-дескриптора `[pGpu+0x58]+0x10`, маппинг 1→0, 2→1, 3→2 в `0x2CBAF0`).
  - Для дескриптора класса **2** переход `je` пропускает запись → `[pGpu+0x150]` остаётся **NULL**.
  - Тот же класс даёт **F88=0, F89=0** (`0x1780B50`, записи `0x178138C/0x178146E/0x178148D`), поэтому stock-гейты не вызывают NULL-слот (в stock host-RM был Code 43, без BSOD).
  - V1 P3/P4 занулили гейты → `mov rax,[pGpu+0x150]` = 0 → `GuardCFDispatchFunctionPointer` (`0xE83AA8` → `0xD6B930` = `jmp rax`) → прыжок на 0 → execute AV → `0x1E` с параметрами `C0000005 / 0 / 8 / 0`. Всё сходится.
- P1/P2 сами по себе не вызывают NULL; но без P3/P4 check не вызывается (F88=F89=0), а P2 для F88=0 — no-op. Т.е. «только P1 + P3/P4» без инициализации `[pGpu+0x150]` всё равно даст крах.

### 20.3. Исправленный кандидат V2 (офлайн подготовлен, не устанавливался)
- **P0:** RVA `0x17823AE` → file offset `0x17037AE` (секция PAGE): `74 14 → 90 90` — NOP на `je 0x17823C4`, теперь `0x17823B0..B7` всегда пишет `[pGpu+0x150]=0x120BA0` и для класса 2; далее поток идёт на `0x17823C4` и сохраняет весь class-2 ops-setup.
- **V2 = P0 + P1 + P3 + P4** (9 изменённых байт кода + checksum; P2 выброшен как no-op при F88=0). Патчер: `python C:\TEST\patch_nvlddmkm_hostrm.py --variant v2` (dry-run по умолчанию; `--variant v1` воспроизводит старый образ; `--check PATH`).
- Артефакты V2:
  - `C:\TEST\nvlddmkm_62147_hostrm_v2_patched.sys`: `102 275 488 B`, SHA256 `39803644057667A9E2138CDAB9F6D2E0C01547A08A15CE5C957F4B57C5BF457A`, checksum `0x6193746`.
  - `C:\TEST\nvlddmkm_62147_hostrm_v2_patched_signed.sys`: `102 266 784 B`, SHA256 **`39E5E131C707654D29514647AEA96C45A7D19FFCF5B2328B1C9337283610191B`**, checksum `0x618E362` (OK), security dir `0x6187200/0x5A0`, Authenticode **Valid**, `WormShadow Test Code Signing` (thumb `AFA5DDF6…AD65`).
  - `C:\TEST\nvlddmkm_62147_hostrm_v2_patch_report.json`, `..._v2_patch_disasm.txt`, `..._v2_signed_info.json`.
  - `C:\TEST\hostrm_v1_bootloop_analysis_20261228.md` и `C:\TEST\hostrm_v1_bootloop_analysis.json` — разбор краха и таймлайн.
- Скрипты: `install_nvlddmkm_hostrm_test.ps1` теперь по умолчанию берёт **V2** (`39E5E131…191B`), явно **отклоняет V1** (`FAA455CA…3C26`) и при новом деплое после отката архивирует старый state (`nvlddmkm_hostrm_test_state_prev_*.json`), создавая свежий. `rollback_nvlddmkm_hostrm_test.ps1` и `check_nvlddmkm_hostrm_state.ps1` без изменений (dry-run проверены).
- **Остаточные риски V2:** path B читает `[pGpu+0x2310]+0x6A430`; если `[pGpu+0x2310]` в этот момент NULL — check вернёт false для всех движков (лог `0x202C`, без краха) → вероятно снова Code 43. Другие F89-гейты (`0x1276F0`, `0x178431`, `0x12121D`) не патчились. V2 — кандидат, а не гарантия; тестировать только с Safe Mode/откатом под рукой.

### 20.4. Варианты без boot-loop и рекомендуемый порядок
1. **Сначала Windows Step-5B replay (наименьший риск, без замены драйвера/testsigning):**
   - HS51 уже исправил PMGR: дамп `03:07:44` после GSP-загрузки показывает `E5C8=1`, `E2E0/E2E4=0xFFFF0000`, `118FBC=0` (держатся), сбрасывается только DispPLL: `E8C0=0`, `E8D0=1`, `137270=0x87100006`.
   - `C:\TEST\win_step5b_replay.py`: сначала dry-run (read-only снапшот, пишет `win_step5b_replay_snapshot_before.json`), затем по GO `--execute` — повторяет DispPLL TU102 FE/EVGA + mirrors/claim + UPHY 66-step из-под Windows; записи вольтаильные, полный reboot возвращает GSP-состояние. Риск: гонка с GSP-RM → возможен hang дисплея/BSOD без boot loop (после reboot всё возвращается).
   - Проверить `C:\TEST\win_step5b_replay_log.txt`: `DISPLL first ... lock=1`, `UPHY ...`, `STEP5B_REPLAY_DONE`; затем `python C:\TEST\win_pdisp_v2_read_fixed.py` (E8C0/E8D0, SOR1) и J6 HDMI (720x480/1080p60 → 2K120), J3 DP. Если lock=1 и J6 даёт сигнал — доказано, что мешает только сброс GSP; тогда автоматизация replay (logon-task) или постоянный GSP-фикс.
2. **Host-RM V2 (только если нужен постоянный host-RM):** по GO elevated `install_nvlddmkm_hostrm_test.ps1 -Execute` (V2), reboot; после загрузки `check_nvlddmkm_hostrm_state.ps1` + `win_pdisp_v2_read_fixed.py`; ожидать GPU OK/Code 43, E8D0=0x10 сохранён, SOR1 активен, J6/J3. При Code 43 — откат; новые bugcheck-параметры (если BSOD) сначала проверить через Kernel-Power 41 XML. Перед тестом держать под рукой Safe Mode (как в этот раз).
3. **GSP firmware / драйвер:** постоянный фикс сброса DispPLL со стороны GSP-RM требует патча подписанной GSP-прошивки/цепочки загрузки Falcon — отдельный большой реверс, сейчас не рекомендуется. Как промежуточная проверка — статически сравнить 581.94 (`DriverStore\nvaci.inf_amd64_e2d083417d49a962\nvlddmkm.sys`, класс `0x55952e`, предикат `[p+0xe01]` в `0x1081EF`): возможно, там инициализация слота check не пропускается для нашего класса; но это отдельная установка другого драйвера.
- **Не повторять V1**; `RmDisableGsp=1` не использовать; SPI/VBIOS не трогать.

### 20.5. Файлы, созданные в этом шаге
- `C:\TEST\hostrm_v1_bootloop_analysis_20261228.md`, `C:\TEST\hostrm_v1_bootloop_analysis.json`, `C:\TEST\nvlddmkm_62147_hostrm_v2_patch_disasm.txt`, `C:\TEST\nvlddmkm_62147_hostrm_v2_final_verify.txt`.
- `C:\TEST\patch_nvlddmkm_hostrm.py` (обновлён: варианты v1/v2/v3; по умолчанию v2).
- `C:\TEST\nvlddmkm_62147_hostrm_v2_patched.sys`, `C:\TEST\nvlddmkm_62147_hostrm_v2_patched_signed.sys`, `C:\TEST\nvlddmkm_62147_hostrm_v2_patch_report.json`, `C:\TEST\nvlddmkm_62147_hostrm_v2_signed_info.json`.
- `...\cmp50hx_research\install_nvlddmkm_hostrm_test.ps1` (обновлён на V2 + отказ от V1 + архивация state).
- Обновлён этот отчёт (раздел 20). Реестр, установленный драйвер, ESP, SPI и железо не менялись; `-Execute` по V2 не запускался.

---

## 21. Windows Step-5B replay: DispPLL lock держится, но J6 TMDS молчит — разбор регистров и что проверять (28.12.2026, 04:30)

### 21.1. Что показал replay и дамп после переключения на 2560x1440@60
- `04:21:07–08` `win_step5b_replay.py --execute`: `DISPLL first E8C0=00000010 E8D0=00000011 lock=1 iter=0`; UPHY: 66 слов записаны (идентичны UEFI HS49/HS51 — сверено сравнением массивов), commit bit30, `UPHY_CTRL=0x7F`, `CFGCTRL=0xA0000000`, `STATUS=0`; на момент записи `FUSE_UPHY_WR_SECURE 0x211A4=0`, `UPHY_SEC_PLM=0xFF` (в `snapshot_after` до восстановления fuse); после `FUSE_RESTORED 0x211A4=1`, `PLM=0x8F`; `STEP5B_REPLAY_DONE lock=1`.
- После переключения NVIDIA на 2560x1440@60 и переподключения HDMI (`win_pdisp_v2_read_fixed.py`, `04:24:31`):
  - `E8C0=0x10`, `E8D0=0x11` (lock bit4=1 держится!), `137270=0x8710000E`, `E5C8=1`, `E2E0/E2E4=0xFFFF0000`, `118FBC=0`, `211A4=1`;
  - `UPHY_CTL=0x7F`, `PLM=0x8F`, `PARAM=0x73F`, `DATA=0`, `CFGCTRL=0xA0000000`, `STATUS=0`;
  - `ROUTE_IFPC_A(0x612508)=0x801`, `CLK_SOR1=0x00AB0040`;
  - SOR1: `PWR=1`, `TEST=0x00800600` (owner=HEAD0, awake), `PLL0=0x05050000`, `PLL1(+0x10)=0x00000D00`, `PLL2=0x00020000`, `+0x18=0x00245888`, `+0x1C=0x0001C800`, `+0x30=0x00048800`, `+0x34=0x000123E8`, `PADCTL130=0x00402600`, `SUB_A138=0x38002440`, `PADCTL1B0=0x00C02600`, `PLL4=0xB8000500`, `HDMI2_CTRL(SCDC)=0x02140080`;
  - `GCP_CTRL_H0=0x6F00C0=1`, `GCP_SUBPACK_H0=0x6F00CC=0x10`; `PDISP=0xC5700400`.
- Смена режима после replay **перепрограммировала SOR1 через GSP/RM**: `PLL4` сменился с `0xD8000500` (блок 0–65 МГц) на `0xB8000500` (`0x38000500` — блок 165–340 МГц), `+0x18` — с `0x00245AF8` на `0x00245888`, при этом DispPLL остался залочен. Значит, цепочка GSP modeset → SOR1 работает, и проблема не в том, что «SOR1 не обновляется».

### 21.2. Разбор по пунктам: что уже нормально, а что не читалось
| Пункт | Что видно | Вердикт |
|---|---|---|
| DispPLL | `E8D0=0x11` (bit4=1), `E8C0=0x10`, `137270=0x8710000E`, `0xE808=0x90000000` (bits22..25=0) | **OK**, lock держится после mode switch |
| SOR1 PWR/TEST/CLK | `PWR=1` (NORMAL); `TEST=0x00800600` (HEAD0, AWAKE); `CLK_SOR1=0x00AB0040`: поле TMDS speed `(val>>18)&0x1F = 0x0A` (low-speed, <340 МГц; для >340 МГц было бы `0x14`) | **OK** для 1440p60 (~241.7 МГц) |
| SOR1 PLL0/2/4, PADCTL | `PLL0=0x05050000`, `PLL2=0x00020000`, `PLL4=0xB8000500` (=`0x38000500`\|bit31, bit27 enable=1), `PADCTL130=0x00402600` (TX_PU=2), `PADCTL1B0=0x00C02600` — совпадает с v2 TMDS-блоком 2 (165–340 МГц) и FE/EVGA | **OK**, v2-скрипт реально применён к SOR1 |
| `0x61C810/18/30/34` | `PLL1=0x00000D00`, `+18=0x00245888`, `+30=0x00048800`, `+34=0x000123E8`; у idle SOR0/2/3 иные (`0x31000/0x1C800/0x8800/0x123FF`), `+18` менялся при смене режима | Похоже на корректный mode-dependent PLL; **численно сверить не с чем** — локально нет полного BAR0-дампа рабочего 2080Ti/Playbook (только fuse-дампы 2080Ti и VBIOS FE/EVGA). Если дамп есть — сравнить эти 4 регистра + `0x61C938`, `0x61CDBC` |
| SCDC `SOR1+0x5BC` | `0x02140080`: scramble=0, high_speed=0, clock_mode=0, SSCP_START=0x214, SSCP_LENGTH=8 | **Норма для 241.7 МГц**: scrambling/high-speed включаются только при TMDS clock >340 МГц (nouveau `gm200_sor_hdmi_scdc`: `high_speed = khz > 340000`). Для 1440p144 (581 МГц) нужно low2=3, но для 1440p60/720p SCDC — не блокер |
| SOR PWM_DIV/CTL | `0x61C880/0x61C884=0` | Это backlight PWM, **не** TMDS enable; 0 — нормально |
| UPHY 66-step | Последовательность 1:1 с UEFI HS49/HS51; `PLM=0xFF` на момент записи (fuse=0), commit bit30, задержка 1 мс; `DATA=0`, `STATUS=0` — **точно так же, как в UEFI-логе HS49** (`UPHY ... DATA=0 CFGCTRL=a0000000 STATUS=0`) | Readback 0 **не означает, что калибровка не применилась**: `0x611750` — shift/command-регистр, `0x611758=0` = нет pending/error. Программно UPHY сделано то же, что в UEFI; фактическое применение проверяется только работой PHY/измерением |
| `SUB_A138` | `0x38002440`; в v2 TMDS-скрипте `0x4061C138` mask `0xFFFFF00C` data `0x442` | Пометка для сверки с рабочим дампом: низкие биты не равны `0x442`; возможно, RMW-семантика скрипта/драйвера иная или GSP пишет своё значение. PLL0/PLL2/PLL4/PADCTL при этом совпали |
| GCP | `0x6F00C0=1`, `0x6F00CC=0x10` | **OK**: GCP включён (как в nouveau `gv100_sor_hdmi_ctrl`: clear bit0 → `0x6F00CC=0x10` → set bit0) |
| ACR / AVI / VSI | `0x6F0080`, `0x6F0000` (+payload `0x6F0008..0x6F0018`), `0x6F0100` (+payload) **не читались** | **Не проверено** |
| HEAD0 HDMI_CTRL | **`0x6165C0` не читался** | **Главный непроверенный кандидат**: в nouveau `gv100_sor_hdmi_ctrl` именно `0x6165C0` (mask `0x401F007F`) получает `0x40000000` (enable) \\| `max_ac_packet<<16` \\| `rekey`; бит30 — включение HDMI-выхода |
| Route J6 | Старый скрипт читал `0x612508=0x801` и подписал его «ROUTE_IFPC_A» | **См. 21.3 — вероятно, прочитан не тот регистр** |

### 21.3. Главный программный подозреваемый: route J6 прочитан не там
- В nouveau `gm200_sor_route_set` (используется и для TU102): `moff = __ffs(outp->info.or) * 0x100`; запись идёт в `0x612308 + moff` (link A) и `+0x80` (link B), значение low5 = `(link<<4) | (sor_id+1)`, где `sor_id` — номер SOR (SOR1 → `sor_id=1`, код **2**).
- У J6 `DCB[0]`: `conn=0x02011F52` → поле `or=(conn>>24)&0xF = 2` (bit1) → `__ffs(2)=1` → `moff=0x100` → **route J6 = `0x612408` (link A) / `0x612488` (link B)**.
- Старый `win_pdisp_v2_read_fixed.py` читал `0x612508/0x612588` (это `moff=0x200`, т.е. блок or=4) и показывал `0x801` — low5=1, что по этой формуле означает **SOR0 link A** (а SOR0 сейчас в SAFE/idle). В разделах 14.2/15.1/16.1 ранее была арифметическая ошибка (`__ffs(2)` посчитали как 2, а не 1).
- Что проверить: прочитать **`0x612408`** и **`0x612488`**. Ожидается low5=`0x02` (возможно с битом `0x800` → `0x802`) для SOR1 link A. Если там `0`/`0x800`/`0x801` — SOR1 не подключён к паду J6, и это объясняет отсутствие TMDS при всех «активных» регистрах SOR1. Если `0x612408=0x802` — route корректен, а `0x612508=0x801` относится к другому паду/остатку.

### 21.4. Точные register writes для проверки (вольтаильно; только после чтения)
Подготовлены офлайн (не запускались):
- `C:\TEST\win_hdmi_extra_probe.py` — **read-only**: читает все route-блоки `0x612308 + n*0x100` (+0x80) для or=1,2,4,8,16; `0x6165C0/5C4/5C8`; блок HEAD0 (`0x616000..`, `0x616300..`, `0x616528/550/560/568/56C`, line counters `0x616330/334` дважды с паузой 0.2 с); `0x6F0000/08..18/80/C0/CC/100/108..124`; SOR1/UPHY/PMGR ключевые. Лог `win_hdmi_extra_probe_log.txt`, JSON `win_hdmi_extra_probe.json`.
- `C:\TEST\win_hdmi_enable_test.py` — dry-run по умолчанию, `--execute` для записи, `--fix-route` (опционально, default route-reg `0x612408`). Планирует **только**:
  1. `0x6165C0 = (old & ~0x001F007F) | 0x40000000` — если bit30=0 (HDMI enable, max_ac_packet=0, rekey=0; аналог `gv100_sor_hdmi_ctrl`).
  2. `0x6F0080 = 0x82000000` — если не равно (ACR; как в `gv100_sor_hdmi_ctrl`).
  3. GCP (если выключен): `0x6F00C0 &= ~1`; `0x6F00CC = 0x10`; `0x6F00C0 |= 1`.
  4. AVI: если payload `0x6F0008..0x6F0018` не нулевой и `0x6F0000 bit0=0` — `0x6F0000 &= ~1`, затем `|= 1` (re-latch AVI InfoFrame).
  5. Только с `--fix-route`: если `low5(0x612408) != 0x02` → `0x612408 = (old & ~0x1F) | 0x02` (SOR1 link A). **Оговорка:** включать только если чтение подтверждает, что J6 route — именно `0x612408`; если по факту J6 route — `0x612508`, то исправлять надо `0x612508` (заменить low5=1 → 2, т.е. `0x802`), а `0x612408` не трогать.
- SOR PLL/UPHY/PMGR/DispPLL эти скрипты **не пишут**. Любая запись вольтаильна: полный reboot возвращает GSP-состояние.

### 21.5. Пора к аппаратным измерениям (если extra reads покажут enable/route OK)
1. **Частотомер/осциллограф на clock pair J6.10/12 (TXC±):**
   - 720x480@60 → **27.0 МГц**; 1280x720@60 → 74.25 МГц; 1920x1080@60 → 148.5 МГц; 2560x1440@60 → ~**241.7 МГц** (pclk CVT-RB).
   - Мерить в двух точках: со стороны GPU на `C2080/C2081 pin1` (до AC-конденсатора; осторожно, low-cap probe/частотомер, не коротнуть) и на `J6.10/12` (после R1621/R1622/коннектора).
   - Нет клока на GPU-стороне C2080/81 → проблема в PHY/UPHY/HDMI_CTRL/routing; клок есть на GPU-стороне, но нет на J6 → обрыв/холодная пайка C2080/81, R1621/22, J6.10/12 (или замыкание).
2. **DC-режимы (мультиметр):**
   - `Q851.1` (gate) = 3.3 В, `Q851.2` (source) = 0 В, `Q851.3` = `HDMI_PD_1` ≈ **0 В** (N-MOS открыт, pull-down); 3.3 В на drain — подозрение на тип/цоколёвку/пробой Q851.
   - С подключённым монитором на J6 pins 1/3/4/6/7/9/10/12 ожидается ~2.8–3.1 В (50 Ω терминация монитора к 3.3 В + 510 Ω pull-down); без монитора ~0 В. Если с монитором часть линий 0 В — обрыв по соответствующей цепи (C208x/R162x/LB80x/пайка).
3. **Прозвонка (выключено, J6 отсоединён):**
   - `J6.10 ↔ R1621.2`, `J6.12 ↔ R1622.2` < 1 Ω;
   - `R1621.1 ↔ C2080.2 ↔ R1591.1`, `R1622.1 ↔ C2081.2 ↔ R1592.1` < 1 Ω;
   - `R1591/R1592` ≈ 510 Ω; `LB805.1↔LB805.2`, `LB806.1↔LB806.2` < 1 Ω (DCR бусины, не 600 Ω);
   - `C2080/C2081` ≈ 0.1 µF, нет КЗ на GND; проверить, что R1621/R1622 не в обрыве и не замкнуты между собой; пропаять/прозвонить J6.10/12.
4. Если 27 МГц на J6.10/12 есть, но монитор не лочит — проверить data pairs J6.1/3/4/6/7/9 (DC/прозвонка/осциллограф), целостность пайки J6; кабель/вход уже меняли.

### 21.6. Вывод
- По регистрам **цифровая часть почти собрана**: PMGR держится, DispPLL залочен и не сбрасывается, SOR1 в NORMAL/AWAKE с PLL блока 165–340 МГц и TX_PU=2, UPHY-последовательность как в UEFI, GCP включён. SCDC=0 при 241.7 МГц и PWM=0 — не блокеры; UPHY readback=0 — не признак отказа.
- **Не проверены** ключевые регистры: `0x612408/0x612488` (настоящий route J6 or=2), `0x6165C0` (HDMI enable bit30), `0x6F0080` (ACR), `0x6F0000` (AVI enable), `0x6F0100` (VSI), line counters HEAD0. Начать с `win_hdmi_extra_probe.py` (read-only); если route/HDMI_CTRL/AVI выключены — минимальные вольтаильные записи из 21.4 (`win_hdmi_enable_test.py --execute`, при необходимости `--fix-route`).
- Если extra reads показывают `0x6165C0 bit30=1`, `0x612408 low5=0x02`, AVI/ACR включены и raster идёт — программные варианты на уровне SOR/HDMI исчерпаны, переходить к измерениям 21.5 (J6.10/12, C2080/81, R1621/22, LB805/06, Q851/HDMI_PD_1).
- Host-RM V2 пока не трогать; SPI/VBIOS не менять.

### 21.7. Файлы, созданные в этом шаге
- `C:\TEST\win_hdmi_extra_probe.py` (read-only, не запускался).
- `C:\TEST\win_hdmi_enable_test.py` (dry-run по умолчанию, не запускался).
- Обновлён этот отчёт (раздел 21). Система, реестр, драйвер, ESP, SPI и железо не менялись.

---

## 22. Мини-отчёт после подтверждения всех регистров J6 (28.12.2026, 17:00)

- **Подтверждено:** `ROUTE_OR2_A_J6 0x612408=0xF02` (low5=2 → SOR1 link A), SOR1 `PWR=1/TEST=0x00800600`, PLL0/PLL2/PLL4=`0x05050000/0x00020000/0xB8000500`, `PADCTL130=0x00402600`, `PADCTL1B0=0x00C02600`; `HEAD0_HDMI_CTRL 0x6165C0=0x41020038` (bit30=1), AVI/VSI/ACR/GCP включены (`0x6F0000=0x201`, `0x6F0100=0x301`, `0x6F0080=0x82000000`, `0x6F00C0=1`, `0x6F00CC=0x10`), line-счётчики HEAD0 идут, DispPLL lock `E8D0=0x11`.
- **UPHY:** 66 слов и порядок совпадают с FE/EVGA ROM script (legacy 0x2FB00–0x2FD51: DispPLL → `0x61171C=0x7F` → PWM SOR0/1=0 → 66 слов в `0x611750` → commit bit30). `DATA=0/STATUS=0` — как в UEFI HS49; readback 0 не признак отказа. `UPHY_CFG_CTRL=0xA0000000` (PADLINK_F, SWITCH_MODE=DP, OPCODE=0).
- **Новый программный кандидат №1:** в J6 IED-скрипте FE ROM (`0x5767 → 0x50F1 → 0x5B59`) есть `ZM_REG_SEQUENCE 0x4061C040 x16` (16 dword `0x030B0000, 0x020A0000, 0x02080000, 0x02042000, 0x00008000×4, 0x00002000, 0x03002000, 0x030C0000, 0x030A0000, 0x030B8000×4`). Старый probe дампил только SOR0 (`SOR0+0x40..0x7C=0x01008000×16`); **SOR1+0x040..0x07C не читался**. Если там тоже `0x01008000` — TMDS-sequencer/PHY-часть IED-скрипта не применена. `SUB_A138=0x38002440` также равен idle SOR0/2/3 (скрипт пишет `0x38000440`/`0x442`) — проверить вместе.
- **Кандидат №2:** запись `UPHY_CFG_CTRL 0x611754` switch HDMI (`data 0x02000001`, ожидаемо `0xA2000001`) в FE ROM есть только в скрипте idx5 (or=4/linkB), не в J6 idx2; тем не менее `0x611754=0xA0000000` — можно вольтаильно проверить `0xA2000001`.
- **Фьюзы:** display-фьюзы после HS51 нулевые (`0x21C04/0x2137C/0x2124C/0x21418/0x215D8/0x21804/0x21808=0`), `0x212B0 TMDS_CAL_VALID=0` (как у 2080Ti). Отличия CMP от 2080Ti (`0x212A4/0x212FC/0x216F4=0` против 1) — display-SKU aggregate (0x584DC0), не PHY; нового TMDS-disable фьюза не найдено.
- **Плата PG150C03:** J6 TMDS: BL26/BM26 → `C2081/C2080` 0.1µF → `R1622/R1621` 6.04Ω → J6.10/12; после AC-кондёров `R1592/R1591` 499Ω → `LB806/LB805` 600Ω → `HDMI_PD_1` → `Q851.3` (N-MOS, gate=NV3V3, source=GND). `C2070–C2077` идут на альтернативный DP J2, не на J6. **Главный аппаратный кандидат — `R1365` 1kΩ `IFPC_RSET` (G1.BK27→GND)**, внешний bias-резистор PHY IFPC; ранее не проверялся. Аналоги: `R1367` (`IFPAB_RSET`), `R1368` (`IFPEF_RSET`).
- **Следующие шаги:** (1) read-only probe SOR1 `+0x040..0x07C` и полного SOR1-блока + `0x616508/0x6165D8`; (2) вольтаильно: 16 dword в `0x61C840..0x61C87C` (если не совпадают с ROM), `0x611754=(old&0xFCFFFFFF)|0x02000001`, при необходимости `0x61C938=0x38000440`; (3) мультиметр: `R1365=1.00kΩ` BK27↔GND, прозвонка C2080/81, R1621/22, LB805/806, R1591/92, Q851; (4) частотомер/осциллограф на J6.10/12 и C2080/81 pin1 (27 МГц на 720x480; ~241.7 МГц на 1440p60).
- **Файлы:** `...\cmp50hx_research\MINI_REPORT_TMDS.md`; обновлён данный отчёт (раздел 22). Система/реестр/драйвер/ESP/железо не менялись.
