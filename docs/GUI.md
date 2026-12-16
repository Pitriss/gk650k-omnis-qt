# Grafické rozhraní GK650K Omnis

Aplikace nabízí záložky **Přehled**, **RGB editor**, **Efekty**,
**Zálohy**, **Mapování** a **Nastavení**.

## RGB editor

- Klávesnice je vykreslena jako **české ANSI**: dlouhý levý Shift a Backspace,
  nízký vodorovný Enter. Je to orientační fyzické rozložení.
- V záložce **Nastavení → České popisky kláves** lze zvolit **QWERTZ** (výchozí)
  nebo **QWERTY**. Mění se popisky Y/Z a české znaky (ě, š, č, ř atd.).
  Fyzické ID klávesy v modelu, JSON mapování, Qt stisky, scancody a RGB
  sloty zůstávají beze změny. Volba je v `QSettings` jako `keyboard/legend`
  a **nepřepíná** systémové rozložení KDE.
- Vestavěné ověřené mapování tvoří **104 fyzických kláves a 22 neobsazených
  RGB slotů**. Obsahuje Esc = 0, F1 = 2, Space = 111 a Spectra = 116.
  Pochází z reálného mapovacího průvodce; kliknutí na klávesu v editoru
  vybere její konkrétní RGB slot. PrintScreen je nad sloupcem Insert.
- Tabulka obsahuje 126 interních slotů, nikoliv 126 fyzických kláves.
- Vybraná barva se edituje pomocí standardního dialogu Qt. Změny zůstávají
  v paměti aplikace; lze vrátit pozici nebo zahodit všechny úpravy.
- **Náhled 4 s** ověří, že aktivní profil, banka a uložené barvy odpovídají
  načtenému stavu. Může ukázat také změny v neaktivní bance; po jeho ukončení
  se znovu zobrazí aktivní hardwarová banka. Teprve pak odešle plných 378 bajtů pomocí dočasného
  příkazu `0x12` (7 HID paketů), posílá keepalive po 150 ms a nakonec `0x13`.
- Při zavření aplikace se dočasný RGB režim ukončuje. Trvalý zápis banky je
  oddělená potvrzovaná akce; pouhá editace, import a náhled nic trvale
  nemění. Firmware není nikdy přepisován.
- Když je jas klávesnice 0 (`gk650k-omnis-dim off`), náhled se nespustí.
- Automatické aktualizace nikdy nepřepisují rozpracované barvy.

## Přepínání 6KRO/NKRO (profil 0)

V záložce **Nastavení** je hardwarový přepínač **6KRO / NKRO**. Umožní
zapisovat pouze na GK650K `3299:4EA2`, v aktivním profilu **0** a při hodnotě
polling rate `0x00` (1000 Hz). Aktuální nastavení se vždy načítá ze zařízení.
Přepnutí se neprovede samotnou změnou výběru, pouze tlačítkem
**Uložit do klávesnice**. Další potvrzovací dialog Ano/Ne se nezobrazuje.

Program při uzamčené konfiguraci načte všech 192 bajtů, ověří aktuální stav,
vytvoří a znovu přečte zálohu JSON v
`$XDG_STATE_HOME/gk650k-omnis-qt/backups/` (výchozí
`~/.local/state/gk650k-omnis-qt/backups/`) a teprve poté odešle sekvenci
`BEGIN_CONFIGURE (0x01)`, jediný bajt `WRITE_CONFIG (0x06)` na offset
`0x0014` (`1 = 6KRO`, `0 = NKRO`) a `END_CONFIGURE (0x02)`.
Po zápisu znovu načte všech 192 bajtů a odmítne úspěch, pokud se změnil
jakýkoli jiný offset. Při chybě se pokusí automaticky vrátit původní příznak,
a pokud je stav stále odlišný, nabídne samostatný pokus o návrat.

Tento zápis **není dočasný**. Případné přežití odpojení USB zatím nebylo
samostatně potvrzeno. Při neúspěšném zápisu je nutné před další změnou
obnovit stav tlačítkem **Načíst stav**. RGB banky ani polling rate se
nepřepisují; rozpracované změny RGB editoru přepínač nezahazuje.

