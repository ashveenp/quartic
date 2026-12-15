/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ashveen */
/* Quartic, milestone 2: the four voices (drums, bass, keys, melodist), played from fixed test patterns by a clock that
 * counts audio samples, and a small early reverb. The drums, the bass and the reverb are written for Quartic. The keys
 * and the melodist are played by Felucca's FM6 engine (fm6_core.c, from msfa, Apache-2.0: a six-operator FM synthesizer
 * in integer C) with Felucca's own factory patches (fm6_patches.h, made by scripts/gen_fm6_patches.py): TONE on the
 * PLAYER screen picks one of the eight, so they can be tried by ear. Part of app.c's unity build: included after the
 * model (val, pval) and the template's one voice (voice_note) are in scope.
 *
 * The render clock: 16 steps to a bar in 4/4, 24 in 6/4 (steps are sixteenth notes), patterns of 4 bars that loop.
 * Everything here runs in the audio interrupt: no screen work, no waiting. The screen side sets sq_play and
 * sq_restart, and reads sq_hit (one counter per player, up one for each note) to flash HOME's quadrants. */

#include "fm6_tables.h"                    /* SINE, FM6_* (scripts/gen_fm6_tables.py); defines FS and CTL */
#include "fm6_core.c"                      /* msfa's FM synthesis, from Felucca */
#include "fm6_patches.h"                   /* FM6_FACTORY[8], packed (scripts/gen_fm6_patches.py) */

#define QSR 44100.0f
#define TWO_PI 6.2831853f

static volatile uint8_t sq_play;             /* PLAY is on */
static volatile uint8_t sq_restart;          /* PLAY was just pressed: begin at bar 1, step 1 */
static volatile uint32_t sq_hit[4];          /* notes played so far, per player */

/* ----------------------------------------------------------------- patterns --- */
/* drums: per bar, a low layer (k kick, r rim, g ghost tap) and a hat layer (H accent, h soft); 16 or 24 steps a bar */
static const char *const DRUM_LOW[2][4] = {
    {"k..g..r...kg..r.", "k..g..r...k...r.", "k..g..r...kg..r.", "k..g..r...k.gg.r"},
    {"k..g..r...g.k.....r..g..", "k..g..r...g.k.....r.....", "k..g..r...g.k.....r..g..", "k..g..r...g.k..g..r.g.gr"},
};
static const char *const DRUM_HAT[2][4] = {
    {"H.h.h.h.H.h.h.h.", "H.h.h.hhH.h.h.h.", "H.h.h.h.H.h.h.h.", "H.h.hhh.H.hhh.h."},
    {"H.h.h.H.h.h.H.h.h.H.h.h.", "H.h.h.H.h.hhH.h.h.H.h.h.", "H.h.h.H.h.h.H.h.h.H.h.h.", "H.h.hhH.h.hhH.h.h.H.hhh."},
};
/* the other three: notes as (bar, step, degree, length in steps); a degree is counted from the chord's root. The keys'
 * chord is the degrees 0, 2, 3 and 6 of that root (a stack of fourths), so the bass and the melodist use only those:
 * a note a step away from a held chord note grates. */
typedef struct { uint8_t bar, step; int8_t rel; uint8_t len; } qev_t;
static const qev_t BASS_EV[2][10] = {   /* short plucks that land with the kick (steps 0 and 10), so the bass is a pulse and not a drone */
    {{0, 0, 0, 5}, {0, 10, 0, 3}, {1, 0, 0, 5}, {1, 10, 3, 3}, {2, 0, 0, 5}, {2, 10, -4, 3}, {3, 0, 0, 4}, {3, 10, 3, 2}, {255, 0, 0, 0}, {255, 0, 0, 0}},
    {{0, 0, 0, 8}, {0, 12, 0, 5}, {1, 0, 0, 8}, {1, 12, 3, 5}, {2, 0, 0, 8}, {2, 12, -4, 5}, {3, 0, 0, 6}, {3, 12, 3, 4}, {255, 0, 0, 0}, {255, 0, 0, 0}},
};
static const qev_t MEL_EV[2][11] = {   /* the lead answers the bass in short phrases: two or three notes leading to a longer one, then a rest */
    {{0, 6, 3, 2}, {0, 8, 2, 4}, {1, 6, 0, 2}, {1, 8, 2, 3}, {2, 4, 6, 2}, {2, 6, 3, 2}, {2, 8, 2, 5}, {3, 5, 3, 2}, {3, 7, 2, 2}, {3, 9, 0, 6}, {255, 0, 0, 0}},
    {{0, 19, 3, 2}, {0, 21, 2, 3}, {1, 8, 2, 2}, {1, 10, 3, 4}, {2, 8, 0, 2}, {2, 17, 6, 2}, {2, 19, 3, 2}, {2, 21, 2, 3}, {3, 8, 3, 2}, {3, 10, 2, 7}, {255, 0, 0, 0}},
};
static const int8_t CHORD_ROOT[4] = {0, 3, 0, 4};   /* the chord's root (a degree of the mode) in each 4-bar round */
static const uint8_t SCALE[4][7] = {{0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 1, 3, 5, 7, 8, 10}};

/* a degree of the mode (any integer, down or up) as semitones above the key's note */
static int32_t scale_semis(int32_t deg)
{
    int32_t oct = deg >= 0 ? deg / 7 : -((-deg + 6) / 7), m = (int32_t)val[S_SETUP][1] & 3;
    return (int32_t)SCALE[m][deg - oct * 7] + 12 * oct;
}
static float midi_hz(int32_t n) { return 440.0f * fm_exp2f((float)(n - 69) / 12.0f); }

/* ------------------------------------------------------------------- voices --- */
static uint32_t rng_s = 0x2545F491u;
static float noise(void)                     /* white noise, -1 .. 1 */
{
    rng_s ^= rng_s << 13;
    rng_s ^= rng_s >> 17;
    rng_s ^= rng_s << 5;
    return (float)(int32_t)rng_s * (1.0f / 2147483648.0f);
}
static float tri(float p) { return 4.0f * fm_fabsf(p - 0.5f) - 1.0f; }   /* a triangle from a phase 0..1 */

static struct {
    /* drums */
    float kph, kf, kenv, renv, rtone, rph, henv, hamp, genv, nlp, nbl;
    /* bass */
    float bph, bf, benv, bamp, bdrv; uint32_t bleft, mhold;
    /* the reverb: four delay lines */
    float rl[4][1900], rlp[4]; uint16_t ri[4];
} V;
static const uint16_t RLEN[4] = {1087, 1327, 1559, 1801};

