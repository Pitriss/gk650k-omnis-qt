# GK650K VU PoC 0.5.10

Samostatný stereo VU metr pro SPC Gear GK650K Omnis RGB (SONiX `3299:4ea2`).
Ovládá dočasné podsvícení klávesnice přes HID. Uložené RGB banky ani
firmware nepřepisuje. Před spuštěním ukonči editor a další programy,
které s klávesnicí komunikují.

## Sestavení

Z kořene repozitáře lze [přidat VU metr k editoru](../README.md#volitelný-stereo-vu-metr)
volbou `-DBUILD_VU_POC=ON`. Binárka pak leží v `vu-poc/` uvnitř adresáře sestavení.

Pro samostatné sestavení bez Qt jsou na Debianu a Devuanu potřeba balíčky
`build-essential`, `cmake` (3.21 nebo novější), `pkg-config`, `libhidapi-dev`
a `libpulse-dev`. Následující příkazy se spouštějí v adresáři `vu-poc/`.

```sh
make
ctest --test-dir build --output-on-failure
./build/gk650k-vu-poc --help
```

Testy kontrolují volby programu, mapování vstupu včetně návratu při chybě,
vyhodnocení MPRIS a DPMS a vykreslení obou kanálů. Nepotřebují klávesnici
ani zvukový server.

## Přístup k zařízení

Použij [společné pravidlo udev](../udev/70-gk650k-omnis.rules)
podle [návodu v hlavním README](../README.md#přístup-ke-klávesnici).
VU metr potřebuje přístup k hidraw i k odpovídajícímu uzlu Consumer Control.
Před použitím odstraň případná stará experimentální pravidla GK650K pro
HWDB a pomocné přemapování, obnov databázi HWDB a pravidla udev a znovu
připoj klávesnici. Program spouštěj jako běžný uživatel v grafické relaci.

Firmware při ovládání RGB posílá proprietární hlášení, která Linux může
vyhodnotit jako drženou klávesu `KEY_UNKNOWN`. Před prvním příkazem EVision
program ověří identitu USB, deskriptor HID a vazbu mezi hidraw a Consumer
Control. Pomocí `EVIOCSKEYCODE_V2` dočasně změní jen mapování `KEY_UNKNOWN`
v rozsahu `0x000c0500–0x000c06ff` na `KEY_RESERVED`. Kontroluje všech 512
pozic i mapování ztlumení a hlasitosti. Při neočekávaném mapování skončí
před odesláním RGB dat. Při selhání zápisu se pokusí obnovit původní stav.

Korekce zůstane do odpojení klávesnice, protože hlášení mohou přicházet
i po ukončení programu. Pokud už je `KEY_UNKNOWN` stisknutá, klávesnici
odpoj a znovu připoj. Program nemění soubory v systému a nepotřebuje DKMS.

## Spuštění

Pro automatické přepínání potřebuješ `mpris-ctl`, `xset` z balíčku
`x11-xserver-utils`, GNU `timeout` a uživatelskou relaci X11 s D-Bus.
MPRIS rozhoduje o spuštění efektu. Úroveň zvuku se měří z výchozího
zdroje PulseAudio (stereo, 48 kHz, bloky 10 ms). Pro měření přehrávaného
zvuku vyber monitor příslušného výstupu, například v pavucontrol.

| Spotify, Brave nebo Strawberry | Monitor podle X11 DPMS | Podsvícení |
|---|---|---|
| Alespoň jeden přehrává | Jakýkoli stav | VU metr |
| Žádný nepřehrává | Zapnutý | Uložený efekt |
| Žádný nepřehrává | Vypnutý, standby nebo suspend | Zhasnuto |

Při chybě MPRIS se přehrávání považuje za neaktivní. Při neznámém
stavu DPMS a bez přehrávání zůstane uložený efekt. Zamknutí obrazovky
samo o sobě neznamená vypnutí monitoru. Detekce DPMS vyžaduje X11.

```sh
./build/gk650k-vu-poc --sensitivity 1.5 --fps 30
./build/gk650k-vu-poc --hybrid --silent --idle-brightness 20 --fps 120
```

Levý kanál používá číselnou řadu a řadu od Q, pravý řady od A a Z.
Každý kanál má deset dvojic kláves se zelenou, oranžovou a červenou
částí. Poslední segment má 16 stupňů prolnutí. Rozsah je −36 až −6 dB,
náběh okamžitý, doběh přibližně 180 ms.

| Volba | Význam |
|---|---|
| `--fps` | Cílová frekvence 10–120 FPS, výchozí 30. |
| `--sensitivity` | Zesílení 0.25–8.0, výchozí 1.0. |
| `--idle-brightness` | Jas pozadí při VU 0–100 %, výchozí 50 %. Hardwarový jas se nemění. |
| `--hybrid` | Při startu načte aktivní banku Custom (0x14). Původní barvy mimo 40 kláves VU ztlumí podle jasu pozadí. V jiném režimu skončí s chybou. |
| `--silent` | Vypne běžný výstup na stdout. Chyby a varování zůstávají na stderr. |
| `--stats-file FILE` | Přidává diagnostiku do souboru i v tichém režimu. |
| `--rgb-full` | Při změně posílá celý rámec 378 bajtů. Standardně přenáší jen změněné oblasti. |

Bez `--hybrid` je pozadí bílé v nastaveném jasu. V hybridním režimu se
banka načte jednou při spuštění. Pro změnu podkladu VU metr restartuj.

## Běh na pozadí

```sh
./build/gk650k-vu-poc --daemon --hybrid --sensitivity 1.5 --idle-brightness 20 --fps 120
```

`--daemon` odpojí proces od terminálu a zapne tichý režim. Pracovní adresář
a prostředí zůstanou zachovány. Chyby se přidávají do
`./gk650k-vu-poc-daemon.log`. Cestu lze změnit volbou `--daemon-log FILE`.
Spouštěcí proces čeká na základní inicializaci včetně načtení hybridní banky.

V popředí použij Ctrl+C. Pokud běží jediná instance na pozadí, ověř ji a ukonči
signálem SIGTERM.

```sh
pgrep -ax gk650k-vu-poc
pkill -TERM -x gk650k-vu-poc
```

Při běžném ukončení program opustí dočasný režim příkazem
`END_DYNAMIC_COLORS`. Uložený efekt se tak může rozsvítit i při vypnutém
monitoru. Při SIGKILL nebo ztrátě USB nelze okamžitou obnovu zaručit.