## Polling rate 1000/500/250/125 Hz (profil 0)

Záložka **Nastavení** zobrazuje raw konfiguraci `READ_CONFIG`, offset `0x0016`.
Mapování raw hodnot (`0 = 1000`, `1 = 500`, `2 = 250`, `3 = 125 Hz`)
pochází z originálního softwaru GK650K 1.0.1.2. Ještě nebylo přímo
ověřeno měřením USB reportů na hardwaru.

Změna se provede po stisku **Uložit do klávesnice** bez dalšího
potvrzovacího dialogu. Vyžaduje podporovaný profil 0, známý NKRO flag
0/1 a přístup ke klávesnici. Před jediným `WRITE_CONFIG` bajtem `0x0016`
se zálohuje 192 bajtů do `~/.local/state/gk650k-omnis-qt/backups/`
(respektuje se `XDG_STATE_HOME`), pak se porovná celá konfigurace.
Pokud kontrola selže, zkusí se vrátit předchozí raw hodnota.
Polling rate ani NKRO nepřepisují RGB banky.

**Dosud ověřené přepínání NKRO** zůstává pro bezpečnost povoleno jen při
polling rate 1000 Hz. Při jiné nastavené frekvenci ho lze znovu povolit
vrácením polling rate na 1000 Hz. To není důkaz, že NKRO při nižších
frekvencích nefunguje, pouze dosud netestovaná kombinace.

## Správa bank 0–9, export a import

V horní části RGB editoru je výběr **banky 0–9**. Číslo zvolené banky není
nutně číslem právě aktivní banky klávesnice. Přepnutí výběru načte aktuální
378bajtový obsah z klávesnice a v případě neuložených změn si vyžádá
potvrzení před jejich zahozením.

- **Export banky** uloží do JSON skutečné RGB hodnoty vybrané banky, nikoliv
  neuložené změny v editoru. Export nic na hardwaru nemění.
- **Import JSON** ověří formát, načte 126 RGB hodnot do editoru a případně
  potvrdí import ze souboru původně označeného jiným číslem banky. Import
  sám nikdy nezapíše nic do klávesnice.
- **Uložit barvy do banky** vyžaduje potvrzení, znovu přečte cílovou banku,
  ověří její původní stav a nejprve vytvoří a znovu načte zálohu JSON v
  `$XDG_STATE_HOME/gk650k-omnis-qt/backups/` (standardně
  `~/.local/state/gk650k-omnis-qt/backups/`). Při neúspěšném uložení zálohy
  se příkaz vůbec neodešle. Po zápisu se přečte banka a porovnají všechny
  RGB hodnoty.
- **Aktivovat na klávesnici** znovu aplikuje kompletní 18bajtový blok režimu
  Custom a pak číslo vybrané banky v jedné konfigurační transakci. To odpovídá
  pořadí zápisu EVision V2 při aktivaci vlastní barevné sady. Nemění RGB data
  bank. Po načtení lze tlačítkem **Znovu aktivovat na klávesnici** zopakovat
  aktivaci i při již zvoleném čísle banky (pro zotavení po vizuálně neúplném
  přepnutí). Čtení zpět ověřuje číslo banky a režim, nikoli skutečný stav LED.
  Při rozpracovaných změnách je aktivace zablokována.

Formát JSON, v1:

```json
{
  "schema": "gk650k-omnis-rgb-bank-v1",
  "device": "3299:4EA2",
  "map_size": 126,
  "source_bank": 3,
  "colors": ["#FF0000", "#00FFFF", "... 124 dalších RGB barev"]
}
```

**Poznámka:** Příklad výše naznačuje strukturu, skutečný soubor musí mít
přesně **126** platných řetězců `#RRGGBB`; zástupný text v ukázce importer
odmítne. Číslo `source_bank` je informativní, při importu rozhoduje cílová
banka vybraná v editoru. Jas **není** vlastností RGB banky.

