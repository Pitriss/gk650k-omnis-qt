# gk650k-omnis-qt

Podrobnosti o Qt6 GUI, RGB mapě a systémové oblasti: [docs/GUI.md](docs/GUI.md).

Nativní Qt6 Widgets aplikace pro SPC Gear GK650K Omnis RGB (USB 3299:4EA2).

## Stav

Qt6 aplikace vyhledává správné vendor HID rozhraní `FF1C/0092`, čte aktuální
profil, režim, jas, rychlost a uloženou RGB banku. V **RGB editoru** lze vybrat
jednu ze 126 interních RGB pozic a změnit její barvu v paměti aplikace.
Náhled odešle kompletní 378bajtový rámec příkazem `0x12`, po dobu čtyř sekund
udržuje přímý režim a příkazem `0x13` obnoví původní hardwarové podsvícení.

Rozložení klávesnice odpovídá **ANSI** (dlouhý levý Shift a Backspace,
nízký vodorovný Enter). Rozložení v aplikaci je **české ANSI s klávesou
Spectra místo pravého Windows**. V Nastavení lze přepnout české popisky
**QWERTZ (výchozí)** / **QWERTY**; naučené fyzické klávesy, RGB sloty
ani systémové rozložení KDE se tím nemění. PrintScreen se při učení
stisků automaticky vynechá, aby se neaktivovala systémová zkratka pro screenshot;
RGB pozice PrtSc se přiřazuje kliknutím na model.
Vestavěná mapa obsahuje **104 skutečně ověřených fyzických kláves**, včetně
**Esc = 0, F1 = 2, mezerník = 111** a Spectra = 116, a 22 nepoužitých RGB
pozic. Je zabalená v `data/default-keymap.json` jako Qt resource.
Když existuje uživatelský `keymap.json`, má přednost a nikdy se automaticky
nepřepisuje. V Mapování lze výchozí mapu obnovit po potvrzení.
Při učení stisků i RGB pozic funguje tlačítko **Zpět**, které vrací poslední
krok včetně jeho uložení. PrintScreen je v modelu zarovnán s Insert.
Mapu lze za běhu načítat z JSON, včetně automatického znovunačtení po změně.
Podrobnosti: [docs/GUI.md](docs/GUI.md).

V **RGB editoru** lze vybírat všechny banky 0–9, exportovat skutečně uložené
barvy do JSON a importovat JSON do právě otevřené banky (nejprve pouze do
editoru). Trvalý zápis se provádí **výhradně na potvrzení**, po záloze původní
banky do `~/.local/state/gk650k-omnis-qt/backups/`; pak se přečte a ověří
výsledek. Přepnutí aktivní banky je samostatná akce. V Přehledu je nezávislé
ovládání jasu aktivního profilu 0–10; hodnoty 5–10 jsou
experimentální a `dim off` stále blokuje ruční změny.
Zápis custom RGB banky je nový experimentální postup založený na EVision V2
`BEGIN_CONFIGURE` / `WRITE_CUSTOM_COLORS (0x0B)` / `END_CONFIGURE`, který
zatím nebyl ověřen na reálné GK650K. V případě přerušení může být cílová
banka částečně přepsaná; předem vytvořená JSON záloha umožní obnovu.

Dva nezávislé přepínače umožňují zobrazovat ikonu v tray a skrývat okno při
zavření křížkem. Geometrie a stav maximalizace se ukládají přes `QSettings`;
na Waylandu však přesné umístění závisí také na správci oken.
Samostatný nástroj `gk650k-omnis-dim` je popsán níže.

## Nastavení klávesnice

V profilu 0 lze přepínat 6KRO/NKRO při 1000 Hz, nastavit polling rate
(1000/500/250/125 Hz) a zvolit jeden z 12 režimů bočního RGB.
Před změnou aplikace zálohuje konfiguraci a po zápisu porovná její obsah.
Hodnoty frekvence vycházejí ze softwaru výrobce. Skutečná frekvence USB
reportů zatím nebyla změřena.

## Sestavení (Debian 13 / Devuan 6)

Závislosti: `cmake`, `ninja-build`, `g++`, `pkg-config`, `qt6-base-dev`, `libhidapi-dev`.
Testy záloh a záložka Zálohy vyžadují také `bash` a `python3`.

```sh
cmake -S . -B .tmp/build -G Ninja
cmake --build .tmp/build
ctest --test-dir .tmp/build --output-on-failure
./.tmp/build/gk650k-omnis-qt
```

## Přístup ke klávesnici

Připojení ověř jako běžný uživatel v aktivní grafické relaci.

```sh
./.tmp/build/gk650k-omnis-qt --probe
```

Pro přístup k `/dev/hidraw*` slouží [pravidlo udev](udev/70-gk650k-omnis.rules)
pro USB ID `3299:4ea2`. Instalace přes CMake pravidla systému nemění.
Pokud přístup chybí, zkontroluj případné vlastní pravidlo stejného jména,
pak pravidlo nainstaluj a klávesnici znovu připoj.

```sh
sudo install -m 0644 udev/70-gk650k-omnis.rules /etc/udev/rules.d/70-gk650k-omnis.rules
sudo udevadm control --reload-rules
```

