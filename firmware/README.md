# Firmware (0.1.2, motorteszt, kalibráció, próbafutás)

ESP32S3 RCv1.7 panelre (16 MB flash, PSRAM nélkül), ESP-IDF + AgIsoStack++ + [AgIsoImplementBase](https://github.com/gunicsba/AgIsoImplementBase). Balogh Dávid vetőgép-firmware-éből
indul ki, lásd [NOTICE](NOTICE).

**Ültetni még nem tud.** Ami kész:

- a VT képernyők és a beállítások (elmentve az NVS-be),
- a **motorteszt**: MOT9 kimenet, fix PWM, amíg a FORGAT nyomva van,
- a **kalibráció** (impulzus / csésze N csészén),
- a **próbafutás**: a szabályzó szimulált távolságot követ, adott km/h-val és tőtávval,
- a jeladó (FLOW1), a munkakapcsoló (WORK1) és az ISOBUS sebesség kijelzése,
- firmware frissítés WiFi-n.

A számlálók, a fordulatszám kijelzése és az árammérés még nincs kész (ezek 0-t mutatnak). Riasztás csak a
kalibráció és a próbafutás alatt van (elakadás, nagy lemaradás).
**Áramkorlát sincs**: kis PWM-mel kezdj, a motor tápja legyen biztosítékon keresztül.

## Felépítés

| Fájl | Szerep |
|---|---|
| `src/planter.*` | A gép: az `agiso::Implement` megvalósítása (gombok, képernyők, motorteszt, kalibráció, próbafutás) |
| `src/calibration.hpp`, `test_run.hpp`, `motor_test.hpp`, `jam.hpp`, `pulse.hpp` | Tiszta logika, hardver nélkül tesztelhető |
| `src/screen.*` | Értékek küldése a terminálra: csak ami változott |
| `src/hal.hpp` | Amit a gép a paneltől kér; itt a `board_io`, PC-n a szimulált gép adja |
| `src/main.cpp`, `ota_web.*`, `storage.*` | Indítás, WiFi frissítés, beállítások mentése |

A motor csak akkor foroghat, ha a base engedi (`in.service`): ezt minden mozgásnál a kezelő gombnyomása kéri
(`begin_service()`), és elveszi a terminál vagy a cím elvesztése, a terminál maszkhibája, a traktor közös STOP gombja
(*Stop all implement operations*), a 0,5 km/h feletti sebesség, kalibrációnál és próbafutásnál az is, ha a terminál
másik gépet mutat. Nyomva tartott gombnál 300 ms jel nélkül elengedettnek számít. Magától semmi nem indul újra.

A sebességjel hiánya most nem állítja meg a gépet, hogy asztalon, traktor nélkül is lehessen próbálni. Az ültetésnek
ezt magának kell figyelnie.

## Bekötés

| Jel | Sorkapocs | GPIO |
|---|---|---|
| Motor | MOT9 (TB67H451, kb. 3,5 A csúcs), nagyobb motorhoz külső Cytron a H2-n: PWM = GPIO 5, DIR = GPIO 4 | 5, 4 |
| Jeladó | FLOW1, legfeljebb 2,5 kHz | 21 |
| Munkakapcsoló | WORK1 | 40 |
| ISOBUS | P3: 1 = CAN_L, 2 = CAN_H; H3 jumper (120 Ω) meglévő buszon nyitva | TX 17, RX 16 |

## Fordítás és feltöltés

> ⚠️ **Feltöltés előtt cseréld le a WiFi jelszót!** Az alapértelmezett `krumpli2026` nyilvános (benne van ebben a
> repóban), és aki csatlakozik a hálózatra, az új firmware-t is feltölthet a panelre. A
> [platformio.ini](platformio.ini) `KRUMPLI_WIFI_PASSWORD` sorában írd át, 8–63 ékezet nélküli karakterre
> (rövidebbel a WiFi nem indul el), és a saját jelszavadat ne commitold.
> OTA frissítésnél is a sajátoddal fordíts, különben a panel visszaáll a feltöltött firmware-ben lévő jelszóra.

```sh
cd firmware
pio run                 # .pio/build/rcv17_16mb/firmware.bin
pio run -t upload       # USB-n
```

Nyers panelen az első feltöltés előtt a flash feszültségét eFuse-zal 3,3 V-ra kell égetni (egyszeri,
visszafordíthatatlan). Leírás: a vetőgép repó `docs/HARDVER_RCV17_HU.md` fájlja.

## Frissítés WiFi-n (OTA)

1. Csatlakozz a **KRUMPLI-XXXX** hálózatra, jelszó: amivel fordítottad (alapból `krumpli2026`, lásd fent).
2. Nyisd meg: <http://192.168.4.1>, válaszd ki a `firmware.bin` fájlt, Feltöltés.

Csak álló gépnél indul, és frissítés közben a motor nem forgatható. Ha az új firmware nem tudja elindítani a WiFi-t
vagy a webet, a következő újraindításkor a panel visszaáll az előzőre.

A partíciós tábla ugyanaz, mint a vetőgépé, ezért a két firmware OTA-val cserélhető egymásra (itt a `firmware.bin`, ott
a `..._OTA.bin`). A beállításaik külön vannak.

## Kipróbálás a panelen

Kell hozzá ISOBUS terminál, motor és jeladó. A munkakapcsoló FENT, a gép áll; asztalon sebességjel nem kell.
Legyen kéznél a motor tápjának kapcsolója.

1. **MOTOR:** kis PWM-ről indulva keresd meg, amivel a motor biztosan elindul. Az impulzusnak közben nőnie kell. Ezt a
   PWM-et hagyd beállítva, a kalibráció is ezzel forgat.
2. **KALIBR.:** LÉPTET / FINOM, NULLA, START, majd FINOM és MENTÉS. A START N − ½ csészénél áll meg az eddigi érték
   szerint; ha az rossz volt, START-tal folytatható, STOP-pal állítható meg.
3. **PRÓBA:** kis sebességgel kezdd (1-2 km/h), START, majd + km/h. STOP-ra, a gép leengedésére, elindulására vagy a
   képernyő elhagyására a motor megáll, és magától nem indul újra.
4. Próbáld ki a leállásokat is: munkakapcsoló LENT, jeladó kihúzva (1-2 s után ELAKADÁS), másik képernyő.

A kalibráció és a próbafutás START után gombnyomás nélkül forgat. Ha a terminál kapcsolata megszakad, a motor csak
az időtúllépés után, néhány másodperccel később áll meg.

## Teszt (PC)

```sh
for t in motor_test calibration test_run messages; do
  clang++ -std=c++17 firmware/tests/test_$t.cpp -o test_$t.exe && ./test_$t.exe
done
```