static void hit(uint32_t p) { sq_hit[p]++; }

/* ------------------------------------------------------------------- FM6 --- */
/* Felucca's factory patches, by TONE (PLAYER K3 for KEYS and MELODIST): F1..F8 */
/* TONE (PLAYER K3) for KEYS and MELODIST: one shared pool of presets; the table is further down */
#define NBASS 4                      /* the bass player's TONE: its own short list */
static const char *const BASS_NAME[NBASS] = {"PLUCK", "SUB", "FM BASS", "REESE"};
#define NPRE 16
static const char *const PRE_NAME[NPRE] = {"KOTO", "PAD", "SOFT TINE", "PLUCK", "CHIP OST", "GLASS", "BOWED", "CHOIR", "BRASS",
                                           "ORGAN", "CELLO", "LOFI KEY", "TAPE PNO", "WURLI", "MUSIC BOX", "KALIMBA"};
/* 128-byte packed record -> 155-byte voice (Felucca's eng_fm6.c fm6_unpack, fm6_max and fm6_sanitize, GPL-3.0-only) */
static uint32_t fm6_max(uint32_t i)
{
    static const uint8_t OPMAX[21] = {99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 3, 3, 7, 3, 7, 99, 1, 31, 99, 14};
    static const uint8_t VMAX[19] = {99, 99, 99, 99, 99, 99, 99, 99, 31, 7, 1, 99, 99, 99, 99, 1, 5, 7, 48};
    if (i < 126u)
        return OPMAX[i % 21u];
    if (i < FP_NAME)
        return VMAX[i - 126u];
    return 126u;
}
static void fm6_unpack(const uint8_t *b, uint8_t *v)
{
    uint32_t k, i;
    for (k = 0; k < 6u; k++) {
        const uint8_t *o = b + k * 17u;
        uint8_t *d = v + k * FP_OP;
        for (i = 0; i < 11u; i++)
            d[i] = o[i] & 0x7Fu;
        d[FP_LC] = o[11] & 3u;
        d[FP_RC] = (o[11] >> 2) & 3u;
        d[FP_RS] = o[12] & 7u;
        d[FP_DET] = (o[12] >> 3) & 15u;
        d[FP_AMS] = o[13] & 3u;
        d[FP_KVS] = (o[13] >> 2) & 7u;
        d[FP_OL] = o[14] & 0x7Fu;
        d[FP_MODE] = o[15] & 1u;
        d[FP_FC] = (o[15] >> 1) & 31u;
        d[FP_FF] = o[16] & 0x7Fu;
    }
    for (i = 0; i < 9u; i++)
        v[FP_PR1 + i] = b[102 + i] & 0x7Fu;              /* pitch EG, algorithm */
    v[FP_ALG] &= 31u;
    v[FP_FB] = b[111] & 7u;
    v[FP_OKS] = (b[111] >> 3) & 1u;
    for (i = 0; i < 4u; i++)
        v[FP_LFS + i] = b[112 + i] & 0x7Fu;
    v[FP_LKS] = b[116] & 1u;
    v[FP_LFW] = (b[116] >> 1) & 7u;
    v[FP_LPMS] = (b[116] >> 4) & 7u;
    v[FP_TRNSP] = b[117] & 0x7Fu;
    for (i = 0; i < 10u; i++)
        v[FP_NAME + i] = b[118 + i] & 0x7Fu;
    for (i = 0; i < FP_SIZE; i++) {                      /* every value inside its range */
        if (i >= FP_NAME)
            v[i] = v[i] < 32u || v[i] > 126u ? ' ' : v[i];
        else if (v[i] > fm6_max(i))
            v[i] = (uint8_t)fm6_max(i);
    }
    v[FP_SIZE] = 0;
}

/* a part: one patch, a few voices, one LFO (as Felucca's track) */
#define FM6_NV 4
typedef struct {
    uint8_t p[FP_SIZE + 1u];                 /* the patch */
    uint8_t tone, var, ok;                      /* the patch loaded, and that one is loaded */
    fm6_lfo_t lfo;
    int32_t lfo_v, lfo_d;
    fm6_note_t n[FM6_NV];
    uint8_t gate[FM6_NV];                    /* the key is down */
    int16_t note[FM6_NV];                    /* the MIDI note each voice plays */
} fm6_part_t;
static fm6_part_t F_KEYS, F_MEL;
static const int32_t NO_DT[6] = {0, 0, 0, 0, 0, 0};

/* SOFT TINE: Felucca's TINE EP with its modulators (operators 6, 4, 2 in algorithm 5) turned down a little and the feedback
   capped: rounder and less glassy */
static void mel_variant(uint8_t *p, uint32_t var)
{
    uint32_t k;
    if (var != 1u)
        return;
    for (k = 0; k < 6u; k += 2u) {
        uint8_t *o = p + k * FP_OP;
        o[FP_OL] = (uint8_t)(o[FP_OL] > 8u ? o[FP_OL] - 8u : 0u);
    }
    p[FP_FB] = (uint8_t)(p[FP_FB] > 2u ? 2u : p[FP_FB]);
}
static void fm6_part_set(fm6_part_t *P, uint32_t tone, uint32_t var)   /* load a factory patch (voices stop) */
{
    uint32_t k;
    tone &= 7u;
    if (P->ok && P->tone == tone && P->var == var)
        return;
    fm6_unpack(FM6_FACTORY[tone], P->p);
    if (var)
        mel_variant(P->p, var);
    fm6_lfo_reset(&P->lfo, P->p);
    for (k = 0; k < FM6_NV; k++)
        P->n[k].live = 0;
    P->tone = (uint8_t)tone;
    P->var = (uint8_t)var;
    P->ok = 1;
}
static void fm6_part_on(fm6_part_t *P, uint32_t v, int32_t note, int32_t vel)
{
    fm6_note_t *n = &P->n[v];
    fm6_note_init(n, P->p, note + (int32_t)P->p[FP_TRNSP] - 24, vel, !n->live || n->down == 0u);
    fm6_lfo_key(&P->lfo);
    P->gate[v] = 1;
    P->note[v] = (int16_t)note;
}
static void fm6_part_off(fm6_part_t *P, uint32_t v) { P->gate[v] = 0; }