Trvalý zápis barev používá doložené příkazy EVision V2 `0x01` → `0x0B`
(po 56 bajtech) → `0x02`. U GK650K je dosud ověřený pouze přímý náhled
`0x12` a čtení `0x0A`, nikoliv zápis `0x0B`. Přerušení zápisu může zanechat
částečně přepsanou banku. Obnova se provádí importem zálohy a výslovným
uložením do stejné banky; automatické rollback zápisy se neprovádějí.

## Jas aktivního profilu

V **Přehledu** je posuvník, číselné pole a tlačítko **Nastavit jas**.
Rozsah je 0–10 (0 = vypnuto). Hodnoty 5–10 jsou experimentální
nad zdokumentovaným rozsahem 0–4. Zápis používá stejnou cestu
jako samostatné `gk650k-omnis-dim`: `0x01` → `0x06` (pouze bajt jasu) →
`0x02`, s kontrolou výsledku. Na GK650K bylo vizuálně potvrzeno, že 5 svítí jasněji než 4;
vyšší hodnoty je nutné ověřit samostatně. Pokud je uložený stav `dim off`, GUI zápis jasu odmítne,
aby nepoškodil následné obnovení původního jasu skriptem `dim on`.
Zápisy používají stejný mez procesový zámek jako CLI `dim`.

## System tray a geometrie

V Nastavení jsou dva nezávislé přepínače:

1. **Zobrazovat ikonu v systémové oblasti** (výchozí zapnuto).
2. **Při zavření křížkem skrýt okno do systémové oblasti** (výchozí vypnuto).

Pokud první volbu vypnete, druhá se deaktivuje. Při nedostupné systémové
oblasti křížek aplikaci ukončí, takže ji nelze omylem nechat nedostupnou.
Kliknutí na ikonu přepíná viditelnost; kontextová nabídka nabízí také
skutečné ukončení programu. Při skrývání se ukládá `saveGeometry()` a při
obnovení `restoreGeometry()`, včetně maximalizovaného stavu. Na Waylandu
správce oken nemusí dovolit aplikaci nastavit přesnou polohu okna.

Vzhled ovládacích prvků, písmo a ikony přebírá aplikace od Qt/KDE a
nereaguje změnou vlastního stylu. Barevná RGB tabulka zobrazuje skutečná
RGB data, proto se její jednotlivá políčka barevně odlišují od tématu.

## Instalace

```sh
cmake -S . -B .tmp/build -G Ninja
cmake --build .tmp/build -j2
ctest --test-dir .tmp/build --output-on-failure
cmake --install .tmp/build --prefix "$HOME/.local"
```

Aplikace potřebuje oprávnění k vendor rozhraní `/dev/hidraw*` (udev `uaccess`).
GUI nespouštět pod `sudo`. CLI `gk650k-omnis-dim off|on` zůstává oddělené.

## Mapování fyzických kláves a LED

Model je plnohodnotné **ANSI** rozložení se 104 klávesami, oddělenými
funkčními klávesami, navigačním blokem a numerickou částí. Levý Shift,
Backspace a vodorovný Enter odpovídají této variantě. Na spodní řadě je
**Spectra** místo pravého Windows (OEM slot označený Fn). Speciální klávesa
Spectra může své stisky obsluhovat jen ve firmwaru a nemusí posílat Qt událost.

Průvodce rozlišuje **dva různé údaje**, které se nemají zaměňovat:

1. **Učit stisky**: na modelu postupně bliká klávesa, na skutečné klávesnici
   stisknete odpovídající tlačítko. Aplikace si uloží jeho `qt_key` a
   `native_scan_code`. **PrintScreen se automaticky přeskočí**, protože
   systémová zkratka v KDE (zvlášť na Waylandu) může screenshot vytvořit
   ještě před předáním stisku do Qt. Jeho RGB slot pak přiřaďte **kliknutím
   na PrtSc v grafickém modelu** v druhé části průvodce. Fyzický PrintScreen
   tedy během mapování nemačkejte. Při chybějící události Fn/Spectra zvolte
   **Přeskočit**. Stisky jsou dostupné jen při aktivním okně aplikace.
   Není instalován globální keylogger ani měněna globální zkratka KDE.
