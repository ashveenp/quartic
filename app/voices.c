/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ashveen */
/* Quartic, milestone 2: the four voices, played from fixed test patterns by a clock that counts audio samples, and a
 * small early reverb. This round the voices imitate a classic jazz combo, to judge Quartic's engine against sounds
 * everyone knows: acoustic drums (feathered kick, brushed ghost notes, cross-stick, pedal hi-hat chick, swung ride
 * cymbal), a double bass walking in quarter notes, a piano comping stabs of an open chord in fourths (a piano cannot
 * sustain: its notes ring and fade), and a vibraphone with its motor tremolo playing the melody. The bass, piano and
 * vibraphone are Felucca's physical models (phys_dsp.c, MIT; see LICENSING.md): a plucked or struck string, and a
 * struck tuned bar. The drums and the reverb are written for Quartic. Part of app.c's unity build: included after the
 * model (val, pval) and the template's one voice (voice_note) are in scope.
 *
 * The render clock: 16 steps to a bar in 4/4, 24 in 6/4 (the steps are sixteenth notes), patterns of 4 bars that loop;
 * the beat is swung (the second eighth of each beat falls two thirds of the way through it). Everything here runs in
 * the audio interrupt: no screen work, no waiting. The screen side sets sq_play and sq_restart, and reads sq_hit (one
 * counter per player, up one for each note) to flash HOME's quadrants. */

#include "phys_dsp.c"                      /* DaisySP's physical models in integer C, from Felucca (MIT) */

#define QSR 44100.0f
#define TWO_PI 6.2831853f

static volatile uint8_t sq_play;             /* PLAY is on */
static volatile uint8_t sq_restart;          /* PLAY was just pressed: begin at bar 1, step 1 */
static volatile uint32_t sq_hit[4];          /* notes played so far, per player */

/* ----------------------------------------------------------------- patterns --- */
/* drums, per bar: a low layer (k feathered kick, c hi-hat chick, g brush ghost note, r cross-stick) and the ride
 * cymbal (H accent, h soft); 16 or 24 steps a bar. The beat is swung: steps 0 and 2 of every four are the eighths. */
static const char *const DRUM_LOW[2][4] = {
    {"k..gc...k...c...", "k...c...k..gc...", "k...c..gk...c...", "k...c...k.r.c.g."},
    {"k...c...k...c...k...c...", "k...c..gk...c...k...c...", "k...c...k..gc...k...c...",
     "k...c...k...c..gk.r.c..."},
};
static const char *const DRUM_RIDE[2][4] = {
    {"H...H.h.H...H.h.", "H...H.h.h...H.h.", "H...H.h.H...H.h.", "H...H...H...H.h."},
    {"H...H.h.H...H.h.H...H.h.", "H...H.h.h...H.h.H...H.h.", "H...H.h.H...H.h.h...H.h.",
     "H...H...H...H.h.H...H.h."},
};
/* the bass walks in quarter notes: degrees of the chord's root (a step is the next note of the mode) */
static const int8_t WALK[2][4][6] = {
    {{0, 2, 3, 4}, {4, 3, 2, -1}, {0, 2, 3, 2}, {4, 3, 2, 0}},
    {{0, 2, 3, 4, 3, 2}, {4, 3, 2, 3, 2, -1}, {0, 2, 3, 2, 3, 4}, {4, 3, 2, 3, 2, 0}},
};
/* the piano's stabs and the vibraphone's notes: (bar, step, degree, length in steps; the piano's degree is unused). The
 * keys' chord is the degrees 0, 2, 3 and 6 of the root (a stack of fourths), and the vibraphone uses only those: a note a
 * step from a held chord note grates. */