/* once a block, before the voices: the LFO */
static void fm6_part_begin(fm6_part_t *P)
{
    P->lfo_v = fm6_lfo_sample(&P->lfo);
    P->lfo_d = fm6_lfo_delay(&P->lfo);
}
/* one block of 32 samples of voice v into out[] (Q24 FM6 output, DC blocked); 0 when it is silent */
static int fm6_part_block(fm6_part_t *P, uint32_t v, int32_t *out)
{
    fm6_note_t *n = &P->n[v];
    uint32_t alg = (uint32_t)P->p[FP_ALG] & 31u, i;
    int32_t lf;
    if (!n->live)
        return 0;
    if (!P->gate[v] && n->down)
        fm6_note_key(n, P->p, 0);
    lf = fm6_note_logfreq(((int32_t)P->note[v] + (int32_t)P->p[FP_TRNSP] - 24) * 16, 0);
    if (!fm6_note_compute(n, P->p, out, P->lfo_v, P->lfo_d, lf, alg, P->p[FP_FB], NO_DT, 0)) {
        if (fm6_note_done(n, P->p, alg))
            n->live = 0;
        return 0;
    }
    for (i = 0; i < 32u; i++) {
        int32_t x = out[i] - n->dc;
        n->dc += x >> 10;                                   /* a one-pole high-pass, ~7 Hz: FM puts sidebands at 0 Hz */
        out[i] = x;
    }
    if (!P->gate[v] && fm6_note_done(n, P->p, alg))
        n->live = 0;
    return 1;
}
/* the presets: kind of sound, and what it needs (the pool of voices that plays the non-FM6 ones is further down) */
enum { PK_FM6, PK_KOTO, PK_SV };
enum { SV_SUB, SV_FMB, SV_REESE, SV_CHIP, SV_GLASS, SV_BOWED, SV_CHOIR, SV_BRASS, SV_ORGAN, SV_CELLO, SV_LOFI, SV_TAPE, SV_WURLI, SV_MBOX, SV_KALI };
/* kind; a, b: FM6 patch and variant, or the Sillon-style voice; attack, decay (its 1/e time) and release times in seconds;
 * the filter's cutoff when open (Hz) and its damping; gain for the lead and kgain for the keys, both matched by measurement
 * so every preset is as loud as the others (the keys against PAD); ktr: semitones the keys play it higher */
typedef struct { uint8_t kind, a, b; float atk, dec, rel, cut, q, gain, kgain; int8_t ktr; } preset_t;
static const preset_t PRE[NPRE] = {
    {PK_KOTO, 0, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.25f, 1.93f, 0},
    {PK_FM6, 4, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.14f, 1.00f, 0},               /* Felucca's PAD */
    {PK_FM6, 0, 1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.48f, 0.66f, 0},               /* Felucca's TINE EP, softened */
    {PK_FM6, 7, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.62f, 2.00f, 0},               /* Felucca's PLUCK */
    {PK_SV, SV_CHIP,  0, 0.005f, 0.78f, 0.06f, 1500.0f, 0.82f, 1.26f, 1.78f, 0},
    {PK_SV, SV_GLASS, 0, 0.14f,  2.40f, 0.35f, 3000.0f, 0.82f, 0.92f, 1.01f, 12},
    {PK_SV, SV_BOWED, 0, 0.14f,  2.80f, 0.40f, 1300.0f, 0.65f, 1.15f, 1.19f, 0},
    {PK_SV, SV_CHOIR, 0, 0.12f,  2.80f, 0.40f, 1800.0f, 0.82f, 0.76f, 0.84f, 0},
    {PK_SV, SV_BRASS, 0, 0.085f, 2.40f, 0.30f, 1400.0f, 0.82f, 1.04f, 1.20f, 0},
    {PK_SV, SV_ORGAN, 0, 0.14f,  3.00f, 0.25f, 2000.0f, 0.82f, 0.79f, 0.81f, 0},
    {PK_SV, SV_CELLO, 0, 0.14f,  2.60f, 0.40f, 1200.0f, 0.82f, 1.12f, 1.23f, 0},
    {PK_SV, SV_LOFI,  0, 0.005f, 1.00f, 0.12f, 1800.0f, 0.82f, 0.72f, 1.08f, 0},
    {PK_SV, SV_TAPE,  0, 0.005f, 1.10f, 0.15f, 1800.0f, 0.82f, 0.72f, 1.07f, 0},
    {PK_SV, SV_WURLI, 0, 0.005f, 1.00f, 0.12f, 2200.0f, 0.82f, 0.94f, 1.36f, 0},
    {PK_SV, SV_MBOX,  0, 0.005f, 0.80f, 0.10f, 2600.0f, 0.82f, 0.86f, 1.27f, 0},
    {PK_SV, SV_KALI,  0, 0.005f, 0.55f, 0.10f, 2200.0f, 0.82f, 1.07f, 1.74f, 0},
};
static const preset_t *part_preset(uint32_t part)
{
    int32_t k = pval[2u + part][2];
    return &PRE[k < 0 ? 0 : k >= NPRE ? NPRE - 1 : k];
}
/* the bass player's presets: 0 is Quartic's own plucked sine (played by the code in the render); the others, after Sillon's bass
 * voices, play through the voice pool's ninth voice */
static const preset_t BPRE[NBASS] = {
    {255, 0, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0},
    {PK_SV, SV_SUB,   0, 0.005f, 1.00f, 0.08f,  900.0f, 0.82f, 0.56f, 1.0f, 12},
    {PK_SV, SV_FMB,   0, 0.003f, 0.70f, 0.06f, 1800.0f, 0.82f, 0.60f, 1.0f, 0},
    {PK_SV, SV_REESE, 0, 0.010f, 1.20f, 0.10f,  600.0f, 0.82f, 0.62f, 1.0f, 12},
};
static float fm6_bl[32], fm6_br[32], fm6_ml[32], fm6_mr[32];   /* this block's keys and melodist, left and right */
static const float FM6_KEYS_G = 1.0f / 16777216.0f * 0.5f, FM6_MEL_G = 1.0f / 16777216.0f * 0.5f;   /* Q24 -> 1.0 */
static void fm6_chunk(void)
{
    static const float PL[4] = {0.9f, 0.7f, 0.5f, 0.3f}, PR[4] = {0.3f, 0.5f, 0.7f, 0.9f};
    int32_t out[32];
    uint32_t i, j;
    float gk, gm;
    for (i = 0; i < 32u; i++)
        fm6_bl[i] = fm6_br[i] = fm6_ml[i] = fm6_mr[i] = 0.0f;
    {                                                        /* the parts load their FM6 patch when the preset is one (else a dummy) */
        const preset_t *pk = part_preset(0u), *pm = part_preset(1u);
        gk = FM6_KEYS_G * pk->kgain; gm = FM6_MEL_G * pm->gain;
        fm6_part_set(&F_KEYS, pk->kind == PK_FM6 ? pk->a : 4u, pk->kind == PK_FM6 ? pk->b : 0u);
        fm6_part_set(&F_MEL, pm->kind == PK_FM6 ? pm->a : 4u, pm->kind == PK_FM6 ? pm->b : 0u);
    }
    fm6_part_begin(&F_KEYS);
    fm6_part_begin(&F_MEL);
    for (j = 0; j < FM6_NV; j++) {
        if (fm6_part_block(&F_KEYS, j, out))
            for (i = 0; i < 32u; i++) {
                float x = (float)out[i] * gk;
                fm6_bl[i] += x * PL[j];
                fm6_br[i] += x * PR[j];
            }
        if (fm6_part_block(&F_MEL, j, out))
            for (i = 0; i < 32u; i++) {
                float x = (float)out[i] * gm;
                fm6_ml[i] += x * ((j & 1u) ? 0.6f : 0.9f);
                fm6_mr[i] += x * ((j & 1u) ? 0.9f : 0.6f);
            }
    }
}


