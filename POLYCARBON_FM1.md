# PolyCarbon FM1

Firmware per la M-VAVE FM-1 che la trasforma nel controller completo del synth PolyCarbon (VST3 in stile Korg MS-20), da usare insieme al Korg MS-20ic.

Parte da CTL-1 di Charles Vestal ([charlesvestal/fm1-ctl](https://github.com/charlesvestal/fm1-ctl), MPL-2.0), a sua volta su [fm1-base](https://github.com/charlesvestal/fm1-base). Le funzioni, le pagine, i colori e le luci di PolyCarbon FM1 sono nuovi. I file di CTL-1 e fm1-base mantengono licenza e intestazioni originali (MPL-2.0, vedi `LICENSE` e `LICENSING.md`).

Stato: in costruzione. La specifica (mappa dei pulsanti, regole di interfaccia, luci) e' in `docs/polycarbon/SPECIFICA_FM1.md`.

Compilare: vedi `BUILDING.md` (serve Linux x86-64).

## Stato del firmware (prima versione, NON ancora compilata)

- `app/` = il firmware PolyCarbon FM1 (app.c, app.h, fm1.toml, words.tsv), scritto sul template di fm1-base.
- `reference/ctl1-app/` = l'app CTL-1 originale, tenuta solo come riferimento (non viene compilata).
- Fatto: barra in alto (pagina, preset, SHIFT), HOME con mixer a 7 barre, schermate a 4 manopole (K1-K4) per SUONO,
  filtri, inviluppi, MG, BASS/SERUM/DRUMS/ARP/SEQ/FREE/LIVE LOOP, elenchi dei 35 jack (SELECT sceglie, ALGO dentro/fuori),
  PRESET (Program Change), REC = SHIFT (Channel Pressure), OCT-/OCT+, tasti = note con velocita', luci pulsanti al massimo.
- Da fare: schermo che segue PolyCarbon (serve l'uscita di stato lato PolyCarbon), SEQ a 16 step sui tasti bianchi,
  verifica delle mappe ESP per pagina (valori e nomi), test sul Linux.

Compilare: `./build.sh --host` (simulatore), `./build.sh --web` (emulatore nel browser), `./build.sh` (firmware .fwsc).
