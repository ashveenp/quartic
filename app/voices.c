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
/* the melodist's TONE: Felucca's TINE EP (Ashveen's pick of the eight) and four gentler variants of it */
#define MEL_NVAR 6
#define MEL_CHIP 5                    /* TONE 5: the chip voice below */
#define MEL_KS 3                      /* TONE 0..2 are the plucked-string voices below; 3 and 4 are FM6 patches */
static const char *const MEL_NAME[MEL_NVAR] = {"KOTO", "KOTO LONG", "KOTO LOFI", "PLUCK", "SOFT TINE", "CHIP OST"};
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

/* TINE EP variants: the modulators (operators 6, 4, 2 in algorithm 5) set the bite, so a lower output level there is a
   rounder, less glassy tone; slower carrier decay rings longer; a transpose 12 below the neutral 24 plays an octave lower */
static void mel_variant(uint8_t *p, uint32_t var)
{
    uint32_t k, s;
    int32_t drop = var == 1u ? 8 : var >= 2u ? 16 : 0;
    for (k = 0; k < 6u; k += 2u) {
        uint8_t *o = p + k * FP_OP;
        o[FP_OL] = (uint8_t)(o[FP_OL] > drop ? o[FP_OL] - drop : 0);
    }
    if (var == 2u)
        p[FP_FB] = 0;
    if (var == 1u)
        p[FP_FB] = (uint8_t)(p[FP_FB] > 2u ? 2u : p[FP_FB]);
    if (var == 3u)
        for (k = 1; k < 6u; k += 2u)
            for (s = 1; s < 3u; s++) {
                uint8_t *r = p + k * FP_OP + FP_R1 + s;
                *r = (uint8_t)(*r / 2u);
            }
    if (var == 4u)
        p[FP_TRNSP] = (uint8_t)(p[FP_TRNSP] > 12u ? p[FP_TRNSP] - 12u : 0u);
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
static float fm6_bl[32], fm6_br[32], fm6_ml[32], fm6_mr[32];   /* this block's keys and melodist, left and right */
static const float FM6_KEYS_G = 1.0f / 16777216.0f * 0.5f, FM6_MEL_G = 1.0f / 16777216.0f * 0.5f;   /* Q24 -> 1.0 */
static void fm6_chunk(void)
{
    static const float PL[4] = {0.9f, 0.7f, 0.5f, 0.3f}, PR[4] = {0.3f, 0.5f, 0.7f, 0.9f};
    int32_t out[32];
    uint32_t i, j;
    for (i = 0; i < 32u; i++)
        fm6_bl[i] = fm6_br[i] = fm6_ml[i] = fm6_mr[i] = 0.0f;
    fm6_part_set(&F_KEYS, 4u, 0u);                           /* keys: PAD, locked */
    {
        uint32_t mt = (uint32_t)pval[3][2];
        if (mt == 3u)
            fm6_part_set(&F_MEL, 7u, 0u);                   /* Felucca's PLUCK, as authored */
        else
            fm6_part_set(&F_MEL, 0u, 1u);                   /* SOFT TINE (also the unused default for the string voices) */
    }
    fm6_part_begin(&F_KEYS);
    fm6_part_begin(&F_MEL);
    for (j = 0; j < FM6_NV; j++) {
        if (fm6_part_block(&F_KEYS, j, out))
            for (i = 0; i < 32u; i++) {
                float x = (float)out[i] * FM6_KEYS_G;
                fm6_bl[i] += x * PL[j];
                fm6_br[i] += x * PR[j];
            }
        if (j < 2u && fm6_part_block(&F_MEL, j, out))
            for (i = 0; i < 32u; i++) {
                float x = (float)out[i] * FM6_MEL_G;
                fm6_ml[i] += x * (j ? 0.6f : 0.9f);
                fm6_mr[i] += x * (j ? 0.9f : 0.6f);
            }
    }
}


/* the koto-like voice: a plucked string (Karplus-Strong). A burst of softened noise is fed round a short delay line whose
 * length sets the pitch; each trip round loses a little of the top, which is how a plucked string rings and darkens.
 * A first-order allpass tunes it between whole samples. Two strings take turns, so a note rings on under the next. */
typedef struct { float buf[512]; int n, pos; float x1, x2, ax1, ay1, c, g, env, att; uint8_t live, rel; } ks_t;
#define KS_NV 3
static ks_t KS[KS_NV];
static uint32_t ks_next, ks_last;
static uint32_t ks_rng = 12345u;
static float ks_hold, ks_lp, ks_rd, ks_rd2;
static uint32_t ks_hc;
static float ks_noise(void)
{
    ks_rng = ks_rng * 1664525u + 1013904223u;
    return (float)(int32_t)ks_rng * (1.0f / 2147483648.0f);
}
static void ks_on(uint32_t v, float hz, uint32_t tone)
{
    ks_t *k;
    KS[ks_last].rel = 1;                                     /* the string before this one is let go, gently */
    ks_last = ks_next;
    ks_next = (ks_next + 1u) % KS_NV;
    k = &KS[ks_last];
    (void)v;
    float d_len = QSR / hz, d, s = 0.0f, mean = 0.0f, pk = 0.0f, a = tone == 1u ? 0.045f : 0.06f;   /* softer noise = rounder pluck */
    int n = (int)(d_len - 1.5f), i;
    n = n < 8 ? 8 : n > 510 ? 510 : n;
    d = d_len - 1.0f - (float)n;
    k->n = n; k->pos = 0; k->x1 = k->x2 = k->ax1 = k->ay1 = 0.0f;
    k->c = (1.0f - d) / (1.0f + d);
    k->g = tone == 1u ? 0.9991f : 0.9974f;                   /* how much each trip keeps: LONG rings longer */
    for (i = 0; i < n; i++) {
        s += (ks_noise() - s) * a;
        k->buf[i] = s;
        mean += s;
    }
    mean /= (float)n;
    for (i = 0; i < n; i++) {
        k->buf[i] -= mean;
        pk = fm_fabsf(k->buf[i]) > pk ? fm_fabsf(k->buf[i]) : pk;
    }
    for (i = 0; i < n; i++)
        k->buf[i] *= 0.9f / pk;                              /* every pluck starts equally strong, whatever the pitch */
    k->env = 1.0f; k->live = 1; k->rel = 0; k->att = 0.0f;
}
static float ks_tick(uint32_t v, uint32_t tone)
{
    ks_t *k = &KS[v];
    float x, lp, y;
    if (!k->live)
        return 0.0f;
    x = k->buf[k->pos];
    lp = 0.25f * x + 0.5f * k->x1 + 0.25f * k->x2;           /* the smoothing that darkens each trip: strong, so the sound is round */
    k->x2 = k->x1;
    k->x1 = x;
    y = k->c * (lp - k->ay1) + k->ax1;
    k->ax1 = lp; k->ay1 = y;
    k->buf[k->pos] = y * (k->rel ? k->g * 0.993f : k->g);   /* let go: it fades over about half a second, not at once */
    if (++k->pos >= k->n)
        k->pos = 0;
    k->env += (fm_fabsf(x) - k->env) * 0.0005f;
    if (k->env < 0.00002f)
        k->live = 0;
    (void)tone;
    k->att += k->att < 1.0f ? 1.0f / 300.0f : 0.0f;          /* the pluck fades in over about 7 ms: no hard edge */
    return x * k->att;
}

static const float CHIP_G = 1.7f;                        /* the chip voice's level, matched to the other lead sounds */
static const float KS_G = 2.3f;                         /* the string voice's level, matched to the other lead sounds */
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
/* CHIP OST: a chiptune lead after the voice of that name in Sillon (github.com/gtredlink/sillon, GPL-3.0-only): a 25 % pulse
 * wave with a triangle an octave below, through a resonant low-pass that opens on each note and closes again, a 5 ms attack
 * and a natural decay. Written anew here from its recipe; the settings are Sillon's mid-way ones (tone 60, decay 50). Two
 * voices take turns, so a note rings on under the next. */
typedef struct { float ph, ph2, inc, env, fenv, atk, lp, bp, fc; uint8_t live, rel; } chip_t;
static chip_t CH[2];
static uint32_t chip_last;
static void chip_on(float hz)
{
    chip_t *c;
    CH[chip_last & 1u].rel = 1;
    chip_last++;
    c = &CH[chip_last & 1u];
    c->inc = hz * (1.0f / QSR);
    c->ph = c->ph2 = 0.0f;
    c->env = c->fenv = 1.0f; c->atk = 0.0f;
    c->lp = c->bp = 0.0f; c->fc = 0.5f;
    c->live = 1; c->rel = 0;
}
static float chip_tick(chip_t *c, uint32_t i)
{
    float sq, sub, sig, hp;
    if (!c->live)
        return 0.0f;
    c->ph += c->inc;
    if (c->ph >= 1.0f)
        c->ph -= 1.0f;
    c->ph2 += c->inc * 0.5f;
    if (c->ph2 >= 1.0f)
        c->ph2 -= 1.0f;
    sq = c->ph < 0.25f ? 1.08f : -0.36f;                     /* a pulse that is zero on average */
    sub = 4.0f * fm_fabsf(c->ph2 - 0.5f) - 1.0f;
    sig = 0.65f * sq + 0.35f * sub;
    if ((i & 31u) == 0u) {                                   /* the filter: 2.4 kHz open at tone 60, swept by the filter envelope */
        float fc = 2400.0f * (0.35f + 2.2f * c->fenv);
        fc = fc < 80.0f ? 80.0f : fc > 9000.0f ? 9000.0f : fc;
        c->fc = 2.0f * fm_sinf(3.14159265f * fc * (1.0f / QSR));
        c->fc = c->fc > 0.82f ? 0.82f : c->fc;
    }
    hp = sig - c->lp - 0.82f * c->bp;
    c->bp += c->fc * hp;
    c->lp += c->fc * c->bp;
    c->bp = c->bp > 1.8f ? 1.8f : c->bp < -1.8f ? -1.8f : c->bp;
    c->lp = c->lp > 1.8f ? 1.8f : c->lp < -1.8f ? -1.8f : c->lp;
    if (c->atk < 1.0f)
        c->atk += 1.0f / (0.005f * QSR);
    c->env *= c->rel ? 0.99965f : 0.99997f;                   /* decay: about 0.8 s; once let go, about 60 ms faster */
    c->fenv *= 0.99995f;
    if (c->env < 0.0005f)
        c->live = 0;
    return c->lp * (c->atk > 1.0f ? 1.0f : c->atk) * c->env;
}

static void voices_release(void)             /* PLAY stopped: the sustained voices let go, the tails ring out */
{
    uint32_t j;
    V.bleft = 0;
    for (j = 0; j < FM6_NV; j++) {
        fm6_part_off(&F_KEYS, j);
        fm6_part_off(&F_MEL, j);
    }
    for (j = 0; j < KS_NV; j++)
        KS[j].rel = 1;
    CH[0].rel = CH[1].rel = 1;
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
            hit(1);
        }
    }
    if (bar == 0u && s == 0u) {              /* a new chord: four notes stacked in fourths, an open voicing */
        for (i = 0; i < 4u; i++)
            fm6_part_on(&F_KEYS, i, 48 + key + scale_semis(kd + (int32_t)i * 3), 100);
        hit(2);
    }
    if (bar == 1u && s == ns / 2u) {         /* the chord lets go halfway through bar 2: a gap for the others */
        for (i = 0; i < 4u; i++)
            fm6_part_off(&F_KEYS, i);
    }
    if (bar == 2u && s == 0u) {              /* it comes back softer with one note moved a step, and goes again before the bar ends */
        for (i = 0; i < 3u; i++)
            fm6_part_on(&F_KEYS, i, 48 + key + scale_semis(kd + (int32_t)i * 3), 75);
        fm6_part_on(&F_KEYS, 3u, 48 + key + scale_semis(kd + 10), 75);
        hit(2);
    }
    if (bar == 2u && s == ns * 3u / 4u) {
        for (i = 0; i < 4u; i++)
            fm6_part_off(&F_KEYS, i);
    }
    for (i = 0; MEL_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &MEL_EV[mt][i];
        if (e->bar == bar && e->step == s) {
            float secs = (float)e->len * 15.0f / tempo;
            sq.mv ^= 1u;                     /* two voices take turns, so a note rings on under the next */
            if (pval[3][2] < MEL_KS) {
                ks_on(sq.mv, midi_hz(60 + key + scale_semis(d + e->rel)), (uint32_t)pval[3][2]);
            } else if (pval[3][2] == MEL_CHIP) {
                chip_on(midi_hz(60 + key + scale_semis(d + e->rel)));
            } else {
                fm6_part_on(&F_MEL, sq.mv, 60 + key + scale_semis(d + e->rel), 100);
                fm6_part_off(&F_MEL, sq.mv ^ 1u);
            }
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
            V.benv += (1.0f - V.benv) * 0.02f;
            V.bamp += (0.30f - V.bamp) * 0.00009f;
            V.bdrv *= 0.99985f;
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

        if ((i & 31u) == 0u)
            fm6_chunk();
        if (V.mhold) {                                           /* the melodist's note is let go when it has been held its length */
            V.mhold--;
            if (!V.mhold) {
                fm6_part_off(&F_MEL, sq.mv);
                KS[ks_last].rel = 1;
                CH[chip_last & 1u].rel = 1;
            }
        }
        kl = fm6_bl[i & 31u];
        kr = fm6_br[i & 31u];
        ml = fm6_ml[i & 31u];
        mr = fm6_mr[i & 31u];
        if (pval[3][2] < MEL_KS) {                               /* the koto-like voice, two strings panned a little apart */
            float k0 = ks_tick(0u, 0u), k1 = ks_tick(1u, 0u), k2 = ks_tick(2u, 0u), kk;
            ks_rd += ((k0 * 0.8f + k1 * 0.4f + k2 * 0.6f) * KS_G - ks_rd) * 0.3f;   /* a last softening of the top: rounder */
            ks_rd2 += ((k0 * 0.4f + k1 * 0.8f + k2 * 0.6f) * KS_G - ks_rd2) * 0.3f;
            kk = (ks_rd + ks_rd2) * 0.5f;
            if (pval[3][2] == 2) {                               /* LOFI: the rate dropped to a third and softened, like old tape or a cheap sampler */
                if (ks_hc++ % 3u == 0u)
                    ks_hold = kk;
                ks_lp += (ks_hold - ks_lp) * 0.45f;
                kk = ks_lp;
            }
            ml += pval[3][2] == 2 ? kk : ks_rd;
            mr += pval[3][2] == 2 ? kk : ks_rd2;
        } else if (pval[3][2] == MEL_CHIP) {                     /* the chip voice, its two voices panned a little apart */
            float c0 = chip_tick(&CH[0], i), c1 = chip_tick(&CH[1], i);
            ml += (c0 * 0.6f + c1 * 0.4f) * CHIP_G;
            mr += (c0 * 0.4f + c1 * 0.6f) * CHIP_G;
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
    for (j = 0; j < KS_NV; j++)
        KS[j].live = 0;
    CH[0].live = CH[1].live = 0;
    for (j = 0; j < DL_N; j++)
        dly[j] = 0;
    dl_acc = dl_l0 = dl_l1 = dl_r0 = dl_r1 = dl_lp = 0.0f;
    dl_i1 = dl_i2 = dl_o1 = dl_o2 = dl_o3 = dl_o4 = 0.0f;
    for (j = 0; j < FM6_NV; j++) {
        F_KEYS.n[j].live = F_MEL.n[j].live = 0;
        F_KEYS.gate[j] = F_MEL.gate[j] = 0;
    }
}
