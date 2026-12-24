# AgIso krumpliültető vezérlő

> ⚠️ **Teszt fázis.** Ez egy készülő projekt, a VT felület, a tervezési jegyzet és egy első firmware
> (motorteszt, kalibráció, próbafutás, WiFi frissítés) van kész. Ültetni még nem tud, nem volt gépen kipróbálva, és bármi változhat. Éles munkára ne használd.

Saját ISOBUS implement ECU egy krumpliültetőhöz: egy villanymotor hajtja az adagoló csészesort, a motor
pozícióját a megtett távolsághoz kötjük („elektronikus fogaskerék”), a sebesség és a távolság a traktor
ISOBUS buszáról jön (MSS → Ground → Wheel). A felhasználó a tőtávolságot adja meg cm-ben.

A részletes tervezési jegyzet: [docs/krumpliulteto-vezerlo.md](docs/krumpliulteto-vezerlo.md).

## Mi van a repóban

| Útvonal | Tartalom |
|---|---|
| [`pool/krumpliulteto.iop`](pool/krumpliulteto.iop) | A VT object pool (ISO 11783-6, VT 4), generált |
| [`include/krumpli_pool_ids.hpp`](include/krumpli_pool_ids.hpp) | Objektum-azonosítók és softkey kódok a firmware-nek, generált |
| [`tools/make_pool.py`](tools/make_pool.py) | A pool és a header generátora (Python 3.10+, csak standard könyvtár) |
| [`render/`](render/) | vt-render képek a poolról |
| [`docs/`](docs/) | Tervezési jegyzet |
| [`firmware/`](firmware/) | Firmware az ESP32S3 RCv1.7 panelre |
| [`pc/`](pc/) | Virtuális munkagép: ugyanaz a kód Windowson, szimulált géppel |

## VT felület

A pool 480 × 480-as adatmaszkra és 60 × 60-as softkey-ekre készült, a szövegek magyarul, ISO 8859-2
kódolással (font type 2), így az ő és ű is helyesen jelenik meg. A kijelzett értékek mintaértékek.

### Munkaképernyő

![Munkaképernyő](render/screen_1000.png)

Tényleges tőtáv (nagy számmal), cél tőtáv (bevihető), tő/ha, sebesség és forrása, munkakapcsoló, motor állapot,
fordulatszám, PWM (0,01 %) és áram (0,1 A) egymás mellett (ha azonos fordulathoz egyre több PWM és
áram kell, nehezedik a hajtás), pozícióhiba, napi és összes terület és gumószám.
Softkey-ek: tőtáv +/−, számlálók nullázása, beállítások.

### Beállítások és szerviz

| Beállítások | Szerviz |
|---|---|
| ![Beállítások](render/screen_1001.png) | ![Szerviz](render/screen_1002.png) |

Beállítások: sortáv, sorok száma, tőtáv lépés, indulási előretolás, sebesség-holtsáv, munkakapcsoló
(NORMÁL / FORDÍTOTT, ha fordítva van bekötve), impulzus/csésze.
Szerviz: szabályzó paraméterek (Kp pozíció, PI, max. lemaradás, áramkorlát, lágyindítás), innen nyílik a kalibráció,
a próbafutás és a motorteszt.

### Csészesor kalibráció

![Kalibráció](render/screen_1003.png)

Az impulzus/csésze mérése N csészén (10–100): LÉPTET / FINOM gombbal egy csésze a jelhez, NULLA, START, a végén
az N-edik csésze a jelhez, MENTÉS. A képernyő mutatja az új és az eddigi értéket és az eltérést, így egy
elszámolt csésze (kb. 1/N eltérés) feltűnik. Részletek: a tervezési jegyzet 5.1 pontja.

### Próbafutás

![Próbafutás](render/screen_1004.png)

Cél km/h és cél tőtáv megadása, START: a motor úgy forog, mint ültetéskor (lágyindítás, teljes szabályzó), csak a
távolság szimulált. Mutatja a cél és tényleges csésze/s-t és fordulatot, a PWM-et, az áramot, a pozícióhibát és a
becsült max. sebességet. Futás közben +/− km/h. Részletek: a tervezési jegyzet 5.2 pontja.

### Motorteszt

![Motorteszt](render/screen_1005.png)

A SZERVIZ képernyőről (MOTOR): a motor a beállított PWM-mel forog, amíg a FORGAT gomb nyomva van, szabályzó nélkül.
A minimum PWM megkeresésére: PWM +/− (1 %), majd FORGAT, amíg a motor el nem indul. Mutatja a kiadott PWM-et, a
jeladó impulzusait és a csésze/s-t. Áramkorlát itt nincs. A munkakapcsolót nem figyeli. Részletek: a tervezési
jegyzet 5.3 pontja.

### Riasztások

| Elakadás | Nagy lemaradás |
|---|---|
| ![Elakadás](render/screen_1100.png) | ![Nagy lemaradás](render/screen_1101.png) |
| **Nincs sebességjel** | **Motor hiba** |
| ![Nincs sebességjel](render/screen_1102.png) | ![Motor hiba](render/screen_1103.png) |

## Pool újragenerálása

```sh
python tools/make_pool.py
```

