# AgIsoStripTill – ISOBUS vezérlő váz sávos lazítóhoz

*[English](README_en.md)*

> ⚠️ **Kiindulási váz, nem kész termék.** PC-n, szimulált géppel végig ki van próbálva. A panelre szánt firmware lefordul, de **valódi panelen és gépen még nem futott**. Nem AEF-tanúsított, és nincs benne biztonsági vészleállítás. Éles munkahengerre csak úgy kösd rá, hogy a hidraulikát külön is el tudod zárni.

**[Kezelési leírás képekkel](docs/hu/README.md):** melyik képernyő és gomb mit csinál, beüzemelés, hibakeresés.

| Főképernyő | Kalibráció | Teszt |
|---|---|---|
| ![](docs/hu/screen_1000.png) | ![](docs/hu/screen_1001.png) | ![](docs/hu/screen_1003.png) |
| **Kimenet** | **Traktor üzenetek** | **Geometria** |
| ![](docs/hu/screen_1002.png) | ![](docs/hu/screen_1004.png) | ![](docs/hu/screen_1005.png) |

## Mit tud

- **3 nyomáskör, CÉL és AKT nyomással.** A nevük Kocsi, Sávtisztító és Lezáró, a `tools/make_pool.py`, az `app.cpp` és a `ddop.cpp` elején írhatók át.
- **CÉL nyomás a főképernyőn, − / + gombbal**, nyomva tartva folyamatosan. Egy lépés 1 bar, legfeljebb 50 baros szenzornál 0,1 bar. A számra koppintva pontos érték is beírható.
- **Bemenet-kalibráció** mind a 4 analóg bemenethez: `bar = (mV − nullpont) / osztó`. A *Nullázás* gomb az éppen mért jelet veszi nullának. A kijelzés 0,1 vagy 1 bar lépésű.
- **Hibahatár alul és felül**, külön pipával és késleltetéssel. A betáp nyomás az AIN3. Az alsó határ csak bekapcsolt szabályzásnál riaszt. A felső határ felett a kör leszabályoz.
- **Tesztoldal:** minden kimenet külön állítható −100 és +100 % között, mellette az összes bemenet élőben. Csak álló gépnél és kikapcsolt szabályzásnál indul, és 60 másodperc tétlenség után magától leáll.
- **Traktor üzenetek:** radar/GPS-, kerék- és kiválasztott sebesség, első és hátsó TLT, hátsó függesztés.
- **TLT fordulat/m²:** `fordulat / (sebesség × munkaszélesség)`, a Task Controllernek is megy.
- **Geometria:** sorok, sortáv, csatlakozás, eltolás. Ebből készül a DDOP, módosítás után újra elküldi.

### Szeleptípusok

| Mód | Mire való | Mit csinál |
|---|---|---|
| Arányos PWM | arányos nyomásszabályzó szelep | addig állítja a PWM-et, amíg jó a nyomás, utána tartja |
| Kétirányú | fel/le szelep | a hiba irányába hajt, a holtsávon belül 0 |
| Impulzus | levegős be/ki szelep | 100 ms megadott %-áig nyit, aztán a megadott ideig vár |

Az ötlet az AOG_RC `PIDmotor`, `PIDvalve` és `TimedCombo` módjából jön, a kód új.

### Task Controller (DDOP)

| Adat | DDI |
|---|---|
| Cél és tényleges nyomás körönként | 365, 366 (Downforce Pressure) |
| TLT fordulat | 390 |
| TLT fordulat/m² | 12 |
| Munkahelyzet, terület, munkaszélesség | 141, 116, 67 |

A fordulat/m²-re nincs külön DDI, ezért az általános „darab/terület” megy ki. A célnyomás a TC-ből is állítható.

## Kipróbálás PC-n, hardver nélkül