Záznam z ověřené klávesnice: `READ_CAPABILITIES=0x03`, `READ_CONFIG=0x05`,
Report ID `0x04`, 64 bajtů, 126 RGB pozic. Do dočasného RGB režimu
vstupuje explicitní čtyřsekundový náhled editoru. Ten nic trvale nezapisuje;
zápis RGB banky vyžaduje potvrzení. Jas se uloží stiskem tlačítka.
Firmware aplikace nikdy nepřepisuje.

## Zhasnutí při uspání monitoru

Samostatný CLI program `gk650k-omnis-dim` nepotřebuje běžící proces ani službu:

```sh
./.tmp/build/gk650k-omnis-dim off
./.tmp/build/gk650k-omnis-dim on
```

Pro trvalé použití ze skriptů: `cmake --install .tmp/build --prefix "$HOME/.local"`
a pak volat `$HOME/.local/bin/gk650k-omnis-dim off|on`.

`off` uloží původní jas do `$XDG_STATE_HOME/gk650k-omnis-dim.state` (výchozí `~/.local/state`)
a nastaví jas aktivního profilu na `0`. `on` vrátí původní hodnotu a stavový
soubor odstraní. Příkazy lze spouštět opakovaně, aniž by se vytvořil démon.

**Pozor:** Tato cesta používá `BEGIN_CONFIGURE` / `WRITE_CONFIG` /
`END_CONFIGURE`, tedy zápis jasu do konfigurace zařízení. Na rozdíl od
přímého RGB režimu se může uložit trvale. Nepouštějte `off`/`on` v rychlé
smyčce. Firmware se nikdy neflashuje.

## Hardwarové efekty (v0.9)

Záložka **Efekty** nabízí osmnáct přednastavených hardwarových režimů
EVision V2 a návrat k **Custom** RGB bance. Podle konkrétního režimu
lze měnit rychlost (0 = rychle, 5 = pomalu), jednu barvu,
původní firmware barvy a jas aktivního profilu. Pět režimů má v seznamu
samostatnou variantu **Obrácený** (směr 1). U režimu Surmount jsou na výběr
čtyři předdefinované barvy a rychlost ovlivňuje návrat odstínu.
U Starlight (fast) se pevná barva ani původní paleta vizuálně neprojevily.
Změny se odešlou až tlačítkem **Použít efekt** jako `BEGIN_CONFIGURE` / `WRITE_CONFIG` / `END_CONFIGURE`
a následně se ověří novým čtením.

Zápis se týká pouze parametrů aktuálního profilu. Uložené barevné
banky 0–9 se nepřepisují. Pokud chceš obnovit vlastní barvy,
vyber **Custom (RGB bank)** a použij tlačítko Použít efekt. Při aktivním
`gk650k-omnis-dim off` se zápis efektu odmítne.

Přehled fyzicky ověřených parametrů a zkratek Fn je v [dokumentaci GUI](docs/GUI.md).
Kontrola uložených bajtů sama o sobě nepotvrzuje vizuální výsledek.

## Experimentální jas 0–10

Rozsah 0–4 je zdokumentovaný v EVision V2 / OpenRGB. Na skutečné GK650K
byla pozorována hodnota 5 jako jasnější než 4, proto GUI umožňuje
opatrné testování hodnot 5–10. Nejde o ověřené maximum a
fyzický jas nelze usoudit pouze ze zpětného čtení. Každá změna
vyžaduje stisk tlačítka. `gk650k-omnis-dim` nyní umí zachovat a obnovit
hodnoty 1–10; není tedy třeba obnovovat na 4 před jeho použitím.

## Úplná záloha a omezená obnova RGB

V záložce **Zálohy** lze uložit ověřený úplný export dostupných dat klávesnice
(3 profily, 10 RGB bank, tabulky kláves a identifikační data) do JSON.
Možnost obnovy se týká **jen vybraných RGB bank** po bezpečném porovnání
(dry-run); profily a klávesová přiřazení se nikdy nezapisují.
Podrobnosti, předimportní zálohy a omezení jsou v `docs/GUI.md`.
Nástroje jsou součástí Qt resource, za běhu vyžadují `bash` a `python3`.

## Volitelný stereo VU metr

[vu-poc/](vu-poc/README.md) obsahuje samostatný program `gk650k-vu-poc`.
Výchozí sestavení jej vynechává. S volbou `BUILD_VU_POC=ON` je potřeba navíc
překladač C11 a `libpulse-dev`. Pro automatické přepínání při přehrávání
používá VU metr `mpris-ctl`, `xset` a GNU `timeout`.

```sh
cmake -S . -B .tmp/build-vu -G Ninja -DBUILD_VU_POC=ON
cmake --build .tmp/build-vu
ctest --test-dir .tmp/build-vu --output-on-failure
./.tmp/build-vu/vu-poc/gk650k-vu-poc --help
```

Při instalaci tohoto sestavení se přidá i VU metr. Spouští se samostatně.
Před úpravou klávesnice v editoru nebo pomocí `gk650k-omnis-dim` VU metr ukonči.

Druhý řádek s pravidlem v [udev/70-gk650k-omnis.rules](udev/70-gk650k-omnis.rules)
povoluje přístup k rozhraní Consumer Control pro nativní opravu fantomových
stisků ve VU metru. Pro samotný editor a nástroj dim stačí řádek s `hidraw*`.