typedef struct { uint8_t bar, step; int8_t rel; uint8_t len; } qev_t;
static const qev_t COMP_EV[2][9] = {
    {{0, 0, 0, 3}, {0, 6, 0, 3}, {1, 6, 0, 3}, {1, 14, 0, 2}, {2, 0, 0, 3}, {2, 10, 0, 3}, {3, 6, 0, 3}, {3, 12, 0, 4}, {255, 0, 0, 0}},
    {{0, 0, 0, 3}, {0, 6, 0, 3}, {0, 16, 0, 3}, {1, 6, 0, 3}, {1, 14, 0, 2}, {1, 22, 0, 2}, {2, 0, 0, 3}, {2, 10, 0, 3}, {255, 0, 0, 0}},
};
static const qev_t VIBE_EV[2][13] = {
    {{0, 8, 3, 3}, {0, 10, 2, 2}, {0, 12, 0, 4}, {1, 6, 2, 3}, {1, 8, 3, 2}, {1, 14, 6, 2}, {2, 0, 3, 4}, {2, 6, 2, 2},
     {2, 8, 3, 3}, {2, 12, 0, 4}, {3, 8, 2, 3}, {3, 12, 0, 4}, {255, 0, 0, 0}},
    {{0, 12, 3, 3}, {0, 16, 2, 2}, {0, 20, 0, 4}, {1, 6, 2, 3}, {1, 8, 3, 2}, {1, 18, 6, 2}, {2, 0, 3, 4}, {2, 10, 2, 2},
     {2, 12, 3, 3}, {2, 20, 0, 4}, {3, 12, 2, 3}, {3, 18, 0, 4}, {255, 0, 0, 0}},
};
static const int8_t CHORD_ROOT[4] = {0, 3, 0, 4};   /* the chord's root (a degree of the mode) in each 4-bar round */
static const uint8_t SCALE[4][7] = {{0, 2, 3, 5, 7, 9, 10}, {0, 2, 4, 6, 7, 9, 11}, {0, 2, 3, 5, 7, 8, 10}, {0, 1, 3, 5, 7, 8, 10}};
static const float SWING[4] = {1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 6.0f, 1.0f / 6.0f};   /* a beat's four steps, in beats */

/* a degree of the mode (any integer, down or up) as semitones above the key's note */
static int32_t scale_semis(int32_t deg)
{
    int32_t oct = deg >= 0 ? deg / 7 : -((-deg + 6) / 7), m = (int32_t)val[S_SETUP][1] & 3;
    return (int32_t)SCALE[m][deg - oct * 7] + 12 * oct;
}
static float midi_hz(int32_t n) { return 440.0f * fm_exp2f((float)(n - 69) / 12.0f); }

/* ------------------------------------------------------------------- drums --- */
static uint32_t rng_s = 0x2545F491u;
static float noise(void)                     /* white noise, -1 .. 1 */
{
    rng_s ^= rng_s << 13;
    rng_s ^= rng_s >> 17;
    rng_s ^= rng_s << 5;
    return (float)(int32_t)rng_s * (1.0f / 2147483648.0f);
}
static float tri(float p) { return 4.0f * fm_fabsf(p - 0.5f) - 1.0f; }   /* a triangle from a phase 0..1 */

static const float RIDE_HZ[6] = {410.6f, 608.8f, 739.2f, 1045.4f, 1080.0f, 1600.0f};   /* inharmonic: a cymbal's bell */
static struct {
    float kph, kf, kenv, kclk, genv, gph, genv2, crenv, crph, henv, nlp, nbl, hlp;
    float rp[6], renv, rshim, rlp;
    float vlfo;                              /* the vibraphone's motor */
    float rl[4][1900], rlp2[4]; uint16_t ri[4];   /* the reverb: four delay lines */
} V;
static const uint16_t RLEN[4] = {1087, 1327, 1559, 1801};

static void hit(uint32_t p) { sq_hit[p]++; }

/* --------------------------------------------------------- physical models --- */
/* Felucca's PHYS settings (0..127): STRC stretch of the partials (a string: below 32 a curved bridge, buzzy; above it
 * stiffness, piano-like), BRIT brightness, DAMP how long it rings, POS where it is struck, ACC the accent, EXC the
 * exciter (the hammer, the mallet) mixed in; g this sound's level, rel how fast it dies once it is let go. */
enum { QM_MODAL, QM_STRING };
typedef struct { uint8_t model, strc, brit, damp, pos, acc, bow, exc; float g, rel; } qph_t;
static const qph_t BASS_PH = {QM_STRING, 36, 28, 72, 30, 90, 0, 0, 7.0f, 0.0005f};     /* double bass: a plucked string */
static const qph_t PIANO_PH = {QM_STRING, 70, 40, 78, 20, 80, 0, 0, 5.5f, 0.0003f};    /* piano: a stiff struck string */
static const qph_t VIBE_PH = {QM_MODAL, 116, 30, 90, 24, 70, 0, 10, 4.2f, 0.00005f};  /* vibraphone: a tuned bar */

typedef struct {
    uint8_t model, inited;
    uint32_t f0;                              /* cycles a sample, Q32 */
    uint32_t hold;                            /* samples the note is held before it is let go */
    float env;
    union { px_modal_t m; px_string_t s; } u;
} qpv_t;
static qpv_t QV[7];                           /* 0 the bass, 1..4 the piano's notes, 5 and 6 the vibraphone (alternating) */
static float qb_bass[32], qb_pl[32], qb_pr[32], qb_vl[32], qb_vr[32];

