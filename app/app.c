/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal
 * Copyright (C) 2026 Ashveen */
/* Quartic, milestone 1 (the skeleton): the template's voice, keys, MIDI and settings, with Quartic's screens on top:
 * HOME (the four players), ROOM, SETUP, FORM, PLAYER and SAVE, each with four knob parameters (K1 to K4), in the ECM
 * look (black, white, gray, red). A quiet clock walks the ten-module form. Milestone 2 adds the four voices (voices.c),
 * playing fixed test patterns on PLAY, with a small early reverb. The roles on HOME are still placeholders. The values live in memory; SAVE still stores only the template's settings (octave, wave).
 * Part of the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"

#define SET_MAGIC 0x54504C31u            /* "TPL1": the settings record; another magic loads defaults */
typedef struct {
    uint32_t magic;
    int8_t octave;                       /* -2 .. +2 */
    uint8_t wave;                        /* 0 sine, 1 triangle */
    uint8_t ble_off;                     /* Bluetooth switched off (REC held); 0, the default: on */
    uint8_t rsv[1];
} settings_t;
static settings_t set;
static uint8_t set_dirty;                /* changed since the last save: SAVE is lit */

static const char *const WAVE_NAME[] = {"SINE", "TRIANGLE"};
/* the controls by their names in plat.h, in its order */
static const char *const BTN_NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                         "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_NAME[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

/* ------------------------------------------------------------------ voice --- */
/* one voice, the last note wins; the main loop and MIDI in set it, the audio interrupt plays it */
static volatile int32_t voice_note = -1;     /* MIDI note, -1 = released */
static volatile float voice_vel = 1.0f;      /* the note's velocity, 0..1 */
static float voice_phase, voice_level, gain_now;   /* gain_now glides to MASTER: no step at a block's edge */

static void note_on(int32_t note, uint32_t vel)
{
    voice_vel = (float)vel / 127.0f;
    voice_note = note;
}
static void note_off(int32_t note)
{
    if (voice_note == note)
        voice_note = -1;
}

static volatile uint32_t midi_last, midi_last_port, midi_count;   /* the last message in (shown), and how many */
static void midi_in(void)                    /* audio interrupt: the packets that came in */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = pkt >> 24;
        if (st != 0xF8u && st != 0xFEu) {    /* (clock and active sensing would flood the screen) */
            midi_last = pkt;
            midi_last_port = (uint32_t)port;
            midi_count++;
        }
        if ((st & 0xF0u) == 0x90u && d2)
            note_on((int32_t)d1, d2);
        else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u)
            note_off((int32_t)d1);
    }
}

/* --------------------------------------------------------------- settings --- */
static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.octave = 0;
    set.wave = 0;
    set.ble_off = 0;
}

static void settings_load(void)          /* the saved settings, or the defaults when there are none or they are wrong */
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC
        || set.octave < -2 || set.octave > 2 || set.wave > 1u || set.ble_off > 1u)
        settings_defaults();
}

static void model_defaults(void);
void app_init(void)
{
    settings_load();
    model_defaults();
}

/* ------------------------------------------------------------------ model --- */
/* Quartic's screens, each with four knob parameters (K1 to K4); the values live in memory (rooms are saved in a later milestone) */
enum { S_HOME, S_ROOM, S_SETUP, S_FORM, S_PLAYER, S_SAVE, NSCR };
static const char *const SCR_NAME[NSCR] = {"HOME", "ROOM", "SETUP", "FORM", "PLAYER", "SAVE"};
static const char *const SCR_SOON[NSCR] = {"", "K1 ONLY", "", "SEED SOON", "LEVEL, TONE", "ROOMS SOON"};
static const uint8_t SCR_BTN[NSCR] = {B_HOME, B_GLO, B_SEL, B_SEQ, B_EDIT, B_SAVE};   /* the button that opens each */
typedef struct {
    const char *name;
    int16_t min, max, def;
} param_t;
static const param_t PARAMS[NSCR][4] = {
    {{"DENSITY", 0, 99, 50}, {"TENSION", 0, 99, 20}, {"LEAD", 0, 4, 0}, {"MODULE", 0, 9, 0}},
    {{"ROOM", 0, 99, 40}, {"DISTANCE", 0, 99, 30}, {"MATTER", 0, 99, 50}, {"ORBIT", 0, 99, 50}},
    {{"KEY", 0, 11, 2}, {"MODE", 0, 3, 0}, {"TEMPO", 50, 140, 80}, {"METER", 0, 1, 0}},
    {{"SEED A", 0, 9999, 0}, {"SEED B", 0, 9999, 0}, {"LENGTH", 2, 30, 8}, {"DRIFT", 0, 99, 20}},
    {{"TALK", 0, 99, 0}, {"LOOSE", 0, 99, 0}, {"TONE", 0, 99, 50}, {"LEVEL", 0, 99, 70}},
    {{"", 0, 0, 0}, {"", 0, 0, 0}, {"", 0, 0, 0}, {"", 0, 0, 0}},
};
static const char *const PL_NAME[4] = {"DRUMS", "BASS", "KEYS", "MELODIST"};
static const char *const LEAD_NAME[5] = {"AUTO", "DRUMS", "BASS", "KEYS", "MELODIST"};
static const char *const KEY_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const MODE_NAME[4] = {"DORIAN", "LYDIAN", "AEOLIAN", "PHRYGIAN"};
static const char *const ROLE_NAME[4] = {"LEAD", "SUPPORT", "COMP", "REST"};
enum { R_LEAD, R_SUPPORT, R_COMP, R_REST };

