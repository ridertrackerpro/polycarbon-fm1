/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Marco Carbone
 * Structure (the contract, touch, the draw bands) from the fm1-base template and CTL-1, Copyright (C) 2026
 * Charles Vestal */
/* PolyCarbon FM1: the FM-1 as the controller of the PolyCarbon synth. It makes no sound: it sends notes, controllers,
 * jack events (NRPN), Shift (channel pressure), program changes and the tempo to PolyCarbon over USB MIDI, and
 * shows every control it moves. Part of the unity build (device/unity.c, host/plat_host.c), after the platform:
 * gfx.c is in scope. The design is in docs/polycarbon/SPECIFICA_FM1.md.
 *
 *   buttons   each is a group of screens: press it for its first screen, press it again for its second
 *   K1..K4    the screen's four values        SELECT  section / list line / mixer channel
 *   ALGO      on a list of jacks: right = jack in, left = jack out   PRESET  PolyCarbon's preset (program change)
 *   REC       SHIFT (held)    SAVE  held a second: saves the settings    OCT- OCT+  octave of the notes
 *   keys      notes, with the velocity read from the keys
 * Every light is lit at full: the screen says where you are, the button of the group you are in blinks. */
#include "fastmath.h"

/* ------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x50434631u            /* "PCF1": another magic loads the defaults */
typedef struct {
    uint32_t magic;
    uint8_t chan;                        /* MIDI channel 0..15 */
    uint8_t program;                     /* the last program change sent */
    int8_t octave;                       /* -3 .. +3 */
    uint8_t rsv;
} settings_t;
static settings_t set;
static uint8_t set_dirty;

static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.chan = 0;
    set.program = 0;
    set.octave = 0;
    set.rsv = 0;
}

static void settings_load(void)
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC || set.chan > 15u ||
        set.program > 127u || set.octave < -3 || set.octave > 3)
        settings_defaults();
}

void app_init(void) { settings_load(); }
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)   /* no sound */
{
    uint32_t i;
    (void)master_q12;
    for (i = 0; i < 2u * n; i++)
        lr[i] = 0;
}
void app_panic(void) {}

/* ----------------------------------------------------------------- MIDI --- */
static uint32_t pkt3(uint32_t st, uint32_t d1, uint32_t d2) { return (st >> 4) | st << 8 | d1 << 16 | d2 << 24; }
static void midi_out(uint32_t pkt) { plat_midi_send(pkt, TO_USB); }
static void send_cc(uint32_t num, uint32_t v) { midi_out(pkt3(0xB0u | set.chan, num & 127u, v & 127u)); }
static void send_shift(uint32_t v) { midi_out(pkt3(0xD0u | set.chan, v & 127u, 0)); }   /* channel pressure */
static void send_program(uint32_t p) { midi_out(pkt3(0xC0u | set.chan, p & 127u, 0)); }
static void send_jack(uint32_t jack, int in)   /* the patch panel's NRPN: 99 = 4 in / 5 out, 98 = jack, 6 = jack */
{
    send_cc(99, in ? 4u : 5u);
    send_cc(98, jack);
    send_cc(6, jack);
}

/* ------------------------------------------------------------------ jacks --- */
#define NJACK 35
static const char *const JACK_NAME[NJACK] = {
    "ARP", "SEQ", "SPLIT", "HOLD", "SUB", "OCT", "LIVE LOOP", "FOLLOW", "BASS", "HOME", "SERUM", "HPF MG", "DRUMS", "FREE",
    "KICK LFO", "WIDER", "BOTH", "PING PONG", "UNISON", "DETUNE", "WHITE", "REV FREEZE", "DLY FREEZE", "DLY DARK", "DLY FB",
    "DRIVE", "DRIVE TONE", "DRIVE MIX", "SAT", "REV", "REV L", "REV DARK", "DLY", "DLY TIME", "EFX D/W"};
static uint8_t jack_on[NJACK];
static const uint8_t JL_ALL[NJACK] = {0, 1, 2, 3, 13, 6, 12, 8, 10, 9, 4, 5, 7, 11, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23,
                                      24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34};
static const uint8_t JL_ARP2[] = {2, 3, 7};
static const uint8_t JL_FX[] = {29, 30, 31, 21, 32, 33, 24, 23, 22};
static const uint8_t JL_FX2[] = {25, 26, 27, 28, 20, 17, 34, 14, 4};
static const uint8_t JL_LFO2[] = {15, 16, 18, 19, 5};
static const uint8_t JL_MOD[] = {2, 3, 7, 5, 4, 16, 14, 15, 18, 19, 17, 20};   /* SPLIT HOLD FOLLOW OCT SUB BOTH KICK LFO WIDER UNISON DETUNE PING PONG WHITE */
typedef struct { const uint8_t *id; uint8_t n; } jlist_t;
enum { JL_NONE, JL_A, JL_B, JL_C, JL_D, JL_E, JL_M, NJL };
static const jlist_t JLIST[NJL] = {
    {0, 0}, {JL_ALL, NJACK}, {JL_ARP2, 3}, {JL_FX, 9}, {JL_FX2, 9}, {JL_LFO2, 5}, {JL_MOD, 12}};

static void jack_set(int j, int in)
{
    if (j < 0 || j >= NJACK)
        return;
    jack_on[j] = (uint8_t)(in != 0);
    send_jack((uint32_t)j, in);
}

/* ------------------------------------------------------------- sections --- */
enum { K_PCT, K_CH, K_ZN, K_TEMPO, K_PROG };   /* percent / named choice / numbered zones / tempo / preset */
typedef struct {
    const char *name;                    /* 0: the knob is not used */
    uint8_t cc, kind, n, def;            /* n: the choice's or zones' count; def: the starting value */
    const char *const *opt;
} prm_t;
typedef struct { const char *title; prm_t p[4]; } sec_t;

static const char *const O_WAVE1[4] = {"Triangolo", "Dente", "Quadra", "Rumore"};
static const char *const O_WAVE2[4] = {"Triangolo", "Dente", "Quadra", "Ring"};
static const char *const O_SCALE[4] = {"32'", "16'", "8'", "4'"};
static const char *const O_KIT[5] = {"808", "909", "606", "CR78", "SAMPLER"};
static const char *const O_NOTE[10] = {"LIBERO", "FISSO", "OTTAVA", "OTT. SOTTO", "QUINTA", "QUINTA-OTT", "303", "MINORE",
                                       "TECHNO", "MORODER"};