2. **Přiřadit RGB sloty**: vyberete index 0–125 a spustíte test. Firmware
   dostane vždy **kompletní dočasný 378bajtový rámec**. Jediná testovaná
   LED střídavě svítí růžově a původní barvou. Stiskem její odpovídající
   fyzické klávesy (již naučené v kroku 1) se RGB slot přiřadí automaticky.
   **Pro Spectra, PrintScreen a neobvyklé klávesy stačí kliknutí na správnou
   klávesu v modelu.** PrintScreen se nesmí pro tento krok fyzicky stisknout:
   Qt nedokáže zaručeně potlačit globální screenshot v KDE/Wayland.
   Pozice bez fyzické LED lze přeskočit. Po každém kroku se
   rozsvícení ukončí příkazem `0x13` a začne další nepřiřazený slot.

Oba průvodce mají tlačítko **Zpět**. Vrací předchozí stisk/přeskočení nebo
přiřazení RGB slotu, obnoví předchozí stav a uloží jej do JSON. Historie
platí pro aktuální relaci průvodce, ne pro celé dějiny projektu.

Potvrzení se ihned ukládají přes `QSaveFile` do JSON. Výchozí uživatelský soubor:

`~/.config/gk650k-omnis-qt/keymap.json`

(s ohledem na `$XDG_CONFIG_HOME` a skutečné umístění `QStandardPaths::AppConfigLocation`).
Aktivní cestu ukazuje přímo záložka Mapování. **Otevřít jiné JSON** nastaví
externí soubor jako aktivní mapu; změny v něm se automaticky načítají pomocí
`QFileSystemWatcher`. **Znovu načíst** vynutí obnovení, **Exportovat kopii**
uloží mapu například do kořene git projektu, aby šla snadno předat k analýze.
Neplatný soubor nikdy nezahodí mapu již načtenou v paměti.

Formát JSON, verze 1:

```json
{
  "schema": "gk650k-omnis-keymap-v1",
  "device": "3299:4EA2",
  "layout": "ANSI",
  "keys": {
    "space": { "rgb_slot": 111, "qt_key": 32, "native_scan_code": 65 },
    "spectra": { "rgb_slot": -1, "qt_key": 0, "native_scan_code": 0 }
  },
  "skipped_rgb_slots": [6, 7]
}
```

**Čísla v ukázce jsou jen příkladem formátu, ne úplnou mapou.**
Každý RGB slot může být přiřazen právě jedné klávese, neznámé identifikátory
a duplicitní sloty/scan kódy soubor odmítne. Pokud soubor neexistuje,
použije se vestavěná ověřená 104klávesová mapa z Qt resource
`data/default-keymap.json`. Uživatelský soubor má vždy přednost a není
automaticky přepisován; tlačítko **Obnovit výchozí mapu** po potvrzení
přepíše aktivní uživatelský JSON vestavěnými údaji.
Při změně X11 ↔ Wayland se `native_scan_code` může lišit, proto jej
případně naučte znovu. Pokud Qt nerozliší pravý a levý modifikátor,
použijte vizuální výběr.

Test RGB mapování neukládá data do klávesnice; používá pouze `0x12`
a ukončení `0x13`. Při skrytí nebo zavření okna se mapovací režim zastaví
s pokusem o obnovení původního hardwarového podsvícení. Vypnutí jasu
pomocí `gk650k-omnis-dim off` znemožní vizuální RGB mapování, nejdříve
jej obnovte příkazem `on`.

## Efekty (v0.9)

Samostatná záložka **Efekty** nabízí 18 hardwarových efektů EVision V2
a návrat do režimu Custom. Režim je oddělený od správy RGB bank,
které zůstávají uložené. Parametry jsou podle schopností efektu
povolované nebo skryté: rychlost 0–5, pevná barva / původní barvy,
Surmount preset a jas 0–10 (nad 4 experimentální). Pět ověřených režimů
`0x01`, `0x02`, `0x03`, `0x0C`, `0x12` má v seznamu samostatnou variantu
**Obrácený** se směrem 1; standardní položka používá směr 0. Po načtení
klávesnice se správná varianta vybere podle skutečného směru.