#define NMOD 10
static const char *const MOD_NAME[NMOD] = {"OPEN", "THEME", "VARIATION", "CALL & RESPONSE", "FEATURE",
                                           "SWELL", "STROLL", "HUSH", "REPRISE", "DRIFT"};
static const char *const MOD_SHORT[NMOD] = {"OPEN", "THEME", "VARY", "C&R", "FEATURE", "SWELL", "STROLL",
                                            "HUSH", "REPRISE", "DRIFT"};
static const uint8_t MOD_BARS[NMOD] = {16, 16, 16, 24, 24, 16, 16, 8, 16, 8};   /* 160 bars: 8 minutes at 80 BPM in 4/4 */
static const uint8_t MOD_END[NMOD] = {20, 35, 45, 60, 70, 100, 40, 5, 35, 5};   /* the arc's height at each module's end */
#define ARC_START 5
/* the roles (drums, bass, keys, melodist) in each module: placeholders until the players listen (milestone 3) */
static const uint8_t MOD_ROLES[NMOD][4] = {
    {R_REST, R_SUPPORT, R_LEAD, R_REST},       {R_SUPPORT, R_SUPPORT, R_COMP, R_LEAD},
    {R_COMP, R_SUPPORT, R_SUPPORT, R_LEAD},    {R_COMP, R_SUPPORT, R_SUPPORT, R_SUPPORT},   /* call and response: moves */
    {R_COMP, R_COMP, R_COMP, R_COMP},                                                       /* feature: moves */
    {R_SUPPORT, R_SUPPORT, R_SUPPORT, R_LEAD}, {R_COMP, R_COMP, R_COMP, R_COMP},
    {R_REST, R_REST, R_COMP, R_REST},          {R_SUPPORT, R_SUPPORT, R_COMP, R_LEAD},
    {R_REST, R_REST, R_REST, R_REST},
};

static int16_t val[NSCR][4];                 /* each screen's four values (PLAYER's are pval[player]) */
static int16_t pval[4][4];                   /* the four players' TALK, LOOSE, TONE, LEVEL */
static uint8_t scr, pl;                      /* the screen showing, and the player PLAYER shows */
static uint8_t seed_rolled;                  /* the seed on FORM was rolled by PLAY, not typed: PLAY rolls it again */

static int16_t *vp(uint32_t s, uint32_t i) { return s == S_PLAYER ? &pval[pl][i] : &val[s][i]; }

static void model_defaults(void)
{
    static const int16_t TALK[4] = {45, 35, 40, 55}, LOOSE[4] = {10, 30, 40, 70};
    uint32_t s, i;
    for (s = 0; s < NSCR; s++)
        for (i = 0; i < 4u; i++)
            val[s][i] = PARAMS[s][i].def;
    for (i = 0; i < 4u; i++) {
        pval[i][0] = TALK[i];
        pval[i][1] = LOOSE[i];
        pval[i][2] = i == 2u ? 1 : i == 3u || i == 1u ? 0 : PARAMS[S_PLAYER][2].def;   /* bass: PLUCK, keys: PAD (1), melodist: KOTO (0) */
        pval[i][3] = PARAMS[S_PLAYER][3].def;
    }
    scr = S_HOME;
    pl = 0;
    seed_rolled = 0;
}

/* the clock: bars, counted in thousandths; the form is 20 bars a minute of LENGTH (160 bars at 8) */
static struct {
    uint8_t play;
    uint8_t mod;                             /* the module now */
    uint32_t milli;                          /* position in the cycle, thousandths of a bar */
    uint32_t frac;                           /* the rest of a thousandth, in thousandths of a ms */
    uint32_t last_ms;
} clk;

