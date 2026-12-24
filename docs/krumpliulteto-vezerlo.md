# ISOBUS krumpliültető vezérlő – tervezési jegyzet

## 1. Áttekintés

Saját ISOBUS implement ECU egy krumpliültetőhöz.

| Elem | Darab | Szerep |
|---|---|---|
| Villanymotor | 1 | Az adagoló (csészesor) hajtása – minden sort egy motor hajt |
| Munkakapcsoló | 1 | Gép leengedve = dolgozik |
| Forgásjeladó | 1 | Motor/tengely pozíció és fordulatszám |

**Felhasználói bemenet:** tőtávolság (cm).

**Hatókör most:** VT kliens + sebesség/távolság olvasás a buszról. **Section Control nincs**, Task Controller nincs (később bővíthető, lásd 8. pont).

---

## 2. Szabályzási elv: távolságkövetés („elektronikus fogaskerék”)

Sebességkövetés helyett a megtett távolsághoz kötjük a motor pozícióját.

- **Sebességalapú** (csak fordulatszám-szabályzás): egyszerű, de gyorsításnál/lassításnál/megállásnál a hiba halmozódik, kis sebességnél a sebességjel zajos és késik.
- **Távolságalapú** (pozíciókövetés): a hiba nem halmozódik, megállás → újraindulás után pontosan folytatja. **Ezt választjuk.**

### 2.1 Képletek

```
impulzus_per_csésze  : jeladó-impulzus egy csészére, kalibrációval mérve (5.1 pont)
tőtáv [m]            : felhasználói beállítás
v [m/s]              : kiválasztott sebességforrás
d [m]                : megtett távolság (munkakapcsolóval kapuzva)

cél_pozíció [imp]    = d / tőtáv * impulzus_per_csésze
előcsatolás [imp/s]  = v / tőtáv * impulzus_per_csésze
```

### 2.2 Szabályzó struktúra

```
ff       = v / tőtáv * impulzus_per_csésze
pos_err  = cél_pozíció - tényleges_pozíció
pos_err  = clamp(pos_err, -max_lemaradás, +max_lemaradás)
n_cél    = ff + Kp_pos * pos_err

belső hurok: PI(n_cél - n_tényleges) -> PWM
```

- Minden pozíció és fordulat jeladó-impulzusban értendő; a `max_lemaradás` csészében van megadva, impulzusra
  `* impulzus_per_csésze` szorzással váltjuk.
- Az **előcsatolás** végzi a munka nagy részét, a pozícióhurok csak korrigál.
- A **clamp** megakadályozza, hogy elakadás/leállás után a motor egyszerre próbálja behozni a lemaradást (gumók egymásra kerülnének).
- Ha `|pos_err|` tartósan eléri a `max_lemaradás` értéket → **riasztás**, a többletet el kell dobni (a cél pozíciót a tényleges közelébe húzni).

### 2.3 Hasznos származtatott értékek

```
tő/ha     = 10000 / (sortáv [m] * tőtáv [m])
tőtáv [m] = 10000 / (sortáv [m] * tő/ha)
```

A belső rátát érdemes **tő/ha-ban** tárolni, a tőtáv csak megjelenítés és bevitel – így egy későbbi TC-GEO nem igényel átírást.

---

## 3. Sebesség- és távolságforrás (ISOBUS)

Prioritási sorrend:

| Prioritás | Üzenet | PGN | Megjegyzés |
|---|---|---|---|
| 1 | Machine Selected Speed | 0xF022 (61474) | Traktor által választott forrás, van benne halmozott távolság és irány |
| 2 | Ground-based Speed and Distance | 0xFE48 (65096) | Radar / GNSS |
| 3 | Wheel-based Speed and Distance | 0xFE49 (65097) | Csúszik – csak végső tartalék |

Kezelendő:

- **Felbontás:** sebesség 0,001 m/s, távolság 0,001 m (ellenőrizni az adott traktoron).
- **Érvénytelen érték** (0xFFFF / 0xFFFFFFFF, ill. a „not available” tartomány) → forrás kiesett.
- **Távolság-átfordulás:** a halmozott távolság számláló átfordul, mindig **különbséget** számolj (`Δd = d_most - d_előző`, előjeles, átfordulással).
- **Időtúllépés:** ha egy forrás ~300–500 ms-ig nem jön, válts a következőre; ha egyik sincs → motor áll + riasztás.
- **Csak sebesség van, távolság nincs:** integráld a sebességet (`d += v * dt`) – még mindig jobb, mint a puszta sebességkövetés.
- **Állás-holtsáv:** pl. `v < 0,3 km/h` → v = 0, különben a GNSS-zaj „csöpögtet” gumót.
- **Irány:** hátramenetnél ne ültessen (MSS irány bit, ha elérhető).