/* ----------------------------------------------------------------- presets --- */
/* One pool of presets, shared by KEYS and MELODIST (PLAYER K3 picks one for the selected player): Felucca's FM6 patches, a
 * koto-like plucked string, and voices after Sillon's (github.com/gtredlink/sillon, GPL-3.0-only): its recipes
 * (oscillators, the filter that opens on each note, the envelope), written anew here with settings for held chords and
 * for phrases. The voices are a pool of eight: four for each player, taken in turn, so a note rings on under the next. */
typedef struct {
    float ph1, ph2, ph3, inc, env, fenv, atk, atk_r, lp, bp, fc, edec, rdec, fdec, cut, q, gain;
    float x1, x2, ax1, ay1, c, g;           /* the plucked string */
    int32_t n, pos;
    uint8_t live, rel, kind, sv;
} uv_t;
#define UV_N 9                               /* 0..3 KEYS, 4..7 MELODIST, 8 the bass */
static uv_t UV[UV_N];
static float ksbuf[UV_N][512] PLAT_POOL;     /* the plucked strings' delay lines (they live in the pool) */
static uint32_t ks_rng = 12345u;
static float sv_wob, wob_ph;                 /* a slow shared pitch wobble, like worn tape */
static float ks_noise(void)
{
    ks_rng = ks_rng * 1664525u + 1013904223u;
    return (float)(int32_t)ks_rng * (1.0f / 2147483648.0f);
}
static inline float sn(float ph) { return fm_sinf(ph * TWO_PI); }
static void uv_on(uint32_t v, const preset_t *p, float hz)
{
    uv_t *u = &UV[v];
    u->kind = p->kind; u->sv = p->a; u->live = 1; u->rel = 0;
    u->env = u->fenv = 1.0f; u->atk = 0.0f; u->lp = u->bp = 0.0f; u->fc = 0.5f;
    u->ph1 = u->ph2 = u->ph3 = 0.0f;
    u->inc = hz * (1.0f / QSR);
    u->gain = v >= 4u ? p->gain : p->kgain;
    if ((v < 4u || v == 8u) && p->ktr)
        u->inc *= fm_exp2f((float)p->ktr * (1.0f / 12.0f));   /* the keys (and the sub basses) play this one higher */
    if (p->kind == PK_KOTO) {                /* a burst of softened noise round a delay line whose length sets the pitch */
        float d_len = QSR / hz, d, s = 0.0f, mean = 0.0f, pk = 0.0f;
        int32_t n = (int32_t)(d_len - 1.5f), i;
        n = n < 8 ? 8 : n > 510 ? 510 : n;
        d = d_len - 1.0f - (float)n;
        u->n = n; u->pos = 0; u->x1 = u->x2 = u->ax1 = u->ay1 = 0.0f;
        u->c = (1.0f - d) / (1.0f + d);      /* an allpass tunes it between whole samples */
        u->g = 0.9974f;                      /* how much each trip round keeps */
        for (i = 0; i < n; i++) {
            s += (ks_noise() - s) * 0.06f;   /* softer noise: a rounder pluck */
            ksbuf[v][i] = s;
            mean += s;
        }
        mean /= (float)n;
        for (i = 0; i < n; i++) {
            ksbuf[v][i] -= mean;
            pk = fm_fabsf(ksbuf[v][i]) > pk ? fm_fabsf(ksbuf[v][i]) : pk;
        }
        for (i = 0; i < n; i++)
            ksbuf[v][i] *= 0.9f / pk;        /* every pluck starts equally strong, whatever the pitch */
        u->atk_r = 1.0f / 300.0f;            /* a fade-in over about 7 ms: no hard edge */
        return;
    }
    u->cut = p->cut; u->q = p->q;
    u->atk_r = 1.0f / (p->atk * QSR);
    u->edec = fm_exp2f(-1.4427f / (p->dec * QSR));
    u->rdec = fm_exp2f(-1.4427f / (p->rel * QSR));
    u->fdec = fm_exp2f(-1.4427f / ((0.04f + 0.5f * p->dec) * QSR));
}
static float uv_tick(uint32_t v, uint32_t i)
{
    uv_t *u = &UV[v];
    float sig, hp, a, s1, s2, vib;
    if (!u->live)
        return 0.0f;
    if (u->kind == PK_KOTO) {                /* the plucked string: the loop darkens and tunes itself */
        float x = ksbuf[v][u->pos], lp = 0.25f * x + 0.5f * u->x1 + 0.25f * u->x2, y;
        u->x2 = u->x1; u->x1 = x;
        y = u->c * (lp - u->ay1) + u->ax1;
        u->ax1 = lp; u->ay1 = y;
        ksbuf[v][u->pos] = y * (u->rel ? u->g * 0.993f : u->g);   /* let go: it fades over about half a second */
        if (++u->pos >= u->n)
            u->pos = 0;
        u->env += (fm_fabsf(x) - u->env) * 0.0005f;
        if (u->env < 0.00002f)
            u->live = 0;
        u->atk += u->atk < 1.0f ? u->atk_r : 0.0f;
        u->lp += (x * (u->atk > 1.0f ? 1.0f : u->atk) - u->lp) * 0.3f;   /* a last softening of the top */
        return u->lp * u->gain;
    }
    vib = 1.0f;
    switch (u->sv) {
    case SV_SUB:                             /* a sub sine under a saw */
        u->ph1 += u->inc; u->ph2 += u->inc * 0.5f;
        a = u->ph1 - (float)(int32_t)u->ph1;
        sig = fm_tanhf((0.72f * sn(u->ph2) + 0.48f * (2.0f * a - 1.0f)) * 1.45f);
        break;
    case SV_FMB:                             /* a punchy two-operator FM bass: the bite fades fast */
        u->ph1 += u->inc; u->ph2 += u->inc * 2.0f;
        sig = fm_tanhf(sn(u->ph1 + sn(u->ph2) * ((0.35f + 1.85f * u->fenv * u->fenv) * 0.85f)) * 1.38f);
        break;
    case SV_REESE:                           /* two detuned saws over a sub sine */
        u->ph1 += u->inc * 0.5f; u->ph2 += u->inc * 1.0085f; u->ph3 += u->inc * 0.9915f;
        a = u->ph2 - (float)(int32_t)u->ph2; s1 = u->ph3 - (float)(int32_t)u->ph3;
        sig = fm_tanhf((0.46f * (2.0f * a - 1.0f) + 0.46f * (2.0f * s1 - 1.0f) + 0.54f * sn(u->ph1)) * 1.42f);
        break;
    case SV_CHIP:                            /* a 25 % pulse and a triangle an octave down */
        u->ph1 += u->inc; u->ph2 += u->inc * 0.5f;
        sig = 0.65f * (u->ph1 - (float)(int32_t)u->ph1 < 0.25f ? 1.08f : -0.36f) + 0.35f * (4.0f * fm_fabsf(u->ph2 - (float)(int32_t)u->ph2 - 0.5f) - 1.0f);
        break;
    case SV_GLASS:                           /* two sines a fifth apart */
        u->ph1 += u->inc; u->ph2 += u->inc * 1.4983f;
        sig = 0.62f * sn(u->ph1) + 0.38f * sn(u->ph2);
        break;
    case SV_BOWED:                           /* two saws a hair apart, a slow wobble */
        vib = 1.0f + 0.0035f * sv_wob;
        u->ph1 += u->inc * vib; u->ph2 += u->inc * 0.9985f * vib;
        a = u->ph1 - (float)(int32_t)u->ph1; s1 = u->ph2 - (float)(int32_t)u->ph2;
        sig = 0.45f * ((2.0f * a - 1.0f) + (2.0f * s1 - 1.0f));
        break;
    case SV_CHOIR:                           /* sines with a gentle 4.8 Hz vibrato */
        u->ph3 += 4.8f * (1.0f / QSR);
        vib = 1.0f + 0.0045f * sn(u->ph3) * (u->atk > 1.0f ? 1.0f : u->atk);
        u->ph1 += u->inc * vib; u->ph2 += u->inc * 2.002f * vib;
        sig = fm_tanhf((sn(u->ph1) + 0.48f * sn(u->ph2) + 0.28f * 0.8f * sn(u->ph1 * 3.0f)) * 0.92f);
        break;
    case SV_BRASS:                           /* detuned saws, brighter as it swells */
        u->ph1 += u->inc; u->ph2 += u->inc * 1.0035f;
        a = u->ph1 - (float)(int32_t)u->ph1; s1 = u->ph2 - (float)(int32_t)u->ph2;
        sig = fm_tanhf((0.52f * (2.0f * a - 1.0f) + 0.48f * (2.0f * s1 - 1.0f)) * (0.95f + 0.45f * u->fenv));
        break;
    case SV_ORGAN:                           /* three drawbars: the note, its octave and its twelfth */
        u->ph1 += u->inc; u->ph2 += u->inc * 2.0f;
        sig = fm_tanhf((sn(u->ph1) + 0.52f * sn(u->ph2) + 0.28f * sn(u->ph1 * 3.0f)) * 0.95f);
        break;
    case SV_CELLO:                           /* saw and a triangle an octave down, a 5.2 Hz vibrato */
        u->ph3 += 5.2f * (1.0f / QSR);
        vib = 1.0f + 0.007f * sn(u->ph3) * (u->atk > 1.0f ? 1.0f : u->atk);
        u->ph1 += u->inc * vib; u->ph2 += u->inc * 0.5f * vib;
        a = u->ph1 - (float)(int32_t)u->ph1; s1 = u->ph2 - (float)(int32_t)u->ph2;
        sig = fm_tanhf((0.62f * (2.0f * a - 1.0f) + 0.42f * (4.0f * fm_fabsf(s1 - 0.5f) - 1.0f)) * 1.12f);
        break;
    case SV_LOFI:                            /* a sine with a quick tine that fades, on wobbling tape */
        vib = 1.0f + 0.0045f * sv_wob;
        u->ph1 += u->inc * vib; u->ph2 += u->inc * 4.0f * vib;
        sig = fm_tanhf((sn(u->ph1) + sn(u->ph2) * u->fenv * u->fenv * 0.28f) * 1.35f);
        break;
    case SV_TAPE:                            /* a piano on worn tape */
        vib = 1.0f + 0.0045f * sv_wob;
        u->ph1 += u->inc * vib; u->ph2 += u->inc * 2.002f * vib;
        a = u->ph1 - (float)(int32_t)u->ph1;
        sig = fm_tanhf((sn(u->ph1) + sn(u->ph2) * 0.42f * u->fenv + (4.0f * fm_fabsf(a - 0.5f) - 1.0f) * 0.22f * u->fenv) * 1.25f);
        break;
    case SV_WURLI:                           /* a reed electric piano with a 5.4 Hz tremolo */
        u->ph1 += u->inc; u->ph2 += u->inc * 2.0f; u->ph3 += 5.4f * (1.0f / QSR);
        sig = fm_tanhf((sn(u->ph1) + 0.34f * sn(u->ph2) * u->fenv + 0.16f * sn(u->ph1 * 3.0f) * u->fenv * u->fenv) * 1.28f)
              * (0.78f + 0.22f * sn(u->ph3));
        break;
    case SV_MBOX:                            /* a music box: a sine bent by a fading overtone */
        u->ph1 += u->inc; u->ph2 += u->inc * 5.0f;
        sig = sn(u->ph1 + sn(u->ph2) * (0.18f * u->fenv * u->fenv)) * 0.92f;
        break;
    default:                                 /* SV_KALI: a thumb piano, a pure note and a fast-fading metallic tine */
        u->ph1 += u->inc; u->ph2 += u->inc * 2.92f;
        sig = fm_tanhf((sn(u->ph1) * 0.85f + sn(u->ph2) * u->fenv * u->fenv * 0.34f) * 1.18f);
        break;
    }
    if (u->ph1 > 64.0f) u->ph1 -= 64.0f;
    if (u->ph2 > 64.0f) u->ph2 -= 64.0f;
    if (u->ph3 > 64.0f) u->ph3 -= 64.0f;
    if ((i & 31u) == 0u) {                   /* the filter opens on each note and closes again */
        float fc = u->cut * (0.35f + 2.2f * u->fenv);
        fc = fc < 80.0f ? 80.0f : fc > 9000.0f ? 9000.0f : fc;
        u->fc = 2.0f * fm_sinf(3.14159265f * fc * (1.0f / QSR));
        u->fc = u->fc > 0.82f ? 0.82f : u->fc;
    }
    hp = sig - u->lp - u->q * u->bp;
    u->bp += u->fc * hp;
    u->lp += u->fc * u->bp;
    u->bp = u->bp > 1.8f ? 1.8f : u->bp < -1.8f ? -1.8f : u->bp;
    u->lp = u->lp > 1.8f ? 1.8f : u->lp < -1.8f ? -1.8f : u->lp;
    if (u->atk < 1.0f)
        u->atk += u->atk_r;
    u->env *= u->rel ? u->rdec : u->edec;
    u->fenv *= u->fdec;
    if (u->env < 0.0005f)
        u->live = 0;
    return u->lp * (u->atk > 1.0f ? 1.0f : u->atk) * u->env * u->gain;
}
/* a player's four voices summed to left and right (the keys fan out across the field, the lead alternates a little) */
static void uv_mix(uint32_t part, uint32_t i, float *l, float *r)
{
    static const float PLK[4] = {0.9f, 0.7f, 0.5f, 0.3f}, PRK[4] = {0.3f, 0.5f, 0.7f, 0.9f};
    float sl = 0.0f, sr = 0.0f;
    uint32_t j;
    for (j = 0; j < 4u; j++) {
        float x = uv_tick(part * 4u + j, i);
        sl += x * (part ? ((j & 1u) ? 0.6f : 0.9f) : PLK[j]);
        sr += x * (part ? ((j & 1u) ? 0.9f : 0.6f) : PRK[j]);
    }
    *l = sl; *r = sr;
}
/* a note for a player: to its FM6 part, or into one of its pool voices (the preset is read when the note starts) */
static void part_on(uint32_t part, uint32_t slot, int32_t note, int32_t vel)
{
    const preset_t *p = part_preset(part);
    if (p->kind == PK_FM6)
        fm6_part_on(part ? &F_MEL : &F_KEYS, slot, note, vel);
    else
        uv_on(part * 4u + slot, p, midi_hz(note));
}
static void part_off(uint32_t part, uint32_t slot)
{
    fm6_part_off(part ? &F_MEL : &F_KEYS, slot);
    UV[part * 4u + slot].rel = 1;
}

