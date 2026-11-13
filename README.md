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

## Sestavení (Debian 13)

Závislosti: `cmake`, `ninja-build`, `g++`, `pkg-config`, `qt6-base-dev`, `libhidapi-dev`.

```sh
cmake -S . -B .tmp/build -G Ninja
cmake --build .tmp/build
ctest --test-dir .tmp/build --output-on-failure
./.tmp/build/gk650k-omnis-qt
```

V případě chybějících práv lze rozhraní nejprve otestovat v konzoli:

```sh
sudo ./.tmp/build/gk650k-omnis-qt --probe
```

Aplikace pracuje s `/dev/hidraw*`. Pokud zařízení nelze otevřít, může chybět
oprávnění k vendor HID uzlu. GUI nespouštějte jako root; práva lze vyřešit
samostatným pravidlem udev pro dané USB ID.

Záznam z ověřené klávesnice: `READ_CAPABILITIES=0x03`, `READ_CONFIG=0x05`,
Report ID `0x04`, 64 bajtů, 126 RGB pozic. Do dočasného RGB režimu
vstupuje explicitní čtyřsekundový náhled editoru. Ten nic trvale nezapisuje;
trvalý zápis barev nebo jasu vyžaduje samostatné potvrzení uživatele.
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
lze měnit rychlost (0 = rychle, 5 = pomalu), směr 0/1, jednu barvu,
náhodné barvy a jas aktivního profilu. U režimu Surmount jsou na výběr
čtyři předdefinované barvy. Změny se odešlou až tlačítkem
**Použít efekt** jako `BEGIN_CONFIGURE` / `WRITE_CONFIG` / `END_CONFIGURE`
a následně se ověří novým čtením.

Zápis se týká pouze parametrů aktuálního profilu. Uložené barevné
banky 0–9 se nepřepisují. Pokud chceš obnovit vlastní barvy,
vyber **Custom (RGB bank)** a použij tlačítko Použít efekt. Při aktivním
`gk650k-omnis-dim off` se zápis efektu odmítne.

**Poznámka:** zápis efektu byl ověřen protokolovými testy, ale dosud
nebyl potvrzen na konkrétní GK650K; první pokus je proto experimentální.
Firmware se neflashuje.

## Experimentální jas 0–10

Rozsah 0–4 je zdokumentovaný v EVision V2 / OpenRGB. Na skutečné GK650K
byla pozorována hodnota 5 jako jasnější než 4, proto GUI umožňuje
opatrné testování hodnot 5–10. Nejde o ověřené maximum a
fyzický jas nelze usoudit pouze ze zpětného čtení. Každá změna
vyžaduje stisk tlačítka. `gk650k-omnis-dim` nyní umí zachovat a obnovit
hodnoty 1–10; není tedy třeba obnovovat na 4 před jeho použitím.