---

## 4. Munkakapcsoló és a „dolgozik” állapot

A „dolgozik-e” döntést **egy helyen**, egy függvényben számoljuk:

```
dolgozik = munkakapcsoló_lent && v > v_min && sebességforrás_érvényes && !riasztás_tiltó
```

- `dolgozik == false` → a távolság **nem** növeli a cél pozíciót, a motor áll.
- Később ide kerül be a TC-ből jövő section állapot is.
- Munkakapcsoló pergésmentesítése (debounce, pl. 50–100 ms).
- **Fordított bekötés:** Beállítások → Munkakapcsoló: NORMÁL (zárt érintkező = leengedve) vagy FORDÍTOTT. A
  fordítás a pergésmentesítés után, egy helyen történik; a főképernyő és minden logika már a fordított értéket
  látja. Beállításkor: leengedett gépnél a főképernyőn LENT kell látszódjon, ha FENT, akkor FORDÍTOTT kell.

### 4.1 Indulás / megállás section control nélkül

- **Emeléskor** a pozícióhibát **befagyasztjuk**, nem nullázzuk → visszaengedéskor pontosan onnan folytatja, nincs dupla vagy kihagyott gumó a forduló után.
- Opcionális paraméter: **indulási előretolás** (néhány cm vagy csésze), ha a szélen kell korrekció.

---

## 5. Forgásjeladó

- Lehetőleg a **motortengelyen** (hajtómű előtt) → nagy felbontás a pozícióhurokhoz.
- Kalibráció: `impulzus_per_csésze` mérése, lásd 5.1. Áttételt és csésze/fordulat értéket nem kérünk be, a mért
  érték ezeket kiváltja (és a láncos csészesor pontatlanságát is benne méri). Kézzel is beírható.
- **Elakadás / láncszakadás figyelés:**
  - nagy PWM, de nincs impulzus → elakadás
  - impulzus van, de a terhelés (áram) gyanúsan kicsi → lánc/hajtás szakadás (ha van áramméréses adat)
- **Nehezedő hajtás:** ha azonos fordulatszámhoz egyre nagyobb PWM és áram kell → kopás, szennyeződés, beszorulás
  előjele. A VT-n a fordulat, a PWM és az áram egymás mellett látszik; később figyelmeztetés is lehet belőle
  (pl. tanult PWM/áram–fordulat görbéhez képest).

### 5.1 Csészesor kalibráció (impulzus / csésze)

A VT-n léptetve forgatjuk a csészesort, N csészét számolunk. A pontosságot csak az dönti el, mennyire pontosan
áll a csésze a jelnél az elején és a végén; ez a hiba N-nel osztva jelenik meg csészénként.

1. **N megadása** (10–100, alapérték 20). Ha kiderül, hány csésze van a csészesoron, és belefér a tartományba,
   N legyen a teljes kör: így a csészék közti távolság egyenetlensége és a lánc nyúlása teljesen kiesik.
2. **Ráállás:** LÉPTET (nyomva tartva lassan forog, elengedésre azonnal áll) és FINOM (lenyomásonként egy kis
   lépés), amíg egy csésze a jelhez (pl. kiejtési pont vagy festett jel) nem ér. **NULLA** → impulzusszámláló = 0.
3. **Forgatás:** START → lassan forog. Ha van korábbi érték, abból becsüli a megtett csészéket, és kb.
   N − ½ csészénél magától megáll; ha nincs, a user állítja meg (STOP).
4. **Befejezés:** FINOM léptetéssel az N-edik csésze a jelhez, majd **MENTÉS**: `impulzus_per_csésze = impulzus / N`
   (0,01 felbontással tárolva).

Szabályok:

- A jelhez **mindig előre haladva** állunk rá (lánc / fogaskerék holtjáték). Túlfutásnál vissza a jel elé, és újra előre.
- **Elszámolt csésze szűrése:** ha az új érték a régitől kb. `1/N`-nel tér el (N = 20 → kb. 5 %), az nagy
  valószínűséggel egy csésze elszámolás, nem valós változás → rákérdezés mentés előtt. A VT mutatja a régi és az új
  értéket, és az eltérést %-ban.