Checkbox **Původní barvy** používá pro GK650K Omnis ověřenou polaritu:
`0x00` znamená původní firmware vícebarevný vzor, `0xFF` pevnou RGB barvu.
Vnitřní pojmenování `randomColor` zůstává zachované kvůli kompatibilitě,
ale není důkaz, že firmware tyto barvy generuje náhodně.

Fyzické testy prokázaly vliv rychlosti také u `0x06` Static, `0x12` Rainbow
Wave (circle) a `0x11` Surmount (návrat odstínu po kumulativních stiscích).
U `0x0A` Starlight (fast) přepínání původních/pevných barev ani pevného RGB
nevykázalo pozorovatelný rozdíl při speed 0 ani speed 3: tyto ovladače
proto pro režim `0x0A` nejsou nabízeny.

### Ověřené Fn zkratky GK650K Omnis

Pořadí tří následných stisků jednotlivých kombinací jsme ověřili čtením
`READ_CONFIG 0x05`, bajtu `0x0001`, na skutečném zařízení `3299:4EA2`.
Výběrový seznam efektů zobrazuje odpovídající zkratku a pořadí
(`1/3` až `3/3`), ale nadále uchovává původní HID hodnoty.

| Zkratka | 1. stisk | 2. stisk | 3. stisk |
|---|---|---|---|
| Fn + Ins | `0x04` | `0x05` | `0x06` |
| Fn + Home | `0x08` | `0x07` | `0x09` |
| Fn + PgUp | `0x0D` | `0x0E` | `0x0F` |
| Fn + Del | `0x01` | `0x02` | `0x03` |
| Fn + End | `0x0B` | `0x0A` | `0x0C` |
| Fn + PgDn | `0x10` | `0x11` | `0x12` |

Všechny režimy `0x01–0x12` jsou zastoupené právě jednou. Po každém stisku
se měnil výhradně bajt režimu, a `Fn + 0` obnovilo výchozí Custom banku 9.
Jde o ověření kódů a jejich pořadí, nikoliv o nové vizuální ověření
anglických názvů efektů.

Tlačítko **Použít efekt** zapíše pouze aktivní profil; zápis není
časově omezený náhled. Poté se ověří znovunačtením. Aplikace před zápisem
kontroluje změněný stav, probíhající RGB náhled a zamknutí `dim off`.
Původní obsah RGB bank a poslední zvolená Custom banka zůstávají zachovány.

Při jasu nad 5 je opravený také `gk650k-omnis-dim`: stavový
soubor i hardwarové čtení dovolují rozsah 0–10, takže `off` a `on`
obnoví původní hodnotu.

## Boční RGB (ověřené režimy, experimentální další parametry)

V záložce **Nastavení** je výběr 12 vizuálně ověřených režimů, odpovídající
jednomu cyklu Fn+F12 na GK650K Omnis 3299:4EA2. Přímý zápis z Qt editoru
byl také vizuálně ověřen pro přepnutí z azurové na modrou. Absolutní offsety
konfiguračních trojic jsou `0x001B`, `0x001C`, `0x001D`:

| Číslo | Název | 0x1B–0x1D |
|---:|---|---|
| 1 | Azurová | `04 04 00` |
| 2 | Modrá | `04 05 00` |
| 3 | Fialová | `04 06 00` |
| 4 | Vypnuto | `05 00 00` |
| 5 | Duha (zdola nahoru) | `01 00 00` |
| 6 | Střídající se barvy | `02 00 00` |
| 7 | Duhový dech (nízký jas) | `03 00 00` |
| 8 | Statická duha | `04 00 01` |
| 9 | Červená | `04 00 00` |
| 10 | Žlutá/oranžová | `04 01 00` |
| 11 | Žlutozelená | `04 02 00` |
| 12 | Zelená | `04 03 00` |

Po 12 stiscích Fn+F12 se celý 192bajtový snímek vrátil do výchozího stavu.
Režimy nejsou nezávislé parametry. GUI připouští pouze těchto dvanáct
hodnot a jen HW profil 0.