Ez felülírja a `pool/krumpliulteto.iop` és az `include/krumpli_pool_ids.hpp` fájlt. A generátor
ellenőrzi, hogy nincs-e duplikált objektum-azonosító és hogy minden hivatkozott objektum létezik.

### Renderelés

A képek az [AgIsoVirtualTerminal](https://github.com/Open-Agriculture/AgIsoVirtualTerminal) `vt-render`
eszközével készültek:

```sh
vt-render --pool pool/krumpliulteto.iop --out render
```

## Kipróbálás PC-n, hardver nélkül

A `Krumpliulteto.exe` ([kiadások](https://github.com/gunicsba/AgIsoKrumpliulteto/releases)) a firmware VT és szabályzó
kódját futtatja szimulált motorral és jeladóval. Kell hozzá az
[otthoni ISOBUS próba](https://gunicsba.github.io/ISOBUS/otthoni_proba_hu.html) csomagja (hub, virtuális traktor) és az
AgIsoVirtualTerminal.

1. Indítsd el a hubot, majd az AgIsoVirtualTerminalt a leírás szerint.
2. Indítsd el a `Krumpliulteto.exe`-t (alapból `127.0.0.1:30004`, más port: `--interface 127.0.0.1:30002`).
3. A terminálon: BEÁLLÍT → SZERVIZ → MOTOR / KALIBR. / PRÓBA.

Az ablakában: `m` = munkakapcsoló LENT / FENT, `e` = elakadás be / ki, `a` = állapot. A kalibráció és a próbafutás csak
álló, felemelt gépnél indul: ha fut a virtuális traktor, állítsd meg (`0`). A szimulált csészesor 130,4 impulzus /
csésze, a kalibrációnak ezt kell kiadnia. A beállítások kilépéskor elvesznek.

Fordítás (CMake 3.28+) és a teljes lánc tesztje (hub, munkagép, kijelző nélküli terminál, kb. fél perc):

```sh
cmake -S pc -B build/pc && cmake --build build/pc --config Release --target Krumpliulteto HeadlessVT
python pc/end_to_end.py build/pc/Release <can-tcp-hub.exe>
```

## Firmware oldal

⚠️ Feltöltés előtt érdemes lecserélni az alapértelmezett, nyilvános WiFi jelszót, lásd a
[firmware leírását](firmware/README.md#fordítás-és-feltöltés).

A [firmware](firmware/README.md) az `include/krumpli_pool_ids.hpp` azonosítóit használja, például:

- tőtáv beállítás: `IN_TARGET_SPACING` (mm-ben tárolva, cm-ben kijelezve),
- munkakapcsoló fordítás: `IN_WORK_SWITCH_INVERT` input list (0 = NORMÁL, 1 = FORDÍTOTT),
- próbafutás: `IN_TEST_SPEED` (0,1 km/h), `IN_TEST_SPACING` (mm), START/STOP a `KEY_CAL_START_STOP`, az aktív
  maszk (`DM_CALIBRATION` / `DM_TEST_RUN`) dönti el, melyik képernyőé,
- motorteszt: `IN_MOTOR_TEST_PWM` (0,1 %), a `KEY_MOTOR_RUN` pressed/held alatt forog, released (vagy 500 ms
  held nélkül) → áll; `OUT_MOTOR_TEST_STATE`, `OBJ_MOTOR_TEST_LED` (`FILL_GREEN` / `FILL_GREY`),
- értékfrissítés *Change Numeric Value* paranccsal: `OUT_SPEED`, `OUT_SEEDS_PER_HA`, `OUT_MOTOR_CURRENT`, …,
- motor PWM: a `VAR_MOTOR_PWM` number variable (0,01 %, 0–10000) frissítése egyszerre mozgatja a sávot és a számot,
- állapotszöveg *Change String Value* paranccsal: `OUT_STATUS_TEXT`, `OUT_SPEED_SOURCE`, `OUT_WORK_SWITCH_TEXT`,
- színváltás *Change Attribute* paranccsal: `OBJ_STATUS_BOX`, `OBJ_WORK_SWITCH_LED` → `FILL_GREEN` / `FILL_RED` / `FILL_GREY`,
- riasztás: *Change Active Mask* `AM_JAM`, `AM_LAG`, `AM_NO_SPEED` vagy `AM_MOTOR` maszkra, nyugtázás `KEY_ALARM_ACK_CODE`.

Az ISOBUS oldalt (cím, diagnosztika, VT kapcsolat, sebesség, biztonságos állapot, közös STOP gomb) az
[AgIsoImplementBase](https://github.com/gunicsba/AgIsoImplementBase) adja, az
[AgIsoStack++](https://github.com/Open-Agriculture/AgIsoStack-plus-plus)-ra épülve.

## Ütemterv

- [x] Tervezési jegyzet
- [x] VT object pool minta + renderek
- [ ] Firmware: távolság olvasás, ültetés, számlálók
- [x] Firmware: VT kliens, motorteszt, kalibráció, próbafutás, OTA frissítés WiFi-n (szimulált géppel tesztelve, valódi gépen még nincs kipróbálva)
- [ ] Hardver: motor, meghajtó, jeladó kiválasztása (lásd a jegyzet 9. pontját)
- [ ] Később: TC-BAS, TC-SC, TC-GEO

## Licenc

[WTFPL](LICENSE)