static const char *const O_RHY[8] = {"PIENO", "CONTRATT.", "SINCOPE", "QUARTI", "GALOPPO", "ROLLING", "OFFBEAT 16", "RADO"};
static const char *const O_DIV[4] = {"CONTINUO", "1/4", "1/8", "1/16"};
static const char *const O_SERUM[7] = {"SERUM 1", "SERUM 2", "SERUM 3", "SERUM 4", "SERUM 5", "SERUM 6", "SERUM 7"};

#define PCT(nm, c, d) {nm, c, K_PCT, 0, d, 0}
#define CHO(nm, c, n, o) {nm, c, K_CH, n, 0, o}
#define ZON(nm, c, n) {nm, c, K_ZN, n, 0, 0}
#define NOP {0, 0, 0, 0, 0, 0}
enum { S_HOME, S_ARP, S_SEQ, S_FREE, S_LOOP, S_DRUMS, S_BASS, S_SERUM, S_SERUM2, S_VCO1, S_VCO2, S_FM, S_EG1, S_EG2, S_MG,
       S_HPF, S_LPF, S_SAVE, S_SAVE2, NSEC };
static const sec_t SEC[NSEC] = {
    [S_HOME] = {"MIXER", {PCT("Volume", 5, 100), PCT("Sidechain", 11, 127), {"Tempo", 91, K_TEMPO, 0, 64, 0}, PCT("Serum", 12, 100)}},
    [S_ARP] = {"ARPEGGIO", {PCT("Tipo", 11, 0), PCT("Ottave", 88, 0), PCT("ESP 3", 89, 0), PCT("ESP 4", 90, 0)}},
    [S_SEQ] = {"SEQUENCER", {ZON("Variazione", 11, 21), ZON("Slot", 88, 8), PCT("Velocita'", 89, 0), NOP}},
    [S_FREE] = {"FREE", {PCT("ESP 1", 11, 0), PCT("ESP 2", 88, 0), PCT("ESP 3", 89, 0), PCT("ESP 4", 90, 0)}},
    [S_LOOP] = {"LIVE LOOP", {PCT("ESP 1", 11, 0), PCT("ESP 2", 88, 0), PCT("ESP 3", 89, 0), {"Tempo", 91, K_TEMPO, 0, 64, 0}}},
    [S_DRUMS] = {"DRUMS", {CHO("Kit", 11, 5, O_KIT), PCT("Sidechain", 71, 0), PCT("Passa-alto", 28, 0), {"Tempo", 91, K_TEMPO, 0, 64, 0}}},
    [S_BASS] = {"BASS", {CHO("Note", 11, 10, O_NOTE), CHO("Ritmo", 88, 8, O_RHY), CHO("Divisione", 89, 4, O_DIV), PCT("Gate", 90, 64)}},
    [S_SERUM] = {"SERUM  disegno", {CHO("Note", 11, 10, O_NOTE), CHO("Ritmo", 88, 8, O_RHY), CHO("Divisione", 89, 4, O_DIV), PCT("Gate", 90, 64)}},
    [S_SERUM2] = {"SERUM  strumento", {CHO("Strumento", 18, 7, O_SERUM), NOP, NOP, NOP}},
    [S_VCO1] = {"VCO 1", {CHO("Onda", 77, 4, O_WAVE1), PCT("Growl", 14, 64), CHO("Scala", 15, 4, O_SCALE), PCT("Mix", 20, 100)}},
    [S_VCO2] = {"VCO 2", {CHO("Onda", 82, 4, O_WAVE2), PCT("Pitch", 19, 64), CHO("Scala", 22, 4, O_SCALE), PCT("Mix", 21, 100)}},
    [S_FM] = {"MODULAZIONE FM", {PCT("FM MG", 12, 0), PCT("FM EG1", 93, 0), NOP, NOP}},
    [S_EG1] = {"EG 1", {PCT("Delay", 24, 0), PCT("Attacco", 23, 0), PCT("Rilascio", 26, 30), NOP}},
    [S_EG2] = {"EG 2", {PCT("Attacco", 73, 0), PCT("Decadimento", 75, 40), PCT("Sustain", 70, 100), PCT("Rilascio", 72, 30)}},
    [S_MG] = {"MG (LFO)", {PCT("Forma", 76, 0), PCT("Frequenza", 27, 40), PCT("FM MG", 12, 0), NOP}},
    [S_HPF] = {"FILTRO PASSA-ALTO", {PCT("Cutoff", 28, 0), PCT("Picco", 29, 0), PCT("Mod MG", 30, 0), PCT("Mod EG2", 31, 0)}},
    [S_LPF] = {"FILTRO PASSA-BASSO", {PCT("Cutoff", 74, 127), PCT("Picco", 71, 0), PCT("Mod MG", 85, 0), PCT("Mod EG2", 79, 0)}},
    [S_SAVE] = {"PRESET E TEMPO", {{"Preset", 0, K_PROG, 0, 0, 0}, {"Tempo", 91, K_TEMPO, 0, 64, 0}, PCT("Volume", 7, 100), NOP}},
    [S_SAVE2] = {"ACCORDATURA", {PCT("Master tune", 18, 64), PCT("Portamento", 5, 0), NOP, NOP}},
};
static uint8_t pv[NSEC][4];              /* what each knob shows (and last sent): 0..127 */

/* ---------------------------------------------------------------- views --- */
enum { G_MODE, G_SOUND, G_SYS, NGRP };
static const uint16_t GRP_COLOR[NGRP] = {RGB(255, 176, 40), RGB(70, 200, 210), RGB(190, 130, 255)};
enum { V_HOME, V_JACKS, V_ARP, V_ARP2, V_SEQ, V_FREE, V_LOOP, V_DRUMS, V_BASS, V_SERUM, V_FX, V_FX2, V_OSC, V_ENV, V_LFO,
       V_LFO2, V_FILT, V_SAVE, V_SAVE2, V_LEVELS, NV };
