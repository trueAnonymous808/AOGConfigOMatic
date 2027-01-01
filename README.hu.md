# AOGConfigOMatic

[English](README.md) · **Magyar** · [Русский](README.ru.md)

Segédprogram, amellyel könnyen felírhatod a firmware-t a Teensyre, és beállíthatod a vevőt (F9P vagy UM982) az AgOpenGPS-hez.
A program maga angol nyelvű, ezért a gombok neve itt is angolul áll.

[![Build and release](https://github.com/lansalot/AOGConfigOMatic/actions/workflows/main.yml/badge.svg)](https://github.com/lansalot/AOGConfigOMatic/actions/workflows/main.yml)

> **Ez az AOGConfigOMatic AgOpenGPS-es változata.** Az eredeti firmware-ek mellett módosítottak is vannak benne, a
> [`Firmwares/AgOpenGPS-OTA-RawGNSS`](Firmwares/AgOpenGPS-OTA-RawGNSS) mappában: AgOpenGPS-firmware-ek Teensyre (AIO v4, AIO v2.5,
> CANBUS All-In-One és CommonRail, Keya). Mindegyik bármelyik vevővel működik (F9P vagy UM982, egy vagy két antenna, menet közben
> ismeri fel), és az AgIO kedvéért többet tud: küldi a vevő nyers méréseit az AgOpenGPS TDCP-jéhez, Etherneten át beállítja a vevőt
> (UM982, u-blox F9P), kezeli az UM982 kétantennás irányát, és az AgIO Etherneten át tudja frissíteni (az első, USB-s felírás után).
> Egyébként úgy működnek, mint az eredetiek. A forrásuk és a fordító szkriptjük (GPL-3.0) a [`FirmwareSource`](FirmwareSource)
> mappában van. A programban külön lapjuk van, az **OTA & RawGNSS** (az eredetiek a Teensy lapon maradtak). Az AgIO modul
> konfigurátora innen tölti le őket, a többi firmware-t pedig az eredeti repóból, a
> [lansalot/AOGConfigOMatic](https://github.com/lansalot/AOGConfigOMatic) címről.
>
> A második készlet, a [`Firmwares/AgOpenGPS-OTA`](Firmwares/AgOpenGPS-OTA) (**OTA** lap), az eredeti kód, amelyhez csak az
> Ethernetes frissítés van hozzáadva: AIO v4, AIO v2.5, CANBUS All-In-One és CommonRail, Keya, `... (OTA)` néven.
> **A `Keya (OTA)` csak két antennával működik;** egy antennához a `Keya (OTA & RawGNSS)` való.

Mindenekelőtt teljes elismerés a https://github.com/luni64/TeensySharp projektnek ezért a kiváló könyvtárért, amellyel nagyon
egyszerű a Teensy írása! És Jaap van den Handelnek a kiváló F9P-beállító kódjáért!

A [Releases](https://github.com/trueAnonymous808/AOGConfigOMatic/releases) oldalról töltsd le a legújabbat. Az egészet csomagold ki egy
külön mappába, és indítsd el az `AOGConfigOMatic.exe` programot. Az eredeti program, az OTA lapok nélkül, itt van:
[lansalot/AOGConfigOMatic](https://github.com/lansalot/AOGConfigOMatic/releases).

## Miért készült

Sokaknak gondjuk volt a TeensyDuino egyes változataival (az 1.57-nél újabbaktól a Teensy folyton újraindult), és azzal is, hogy
megtalálják a helyzetükhöz illő firmware-t. Az F9P beállítását is könnyű elrontani, mert az u-center néha nem a legbarátságosabb program.

# A vevő beállítása

**Vedd ki a vevőt a panelből, és kösd USB-vel közvetlenül a számítógépre.** Előbb zárd be az AgIO-t és az u-centert: egy portot
egyszerre csak egy program használhat.

1. Nyisd meg a vevőd lapját: **Ublox** (ZED-F9P) vagy **UM982**.
2. Válaszd ki a portját. Ha a program indítása után dugtad be, nyomd meg a **Rescan Ports** gombot.
3. Nyomd meg a **Connect** gombot. A program magától végigpróbálja a szokásos sebességeket, és megmondja, milyen vevőt talált.
4. Csak F9P-nél: a firmware 1.13-as legyen (jobb felül zöld). Ha nem az, nyomd meg a **Flash firmware** gombot, és várj. Ez néhány
   perc, és a kábelt közben nem szabad kihúzni. Utána a program megkérdezi a vevőtől, melyik firmware fut rajta.
5. Válaszd ki, hogyan használod a vevőt (egy antenna, vagy a kettő közül melyik), majd nyomd meg a **Configure** gombot.

A program minden beállításnál megvárja a vevő saját válaszát. A végén megmondja, hányat fogadott el, és hogy el vannak-e mentve,
megnevezi, amelyiket a vevő visszautasította, és felsorolja, milyen pozícióüzeneteket küld most, mindegyikből másodpercenként körülbelül
10-et. Ha azt írja, hogy **NOT saved** (nincs elmentve), vagy hogy a vevő nem válaszol, semmi nem romlott el: nézd meg a kábelt és
a tápot, csatlakozz, és állítsd be újra.

Két F9P vevőnél csináld meg ugyanezt a másikkal is. Ha bejelölöd a **Show messages** négyzetet, mindent látsz, amit a vevő küld.

# Firmware felírása a Teensyre

1. Dugd be a Teensyt USB-n; magától megjelenik a listában.
2. Nyisd meg a lapot, amelyiken a kívánt firmware van (**Teensy**: az eredetiek, **OTA & RawGNSS**, **OTA**), és válaszd ki.
3. Nyomd meg a **Program!** gombot, és ne nyúlj a kábelhez, amíg ki nem írja: *Finished programming*.

Ha nem sikerül, zárd be az Arduino IDE-t, nyomd meg a fehér gombot a Teensyn, és próbáld újra.

## Saját firmware-fájl

Nyomd meg az **Own .hex file...** gombot, és válaszd ki a fájlt a számítógépen bárhonnan. A program melletti `Firmwares` mappába
másolt fájlok is bekerülnek a listába (nyomd meg a **Rescan** gombot). A sérült vagy csonka fájlt a program visszautasítja, mielőtt
bármit írna.

# Az AgOpenGPS telepítése

Az **AgOpenGPS** lap felsorolja a kiadásokat, letölti a kiválasztottat, és kicsomagolja az általad kijelölt mappába. A felső listával
válthatsz az ezekhez az OTA firmware-ekhez tartozó AgOpenGPS és az eredeti között. Előbb zárd be az AgOpenGPS-t és az AgIO-t: amíg
futnak, a program semmit nem módosít.

# Fordítás és tesztelés

A `run-tests.ps1` lefordítja a programot és lefuttatja a tesztjeit; vevő vagy Teensy nem kell hozzájuk.
