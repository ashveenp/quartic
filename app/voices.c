/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Ashveen */
/* Quartic, milestone 2: the four voices (drums, bass, keys, melodist), played from fixed test patterns by a clock that
 * counts audio samples, and a small early reverb. Written fresh for Quartic (nothing ported). Part of app.c's unity
 * build: included after the model (val, pval) and the template's one voice (voice_note) are in scope.
 *
 * The render clock: 16 steps to a bar in 4/4, 24 in 6/4 (steps are sixteenth notes), patterns of 4 bars that loop.
 * Everything here runs in the audio interrupt: no screen work, no waiting. The screen side sets sq_play and
 * sq_restart, and reads sq_hit (one counter per player, up one for each note) to flash HOME's quadrants. */

#include "phys_dsp.c"                      /* DaisySP's physical models in integer C, from Felucca (MIT; see LICENSING.md) */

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
static const qev_t BASS_EV[2][8] = {
    {{0, 0, 0, 13}, {1, 0, 0, 11}, {1, 12, 3, 4}, {2, 0, 0, 8}, {2, 10, -4, 6}, {3, 0, 0, 10}, {3, 12, 3, 4}, {255, 0, 0, 0}},
    {{0, 0, 0, 20}, {1, 0, 0, 12}, {1, 14, 3, 8}, {2, 0, 0, 10}, {2, 12, -4, 10}, {3, 0, 0, 16}, {3, 18, 3, 6}, {255, 0, 0, 0}},
};
static const qev_t MEL_EV[2][9] = {
    {{0, 4, 3, 5}, {0, 10, 2, 4}, {1, 2, 0, 10}, {2, 6, 3, 3}, {2, 10, 6, 3}, {2, 14, 3, 2}, {3, 0, 2, 9}, {255, 0, 0, 0}, {255, 0, 0, 0}},
    {{0, 6, 3, 6}, {0, 16, 2, 6}, {1, 4, 0, 14}, {2, 8, 3, 4}, {2, 14, 6, 4}, {2, 20, 3, 3}, {3, 0, 2, 14}, {255, 0, 0, 0}, {255, 0, 0, 0}},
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
static float soft(float x) { return x * (1.5f - 0.5f * x * x); }   /* a triangle (-1..1) rounded toward a sine */
static float tri(float p) { return 4.0f * fm_fabsf(p - 0.5f) - 1.0f; }   /* a triangle from a phase 0..1 */

static struct {
    /* drums */
    float kph, kf, kenv, renv, rtone, rph, henv, hamp, genv, nlp, nbl;
    /* bass */
    float bph, bf, benv, bamp, bdrv; uint32_t bleft;
    /* keys: four notes, a pair of slightly detuned oscillators each (left, right) */
    float kp[5][2], kfc[5], kft[5], kgate, kvol, klpl, klpr, klfo, knl;
    /* melodist: a soft breathy flute, a sine with a little second harmonic, vibrato that grows in, legato glide */
    float mph, mf, mfc, me, mlp, mvib, mage, mbr; uint32_t mleft;
    /* the reverb: four delay lines */
    float rl[4][1900], rlp[4]; uint16_t ri[4];
} V;
static const uint16_t RLEN[4] = {1087, 1327, 1559, 1801};

static void hit(uint32_t p) { sq_hit[p]++; }

static void voices_release(void)             /* PLAY stopped: the sustained voices let go, the tails ring out */
{
    V.bleft = 0;
    V.kgate = 0.0f;
    V.mleft = 0;
}


/* --------------------------------------------------------- physical models --- */
/* The lead and the pad can be played by Felucca's physical models (phys_dsp.c): a bank of resonances (MODAL, bells and
 * bars; stretched or harmonic) or a plucked string (STRING), kept sounding by a bow: random hits at a given level.
 * The settings are Felucca's PHYS parameters (0..127): STRC stretch of the partials, BRIT brightness, DAMP decay,
 * POS strike place, ACC accent, BOW how hard it is bowed (0 = struck once), EXC mixes the exciter in. TONE on the
 * PLAYER screen picks one of four per player (keys, melodist); TONE 0 is the plain synth voice written above. */
enum { QM_MODAL, QM_STRING, QM_NONE };
typedef struct { uint8_t model, strc, brit, damp, pos, acc, bow, exc; float g; } qph_t;   /* g: this sound's level */
static const char *const LEAD_TONE[4] = {"BREATH", "KALIMBA", "MARIMBA", "BOWED"};
static const char *const PAD_TONE[4] = {"SOFT", "BOWED", "DRONE", "METAL"};
static const qph_t LEAD_PH[4] = {
    {QM_NONE, 0, 0, 0, 0, 0, 0, 0, 1.0f},
    {QM_MODAL, 34, 16, 56, 100, 90, 0, 48, 0.30f}, /* Felucca's KALIMBA: struck, dull, wooden */
    {QM_MODAL, 116, 38, 40, 24, 90, 0, 30, 0.9f},  /* Felucca's MARIMBA: a tuned bar, mellow */
    {QM_MODAL, 34, 30, 92, 10, 80, 70, 0, 2.8f},   /* harmonic partials, bowed: a sustained tone */
};
static const qph_t PAD_PH[4] = {
    {QM_NONE, 0, 0, 0, 0, 0, 0, 0, 1.0f},
    {QM_MODAL, 34, 20, 100, 10, 70, 50, 0, 6.5f},  /* harmonic partials, bowed softly */
    {QM_STRING, 56, 12, 110, 20, 60, 70, 0, 6.3f}, /* a bowed string drone */
    {QM_MODAL, 98, 40, 112, 10, 80, 90, 0, 1.2f},  /* Felucca's BOWED METAL, darker: inharmonic, long */
};
static const float PADMIX[4] = {1.0f, 0.45f, 0.35f, 0.35f};   /* how much of the synth pad stays under the model */
static const float QPH_LEAD_G = 25.0f, QPH_PAD_G = 12.5f;     /* the models' output is small: scaled up here */

typedef struct {
    uint8_t model, gate, inited;
    uint32_t f0;                              /* cycles a sample, Q32 */
    float env;
    union { px_modal_t m; px_string_t s; } u;
} qpv_t;
static qpv_t QV[5];                           /* 0 the lead, 1..4 the pad's notes */
static float qb_lead[32], qb_padl[32], qb_padr[32];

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
static void qpv_strike(qpv_t *v)              /* a struck or plucked note: the exciter fires at the next block */
{
    if (v->model == QM_STRING)
        v->u.s.trig = 1;
    else
        v->u.m.trig = 1;
}

/* 32 samples of one voice into out[] (added), scaled by gain */
static void qpv_chunk(qpv_t *v, const qph_t *pr, float *out, float gain)
{
    int32_t y[32], ax[32], strc, brit, damp, pos, exc, bow, acc, g;
    uint32_t i;
    float att = v->gate ? 0.0006f : 0.0004f;
    if (pr->model == QM_NONE || !v->f0) {
        v->env = 0.0f;
        return;
    }
    if (!v->gate && v->env < 0.0005f)
        return;
    if (!v->inited || v->model != pr->model)
        qpv_reset(v, pr->model);   /* (a state never set up has no random seed: the bow would stay silent) */
    strc = pr->strc * 516;
    brit = pr->brit * 516;
    damp = pr->damp * 516;
    pos = pr->pos;
    exc = pr->exc * 258;
    bow = pr->bow * 206;
    acc = pr->acc * 100 * 4 > 65536 ? 65536 : pr->acc * 100 * 4;
    g = pr->model == QM_MODAL ? 28000 : 12000;
    if (pr->model == QM_MODAL) {
        px_modal_blk_t B = {0};
        px_modal_block(&B, &v->u.m, v->f0, strc, brit, damp, acc, pos * 129, v->gate ? bow : 0);
        px_modal_run(&B, &v->u.m, y, ax, 32);
    } else {
        px_string_blk_t B = {0};
        px_string_block(&B, &v->u.s, v->f0, strc, brit, damp, acc, v->gate ? bow : 0, pos * 516);
        px_string_excite(&B, &v->u.s, ax, 32);
        px_string_run(&B, &v->u.s, ax, y, 32);
    }
    for (i = 0; i < 32u; i++) {
        float s = (float)px_m(y[i] + px_m(ax[i], exc, 15), g, 20) * (1.0f / 32768.0f);
        v->env += ((v->gate ? 1.0f : 0.0f) - v->env) * att;
        out[i] += s * v->env * gain * pr->g;
    }
}

/* the four models' next 32 samples: the lead into qb_lead, the pad into qb_padl and qb_padr */
static void phys_chunk(uint32_t lt, uint32_t pt)
{
    static const float PL[4] = {0.8f, 0.45f, 0.8f, 0.45f}, PR[4] = {0.45f, 0.8f, 0.45f, 0.8f};
    uint32_t i, j;
    float tmp[32];
    for (i = 0; i < 32u; i++)
        qb_lead[i] = qb_padl[i] = qb_padr[i] = 0.0f;
    QV[0].gate = V.mleft > 0u;
    qpv_chunk(&QV[0], &LEAD_PH[lt], qb_lead, QPH_LEAD_G);
    for (j = 0; j < 4u; j++) {
        for (i = 0; i < 32u; i++)
            tmp[i] = 0.0f;
        QV[1 + j].gate = V.kgate > 0.5f;
        qpv_chunk(&QV[1 + j], &PAD_PH[pt], tmp, QPH_PAD_G);
        for (i = 0; i < 32u; i++) {
            qb_padl[i] += tmp[i] * PL[j];
            qb_padr[i] += tmp[i] * PR[j];
        }
    }
}

static struct { float acc; uint32_t st, ph; uint8_t was; } sq;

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
            V.kft[i] = V.kfc[i] = midi_hz(48 + key + scale_semis(kd + (int32_t)i * 3));
        V.kft[4] = V.kfc[4] = midi_hz(36 + key + scale_semis(kd));   /* the root again, an octave down: the pad's floor */
        V.kgate = 1.0f;
        for (i = 0; i < 4u; i++)
            QV[1 + i].f0 = hz_q32(V.kft[i]);
        hit(2);
    }
    if (bar == 2u && s == 0u) {              /* one note moves a step */
        V.kft[3] = midi_hz(48 + key + scale_semis(kd + 10));
        QV[4].f0 = hz_q32(V.kft[3]);
        hit(2);
    }
    if (bar == 3u && s == ns - 4u)           /* the chord lets go a beat early, so the next one starts clean */
        V.kgate = 0.0f;
    for (i = 0; MEL_EV[mt][i].bar != 255u; i++) {
        const qev_t *e = &MEL_EV[mt][i];
        if (e->bar == bar && e->step == s) {
            float secs = (float)e->len * 15.0f / tempo;
            V.mf = midi_hz(60 + key + scale_semis(d + e->rel));
            if (V.me < 0.01f)
                V.mfc = V.mf;                /* from silence: no slide */
            QV[0].f0 = hz_q32(V.mf);
            if (LEAD_PH[pval[3][2] & 3].bow == 0u && LEAD_PH[pval[3][2] & 3].model != QM_NONE) {
                if (!QV[0].inited || QV[0].model != LEAD_PH[pval[3][2] & 3].model || QV[0].env < 0.01f)
                    qpv_reset(&QV[0], LEAD_PH[pval[3][2] & 3].model);
                qpv_strike(&QV[0]);          /* a struck tone: it rings, the others are bowed */
            }
            V.mleft = (uint32_t)(secs * QSR);
            V.mage = 0.0f;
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
static const float VGAIN[4] = {1.95f, 1.50f, 1.10f, 0.65f};
static const float VSEND[4] = {0.30f, 0.10f, 0.75f, 0.55f};

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, j, p, lt, pt;
    int32_t note = voice_note;
    float target = note >= 0 ? 0.25f * voice_vel : 0.0f;
    float inc = note >= 0 ? 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f : 0.0f;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;   /* MASTER, read once a block */
    float lv[4], rr = (float)val[S_ROOM][0] / 99.0f, fb = 0.70f + 0.24f * rr, wet = 0.08f + 0.50f * rr;
    float steplen = QSR * 15.0f / (float)val[S_SETUP][2];
    midi_in();
    lt = (uint32_t)pval[3][2] & 3u;
    pt = (uint32_t)pval[2][2] & 3u;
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
        float s, dr = 0.0f, ba = 0.0f, kl = 0.0f, kr = 0.0f, me = 0.0f, tpl, nz, send, wl, wr, outl, outr;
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

        if ((i & 31u) == 0u)
            phys_chunk(lt, pt);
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

        V.kvol += ((V.kgate > 0.5f ? 1.0f : 0.0f) - V.kvol) * (V.kgate > 0.5f ? 0.00015f : 0.0001f);
        if (V.kvol > 0.0005f) {                                  /* keys: soft triangles, a pair per note, then darkened */
            float cut;
            V.klfo += 0.13f / QSR;                               /* a slow swirl: every note drifts in pitch and level on its own */
            if (V.klfo >= 1.0f)
                V.klfo -= 1.0f;
            for (j = 0; j < 5u; j++) {
                float f, w = tri(V.klfo + 0.2f * (float)j), a;
                V.kfc[j] += (V.kft[j] - V.kfc[j]) * 0.0004f;
                f = V.kfc[j] * (1.0f / QSR);
                V.kp[j][0] += f * (0.998f + 0.0012f * w);
                V.kp[j][1] += f * (1.002f - 0.0012f * w);
                a = 0.8f + 0.2f * w;
                if (V.kp[j][0] >= 1.0f) V.kp[j][0] -= 1.0f;
                if (V.kp[j][1] >= 1.0f) V.kp[j][1] -= 1.0f;
                kl += soft(tri(V.kp[j][0])) * a;
                kr += soft(tri(V.kp[j][1])) * a;
            }
            V.knl += (nz - V.knl) * 0.05f;                       /* a little breath of noise, swelling with the swirl */
            kl += V.knl * (0.05f + 0.04f * tri(V.klfo));
            kr -= V.knl * (0.05f + 0.04f * tri(V.klfo + 0.5f));
            cut = 0.11f + 0.05f * tri(V.klfo * 2.0f + 0.3f);     /* and the pad's brightness breathes */
            V.klpl += (kl * 0.21f - V.klpl) * cut;
            V.klpr += (kr * 0.21f - V.klpr) * cut;
            kl = V.klpl * V.kvol * PADMIX[pt];
            kr = V.klpr * V.kvol * PADMIX[pt];
        }
        kl += qb_padl[i & 31u];
        kr += qb_padr[i & 31u];

        if (V.mleft) {                                           /* melodist: breath in, hold, breath out */
            V.mleft--;
            V.me += (1.0f - V.me) * 0.0007f;
        } else {
            V.me -= V.me * 0.0003f;
        }
        if (V.me > 0.001f) {
            float m, vib;
            V.mfc += (V.mf - V.mfc) * 0.015f;                    /* a short slide between notes */
            V.mage += 1.0f;
            V.mvib += 5.2f / QSR;
            if (V.mvib >= 1.0f)
                V.mvib -= 1.0f;
            vib = 1.0f + 0.006f * fm_minf(1.0f, V.mage * (1.0f / 20000.0f)) * tri(V.mvib);   /* vibrato, a few cents, after a moment */
            V.mph += V.mfc * vib * (1.0f / QSR);
            if (V.mph >= 1.0f)
                V.mph -= 1.0f;
            m = fm_sinf(V.mph * TWO_PI) + 0.22f * fm_sinf(V.mph * 2.0f * TWO_PI);
            V.mbr += (nz - V.mbr) * 0.08f;                       /* a touch of air */
            V.mlp += ((m + V.mbr * 0.12f) * V.me - V.mlp) * 0.12f;
            me = V.mlp * 0.8f * (lt == 0u ? 1.0f : 0.0f);
        }
        me += qb_lead[i & 31u];

        outl = dr * lv[0] + ba * lv[1] + kl * lv[2] + me * lv[3] * 0.8f;
        outr = dr * lv[0] + ba * lv[1] + kr * lv[2] + me * lv[3];
        send = dr * lv[0] * VSEND[0] + ba * lv[1] * VSEND[1] + (kl + kr) * 0.5f * lv[2] * VSEND[2] + me * lv[3] * VSEND[3] + tpl * 0.3f;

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
    voice_note = -1;
    voice_level = 0.0f;
    sq_play = 0;
    V.kenv = V.renv = V.henv = V.genv = V.benv = V.kvol = V.me = 0.0f;
    QV[0].gate = QV[1].gate = QV[2].gate = QV[3].gate = QV[4].gate = 0;
    V.bleft = V.mleft = 0;
}