typedef struct {
    const char *name;
    uint8_t grp, sec0, nsec, jl, page_jack, xl;   /* page_jack: the jack put in when the screen opens (255: none) */
} view_t;
static const view_t VIEW[NV] = {
    [V_HOME] = {"HOME", G_MODE, S_HOME, 1, JL_NONE, 9},
    [V_JACKS] = {"TUTTI I JACK", G_MODE, 0, 0, JL_A, 255},
    [V_ARP] = {"ARP", G_MODE, S_ARP, 1, JL_NONE, 0, 1},
    [V_ARP2] = {"SPLIT E HOLD", G_MODE, 0, 0, JL_B, 255},
    [V_SEQ] = {"SEQ", G_MODE, S_SEQ, 1, JL_NONE, 1, 1},
    [V_FREE] = {"FREE", G_MODE, S_FREE, 1, JL_NONE, 13, 1},
    [V_LOOP] = {"LIVE LOOP", G_MODE, S_LOOP, 1, JL_NONE, 6, 1},
    [V_DRUMS] = {"DRUMS", G_MODE, S_DRUMS, 1, JL_NONE, 12, 1},
    [V_BASS] = {"BASS", G_MODE, S_BASS, 1, JL_NONE, 8, 1},
    [V_SERUM] = {"SERUM", G_MODE, S_SERUM, 2, JL_NONE, 10, 1},
    [V_FX] = {"EFFETTI 1", G_SOUND, 0, 0, JL_C, 255},
    [V_FX2] = {"EFFETTI 2", G_SOUND, 0, 0, JL_D, 255},
    [V_OSC] = {"OSCILLATORI", G_SOUND, S_VCO1, 3, JL_NONE, 255},
    [V_ENV] = {"INVILUPPI", G_SOUND, S_EG1, 2, JL_NONE, 255},
    [V_LFO] = {"MG E MODULAZIONI", G_SOUND, S_MG, 1, JL_NONE, 255},
    [V_LFO2] = {"VOCI", G_SOUND, 0, 0, JL_E, 255},
    [V_FILT] = {"FILTRI", G_SOUND, S_HPF, 2, JL_NONE, 255},
    [V_SAVE] = {"PRESET", G_SYS, S_SAVE, 1, JL_NONE, 255},
    [V_SAVE2] = {"ACCORDATURA", G_SYS, S_SAVE2, 1, JL_NONE, 255},
    [V_LEVELS] = {"SUONI ATTIVI", G_MODE, 0, 0, JL_NONE, 255, 0},
};
/* the button of each group: its first and its second screen (255: none) */
static const uint8_t BTN_V[NB][2] = {
    [B_FX] = {V_FX, V_FX2},    [B_SEL] = {V_OSC, 255},  [B_ENV] = {V_ENV, 255},   [B_LFO] = {V_LFO, V_LFO2},
    [B_EDIT] = {V_FILT, 255},  [B_GLO] = {V_BASS, V_SERUM}, [B_HOME] = {V_HOME, V_JACKS}, [B_SAVE] = {V_SAVE, V_SAVE2},
    [B_ARP] = {V_ARP, V_ARP2}, [B_SEQ] = {V_SEQ, V_FREE}, [B_PLAY] = {V_LOOP, V_DRUMS}, [B_REC] = {255, 255},
    [B_OCTDN] = {255, 255},    [B_OCTUP] = {255, 255},
};
static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY",
                                         "REC", "OCT-", "OCT+"};

static struct {
    uint8_t view, sec;                   /* the screen, and its section (SELECT) */
    uint8_t cur;                         /* a list's line; HOME: the mixer channel */
    uint8_t serum;                       /* HOME: the Serum whose volume K4 sets (ALGO) */
    uint8_t shift;                       /* REC held */
    uint8_t redraw;
    uint32_t keys, btn;
    uint8_t vel[NKEYS];
    uint32_t save_t;                     /* SAVE went down (0: not held) */
    char msg[2][24];
    uint32_t msg_until;
    uint32_t turn_t[4];                  /* when each knob was last turned */
} ui;
/* HOME's mixer: the seven channels of PolyCarbon's mixer, the controller of each, and their volumes */
static const char *const MIX_NAME[7] = {"ARP", "SEQ", "FREE", "LOOP", "BASS", "SUB", "DRUMS"};
static const uint8_t MIX_CC[7] = {5, 18, 93, 31, 79, 27, 26};
static uint8_t mix_v[7] = {100, 100, 100, 100, 100, 100, 100};
static const uint8_t SRM_CC[6] = {12, 30, 85, 76, 23, 70};
static uint8_t srm_v[6] = {100, 100, 100, 100, 100, 100};

/* ----------------------------------------------------------------- text --- */
static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}
static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}
void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
}

/* the value of a knob as words: percent, the choice's name, the zone's number, BPM, the preset */
static void value_text(const prm_t *p, int v, char *t)
{
    t[0] = 0;
    if (p->kind == K_CH) {
        int i = v * p->n / 128;
        text_cat(t, p->opt[i < p->n ? i : p->n - 1]);
    } else if (p->kind == K_ZN) {
        int i = v * p->n / 128;
        char n[8];
        int_text((i < p->n ? i : p->n - 1) + 1, n);
        text_cat(t, n);
    } else if (p->kind == K_TEMPO) {
        if (v == 0) {
            text_cat(t, "HOST");
        } else {
            char n[8];
            int_text(v + 56, n);
            text_cat(t, n);
        }
    } else if (p->kind == K_PROG) {
        char n[8];
        int_text((int)set.program + 1, n);
        text_cat(t, n);
    } else {
        char n[8];
        int_text(v * 100 / 127, n);
        text_cat(t, n);
        text_cat(t, "%");
    }
}

/* ----------------------------------------------------------- the knobs --- */
static int32_t accel(int k, int32_t e)
{
    uint32_t now = plat_ms(), dt = now - ui.turn_t[k];
    ui.turn_t[k] = now;
    return e * (dt < 20u ? 4 : dt < 50u ? 2 : 1);
}

/* live levels (PolyCarbon, SysEx 06): id 0..6 the mixer's channels, 8 + n the drum sound n; peak and volume 0..127 */
static struct { uint8_t pk, vol, disp; uint32_t t; } lv[48];
static const char *const DR_NAME[8] = {"BD", "SD", "LT", "HT", "CH", "OH", "CY", "CP"};

static int lv_rows(uint8_t *ids)         /* the seven channels always, then every drum sound sounding in the last 4 s */
{
    int n = 0, k;
    uint32_t now = plat_ms();
    for (k = 0; k < 7; k++)
        ids[n++] = (uint8_t)k;
    for (k = 8; k < 48; k++)
        if (lv[k].t && now - lv[k].t < 4000u)
            ids[n++] = (uint8_t)k;
    return n;
}

static void lv_name(int id, char *t)
{
    t[0] = 0;
    if (id < 7) {
        text_cat(t, MIX_NAME[id]);
    } else if (id - 8 < 8) {
        text_cat(t, DR_NAME[id - 8]);
    } else {
        char n[8];
        text_cat(t, "CAMP ");
        int_text(id - 8 - 7, n);
        text_cat(t, n);
    }
}