static uint32_t cycle_bars(void) { return 20u * (uint32_t)val[S_FORM][2]; }
static uint32_t mod_bound(uint32_t i)        /* the bar a module starts at (i = NMOD: the cycle's end) */
{
    uint32_t b = 0, k;
    for (k = 0; k < i; k++)
        b += MOD_BARS[k];
    return b * (uint32_t)val[S_FORM][2] / 8u;
}
static uint32_t module_at(uint32_t bar)
{
    uint32_t i;
    for (i = 0; i + 1u < NMOD; i++)
        if (bar < mod_bound(i + 1u))
            break;
    return i;
}
static uint32_t bar_ms(void) { return 60000u * (val[S_SETUP][3] ? 6u : 4u) / (uint32_t)val[S_SETUP][2]; }
static uint32_t arc_at(uint32_t milli)       /* the arc's height, 0..100 */
{
    uint32_t i = module_at(milli / 1000u), a = mod_bound(i) * 1000u, b = mod_bound(i + 1u) * 1000u;
    int32_t v0 = i ? MOD_END[i - 1u] : ARC_START, v1 = MOD_END[i];
    return (uint32_t)(v0 + (v1 - v0) * (int32_t)(milli - a) / (int32_t)(b - a));
}
static void clock_jump(uint32_t m)           /* the conductor asks for a module: it starts now */
{
    clk.milli = mod_bound(m) * 1000u;
    clk.frac = 0;
    clk.mod = (uint8_t)m;
}
static uint32_t clock_tick(uint32_t now)     /* 1: the module changed */
{
    uint32_t dt = now - clk.last_ms, t, old = clk.mod, bars;
    clk.last_ms = now;
    if (clk.play) {
        t = dt * 1000u + clk.frac;
        clk.milli += t / bar_ms();
        clk.frac = t % bar_ms();
        bars = cycle_bars();
        if (clk.milli / 1000u >= bars)       /* the cycle ends: OPEN again */
            clk.milli -= bars * 1000u;
    }
    if (clk.milli / 1000u >= cycle_bars())   /* LENGTH was turned down under the clock */
        clk.milli = 0;
    clk.mod = (uint8_t)module_at(clk.milli / 1000u);
    val[S_HOME][3] = clk.mod;
    return clk.mod != old;
}

static uint32_t role_of(uint32_t p)          /* a player's role now: the module's, moved by call and response, feature, LEAD */
{
    uint32_t m = clk.mod, r = MOD_ROLES[m][p], bar = clk.milli / 1000u, lead = (uint32_t)val[S_HOME][2], k;
    if (m == 3u && p >= 2u)                  /* call and response: keys and melodist take turns, 2 bars each */
        r = (p == 2u) == (((bar / 2u) & 1u) == 0u) ? R_LEAD : R_SUPPORT;
    if (m == 4u) {                           /* feature: each player in turn, a quarter of it each */
        k = (bar - mod_bound(4u)) * 4u / (mod_bound(5u) - mod_bound(4u));
        r = p == (k & 3u) ? R_LEAD : R_COMP;
    }
    if (lead)                                /* the conductor named a leader */
        r = p == lead - 1u ? R_LEAD : (r == R_LEAD ? R_SUPPORT : r);
    return r;
}
#include "voices.c"                      /* the four voices, the patterns and the reverb (milestone 2) */

static uint32_t activity_of(uint32_t p)      /* how busy: 0..100 */
{
    static const uint8_t BASE[4] = {80, 50, 35, 6};
    uint32_t a = BASE[role_of(p)] * (30u + arc_at(clk.milli) * 70u / 100u) / 100u;
    a = a * (50u + (uint32_t)val[S_HOME][0]) / 100u;
    return a > 100u ? 100u : a;
}

static void roll_seed(uint32_t now)          /* PLAY with the seed at 0000-0000 (or last rolled): a new random seed */
{
    static uint32_t x = 0x9E3779B9u;
    x ^= now * 2654435761u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    val[S_FORM][0] = (int16_t)(x % 10000u);
    val[S_FORM][1] = (int16_t)((x / 10000u) % 10000u);
    seed_rolled = 1;
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];                     /* a short message over the header */
    uint32_t msg_until;
    uint32_t keys, btn;                  /* held at the last input */
    uint8_t vel[NKEYS], prs[NKEYS];      /* each key's last velocity, and its pressure while held */
    int32_t last_key;                    /* the key pressed last */
    uint8_t looking;                     /* Bluetooth MIDI devices: REC pressed, the scan's list up (lib/btdev) */
    uint32_t rec_t;                      /* REC went down (0: not held, or its hold already acted) */
    int32_t turns[NE];                   /* detents since boot, per encoder */
    uint32_t turned_at[NE];              /* when each was last turned */
    uint32_t flash_until[4];             /* each player's quadrant flashes when it plays */
    uint8_t redraw;
} ui;

/* the look: ECM covers. Black, white, gray, and red as the only accent */
#define Q_RED RGB(214, 32, 32)
#define Q_G1 RGB(100, 100, 106)                /* rules, resting frames */
#define Q_G2 RGB(184, 184, 190)                /* labels */
#define Q_G3 RGB(226, 226, 230)              /* secondary text */
static const uint16_t Q_FLASH = RGB(44, 44, 50);
static const uint16_t Q_REST = RGB(88, 88, 94), Q_RESTF = RGB(44, 44, 50);   /* a resting player fades */
static const uint16_t Q_GLOW = RGB(46, 8, 8);   /* the leader's quadrant glows a faint red */

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)     /* signed, no padding */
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

static void pad4_text(int32_t v, char *b)    /* 0000 .. 9999 */
{
    b[0] = (char)('0' + v / 1000 % 10);
    b[1] = (char)('0' + v / 100 % 10);
    b[2] = (char)('0' + v / 10 % 10);
    b[3] = (char)('0' + v % 10);
    b[4] = 0;
}