/* a delay on the lead, to blend it into the room: the left echo is a dotted eighth note later, the right an eighth later
 * (ping-pong feel), each repeat a little darker. The echoes are kept at an eighth of the sample rate (about 5.5 kHz), which is
 * all the brightness they need and keeps the memory to 10 kB. */
#define DL_N 5120
#define DL_DEC 8u
static int16_t dly[DL_N];
static uint32_t dl_w, dl_c;
static float dl_acc, dl_l0, dl_l1, dl_r0, dl_r1, dl_lp, dl_i1, dl_i2, dl_o1, dl_o2, dl_o3, dl_o4;
/* the echoes are stored "companded": the square root of the level, so quiet repeats keep fine steps instead of being rounded
 * to a few coarse ones (which sounded grainy and bit-crushed as a trail faded out) */
static float dl_unpack(int16_t u)
{
    float x = (float)u * (1.0f / 32000.0f);
    return (u < 0 ? -2.0f : 2.0f) * x * x;
}
static float dl_tap(float t)                                 /* the echo written t slots ago, between slots */
{
    int32_t i0 = (int32_t)t, a, b;
    float f = t - (float)i0, va, vb;
    a = ((int32_t)dl_w - i0 + 2 * DL_N) % DL_N;
    b = (a + DL_N - 1) % DL_N;
    va = dl_unpack(dly[a]);
    vb = dl_unpack(dly[b]);
    return va + (vb - va) * f;
}
static void dl_step(float in, float t1, float t2)
{
    float v;
    dl_i1 += (in - dl_i1) * 0.3f;                            /* two soft filters before the rate drops, so no high notes fold back as ringing */
    dl_i2 += (dl_i1 - dl_i2) * 0.3f;
    dl_acc += dl_i2;
    if (++dl_c < DL_DEC)
        return;
    dl_c = 0;
    dl_l0 = dl_l1; dl_l1 = dl_tap(t1);
    dl_r0 = dl_r1; dl_r1 = dl_tap(t2);
    dl_lp += (dl_l1 - dl_lp) * 0.6f;                         /* each repeat loses some top */
    v = dl_acc * (1.0f / (float)DL_DEC) + dl_lp * 0.45f;
    {
        float m = v < 0.0f ? -v : v, u;
        m = m > 2.0f ? 2.0f : m;
        u = fm_sqrtf(m * 0.5f) * 32000.0f + 0.5f;
        dly[dl_w] = (int16_t)(v < 0.0f ? -(int32_t)u : (int32_t)u);
    }
    dl_w = (dl_w + 1u) % DL_N;
    dl_acc = 0.0f;
}
static void voices_release(void)             /* PLAY stopped: the sustained voices let go, the tails ring out */
{
    uint32_t j;
    V.bleft = 0;
    for (j = 0; j < FM6_NV; j++) {
        fm6_part_off(&F_KEYS, j);
        fm6_part_off(&F_MEL, j);
    }
    for (j = 0; j < UV_N; j++)
        UV[j].rel = 1;
}