static void lv_volume(int32_t e)         /* K2 on SUONI ATTIVI: the volume of the chosen row */
{
    uint8_t ids[48];
    int n = lv_rows(ids), id, nv;
    if (ui.cur >= n)
        ui.cur = (uint8_t)(n - 1);
    id = ids[ui.cur];
    nv = (int)(id < 7 ? mix_v[id] : lv[id].vol) + accel(1, e);
    if (nv < 0) nv = 0;
    if (nv > 127) nv = 127;
    if (id < 7) {
        mix_v[id] = (uint8_t)nv;
        send_cc(MIX_CC[id], (uint32_t)nv);
    } else {
        lv[id].vol = (uint8_t)nv;
        send_cc(118, (uint32_t)(id - 8));
        send_cc(119, (uint32_t)nv);
    }
    ui.redraw = 1;
}

static const uint8_t XL[3] = {JL_M, JL_C, JL_D};
static const char *const XL_TITLE[3] = {"MODIFICATORI", "EFFETTI 1", "EFFETTI 2"};
static int nsections(void) { const view_t *w = &VIEW[ui.view]; return w->nsec + (w->xl ? 3 : 0); }
static int in_xlist(void) { const view_t *w = &VIEW[ui.view]; return w->xl && ui.sec >= w->nsec; }
static int alist(void)                   /* the list on screen: the screen's own, or a page's extra section; JL_NONE: none */
{
    const view_t *w = &VIEW[ui.view];
    if (w->jl != JL_NONE)
        return w->jl;
    return in_xlist() ? XL[ui.sec - w->nsec] : JL_NONE;
}
static int cur_sec(void) { return VIEW[ui.view].sec0 + ui.sec; }
static const prm_t *knob_prm(int k)      /* the knob's parameter on this screen; HOME's two change with SELECT and ALGO */
{
    return &SEC[cur_sec()].p[k];
}

static void knob_turn(int k, int32_t e)
{
    const view_t *vw = &VIEW[ui.view];
    const prm_t *p;
    uint8_t *v;
    uint32_t cc;
    int nv;
    if (ui.view == V_LEVELS) {            /* K1 scrolls, K2 volume */
        if (k == 0) {
            uint8_t ids[48];
            int n = lv_rows(ids), c = (int)ui.cur + (e > 0 ? 1 : -1);
            if (c >= 0 && c < n)
                ui.cur = (uint8_t)c;
            ui.redraw = 1;
        } else if (k == 1) {
            lv_volume(e);
        }
        return;
    }
    if (alist() != JL_NONE) {             /* a list: K1 chooses the line */
        if (k == 0) {
            int n = JLIST[alist()].n, c = (int)ui.cur + (e > 0 ? 1 : -1);
            if (c >= 0 && c < n)
                ui.cur = (uint8_t)c;
            ui.redraw = 1;
        }
        return;
    }
    if (vw->nsec == 0)
        return;
    p = knob_prm(k);
    if (!p->name)
        return;
    v = &pv[cur_sec()][k];
    cc = p->cc;
    if (ui.view == V_HOME && k == 0) {   /* the selected mixer channel */
        v = &mix_v[ui.cur];
        cc = MIX_CC[ui.cur];
    } else if (ui.view == V_HOME && k == 3) {   /* the volume of the Serum chosen with ALGO */
        v = &srm_v[ui.serum];
        cc = SRM_CC[ui.serum];
    }
    if (p->kind == K_CH || p->kind == K_ZN) {
        int idx = *v * p->n / 128, ni = idx + (e > 0 ? 1 : -1);
        if (ni < 0 || ni >= p->n)
            return;
        nv = (ni * 128 + 64) / p->n;
    } else if (p->kind == K_PROG) {
        int pr = (int)set.program + (e > 0 ? 1 : -1);
        if (pr < 0 || pr > 127)
            return;
        set.program = (uint8_t)pr;
        set_dirty = 1;
        send_program((uint32_t)pr);
        ui.redraw = 1;
        return;
    } else {
        nv = (int)*v + accel(k, e);
        if (nv < 0) nv = 0;
        if (nv > 127) nv = 127;
        if (nv == *v)
            return;
    }
    *v = (uint8_t)nv;
    send_cc(cc, (uint32_t)nv);
    ui.turn_t[k] = plat_ms();
    ui.redraw = 1;
}

/* --------------------------------------------------------------- views --- */
static void enter_view(int v)
{
    if (v == ui.view)
        return;
    ui.view = (uint8_t)v;
    ui.sec = 0;
    ui.cur = 0;
    if (VIEW[v].page_jack != 255)       /* a page of PolyCarbon: its jack goes in (the others stay as they are) */
        jack_set(VIEW[v].page_jack, 1);
    app_say(VIEW[v].name, "");
}

static void jacks_all_out(void)          /* every jack PolyCarbon shows lit goes out (what the FM-1 put in has no cable to pull) */
{
    int j, n = 0;
    for (j = 0; j < NJACK; j++)
        if (jack_on[j]) {
            jack_set(j, 0);
            n++;
        }
    app_say("TUTTI I JACK", n ? "FUORI" : "GIA' FUORI");
}

static void button_press(int b)
{
    uint8_t v0 = BTN_V[b][0], v1 = BTN_V[b][1];
    if (b == B_HOME && ui.shift) {   /* SHIFT + HOME: all jacks out */
        jacks_all_out();
        return;
    }
    if (b == B_REC) {
        ui.shift = 1;
        send_shift(127);
        ui.redraw = 1;
    } else if (b == B_OCTDN || b == B_OCTUP) {
        int o = set.octave + (b == B_OCTUP ? 1 : -1);
        char t[6];
        if (o < -3 || o > 3)
            return;
        set.octave = (int8_t)o;
        set_dirty = 1;
        t[0] = o < 0 ? '-' : '+';
        t[1] = (char)('0' + (o < 0 ? -o : o));
        t[2] = 0;
        app_say("OTTAVA", t);
    } else if (b == B_SAVE) {
        ui.save_t = plat_ms();           /* a tap: the screen; held: the settings are saved */
    } else if (b == B_HOME) {             /* HOME, then the live levels, then every jack */
        enter_view(ui.view == V_HOME ? V_LEVELS : ui.view == V_LEVELS ? V_JACKS : V_HOME);
    } else if (v0 != 255) {
        if (ui.view == v0 && v1 != 255)
            enter_view(v1);
        else
            enter_view(v0);
    }
}

static void button_release(int b)
{
    if (b == B_REC) {
        ui.shift = 0;
        send_shift(0);
        ui.redraw = 1;
    } else if (b == B_SAVE && ui.save_t) {   /* released before a second: the screen */
        ui.save_t = 0;
        if (ui.view == V_SAVE)
            enter_view(V_SAVE2);
        else
            enter_view(V_SAVE);
    }
}