static void vtext(uint32_t s, uint32_t i, char *b, int shortname)   /* a parameter's value as the screen says it */
{
    int32_t v = *vp(s, i);
    b[0] = 0;
    if (s == S_HOME && i == 2u)
        text_cat(b, LEAD_NAME[v]);
    else if (s == S_HOME && i == 3u)
        text_cat(b, shortname ? MOD_SHORT[v] : MOD_NAME[v]);
    else if (s == S_SETUP && i == 0u)
        text_cat(b, KEY_NAME[v]);
    else if (s == S_SETUP && i == 1u)
        text_cat(b, MODE_NAME[v]);
    else if (s == S_SETUP && i == 3u)
        text_cat(b, v ? "6/4" : "4/4");
    else if (s == S_PLAYER && i == 2u && pl == 1u)
        text_cat(b, BASS_NAME[(uint32_t)v % NBASS]);   /* bass: its own short list */
    else if (s == S_PLAYER && i == 2u && pl >= 2u)
        text_cat(b, PRE_NAME[(uint32_t)v % NPRE]);   /* keys and melodist: TONE is one preset of the shared pool */
    else if (s == S_FORM && i < 2u)
        pad4_text(v, b);
    else if (s == S_FORM && i == 2u) {
        int_text(v, b);
        text_cat(b, " MIN");
    } else
        int_text(v, b);
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {                          /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void octave_text(char *t)
{
    t[0] = set.octave < 0 ? '-' : '+';
    t[1] = (char)('0' + (set.octave < 0 ? -set.octave : set.octave));
    t[2] = 0;
}

/* a screen reader that has just started listening (or asks) hears the whole screen */
static void speak(void)
{
    char t[200], o[4], v[24];
    uint32_t i;
    if (ann_on() && ann_where()) {
        octave_text(o);
        t[0] = 0;
        text_cat(t, APP_NAME ". OCTAVE ");
        text_cat(t, o);
        text_cat(t, ". WAVE ");
        text_cat(t, WAVE_NAME[set.wave]);
        text_cat(t, ". ");
        text_cat(t, SCR_NAME[scr]);
        if (scr == S_PLAYER) {
            text_cat(t, " ");
            text_cat(t, PL_NAME[pl]);
        }
        if (scr == S_HOME) {
            text_cat(t, ". ");
            text_cat(t, MOD_NAME[clk.mod]);
            text_cat(t, clk.play ? " PLAYING" : " STOPPED");
        }
        if (scr != S_SAVE)
            for (i = 0; i < 4u; i++) {
                text_cat(t, ". ");
                text_cat(t, PARAMS[scr][i].name);
                text_cat(t, " ");
                vtext(scr, i, v, 0);
                text_cat(t, v);
            }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void note_name(int32_t note, char *b)
{
    static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char o[12];
    b[0] = 0;
    text_cat(b, N[note % 12]);
    int_text(note / 12 - 1, o);
    text_cat(b, o);
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(set.octave + d, -2, 2);
    char t[4];
    if (o == set.octave)
        return;
    voice_note = -1;                         /* a key held across the change would not find its note off */
    set.octave = (int8_t)o;
    set_dirty = 1;
    octave_text(t);
    app_say("OCTAVE", t);
}

int template_ble_off(void) { return set.ble_off; }

/* REC held a second: Bluetooth off or on (kept with the settings, so it stays so at the next power-on) */
static void ble_toggle(void)
{
    set.ble_off = (uint8_t)!set.ble_off;
    set_dirty = 1;
    plat_ble_enable(!set.ble_off);
    app_say("BLUETOOTH", set.ble_off ? "OFF" : "ON");
}

/* REC: a Bluetooth MIDI device (FM1B_BLE_CENTRAL, lib/btdev): look for devices, then connect to the one ALGORITHM
 * picks, then let it go */
static void ble_device_say(void)
{
    char name[21];
    if (btdev_found(btdev_pick(), name, 0))
        app_say("DEVICE", name);
    else
        app_say("BLE", "SCANNING");
}
static void ble_device_button(void)
{
    int ev;
    if (!btdev_busy() && !ui.looking) {
        ui.looking = 1;
        app_say("BLE", "SCANNING");
        return;
    }
    ev = btdev_save();
    ui.looking = 0;
    app_say(ev == BTDEV_CONNECTING ? btdev_word(ev) : "BLE", ev == BTDEV_CONNECTING ? btdev_name() : btdev_word(ev));
}

static void screen_go(uint32_t s)
{
    char t[16];
    scr = (uint8_t)s;
    t[0] = 0;
    if (s == S_PLAYER)
        text_cat(t, PL_NAME[pl]);
    app_say(SCR_NAME[s], t);
}

static void play_toggle(void)
{
    uint32_t now = plat_ms();
    if (clk.play) {
        clk.play = 0;
        sq_play = 0;
        app_say("STOP", "");
        return;
    }
    if ((val[S_FORM][0] == 0 && val[S_FORM][1] == 0) || seed_rolled)   /* 0000-0000: a new seed each time */
        roll_seed(now);
    clk.play = 1;                            /* from OPEN */
    clk.milli = 0;
    clk.frac = 0;
    clk.last_ms = now;
    sq_restart = 1;                          /* the voices begin at bar 1 */
    sq_play = 1;
    app_say("PLAY", "");
}

static void knob_turn(uint32_t i, int32_t e)
{
    const param_t *p = &PARAMS[scr][i];
    int16_t *v = vp(scr, i);
    int32_t step = e, n;
    char t[24];
    if (scr == S_FORM && i < 2u && (e >= 3 || e <= -3))
        step = e * 10;                       /* a fast turn: tens, so a seed can be set in a few turns */
    n = clamp((int32_t)*v + step, p->min, p->max);
    if (scr == S_PLAYER && i == 2u && pl == 1u)
        n = clamp(n, 0, NBASS - 1);          /* bass: TONE picks one of its presets */
    if (scr == S_PLAYER && i == 2u && pl >= 2u)
        n = clamp(n, 0, NPRE - 1);           /* keys and melodist: TONE picks a preset from the shared pool */
    if (scr == S_FORM && i < 2u)
        seed_rolled = 0;                     /* a typed seed stays */
    *v = (int16_t)n;
    if (scr == S_HOME && i == 3u)
        clock_jump((uint32_t)n);             /* MODULE: ask for it */
    vtext(scr, i, t, 0);
    app_say(p->name, t);
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();                            /* the sensed keys' presses, velocities and pressure */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k, v;
        int32_t note = 53 + (int32_t)k + 12 * set.octave;
        if ((keys & bit) && !(ui.keys & bit)) {
            v = touch_vel(k);
            ui.vel[k] = (uint8_t)v;
            ui.prs[k] = 0;
            ui.last_key = (int32_t)k;
            note_on(note, v);
            plat_midi_send(0x09u | 0x90u << 8 | (uint32_t)note << 16 | v << 24, TO_USB | TO_BLE);   /* BLE: if built with it */
        } else if (!(keys & bit) && (ui.keys & bit)) {
            ui.prs[k] = 0;
            note_off(note);
            plat_midi_send(0x08u | 0x80u << 8 | (uint32_t)note << 16, TO_USB | TO_BLE);
        } else if ((keys & bit) && touch_pressure(k) != ui.prs[k]) {   /* pressure: poly aftertouch */
            ui.prs[k] = touch_pressure(k);
            plat_midi_send(0x0Au | 0xA0u << 8 | (uint32_t)note << 16 | (uint32_t)ui.prs[k] << 24, TO_USB | TO_BLE);
        }
    }
    for (k = 0; k < NB; k++) {               /* a button pressed: it opens its screen, or does its job */
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_OCTDN)
            octave_step(-1);
        else if (k == B_OCTUP)
            octave_step(1);
        else if (k == B_REC && FM1B_BLE)
            ui.rec_t = plat_ms();                /* a press: on release (a hold switches Bluetooth) */
        else if (k == B_PLAY)
            play_toggle();
        else if (k == B_HOME)
            screen_go(S_HOME);
        else if (k == B_GLO)
            screen_go(S_ROOM);
        else if (k == B_SEL)
            screen_go(S_SETUP);
        else if (k == B_SEQ)
            screen_go(S_FORM);
        else if (k == B_EDIT)
            screen_go(S_PLAYER);
        else if (k == B_SAVE) {              /* milestone 1: only the settings (octave, wave) are stored; rooms come later */
            scr = S_SAVE;
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else {
                app_say("SAVE", "FAILED");
            }
        } else {
            app_say("BUTTON", BTN_NAME[k]);
        }
    }
    if (FM1B_BLE && ui.rec_t) {             /* REC: held a second, Bluetooth on / off; a press, a device */
        if (btn >> B_REC & 1u) {
            if (plat_ms() - ui.rec_t >= 1000u) {
                ui.rec_t = 0;
                ble_toggle();
            }
        } else {
            ui.rec_t = 0;
            if (FM1B_BLE_CENTRAL && !set.ble_off)
                ble_device_button();
            else
                app_say("BUTTON", "REC");
        }
    }
    for (k = 0; k < NE; k++) {               /* an encoder turned: K1..K4 change this screen's values */
        char t[12];
        if ((e = plat_enc((int)k)) == 0)
            continue;
        ui.turns[k] += e;
        ui.turned_at[k] = plat_ms();
        ui.redraw = 1;
        if (k == EN_ALGO && FM1B_BLE_CENTRAL && ui.looking) {
            btdev_choose(btdev_pick() + e);
            ble_device_say();
        } else if (k == EN_PRESET) {
            set.wave ^= 1u;
            set_dirty = 1;
            app_say("WAVE", WAVE_NAME[set.wave]);
        } else if (k >= EN_K1 && k <= EN_K4 && scr != S_SAVE) {
            knob_turn(k - EN_K1, e);
        } else if (k == EN_SELECT && scr == S_PLAYER) {
            pl = (uint8_t)(((int32_t)pl + e) & 3);
            app_say("PLAYER", PL_NAME[pl]);
        } else {
            int_text(ui.turns[k], t);
            app_say(ENC_NAME[k], t);
        }
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);                            /* the unlit buttons glow, readable in the dark */
    plat_leds(btn | (set_dirty ? 1u << B_SAVE : 0u) | 1u << SCR_BTN[scr] | (clk.play ? 1u << B_PLAY : 0u), keys);
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------------------ screens --- */
/* drawn in three strips of 80 rows: every call draws the whole screen, the canvas keeps its own rows */
static int32_t sy;
static void qr(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { cv_rect(x, y - sy, w, h, c); }
static int32_t qt(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    return cv_text(x, y - sy, f, s, c);
}
static void ql(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) { cv_line(x0, y0 - sy, x1, y1 - sy, c); }
static void qframe(int32_t x, int32_t y, int32_t w, int32_t h, int32_t t, uint16_t c)
{
    qr(x, y, w, t, c);
    qr(x, y + h - t, w, t, c);
    qr(x, y, t, h, c);
    qr(x + w - t, y, t, h, c);
}
static void qright(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    qt(x - text_w(f, s), y, f, s, c);
}

static void draw_title(const char *name, const char *right)
{
    qt(10, 8, &FONT_B, name, C_WHITE);
    if (right[0])
        qright(230, 12, &FONT_XS, right, Q_G2);
}

static void draw_knobs(void)                 /* the bottom strip, the same on every screen: four labels and numbers */
{
    uint32_t i, now = plat_ms();
    char t[24];
    qr(10, 206, 220, 1, Q_G1);
    if (scr == S_SAVE)
        return;
    for (i = 0; i < 4u; i++) {
        int32_t x = 10 + (int32_t)i * 56;
        int lit = ui.turned_at[EN_K1 + i] && now - ui.turned_at[EN_K1 + i] < 400u;
        vtext(scr, i, t, 1);
        const felucca_font_t *f = text_w(&FONT_B, t) <= 52 ? &FONT_B : (text_w(&FONT_S, t) <= 52 ? &FONT_S : &FONT_XS);
        qt(x, 211, &FONT_XS, PARAMS[scr][i].name, lit ? C_WHITE : Q_G2);
        qt(x, f == &FONT_B ? 221 : (f == &FONT_S ? 224 : 227), f, t, lit ? Q_RED : C_WHITE);   /* bold; a long word (PHRYGIAN) in a smaller face stays in its column */
    }
}

static void draw_home(void)
{
    uint32_t i, now = plat_ms(), note = voice_note >= 0;
    char t[24];
    int32_t x0 = 10, w = 220, px, py, prev_x = 0, prev_y = 0;
    draw_title(MOD_NAME[clk.mod], "");
    t[0] = 0;
    if (clk.play) {
        text_cat(t, "BAR ");
        int_text((int32_t)(clk.milli / 1000u) + 1, t + 4);
    } else {
        text_cat(t, "STOPPED");
    }
    qright(230, 12, &FONT_XS, t, clk.play ? Q_G3 : Q_G2);
    /* the arc: a thin curve over the cycle, a red dot where the quartet is */
    qr(x0, 58, w, 2, Q_G1);
    for (i = 0; i <= NMOD; i++) {
        uint32_t bar = mod_bound(i);
        int32_t v = i ? MOD_END[i - 1u] : ARC_START;
        px = x0 + (int32_t)(w * bar / cycle_bars());
        py = 55 - v * 20 / 100;
        if (i) {
            ql(prev_x, prev_y, px, py, Q_G3);
            ql(prev_x, prev_y + 1, px, py + 1, Q_G3);
        }
        prev_x = px;
        prev_y = py;
    }
    px = x0 + (int32_t)((uint64_t)w * clk.milli / (cycle_bars() * 1000u));
    py = 55 - (int32_t)arc_at(clk.milli) * 20 / 100;
    qr(px - 4, py - 4, 9, 9, Q_RED);
    /* the four players, a quadrant each */
    for (i = 0; i < 4u; i++) {
        int32_t qx = 10 + (int32_t)(i & 1u) * 114, qy = 64 + (int32_t)(i >> 1) * 72, aw;
        uint32_t role = role_of(i), act = activity_of(i);
        int lead = role == R_LEAD, flash = now < ui.flash_until[i];
        uint16_t tc = role == R_REST ? Q_REST : C_WHITE;
        if (flash)
            qr(qx, qy, 106, 66, Q_FLASH);
        else if (lead)
            qr(qx, qy, 106, 66, Q_GLOW);
        qframe(qx, qy, 106, 66, lead ? 4 : 2, lead ? Q_RED : (role == R_REST ? Q_RESTF : Q_G1));
        qt(qx + 10, qy + 9, &FONT_XS, PL_NAME[i], tc);
        qt(qx + 10, qy + 21, &FONT_B, ROLE_NAME[role], lead ? Q_RED : (role == R_REST ? Q_REST : C_WHITE));
        aw = (int32_t)act * 86 / 100;
        qr(qx + 10, qy + 50, 86, 6, role == R_REST ? Q_RESTF : Q_G1);
        qr(qx + 10, qy + 50, aw, 6, role == R_REST ? Q_REST : C_WHITE);
        if (i == 3u && note) {               /* the melodist stands in for the keys until the players come */
            note_name(voice_note, t);
            qright(qx + 96, qy + 9, &FONT_XS, t, Q_RED);
        }
    }
    draw_knobs();
}

static void draw_room(void)                  /* a room that grows with ROOM, four players in it; it never leaves its box */
{
    static const int8_t DX[4] = {-1, 1, -1, 1}, DY[4] = {-1, -1, 1, 1};
    /* the box: x 20..220, y 41..191 (half-width 100, half-height 75), the listener under it, the knob strip below */
    int32_t hw = 30 + val[S_ROOM][0] * 70 / 99, hh = hw * 3 / 4, cx = 120, cy = 116, i, g, t, iw, ih, rx, ry;
    draw_title("ROOM", SCR_SOON[S_ROOM]);
    g = 215 - val[S_ROOM][2] * 100 / 99;     /* MATTER: the walls grow thicker and softer (dimmer) the higher it goes */
    t = 2 + val[S_ROOM][2] * 18 / 99;
    if (t > hh - 12)                         /* thick walls take the room's inside, but never all of it */
        t = hh - 12;
    qframe(cx - hw, cy - hh, hw * 2, hh * 2, t, RGB((uint32_t)g, (uint32_t)g, (uint32_t)g + 6u));
    iw = hw - t;
    ih = hh - t;
    rx = 6 + val[S_ROOM][3] * hw / 200;      /* ORBIT: the players spread from the middle, but stay inside the walls */
    if (rx > iw - 7)
        rx = iw - 7;
    ry = rx * 3 / 4;
    if (ry > ih - 7)
        ry = ih - 7;
    for (i = 0; i < 4; i++) {
        int32_t d = 215 - val[S_ROOM][1] * 2;   /* DISTANCE: the further, the fainter */
        qr(cx + DX[i] * rx - 5, cy + DY[i] * ry - 5, 10, 10, RGB((uint32_t)d, (uint32_t)d, (uint32_t)d));
    }
    qr(cx - 3, cy + hh + 6, 6, 6, Q_RED);    /* you, the listener */
    draw_knobs();
}

static void draw_setup(void)
{
    char t[24];
    draw_title("SETUP", "");
    qt(10, 52, &FONT_L, KEY_NAME[val[S_SETUP][0]], Q_RED);
    qt(10 + text_w(&FONT_L, KEY_NAME[val[S_SETUP][0]]) + 14, 52, &FONT_L, MODE_NAME[val[S_SETUP][1]], C_WHITE);
    int_text(val[S_SETUP][2], t);
    text_cat(t, " BPM");
    qt(10, 130, &FONT_B, t, C_WHITE);
    qt(10, 156, &FONT_B, val[S_SETUP][3] ? "6/4" : "4/4", Q_G3);
    draw_knobs();
}

static void draw_form(void)
{
    char t[24], a[8], b[8];
    draw_title("FORM", SCR_SOON[S_FORM]);
    pad4_text(val[S_FORM][0], a);
    pad4_text(val[S_FORM][1], b);
    t[0] = 0;
    text_cat(t, a);
    text_cat(t, "-");
    text_cat(t, b);
    qt(10, 60, &FONT_L, t, C_WHITE);
    qt(10, 100, &FONT_XS, seed_rolled ? "SEED, ROLLED BY PLAY" : (val[S_FORM][0] || val[S_FORM][1] ? "SEED, TYPED" : "0000-0000 ROLLS A NEW SEED ON PLAY"),
       Q_G2);
    t[0] = 0;
    int_text(val[S_FORM][2], t);
    text_cat(t, " MIN CYCLE");
    qt(10, 140, &FONT_B, t, Q_G3);
    draw_knobs();
}

static void draw_player(void)
{
    char t[24];
    uint32_t role = role_of(pl);
    draw_title("PLAYER", SCR_SOON[S_PLAYER]);
    qt(10, 56, &FONT_L, PL_NAME[pl], role == R_LEAD ? Q_RED : C_WHITE);
    qt(10, 100, &FONT_B, ROLE_NAME[role], role == R_LEAD ? Q_RED : Q_G3);
    qt(10, 130, &FONT_XS, "SELECT CHOOSES THE PLAYER", Q_G2);
    (void)t;
    draw_knobs();
}

static void draw_save(void)
{
    draw_title("SAVE", SCR_SOON[S_SAVE]);
    qt(10, 70, &FONT_L, "SAVED", C_WHITE);
    qt(10, 110, &FONT_XS, "OCTAVE AND WAVE ARE STORED.", Q_G3);
    qt(10, 124, &FONT_XS, "ROOMS, WITH THEIR SEED, COME LATER.", Q_G2);
    draw_knobs();
}

static void draw(void)
{
    char t[24];
    int32_t y;
    uint32_t now = plat_ms();
    for (sy = 0; sy < 240; sy += 80) {
        cv_begin(240, 80, C_BLACK);
        switch (scr) {
        case S_ROOM: draw_room(); break;
        case S_SETUP: draw_setup(); break;
        case S_FORM: draw_form(); break;
        case S_PLAYER: draw_player(); break;
        case S_SAVE: draw_save(); break;
        default: draw_home(); break;
        }
        if (now < ui.msg_until) {            /* a message for a moment, in the title's place */
            int32_t x;
            qr(0, 0, 240, 28, C_BLACK);
            x = qt(10, 8, &FONT_B, ui.msg[0], C_WHITE);
            qt(x + 8, 8, &FONT_B, ui.msg[1], Q_RED);
        }
        cv_blit(0, (uint32_t)sy);
    }
    (void)t;
    (void)y;
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity and pressure: the keys' readings on */
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_pct, lit_until, last_ble, last_midi, last_bar = 0xFFFFFFFFu;
    static int32_t last_note = -1;
    static uint32_t hit_seen[4];
    uint32_t i, now = plat_ms(), pct = plat_master() * 100u / 4096u;
    input();
    if (clock_tick(now))
        ui.redraw = 1;
    if (clk.milli / 1000u != last_bar) {
        last_bar = clk.milli / 1000u;
        ui.redraw = 1;
    }
    if (voice_note >= 0 && voice_note != last_note) {   /* the melodist's quadrant flashes when a key plays */
        ui.flash_until[3] = now + 160u;
        ui.redraw = 1;
    }
    for (i = 0; i < 4u; i++)                 /* a player's quadrant flashes when it plays a note */
        if (sq_hit[i] != hit_seen[i]) {
            hit_seen[i] = sq_hit[i];
            ui.flash_until[i] = now + 160u;
            ui.redraw = 1;
        }
    last_note = voice_note;
    for (i = 0; i < 4u; i++)
        if (ui.flash_until[i] && now >= ui.flash_until[i]) {
            ui.flash_until[i] = 0;
            ui.redraw = 1;
        }
    speak();
    for (i = 0; i < NE; i++)                 /* an encoder's light goes out */
        if (ui.turned_at[i] && now - ui.turned_at[i] < 400u && now > lit_until)
            lit_until = ui.turned_at[i] + 300u;
    if (lit_until && now >= lit_until) {
        lit_until = 0;
        ui.redraw = 1;
    }
    if (FM1B_BLE_CENTRAL) {                  /* looking: a device found is named at once (REC connects to it) */
        static int found;
        int n = ui.looking ? btdev_count() : 0, ev;
        btdev_page(ui.looking && !set.ble_off);
        if (n > found && btdev_pick() < n)
            ble_device_say();
        found = n;
        while ((ev = btdev_event()) != BTDEV_NONE)   /* a device connected, given up or lost */
            if (ev == BTDEV_CONNECTED || ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST)
                app_say("DEVICE", btdev_word(ev));
    }
    if (midi_count != last_midi) {
        last_midi = midi_count;
        ui.redraw = 1;
    }
    if (pct != last_pct || (uint32_t)(plat_ble_connected() | plat_ble_device() << 1) != last_ble ||
        (ui.msg_until && now >= ui.msg_until)) {
        last_pct = pct;
        last_ble = (uint32_t)(plat_ble_connected() | plat_ble_device() << 1);
        if (now >= ui.msg_until)
            ui.msg_until = 0;
        ui.redraw = 1;
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw();
    }
}

/* ------------------------------------------------------------ companion --- */
/* the computer's side (fm1.toml companion = true: docs/COMPANION.md): the saved settings are a file a page can
 * download and send back (app.h APP_FILE_OBJS); the platform checks a file whole before it saves it */
int app_file_busy(void) { return 0; }   /* (nothing plays on its own here: a file may come at any time) */
void app_file_changed(uint32_t obj)      /* the computer replaced the settings: use them */
{
    if (obj != OBJ_SETTINGS)
        return;
    settings_load();
    set_dirty = 0;
    ui.redraw = 1;
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "octave"))
        *got = set.octave;
    else if (!strcmp(what, "wave"))
        *got = set.wave;
    else if (!strcmp(what, "note"))
        *got = voice_note;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "vel"))           /* the last key's velocity and pressure */
        *got = ui.vel[ui.last_key];
    else if (!strcmp(what, "prs"))
        *got = ui.prs[ui.last_key];
    else if (!strncmp(what, "turns", 5))    /* turnsN: encoder N's count (plat.h EN_*) */
        *got = ui.turns[atoi(what + 5) % NE];
    else if (!strcmp(what, "screen"))        /* 0 HOME, 1 ROOM, 2 SETUP, 3 FORM, 4 PLAYER, 5 SAVE */
        *got = scr;
    else if (!strcmp(what, "player"))
        *got = pl;
    else if (!strcmp(what, "play"))
        *got = clk.play;
    else if (!strcmp(what, "module"))
        *got = clk.mod;
    else if (!strcmp(what, "bar"))           /* the bar, from 0 */
        *got = (int)(clk.milli / 1000u);
    else if (!strcmp(what, "seedA"))
        *got = val[S_FORM][0];
    else if (!strcmp(what, "seedB"))
        *got = val[S_FORM][1];
    else if (!strncmp(what, "hit", 3))      /* hitN: notes player N has played since the start */
        *got = (int)sq_hit[atoi(what + 3) & 3];
    else if (!strncmp(what, "val", 3))      /* valN: the showing screen's Nth value (K1 is 0) */
        *got = *vp(scr, (uint32_t)atoi(what + 3) & 3u);
    else if (!strncmp(what, "role", 4))     /* roleN: player N's role now (0 lead, 1 support, 2 comp, 3 rest) */
        *got = (int)role_of((uint32_t)atoi(what + 4) & 3u);
    else
        return 0;
    return 1;
}
#endif
