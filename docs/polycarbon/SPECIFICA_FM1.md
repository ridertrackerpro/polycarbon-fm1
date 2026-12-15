# PolyCarbon FM1: la M-VAVE FM-1 come controller completo di PolyCarbon (specifica, passo 1: inventario)

Obiettivo (Marco, 15 dic 2026): firmware NUOVO "PolyCarbon FM1" per la FM-1 (JieLi AC791N). La FM-1 comanda al 100% PolyCarbon, in parallelo al Korg MS-20ic, e mostra sullo schermo tutti i controlli che si modificano. LIVE DRUM (il firmware a 8 tracce gia' fatto) serve solo da base tecnica: non se ne riusano le funzioni, salvo quelle utili.
Base tecnica: `charlesvestal/fm1-base` (GPL-3.0), `include/plat.h`. Verificato: MIDI USB in uscita con `plat_midi_send(pkt, TO_USB)`, in ingresso con `plat_midi_in`, SysEx con `plat_sysex_send` e `app_sysex`. Controlli della FM-1: 14 pulsanti (FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT-DN OCT-UP), 7 encoder (SELECT, ALGO, PRESET, K1..K4), 27 tasti (16 bianchi + 11 neri), schermo LCD, MASTER pot. Il compilatore gira solo su Linux.

## 1. Come PolyCarbon si comanda oggi (tutto verificato nel codice, `Source/`)
- **Shift** = Channel Pressure (>0 tenuto, 0 rilasciato). Gesti: tocco breve, tenuto 2 s, tenuto 4 s (cambiano per pagina, vedi manuale m145-m190).
- **ESP 1-4** = CC 11, 88, 89, 90. **Tempo** (ESP 5) = CC 91 (0 = segue l'host, 1..127 = 57-183 BPM). **Preset** = Program Change (e Shift + PORTAMENTO, m188).
- **Jack del pannello patch (35)**: NRPN, CC 99 = 4 (inserito) / 5 (tolto), CC 98 = presa, CC 6 = presa. Tabella completa: `JACK_ETICHETTE.md`. Il Korg li legge ogni ~315 ms; dalla FM-1 sarebbero istantanei.
- **Manopole del suono (CC)**: 77 VCO1 WAVE, 14 GROWL (vco1pw), 15 VCO1 SCALE, 82 VCO2 WAVE, 19 VCO2 PITCH, 22 VCO2 SCALE, 5 PORTAMENTO, 18 MASTER TUNE, 12 FM MG, 93 FM EG1, 20 MIX VCO1, 21 MIX VCO2, 28 HPF CUTOFF, 29 HPF PEAK, 30 HPF MOD MG, 31 HPF MOD EG2, 74 LPF CUTOFF, 71 LPF PEAK, 85 LPF MOD MG, 79 LPF MOD EG2, 76 MG WAVE, 27 MG FREQ, 24 EG1 DELAY, 23 EG1 ATTACK, 26 EG1 RELEASE, 73 EG2 ATTACK, 75 EG2 DECAY, 70 EG2 SUSTAIN, 72 EG2 RELEASE, 7 VOLUME. Con Shift: 73/75/70/72 = EG2 ADSR del VCO1, 74/71 = LPF CUTOFF/PEAK del VCO1.
- Altri parametri del motore (`Source/ParamList.h`, 66 totali, raggiungibili con MIDI Learn o dalle ESP/VALUE): vco1pw, vco2attack, delay (time, fb, wow, tone, amount), arptempo, dist (drive, tone, level, on/off), reverb (decay, damp, amount), espfx (FX master), phaser, growllevel, kickpunch, accordi (chordmode/type/spread/oct), arp (playmode, order x21, oct, len, seq x12, shift, div, sync, target), esppage.
- **Mixer di HOME** (CC 5, 18, 93, 31, 79, 27, 26 + ESP): volumi delle pagine; 6 manopole sopra il mixer = volume SERUM 1..6 (CC 12, 30, 85, 76, 23, 70); ESP 1 in HOME = soglia sidechain.
- **ESP per pagina**: ARP (tipo arpeggio, ottave, ...), SEQ (ESP 1 variazione d'ordine 0..19, ESP 2 slot, ESP 3 velocita' step), BASS/SERUM (ESP 1 NOTE: LIBERO + 9 disegni; ESP 2 RITMO 8; ESP 3 DIV; ESP 4 GATE; in SERUM MASTER TUNE sceglie lo strumento 1..7), DRUMS (ESP 1 kit: 808, 909, 606, CR78, SAMPLER; LPF PEAK = sidechain del suono), HOME (mixer), FREE e LIVE LOOP (da completare leggendo `PluginProcessor.cpp` ~1200-1300).
- **Pagine**: HOME, ARP/SPLIT, SEQ, FREE, LIVE LOOP, BASS/SERUM, DRUMS. BOTH (presa 16) e' un modificatore (unisce il comando dei due oscillatori), non una pagina. La pagina attiva e' quella dell'ultimo jack inserito.
- **Note in HOME**: C3..A3 (48..57) = scena 1..10; C4..F#4 (60..66) = mute dei 7 canali del mixer. Tasti = note MIDI normali nelle altre pagine.
- Pad MIDI (non toccare): 12 tasti = jack virtuali.

## 2. Cosa manca per mostrare i valori sullo schermo della FM-1
PolyCarbon oggi NON rimanda alla FM-1 lo stato (valori delle manopole, pagina attiva, jack inseriti, preset, tempo, spie). Va aggiunto in PolyCarbon una **uscita di stato** verso la FM-1: messaggi (SysEx proprio `F0 7D 'P' 'C' ...`) verso una porta MIDI OUT dedicata "PolyCarbon FM1". Da decidere: eco di ogni cambio di controllo, mappa completa all'avvio, stato di pagina/jack/spie.

## 3. Architettura proposta
- Firmware FM-1 (C, `app.c` nuovo sulla base fm1-base): una pagina schermo per pagina di PolyCarbon + pagina JACK (elenco dei 35 con nome Korg e stato), pagina MIXER/HOME, pagina PRESET/SCENE. Encoder K1-K4/ALGO/PRESET/SELECT = manopole della pagina; pulsanti = cambio pagina e Shift; tasti = note e jack.
- Protocollo bidirezionale FM-1 <-> PolyCarbon, documentato in questo file (passo 2).
- Lato PolyCarbon: ricevere gli stessi CC/NRPN (gia' fa) + inviare lo stato.
- Compilazione: sul PC Linux (toolchain Jieli). Consegne con nome versione nuovo (fm1-v1, v2...); lo zip si manda solo dopo aver chiesto a Marco.

## 4. Decisioni aperte (da chiedere a Marco)
1. Quali tasti/pulsanti/encoder della FM-1 per Shift, per i jack, per i cambi pagina.
2. Quante schermate e cosa mostrare in ognuna (valori numerici, barre, nomi dei disegni).
3. DECISO (Marco, 15 dic): Korg MS-20ic e FM-1 restano collegati INSIEME e si usano in parallelo. Se sul Korg e' scomodo entrare in una pagina o toccare un controllo, si passa alla FM-1. Conseguenze: PolyCarbon deve ricevere da due porte MIDI; lo stato mostrato sulla FM-1 deve seguire anche quello che si muove sul Korg (eco di stato verso la FM-1); le manopole del Korg restano agganciate con l'aggancio che c'e' gia'; il Shift e i jack dei due controller non devono pestarsi (stesso stato in PolyCarbon).
4. Porta MIDI per lo stato verso la FM-1 e come la vede Ableton/loopMIDI.

## 5. Mappa pulsanti (DECISA da Marco il 15 dic 2026; premendo due volte lo stesso pulsante si passa alla seconda schermata del gruppo)
| Pulsante FM-1 | Prima pressione | Seconda pressione |
|---|---|---|
| HOME | HOME: mixer, scene, mute dei canali, sidechain | JACK: elenco dei 35 con nome Korg e stato |
| ARP | ARP: tipo, ottave, lunghezza, velocita' | SPLIT, HOLD, accordi |
| SEQ | sequencer a step (16 tasti bianchi = step) | FREE (ARP free) |
| PLAY | LIVE LOOP | DRUMS (kit, sidechain per suono) |
| GLO | BASS: disegno, ritmo, divisione, gate | SERUM (7 strumenti) |
| SAVE | preset (richiamo/salvataggio), tempo, volume | MASTER TUNE, portamento |
| LFO | MG: forma, frequenza, modulazioni | WIDER, BOTH, UNISON, DETUNE |
| FX | delay, riverbero, distorsore, saturazione, DRIVE, SUB | phaser, flanger, freeze, EFX D/W |
| SEL | oscillatori: forme d'onda, scale, mix, pitch, GROWL | |
| ENV | EG1, EG2 | EG2 del VCO1 (con Shift) |
| EDIT | filtri HPF e LPF, picco, modulazioni | |
| REC | SHIFT di PolyCarbon (breve, 2 s, 4 s) | |
| OCT-DN / OCT-UP | ottava giu' / su (numero dell'ottava sullo schermo) | |
Encoder: K1-K4 = le quattro manopole della schermata; ALGO e PRESET = vedi sezione 6.

## 6. Regole di interfaccia (Marco: "mi fido di te", 15 dic 2026): valgono per tutto il firmware
1. Mai piu' di 2 livelli: ogni funzione e' a 1 o 2 pressioni di pulsante (la seconda pressione = seconda schermata del gruppo, "1/2" e "2/2" sullo schermo).
2. K1-K4 = le QUANTITA' della schermata (nome, valore e barra). ALGO = le SCELTE (forma d'onda, tipo di arpeggio, kit, strumento SERUM, ritmo). SELECT = sezione o elemento (VCO1/VCO2, suono di batteria, canale del mixer). PRESET = preset di PolyCarbon, sempre.
3. Barra in alto sempre uguale: pagina attiva di PolyCarbon, preset, tempo, Shift tenuto.
4. Raggruppamento: pulsanti in alto = SUONO (FX, SEL, ENV, LFO, EDIT) e GLO = strumenti basso/SERUM; pulsanti in basso = MODALITA' (HOME, ARP, SEQ, PLAY), SAVE = preset/tempo/volume, REC = Shift, OCT = ottave. Tabella "Dove trovo...?" nel manuale.
5. Linguaggio da neofita: nomi in italiano, sigla piccola accanto ("Filtro passa-basso  LPF"); jack mostrati come interruttori con il nome Korg e ON/OFF.

## 7. Luci e schermo (richiesta di Marco)
Capacita' della FM-1 verificate in `plat.h`: luci a piu' livelli (acceso, medio, tenue, con APP_DIM_LEVELS molti livelli), `plat_glow`, retroilluminazione regolabile (4..16), velocita' e pressione dei tasti (APP_KEY_SENSE: `app_key_sample`), schermo 240 px di larghezza.
- **Pulsanti**: TUTTI sempre accesi in tenue (si vede il menu). Il gruppo corrente = acceso pieno. Le funzioni attive in PolyCarbon (ARP che suona, SEQ in marcia, LIVE LOOP) = livello medio. REC lampeggia quando Shift e' tenuto o il loop e' armato; PLAY verde = in marcia, rosso = registra. Seconda schermata di un gruppo: il pulsante lampeggia piano.
- **Tasti**: nella schermata SEQ ogni tasto bianco e' uno step: spento = vuoto, luminosita' = velocita' con cui l'ho premuto, lampo sullo step che suona. Nelle altre schermate: tasti = note, luminosita' = forza con cui li premo; i tasti dei jack/effetti nella loro schermata = acceso se ON.
- **Lampeggi che servono**: tempo (lampo a ogni quarto sul pulsante PLAY), cambio strumento SERUM (da 1 a 7 lampi), blocco di un gesto vietato (5 lampi veloci su tutti i pulsanti, come sul Korg), preset cambiato (lampo), manopola non ancora "agganciata" (lampeggia il suo nome sullo schermo fino a quando passa sul valore).
- **Schermo**: barra in alto fissa; sotto, 4 colonne K1-K4 con nome, valore e barra che si muove; sotto ancora, la riga ALGO (scelta corrente) e, dove serve, SELECT (elemento). Colori e font puliti, grandi, niente testo piccolo non necessario.
- **Prima schermata da disegnare**: HOME (mixer 7 canali, scene, mute, sidechain). Poi SUONO (oscillatori, filtri, inviluppi, MG), poi EFFETTI, poi modalita' (ARP, SEQ, FREE, LIVE LOOP, DRUMS, BASS, SERUM), poi JACK e SAVE.

## 8. Correzione di Marco (15 dic 2026): LUCI SEMPRE AL MASSIMO
- La retroilluminazione dello schermo resta fissa al massimo (16) e ogni LED acceso e' al livello pieno: niente livelli tenui o medi che li facciano sembrare spenti. Il menu dei pulsanti e' tutto acceso.
- Come si distingue allora il gruppo corrente? Sullo schermo (linguetta evidenziata nella barra in alto) e con il lampeggio lento del suo pulsante; le funzioni attive in PolyCarbon (ARP, SEQ, LIVE LOOP) restano accese fisse; i pulsanti inattivi restano accesi fissi. Nel SEQ gli step presenti sono accesi al massimo; la velocita' di ogni step si vede sullo schermo (barra), non sulla luce. (Da confermare con Marco se vuole la luminosita' secondo la velocita' solo nel SEQ.)

## 9. Base scelta per il firmware (ricerca del 15 dic 2026, su richiesta di Marco)
Fonti: The Firmware Hub (thefirmwarehub.com, ~200 firmware della comunita'), GitHub, Synthanatomy/Matrixsynth/Sonicstate.
- **Scelta: `charlesvestal/fm1-ctl` (CTL-1)**, licenza MPL-2.0 (consente app proprie con licenza a scelta, i file della base restano MPL-2.0 con le loro intestazioni), costruito su `charlesvestal/fm1-base` (MPL-2.0, piattaforma: LCD, luci, tasti con velocita'/pressione, MIDI USB in/out, SysEx, memoria, build, simulatore da riga di comando e **emulatore nel browser** per vedere le schermate senza la FM-1).
- Perche' CTL-1: e' gia' un controller MIDI per la FM-1 con pagine (Play, Keys, Arp, Sequencer, Sound, Setup), 4 knob = 4 valori della pagina, bande di CC, SELECT per sotto-pagine, velocita' e aftertouch dai tasti, pulsanti come cambio pagina, barra in alto e riga delle manopole (da X0X). Ha manuale e script di test.
- Ne prendo struttura e grafica (barra in alto, riga manopole, pagine), non le funzioni: i controlli, le pagine, i colori e le luci sono nostri (sezioni 5-8). Non uso i suoni General MIDI (Sonivox) ne' il Bluetooth (si puo' tenere).
- Non riuso il codice di LIVE DRUM (basato su fm1-loom, GPL-3.0): evita di mescolare licenze.
- Altri firmware guardati e scartati come base: X0X (groovebox), fm1-loom (GPL), Felucca (sintetizzatore), Pigeon e fm1-break-choppah (campionatori).
- Compilazione: serve il compilatore Jieli per Linux (BUILDING.md di fm1-base); `sh tests/run_tests.sh` e `./build.sh --web` (emulatore nel browser) si possono usare per anteprime.
- Prossimo passo: clonare `fm1-ctl` con `--recursive` in una cartella a parte (non dentro CarbonePoly), capire come sono fatte le pagine in `app/ui.c`, e disegnare la prima schermata (HOME) davvero nel firmware.