static void select_turn(int32_t e)
{
    const view_t *vw = &VIEW[ui.view];
    int d = e > 0 ? 1 : -1, n;
    if (vw->jl != JL_NONE) {
        n = JLIST[vw->jl].n;
        if ((int)ui.cur + d >= 0 && (int)ui.cur + d < n)
            ui.cur = (uint8_t)(ui.cur + d);
    } else if (ui.view == V_LEVELS) {
        uint8_t ids[48];
        int nr = lv_rows(ids);
        if ((int)ui.cur + d >= 0 && (int)ui.cur + d < nr)
            ui.cur = (uint8_t)(ui.cur + d);
    } else if (ui.view == V_HOME) {
        if ((int)ui.cur + d >= 0 && (int)ui.cur + d < 7)
            ui.cur = (uint8_t)(ui.cur + d);
    } else if (nsections() > 1) {         /* SELECT: the screen's sections, then the page's own switches */
        if ((int)ui.sec + d >= 0 && (int)ui.sec + d < nsections()) {
            ui.sec = (uint8_t)(ui.sec + d);
            ui.cur = 0;
        }
    }
    ui.redraw = 1;
}

static void algo_turn(int32_t e)
{
    int d = e > 0 ? 1 : -1;
    if (alist() != JL_NONE) {             /* right: the jack in; left: out */
        int j = JLIST[alist()].id[ui.cur];
        if (jack_on[j] != (d > 0)) {
            jack_set(j, d > 0);
            app_say(JACK_NAME[j], d > 0 ? "IN" : "OUT");
        }
    } else if (ui.view == V_HOME) {
        if ((int)ui.serum + d >= 0 && (int)ui.serum + d < 6)
            ui.serum = (uint8_t)(ui.serum + d);
    }
    ui.redraw = 1;
}

/* ------------------------------------------- PolyCarbon's state (SysEx) --- */
/* PolyCarbon sends its state to the port "PolyCarbon FM1": F0 7D 50 43 <type> ... F7 (Source/Fm1Out.h):
 * 01 page flags dest kit | 02 five bytes of 7 jack bits | 03 pairs cc value | 04 preset index (2 bytes) and its name */
static struct {
    uint8_t page, flags, dest, kit;
    uint8_t sq[37];                      /* the sequencer: mode slot length playing+1 cursor, then 32 notes (127 rest) */
    uint8_t seen, shift;                 /* a state message came in; PolyCarbon's Shift */
    uint32_t t;                          /* when the last one came */
    char name[25];
} pc;
static const uint8_t KIT_TO_OPT[5] = {2, 0, 1, 4, 3};   /* PolyCarbon's kit (606 808 909 SAMPLER CR78) -> O_KIT's place */

static void show_view(int v)             /* a screen without a jack going in: PolyCarbon already is there */
{
    if (v == ui.view)
        return;
    ui.view = (uint8_t)v;
    ui.sec = 0;
    ui.cur = 0;
    ui.redraw = 1;
}

static void pc_page(void)                /* the page PolyCarbon is on: follow it, unless a list or the sound screens are open */
{
    static const uint8_t PV[6] = {V_HOME, V_ARP, V_SEQ, V_FREE, V_LOOP, V_BASS};
    uint8_t v = PV[pc.page < 6u ? pc.page : 0u];
    if (pc.page == 4u && (pc.flags & 2u))
        v = V_DRUMS;
    if (pc.page == 5u && (pc.flags & 1u))
        v = V_SERUM;
    if (VIEW[ui.view].grp == G_MODE && VIEW[ui.view].jl == JL_NONE)
        show_view(v);
}

static int pc_section(void)              /* the section whose four knobs are PolyCarbon's ESP knobs now */
{
    switch (pc.page) {
    case 1: return S_ARP;
    case 2: return S_SEQ;
    case 3: return S_FREE;
    case 4: return (pc.flags & 2u) ? S_DRUMS : S_LOOP;
    case 5: return (pc.flags & 1u) ? S_SERUM : S_BASS;
    default: return S_HOME;
    }
}

static void cc_in(uint32_t cc, uint32_t v)   /* a controller PolyCarbon saw (Korg, FM-1, Ableton, a preset): show it */
{
    uint32_t s, k, d;
    if (cc == 11u || cc == 88u || cc == 89u || cc == 90u) {   /* ESP: the knobs of the page's own section */
        int ps = pc_section();
        for (k = 0; k < 4u; k++)
            if (SEC[ps].p[k].name && SEC[ps].p[k].cc == cc)
                pv[ps][k] = (uint8_t)v;
        return;
    }
    if (pc.page == 0u) {                 /* HOME: the mixer and the Serum volumes */
        for (d = 0; d < 7u; d++)
            if (MIX_CC[d] == cc) {
                mix_v[d] = (uint8_t)v;
                return;
            }
        for (d = 0; d < 6u; d++)
            if (SRM_CC[d] == cc) {
                srm_v[d] = (uint8_t)v;
                return;
            }
    }
    for (s = 0; s < (uint32_t)NSEC; s++)
        for (k = 0; k < 4u; k++)
            if (SEC[s].p[k].name && SEC[s].p[k].cc == cc && SEC[s].p[k].kind != K_PROG)
                pv[s][k] = (uint8_t)v;
}

static uint32_t state_sum(void)          /* a cheap sum of everything the screens show from PolyCarbon: redraw only when it changes */
{
    uint32_t h = pc.seen, i, k;
    for (i = 0; i < (uint32_t)NSEC; i++)
        for (k = 0; k < 4u; k++)
            h = h * 31u + pv[i][k];
    for (i = 0; i < 7u; i++)
        h = h * 31u + mix_v[i];
    for (i = 0; i < 6u; i++)
        h = h * 31u + srm_v[i];
    for (i = 0; i < (uint32_t)NJACK; i++)
        h = h * 31u + jack_on[i];
    for (i = 0; i < 37u; i++)
        h = h * 31u + pc.sq[i];
    for (i = 0; i < 24u && pc.name[i]; i++)
        h = h * 31u + (uint8_t)pc.name[i];
    return h * 31u + pc.page * 7u + pc.flags + set.program;
}