Po stisku **Uložit do klávesnice** bez dalšího dialogu se zálohuje
192 bajtů a odešle jeden 3bajtový `WRITE_CONFIG` na offsetu `0x001B`;
po zápisu porovná celý 192bajtový blok.
V případě selhání se pokusí obnovit pouze původní trojici a znovu
zkontrolovat celou konfiguraci. Přímé přepnutí režimu 1 → 2 bylo potvrzeno vizuálně; všechny ostatní názvy byly
ověřeny pozorováním bočního osvětlení. Nejde o aktualizaci firmwaru
ani o zápis do bank hlavního RGB.

Manuál uvádí Fn+šipky pro jas a rychlost obecného podsvícení, ale samostatný
jas nebo rychlost bočního RGB nepopisuje. Originální Windows software má
posuvníky jasu a rychlosti hlavního osvětlení, ne samostatné boční ovladače.
Dokud nejsou tyto parametry pro boční LED hardwarově ověřené, GUI je
nenabízí a nic do neznámých offsetů nezapisuje.

Read-only diagnostika Fn+šipek v režimu bočního RGB `03 00 00` zaznamenala
Fn+dolů/nahoru jako změnu jasu `0x0002` (`05 → 04 → 05`) a
Fn+vlevo/vpravo jako změnu rychlosti `0x0003` (`00 → 01 → 00`).
Boční trojice `0x001B–0x001D` se nezměnila a po každém návratu byla
celá 192bajtová konfigurace shodná s původní. Nejde o důkaz samostatného
řízení jasu či rychlosti bočního RGB; vizuální dopad na boční LED nebyl
v diagnostickém výstupu popsán.

## Úplné zálohy a obnova RGB

Samostatná záložka **Zálohy** používá dva skripty již otestované na skutečné
GK650K. Nástroje jsou vloženy jako Qt resources do aplikace, proto není nutné
udržovat pomocné skripty v pracovním adresáři ani u instalovaného programu.
Pro běh je potřeba `bash` a `python3` a přístup k vendor HID rozhraní.

- **Exportovat celou konfiguraci…** vyvolá pouze čtecí exportér se dvěma
  kompletními průchody. Ukládá 4 484 bajtů binárního obsahu do jednoho JSON:
  193 bajtů konfigurace tří profilů, deset 378bajtových RGB bank, 378+126
  bajtů tabulek kláves a 7 bajtů schopností zařízení. Soubor zvolený uživatelem
  nesmí existovat, aby nebyl přepsán.
- **Vybrat JSON…** načte cestu k existujícímu úplnému exportu;
  **Ověřit JSON** zkontroluje schéma a všechny SHA-256 bez kontaktu s HID.
- **Zkontrolovat rozdíly (dry-run)** načte aktuální stav dvakrát, porovná jej
  s ověřenou zálohou a odmítne rozdíl v jakékoli nevybrané oblasti.
  Pokud se vybrané banky liší, povolí tlačítko pro obnovu.
- **Obnovit vybrané RGB banky** se aktivuje pouze po úspěšném dry-runu.
  Kromě kontroly nezměněného souboru JSON provede importér opět vlastní
  preflight, trvalou předimportní zálohu, kontrolu těsně před zápisem,
  7 paketů `0x0B` na každou skutečně změněnou banku a kontrolu po každé
  transakci. Zápis jiných konfiguračních oblastí není implementován.

Zálohy vytvořené před importem se ukládají do
`$XDG_STATE_HOME/gk650k-omnis-qt/backups/` (standardně
`~/.local/state/gk650k-omnis-qt/backups/`). Zůstanou dostupné i po zavření
aplikace. Během běžící operace jsou ostatní záložky zamčené a aplikace
neumožní ukončení tlačítkem zavřít ani akcí v tray. Nedochází k dotazu
Ano/Ne u NKRO, polling rate ani bočního RGB.

**Limity:** neimportují se profily, mapování kláves, fyzické pozice, makra ani
firmware. Vícebanková obnova není atomická a její návrat při výpadku USB nebo
napájení nelze zaručit. Pro úplný export ani pro dry-run se do klávesnice
nezapisují žádná nastavení. Samotná akce obnovení zapisuje pouze vybrané
RGB banky. Změny neuložené v RGB editoru nejsou obsahem exportu a blokují import.
