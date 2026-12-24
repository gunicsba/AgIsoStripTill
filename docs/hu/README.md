# Strip-till vezérlő – kezelési leírás

*[English](../en/README.md) · [Vissza a projekthez](../../README_hu.md)*

A vezérlő a művelőkocsik három munkahenger-körének nyomását tartja a beállított értéken. A képernyői a traktor ISOBUS termináljában jelennek meg, külön kijelző nem kell hozzá.

> ⚠️ **Fejlesztés alatt.** Szimulált géppel ki van próbálva, valódi gépen még nem futott. Nincs benne vészleállítás: a hidraulikát és a levegőt mindig el lehessen zárni külön is. Szerelés előtt kapcsold ki a szabályzást, és nyomásmentesítsd a rendszert.

**Tartalom:** [A három kör](#a-három-kör) · [Főképernyő](#főképernyő) · [Munka közben](#munka-közben) · [Hibajelzés](#hibajelzés) · [Bemenet](#bemenet-a-nyomásszenzorok) · [Kimenet](#kimenet-a-szelepek) · [Teszt](#teszt) · [Buszadat](#buszadat) · [Geometria](#geometria) · [Első beüzemelés](#első-beüzemelés) · [Mi a teendő, ha…](#mi-a-teendő-ha)

## A három kör

| Kör | Munkahenger | Hol van | Gyári célnyomás | Szelep kimenete | Nyomásszenzor |
|---|---|---|---|---|---|
| **1 Kocsi** | hidraulikus | elöl fent, a felfüggesztésnél | 60 bar | 9 (M1) | AIN0 |
| **2 Sávtisztító** | hidraulikus | a sávtisztító tárcsa fölött | 60 bar | 10 (M2) | AIN1 |
| **3 Lezáró** | levegős | az oldaltárcsa és a tömörítőkerék között | 4 bar | 1 | AIN2 |

A betáp (tápnyomás) szenzora az AIN3. A gyári értékek a képernyőn átállíthatók.

## Főképernyő

![Főképernyő munka közben](screen_1000.png)

### Egy kör sora

| Elem | Mit jelent |
|---|---|
| Színes kör | a kör állapota, lásd lent |
| % | mennyire hajtja a vezérlő a szelepet. Negatív érték: a másik irányba |
| **CÉL** | a kívánt nyomás. A **−** és **+** gombbal állítható, nyomva tartva folyamatosan. A számra koppintva pontos érték is beírható |
| **AKT** | a szenzorral mért, tényleges nyomás |

Egy gombnyomás 1 bar. Ha a kör szenzora legfeljebb 50 baros, akkor 0,1 bar: ilyen gyárilag a Lezáró.

### Színek

A kör sorában lévő jelzés és a rajzon a munkahenger mindig ugyanazt a színt mutatja.

| Szín | Jelentés |
|---|---|
| ⚪ szürke | a szabályzás ki van kapcsolva |
| 🟢 zöld | a nyomás a célértéken van |
| 🟠 narancs | a nyomás még nem érte el a célt, vagy eltért tőle |
| 🔴 piros | hiba a kör szenzoránál: nincs jel, vagy a nyomás a megadott határon kívül van |

| Kikapcsolva | Kevés a betáp nyomás |
|---|---|
| ![Kikapcsolt állapot](main_off.png) | ![Hiba, a körök narancssárgák](main_fault.png) |

### Alsó rész

| Elem | Mit jelent |
|---|---|
| Betáp | a tápnyomás |
| Sebesség, TLT | a traktor küldi az ISOBUS-on |
| Ford/m² | hány TLT-fordulat jut egy négyzetméterre |
| Munkahelyzet | IGEN, ha a szabályzás be van kapcsolva, a gép dolgozik és halad. Azt, hogy miből tudja, a [Geometria](#geometria) oldalon lehet megadni |
| Terület | a bekapcsolás óta megmunkált terület, amíg a szabályzás be volt kapcsolva. Kikapcsoláskor nullázódik |

### Gombok

| Gomb | Mit csinál |
|---|---|
| **I/O** BE/KI | a nyomásszabályzás be- és kikapcsolása |
| **IN** Bemenet | szenzorok kalibrálása, hibahatárok |
| **OUT** Kimenet | szelepek beállítása |
| **T** Teszt | kimenetek kézi próbája, bemenetek élőben |
| **CAN** Buszadat | mit küld a traktor |
| **X/Y** Geometria | sorok, sortáv, méretek |

A többi oldalról a **<<** Vissza gomb hoz ide.

## Munka közben

1. Indítsd el a traktort, és adj nyomást a gépre. A vezérlő bekapcsoláskor **mindig KI** állapotban indul.
2. Nézd meg a CÉL értékeket, ha kell, állítsd be őket a − és + gombbal.
3. Nyomd meg az **I/O** gombot. A fejlécben **BE** lesz, és a körök narancsról zöldre váltanak, ahogy elérik a célt.
4. A célnyomás menet közben is állítható, a vezérlő rögtön követi.
5. A munka végén kapcsold ki az **I/O** gombbal. Ilyenkor minden kimenet kikapcsol. Hogy a hengerben marad-e nyomás, az a szeleptől függ.

A beállítások a módosítás után 2 másodperccel mentődnek. Ennyit várj, mielőtt elveszed az áramot.

Ha megszakad a kapcsolat a terminállal, a szabályzás magától kikapcsol, mert nem lehetne látni és leállítani. A kapcsolat visszatérése után újra be kell kapcsolni.

A traktor **minden munkagép leállítása** gombja (Stop all implement operations) is kikapcsolja a szabályzást és a kimenettesztet. Amíg be van nyomva, a fejlécben **STOP** látszik. A kimenetteszt akkor is leáll, ha a terminál egy másik gép képernyőjére vált. Felengedés után az **I/O** gombbal kell újra bekapcsolni.

## Hibajelzés

![Hibajelzés](screen_1100.png)

A felső sor megmondja, melyik bemeneten és melyik körben van a hiba, az alsó a mért és a megengedett értéket.

| Hiba | Mit csinál a vezérlő |
|---|---|
| **Nincs szenzorjel** | a kör kimenetét kikapcsolja, mérés nélkül nem szabályoz |
| **Túl nagy nyomás** (`>`) | leszabályoz: az arányos szelepet elengedi, a többit a nyomáscsökkentés irányába hajtja |
| **Túl kicsi nyomás** (`<`) | csak jelez, a szabályzás megy tovább. Csak bekapcsolt szabályzásnál figyeli |

Az **OK** Nyugta gomb visszavisz az előző oldalra. A fejlécben a HIBA addig marad, amíg az ok fennáll. Ha a hiba megszűnik, majd újra jelentkezik, újra figyelmeztet.

A nyomáshatárok gyárilag ki vannak kapcsolva, a [Bemenet](#bemenet-a-nyomásszenzorok) oldalon kell őket bepipálni.

### Nincs sebességjel

![Nincs sebességjel](screen_1101.png)

Akkor jelenik meg, ha bekapcsolt szabályzásnál kiesik a traktor sebességjele. A nyomásszabályzás megy tovább, de a terület és a Ford/m² nem számol, amíg a jel vissza nem jön. Az **OK** Nyugta gombbal eltüntethető, és magától is eltűnik, ha a jel visszajön. Új kiesésnél újra figyelmeztet.

Ha a vezérlő indulása óta még nem jött sebességjel, például műhelyben traktor nélkül, nem riaszt.

## Bemenet: a nyomásszenzorok

![Bemenet](screen_1001.png)

A **<** és **>** gomb vált az AIN0, AIN1, AIN2 és AIN3 (betáp) között.

| Beállítás | Mit jelent |
|---|---|
| Mért jel | a szenzor jele most, millivoltban |
| Nyomás | az ebből számolt nyomás |
| Nullpont (offset) | a jel 0 bar nyomásnál |
| Osztó | hány mV jut 1 barra |
| 0,1 bar kijelzés | bepipálva tizedes, különben egész bar |
| Hiba ez alatt / Hiba e fölött | a két nyomáshatár, külön-külön bekapcsolható |
| Hiba késleltetés | ennyi ideig kell fennállnia a hibának, mielőtt jelez |

**Osztó kiszámítása:** a jel teljes tartománya osztva a szenzor méréshatárával. Egy 0,5–4,5 V-os szenzornál a tartomány 4000 mV:

| Szenzor | Osztó |
|---|---|
| 0–250 bar | 4000 / 250 = **16,0** |
| 0–10 bar | 4000 / 10 = **400,0** |

**Nullázás:** nyomásmentes rendszernél nyomd meg a **0** Nullázás gombot, ekkor a most mért jel lesz a nullpont. Nyomás alatt ne használd, mert minden mérés elcsúszik tőle.

## Kimenet: a szelepek

![Kimenet](screen_1002.png)

A **<** és **>** gomb vált a három kör között.

| Beállítás | Mit jelent |
|---|---|
| Szelep típusa | lásd a következő táblázatot |
| Kimenet száma | 1–8: szakaszkimenet, 9: M1, 10: M2. Minden kör külön kimenetet kapjon |
| Nyomásbemenet (AIN) | melyik szenzor méri a kör nyomását |
| Arány (Kp) | milyen erősen reagál az eltérésre |
| Integrálás (Ki) | milyen gyorsan szünteti meg a maradék eltérést |
| Holtsáv | ekkora eltérésnél már nem avatkozik be |
| PWM minimum | ennél kisebb jellel nem hajtja a szelepet (ahol a szelep már mozdul) |
| PWM maximum | a legnagyobb jel |
| Impulzus | a 100 ms-os ablak hány %-áig nyit |
| Szünet utána | ennyit vár a következő impulzus előtt |

| Szelep típusa | Mikor kell | Ami számít nála |
|---|---|---|
| **Arányos PWM** | arányos nyomásszabályzó szelep | Kp, Ki, holtsáv, PWM minimum és maximum |
| **Kétirányú** | külön nyomásnövelő és -csökkentő irány | Kp, Ki, holtsáv, PWM minimum és maximum |
| **Impulzus** | be/ki szelep, jellemzően levegőhöz | holtsáv, PWM maximum, impulzus, szünet |

**Ha a nyomás ingadozik a cél körül:** csökkentsd a Kp-t és a Ki-t, vagy növeld a holtsávot. Impulzusnál rövidebb impulzus vagy hosszabb szünet segít. **Ha túl lassan éri el a célt,** fordítva. Egyszerre csak egy értéket módosíts.

## Teszt

![Teszt](screen_1003.png)

Itt egyenként kipróbálhatók a kimenetek, és élőben látszik minden bemenet.

> ⚠️ A tesztben a hengerek a nyomástól függetlenül mozoghatnak. Senki ne álljon a gép közelében.

1. Állj meg, és a főképernyőn kapcsold ki a szabályzást. Különben a teszt nem indul.
2. Nyomd meg az **I/O** gombot, a fejlécben TESZT jelenik meg.
3. Írj be egy értéket −100 és +100 % között a kimenethez. A negatív érték a másik irány.
4. A **0** Mind 0 gomb minden kimenetet lekapcsol.

A teszt leáll, ha elindul a gép, ha 60 másodpercig nem módosítasz semmit, vagy ha kilépsz az oldalról.

A jobb oldalon az AIN0–AIN3 a szenzorok nyers jele, a WORK1, BIN1 és BIN2 a kapcsolóbemenet (zöld: aktív), a FLOW1 és FLOW2 az impulzusbemenet frekvenciája.

## Buszadat

![Buszadat](screen_1004.png)

Azt mutatja, mit küld a traktor. **Zöld:** friss adat érkezik. **Szürke:** nem érkezik, ilyenkor az érték 0.

- **Használt sebesség:** a vezérlő a traktor által választott sebességet veszi. Ha az nincs, a radar/GPS, végül a kerék sebességét.
- **TLT:** a hátsó számít, ha az nem érkezik, akkor az első.
- **Task Controller:** OK, ha a terminál feladatkezelője csatlakozott.

A nyomásszabályzás a traktor adatai nélkül is működik. A terület, a Ford/m² és a munkahelyzet nem.

## Geometria

![Geometria](screen_1005.png)

| Beállítás | Mit jelent |
|---|---|
| Sorok száma, Sortáv | ebből számolja a munkaszélességet |
| Csatlakozás | hogyan kapcsolódik a gép a traktorhoz |
| Hátra: csatlakozástól | a csatlakozási pont és a művelőeszközök távolsága |
| Oldalra (jobb +) | oldalirányú eltolás, jobbra pozitív |
| Munkahelyzet jele | **Mindig:** haladáskor dolgozik. **WORK1 kapcs.:** a gépre szerelt kapcsoló. **Függesztés:** a traktor hátsó függesztésének jele |

Az új méreteket a Task Controller és a területszámláló akkor kapja meg, amikor kilépsz az oldalról, vagy azonnal a **TC** TC-nek gombbal. Bekapcsolt szabályzásnál megvárja a kikapcsolást.

A Task Controller a körök cél- és tényleges nyomását, a területet és a TLT adatait látja, és a célnyomást át is állíthatja, például kijuttatási térképről.

## Első beüzemelés

1. **Szelepek nélkül:** kösd be a panelt és a szenzorokat, és nézd meg, hogy megjelenik-e a főképernyő.
2. **Bemenet:** állítsd be mind a négy szenzor osztóját, majd nyomásmentes állapotban nullázd őket.
3. **Kimenet:** add meg körönként a szelep típusát, a kimenet és a szenzor számát.
4. **Teszt:** multiméterrel ellenőrizd a kimeneteket, és csak ezután kösd be a szelepeket.
5. **Teszt, kis nyomással:** nézd meg körönként, hogy a jó henger mozdul-e, és pozitív értéknél nő-e a nyomás. Kétirányú és impulzus szelepnél a negatív értéknek csökkentenie kell.
6. **Bemenet:** kapcsold be a hibahatárokat. A felső a henger és a tömlők megengedett nyomása alatt legyen.
7. **Geometria:** add meg a méreteket.
8. **Főképernyő:** kis célnyomással kapcsold be a szabályzást, és fokozatosan emeld.

## Mi a teendő, ha…

| Jelenség | Mit nézz meg |
|---|---|
| nem jelenik meg a gép a terminálon | tápfeszültség, ISOBUS csatlakozó. Várj fél percet, majd indítsd újra a terminált |
| nem kapcsol be a szabályzás | fut-e még a teszt, STOP látszik-e a fejlécben |
| bekapcsoltam, de narancssárga marad | elég-e a betáp nyomás, jó-e a kimenet és a szenzor száma |
| a nyomás a céltól ellenkező irányba megy | fel van-e cserélve a szelep két vezetéke |
| 0 bar nyomásnál is mutat valamennyit | nullázd a szenzort nyomásmentes állapotban |
| nem indul a teszt | áll-e a gép, ki van-e kapcsolva a szabályzás |
| 0 a sebesség vagy a TLT | a Buszadat oldalon szürke-e. Ha igen, a traktor nem küldi |
| nem nő a terület | be van-e kapcsolva a szabályzás, halad-e a gép, jó-e a „Munkahelyzet jele” beállítás |

## Kipróbálás gép nélkül

A vezérlő Windowson is fut, szimulált hidraulikával, ugyanezekkel a képernyőkkel. Leírás: [ISOBUS otthoni próba](https://gunicsba.github.io/ISOBUS/otthoni_proba_hu.html).