int app_sysex(const uint8_t *p, uint32_t n)
{
    uint32_t i, b, before;
    if (n < 5u || p[0] != 0x7Du || p[1] != 0x50u || p[2] != 0x43u)
        return 0;
    before = state_sum();
    pc.seen = 1;
    pc.t = plat_ms();
    if (p[3] == 1u && n >= 8u) {
        uint8_t old = pc.page;
        pc.page = p[4] & 127u;
        pc.flags = p[5] & 127u;
        pc.dest = p[6] & 127u;
        pc.kit = p[7] & 127u;
        pc.shift = (uint8_t)((pc.flags >> 4) & 1u);
        pv[S_SERUM2][0] = (uint8_t)((pc.dest % 7u * 128u + 64u) / 7u);
        pv[S_DRUMS][0] = (uint8_t)((KIT_TO_OPT[pc.kit % 5u] * 128u + 64u) / 5u);
        if (pc.page != old)
            pc_page();
    } else if (p[3] == 2u && n >= 9u) {
        for (i = 0; i < 5u; i++)
            for (b = 0; b < 7u; b++)
                if (i * 7u + b < (uint32_t)NJACK)
                    jack_on[i * 7u + b] = (uint8_t)((p[4u + i] >> b) & 1u);
    } else if (p[3] == 3u) {
        for (i = 4; i + 1u < n; i += 2u)
            cc_in(p[i], p[i + 1u]);
    } else if (p[3] == 6u) {
        for (i = 4; i + 2u < n; i += 3u) {
            uint32_t id = p[i] & 127u;
            if (id >= 48u)
                continue;
            lv[id].pk = p[i + 1u] & 127u;
            lv[id].vol = p[i + 2u] & 127u;
            if (lv[id].pk > lv[id].disp)
                lv[id].disp = lv[id].pk;
            if (lv[id].pk)
                lv[id].t = plat_ms();
            if (id < 7u)
                mix_v[id] = lv[id].vol;
        }
    } else if (p[3] == 5u && n >= 41u) {
        for (i = 0; i < 37u; i++)
            pc.sq[i] = p[4u + i] & 127u;
    } else if (p[3] == 4u && n >= 6u) {
        uint32_t idx = (uint32_t)(p[4] & 127u) << 7 | (p[5] & 127u);
        set.program = (uint8_t)(idx > 127u ? 127u : idx);
        for (i = 0; i < 24u && 6u + i < n; i++)
            pc.name[i] = (char)p[6u + i];
        pc.name[i] = 0;
    }
    if (state_sum() != before || (ui.view == V_LEVELS && p[3] == 6u))
        ui.redraw = 1;
    return 1;
}

/* ---------------------------------------------------------------- input --- */
static void midi_in(void)
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {   /* PolyCarbon's state echo comes here (later); for now: a program change */
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu;
        if ((st & 0xF0u) == 0xC0u && d1 != set.program) {
            set.program = (uint8_t)d1;
            ui.redraw = 1;
        }
    }
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k, now = plat_ms();
    int32_t e;
    touch_poll();
    keys = touch_keys();
    midi_in();
    for (k = 0; k < NKEYS; k++) {         /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k;
        uint32_t note = (uint32_t)(53 + (int32_t)k + 12 * set.octave) & 127u;
        if ((keys & bit) && !(ui.keys & bit)) {
            ui.vel[k] = (uint8_t)touch_vel(k);
            midi_out(pkt3(0x90u | set.chan, note, ui.vel[k] ? ui.vel[k] : 1u));
        } else if (!(keys & bit) && (ui.keys & bit)) {
            midi_out(pkt3(0x80u | set.chan, note, 0));
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if ((btn & bit) && !(ui.btn & bit))
            button_press((int)k);
        else if (!(btn & bit) && (ui.btn & bit))
            button_release((int)k);
    }
    if (ui.save_t && (btn >> B_SAVE & 1u) && now - ui.save_t >= 1000u) {   /* held: save */
        ui.save_t = 0;
        if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
            set_dirty = 0;
            app_say("SALVATO", "");
        } else {
            app_say("ERRORE", "SALVATAGGIO");
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0)
        select_turn(e);
    if ((e = plat_enc(EN_ALGO)) != 0)
        algo_turn(e);
    if ((e = plat_enc(EN_PRESET)) != 0) {   /* the preset, on every screen */
        int pr = (int)set.program + (e > 0 ? 1 : -1);
        if (pr >= 0 && pr <= 127) {
            set.program = (uint8_t)pr;
            set_dirty = 1;
            send_program((uint32_t)pr);
            ui.redraw = 1;
        }
    }
    for (k = 0; k < 4u; k++)
        if ((e = plat_enc((int)(EN_K1 + k))) != 0)
            knob_turn((int)k, e);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
}
void app_input_only(void) { input(); }

/* --------------------------------------------------------------- lights --- */
/* every button is lit at full; the button of the group you are in blinks (slowly on its first screen, faster on its
 * second); PLAY is green, red while Shift is held; a key held is lit */
static void leds(void)
{
    uint32_t now = plat_ms(), lb = (1u << NB) - 1u, b;
    for (b = 0; b < (uint32_t)NB; b++)
        if (BTN_V[b][0] == ui.view || BTN_V[b][1] == ui.view || (b == B_HOME && ui.view == V_LEVELS)) {
            uint32_t period = BTN_V[b][1] == ui.view ? 160u : 400u;
            if ((now / period) & 1u)
                lb &= ~(1u << b);
        }
    if (ui.shift)
        lb |= 1u << B_REC;
    plat_play_red(ui.shift);
    plat_glow(1);
    plat_leds(lb, ui.keys);
}

/* ----------------------------------------------------------------- draw --- */
static void draw_header(void)
{
    char t[44];
    const view_t *vw = &VIEW[ui.view];
    uint16_t col = GRP_COLOR[vw->grp];
    uint32_t now = plat_ms();
    int32_t x;
    cv_begin(240, 32, C_BLACK);
    if (now < ui.msg_until) {
        x = cv_text(10, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], col);
    } else {
        char n[8];
        int sh = ui.shift || pc.shift;
        cv_text(10, 2, &FONT_B, vw->name, col);
        t[0] = 'P';
        t[1] = 0;
        int_text((int)set.program + 1, n);
        text_cat(t, n);
        if (pc.seen && pc.name[0]) {
            text_cat(t, "  ");
            text_cat(t, pc.name);
        }
        cv_text(10, 20, &FONT_XS, t, C_GRAY);
        if (sh) {
            cv_rect(196, 6, 38, 20, col);
            cv_text(200, 10, &FONT_XS, "SHIFT", C_BLACK);
        } else {
            cv_text(200, 10, &FONT_XS, "SHIFT", C_DIM);
        }
    }
    cv_blit(0, 0);
}

