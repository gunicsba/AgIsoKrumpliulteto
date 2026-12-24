# Firmware (0.1, motorteszt)

ESP32S3 RCv1.7 panelre (16 MB flash, PSRAM nélkül), ESP-IDF + AgIsoStack++. Balogh Dávid vetőgép-firmware-éből
indul ki, lásd [NOTICE](NOTICE).

**Ültetni még nem tud.** Ami kész:

- a VT képernyők és a beállítások (elmentve az NVS-be),
- a **motorteszt**: MOT9 kimenet, fix PWM, amíg a FORGAT nyomva van,
- a jeladó (FLOW1), a munkakapcsoló (WORK1) és az ISOBUS sebesség kijelzése,
- firmware frissítés WiFi-n.

A kalibráció, a próbafutás, a számlálók, a riasztások és az árammérés még nincs kész.
**Áramkorlát sincs**: kis PWM-mel kezdj, a motor tápja legyen biztosítékon keresztül.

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

## Teszt

```sh
clang++ -std=c++17 firmware/tests/test_motor_test.cpp -o test_motor_test.exe && ./test_motor_test.exe
```