static void qpv_reset(qpv_t *v, uint32_t model)
{
    uint32_t i, *w = (uint32_t *)&v->u;
    for (i = 0; i < sizeof v->u / 4u; i++)
        w[i] = 0;
    v->model = (uint8_t)model;
    v->inited = 1;
    if (model == QM_STRING) {
        v->u.s.rng = rng_s | 1u;
        v->u.s.src = 1u << 30;
    } else {
        v->u.m.rng = rng_s | 1u;
    }
}
static uint32_t hz_q32(float hz) { return (uint32_t)(hz * (4294967296.0f / QSR)); }
static void qpv_strike(qpv_t *v, const qph_t *pr, float hz, uint32_t hold)   /* a note: struck or plucked, then held a while */
{
    if (!v->inited || v->model != pr->model || v->env < 0.02f)
        qpv_reset(v, pr->model);        /* (a voice that has faded starts clean: its old string would ring on at the new pitch) */
    v->f0 = hz_q32(hz);
    v->hold = hold;
    if (pr->model == QM_STRING)
        v->u.s.trig = 1;
    else
        v->u.m.trig = 1;
}

/* 32 samples of one voice, added to out[] */
static void qpv_chunk(qpv_t *v, const qph_t *pr, float *out)
{
    int32_t y[32], ax[32], g;
    uint32_t i;
    int gate = v->hold > 0u;
    float rel = pr->rel, level = pr->g * (1.0f / 32768.0f);
    if (!v->inited || !v->f0 || (!gate && v->env < 0.0005f))
        return;
    g = pr->model == QM_MODAL ? 28000 : 12000;
    if (pr->model == QM_MODAL) {
        px_modal_blk_t B = {0};
        px_modal_block(&B, &v->u.m, v->f0, pr->strc * 516, pr->brit * 516, pr->damp * 516, pr->acc * 100 * 4 > 65536 ? 65536 : pr->acc * 100 * 4,
                       pr->pos * 129, 0);
        px_modal_run(&B, &v->u.m, y, ax, 32);
    } else {
        px_string_blk_t B = {0};
        px_string_block(&B, &v->u.s, v->f0, pr->strc * 516, pr->brit * 516, pr->damp * 516, pr->acc * 100 * 4 > 65536 ? 65536 : pr->acc * 100 * 4,
                        0, pr->pos * 516);
        px_string_excite(&B, &v->u.s, ax, 32);
        px_string_run(&B, &v->u.s, ax, y, 32);
    }
    for (i = 0; i < 32u; i++) {
        float s = (float)px_m(y[i] + px_m(ax[i], pr->exc * 258, 15), g, 20) * level;
        v->env += ((gate ? 1.0f : 0.0f) - v->env) * (gate ? 0.05f : rel);
        out[i] += s * v->env;
    }
    v->hold = v->hold > 32u ? v->hold - 32u : 0u;
}

static void phys_chunk(void)                 /* the next 32 samples of the bass, piano and vibraphone */
{
    static const float PL[4] = {0.9f, 0.7f, 0.5f, 0.3f}, PR[4] = {0.3f, 0.5f, 0.7f, 0.9f};
    uint32_t i, j;
    float tmp[32];
    for (i = 0; i < 32u; i++)
        qb_bass[i] = qb_pl[i] = qb_pr[i] = qb_vl[i] = qb_vr[i] = 0.0f;
    qpv_chunk(&QV[0], &BASS_PH, qb_bass);
    for (j = 0; j < 4u; j++) {
        for (i = 0; i < 32u; i++)
            tmp[i] = 0.0f;
        qpv_chunk(&QV[1 + j], &PIANO_PH, tmp);
        for (i = 0; i < 32u; i++) {
            qb_pl[i] += tmp[i] * PL[j];
            qb_pr[i] += tmp[i] * PR[j];
        }
    }
    for (j = 0; j < 2u; j++) {
        for (i = 0; i < 32u; i++)
            tmp[i] = 0.0f;
        qpv_chunk(&QV[5 + j], &VIBE_PH, tmp);
        for (i = 0; i < 32u; i++) {
            qb_vl[i] += tmp[i] * (j ? 0.6f : 0.9f);
            qb_vr[i] += tmp[i] * (j ? 0.9f : 0.6f);
        }
    }
}

static void voices_release(void)             /* PLAY stopped: every held note is let go; the tails ring out */
{
    uint32_t j;
    for (j = 0; j < 7u; j++)
        QV[j].hold = 0;
}

static struct { float acc; uint32_t st, ph; uint8_t was, vib; } sq;

