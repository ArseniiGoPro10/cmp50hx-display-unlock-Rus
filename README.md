# CMP 50HX (TU102) — запуск видеовыхода

**Первый публичный вывод изображения с NVIDIA CMP 50HX (TU102, `10de:1e09`).**

**Первый публичный разлок RT-ядер на CMP 50HX (TU102): все 56 RT-ядер (TTU) включены и проверены в DXR и Vulkan ray tracing (HS54).**

[English version](README.en.md)


[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/ArseniiGoPro10/cmp50hx-display-unlock?label=release&color=blue)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock/releases/tag/v1.5-tpc-test-efis)
[![GPU](https://img.shields.io/badge/GPU-CMP%2050HX%20%2F%20TU102-76B900)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)
[![HDMI](https://img.shields.io/badge/HDMI-2560%C3%971440%40144%20Hz-brightgreen)](https://github.com/ArseniiGoPro10/cmp50hx-display-unlock)

## Статус (29.12.2026)

- ✅ **HDMI (J6) уже работает: 2560×1440 @ 144 Гц** на мониторе Titan Army KG277R, вывод идёт с CMP 50HX (TU102), оригинальный SPI VBIOS не тронут.
- ✅ **RT-ядра разблокированы (HS54):** все 56 RT-ядер (TTU) включены через волатильную тень `OPT_SM_TTU_EN` — `0x21168 = 1`. Подтверждено: DXDIAG Feature Level 12_2, Vulkan RT-расширения (`VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_acceleration_structure`, `VK_NV_ray_tracing`) и ray-query стресс-тест: 4,19 млрд лучей за 0,556 с (~7,54 млрд лучей/с), 167,8 млрд лучей за 22,57 с (~7,43 млрд лучей/с), все попадания корректны, GPU 100 %, 49→63 °C, ошибок нет. Также проверено тестом D3D12 DXR (`tools/dxr_probe`): Feature Level 12_2, `RaytracingTier = 20`, RTPSO + `DispatchRays` 2 097 152 000 лучей за 0,4035 с (5,20 млрд лучей/с), все попадания корректны (92→147 Вт, 49,5→55,2 °C). Без записи фьюзов/SPI — волатильно. Поиск по публичным источникам (29.12.2026) не нашёл более раннего подтверждённого разлока RT-ядер на CMP 50HX — до этого публичный разлок RT был только у CMP 40HX (TU106).
- ✅ **Эксперименты по разлоку мёртвых TPC/SM (одноразовые UEFI-зонды на базе HS54, локально):** два из восьми fused-off TPC включены по одному вольтажными тенями фьюзов. **TPC01 (GPC2 TPC5)** — чистый результат: SM 56 → 58, CUDA/DXR/Vulkan без ошибок, 2K DXR визуальный тест 0 пропущенных пикселей, ~+3,7 % скорости. **TPC02 (GPC5 TPC1)** тоже включается (+2 SM) и проходит CUDA/Vulkan, но DXR `TraceRay` детерминированно теряет ~3,9 % лучей (8×8-тайлы, не зависит от частоты 600–1800 МГц). **GPC4 (6 TPC / 12 SM)** недоступен: после снятия теней GPC + PES + TPC статусы обнуляются, но `GR_TOPO`/`RING_ENUM_GPC` остаются на 5 GPC, и загрузка Windows падает с PF FLR. Основной HS54 не изменён (56 SM + RT-ядра); зонды одноразовые и волатильные.
- ✅ **HDMI-звук теперь тоже работает (HS53, динамический BAR-relay; входит в HS54):** Windows видит **NVIDIA High Definition Audio** (PCI `10de:10f7` → кодек `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091`), активный и стандартный эндпоинт — **KG277R (NVIDIA High Definition Audio)**. Также появляются функции USB 3.1 (`10de:1ad6`) и UCSI (`10de:1ad7`).
- 🚧 **В работе: DisplayPort (J3 / DP 1.4)** — детали заказаны / в пути; следующая цель по дисплею **2K 245 Гц** (OC-режим KG277R), для неё нужны разъём J3, DP BOM и bias-резистор IFPE PHY **R1368 (1 кОм, `IFPEF_RSET`)**. J6 HDMI уже даёт рабочий промежуточный вывод 2K 144 Гц (со звуком).

В репозитории описано, как карта без видеовыходов CMP 50HX была заставлена выводить **2560×1440 @ 144 Гц по HDMI** на монитор **Titan Army KG277R**, **без перепрошивки SPI VBIOS и без патча `nvlddmkm.sys`**.

Итоговая рабочая цепочка:

1. **Железо:** полная распайка J6 HDMI (50+ деталей) + отсутствующий bias-резистор PHY **R1365 (1 кОм, `IFPC_RSET`)**:
   - **Разъём:** J6 HDMI.
   - **TMDS:** C2080–C2087 (8× 0,1 мкФ), R1621–R1628 (8× 5,6 Ом по BOM; в тестовой сборке перемычки 0 Ом, работает на 1440p144), R1591–R1598 (8× 510 Ом), LB805–LB812 (8× BLM15AG601SN1D).
   - **Ключи / ESD:** Q851, Q860 (2× 2N7002), Q839, Q840 (2× 2N7002DW), D816, D817 (2× BESD0P2RF-02LRH).
   - **DDC / HPD пассивка:** C2046, C2055 (2× 0,1 мкФ), C2054, C2056 (2× 10 нФ), C2121 (100 пФ), C2114, C2122 (2× 180 пФ), R1582, R1583 (2× 2 кОм), R1589, R1590 (2× 100 кОм), R1566 (10 кОм), R4030 (100 кОм), R1543, R1526 (2× 10 кОм), R1631 (10 кОм), R1644 (10 кОм), R1647, R1648 (2× 100 кОм), R1634 (0 Ом 0603), плюс **R1365 (1 кОм)**.
   - **Уже было на плате:** U825, C2116, C2112, C2108, R1612, Q858, R1641, R1643.
   - **Снято / не ставить:** Q841, R1520, R1546 (конфликт AUX/strap при старте), плюс полный DNP-список ниже.
2. **UEFI:** **HS54** (`uefi/hs54/`) — payload HS53 (7-гейтный PDISP/PMGR/DispPLL/UPHY, `0x8A15C = 0xF` для скрытых PCI-функций TU102 HDA/USB/UCSI, динамический поиск свободного окна и BAR-relay для HDA) плюс волатильный разлок RT-ядер (`0x21168 = 1`).
3. **Драйвер Windows:** программный **override VBIOS** (`vbios` в реестре, 0x50400 байт) + официальные RM-ключи.
4. **Пост-бут фиксация (волатильно):** **Step-5B replay** из Windows и переключение **UPHY в HDMI** одним регистром — полный GSP-RM сбрасывает `0xE8C0/0xE8D0` при каждой загрузке, поэтому их нужно повторять после каждого старта Windows. На тестовом экземпляре это автоматически делают задачи планировщика `50HX Display Auto` (replay + UPHY switch) и `50HX Gen2 Auto` (`win_gen2_kick.py`: Gen2 x16 + SS0/SS1).

> В SPI-флешке по-прежнему **оригинальный VBIOS CMP 50HX**. Ни один фьюз не прожигался. Всё обратимо.

---

## Проверенное железо

| Параметр | Значение |
|---|---|
| GPU | NVIDIA CMP 50HX, TU102, PCI `10de:1e09`, 10 GiB GDDR6 320-бит |
| Активные SM | 56 (28 TPC; 8 TPC / 16 SM дефектные по фьюзам) |
| Плата | на базе PG150 (CMP) |
| Монитор | Titan Army KG277R, 27" 2560×1440, 200 Гц нативно, 245 Гц OC, HDMI 2.0b + DP 1.4 |
| Драйвер | 621.47 / `32.0.16.2147` (с patch device-ID для CMP; display-патчей нет) |
| Результат | **2560×1440 @ 144 Гц по HDMI (J6)** + **HDMI-звук** (KG277R — NVIDIA High Definition Audio); PCIe Gen2 x16 (перетренировывается при логоне задачей `50HX Gen2 Auto`; GPU-Z показывает 2.0, nvidia-smi может показать Current 1 в простое); FP32 ~13,3 TFLOPS (на ~1,86 ГГц; потолок 15,0 TFLOPS на 2,1 ГГц), FP16 Tensor (dense) ~106,8 TFLOPS (теоретически ~120,4 на 2,1 ГГц) |

### Игры: первая короткая проверка (неполный тест)

- **CS2, карта Anubis:** с CMP 50HX, выводящей изображение на KG277R по J6 HDMI (2560×1440 @ 144 Гц), игра выдавала **78–100 fps**, иногда проседая до **55–58 fps**.
- **Сравнение на том же ПК:** на встройке Intel HD 530 (вывод ограничен 60 Гц) CS2 давала **52–60 fps**.
- **Почему это не полный/чистый тест:**
  - только одна карта (Anubis), короткая сессия, без встроенного бенчмарка и без длительной проверки стабильности;
  - фоновая нагрузка во время теста **не** убиралась (работали лишние приложения и процессы);
  - упор в **процессор Intel Core i5-6500 (OEM)** — с более быстрым CPU и/или чистым прогоном CMP 50HX, вероятно, сможет дать больше;
  - замер сделан до включения HDMI-звука (конфигурация только с выводом изображения).
  Это ранний ориентир, а не полноценный игровой тест.

---

## Что нужно установить (полный чек-лист)

Это точный набор деталей и софта для рабочего вывода **J6 HDMI** на CMP 50HX. Остальное на плате не трогаем.

### A. Железо — что добавить/заменить на плате

**Обязательный PHY bias (CMP оставляет пустым):**
- **R1365 — 1,00 кОм 0402** между `IFPC_RSET` (G1.BK27) и GND. **Без R1365 TMDS-выхода не будет вообще.** (Временно использовались два 2 кОм 0402 параллельно = 1,0 кОм.)

**Разъём J6 HDMI и TMDS-тракт:**
- **J6** — HDMI 19-pin SMD разъём.
- **C2080–C2087** — 8× **0,1 мкФ 0402 X7R** (AC-развязка TMDS).
- **R1621–R1628** — 8× **5,6 Ом 0402** (последовательные демпферы; в референсе 6,04 Ом). В тестовой сборке стоят **перемычки 0 Ом**, и они нормально работают на **2560×1440 @ 144 Гц**; 5,6 Ом — номинал из BOM для запаса по целостности сигнала на более высоких TMDS-частотах (опционально, для 1440p144 не требуется).
- **R1591–R1598** — 8× **510 Ом 0402** (pull-down TMDS; в референсе 499 Ом).
- **LB805–LB812** — 8× ферриты **BLM15AG601SN1D 0402** (к шине `HDMI_PD_1`).
- **Q851** — **2N7002** (`702`) SOT-23 N-MOS: G=`NV3V3`, S=`GND`, D=`HDMI_PD_1` (садит цепь 510-омных pull-down на GND).
- **Q860** — **2N7002** (`702`) SOT-23 N-MOS (HPD level shifter).

**DDC / AUX / mode ключи и ESD:**
- **Q839, Q840** — 2× **2N7002DW** (SOT-363/SC-70-6), пара pass/level-shift.
- **D816, D817** — 2× **BESD0P2RF-02LRH** (DFN1006 двунаправленный ESD; **полярности нет, любой стороной**).
- **C2046, C2055** — 2× **0,1 мкФ 0402**.
- **C2054, C2056** — 2× **10 нФ (0,01 мкФ) 0402**.
- **C2121** — 1× **100 пФ 0402**.
- **C2114, C2122** — 2× **180 пФ 0402** (в референсе 220 пФ; 180 пФ подходит).

**Резисторы смещения/подтяжки (всё 0402, если не указано):**
- **R1582, R1583** — 2× **2 кОм** (подтяжки DDC к DDC_5V).
- **R1589, R1590** — 2× **100 кОм** (слабый bias DDC).
- **R1566** — **10 кОм** (подтяжка затворов Q839/Q840 к 12 В; с R4030 делитель).
- **R4030** — **100 кОм** (нижний резистор делителя затворов Q839/Q840).
- **R1543, R1526** — 2× **10 кОм** (bias AUX Q-стороны к 3,3 В).
- **R1631** — **10 кОм** (подтяжка DP_AUX_PROT; стоит в рабочем варианте).
- **R1644** — **10 кОм** (подтяжка GPIO27/HPD к 1V8_AON — **обязательно должна стоять** для HPD).
- **R1647, R1648** — 2× **100 кОм** (обвязка затвора Q860 HPD).
- **R1634** — **0 Ом 0603** (перемычка HPD).

**Уже стоит на плате CMP (повторно не ставить):**
- `U825` (DDC_5V switch), `C2116` 10 мкФ 0805, `C2112` 4,7 мкФ 0603, `C2108` 220 пФ, `R1612` 0 Ом, `Q858`, `R1641`, `R1643`.

**НЕ ставить / снять, если стоят:**
- **Q841 — снять / не ставить.**
- **R1520, R1546 — снять / не ставить.**
  - Почему: `Q841` + `R1631` + `R1543/R1526` тянут AUX/strap-пины `IFPC_AUX/AUX*` GPU вверх на старте; VBIOS тогда не стартует (`GFW=0xBADF5108`, Windows Code 43). Q841 — это AUX-защита DP, для HDMI TMDS не нужна. R1520/R1546 — 100 кОм на тех же AUX-пинах GPU.
- **DNP:** `Q845`, `Q852`, `R1575`, `R1605`, `R1559`, `R1524`, `R1536`, `R1533`, `R1525`, `R1390`, `R4019`, `R1618`, `U819`, `U820`.
- **R1367** (1 кОм, IFPAB_RSET) — для J6 не нужен.
- **R1368** (1 кОм, IFPEF_RSET) — **понадобится позже для J3 DisplayPort**, не для J6 HDMI.

### B. Софт — что установить

1. **UEFI: HS54** (`uefi/hs54/50HXUNLK_HS54.EFI`, SHA256 `2572D90A7340DA973F8147B3DE7C47E9E41A14093231D59057AF952802F05EC9`) — HS53 + волатильный разлок RT-ядер (`0x21168 = 1`)
   - Сделать бэкап существующего `\EFI\50HX\50HXUNLK.EFI` на ESP и положить HS54 туда же как `\EFI\50HX\50HXUNLK.EFI`.
   - Добавить/оставить UEFI boot entry на `\EFI\50HX\50HXUNLK.EFI` и загружаться через него (или выбирать в boot-меню). Он должен отработать до Windows.
   - **Не** переносить compute-разлок SS0/SS1 в EFI; он остаётся в Windows (`win_gen2_kick.py`).

2. **Программный VBIOS override v2** (`vbios/cmp50hx_vbios_override_v2.bin`, 328 704 B, SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`)
   - SPI VBIOS остаётся **оригинальным** — для этого пути SPI не перепрошиваем.
   - Запустить от админа: `powershell -ExecutionPolicy Bypass -File windows\apply_vbios_override_stageA2_test.ps1 -Execute` (поправь `$VbiosPath`/пути под свою папку). Скрипт пишет `vbios` REG_BINARY в ключ класса GPU `0003` и ключи Stage A2 (`EnableGpuFirmware=1`, `RMEnableIMP=0`, `RmDisableDisplayMux=17`, `RMDisableDispNotifyCfgCmd=1`, `RMDisableOptimalPowerForPadlinkPll=1`, `RMDisableDispClkDisablement=1`, `RmDisableHdcp22=1`, `RMI2cValidatedPortMask=0x3FF`, `RMI2cRevalidateDdcPortWAR=1` и т.д.).
   - После применения — один раз холодный старт/полный рестарт.

3. **Windows Step-5B replay** (`windows/win_step5b_replay.py`)
   - Нужен после каждой загрузки Windows: полный GSP-RM сбрасывает `E8C0/E8D0` при инициализации драйвера, скрипт заново лочит DispPLL и прогоняет UPHY-калибровку (волатильно). Запуск от админа: `python C:\TEST\win_step5b_replay.py --execute` (или пусть это делает автозадача).
   - Пути `C:\TEST` и вспомогательные драйверы предполагают раскладку проекта; при необходимости поправь.

4. **Переключатель UPHY HDMI** (`windows/win_uphy_hdmi_switch.py`)
   - Запустить от админа после replay: `python C:\TEST\win_uphy_hdmi_switch.py`.
   - Ставит `0x611754: 0xA0000000 → 0xA2000001` (PADLINK_F switch mode = HDMI).

5. **Связанное: Gen2 + compute-разлок** (`windows/win_gen2_kick.py`)
   - Gen2 x16 + волатильный SS0/SS1 compute-разлок: FP32 ~13,3 TFLOPS и FP16 Tensor dense ~106,8 TFLOPS при ~1,86 ГГц (теоретические потолки на 2,1 ГГц: 15,0 / 120,4 TFLOPS); FP16 на CUDA-ядрах ~26,9 TFLOPS. Дисплей работает и без него, но карта иначе остаётся на Gen1 и с урезанными SM_SPEED_SELECT. На тестовом экземпляре задача `50HX Gen2 Auto` запускает его автоматически при каждом старте Windows.
   - `windows/win_pdisp_v2_read_fixed.py` и `win_hdmi_extra_probe.py` — read-only диагностика.

### Быстрый порядок установки

1. Запаять железо по списку; **убедиться, что Q841 / R1520 / R1546 не стоят**, а **R1365 = 1 кОм стоит**.
2. Развернуть HS54 на ESP; загрузиться через него с монитором на J6 HDMI (изображение + HDMI-звук + RT-ядра).
3. Применить VBIOS override v2 + ключи Stage A2; **холодный старт**.
4. Запустить `win_step5b_replay.py --execute`.
5. Запустить `win_uphy_hdmi_switch.py`.
6. Windows должен увидеть KG277R на NVIDIA-адаптере в режиме **2560×1440 @ 143/144 Гц**; с HS54 также появляется устройство воспроизведения **KG277R (NVIDIA High Definition Audio)** (HDMI-звук) и RT-ядра (DX12 FL 12_2, Vulkan RT).


### Автозадачи после загрузки (используются на тестовом экземпляре)

Поскольку replay/UPHY switch волатильны, на тестовом экземпляре зарегистрированы две задачи планировщика (`AtStartup`, `SYSTEM`, elevated), которые отрабатывают после каждого старта Windows:

| Задача | Скрипт | Что делает |
|---|---|---|
| `50HX Gen2 Auto` | `windows\gen2_auto_start.ps1` → `win_gen2_kick.py` | ждёт `nvlddmkm`/`nvidia-smi`, затем тренирует PCIe в Gen2 x16 и применяет compute-разлок SS0/SS1 |
| `50HX Display Auto` | `windows\display_auto_start.ps1` → `win_step5b_replay.py --execute` + `win_uphy_hdmi_switch.py` | задержка 30 с, ждёт драйвер + 8 с, заново лочит DispPLL / прогоняет UPHY, переключает UPHY в HDMI; лог — `C:\TEST\display_auto_start_log.txt` |

Зарегистрировать (от имени администратора):

```powershell
powershell -ExecutionPolicy Bypass -File windows\register_gen2_task.ps1
powershell -ExecutionPolicy Bypass -File windows\register_display_task.ps1
```

> **Исправление (28.12.2026):** в прошлой ревизии README было написано, что изображение «пережило полное выключение/холодный старт без автозадачи». Это неверно: логи показывают, что тихо отработавшая задача `50HX Display Auto` запустилась 20:47:09–20:47:21 сразу после холодного старта в 20:46 и подняла изображение. Без задач (или ручного replay + UPHY switch) после ребута картинка сама не появляется.

### Известные ограничения

- Windows replay/UPHY switch **волатильны**: ребут/сброс драйвера возвращает GSP-состояние (`E8C0/E8D0`), поэтому картинка после ребута сама **не** появляется. На тестовом экземпляре задача `50HX Display Auto` автоматически повторяет replay + UPHY switch при каждом старте Windows; без задачи запускайте скрипты вручную.
- `R1621–R1628` в тестовой сборке — перемычки 0 Ом, и они **нормально работают на 2560×1440 @ 144 Гц**; 5,6 Ом — номинал из BOM (в референсе 6,04 Ом), замена на них — опциональный запас по целостности сигнала для более высоких TMDS-частот, а не известная проблема.
- **Нет картинки BIOS/POST:** на тестовом экземпляре монитор молчит во время POST/UEFI (нет ни экрана BIOS, ни логотипа загрузки) — первое видимое изображение это **экран входа в Windows**, когда драйвер уже поднялся. То есть вход в BIOS/UEFI и загрузочные меню через J6 HDMI сейчас недоступны.
- **HS (HS51/HS52/HS53/HS54) нужен на каждой загрузке** (проверено 28.12.2026): одноразовый тест в обход HS через UEFI BootNext (загрузка сразу в Windows Boot Manager) **не дал картинки** — без pre-OS цепочки карта не выводит изображение даже в Windows. Следующая загрузка автоматически вернулась к обычному порядку с HS первым (`BootNext` одноразовый).
- J3 DisplayPort (2K 245 Гц) — **в работе**: нужны разъём J3, DP BOM и **R1368 = 1 кОм** (`IFPEF_RSET`); детали заказаны.
- **HDMI-звуку нужен динамический BAR-relay из HS53/HS54:** в стоке GPU однофункциональная (`header type 0x00`); `0x8A15C = 0xF` открывает fn1 HDA `10de:10f7` (плюс USB `10de:1ad6` и UCSI `10de:1ad7`), но окно non-prefetchable памяти root-порта (`F6000000–F6FFFFFF` на тестовой плате, 16 МиБ) полностью занято GPU BAR0, поэтому Windows ставит Code 12 (`CM_PROB_NORMAL_CONFLICT`) для 16-КиБ BAR HDA. HS53 сканирует UEFI memory map и PCI bus 0..31, ищет свободное окно 32 МиБ ниже 4 ГиБ, находит root-порт GPU по номеру secondary bus, переназначает окно root-порта туда, ставит GPU BAR0 = base дыры, HDA BAR0 = `hole + 16 МиБ` (двухпроходная обработка MMAP: первый проход считает занятыми все записи, включая `EfiMemoryMappedIO`, второй — игнорирует MMIO-записи, если дыры не нашлось). На тестовой ASRock H110 Pro BTC+ выбирает `F3000000` (окно `F3000000–F4FFFFFF`, HDA `F4000000`). Предыдущая ревизия HS52 использовала жёстко прописанные `E6000000/E7000000` и работала только на этой плате.
- Проверено на Windows 11 с драйвером 621.47 (32.0.16.2147). Другие версии драйвера могут потребовать проверки.

---

## Планы / будущие задачи

- **Эксперименты по разлоку мёртвых TPC/SM (выполнено 29.12.2026):** см. раздел выше и `logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`. Из 8 fused-off TPC (16 SM): GPC2 TPC5 чистый (+2 SM, 58 SM); GPC5 TPC1 включается (+2 SM), но имеет детерминированный DXR-дефект (~3,9 % пропущенных лучей, не зависит от частоты); GPC4 (6 TPC, 12 SM) недоступен через волатильные тени — `GR_TOPO`/`RING_ENUM_GPC` защёлкнуты на 5 GPC (нужен уровень VBIOS/DevInit/GSP или fuse/глитч). Оба рабочих TPC вместе = 60 SM (+3,8–3,9 % скорости, DXR ~3,9 % промахов). В основной HS54 не вшито.
- **USB-C порт (кандидат на аппаратный мод):** плата PG150 — это полный layout RTX 2080 Ti; в boardview есть футпринт USB-C `CON_USB_024_SMT_RA_F_100X096_B` и цепи `USBC_VBUS`, `USB_CC1/CC2`, `5V_VCONN`, `PS_USBC_*` — просто не распаяно. HS54/HS53 уже открывает `10de:1ad6` (USB 3.1 xHCI) и `10de:1ad7` (UCSI), так что после запайки разъёма и обвязки USB-C может заработать; BOM/осуществимость проверить по boardview при желании.
- **Опционально HDCP / DRM:** в ключах Stage A2 HDCP отключён (`RmDisableHdcp22=1` и т.п.); если убрать — может заработать защищённое воспроизведение в DRM-стримингах (может не сработать, если на CMP нет HDCP-ключей). На игры/HDR иначе не влияет.
- **Опционально PCIe Gen3 / ReBAR** (Gen2 x16 уже работает): в прошлых ревизиях HS тени Gen3 (`0x21250`, `0x2157C`, `0x21580`) уже обнуляли и выставляли Gen3-политику, но линк всё равно тренировался на Gen2 — для дальнейшего Gen3 нужно более глубокое исследование фьюзов/страпов (попытки поймать окно прожига с помощью глитч-стенда на **RP2350A** — провалы NVVDD/PWMVID вокруг release PEX_RST — и прямые попытки прожига/дописывания фьюзов тоже не увенчались успехом).

---

## Почему CMP 50HX по умолчанию без дисплея

На этой карте:

- `NV_FUSE_STATUS_OPT_DISPLAY` (`0x21C04`) при старте читается как `1`; с точки зрения VBIOS дисплейный движок отрезан floorsweep.
- Оригинальный VBIOS CMP — displayless: `DCB count=0`, `Connector count=0`, display GPIO `0xFF`, BIT-указатели на дисплей нулевые.
- Физически GPU — это TU102 с рабочими PDISP/SOR/HEAD. HS48/HS51/HS52/HS53/HS54 очищают волатильные тени фьюзов (`0x21C04/0x21C08/0x2137C/0x21804 → 0`), будят PDISP (`PMC_ENABLE bit30`) и дают `0x610000 = 0xC5700400`.
- Драйверу нужны валидные display-таблицы; они подаются через registry override `vbios`, а не через SPI.

---

## HDMI-звук: как он включён (HS53, динамический relay; входит в HS54)

В стоке CMP 50HX — однофункциональное PCI-устройство (`header type 0x00`), и Windows не видит «NVIDIA High Definition Audio». На кристалле TU102 по-прежнему есть полный шаблон конфига HDA-функции 1 в BAR0 по адресу `0x8a000` (`10de:10f7`, класс `040300`, header `0x80`, subsystem `10de:1554`), а регистр маски HDA/SOR `0x8A15C` читается как `0`.

HS53 (`uefi/hs53/`) делает две вещи прямо перед передачей управления Windows:

1. **Пишет `0x8A15C = 0xF`** — XVE начинает выставлять скрытую многофункциональную раскладку: header fn0 становится `0x80`, **fn1 = HDA `10de:10f7`**, **fn2 = USB 3.1 xHCI `10de:1ad6`**, **fn3 = UCSI `10de:1ad7`**.
2. **Динамически переназначает окно BAR:** non-prefetchable окно root-порта (16 МиБ на тестовой плате) целиком занято GPU BAR0, поэтому Windows даёт 16-КиБ BAR HDA код 12. HS53 читает UEFI memory map и сканирует PCI bus 0..31 (окна мостов + BAR'ы), находит root-порт GPU по совпадению secondary bus с bus GPU, ищет свободное окно 32 МиБ ниже 4 ГиБ (сверху вниз от `0xFA000000` с шагом 16 МиБ) и переставляет: окно root-порта → `[hole, hole+32 МиБ)`, GPU BAR0 → `hole`, HDA fn1 BAR0 → `hole+16 МиБ`, fn1 command = memory space + bus master. Без хардкода адресов и ID платы; двухпроходная обработка memory map (первый проход считает занятыми все записи, включая `EfiMemoryMappedIO`; второй игнорирует MMIO-записи, если дыры не нашлось). На тестовой ASRock H110 Pro BTC+ HS53 выбирает `F3000000` (окно `F3000000–F4FFFFFF`, GPU BAR0 `F3000000`, HDA BAR0 `F4000000`); ранняя HS52 использовала фиксированные `E6000000/E7000000`.

После этого Windows привязывает `PCI\VEN_10DE&DEV_10F7` (Microsoft HDAudBus) и кодек `HDAUDIO\FUNC_01&VEN_10DE&DEV_0091` (**NVIDIA High Definition Audio**); активный/стандартный эндпоинт — **KG277R (NVIDIA High Definition Audio)** (EDID монитора заявляет LPCM 2ch 48 кГц). Для звука не потребовалось ни прошивки SPI, ни правки VBIOS — конфиг HDA находится в кристалле. Доказательства: `logs/AUDIO_UNLOCK_20261229.md`, `logs/hs53_audio_probe_log_20261229.txt` (и ранний `logs/hs52_audio_probe_log_20261229.txt`).

## RT-ядра: как они разблокированы (HS54)

У TU102 56 активных SM и по одному RT-ядру (Tree Traversal Unit, TTU) на SM в стоке CMP 50HX (58/60 SM с экспериментальными TPC из раздела ниже — RT-ядра следуют за своими SM). На стоковом CMP 50HX тень фьюза `OPT_SM_TTU_EN` по адресу BAR0 `0x21168` читается как `0` (у GeForce TU102 — `1`), поэтому RT-ядра отключены, хотя драйвер и показывает RT-пункты в UI.

HS54 (`uefi/hs54/`) пишет `0x21168 = 1` в pre-OS payload, пока гейты открыты и `EN_SW_OVERRIDE` (`0x21040`) = 1, и проверяет readback: `[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`. Волатильно: применяется на каждой загрузке, без прожига фьюзов/OTP и без SPI; `EN_SW_OVERRIDE` остаётся 1, как в HS51–HS53.

**Публичный статус (проверено 29.12.2026):** более раннего подтверждённого публичного отчёта о работающих RT-ядрах / трассировке лучей на CMP 50HX не найдено. Ранее публичный разлок RT-ядер был задокументирован только для **CMP 40HX (TU106)** (`Cyridd/cmpunlocker`, `docs/rt-cores.md`, 21.12.2026; плюс `shelejonok/cmp40hx-rt-unlock` и заметки `physicsdolphin/nv-uefi-unlocker`) и отдельно для **CMP 90HX (GA102)** (`cmp.wiki`, 16.10.2026). В прежнем исследовании CMP 50HX (`xrip/cmp50hx-unlock`, `docs/CMP50HX.md`, 30.08.2026) RT открывался только на уровне API (повышение заявленного числа RT-ядер), а первая же ray-query инструкция давала `INVALID_OPCODE`; `0x21168` читался как 0, и запись 1 через signed Booter не держалась; `lx52534/tu102-fuse-map#20` (24.12.2026) подтвердил `0x021168 = 0` на пяти кристаллах 50HX. Запись `0x21168 = 1` до загрузки драйвера, при `EN_SW_OVERRIDE = 1` и открытых гейтах, заставляет RT-железо реально исполнять ray queries — по нашим данным, это первый подтверждённый публичный разлок RT-ядер на CMP 50HX / TU102.

Проверено на тестовом экземпляре (29.12.2026):
- живое чтение в Windows: `0x21168 = 1`, `0x21040 = 1`;
- DXDIAG: `Feature Levels: 12_2,12_1,12_0,...` (DirectX 12 Ultimate / DXR);
- Vulkan: `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_ray_tracing_maintenance1`, `VK_KHR_ray_tracing_position_fetch`, `VK_NV_ray_tracing` и др.;
- Vulkan ray-query стресс (`tools/rt_stress`, один треугольник в BLAS/TLAS, 64 луча на invocation, проверка `hits == total`): 4 194 304 000 лучей за 0,556 с (~7,54 млрд лучей/с); 167 772 160 000 лучей за 22,57 с (~7,43 млрд лучей/с); GPU 100 %, 49→63 °C, ~136 Вт, SM 1860→1845 МГц, device lost нет. (В длинном прогоне 32-битные счётчики переполняются, но оба переполнились одинаково; средний прогон точный.)
- DirectX 12 DXR (`tools/dxr_probe`; драйвер 32.0.16.2147 / 621.47, DXGI-адаптер `NVIDIA GeForce RTX 2080 Ti` / `10de:1e09`, 9743 МБ): `MaxSupportedFeatureLevel = 12_2`, `RaytracingTier = 20` (выше значений enum SDK `1_0=10, 1_1=11, 1_2=12`), `MeshShaderTier = 10`, `VariableRateShadingTier = 2` (`tools/d3d12_caps`); RTPSO + SBT + `DispatchRays` с RayGen `TraceRay` / Miss / ClosestHit: 4 096 лучей OK; 104 857 600 лучей за 0,0214 с (4,89 млрд лучей/с); 2 097 152 000 лучей за 0,4035 с (5,20 млрд лучей/с), все попадания корректны; 92→147 Вт, 49,5→55,2 °C, SM 1875 МГц, device lost нет. У DXR нет software-фолбэка на GPU, значит это реальное исполнение на RT-ядрах.
- Сторона драйвера: в ключе класса устройства (`...\Class\{4d36e968-...}\0008`; только `NV_R&T` — тайминги монитора) и в `nvlddmkm\Parameters` нет флагов отключения RT/DXR; драйвер рапортует полный DXR 1.1+ и RT не режет.
- Вывод (J6 HDMI 2560×1440 @ 144 Гц) и HDMI-звук без изменений.

Доказательства: `logs/RT_UNLOCK_STRESS_20261229.md`, `logs/hs54_rt_probe_log_20261229.txt`; исходники тестов в `tools/rt_stress/`, `tools/dxr_probe/`, `tools/d3d12_caps/`.

## Эксперименты по разлоку мёртвых TPC/SM (одноразовые UEFI-зонды, 29.12.2026)

У CMP 50HX активны 56 SM = 28 TPC; полный TU102 — 6 GPC × 6 TPC × 2 SM = 72 SM. Восемь fused-off TPC: GPC2 TPC5 (`0x21C40 = 0x20`), GPC4 TPC0..TPC5 (`0x21C48 = 0x3F`; весь GPC4 выключен на уровнях GPC + PES + TPC) и GPC5 TPC1 (`0x21C4C = 0x02`).

Одноразовыми UEFI-зондами на базе HS54 (вольтажные записи теней при открытых гейтах и `EN_SW_OVERRIDE = 1`, без записи фьюзов/OTP/SPI, один TPC на загрузку, отдельный лог `tpc_log.txt`) два мёртвых TPC включены по отдельности:

| Зонд | Цель | Очищенные тени | Результат |
|---|---|---|---|
| TPC01 | GPC2 TPC5 | `0x21768`, `0x215F4`, `0x21840` бит 5 → 0 (статус `0x21C40` → 0) | SM **56 → 58**, чисто: CUDA-тесты 0 ошибок, Vulkan ray-query 4,194 млрд лучей `hits == total`, DXR 2,097 млрд лучей `hits == total`, 2K визуальный DXR-тест 0 пропущенных пикселей, ~+3,7 % fps |
| TPC02 | GPC5 TPC1 | `0x21774`, `0x214CC`, `0x2184C` бит 1 → 0 (статус `0x21C4C` → 0) | SM **56 → 58**; CUDA/Vulkan чистые, но DXR `TraceRay` стабильно теряет ~3,9 % попаданий (два 8×8-тайла в карте 64×64; не зависит от частоты SM 600–1800 МГц) |
| TPC03–TPC07 | GPC4 TPC0..TPC5 | GPC `0x21350` / `0x215C4` / `0x2122C` бит 4; PES `0x21690` / `0x21694` / `0x21698` биты 12–14; TPC `0x21770` / `0x214C4` / `0x21564` | Недоступен: статусы GPC/PES/TPC обнуляются, но `GR_TOPO 0x409604` остаётся `0x0A050005` (`GPC_COUNT = 5`), `RING_ENUM_GPC 0x120078` = `5`; загрузка Windows с когерентным срезом GPC4 + PES0 + TPC0+TPC1 падает с `nvlddmkm` Event 14 PF FLR (нет изображения, следующий старт — HS54) |
| TPC08 | TPC01 + TPC02 | очищены оба TPC | SM **60**; CUDA чисто, Vulkan точно, DXR hits ≈96,2 %; DXR/Vulkan/визуальный тест +3,8–3,9 % к 58 SM |

GPC4 выключен на четырёх уровнях: GPC (`0x21350` `OPT_GPC_DISABLE`, `0x215C4` `OPT_GPC_DEFECTIVE`, `0x2122C` `GPC_DISABLE_CP`, `0x2181C` `CTRL_OPT_GPC`), PES (`0x21690` `PES_DISABLE`, `0x21694` `PES_DISABLE_CP`, `0x21698` `PES_DEFECTIVE`; по 3 бита на GPC, GPC4 = биты 12–14), TPC (`0x21770`, `0x214C4`, `0x21564`, `0x21848`) и read-only статусы (`0x21C1C`, `0x21DCC`, `0x21C48`). После их снятия статусы показывают 6 GPC / 3 PES / 6 TPC, но `GR_TOPO`/`RING_ENUM_GPC` остаются на 5 GPC, и инициализация GPU в Windows падает. Топология GPC защёлкивается на reset/DevInit; для GPC4 нужен уровень VBIOS/DevInit/GSP или fuse/глитч, а не волатильные тени.

Изоляция TPC01 проверена живьём в Windows: тени/статус GPC2 = 0, GPC5 baseline `0x02`, GPC4 `0x3F`, SM = 58; на загрузке TPC02 аналогично GPC5 очищен, GPC2 baseline `0x20` (SM = 58, не 60). Тесты: `tools/rt_visual` (2K DXR визуальный), `tools/dxr_map` (карта попаданий по пикселям), `tools/cuda_check` (корректность CUDA), `tools/rt_stress` (Vulkan ray-query). Картинка сравнения: `media/tpc_visual_crop_58_vs_60.png` (слева чистые 58 SM, справа 60 SM с TPC02 — розовый только в тесте помечает пропущенные лучи).

Примечание по реальному DXR-бенчмарку (Bright Memory: Infinite Ray Tracing Benchmark, 2560×1440, RTX High, DLSS Performance): на чистой загрузке 58 SM один прогон дошёл до экрана результатов — 58 FPS (4037 кадров, средний 62,15 FPS; GPU 92–98 %, 220–225 Вт при лимите 225 Вт, пики до 250 Вт, до 83,3 °C); другой прогон в конце показал «GPU Crashed or D3D Device Removed» без события TDR в журнале Windows. На загрузке 60 SM (с TPC02) бенчмарк упал ещё на проверке GPU: Display Event 4101 / nvlddmkm Event 153. У платы CMP 50HX частично не распаяна силовая часть по сравнению с полной 2080 Ti (фазы/дроссели/банки/мосфеты), поэтому подозревается нестабильность под длительной нагрузкой ~225 Вт; это ещё не отделено окончательно от особенностей бенчмарка/выхода.

Основной HS54 не изменён (56 SM + RT-ядра); все TPC-зонды — локальные одноразовые тесты через `BootNext`, в основной EFI не вшиты. Полная карта регистров, хэши зондов и результаты: `logs/TPC_UNLOCK_EXPERIMENTS_20261229.md`, `uefi/tpc_probes/README.md`; инструменты: `tools/rt_visual/`, `tools/dxr_map/`, `tools/cuda_check/`.

> **⚠️ Экспериментальные тестовые EFI лежат в `uefi/tpc_probes/`** (готовые бинарники на базе HS54 — RT-ядра, вывод и звук включены): `EXPERIMENTAL_TPC01_GPC2TPC5_58SM.EFI` (58 SM, в наших тестах чистый), `EXPERIMENTAL_TPC02_GPC5TPC1_58SM.EFI` (58 SM, DXR-дефект ~3,9 %), `EXPERIMENTAL_TPC01_TPC02_60SM.EFI` (60 SM, оба, DXR-дефект). **ВНИМАНИЕ: это тестовые сборки — зонд может подвесить GPU, оставить без изображения, вызвать TDR/PF FLR/сбросы или оставить без вывода до восстановления стабильного EFI; сделайте бэкап `\EFI\50HX\50HXUNLK.EFI` и заранее продумайте, как его восстановить. Записи фьюзов/OTP/SPI нет; один TPC на загрузку; для повседневного использования верните `uefi/hs54/50HXUNLK_HS54.EFI` (стоковые 56 SM + RT-ядра).** Подробности и откат: `uefi/tpc_probes/README.md`.


---

## Аппаратные доработки (J6 HDMI)

Схема-референс: PG150 (`boardview2080ti/PG150C03.cad`). J6 — HDMI на **IFPC link A** (GPU `IFPC_TXC/TXD0/1/2` → `C2080–C2087` → `R1591–R1598` / `R1621–R1628` → J6). J3 — DP на **IFPE link A** (в этом этапе не распаян).

### Критично: R1365 — отсутствующий bias-резистор PHY

На плате CMP **R1365 (`IFPC_RSET`, G1.BK27 ↔ GND, 1,00 кОм 0402, обратная сторона)** не запаян. Без него IFPC TMDS/DP PHY не получает ток смещения и **TMDS-выход невозможен**, даже если регистры SOR1/HEAD0/HDMI выглядят полностью корректно.

- Решение: запаять **R1365 = 1 кОм 0402**.
- Временный эквивалент: **два 2 кОм 0402 параллельно = 1,0 кОм**.
- Связанные bias-резисторы на будущее: **R1368** (`IFPEF_RSET`) для J3 DP, **R1367** (`IFPAB_RSET`) для другого PHY.

### BOM J6

- **J6** HDMI-разъём (заменён на заведомо живой).
- **TMDS:** `C2080–C2087` 0,1 мкФ; `R1591–R1598` 510 Ом; `LB805–LB812` BLM15AG601SN1D; `R1621–R1628` в тестовой сборке перемычки 0 Ом (работает на 2560×1440 @ 144 Гц; **5,6 Ом** — номинал из BOM для запаса на высоких частотах).
- **Q851** 2N7002 SOT-23: gate=`NV3V3`, source=`GND`, drain=`HDMI_PD_1` (тянет 499/510-омную pull-down цепь на GND). **Q851 — N-MOS, не P-MOS.**
- **HPD:** `Q860` 2N7002, `R1644` 10 кОм к `1V8_AON`, `R1647/R1648` 100 кОм, `R1634` 0 Ом, `C2114/C2122` 180 пФ (референс 220 пФ).
- **DDC:** `Q839/Q840` 2N7002DW; `D816/D817` BESD0P2RF-02LRH (двунаправленный ESD, ориентация не важна); `R1582/R1583` 2 кОм к DDC_5V; `R1589/R1590` 100 кОм; `C2046/C2055` 0,1 мкФ; `C2054/C2056` 10 нФ; `R1566` 10 кОм + `R4030` 100 кОм; `R1543/R1526` 10 кОм; `C2121` 100 пФ.
- **НЕ ставить:** `Q841`, `R1520`, `R1546` — они сидят на AUX/strap-пинах GPU через цепь `DP_AUX_PROT`. С `Q841` + `R1543/R1526` AUX-пины GPU подтягиваются к 3,3 В на старте, и **VBIOS не запускается** (`GFW=0xBADF5108`, Windows Code 43). Снятие `Q841`, `R1520`, `R1546` вернуло загрузку; Q841 — AUX-защита IFPC DP, для HDMI TMDS не нужна.
- Также DNP: `Q845`, `Q852`, `R1575`, `R1605`, `R1559`, `R1524`, `R1536`, `R1533`, `R1525`, `R1390`, `R4019`, `R1618`, `U819`, `U820`.
- `R1644` и `Q860` оставить для HPD.

---

## Программная цепочка

### 1. UEFI: HS54 = HS53 + волатильный разлок RT-ядер (`uefi/hs54/`)

Основано на работах по разблоку 40HX/CMP, расширено 7 гейтами и TU102 display bring-up:

- 7-гейтный payload открывает:
  - `DEBUGCTRL_PLM 0x0210E0`
  - `FLOORSWEEP_PLM 0x0210DC`
  - `XVE_B_PLM 0x088AB4`
  - `XP3G_PLM0 0x08E1B0`
  - `PMGR_E5C4_PLM 0x00E5C4`
  - `PMGR_E2B0_PLM 0x00E2B0`
  - `PMGR_E2B4_PLM 0x00E2B4`
- PMGR (TU102 FE/EVGA): `0xE5C8=1`, `0xE2E0=E2E4=0xFFFF0000`, `0x118FB8=0`, `0x118FBC=0`.
- Чистит display/Gen3-тени, ставит `EN_SW_OVERRIDE=1`, восстанавливает security-тени, закрывает `DEBUGCTRL`.
- DispPLL init (`0x137270=0x8710000E`, `0x137180`, `E9C0..CC`, `E900..0C`, `EBC4`, `E940..4C`, `E9A0`, `EAC4`, `EAC0`, `EB80..98`, `E8C0=0x10`) по TU102 FE/EVGA с fallback на CMP; поллит `0xE8D0 & 0x10` → lock.
- Зеркала `SW_SYS_CAP` и снятие VGA claim `0x6254E8`.
- UPHY: временно снимает `0x211A4` (`FUSE_OPT_SEC_UPHY_WR_SECURE`), `0x61171C=0x7F`, пишет 66-словную последовательность TU102 FE/EVGA в `0x611750`, commit bit30, восстанавливает `0x211A4`.
- Закрывает все 7 гейтов (каноничные closed-значения) и chainload Windows.
- **Шаг RT в HS54 (перед hs49_step5b, пока гейты открыты):** пишет `0x21168 = 1` (тень фьюза `OPT_SM_TTU_EN`) и логирует `RT_TTU_EN old=... new=... EN=...`; волатильно, без записи фьюзов.
- **Аудио-шаг HS53/HS54 (перед chainload):** пишет `0x8A15C = 0xF` (открывает fn1 HDA `10de:10f7`, fn2 USB `10de:1ad6`, fn3 UCSI `10de:1ad7`; header fn0 `0x80`); строит список занятых диапазонов из UEFI memory map (`GetMemoryMap`) и PCI bus 0..31 (окна мостов + BAR'ы); находит root-порт GPU по secondary bus == GPU bus; выбирает свободное окно 32 МиБ ниже 4 ГиБ (сверху вниз от `0xFA000000`) и пишет: root-port `0x20` = окно, fn0 BAR0 `0x10` = hole, fn1 BAR0 `0x10` = hole+16 МиБ, fn1 command `0x04` = `0x00000006`. Двухпроходная обработка MMAP (первый проход включает `EfiMemoryMappedIO` как занятые, второй — игнорирует при необходимости). На тестовой плате: `PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0`, `HOLE=f3000000`, `ROOT_MEM old=f6f0f600 new=f4f0f300`, `fn0_bar0=f3000000 fn1_bar0=f4000000`.

Готовый файл: `uefi/hs54/50HXUNLK_HS54.EFI` (SHA256 `2572D90A7340DA973F8147B3DE7C47E9E41A14093231D59057AF952802F05EC9`). Предыдущие ревизии: `uefi/hs53/50HXUNLK_HS53.EFI` (динамический аудио-relay, SHA256 `378A36A3C36C2CE2044EB426BC3F19F926DD46E803DCD42C637C8B247B2B9163`), `uefi/hs52/50HXUNLK_HS52.EFI` (фиксированные E6000000/E7000000, SHA256 `11D66D20C4A69EEBB8BECDDD24A7C1782671DA185491C9C3D8ECA2149F68D5E8`) и `uefi/hs51/50HXUNLK_HS51.EFI` (только дисплей, SHA256 `AEA68A0A9111502EB5D7A27568FB66613CE660F33D4FF5DB5B7176C1321537F8`).

### 2. VBIOS override (`vbios/`)

Оригинальный VBIOS CMP остаётся в SPI. Драйверу подсовывается override через реестр `vbios` (`REG_BINARY`):

- Payload: `vbios/cmp50hx_vbios_override_v2.bin`, 328 704 байта (`0x50400`, только активный банк: `1.bin[0x28600:0x78A00]`), SHA256 `bfc04dd48d46dc14577b179f57735c64ffd2df361cae1e422391e2a4156cfdab`.
- Патчер: `vbios/patch_vbios_cmp50hx_v2.py` (проверяет хэши/суммы, вносит 135 патчей / 355 изменённых байт в активный банк).
- v2 исправляет критические баги v1:
  - запись `SOR_PLL4` для всех 4 PLL-диапазонов: в v1 data была сдвинута на байт, сбрасывая бит 27 PLL enable; v2 совпадает с FE/EVGA (`0x58000500 / 0x48000500 / 0x38000500 / 0x38000500`).
  - заголовок TMDS max clock `0x5258`: `0x57E4` (225 МГц) → `0xEA60` (600 МГц).
- Таблицы включают `J6 HDMI` (DCB[0] `or=2`, i2c=5, connector 1, HPD GPIO27) и `J3 DP` (DCB[1] `or=4`, i2c=7, connector 2, HPD GPIO18), GPIO-функции, BIT `T/U/d`, display-скрипты, TMDS PLL/SEQ, DP PADCTL/LEVELS, Clock Domain/Programming, P-State 3.5.

### 3. Реестр Windows (`windows/apply_vbios_override_stageA2_test.ps1`)

Ключ: `HKLM\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0003` (активный инстанс CMP, `SUBSYS_155410DE`).

- `vbios` = бинарь override v2
- `AdapterType=1`, `EnableMsHybrid=0`, `EnableGpuFirmware=1` (оставляем GSP mode)
- `RMDisableOptimalPowerForPadlinkPll=1`
- `RMDisableDispClkDisablement=1`
- `RmDispLowPowerFeatures=0`
- `RmDispInitLatencyDispclkOptimization=0`
- `RMI2cValidatedPortMask=0x3FF`
- `RMI2cRevalidateDdcPortWAR=1`
- `RMEnableIMP=0`
- `RMDisableDispNotifyCfgCmd=1`
- `RmDisableDisplayMux=17`
- `RmDpuHdcpOffload=0`
- `RmDisableHdcp22=1`
- `RMHdcpOffload=0`

**Не ставить** `RmDisableGsp=1` (BSOD 0x3B) и `RmDisableGspLoad=1` при GSP mode.

`windows/rollback_vbios_override_test.ps1` удаляет тестовые ключи и возвращает baseline.

### 4. Пост-бут Step-5B replay + переключение UPHY HDMI

Полный GSP-RM (драйвер 621.47, GSP 620.85.01) сбрасывает display power state при инициализации драйвера Windows: EFI лочит `E8C0=0x10 / E8D0=0x10`, но после Windows `E8C0=0x00 / E8D0=0x01`, поэтому TMDS не идёт при настроенных SOR1/HEAD0.

После каждой загрузки Windows запустить от админа:

```powershell
python C:\TEST\win_step5b_replay.py --execute
```

Он повторяет Step-5B из Windows через ThrottleStop/WinRing0 MMIO:
- PMGR safe registers,
- DispPLL init + poll `0xE8D0 & 0x10` → `lock=1`,
- зеркала + снятие VGA claim,
- временно снимает `0x211A4`, пишет 66 UPHY-слов, commit, восстанавливает фьюз.

Затем переключить UPHY pad из DP в HDMI:

```powershell
python C:\TEST\win_uphy_hdmi_switch.py
```

(`0x611754`: `0xA0000000 → 0xA2000001`, PADLINK_F switch mode HDMI.)

Итоговое состояние:

- `0xE8C0 = 0x10`, `0xE8D0 = 0x11` (lock bit4=1)
- `0x612408 = 0x00000F02` (IFPC link A → SOR1)
- SOR1: `PWR=1`, `TEST=0x00800600` (HEAD0 awake), `PLL0=0x05050000`, `PLL2=0x00020000`, `PLL4=0xB8000500`, `PADCTL130=0x00402600`, `PADCTL1B0=0x00C02600`
- HEAD0: `0x6165C0=0x41020038` (HDMI enable bit30=1), AVI/VSI/ACR/GCP активны, raster-счётчики бегут
- R1365 = 1 кОм (`IFPC_RSET`)

Replay волатилен: ребут/сброс драйвера возвращает `E8C0/E8D0`, и картинка сама не появляется. На тестовом экземпляре задачи `50HX Display Auto` (replay + UPHY switch) и `50HX Gen2 Auto` (`win_gen2_kick.py`) автоматически запускаются при каждом старте Windows; без них скрипты нужно запускать вручную. Постоянный патч host-RM/драйвера остаётся задачей на будущее (см. `docs/`).

---

## Воспроизведение с нуля (кратко)

1. Запаять J6 по `hardware/J6_BOM.md`; снять/не ставить `Q841`, `R1520`, `R1546`; оставить `R1644`; впаять **R1365 = 1 кОм**.
2. Развернуть `uefi/hs54/50HXUNLK_HS54.EFI` как `\EFI\50HX\50HXUNLK.EFI` на ESP (с бэкапом), загрузиться через него. На Linux `sudo bash uefi/hs54/install-linux.sh` сам копирует EFI и создаёт/обновляет запись загрузки `50HX Unlock` (для Secure Boot подписать копию через `sign-efi.sh` и передать `--efi`).
3. Применить `vbios` override + ключи из `windows/apply_vbios_override_stageA2_test.ps1 -Execute` (холодный старт).
4. Запустить `python C:\TEST\win_step5b_replay.py --execute` и `python C:\TEST\win_uphy_hdmi_switch.py`.
5. Подключить KG277R к J6 HDMI; выбрать 2560×1440 @ 144 Гц; с HS54 также появляется аудиоэндпоинт **KG277R (NVIDIA High Definition Audio)** и RT-ядра (DX12 FL 12_2 / Vulkan RT).

---

## Доказательства и логи

- `logs/fresh_hs_log.txt` — HS51: 7 гейтов open/closed, PMGR `E5C8=1`, DispPLL lock в EFI, PDISP alive.
- `logs/hs54_rt_probe_log_20261229.txt` — лог разлока RT в HS54 (`[HS54] RT_TTU_EN old=00000000 new=00000001 EN=00000001`).
- `logs/RT_UNLOCK_STRESS_20261229.md` — доказательства разлока RT и проверок: публичный статус, DXDIAG FL 12_2, D3D12/DXR caps и `DispatchRays` (2,097 млрд лучей, 5,20 млрд лучей/с, 147 Вт), Vulkan RT-расширения и ray-query стресс (4,19/167,8 млрд лучей, мониторинг), проверка ограничений драйвера.
- `logs/TPC_UNLOCK_EXPERIMENTS_20261229.md` — эксперименты с мёртвыми TPC/SM: GPC2 TPC5 чистый (+2 SM), GPC5 TPC1 DXR-дефект (+2 SM), GPC4 недоступен (топология GR/ring защёлкнута), результаты 60 SM с обоими TPC, примечание по реальному RT-бенчмарку Bright Memory.
- `uefi/tpc_probes/README.md` — карта регистров TPC-зондов и скрипты-генераторы; `tools/rt_visual/`, `tools/dxr_map/`, `tools/cuda_check/` — визуальный DXR-тест, карта попаданий DXR и CUDA-тесты корректности.
- `logs/hs53_audio_probe_log_20261229.txt` — лог динамического relay HS53 (строки `[HS53]`: `PASS=1 ROOT_FOUND=1 bus=0 dev=1 fn=0`, `HOLE=f3000000`, `ROOT_MEM old=f6f0f600 new=f4f0f300`, `fn0_bar0=f3000000 fn1_bar0=f4000000`).
- `logs/hs52_audio_probe_log_20261229.txt` — ранний лог HS52 с фиксированным relay (строки `[AUDIO2]`: `0x8A15C=0xF`, `fn1=10f710de`, `root_mem=e7f0e600`, `fn0_bar0=e6000000`, `fn1_bar0=e7000000`).
- `logs/AUDIO_UNLOCK_20261229.md` — сводка по разлоку HDMI-звука и доказательства (устройства/эндпоинт Windows).
- `logs/win_step5b_replay_log.txt` — replay: `DISPLL lock=1`, UPHY 66 words, `STEP5B_REPLAY_DONE`.
- `logs/win_pdisp_v2_read_fixed_log.txt` — дамп регистров.
- `logs/win_hdmi_extra_probe_log.txt` — route `0x612408=0xF02`, SOR1/HEAD0/HDMI control/AVI/VSI/GCP.
- `logs/FINAL_PROOF_20261228.md` — финальное состояние: 2560×1440@143 на NVIDIA, KG277R активен на NVIDIA UID4352, PCIe x16.
- `docs/DISPLAY_DEEP_RESEARCH_20261228.md` — 22-раздельный лог исследований (RE драйвера, VBIOS-таблицы, плата, UPHY, ссылки CMP40HX/Cyridd).
- `docs/MINI_REPORT_TMDS.md` — краткий TMDS-разбор и находка R1365.

---

## Proof / Gallery

### Windows: KG277R на NVIDIA CMP 50HX, 2560×1440 @ 144 Гц

![Windows 11 display settings — KG277R on NVIDIA RTX 2080 Ti (CMP 50HX), 2560×1440 @ 144 Hz](media/windows_1440p144_nvidia_proof.png)

*Параметры экрана Windows: KG277R на дисплее 2 / NVIDIA GeForce RTX 2080 Ti (CMP 50HX), 2560×1440, 144 Гц, 8-бит RGB. В Диспетчере устройств NVIDIA без ошибок; GPU-Z показывает TU102, 10 ГБ GDDR6, 320-бит, драйвер 621.47.*

### NVIDIA App (621.47): карта и дисплей распознаются

<table>
<tr>
<td><img src="media/nvidia_app_system_cmp50hx_kg277r_1440p144.png" width="420" alt="NVIDIA App — Моя система: NVIDIA CMP 50HX, KG277R 2560x1440 рекомендуется | 144 Гц | макс. (32 бит)"></td>
<td><img src="media/nvidia_app_displays_hdmi_kg277r_1440p144.png" width="420" alt="NVIDIA App — Дисплеи: 1 дисплей, KG277R, разъём HDMI — HDTV, 2560x1440 рекомендуется, 144 Гц, основной"></td>
</tr>
<tr>
<td><img src="media/nvidia_app_performance_cmp50hx.png" width="420" alt="NVIDIA App — Производительность: 1875 МГц, 90 Вт, 50 °C, 1.043 В, 7000 МГц память, 1496 об/мин"></td>
<td><img src="media/nvidia_app_graphics_cmp50hx.png" width="420" alt="NVIDIA App — Графика: назначение ГП для приложений = NVIDIA CMP 50HX"></td>
</tr>
<tr>
<td><img src="media/nvidia_app_video.png" width="420" alt="NVIDIA App — Видео: RTX Video Super Resolution и HDR"></td>
<td><img src="media/nvidia_app_advanced.png" width="420" alt="NVIDIA App — Система → Расширенные: режим отладки и счётчики производительности ГП"></td>
</tr>
</table>

*NVIDIA App 621.47 (русский интерфейс) на Windows 11: «Моя система» показывает карту как **NVIDIA CMP 50HX** с **KG277R — 2560×1440 (рекомендуется) | 144 Гц | макс. (32 бит)**; «Дисплеи» — 1 дисплей, разъём **HDMI — HDTV**, 2560×1440 @ 144 Гц, основной. «Производительность»: 1875 МГц ядро, 90 Вт, 50 °C, 1.043 В, 7000 МГц память, 1496 об/мин. «Графика»: назначение ГП для приложений = NVIDIA CMP 50HX.*

### Что NVIDIA App показывает на этом CMP 50HX — и чего мы честно не знаем

> **Честная оговорка (прочитать первым):** мы **не** сняли состояние NVIDIA App на **немодифицированном** CMP 50HX (стоковый VBIOS, без J6 + R1365, без VBIOS override/патча драйвера) до мода — автор просто забыл сделать этот скриншот. Поэтому мы **не знаем наверняка**, какие из пунктов ниже разблокированы *именно модом*, а какие присутствовали бы (или отсутствовали) на стоковом CMP 50HX в NVIDIA App. Это датированное наблюдение на модифицированной карте в сравнении с тем, что NVIDIA обычно разрешает на CMP-продуктах (не-GeForce), а не контролируемый A/B-тест.

**Наблюдается как доступное** (NVIDIA App 621.47, Windows 11 22631, 28.12.2026; карта по-прежнему называется `NVIDIA CMP 50HX`):
- **Вкладка «Дисплеи»** — единственный дисплей опознан как **KG277R**, разъём **HDMI — HDTV**, 2560×1440 @ 144 Гц основной, активны настройки масштабирования (отношение сторон / устройство масштабирования: дисплей) и цвета (режим точной цветопередачи). У стокового CMP display-пайплайна нет вообще.
- **Вкладка «Видео»** — контролы **RTX Video Super Resolution** и **HDR** присутствуют и редактируются (фичи GeForce RTX).
- **Вкладка «Графика»** — **Замещение DLSS** (предустановки модели и режим Super Resolution) доступны для выбора; **DSR-факторы**; **RTX Dynamic Vibrance**; **масштабирование изображения (NIS)**; макс. частота кадров; низкая задержка; кэш шейдеров; метод представления Vulkan/OpenGL; резерв системной памяти для CUDA; управление электропитанием; вертикальная синхронизация.
- **Вкладка «Производительность»** — переключатель **«Автоматическая настройка» (авто-разгон / OC scanner)**, строка «Настройка ГП / видеопамяти», ползунки **максимального напряжения** и **максимального энергопотребления**, выбор целевой скорости вентилятора. NVIDIA обычно не даёт разгон/авто-тюнинг на CMP-картах.
- **«Назначение ГП для приложений» = NVIDIA CMP 50HX** — селектор в стиле Optimus, появляется из-за встроенного Intel iGPU (в «Другие видеоадаптеры: Дисплеи не подключены»).
- **Вкладка «Расширенные»** — режим отладки и управление счётчиками производительности ГП (только администраторы).
- Драйвер показан как **Game Ready 621.47**, без предупреждений о несовместимости.

**Всё ещё серое / недоступно в приложении (это UI-гейт фичи, а не доказательство, что железо не умеет):**
- **G-SYNC: Недоступно** / **Surround: Недоступно** — один дисплей, HDMI-путь, KG277R не сертифицирован под G-SYNC (его адаптивная синхронизация — по DP).
- **Замещение DLSS — режим генерации кадров** серый — NVIDIA позиционирует Frame Generation для RTX 40-й серии и новее (optical-flow accelerator); можно ли заставить её работать на этой карте — мы не проверяли.
- **«Плавное движение» (Smooth Motion)** серое — NVIDIA позиционирует Smooth Motion для RTX 40/50; точную причину блокировки на этой карте не проверяли.
- **RTX HDR** серый — скорее всего потому, что в Windows выключен HDR и дисплей в SDR; сам Turing RTX HDR поддерживает. Включение HDR может разблокировать пункт, но HDMI 2.0b не пропустит 2560×1440 @ 144 Гц 10-бит RGB (понадобится 120 Гц или 4:2:2).

Важно: серый контрол — это гейт NVIDIA App/драйвера по фиче, а не приговор железу. Эта карта уже показывает кучу вещей (замещение DLSS, RTX Video Super Resolution, DSR, авто-тюнинг), которых у стокового CMP обычно нет, а часть серых пунктов может быть просто отсечена приложением по поколению GPU.

**Чего на этих скриншотах нет (не проверено):** оверлей Alt+Z (ShadowPlay / Instant Replay / игровые фильтры / Ansel), NVIDIA Broadcast, проверка обновлений драйвера и оптимальные настройки для игр.

### Сравнение DXR-теста: 58 SM (чистый TPC01) vs 60 SM (с TPC02)

![Фрагмент 2K DXR визуального теста: слева чистые 58 SM (TPC01), справа 60 SM (TPC01+TPC02) с розовыми тайлами-промахами](media/tpc_visual_crop_58_vs_60.png)

*DXR `TraceRay` тест `tools/rt_visual`, 2560×1440. Слева: только TPC01 (58 SM) — 0 пропущенных пикселей. Справа: TPC01 + TPC02 (60 SM) — ~3,9 % пикселей получают miss; в тесте они покрашены в розовый (в играх это были бы пропавшие отражения/тени). Полная маска промахов: `media/tpc_visual_diff_mask_60.png`.*

### Фото железа

**Лицевая сторона карты / кулер**

<p><img src="media/card_front.jpg" width="360" alt="CMP 50HX card front with triple-fan cooler"></p>

**Обратная сторона платы**

<p><img src="media/board_back.jpg" width="760" alt="CMP 50HX PCB back side"></p>

**Карта установлена в ПК, HDMI-кабель подключён к J6**

<p><img src="media/installed_j6_hdmi.jpg" width="760" alt="CMP 50HX installed in the PC with HDMI cable in J6"></p>

**J6 HDMI на планке выводов (карта снята)**

<p><img src="media/io_bracket_j6.jpg" width="360" alt="CMP 50HX IO bracket with added J6 HDMI connector"></p>

---

## Что НЕ сработало / известные грабли

- **Аппаратная прошивка гибридного VBIOS (tables-only)** через CH341A: флеш совпал (SHA `fc378254…`), но загрузка упала с `GFW=0xBADF5108` — позже выяснилось, что корень был в запаянном `Q841`/AUX strap, а не обязательно в VBIOS. Для рабочего пути не нужен; SPI остаётся стоковым.
- **Host-RM режим драйвера** (`EnableGpuFirmware=0`, `RmDisableGspLoad=1`) на 621.47 требует патча KernelDisplay; первый патч вызвал boot loop (`0x1E`, NULL pointer); исправленный V2 есть (`windows/patch_nvlddmkm_hostrm.py`), но не понадобился после рабочего replay.
- **`EnableGpuFirmware=0x12`** дал Code 43 на 621.47.
- **Запаянный Q841** ломает загрузку (`GFW=0xBADF5108`, Code 43): AUX/strap-пины GPU подтягиваются через `Q841 → R1543/R1526` к 3,3 В.
- **Q851:** N-MOS садит `HDMI_PD_1` на **GND**, а не на 3,3 В.

---

## Благодарности / prior work

Работа опирается на:

- [cat3399/cmp40hx-display-unlock](https://github.com/cat3399/cmp40hx-display-unlock) — доказательство display unlock на CMP 40HX, 7-гейтный UEFI-патч, registry override + RM-ключи.
- [Cyridd/cmpunlocker](https://github.com/Cyridd/cmpunlocker) — формат 7-гейтного PDISP payload, host-RM/GSP профили, issues #44/#50/#55.
- [Panchovix/nvidia-windows-vbios-vix-loader](https://github.com/Panchovix/nvidia-windows-vbios-vix-loader) — загрузчик/проверка `vbios` override.
- NVIDIA open-gpu-kernel-modules / nouveau — знания о регистрах TU102/SOR/HEAD/UPHY.

Адаптация под CMP 50HX (TU102), железо J6, фикс R1365, VBIOS override v2 и Windows Step-5B replay: **He & worm shadow**, 28.12.2026.

---

## Донат / Благотворительность

Если работа помогла — донаты приветствуются. Полные реквизиты в [`DONATE.md`](DONATE.md):

- **USDT TON:** `UQBj5ND0wIPFfTkq-xuo09KuSTye3PURbiiut5s-GTdr0-GE`
- **TRON (TRC20):** `TS92vPemewJacx63x9ruk8mG3wj67TVaC5`
- **Ethereum (ERC20):** `0xeE6aC38c70Af31A88F25C2b1f215C036275D672d`
- **BNB Smart Chain (BEP20):** `0xeE6aC38c70Af31A88F25C2b1f215C036275D672d`
- **Solana (SOL):** `5RTnqtF2MSn5LCsooP2R6Gi4pPgKWw6MbdpyL3PQF12u`
- **Сбербанк СБП / Озон СБП (другие банки сейчас не активны):** `79632177850`

---

## Лицензия

MIT (см. `LICENSE`). Исходники UEFI сохраняют лицензию апстрима (`uefi/hs54/LICENSE-40HX-UNLOCK`). Данные, производные от NVIDIA VBIOS, предоставлены для исследований/совместимости на личном оборудовании; бинарники драйверов NVIDIA не включены.