Kell hozzá a [Proemion hub](https://github.com/gunicsba/AgIsoStack-plus-plus/tree/gunicsba/proemion-hub/tools/proemion_hub) és az AgIsoVirtualTerminal. Lépésről lépésre: [gunicsba.github.io/ISOBUS/otthoni_proba_hu.html](https://gunicsba.github.io/ISOBUS/otthoni_proba_hu.html)

```
StripTill               a virtuális munkagép, 30002-es port
StripTill --tractor     virtuális traktor: sebesség, TLT, függesztés, 30003-as port
```

A hub 30000–30004-es portjai mind ugyanaz a busz. Programonként egyet használunk: 30000 VT, 30001 TC, 30002 munkagép, 30003 traktor. Átírni így lehet: `--interface 127.0.0.1:<port>`.

A traktor ablakában elég egy gombot nyomni, minden nyomás véletlen lépés: `S`/`s` gyorsít/lassít 0,2–0,4 km/h-val, `P`/`p` TLT fel/le 200–400 fordulattal, `H`/`h` függesztés emel/enged 5–15 %-kal, `0` megáll, `X`/`x` a sebességjel ki/be. A munkagép ablakába parancsot írj, Enterrel: `supply 50` (betáp bar), `ain 0 1500` (mV, −1 = vissza a szimulációra), `sensor 0 0` (szenzorhiba), `din 0 1`, `flow 0 42`.

Fordítás: `cmake -S . -B build && cmake --build build`. Teszt: `build/CoreTests`, a teljes lánc pedig `python tests/end_to_end.py build <proemion_hub.py> out`.

## Panel: ESP32S3 RCv1.7

A lábkiosztás leírása: [AgOpenShop ESP32 Rate board](https://claude.ai/artifact/KNkvet8QCzuHFW9gzfkVGT). Az 1–8. kimenet a szakaszkimenet, a 9. és a 10. az M1 (MOT9) és az M2 (ZONE1).

```sh
cd esp32/components/agisostack
git clone https://github.com/Open-Agriculture/AgIsoStack-plus-plus.git upstream
git -C upstream checkout 7518c62
cd ../agiso_implement
git clone https://github.com/gunicsba/AgIsoImplementBase.git upstream
git -C upstream checkout 47e87c5
cd ../.. && idf.py build flash monitor     # ESP-IDF 5.3
```

- ⚠️ **Teljesen új panelnél** a flash feszültségét előbb egyszer, véglegesen 3,3 V-ra kell égetni (eFuse), különben nem indul. Kérdezd meg, a tieden megvan-e már. Az eszköz hozzá az [Isobus_Esp_Sprayer](https://github.com/davidbalogh92/Isobus_Esp_Sprayer) kiadásában az `RCV17_ELSO_FELTOLTES.zip`.
- A szelepeket csak azután kösd be, hogy a tesztoldalon multiméterrel ellenőrizted a kimeneteket.
- Az ISOBUS-on a panel 120 Ω-os lezárója (H3 jumper) maradjon nyitva.
- Az 1407-es gyártókód az AgIsoStack++ példáié. Próbára jó, eladott géphez saját kód kell.

## Képernyők átírása és képek a leíráshoz

A felület a `tools/make_pool.py`-ban van, magyarul és angolul. Futtatás után nézd meg `vt-render`-rel, ehhez sem CAN busz, sem terminál nem kell. A Windowsos `vt-render-<verzió>-Windows.exe` az [AgIsoVirtualTerminal kiadásai](https://github.com/Open-Agriculture/AgIsoVirtualTerminal/releases) közt van.

```
python tools/make_pool.py
vt-render --pool pool/strip_till_hu.iop --out docs/hu
```

Az `end_to_end.py` a futás közbeni állapotot is elmenti (`live_*.iop`). A leírás képei ebből készülnek, élő értékekkel: `python tools/render_docs.py <vt-render> out docs/hu`.

## Felépítés

| Hely | Tartalom |
|---|---|
| `src/core` | mérés, szelepek, hibák, teszt; ISOBUS és ESP32 nélkül |
| `src/app` | a gép az [AgIsoImplementBase](https://github.com/gunicsba/AgIsoImplementBase) alapra építve: képernyők, saját TC-értékek, TLT és függesztés. A cím, a diagnosztika, a kapcsolatok, a terület és a biztonsági leállás a bázis dolga |
| `src/pc` | PC-s program és a szimulált gép |
| `esp32` | az RCv1.7 panel firmware-e |
| `tools`, `pool`, `include` | képernyőgenerátor és amit készít |

## Licenc

MIT, lásd [LICENSE](LICENSE).