- Csak álló gépnél (v = 0) és felemelt munkakapcsolónál engedélyezett; bármelyik feltétel megszűnése → motor áll,
  a kalibráció megszakad.
- A kalibráció a **motortesztnél beállított PWM-mel** forgat, szabályzó és áramkorlát nélkül (a MOT9 áramát nem
  mérjük). Ezért előbb a motorteszten kell lassú, de biztosan induló PWM-et beállítani. 2 s impulzus nélkül →
  elakadás riasztás.
- FINOM: az eddigi impulzus/csésze huszada. Hátrafelé nem tud forogni, túlfutás után a következő csészére kell
  ráállni, és újra NULLA.
- A rákérdezés `0,5/N` eltéréstől jön: a MENTÉS-t még egyszer meg kell nyomni.

### 5.2 Próbafutás (cél km/h és tőtáv)

A motor úgy forog, mint ültetéskor, csak a megtett távolság szimulált. Így álló gépen kiderül, hogy a hajtás bírja-e
a tervezett sebességet és tőtávot, és be lehet hangolni a szabályzót.

- **Megadható:** cél sebesség (0,5–20 km/h, 0,1 felbontás) és cél tőtáv (10–80 cm). A tőtáv a képernyő
  megnyitásakor a főképernyő cél tőtávját veszi át.
- **START:** lágyindítás, utána a teljes szabályzó fut (előcsatolás + pozícióhurok + PI, 2.2 pont), a cél pozíció a
  szimulált `d += v * dt` távolságból jön. **STOP:** a motor úgy áll meg, mint a gép felemelésekor.
- **+/− km/h** softkey: futás közben 0,5 km/h lépéssel állítja a sebességet (gyorsítás/lassítás próbája).
- **Kijelzés:** csésze/s és fordulat cél és tényleges, PWM, áram, pozícióhiba, szimulált út, és a **becsült max.
  sebesség** (`v * PWM_max / PWM`, durva becslés, mert a súrlódás nem arányos). Ha a PWM tartósan a maximum
  közelében van, vagy a pozícióhiba nő, az üzenetsor jelzi: a hajtás nem bírja ezt a sebességet/tőtávot.
- Ugyanazok a feltételek, mint a kalibrációnál: álló gép, felemelt munkakapcsoló, bármelyik megszűnése → STOP.
  Üres tartállyal, vagy a kiejtett gumót fel kell fogni.
- Riasztások itt is élnek: elakadás (kb. 1 s impulzus nélkül), nagy lemaradás (3 s a határon). Motor hiba jelzés nincs.
- A belső PI hibája a 10 csésze/s százalékában értendő: `Kp` = PWM % / sebességhiba %, `Ki` ugyanez másodpercenként.
- A fordulat és az áram 0 marad: a motorfordulatonkénti impulzus nem ismert, az áramot nem mérjük.
- 2300 imp/s fölött nem indul, mert a jeladó bemenet kb. 2,5 kHz-ig számol pontosan.

### 5.3 Motorteszt (fix PWM, nyomva tartásra)

A legegyszerűbb hajtáspróba, szabályzó nélkül: első bekapcsoláskor, a bekötés ellenőrzésére és a **minimum PWM**
megkeresésére (amitől a terhelt csészesor egyáltalán elindul; ez kell majd a szabályzó holtsáv-kompenzációjához).

- **PWM:** beviteli mező (0–100 %, 0,1 felbontás), a **PWM +/−** softkey 1 %-ot lép.
- **FORGAT:** a motor a beállított PWM-mel forog, **amíg a gomb nyomva van** (Soft Key Activation pressed / held),
  felengedésre (released) azonnal áll. Biztonsági leállás akkor is, ha 500 ms-ig nem jön held üzenet (elveszett
  released), és a képernyő elhagyásakor.
- **Kijelzés:** állapot (ÁLL / FOROG), a ténylegesen kiadott PWM, a jeladó imp/s, a képernyő megnyitása óta számolt
  impulzus (ebből látszik, hogy egyáltalán mozdul-e) és a csésze/s. A jeladó egycsatornás, irányt nem mutat.
- **Minimum PWM keresése:** alacsony PWM-ről indulva FORGAT, ha nem indul, PWM + és újra, amíg el nem indul.
- **A munkakapcsolót nem figyeli** (padon, gép nélkül is használható). **Áramkorlát nincs**: a MOT9 kimenet áramát a panel
  nem méri (a GPIO14 árammérő a Cytron-kimeneten van), kis PWM-mel kell kezdeni.

---