static void draw_knob(int32_t x, int k, const prm_t *p, int v, uint16_t col, int hot)
{
    char t[24];
    int32_t h = 64, fill;
    uint32_t i;
    cv_rect(x, 30, 50, h, C_LINE);
    if (!p->name) {
        cv_text(x + 4, 34 + h, &FONT_XS, "-", C_DIM);
        return;
    }
    if (p->kind == K_CH || p->kind == K_ZN) {   /* positions: one slot each, the current one lit */
        int n = p->n, cur = v * n / 128;
        int32_t sh = h / (n < 12 ? n : 12);
        if (cur >= n) cur = n - 1;
        if (n <= 12) {
            for (i = 0; i < (uint32_t)n; i++)
                cv_rect(x + 2, 30 + h - (int32_t)(i + 1) * sh + 1, 46, sh - 2, (int)i == cur ? col : C_DIM);
        } else {
            fill = h * (cur + 1) / n;
            cv_rect(x + 2, 30 + h - fill, 46, fill, col);
        }
    } else {
        fill = (h - 4) * v / 127;
        cv_rect(x + 2, 30 + h - 2 - fill, 46, fill, hot ? C_WHITE : col);
    }
    value_text(p, v, t);
    cv_text(x, 98, &FONT_B, t, hot ? C_WHITE : col);
    cv_text(x, 118, &FONT_XS, p->name, C_GRAY);
    {
        char kk[4] = {'K', (char)('1' + k), 0, 0};
        cv_text(x + 36, 130, &FONT_XS, kk, C_DIM);
    }
}

static void draw_home(uint16_t col)   /* the mixer: seven bars, the chosen channel bright */
{
    uint32_t i;
    for (i = 0; i < 7u; i++) {
        int32_t x = 4 + (int32_t)i * 33, fill = 70 * mix_v[i] / 127;
        cv_rect(x, 22, 28, 72, C_LINE);
        cv_rect(x + 2, 22 + 72 - 2 - fill, 24, fill, i == ui.cur ? C_WHITE : col);
        cv_text(x, 100, &FONT_XS, MIX_NAME[i], i == ui.cur ? C_WHITE : C_GRAY);
    }
}

static void draw_list(uint16_t col)   /* a list of jacks: the line chosen with SELECT, ON / OFF */
{
    const jlist_t *jl = &JLIST[alist()];
    int32_t first = (int32_t)ui.cur - 3, i;
    if (first < 0)
        first = 0;
    if (first + 7 > (int32_t)jl->n)
        first = (int32_t)jl->n - 7 < 0 ? 0 : (int32_t)jl->n - 7;
    for (i = 0; i < 7 && first + i < (int32_t)jl->n; i++) {
        int j = jl->id[first + i];
        int32_t y = 20 + i * 17;
        int sel = first + i == (int32_t)ui.cur;
        if (sel)
            cv_rect(2, y - 1, 236, 16, C_LINE);
        cv_text(10, y, &FONT_XS, JACK_NAME[j], sel ? C_WHITE : C_GRAY);
        cv_text(190, y, &FONT_XS, jack_on[j] ? "ON" : "OFF", jack_on[j] ? col : C_DIM);
    }
}

static const char *const SQ_MODE[5] = {"NON INSERITO", "REGISTRA", "FERMO", "PLAY", "REVISIONE"};
static const char *const SQ_HINT[5][2] = {{"Il jack SEQ non e' inserito:", "premi SEQ per inserirlo"},
                                          {"Suona la nota del passo", "REC tocco = passo dopo, REC 2 s = fine"},
                                          {"REC tocco = Play", "Una nota = nuova sequenza"},
                                          {"REC tocco = Stop", "Un tasto = trasporta la sequenza"},
                                          {"Nota = cambia il passo", "REC 4 s = passo di pausa"}};

static void draw_seq(uint16_t col)       /* the step sequencer: 32 steps as a little piano roll, what to do, K1..K3 */
{
    uint32_t i, mode = pc.sq[0] < 5u ? pc.sq[0] : 0u, len = pc.sq[2], play = pc.sq[3], cur = pc.sq[4];
    uint32_t now = plat_ms();
    char t[24], n[8];
    for (i = 0; i < 32u; i++) {
        int32_t x = 4 + (int32_t)(i % 16u) * 14, y = 18 + (int32_t)(i / 16u) * 30;
        uint32_t note = pc.sq[5u + i];
        int in = i < len || (mode == 1u && i <= cur);
        int hot = (play && i + 1u == play) || (mode == 1u && i == cur) || (mode == 4u && i == cur);
        if (in) {
            cv_rect(x, y, 13, 28, hot ? C_LINE : C_BLACK);
            cv_rect(x, y + 26, 13, 2, C_DIM);
            if (note < 127u) {
                int32_t ry = y + 23 - (int32_t)(((int32_t)note - 36) * 22 / 60);
                if (ry < y) ry = y;
                if (ry > y + 23) ry = y + 23;
                cv_rect(x + 1, ry, 11, 4, hot ? C_WHITE : col);
            }
        } else {
            cv_rect(x, y + 26, 13, 2, C_LINE);
        }
    }
    t[0] = 0;
    text_cat(t, SQ_MODE[mode]);
    if (!pc.seen)
        t[0] = 0, text_cat(t, "PC non collegato");
    cv_text(110, 4, &FONT_XS, t, (mode == 1u && ((now / 350u) & 1u)) ? C_WHITE : col);
    {   /* K1 variation, K2 slot, K3 speed */
        static const int32_t X[3] = {4, 92, 170};
        static const char *const L[3] = {"Variazione", "Slot", "Velocita'"};
        uint32_t k;
        for (k = 0; k < 3u; k++) {
            uint32_t v = pv[S_SEQ][k];
            int hot = ui.turn_t[k] && now - ui.turn_t[k] < 300u;
            t[0] = 0;
            if (k == 0u) {
                uint32_t z = v * 21u / 128u;
                if (z == 0u)
                    text_cat(t, "REGISTRATO");
                else if (z == 19u)
                    text_cat(t, "SPLIT");
                else if (z >= 20u)
                    text_cat(t, "ARP");
                else {
                    text_cat(t, "VAR ");
                    int_text((int32_t)z, n);
                    text_cat(t, n);
                }
            } else if (k == 1u) {
                text_cat(t, "SLOT ");
                int_text((int32_t)(v * 8u / 128u) + 1, n);
                text_cat(t, n);
            } else {
                int_text((int32_t)(v * 100u / 127u), n);
                text_cat(t, n);
                text_cat(t, "%");
            }
            cv_text(X[k], 80, &FONT_XS, L[k], C_GRAY);
            cv_text(X[k], 94, &FONT_B, t, hot ? C_WHITE : col);
        }
    }
    cv_text(6, 114, &FONT_XS, SQ_HINT[mode][0], C_GRAY);
    cv_text(6, 128, &FONT_XS, SQ_HINT[mode][1], C_GRAY);
}