static struct { float acc; uint32_t st, ph; uint8_t was, mv; } sq;

static void step_fire(void)
{
    uint32_t mt = val[S_SETUP][3] ? 1u : 0u, ns = mt ? 24u : 16u, bar, s, i, root;
    float tempo = (float)val[S_SETUP][2];
    int32_t key = (int32_t)val[S_SETUP][0], d, kd = 0;
    char c;
    if (sq.st >= 4u * ns)                    /* the meter changed under the loop */
        sq.st = 0;
    bar = sq.st / ns;
    s = sq.st % ns;
    root = (uint32_t)CHORD_ROOT[sq.ph & 3u];
    d = (int32_t)root;
    kd = d >= 3 ? d - 7 : d;                 /* the chord sits in one register: a high root is voiced an octave down */
    (void)tempo;
    c = DRUM_LOW[mt][bar][s];
    if (c == 'k') {
        V.kenv = 1.0f; V.kf = 150.0f; V.kph = 0.0f; hit(0);
    } else if (c == 'r') {
        V.renv = 1.0f; V.rtone = 1.0f; hit(0);
    } else if (c == 'g') {
        V.genv = 0.55f; hit(0);
    }
    c = DRUM_HAT[mt][bar][s];
    if (c == 'H' || c == 'h') {
        V.henv = 1.0f; V.hamp = c == 'H' ? 0.7f : 0.38f;
    }
    for (i = 0; BASS_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &BASS_EV[mt][i];
        if (e->bar == bar && e->step == s) {
            V.bf = midi_hz(36 + key + scale_semis(d + e->rel));
            V.bleft = e->len * (uint32_t)(QSR * 15.0f / tempo);
            V.bamp = 1.0f;                   /* a pluck: loud and bright at first, then it settles */
            V.bdrv = 1.0f;
            if (pval[1][2] > 0)              /* another bass preset: the pool's ninth voice plays it */
                uv_on(8u, &BPRE[pval[1][2] < NBASS ? pval[1][2] : 0], V.bf);
            hit(1);
        }
    }
    if (bar == 0u && s == 0u) {              /* a new chord: four notes stacked in fourths, an open voicing */
        for (i = 0; i < 4u; i++)
            part_on(0u, i, 48 + key + scale_semis(kd + (int32_t)i * 3), 100);
        hit(2);
    }
    if (bar == 1u && s == ns / 2u) {         /* the chord lets go halfway through bar 2: a gap for the others */
        for (i = 0; i < 4u; i++)
            part_off(0u, i);
    }
    if (bar == 2u && s == 0u) {              /* it comes back softer with one note moved a step, and goes again before the bar ends */
        for (i = 0; i < 3u; i++)
            part_on(0u, i, 48 + key + scale_semis(kd + (int32_t)i * 3), 75);
        part_on(0u, 3u, 48 + key + scale_semis(kd + 10), 75);
        hit(2);
    }
    if (bar == 2u && s == ns * 3u / 4u) {
        for (i = 0; i < 4u; i++)
            part_off(0u, i);
    }
    for (i = 0; MEL_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &MEL_EV[mt][i];
        if (e->bar == bar && e->step == s) {
            float secs = (float)e->len * 15.0f / tempo;
            part_off(1u, sq.mv & 3u);        /* the voice before this one is let go; four take turns, so a note rings on under the next */
            sq.mv++;
            part_on(1u, sq.mv & 3u, 60 + key + scale_semis(d + e->rel), 100);
            V.mhold = (uint32_t)(secs * QSR);
            hit(3);
        }
    }
    sq.st++;
    if (sq.st >= 4u * ns) {
        sq.st = 0;
        sq.ph++;
    }
}