## 6. VT felület (minimális)

### Munkaképernyő
- Cél tőtáv (cm) – bevitel
- Tényleges tőtáv (cm), számolt tő/ha
- Sebesség + forrás (MSS / Ground / Wheel / nincs)
- Munkakapcsoló állapot
- Motor állapot, fordulatszám (1/min), kimenő PWM (%, 0,01 felbontás), motoráram (A)
- Számlálók: terület (ha), gumószám (napi / összes, nullázható)

### Beállítások / kalibráció
- Sortáv, sorok száma (területszámításhoz)
- `impulzus_per_csésze` (0,01 felbontás, kalibrációval mérve vagy beírva)
- Kalibráció képernyő: lépésjelző, N, számolt impulzus, becsült megtett csésze, új és régi érték, eltérés %;
  softkey-ek: LÉPTET, FINOM, NULLA, START/STOP, MENTÉS
- Próbafutás képernyő (5.2): cél km/h és tőtáv, cél/tényleges csésze/s és fordulat, PWM, áram, pozícióhiba,
  szimulált út, becsült max. sebesség; softkey-ek: +/− km/h, START/STOP
- Motorteszt képernyő (5.3): PWM bevitel, állapot, kiadott PWM, jeladó imp/s, impulzus, csésze/s; softkey-ek:
  PWM +/−, FORGAT (nyomva tartásra)
- Munkakapcsoló: NORMÁL / FORDÍTOTT
- Szabályzó paraméterek (`Kp_pos`, PI erősítések, `max_lemaradás`) – szerviz szint
- Indulási előretolás
- Sebesség-holtsáv

### Riasztások
- Elakadás
- Nagy lemaradás (`max_lemaradás` elérve)
- Nincs sebességjel
- Motor túláram / meghajtó hiba

### Softkey-ek
- Számláló nullázás
- Tőtáv +/- lépés

AUX-N funkciók (opcionális): tőtáv +/-.

---

## 7. Biztonság / hibakezelés

- Bármely tiltó riasztás → motor áll.
- Busz-kiesés (nincs sebesség) → motor áll, riasztás.
- Forgatásos kalibráció és próbafutás csak álló gépnél és felemelt munkakapcsolónál.
- Motorteszt: csak nyomva tartott FORGAT gombbal forog, a munkakapcsolót nem figyeli (5.3).
- Motor indulási áramkorlát, lágyindítás.

### 7.1 Firmware frissítés (OTA, WiFi)

A firmware-nek **mindenképp** frissíthetőnek kell lennie WiFi-n keresztül (OTA), hogy a gépre szerelt dobozt ne
kelljen USB-hez kibontani.

- Az ESP32-S3 saját WiFi-jét használja (az Ethernet és a CAN mellett). Kétpartíciós OTA séma (`ota_0` / `ota_1`),
  így egy félresikerült frissítés után a régi képre lehet visszaállni (rollback, ha az új kép nem jelzi magát jónak).
- Frissítés csak álló motornál; OTA alatt a motor nem indítható.
- Most: saját WiFi hálózat (KRUMPLI-XXXX), mindig bekapcsolva, közös jelszóval. Nyitott: élesben is mindig fusson-e,
  és legyen-e panelenként külön jelszó.

---

## 8. Későbbi bővítés (most NEM része)

1. **TC-BAS** – összesítők (terület, gumószám) a TC felé, minimális DDOP egy elemmel.
2. **TC-SC** – egy section (az egy motor miatt az egész szélesség), be/kikapcsolási késleltetések és elem-offszetek a DDOP-ban; a csésze → lerakási pont úthossza ide kerül.
3. **TC-GEO** – ráta tő/ha-ban (setpoint count per area), a belső tőtáv ebből számolva.

---

## 9. Nyitott kérdések

- [ ] Motor típusa, feszültség, meghajtó (áramméréssel?)
- [ ] Jeladó helye és felbontása
- [ ] Csészék száma a csészesoron (N alapértékéhez: egy teljes kör, ha 10–100 közé esik)
- [ ] Hol legyen a kalibrációs jel (kiejtési pont vagy festett jel)?
- [ ] Sortáv, sorszám
- [ ] OTA: mindig bekapcsolt WiFi vagy szerviz mód, panelenkénti jelszó (7.1)
- [ ] A motor áramának mérése (a MOT9 kimenetén nincs árammérő)
- [ ] Szükség van-e kézi sebességforrásra (pl. saját radar / GNSS) nem ISOBUS traktorhoz?
