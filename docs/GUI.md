# Grafické rozhraní GK650K Omnis (v0.8.0)

Qt6 Widgets aplikace má záložky **Přehled**, **RGB editor**, **Mapování**
a **Nastavení**.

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
povolované nebo skryté: rychlost 0–5, směr 0/1, pevná/náhodná
barva, Surmount preset a jas 0–10 (nad 4 experimentální).
Na GK650K Omnis je význam surového příznaku barev opačný než v generické
implementaci EVision V2: hodnota `0x00` aktivuje **náhodné barvy** a nenulová
hodnota používá **pevně nastavenou barvu**. Checkbox **Náhodné barvy** proto
odpovídá reálnému výsledku a zůstává správný i po opětovném načtení stavu.

Tlačítko **Použít efekt** zapíše pouze aktivní profil; zápis není
časově omezený náhled. Poté se ověří znovunačtením. Aplikace před zápisem
kontroluje změněný stav, probíhající RGB náhled a zamknutí `dim off`.
Původní obsah RGB bank a poslední zvolená Custom banka zůstávají zachovány.

Při jasu nad 5 je opravený také `gk650k-omnis-dim`: stavový
soubor i hardwarové čtení dovolují rozsah 0–10, takže `off` a `on`
obnoví původní hodnotu.