static void draw_levels(uint16_t col)    /* every channel and every sound sounding: a live meter and its volume */
{
    uint8_t ids[48];
    int n = lv_rows(ids), first, i, seg;
    char t[16], v[10];
    if (ui.cur >= n)
        ui.cur = (uint8_t)(n - 1);
    first = (int)ui.cur - 3;
    if (first < 0)
        first = 0;
    if (first + 7 > n)
        first = n - 7 < 0 ? 0 : n - 7;
    for (i = 0; i < 7 && first + i < n; i++) {
        int id = ids[first + i], sel = first + i == (int)ui.cur;
        int32_t y = 18 + i * 17;
        int vol = id < 7 ? mix_v[id] : lv[id].vol, lit = (int)lv[id].disp * 22 / 127;
        if (sel)
            cv_rect(2, y - 1, 236, 16, C_LINE);
        lv_name(id, t);
        cv_text(6, y, &FONT_XS, t, sel ? C_WHITE : C_GRAY);
        for (seg = 0; seg < 22; seg++) {
            uint16_t c = seg < 17 ? RGB(80, 220, 120) : seg < 20 ? RGB(255, 200, 40) : RGB(240, 70, 60);
            cv_rect(62 + seg * 5, y + 2, 4, 10, seg < lit ? c : C_DIM);
        }
        int_text(id < 7 ? vol * 100 / 127 : vol * 150 / 127, v);
        text_cat(v, "%");
        cv_text(184, y, &FONT_XS, v, sel ? C_WHITE : col);
    }
}

static void draw_body(void)
{
    const view_t *vw = &VIEW[ui.view];
    uint16_t col = GRP_COLOR[vw->grp];
    char t[40];
    uint32_t now = plat_ms(), k;
    cv_begin(240, 144, C_BLACK);
    t[0] = 0;
    if (vw->nsec) {
        char n[8];
        if (in_xlist())
            text_cat(t, XL_TITLE[ui.sec - vw->nsec]);
        else
            text_cat(t, SEC[cur_sec()].title);
        if (nsections() > 1) {
            text_cat(t, "  ");
            int_text(ui.sec + 1, n);
            text_cat(t, n);
            text_cat(t, "/");
            int_text(nsections(), n);
            text_cat(t, n);
            text_cat(t, in_xlist() ? "  K1 riga, ALGO on/off" : "  SELECT: sezioni");
        }
    } else if (vw->jl != JL_NONE) {
        text_cat(t, "SELECT sceglie, ALGO: dentro/fuori");
    } else if (ui.view == V_LEVELS) {
        text_cat(t, "SUONANO ORA  K1 scorri, K2 volume");
    }
    cv_text(6, 4, &FONT_XS, t, col);
    if (ui.view == V_LEVELS) {
        draw_levels(col);
    } else if (alist() != JL_NONE) {
        draw_list(col);
    } else if (ui.view == V_SEQ) {
        draw_seq(col);
    } else if (ui.view == V_HOME) {
        draw_home(col);
        {   /* the four knobs of HOME, below the bars */
            static const int32_t X[4] = {4, 62, 120, 178};
            for (k = 0; k < 4u; k++) {
                const prm_t *p = &SEC[S_HOME].p[k];
                char s[24];
                int v = k == 0 ? mix_v[ui.cur] : k == 3 ? srm_v[ui.serum] : pv[S_HOME][k];
                int hot = ui.turn_t[k] && now - ui.turn_t[k] < 300u;
                value_text(p, v, s);
                cv_text(X[k], 114, &FONT_XS, k == 0 ? MIX_NAME[ui.cur] : k == 3 ? O_SERUM[ui.serum] : p->name, C_GRAY);
                cv_text(X[k], 126, &FONT_B, s, hot ? C_WHITE : col);
            }
        }
    } else if (vw->nsec) {
        for (k = 0; k < 4u; k++) {
            const prm_t *p = &SEC[cur_sec()].p[k];
            draw_knob(4 + (int32_t)k * 59, (int)k, p, pv[cur_sec()][k], col, ui.turn_t[k] && now - ui.turn_t[k] < 300u);
        }
    }
    cv_blit(0, 36);
}

static void draw_keys(void)
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS, BK[11] = PLAT_BLACK_KEYS;
    static const uint8_t AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};
    uint32_t i;
    char t[16];
    uint16_t col = GRP_COLOR[VIEW[ui.view].grp];
    cv_begin(240, 60, C_BLACK);
    for (i = 0; i < 16u; i++) {
        uint32_t k = WK[i];
        cv_rect(4 + (int32_t)i * 14, 14, 13, 14, (ui.keys >> k & 1u) ? col : C_DIM);
    }
    for (i = 0; i < 11u; i++) {
        uint32_t k = BK[i];
        cv_rect(4 + (int32_t)AT[i] * 14 + 8, 0, 11, 12, (ui.keys >> k & 1u) ? col : C_LINE);
    }
    cv_text(4, 36, &FONT_XS, "OTTAVA", C_GRAY);
    t[0] = set.octave < 0 ? '-' : '+';
    t[1] = (char)('0' + (set.octave < 0 ? -set.octave : set.octave));
    t[2] = 0;
    cv_text(54, 36, &FONT_XS, t, col);
    cv_text(90, 36, &FONT_XS, "CANALE", C_GRAY);
    {
        char n[8];
        int_text((int)set.chan + 1, n);
        cv_text(140, 36, &FONT_XS, n, col);
    }
    {
        int live = pc.seen && plat_ms() - pc.t < 4000u;
        cv_text(200, 36, &FONT_XS, live ? "PC ok" : "PC --", live ? col : C_DIM);
    }
    if (set_dirty)
        cv_text(4, 48, &FONT_XS, "SAVE: tieni premuto 1 secondo", C_DIM);
    cv_blit(0, 180);
}

static void draw(void)
{
    draw_header();
    draw_body();
    draw_keys();
}

void app_ui_init(void)
{
    uint32_t s, k;
    touch_on(1);
    for (s = 0; s < (uint32_t)NSEC; s++)
        for (k = 0; k < 4u; k++)
            pv[s][k] = SEC[s].p[k].def;
    ui.view = V_HOME;
    ui.sec = 0;
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_ms;
    uint32_t now = plat_ms();
    input();
    leds();
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    if (ui.view == V_LEVELS && now - last_ms >= 70u) {   /* the meters fall back */
        int q;
        for (q = 0; q < 48; q++)
            lv[q].disp = lv[q].disp > lv[q].pk + 6u ? (uint8_t)(lv[q].disp - 6u) : lv[q].pk;
        ui.redraw = 1;
    }
    if (now - last_ms >= 100u) {          /* the knobs' brightness after a turn goes back down */
        last_ms = now;
        for (int q = 0; q < 4; q++)       /* a knob's highlight fading after a turn */
            if (ui.turn_t[q] && now - ui.turn_t[q] < 400u)
                ui.redraw = 1;
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw();
    }
}