/* the mix: how loud each voice is when its LEVEL is full, and how much of it goes to the reverb */
static const float VGAIN[4] = {1.95f, 1.50f, 0.55f, 0.50f};
static const float VSEND[4] = {0.30f, 0.10f, 0.75f, 0.55f};

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, j, p;
    int32_t note = voice_note;
    float target = note >= 0 ? 0.25f * voice_vel : 0.0f;
    float inc = note >= 0 ? 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f : 0.0f;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* MASTER, read once a block */
    float lv[4], rr = (float)val[S_ROOM][0] / 99.0f, fb = 0.70f + 0.24f * rr, wet = 0.08f + 0.50f * rr;
    float steplen = QSR * 15.0f / (float)val[S_SETUP][2];
    float dl_t1 = steplen * 3.0f / (float)DL_DEC, dl_t2 = steplen * 2.0f / (float)DL_DEC;
    if (dl_t1 > (float)(DL_N - 8))
        dl_t1 = (float)(DL_N - 8);
    midi_in();
    for (p = 0; p < 4u; p++) {
        float l = (float)pval[p][3] / 99.0f;
        lv[p] = VGAIN[p] * 1.4f * l * l;
    }
    if (sq_restart) {
        sq_restart = 0;
        sq.st = 0; sq.ph = 0; sq.acc = 0.0f;
    }
    if (sq.was != sq_play) {
        sq.was = sq_play;
        if (!sq_play)
            voices_release();
    }
    for (i = 0; i < n; i++) {
        float s, dr = 0.0f, ba = 0.0f, kl, kr, ml, mr, tpl, nz, send, wl, wr, outl, outr;
        voice_level += (target - voice_level) * 0.002f;          /* ~10 ms attack and release */
        gain_now += (gain - gain_now) * 0.004f;                  /* ~5 ms: turning MASTER does not click */
        voice_phase += inc;
        if (voice_phase >= 1.0f)
            voice_phase -= 1.0f;
        s = set.wave ? 4.0f * fm_fabsf(voice_phase - 0.5f) - 1.0f : fm_sinf(voice_phase * TWO_PI);
        tpl = s * voice_level;                                   /* the keys' own voice, as in milestone 1 */

        if (sq_play) {
            sq.acc -= 1.0f;
            if (sq.acc <= 0.0f) {
                sq.acc += steplen;
                step_fire();
            }
        }

        nz = noise();
        V.nlp += (nz - V.nlp) * 0.5f;                            /* highs of the noise: the hats */
        V.nbl += (nz - V.nbl) * 0.30f;                           /* its low-mids: the rim and the ghost taps */
        if (V.kenv > 0.0005f) {                                  /* kick: a sine that drops fast, then rings low */
            V.kf += (50.0f - V.kf) * 0.0016f;
            V.kph += V.kf * (1.0f / QSR);
            if (V.kph >= 1.0f)
                V.kph -= 1.0f;
            dr += fm_sinf(V.kph * TWO_PI) * V.kenv * 0.9f;
            V.kenv *= 0.99984f;
        }
        if (V.renv > 0.0005f) {                                  /* rim: a quick click of noise over a short tone */
            V.rph += 330.0f * (1.0f / QSR);
            if (V.rph >= 1.0f)
                V.rph -= 1.0f;
            dr += V.nbl * V.renv * 0.55f + tri(V.rph) * V.rtone * 0.30f;
            V.renv *= 0.9972f;
            V.rtone *= 0.9985f;
        }
        if (V.henv > 0.0005f) {                                  /* hat: bright noise, closed */
            dr += (nz - V.nlp) * V.henv * V.hamp * 0.5f;
            V.henv *= 0.9988f;
        }
        if (V.genv > 0.0005f) {                                  /* ghost tap: a soft dull tick */
            dr += V.nbl * V.genv * 0.45f;
            V.genv *= 0.9965f;
        }

        if (V.bleft) {                                           /* bass: a sine with a little third harmonic */
            V.bleft--;
            if (!V.bleft)
                UV[8].rel = 1;                                   /* the pool voice lets go when the note's length is up */
            if (pval[1][2] == 0) {
                V.benv += (1.0f - V.benv) * 0.02f;
                V.bamp += (0.30f - V.bamp) * 0.00009f;
                V.bdrv *= 0.99985f;
            }
        } else {
            V.benv -= V.benv * 0.0008f;
        }
        if (V.benv > 0.0005f) {
            float b;
            V.bph += V.bf * (1.0f / QSR);
            if (V.bph >= 1.0f)
                V.bph -= 1.0f;
            b = fm_sinf(V.bph * TWO_PI);
            {
                float x = b * (1.2f + 3.4f * V.bdrv);                              /* pushed into a soft clip: more overtones, so it carries on small speakers */
                ba = (x / (1.0f + fm_fabsf(x)) * 0.9f + 0.28f * (2.0f * b * b - 1.0f)) * V.benv * V.bamp * 0.85f;
            }
        }
        ba += uv_tick(8u, i);                                    /* the other bass presets, if one is chosen */

        if ((i & 31u) == 0u)
            fm6_chunk();
        if (V.mhold) {                                           /* the melodist's note is let go when it has been held its length */
            V.mhold--;
            if (!V.mhold)
                part_off(1u, sq.mv & 3u);
        }
        kl = fm6_bl[i & 31u];
        kr = fm6_br[i & 31u];
        ml = fm6_ml[i & 31u];
        mr = fm6_mr[i & 31u];
        {                                                        /* the pool voices: the keys' and the lead's */
            float ul, ur;
            sv_wob = fm_sinf(wob_ph * TWO_PI);                   /* a slow pitch wobble, 0.6 Hz */
            wob_ph += 0.6f * (1.0f / QSR);
            if (wob_ph >= 1.0f)
                wob_ph -= 1.0f;
            uv_mix(0u, i, &ul, &ur);
            kl += ul; kr += ur;
            uv_mix(1u, i, &ul, &ur);
            ml += ul; mr += ur;
        }
        {                                                        /* the lead's delay */
            float fr;
            dl_step((ml + mr) * 0.5f, dl_t1, dl_t2);
            fr = (float)dl_c * (1.0f / (float)DL_DEC);
            dl_o1 += ((dl_l0 + (dl_l1 - dl_l0) * fr) - dl_o1) * 0.35f;    /* and two after, to smooth the steps between slots */
            dl_o2 += (dl_o1 - dl_o2) * 0.35f;
            dl_o3 += ((dl_r0 + (dl_r1 - dl_r0) * fr) - dl_o3) * 0.35f;
            dl_o4 += (dl_o3 - dl_o4) * 0.35f;
            ml += dl_o2 * 0.55f;
            mr += dl_o4 * 0.55f;
        }

        outl = dr * lv[0] + ba * lv[1] + kl * lv[2] + ml * lv[3];
        outr = dr * lv[0] + ba * lv[1] + kr * lv[2] + mr * lv[3];
        send = dr * lv[0] * VSEND[0] + ba * lv[1] * VSEND[1] + (kl + kr) * 0.5f * lv[2] * VSEND[2] + (ml + mr) * 0.5f * lv[3] * VSEND[3] + tpl * 0.3f;

        {                                                        /* the reverb: four short echoes feeding each other */
            float y[4], m0, m1, m2, m3;
            for (j = 0; j < 4u; j++) {
                V.rlp[j] += (V.rl[j][V.ri[j]] - V.rlp[j]) * 0.45f;   /* each pass loses a little of the highs */
                y[j] = V.rlp[j];
            }
            m0 = 0.5f * (y[0] + y[1] + y[2] + y[3]);
            m1 = 0.5f * (y[0] - y[1] + y[2] - y[3]);
            m2 = 0.5f * (y[0] + y[1] - y[2] - y[3]);
            m3 = 0.5f * (y[0] - y[1] - y[2] + y[3]);
            V.rl[0][V.ri[0]] = send * 0.5f + fb * m0;
            V.rl[1][V.ri[1]] = send * 0.5f + fb * m1;
            V.rl[2][V.ri[2]] = send * 0.5f + fb * m2;
            V.rl[3][V.ri[3]] = send * 0.5f + fb * m3;
            for (j = 0; j < 4u; j++)
                if (++V.ri[j] >= RLEN[j])
                    V.ri[j] = 0;
            wl = 0.5f * (y[0] + y[1] - y[2] - y[3]);
            wr = 0.5f * (y[0] - y[1] + y[2] - y[3]);
        }
        outl = outl + tpl + wl * wet;
        outr = outr + tpl + wr * wet;
        outl = fm_clampf(outl, -1.5f, 1.5f);                     /* a soft ceiling: nothing here can crackle */
        outr = fm_clampf(outr, -1.5f, 1.5f);
        outl -= outl * outl * outl * 0.148148f;
        outr -= outr * outr * outr * 0.148148f;
        lr[2 * i] = (int32_t)(outl * gain_now);
        lr[2 * i + 1] = (int32_t)(outr * gain_now);
    }
}

void app_panic(void)
{
    uint32_t j;
    voice_note = -1;
    voice_level = 0.0f;
    sq_play = 0;
    V.kenv = V.renv = V.henv = V.genv = V.benv = 0.0f;
    V.bleft = V.mhold = 0;
    for (j = 0; j < UV_N; j++)
        UV[j].live = 0;
    for (j = 0; j < DL_N; j++)
        dly[j] = 0;
    dl_acc = dl_l0 = dl_l1 = dl_r0 = dl_r1 = dl_lp = 0.0f;
    dl_i1 = dl_i2 = dl_o1 = dl_o2 = dl_o3 = dl_o4 = 0.0f;
    for (j = 0; j < FM6_NV; j++) {
        F_KEYS.n[j].live = F_MEL.n[j].live = 0;
        F_KEYS.gate[j] = F_MEL.gate[j] = 0;
    }
}