static void step_fire(void)
{
    uint32_t mt = val[S_SETUP][3] ? 1u : 0u, ns = mt ? 24u : 16u, bar, s, i;
    float tempo = (float)val[S_SETUP][2], beat = QSR * 60.0f / tempo;
    int32_t key = (int32_t)val[S_SETUP][0], d, kd;
    char c;
    if (sq.st >= 4u * ns)                    /* the meter changed under the loop */
        sq.st = 0;
    bar = sq.st / ns;
    s = sq.st % ns;
    d = (int32_t)CHORD_ROOT[sq.ph & 3u];
    kd = d >= 3 ? d - 7 : d;                 /* the chord sits in one register: a high root is voiced an octave down */

    c = DRUM_LOW[mt][bar][s];
    if (c == 'k') {                          /* feathered kick: soft, a little beater click */
        V.kenv = 1.0f; V.kf = 105.0f; V.kph = 0.0f; V.kclk = 1.0f; hit(0);
    } else if (c == 'r') {                   /* cross-stick */
        V.crenv = 1.0f; V.crph = 0.0f; hit(0);
    } else if (c == 'g') {                   /* a ghost note on the snare, brushed */
        V.genv = 1.0f; V.genv2 = 1.0f; hit(0);
    } else if (c == 'c') {                   /* the hi-hat pedal, a chick on 2 and 4 */
        V.henv = 1.0f;
    }
    c = DRUM_RIDE[mt][bar][s];
    if (c == 'H' || c == 'h') {
        V.renv = c == 'H' ? 1.0f : 0.55f;
        V.rshim = V.renv;
    }

    if ((s & 3u) == 0u && s / 4u < (mt ? 6u : 4u)) {   /* the bass: a note on every beat */
        int32_t rel = (int32_t)WALK[mt][bar][s / 4u];
        qpv_strike(&QV[0], &BASS_PH, midi_hz(40 + key + scale_semis(kd + rel)), (uint32_t)(beat * 0.85f));
        hit(1);
    }
    for (i = 0; COMP_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &COMP_EV[mt][i];
        if (e->bar == bar && e->step == s) {  /* the piano: four notes of the chord at once, a little spread */
            uint32_t j;
            for (j = 0; j < 4u; j++) {
                int32_t deg = kd + (int32_t)j * 3 + (j == 3u && bar >= 2u ? 1 : 0);   /* from the third bar one note moves a step */
                qpv_strike(&QV[1 + j], &PIANO_PH, midi_hz(48 + key + scale_semis(deg)), (uint32_t)((float)e->len * beat * 0.25f));
            }
            hit(2);
        }
    }
    for (i = 0; VIBE_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &VIBE_EV[mt][i];
        if (e->bar == bar && e->step == s) {
            sq.vib ^= 1u;                    /* two bars take turns, so a note rings on under the next */
            qpv_strike(&QV[5 + sq.vib], &VIBE_PH, midi_hz(60 + key + scale_semis(kd + e->rel)), (uint32_t)((float)e->len * beat * 0.25f));
            hit(3);
        }
    }
    sq.acc += beat * SWING[s & 3u];          /* the swung length of this step */
    sq.st++;
    if (sq.st >= 4u * ns) {
        sq.st = 0;
        sq.ph++;
    }
}

/* the mix: how loud each voice is when its LEVEL is full, and how much of it goes to the reverb */
static const float VGAIN[4] = {1.60f, 1.00f, 1.00f, 1.00f};
static const float VSEND[4] = {0.30f, 0.12f, 0.45f, 0.65f};

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, j, p;
    int32_t note = voice_note;
    float target = note >= 0 ? 0.25f * voice_vel : 0.0f;
    float inc = note >= 0 ? 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f : 0.0f;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* MASTER, read once a block */
    float lv[4], rr = (float)val[S_ROOM][0] / 99.0f, fb = 0.70f + 0.24f * rr, wet = 0.08f + 0.50f * rr;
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
        float s, dr = 0.0f, tpl, nz, send, wl, wr, outl, outr, vm, bl, pl, pr, vl, vr;
        voice_level += (target - voice_level) * 0.002f;          /* ~10 ms attack and release */
        gain_now += (gain - gain_now) * 0.004f;                  /* ~5 ms: turning MASTER does not click */
        voice_phase += inc;
        if (voice_phase >= 1.0f)
            voice_phase -= 1.0f;
        s = set.wave ? 4.0f * fm_fabsf(voice_phase - 0.5f) - 1.0f : fm_sinf(voice_phase * TWO_PI);
        tpl = s * voice_level;                                   /* the keys' own voice, as in milestone 1 */

        if (sq_play) {
            sq.acc -= 1.0f;
            while (sq.acc <= 0.0f)
                step_fire();
        }
        if ((i & 31u) == 0u)
            phys_chunk();

        nz = noise();
        V.nlp += (nz - V.nlp) * 0.5f;                            /* highs of the noise */
        V.nbl += (nz - V.nbl) * 0.30f;                           /* its low-mids */
        V.hlp += (nz - V.hlp) * 0.12f;                           /* a darker noise: the brushes */
        if (V.kenv > 0.0005f) {                                  /* kick: a round thump, a short beater click */
            V.kf += (58.0f - V.kf) * 0.0018f;
            V.kph += V.kf * (1.0f / QSR);
            if (V.kph >= 1.0f)
                V.kph -= 1.0f;
            dr += fm_sinf(V.kph * TWO_PI) * V.kenv * 0.7f;
            V.kenv *= 0.99955f;
        }
        if (V.kclk > 0.0005f) {
            dr += (nz - V.nlp) * V.kclk * 0.10f;
            V.kclk *= 0.992f;
        }
        if (V.genv > 0.0005f) {                                  /* brushed ghost note: a soft swish over a faint body */
            V.gph += 185.0f * (1.0f / QSR);
            if (V.gph >= 1.0f)
                V.gph -= 1.0f;
            dr += (V.hlp * V.genv * 0.55f + tri(V.gph) * V.genv2 * 0.10f) * 0.55f;
            V.genv *= 0.99935f;
            V.genv2 *= 0.9985f;
        }
        if (V.crenv > 0.0005f) {                                 /* cross-stick: a dry wooden click */
            V.crph += 470.0f * (1.0f / QSR);
            if (V.crph >= 1.0f)
                V.crph -= 1.0f;
            dr += (tri(V.crph) * 0.30f + V.nbl * 0.45f) * V.crenv;
            V.crenv *= 0.9965f;
        }
        if (V.henv > 0.0005f) {                                  /* pedal hi-hat: a short closed chick */
            dr += (nz - V.nlp) * V.henv * 0.22f;
            V.henv *= 0.9985f;
        }
        if (V.renv > 0.0005f || V.rshim > 0.0005f) {             /* ride cymbal: inharmonic squares and a shimmer of noise */
            float sum = 0.0f, hp;
            for (j = 0; j < 6u; j++) {
                V.rp[j] += RIDE_HZ[j] * (1.0f / QSR);
                if (V.rp[j] >= 1.0f)
                    V.rp[j] -= 1.0f;
                sum += V.rp[j] < 0.5f ? 1.0f : -1.0f;
            }
            V.rlp += (sum * (1.0f / 6.0f) - V.rlp) * 0.45f;
            hp = sum * (1.0f / 6.0f) - V.rlp;                    /* its top, where a cymbal lives */
            dr += hp * V.renv * 0.26f + (nz - V.nlp) * V.rshim * 0.07f;
            V.renv *= 0.99992f;                                  /* the stick's ding rings ~0.5 s */
            V.rshim *= 0.9997f;                                  /* the wash is shorter */
        }

        V.vlfo += 4.6f / QSR;                                    /* the vibraphone's motor: a slow tremolo */
        if (V.vlfo >= 1.0f)
            V.vlfo -= 1.0f;
        vm = 0.78f + 0.22f * tri(V.vlfo);
        bl = qb_bass[i & 31u];
        pl = qb_pl[i & 31u];
        pr = qb_pr[i & 31u];
        vl = qb_vl[i & 31u] * vm;
        vr = qb_vr[i & 31u] * vm;

        outl = dr * lv[0] + bl * lv[1] + pl * lv[2] + vl * lv[3];
        outr = dr * lv[0] + bl * lv[1] + pr * lv[2] + vr * lv[3];
        send = dr * lv[0] * VSEND[0] + bl * lv[1] * VSEND[1] + (pl + pr) * 0.5f * lv[2] * VSEND[2] +
               (vl + vr) * 0.5f * lv[3] * VSEND[3] + tpl * 0.3f;

        {                                                        /* the reverb: four short echoes feeding each other */
            float y[4], m0, m1, m2, m3;
            for (j = 0; j < 4u; j++) {
                V.rlp2[j] += (V.rl[j][V.ri[j]] - V.rlp2[j]) * 0.45f;   /* each pass loses a little of the highs */
                y[j] = V.rlp2[j];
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
    V.kenv = V.genv = V.crenv = V.henv = V.renv = V.rshim = 0.0f;
    for (j = 0; j < 7u; j++) {
        QV[j].hold = 0;
        QV[j].env = 0.0f;
    }
}
