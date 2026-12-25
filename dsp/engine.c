/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 1 multi-bus DSP engine.
 * Single-precision float32 only (zero double, zero libm, zero 64-bit mul near loads). */
#include "engine.h"
#include "fastmath.h"
#include "plat.h"

#define SR         ENG_SR
#define CH         32u       /* pad voice control chunk: 0.726 ms */
#define NBLK_USE   256u      /* FM-1 hardware I2S block size */
#define NCHK       (NBLK_USE / CH)

/* Four primary BLACKWIRE performance macros */
const macro_t MACROS[4] = {
    { "INTENSITY", "INT", 5, {  14,  38,  64,  92, 118 }, { "STILL", "CALM",  "PULSE",   "SURGE", "ASSAULT" } },
    { "GRIT",      "GRT", 5, {  10,  36,  64,  92, 118 }, { "CLEAN", "WARM",  "EDGE",    "DRIVE", "CRUSH"   } },
    { "MOTION",    "MOT", 5, {  12,  38,  64,  92, 118 }, { "DRIFT", "PULSE", "GROOVE",  "SWARM", "FRENZY"  } },
    { "SPACE",     "SPC", 5, {   8,  34,  62,  92, 118 }, { "DRY",   "ROOM",  "CHAMBER", "HALL",  "VOID"    } },
};

/* Three provisional Phase 1 development/listening-test presets */
const preset_t PRESETS[NPRESETS] = {
    /* 01 SAFEHOUSE: soft atmospheric textures, minimal brushed/deep percussion, warm sub anchor */
    {
        "SAFEHOUSE", STYLE_SAFEHOUSE, BASS_SUB, 780u, 12u, 38u, SC_MINOR,
        0.0f, 0, 0.50f, 0.90f, 0.38f, 220.0f, 3.6f, 0.14f, 0.55f,
        { 26, 14, 24, 96 }
    },
    /* 02 NIGHTSTREETS: moody pads, pulsing clean synth bass, restrained syncopated rhythms */
    {
        "NIGHTSTREETS", STYLE_NIGHTSTREETS, BASS_CLEAN, 1040u, 22u, 41u, SC_DORIAN,
        0.0f, 1, 0.36f, 0.85f, 0.30f, 260.0f, 4.1f, 0.24f, 0.65f,
        { 58, 42, 62, 74 }
    },
    /* 03 KILLZONE: aggressive industrial percussion, distorted industrial bass, dark brass bed */
    {
        "KILLZONE", STYLE_KILLZONE, BASS_IND, 1280u, 8u, 40u, SC_PHRYGIAN,
        7.0f, 1, 0.26f, 0.72f, 0.32f, 310.0f, 4.4f, 0.34f, 0.72f,
        { 104, 98, 86, 42 }
    },
};

/* ---------------- Helpers ---------------- */

static inline float fl_dn(float x) {
    return (x > -1e-15f && x < 1e-15f) ? 0.0f : x;
}

static inline float blep(float t, float dt) {
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float saw_osc(float p, float dt) {
    return 2.0f * p - 1.0f - blep(p, dt);
}

static inline float pulse_osc(float p, float dt, float pw) {
    float q = p + pw;
    if (q >= 1.0f) q -= 1.0f;
    return 0.5f * (saw_osc(p, dt) - saw_osc(q, dt));
}

static inline float k_chk(float sec) {
    if (sec < 0.002f) return 1.0f;
    float x = (float)CH / (sec * SR);
    return x > 0.99f ? 0.99f : 1.0f - fm_expf(-x);
}

static inline uint32_t xorsh(uint32_t *s) {
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

static inline float curve_f(float x, float a, float b, float c) {
    return x < 0.5f ? a + (b - a) * (x * 2.0f) : b + (c - b) * ((x - 0.5f) * 2.0f);
}

/* ---------------- Parameter Block (Seqlock + Block-Rate Glide) ---------------- */

typedef struct {
    int     preset;
    uint8_t style;
    uint8_t bass_mode;
    /* Primary normalized macros 0..1 */
    float   intensity, grit, motion, space;
    float   tone_mul, vib_d;
    int     press_t;
    float   press_a;
    /* Bus mix levels 0..1.5 */
    float   mix_drum, mix_bass, mix_pad, mix_fx;
    /* Derived pad synth params */
    float   o2_semi, o2_lvl, sub, pw;
    uint8_t o2_pulse;
    float   cut_hz, env_oct, res_k, bright;
    float   ka_a, kd_a, kr_a, ka_f, kd_f, kr_f, s_f;
    float   det_c, drift_c, spread, ens, drv;
    /* Derived FX params */
    float   rv_mix, rv_size, rv_decay, rv_damp;
    float   dl_mix, dl_fb;
    uint8_t rv_freeze;
} prm_t;

static prm_t P, T, P_next;
static volatile uint32_t p_seq = 0;
static uint32_t p_took = 0;

/* Clock & harmony config staging (seqlock) */
typedef struct {
    uint16_t bpm_x10;
    uint8_t  swing_pct;
    uint32_t seed;
    uint8_t  root_midi;
    uint8_t  scale;
} clk_cfg_t;

static clk_cfg_t C_next;
static volatile uint32_t c_seq = 0;
static uint32_t c_took = 0;

/* ---------------- Pad Poly Voices (6 dedicated voices) ---------------- */

typedef struct {
    int      id;
    uint8_t  on, rel, sa, sf, kill, steal, c_ok;
    uint32_t age, born;
    float    pitch, pt, kg, vel;
    float    p1, p2, ps;
    float    ea, ea_prev, ef;
    float    a1, b1, a2, b2;
    float    drift, drift_to, vib_e;
    float    press, ptarget;
    float    c_prev[6], vg_prev;
    int      pend_id;
    float    pend_pitch, pend_vel, pend_from, pend_kg;
    uint32_t rng;
} pad_voice_t;

static pad_voice_t V[ENG_NV];
static uint32_t born_seq = 0;
static uint32_t g_notes = 0;

static const float PANS[ENG_NV] = { -0.85f, 0.85f, -0.45f, 0.45f, -0.20f, 0.20f };

/* ---------------- Lock-Free Event Queue (Main -> Audio ISR) ---------------- */

enum {
    EV_ON = 1, EV_OFF, EV_MOVE, EV_PRESS, EV_ALL_OFF, EV_PANIC,
    EV_TRANS, EV_QCMD, EV_FILL
};

typedef struct {
    uint8_t  t;
    uint8_t  a8, b8;
    int      id, old_id;
    float    a, b, c;
} ev_t;

#define QN 64u
static ev_t Q[QN];
static volatile uint32_t q_r = 0, q_w = 0;

static ev_t *ev_push(void) {
    uint32_t w = q_w;
    if ((uint32_t)(w - q_r) >= QN) return 0;
    return &Q[w & (QN - 1u)];
}

static void ev_commit(void) {
    plat_cpu2_sync();
    q_w = q_w + 1u;
}

/* ---------------- Compact `.pool` FX Buffers (Reclaimed SRAM!) ---------------- */

#define ENS_N      1024u     /* 23.2 ms float ring (4,096 B) */
#define DL_N       16384u    /* 0.3715 s power-of-2 ring per channel (65,536 B total) */
#define DL_MASK    (DL_N - 1u)
#define RV_POOL    28000u    /* 56,000 B int16 Q3.12 8-line FDN reverb */
#define AP_TOTAL   905u      /* 3,620 B float 4-stage Schroeder diffusion */

static float   PLAT_POOL ens_buf[ENS_N];
static int16_t PLAT_POOL dl_l[DL_N];
static int16_t PLAT_POOL dl_r[DL_N];
static int16_t PLAT_POOL rv_mem[RV_POOL];
static float   PLAT_POOL ap_buf[AP_TOTAL];

static const uint16_t AP_LEN[4]  = { 142u, 107u, 379u, 277u };
static const uint16_t RV_BASE[8] = { 1031u, 1187u, 1361u, 1543u, 1733u, 1931u, 2141u, 2371u };

/* Single-block & dual-buffer audio buses in `.bss` */
static float pad_l[2][NBLK_USE];
static float pad_r[2][NBLK_USE];
static float drum_l[NBLK_USE], drum_r[NBLK_USE];
static float bass_l[NBLK_USE], bass_r[NBLK_USE];
static float send_l[NBLK_USE], send_r[NBLK_USE];
static float blk_lfo[NCHK], blk_wow[NCHK];

/* Engines */
static bw_clock_t  CLK;
static bw_drums_t  DRM;
static bw_bass_t   BAS;
static bw_rhythm_t RHY;

/* Master FX, Limiter, Overload & Pad Bed state */
typedef struct {
    uint32_t ens_w;
    float    ens_p1, ens_p2;
    uint32_t dl_w;
    uint32_t dl_tap_l, dl_tap_r;
    float    dl_lpl, dl_lpr;

    uint16_t ap_i[4];
    uint16_t rv_off[8], rv_cap[8], rv_w[8];
    float    rv_len[8], rv_lp[8], rv_g[8];
    float    rv_mod, rv_dcl, rv_dcr;

    float    lfo, wow1, wow2;
    float    lim_env, gr_min, level, pad_level;
    float    gain_s, duck;
    uint8_t  duck_on;

    /* CPU2 pipeline + graceful degradation */
    uint8_t  vb_w, vb_full;
    uint8_t  degrade;
    uint16_t clean_blocks;
    uint32_t cur_n;

    /* Generative background pad chord state (IDs 900..902) */
    uint8_t  bed_active;
    uint8_t  bed_notes[3];
    uint8_t  bed_count;
} fx_t;

static fx_t E;

/* ---------------- Parameter Derivation ---------------- */

static void compute_params(prm_t *p, int pi, const uint8_t m[4], float tone, float vib, int press, float pamt,
                           float mix_drum, float mix_bass, float mix_pad, float mix_fx) {
    if (pi < 0 || pi >= NPRESETS) pi = 0;
    const preset_t *pr = &PRESETS[pi];

    float inten = (float)m[0] * (1.0f / 127.0f);
    float grit  = (float)m[1] * (1.0f / 127.0f);
    float mot   = (float)m[2] * (1.0f / 127.0f);
    float spc   = (float)m[3] * (1.0f / 127.0f);

    p->preset    = pi;
    p->style     = pr->style;
    p->bass_mode = pr->bass_mode;
    p->intensity = inten;
    p->grit      = grit;
    p->motion    = mot;
    p->space     = spc;
    p->tone_mul  = fm_exp2f(fm_clampf(tone, -1.0f, 1.0f) * 1.4f);
    p->vib_d     = fm_clampf(vib, 0.0f, 1.0f) * 0.42f;
    p->press_t   = (press >= 0 && press < NPRESS) ? press : PRESS_OFF;
    p->press_a   = fm_clampf(pamt, 0.0f, 1.0f);
    p->mix_drum  = fm_clampf(mix_drum, 0.0f, 1.4f);
    p->mix_bass  = fm_clampf(mix_bass, 0.0f, 1.4f);
    p->mix_pad   = fm_clampf(mix_pad,  0.0f, 1.4f);
    p->mix_fx    = fm_clampf(mix_fx,   0.0f, 1.4f);

    p->o2_semi   = pr->o2_semi;
    p->o2_pulse  = pr->o2_pulse;
    p->pw        = pr->pw;
    p->o2_lvl    = pr->o2_lvl;
    p->sub       = pr->sub;
    /* INTENSITY opens pad cutoff & quickens response; SPACE lengthens pad swell/release */
    p->cut_hz    = pr->cut_hz * (0.75f + 0.95f * inten);
    p->env_oct   = pr->env_oct * (0.75f + 0.50f * inten);
    p->res_k     = 2.0f - 1.85f * fm_clampf(pr->res + 0.25f * grit, 0.0f, 0.88f);
    p->bright    = pr->bright;

    float atk_a = curve_f(spc, 0.015f, 0.14f, 0.65f) * (1.15f - 0.55f * inten);
    float rel_a = curve_f(spc, 0.25f,  1.20f, 3.20f);
    float atk_f = curve_f(spc, 0.03f,  0.22f, 0.90f) * (1.15f - 0.50f * inten);
    p->ka_a = k_chk(atk_a);
    p->kd_a = k_chk(1.2f);
    p->kr_a = k_chk(rel_a);
    p->ka_f = k_chk(atk_f);
    p->kd_f = k_chk(0.95f);
    p->kr_f = k_chk(rel_a * 0.85f);
    p->s_f  = 0.35f + 0.40f * inten;

    /* GRIT & MOTION shape pad detune, drift, ensemble width, and drive */
    p->det_c   = 3.0f + 16.0f * grit + 6.0f * mot;
    p->drift_c = 1.5f + 8.0f * mot + 6.0f * grit;
    p->spread  = 0.45f + 0.50f * spc;
    p->ens     = 0.18f + 0.45f * mot + 0.20f * spc;
    p->drv     = 1.0f + 2.2f * grit * grit;

    /* SPACE controls tempo-synced ping-pong delay + 8-line FDN reverb */
    p->dl_mix   = curve_f(spc, 0.0f, 0.22f, 0.42f) * (0.6f + 0.4f * mot);
    p->dl_fb    = curve_f(spc, 0.12f, 0.38f, 0.62f);
    p->rv_mix   = curve_f(spc, 0.05f, 0.42f, 0.78f);
    p->rv_size  = curve_f(spc, 0.52f, 1.05f, 1.55f);
    p->rv_decay = curve_f(spc, 0.8f,  4.2f,  16.0f);
    p->rv_damp  = curve_f(spc, 0.22f, 0.44f, 0.66f);
    p->rv_freeze = 0;
}

static void params_take(void) {
    uint32_t s = p_seq;
    if (s == p_took || (s & 1u)) return;
    prm_t tmp = P_next;
    plat_cpu2_sync();
    if (p_seq == s) {
        T = tmp;
        p_took = s;
    }
}

static void params_glide(void) {
    const float k = 0.16f; /* ~35 ms block-rate smoothing */
    P.preset    = T.preset;
    P.style     = T.style;
    P.bass_mode = T.bass_mode;
    P.o2_pulse  = T.o2_pulse;
    P.press_t   = T.press_t;
    P.rv_freeze = T.rv_freeze;
#define GL(f) P.f += (T.f - P.f) * k
    GL(intensity); GL(grit); GL(motion); GL(space);
    GL(tone_mul); GL(vib_d); GL(press_a);
    GL(mix_drum); GL(mix_bass); GL(mix_pad); GL(mix_fx);
    GL(o2_semi); GL(o2_lvl); GL(sub); GL(pw);
    GL(cut_hz); GL(env_oct); GL(res_k); GL(bright);
    GL(ka_a); GL(kd_a); GL(kr_a); GL(ka_f); GL(kd_f); GL(kr_f); GL(s_f);
    GL(det_c); GL(drift_c); GL(spread); GL(ens); GL(drv);
    GL(rv_mix); GL(rv_size); GL(rv_decay); GL(rv_damp);
    GL(dl_mix); GL(dl_fb);
#undef GL
}

static void clock_cfg_take(void) {
    uint32_t s = c_seq;
    if (s == c_took || (s & 1u)) return;
    clk_cfg_t tmp = C_next;
    plat_cpu2_sync();
    if (c_seq == s) {
        bw_clock_set_bpm(&CLK, tmp.bpm_x10);
        bw_clock_set_swing(&CLK, tmp.swing_pct);
        bw_clock_set_seed(&CLK, tmp.seed);
        RHY.root_midi = tmp.root_midi;
        RHY.scale = tmp.scale < BW_NSCALES ? tmp.scale : SC_MINOR;
        c_took = s;
    }
}

/* ---------------- Pad Voice Allocation & Rendering ---------------- */

static inline int max_pad_voices(void) {
    if (E.degrade >= 3) return 2;
    if (E.degrade == 2) return 3;
    if (E.degrade == 1) return 4;
    return ENG_NV;
}

static void v_fresh(pad_voice_t *v) {
    v->p1 = (float)(xorsh(&v->rng) & 1023u) * (1.0f / 1024.0f);
    v->p2 = (float)(xorsh(&v->rng) & 1023u) * (1.0f / 1024.0f);
    v->ps = (float)(xorsh(&v->rng) & 1023u) * (1.0f / 1024.0f);
    v->ea = v->ea_prev = v->ef = 0.0f;
    v->a1 = v->b1 = v->a2 = v->b2 = 0.0f;
    v->c_ok = 0;
    v->drift = v->drift_to = 0.0f;
}

static void v_begin(pad_voice_t *v, int id, float pitch, float vel, float from, float kg) {
    v->id = id;
    v->on = 1;
    v->rel = v->kill = v->steal = 0;
    v->sa = v->sf = 0;
    v->age = 0;
    v->born = ++born_seq;
    v->pt = pitch;
    v->pitch = kg > 0.0f ? from : pitch;
    v->kg = kg;
    v->vel = fm_clampf(vel, 0.05f, 1.0f);
    v->vib_e = 0.0f;
    v->press = v->ptarget = 0.0f;
    g_notes++;
}

static void pad_start(int id, float pitch, float vel, float from, float kg) {
    int cap = max_pad_voices();
    /* Retrigger same id in place */
    for (int i = 0; i < ENG_NV; i++) {
        if (V[i].on && !V[i].steal && V[i].id == id) {
            v_begin(&V[i], id, pitch, vel, from, kg);
            return;
        }
    }
    /* Free slot within current degradation cap */
    for (int i = 0; i < cap; i++) {
        if (!V[i].on) {
            v_fresh(&V[i]);
            v_begin(&V[i], id, pitch, vel, from, kg);
            return;
        }
    }
    /* Steal quietest releasing voice, else oldest active voice */
    int pick = -1;
    float lo = 1e9f;
    for (int i = 0; i < cap; i++) {
        if (V[i].on && V[i].rel && V[i].ea < lo) { lo = V[i].ea; pick = i; }
    }
    if (pick < 0) {
        uint32_t old = 0xFFFFFFFFu;
        for (int i = 0; i < cap; i++) {
            if (V[i].on && V[i].born < old) { old = V[i].born; pick = i; }
        }
    }
    if (pick < 0) pick = 0;
    pad_voice_t *v = &V[pick];
    if (v->ea < 0.003f) {
        v_fresh(v);
        v_begin(v, id, pitch, vel, from, kg);
    } else {
        v->steal = 1;
        v->rel = 1;
        v->pend_id = id;
        v->pend_pitch = pitch;
        v->pend_vel = vel;
        v->pend_from = from;
        v->pend_kg = kg;
    }
}

static void pad_off(int id) {
    for (int i = 0; i < ENG_NV; i++) {
        if (V[i].on && V[i].id == id) V[i].rel = 1;
        else if (V[i].on && V[i].steal && V[i].pend_id == id) {
            V[i].steal = 0;
            V[i].kill = 1;
        }
    }
}

static void pad_bed_release(void) {
    if (!E.bed_active) return;
    for (int i = 0; i < 3; i++) pad_off(900 + i);
    E.bed_active = 0;
    E.bed_count = 0;
}

/* Slow, dark generative atmospheric pad bed that breathes on bar boundaries so SAFEHOUSE
 * and NIGHTSTREETS have rich textures immediately on PLAY, leaving 3..4 voices free for live keys. */
static void pad_bed_on_bar(uint32_t bar) {
    if (E.degrade >= 3) { pad_bed_release(); return; }
    uint8_t pbar = (uint8_t)(bar & 7u);
    /* Update chord on bar 0, 2, 4, 6 (every 2 bars) */
    if ((pbar & 1u) != 0u && E.bed_active) return;

    int base_deg = 0;
    if (RHY.style == STYLE_SAFEHOUSE) {
        static const int8_t D[4] = { 0, -2, 0, 3 };
        base_deg = D[(pbar >> 1) & 3u];
    } else if (RHY.style == STYLE_NIGHTSTREETS) {
        static const int8_t D[4] = { 0, 3, 0, 4 };
        base_deg = D[(pbar >> 1) & 3u];
    } else {
        /* KILLZONE: dark tense drone only when SPACE is raised */
        if (P.space < 0.20f) { pad_bed_release(); return; }
        static const int8_t D[4] = { 0, 0, 5, 1 };
        base_deg = D[(pbar >> 1) & 3u];
    }

    int root = (int)RHY.root_midi + 12; /* one octave above bass */
    int n0 = bw_scale_note((uint8_t)root, RHY.scale, base_deg);
    int n1 = bw_scale_note((uint8_t)root, RHY.scale, base_deg + 4); /* fifth */
    int n2 = bw_scale_note((uint8_t)root, RHY.scale, base_deg + ((RHY.style == STYLE_SAFEHOUSE) ? 2 : 6)); /* 3rd or 7th */

    int want = (RHY.style == STYLE_KILLZONE || E.degrade >= 2) ? 2 : 3;
    float vel = (RHY.style == STYLE_SAFEHOUSE) ? (0.48f + 0.25f * P.space)
              : (RHY.style == STYLE_NIGHTSTREETS) ? (0.38f + 0.22f * P.space)
              : (0.28f + 0.22f * P.space);

    int notes[3] = { n0, n1, n2 };
    for (int i = 0; i < 3; i++) {
        if (i < want) {
            if (E.bed_active && i < E.bed_count) {
                /* Smoothly voice-lead existing pad bed voice */
                int found = 0;
                for (int j = 0; j < ENG_NV; j++) {
                    if (V[j].on && !V[j].steal && V[j].id == 900 + i) {
                        V[j].pt = (float)notes[i];
                        V[j].kg = k_chk(0.35f);
                        V[j].vel = vel;
                        V[j].rel = 0;
                        found = 1;
                        break;
                    }
                }
                if (!found) pad_start(900 + i, (float)notes[i], vel, (float)notes[i], 0.0f);
            } else {
                pad_start(900 + i, (float)notes[i], vel, (float)notes[i], 0.0f);
            }
            E.bed_notes[i] = (uint8_t)notes[i];
        } else {
            pad_off(900 + i);
        }
    }
    E.bed_active = 1;
    E.bed_count = (uint8_t)want;
}

static void pad_voice_chunk(pad_voice_t *v, int vi, float *L, float *R, uint32_t m, float lfo, float wow) {
    /* Amp envelope */
    float ea0 = v->ea;
    if (v->steal) {
        v->ea *= 0.65f;
    } else if (v->kill) {
        v->ea *= 0.88f;
    } else if (v->rel) {
        v->ea += (0.0f - v->ea) * P.kr_a;
    } else if (v->sa == 0) {
        v->ea += (1.3f - v->ea) * P.ka_a;
        if (v->ea >= 1.0f) { v->ea = 1.0f; v->sa = 1; }
    } else {
        v->ea += (0.88f - v->ea) * P.kd_a;
    }

    /* Filter envelope */
    if (v->rel || v->steal) {
        v->ef += (0.0f - v->ef) * P.kr_f;
    } else if (v->sf == 0) {
        v->ef += (1.3f - v->ef) * P.ka_f;
        if (v->ef >= 1.0f) { v->ef = 1.0f; v->sf = 1; }
    } else {
        v->ef += (P.s_f - v->ef) * P.kd_f;
    }

    /* Drift, delayed vibrato, pressure, glide */
    if ((xorsh(&v->rng) & 1023u) < 2u) {
        v->drift_to = ((float)(int32_t)xorsh(&v->rng) * (1.0f / 2147483648.0f)) * P.drift_c;
    }
    v->drift += (v->drift_to - v->drift) * 0.004f;
    v->age++;
    if (v->age > 500u && !v->rel) {
        v->vib_e += 0.001f;
        if (v->vib_e > 1.0f) v->vib_e = 1.0f;
    }
    v->press += (v->ptarget - v->press) * 0.05f;
    if (v->kg > 0.0f) {
        float d = v->pt - v->pitch;
        if (fm_fabsf(d) < 0.001f) { v->pitch = v->pt; v->kg = 0.0f; }
        else v->pitch += d * v->kg;
    }

    float pr = v->press * P.press_a;
    float p_oct = 0.0f, p_amp = 1.0f, p_det = 0.0f, p_drv = 0.0f, p_vib = 0.0f;
    if (pr > 0.001f) {
        if (P.press_t == PRESS_FILTER) p_oct = pr * 2.5f;
        else if (P.press_t == PRESS_SWELL) { p_oct = pr * 1.4f; p_amp = 1.0f + pr * 0.45f; }
        else if (P.press_t == PRESS_POWER) { p_oct = pr * 2.0f; p_amp = 1.0f + pr * 0.35f; p_det = pr * 12.0f; p_drv = pr * 1.4f; }
        else if (P.press_t == PRESS_VIBRATO) p_vib = pr * 0.35f;
    }

    float cents = v->drift + wow + lfo * (P.vib_d * v->vib_e + p_vib);
    float semi = v->pitch + cents * 0.01f;
    float f1 = 440.0f * fm_exp2f((semi - 69.0f - (P.det_c + p_det) * 0.005f) * (1.0f / 12.0f));
    float f2 = 440.0f * fm_exp2f((semi - 69.0f + P.o2_semi + (P.det_c + p_det) * 0.005f) * (1.0f / 12.0f));
    float i1 = fm_clampf(f1 / SR, 0.0002f, 0.45f);
    float i2 = fm_clampf(f2 / SR, 0.0002f, 0.45f);
    float is = 0.5f * i1;

    float fc = P.cut_hz * P.tone_mul * fm_exp2f((v->pitch - 60.0f) * (0.45f / 12.0f))
             * fm_exp2f(P.env_oct * v->ef * (1.0f - P.bright + P.bright * v->vel) + p_oct);
    fc = fm_clampf(fc, 35.0f, 13000.0f);
    float g = fm_tanf(3.14159265f * fc / SR);
    float a1a = 1.0f / (1.0f + g * (g + 1.41f)), a2a = g * a1a, a3a = g * a2a;
    float a1b = 1.0f / (1.0f + g * (g + P.res_k)), a2b = g * a1b, a3b = g * a2b;

    float inv_m = 1.0f / (float)m;
    float dea = (v->ea - ea0) * inv_m;
    float vg1 = (0.34f + 0.66f * v->vel) * p_amp * 0.24f;
    float c_now[6] = { a1a, a2a, a3a, a1b, a2b, a3b };
    if (!v->c_ok) {
        for (int k = 0; k < 6; k++) v->c_prev[k] = c_now[k];
        v->vg_prev = vg1;
        v->c_ok = 1;
    }
    float dc[6];
    for (int k = 0; k < 6; k++) dc[k] = (c_now[k] - v->c_prev[k]) * inv_m;
    float dvg = (vg1 - v->vg_prev) * inv_m;

    float ca1a = v->c_prev[0], ca2a = v->c_prev[1], ca3a = v->c_prev[2];
    float ca1b = v->c_prev[3], ca2b = v->c_prev[4], ca3b = v->c_prev[5];
    float vg = v->vg_prev;
    float ea = ea0;
    float drv = P.drv + p_drv;
    float pan = PANS[vi] * P.spread;
    float pl = 0.7071f * (1.0f - 0.5f * pan);
    float pr_g = 0.7071f * (1.0f + 0.5f * pan);

    float p1 = v->p1, p2 = v->p2, ps = v->ps;
    float sa1 = v->a1, sb1 = v->b1, sa2 = v->a2, sb2 = v->b2;

    for (uint32_t j = 0; j < m; j++) {
        p1 += i1; if (p1 >= 1.0f) p1 -= 1.0f;
        p2 += i2; if (p2 >= 1.0f) p2 -= 1.0f;
        ps += is; if (ps >= 1.0f) ps -= 1.0f;

        float o1 = saw_osc(p1, i1);
        float o2 = P.o2_pulse ? pulse_osc(p2, i2, P.pw) : saw_osc(p2, i2);
        float q = ps < 0.5f ? ps : ps - 0.5f;
        float sub = 16.0f * q * (0.5f - q);
        if (ps >= 0.5f) sub = -sub;

        float x = o1 + P.o2_lvl * o2 + P.sub * sub;

        ca1a += dc[0]; ca2a += dc[1]; ca3a += dc[2];
        ca1b += dc[3]; ca2b += dc[4]; ca3b += dc[5];
        ea += dea; vg += dvg;

        float v3 = x - sb1;
        float v1 = ca1a * sa1 + ca2a * v3;
        float v2 = sb1 + ca2a * sa1 + ca3a * v3;
        sa1 = 2.0f * v1 - sa1; sb1 = 2.0f * v2 - sb1;

        v3 = v2 - sb2;
        v1 = ca1b * sa2 + ca2b * v3;
        v2 = sb2 + ca2b * sa2 + ca3b * v3;
        sa2 = 2.0f * v1 - sa2; sb2 = 2.0f * v2 - sb2;

        float y = v2;
        if (drv > 1.05f) y = fm_tanhf(y * drv) / (1.0f + (drv - 1.0f) * 0.55f);
        y *= ea * vg;
        L[j] += y * pl;
        R[j] += y * pr_g;
    }

    v->p1 = p1; v->p2 = p2; v->ps = ps;
    v->a1 = fl_dn(sa1); v->b1 = fl_dn(sb1);
    v->a2 = fl_dn(sa2); v->b2 = fl_dn(sb2);
    for (int k = 0; k < 6; k++) v->c_prev[k] = c_now[k];
    v->vg_prev = vg1;

    if (v->steal && v->ea < 0.003f) {
        int pid = v->pend_id;
        float pp = v->pend_pitch, pv = v->pend_vel, pf = v->pend_from, pk = v->pend_kg;
        v_fresh(v);
        v_begin(v, pid, pp, pv, pf, pk);
    } else if ((v->rel || v->kill) && v->ea < 0.0006f) {
        v->on = 0;
        v->ea = 0.0f;
    }
}

static void pad_voices_render(uint32_t buf_idx) {
    float *L = pad_l[buf_idx];
    float *R = pad_r[buf_idx];
    uint32_t n = E.cur_n;
    for (uint32_t i = 0; i < n; i++) { L[i] = 0.0f; R[i] = 0.0f; }
    for (uint32_t c = 0; c * CH < n; c++) {
        uint32_t off = c * CH;
        uint32_t m = n - off;
        if (m > CH) m = CH;
        float lfo = blk_lfo[c], wow = blk_wow[c];
        for (int i = 0; i < ENG_NV; i++) {
            if (V[i].on) pad_voice_chunk(&V[i], i, L + off, R + off, m, lfo, wow);
        }
    }
}

/* ---------------- Compact Reverb & Delay Helpers ---------------- */

static inline int16_t rv_q16(float x) {
    float ax = fm_fabsf(x);
    if (ax > 4.0f) {
        float y = 4.0f + 4.0f * fm_tanhf((ax - 4.0f) * 0.25f);
        x = x < 0.0f ? -y : y;
    }
    int32_t s = (int32_t)(x * 4096.0f);
    if (s > 32767) s = 32767;
    else if (s < -32768) s = -32768;
    return (int16_t)s;
}

static inline int16_t dl_q16(float x) {
    float s = fm_tanhf(x * 0.9f) * 18200.0f;
    int32_t v = (int32_t)s;
    if (v > 32767) v = 32767;
    else if (v < -32768) v = -32768;
    return (int16_t)v;
}

static void init_reverb_layout(void) {
    uint32_t off = 0;
    for (int i = 0; i < 8; i++) {
        uint32_t cap = (uint32_t)((float)RV_BASE[i] * 1.68f) + 16u;
        if (off + cap > RV_POOL) cap = RV_POOL - off;
        E.rv_off[i] = (uint16_t)off;
        E.rv_cap[i] = (uint16_t)cap;
        E.rv_w[i] = 0;
        E.rv_len[i] = (float)RV_BASE[i];
        E.rv_lp[i] = 0.0f;
        E.rv_g[i] = 0.8f;
        off += cap;
    }
    for (uint32_t i = 0; i < RV_POOL; i++) rv_mem[i] = 0;
    for (uint32_t i = 0; i < AP_TOTAL; i++) ap_buf[i] = 0.0f;
    for (uint32_t i = 0; i < ENS_N; i++) ens_buf[i] = 0.0f;
    for (uint32_t i = 0; i < DL_N; i++) { dl_l[i] = 0; dl_r[i] = 0; }
}

/* ---------------- Event Drain ---------------- */

static void apply_preset_now(int pi) {
    if (pi < 0 || pi >= NPRESETS) return;
    const preset_t *pr = &PRESETS[pi];
    bw_rhythm_set_style(&RHY, pr->style, pr->root_midi, pr->scale);
    bw_clock_set_bpm(&CLK, pr->bpm_x10);
    bw_clock_set_swing(&CLK, pr->swing_pct);
    P.preset = T.preset = pi;
    P.style = T.style = pr->style;
    P.bass_mode = T.bass_mode = pr->bass_mode;
}

static void drain_events(void) {
    while (q_r != q_w) {
        ev_t e = Q[q_r & (QN - 1u)];
        plat_cpu2_sync();
        q_r = q_r + 1u;
        switch (e.t) {
        case EV_ON:
            pad_start(e.id, e.a, e.b, e.c, e.old_id > 0 ? k_chk((float)e.old_id * 0.001f) : 0.0f);
            break;
        case EV_OFF:
            pad_off(e.id);
            break;
        case EV_MOVE: {
            int found = 0;
            for (int i = 0; i < ENG_NV; i++) {
                if (V[i].on && !V[i].steal && V[i].id == e.old_id) {
                    V[i].id = e.id;
                    V[i].pt = e.a;
                    V[i].vel = fm_clampf(e.b, 0.05f, 1.0f);
                    V[i].kg = e.c > 0.001f ? k_chk(e.c) : 0.0f;
                    V[i].rel = 0;
                    if (e.a8) { V[i].sa = V[i].sf = 0; }
                    found = 1;
                    break;
                }
            }
            if (!found) pad_start(e.id, e.a, e.b, e.a, 0.0f);
            break;
        }
        case EV_PRESS:
            for (int i = 0; i < ENG_NV; i++) {
                if (V[i].on && V[i].id == e.id) V[i].ptarget = fm_clampf(e.a, 0.0f, 1.0f);
            }
            break;
        case EV_ALL_OFF:
            for (int i = 0; i < ENG_NV; i++) {
                if (V[i].on) { V[i].rel = 1; V[i].steal = 0; }
            }
            bw_bass_release(&BAS);
            break;
        case EV_PANIC:
            for (int i = 0; i < ENG_NV; i++) { V[i].on = 0; V[i].ea = 0.0f; }
            bw_drums_panic(&DRM);
            bw_bass_panic(&BAS);
            bw_clock_stop(&CLK);
            E.bed_active = 0;
            break;
        case EV_TRANS:
            if (e.a8) {
                bw_clock_start(&CLK);
            } else {
                bw_clock_stop(&CLK);
                bw_bass_release(&BAS);
                pad_bed_release();
            }
            break;
        case EV_QCMD:
            bw_clock_queue_cmd(&CLK, e.a8, e.b8, (int16_t)e.id);
            break;
        case EV_FILL:
            bw_rhythm_trigger_fill(&RHY);
            break;
        }
    }
}

/* ---------------- Public API ---------------- */

void eng_init(void) {
    for (int i = 0; i < ENG_NV; i++) {
        V[i].on = 0;
        V[i].rng = 0x13579BDFu + (uint32_t)i * 0x9E3779B9u;
    }
    for (uint32_t i = 0; i < NBLK_USE; i++) {
        pad_l[0][i] = pad_r[0][i] = pad_l[1][i] = pad_r[1][i] = 0.0f;
    }
    E.ens_w = 0; E.ens_p1 = 0.0f; E.ens_p2 = 0.0f;
    E.dl_w = 0; E.dl_tap_l = 8000u; E.dl_tap_r = 12000u;
    E.dl_lpl = E.dl_lpr = 0.0f;
    for (int i = 0; i < 4; i++) E.ap_i[i] = 0;
    E.rv_mod = E.rv_dcl = E.rv_dcr = 0.0f;
    E.lfo = E.wow1 = E.wow2 = 0.0f;
    E.lim_env = 0.0f; E.gr_min = 1.0f; E.level = 0.0f; E.pad_level = 0.0f;
    E.gain_s = 0.0f; E.duck = 1.0f; E.duck_on = 0;
    E.vb_w = 0; E.vb_full = 0; E.degrade = 0; E.clean_blocks = 0; E.cur_n = NBLK_USE;
    E.bed_active = 0; E.bed_count = 0;

    init_reverb_layout();

    const preset_t *p0 = &PRESETS[0];
    bw_clock_init(&CLK, p0->bpm_x10, p0->swing_pct, 0xB1AC0001u);
    bw_drums_init(&DRM, 0xD40A0001u);
    bw_bass_init(&BAS);
    bw_rhythm_init(&RHY, p0->style, p0->root_midi, p0->scale);

    compute_params(&P, 0, p0->m, 0.0f, 0.15f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f);
    T = P;
    P_next = P;
    p_seq = p_took = 0;
    C_next.bpm_x10 = p0->bpm_x10;
    C_next.swing_pct = p0->swing_pct;
    C_next.seed = 0xB1AC0001u;
    C_next.root_midi = p0->root_midi;
    C_next.scale = p0->scale;
    c_seq = c_took = 0;
    q_r = q_w = 0;
    g_notes = 0;
    born_seq = 0;
}

void eng_sound(int preset, const uint8_t m[4], float tone, float vib, int press, float pamt,
               float mix_drum, float mix_bass, float mix_pad, float mix_fx) {
    prm_t tmp;
    compute_params(&tmp, preset, m, tone, vib, press, pamt, mix_drum, mix_bass, mix_pad, mix_fx);
    p_seq = p_seq + 1u;
    plat_cpu2_sync();
    P_next = tmp;
    plat_cpu2_sync();
    p_seq = p_seq + 1u;
}

void eng_clock_cfg(uint16_t bpm_x10, uint8_t swing_pct, uint32_t seed, uint8_t root_midi, uint8_t scale) {
    clk_cfg_t tmp;
    tmp.bpm_x10 = bpm_x10;
    tmp.swing_pct = swing_pct;
    tmp.seed = seed;
    tmp.root_midi = root_midi;
    tmp.scale = scale;
    c_seq = c_seq + 1u;
    plat_cpu2_sync();
    C_next = tmp;
    plat_cpu2_sync();
    c_seq = c_seq + 1u;
}

void eng_transport(int run) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_TRANS;
    e->a8 = (uint8_t)(run ? 1u : 0u);
    ev_commit();
}

void eng_queue_cmd(uint8_t q_mode, uint8_t cmd_type, int16_t arg) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_QCMD;
    e->a8 = q_mode;
    e->b8 = cmd_type;
    e->id = (int)arg;
    ev_commit();
}

void eng_trigger_fill(void) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_FILL;
    ev_commit();
}

void eng_note_on(int id, float pitch, float vel) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_ON; e->id = id; e->old_id = 0; e->a = pitch; e->b = vel; e->c = pitch;
    ev_commit();
}

void eng_note_glide(int id, float pitch, float vel, float from, float glide_s) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_ON; e->id = id; e->old_id = (int)(glide_s * 1000.0f); e->a = pitch; e->b = vel; e->c = from;
    ev_commit();
}

void eng_note_move(int old_id, int id, float pitch, float vel, float glide_s, int retrig) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_MOVE; e->old_id = old_id; e->id = id; e->a = pitch; e->b = vel; e->c = glide_s; e->a8 = (uint8_t)(retrig ? 1 : 0);
    ev_commit();
}

void eng_note_off(int id) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_OFF; e->id = id;
    ev_commit();
}

void eng_press(int id, float p) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_PRESS; e->id = id; e->a = p;
    ev_commit();
}

void eng_all_off(void) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_ALL_OFF;
    ev_commit();
}

void eng_panic(void) {
    ev_t *e = ev_push();
    if (!e) return;
    e->t = EV_PANIC;
    ev_commit();
}

void eng_shed(void) {
    if (E.degrade < 3u) E.degrade++;
    E.clean_blocks = 0;
    /* Shed the quietest pad voice (never drops kick/bass groove) */
    int pick = -1;
    float lo = 1e9f;
    for (int i = 0; i < ENG_NV; i++) {
        if (V[i].on && !V[i].kill) {
            float sc = V[i].ea * (V[i].rel ? 0.25f : 1.0f);
            if (sc < lo) { lo = sc; pick = i; }
        }
    }
    if (pick >= 0) { V[pick].kill = 1; V[pick].rel = 1; }
}

void eng_duck(int on) { E.duck_on = (uint8_t)(on ? 1u : 0u); }
int  eng_ducked(void) { return E.duck < 0.002f; }

int eng_voices(void) {
    int n = 0;
    for (int i = 0; i < ENG_NV; i++) if (V[i].on) n++;
    return n;
}

float eng_level(void) { return E.level; }
float eng_limit(void) { float g = E.gr_min; E.gr_min = 1.0f; return g; }
uint32_t eng_notes(void) { return g_notes; }

void eng_get_status(eng_status_t *out) {
    out->running        = CLK.running;
    out->bpm_x10        = CLK.bpm_x10;
    out->swing_pct      = CLK.swing_pct;
    out->bar            = CLK.bar;
    out->beat           = CLK.beat;
    out->step16         = CLK.step16;
    out->phrase_bar     = RHY.phrase_bar;
    out->in_fill        = RHY.in_fill;
    out->degrade        = E.degrade;
    out->pad_voices     = (uint8_t)eng_voices();
    out->last_bass_note = RHY.last_bass_note;
    out->step_drum_mask = RHY.step_drum_mask;
    out->step_bass_mask = RHY.step_bass_mask;
    out->seed           = CLK.seed;
    out->drum_hits      = DRM.hits;
    out->bass_notes     = BAS.notes;
    out->fills_played   = RHY.fills_played;
    out->sample_count   = CLK.sample_count;
    out->lvl_drum       = DRM.level;
    out->lvl_bass       = BAS.level;
    out->lvl_pad        = E.pad_level;
    out->lvl_master     = E.level;
    out->gr_min         = E.gr_min;
}

/* ---------------- Main Audio Render Block ---------------- */

static void update_tempo_delay(void) {
    /* Tempo-synced ping-pong: Left = dotted 16th (36 ticks) or 8th (48 ticks), Right = dotted 8th (72 ticks)
     * Automatically halves if slower BPM exceeds DL_N - 64 so it ALWAYS fits cleanly in SRAM. */
    uint32_t tl = bw_clock_ticks_to_samples(&CLK, 48u); /* 1/8 note */
    uint32_t tr = bw_clock_ticks_to_samples(&CLK, 72u); /* dotted 1/8 note */
    while (tr >= DL_N - 64u) { tl >>= 1; tr >>= 1; }
    if (tl < 256u) tl = 256u;
    if (tr < 384u) tr = 384u;
    E.dl_tap_l = tl;
    E.dl_tap_r = tr;
}

void eng_render(int32_t *lr, uint32_t n, float gain) {
    if (n > NBLK_USE) n = NBLK_USE;
    if (n == 0u) return;
    E.cur_n = n;

    /* 1. Parameter & clock updates */
    params_take();
    params_glide();
    clock_cfg_take();
    drain_events();

    /* Single-core fallback floor & overload recovery */
    int min_deg = plat_cpu2_on() ? 0 : 1;
    if ((int)E.degrade < min_deg) E.degrade = (uint8_t)min_deg;
    if (E.degrade > (uint8_t)min_deg) {
        if (++E.clean_blocks >= 64u) {
            E.clean_blocks = 0;
            E.degrade--;
        }
    }

    /* Update rhythm & bass timbre from smoothed macros */
    RHY.style = P.style;
    bw_rhythm_set_macros(&RHY, P.intensity, P.grit, P.motion, P.space);
    bw_bass_config(&BAS, P.bass_mode, P.grit, P.intensity, P.motion, (P.tone_mul - 1.0f) * 0.5f);

    /* Precompute per-chunk pad LFOs */
    for (uint32_t c = 0; c * CH < n; c++) {
        E.lfo += 5.2f * ((float)CH / SR);
        if (E.lfo >= 1.0f) E.lfo -= 1.0f;
        E.wow1 += 0.67f * ((float)CH / SR);
        if (E.wow1 >= 1.0f) E.wow1 -= 1.0f;
        E.wow2 += 0.21f * ((float)CH / SR);
        if (E.wow2 >= 1.0f) E.wow2 -= 1.0f;
        blk_lfo[c] = fm_sin_turns(E.lfo);
        blk_wow[c] = (0.7f * fm_sin_turns(E.wow1) + 0.3f * fm_sin_turns(E.wow2)) * (P.grit * 14.0f);
    }

    /* 2. Sample-accurate musical clock & generative rhythm events (runs inside audio render!) */
    bw_clk_event_t evs[8];
    uint32_t nevs = bw_clock_advance(&CLK, n, evs, 8u);
    for (uint32_t k = 0; k < nevs; k++) {
        if (evs[k].flags & BW_EVT_QCMD) {
            if (evs[k].qcmd_type == BW_QCMD_PRESET) {
                apply_preset_now((int)evs[k].qcmd_arg);
            } else if (evs[k].qcmd_type == BW_QCMD_STOP) {
                bw_clock_stop(&CLK);
                bw_bass_release(&BAS);
                pad_bed_release();
                continue;
            } else if (evs[k].qcmd_type == BW_QCMD_SEED) {
                bw_clock_set_seed(&CLK, (uint32_t)(evs[k].qcmd_arg * 2654435761u) ^ 0xB1AC0001u);
            } else if (evs[k].qcmd_type == BW_QCMD_FILL) {
                bw_rhythm_trigger_fill(&RHY);
            }
        }
        if (evs[k].flags & BW_EVT_BAR) {
            pad_bed_on_bar(evs[k].bar);
        }
        bw_rhythm_on_event(&RHY, &CLK, &evs[k], &DRM, &BAS);
    }

    /* 3. Kick off CPU2 for Block N pad voices (1-block pipeline), or run synchronously on CPU1 */
    uint32_t wbuf = E.vb_w;
    uint32_t rbuf = wbuf;
    int pipelined = (plat_cpu2_on() && n == NBLK_USE);
    if (pipelined) {
        plat_cpu2_run(pad_voices_render, wbuf);
        rbuf = wbuf ^ 1u;
    } else {
        pad_voices_render(wbuf);
        E.vb_full = 1;
    }

    /* 4. Render Drums + Bass on CPU1 (zero latency, exact sample offsets!) */
    for (uint32_t i = 0; i < n; i++) {
        drum_l[i] = drum_r[i] = 0.0f;
        bass_l[i] = bass_r[i] = 0.0f;
        send_l[i] = send_r[i] = 0.0f;
    }
    bw_drums_render(&DRM, drum_l, drum_r, send_l, send_r, n, P.grit, P.space, (int)E.degrade);
    bw_bass_render(&BAS, bass_l, bass_r, send_l, send_r, n, P.grit, P.space);

    /* 5. Update tempo-synced delay & reverb targets */
    update_tempo_delay();
    for (int i = 0; i < 8; i++) {
        float want = fm_clampf((float)RV_BASE[i] * P.rv_size, 320.0f, (float)(E.rv_cap[i] - 12u));
        float d = want - E.rv_len[i];
        if (d > 2.0f) d = 2.0f;
        else if (d < -2.0f) d = -2.0f;
        E.rv_len[i] += d;
        float t60 = P.rv_decay > 0.25f ? P.rv_decay : 0.25f;
        E.rv_g[i] = fm_expf(-6.907755f * E.rv_len[i] / (t60 * SR));
        if (E.rv_g[i] > 0.996f) E.rv_g[i] = 0.996f;
    }

    const float *PL = E.vb_full ? pad_l[rbuf] : 0;
    const float *PR = E.vb_full ? pad_r[rbuf] : 0;
    float pad_pk = 0.0f, mst_pk = 0.0f;

    /* 6. Multi-bus mixing & Master FX chain */
    for (uint32_t i = 0; i < n; i++) {
        float pl = PL ? PL[i] : 0.0f;
        float pr = PR ? PR[i] : 0.0f;

        /* Subtle sidechain duck on pads from kick transient (keeps industrial groove punchy) */
        float duck_k = 1.0f - fm_clampf(DRM.kick_env * (0.16f + 0.30f * P.intensity), 0.0f, 0.52f);
        pl *= duck_k * P.mix_pad;
        pr *= duck_k * P.mix_pad;

        /* Ensemble Chorus on Pad Bus ONLY (never smears kick/bass mono punch) */
        if (E.degrade < 2u && P.ens > 0.02f) {
            uint32_t ew = E.ens_w;
            ens_buf[ew] = 0.5f * (pl + pr);
            E.ens_w = (ew + 1u) & (ENS_N - 1u);
            E.ens_p1 += 0.52f / SR; if (E.ens_p1 >= 1.0f) E.ens_p1 -= 1.0f;
            E.ens_p2 += 5.80f / SR; if (E.ens_p2 >= 1.0f) E.ens_p2 -= 1.0f;

            float d0 = 360.0f + 120.0f * fm_sin_turns(E.ens_p1) + 12.0f * fm_sin_turns(E.ens_p2);
            uint32_t i0 = (uint32_t)d0;
            float f0 = d0 - (float)i0;
            float t0 = ens_buf[(ew - i0) & (ENS_N - 1u)] * (1.0f - f0) + ens_buf[(ew - i0 - 1u) & (ENS_N - 1u)] * f0;

            if (E.degrade == 0u) {
                float p1b = E.ens_p1 + 0.3333f; if (p1b >= 1.0f) p1b -= 1.0f;
                float p2b = E.ens_p1 + 0.6667f; if (p2b >= 1.0f) p2b -= 1.0f;
                float d1 = 360.0f + 120.0f * fm_sin_turns(p1b);
                float d2 = 360.0f + 120.0f * fm_sin_turns(p2b);
                float t1 = ens_buf[(ew - (uint32_t)d1) & (ENS_N - 1u)];
                float t2 = ens_buf[(ew - (uint32_t)d2) & (ENS_N - 1u)];
                pl += P.ens * (t0 + 0.5f * t1) * 0.55f;
                pr += P.ens * (t2 + 0.5f * t1) * 0.55f;
            } else {
                pl += P.ens * t0 * 0.45f;
                pr -= P.ens * t0 * 0.45f;
            }
        }
        float ap = fm_maxf(fm_fabsf(pl), fm_fabsf(pr));
        if (ap > pad_pk) pad_pk = ap;

        /* Space send bus: Pad + calibrated drum/bass sends (dry kicks excluded) */
        float fx_in_l = (pl * 0.65f + send_l[i]) * P.mix_fx;
        float fx_in_r = (pr * 0.65f + send_r[i]) * P.mix_fx;
        float fx_mono = 0.5f * (fx_in_l + fx_in_r);

        /* Tempo-synced Ping-Pong Delay */
        float dl_out_l = 0.0f, dl_out_r = 0.0f;
        if (P.dl_mix > 0.005f) {
            uint32_t dw = E.dl_w;
            float rl = (float)dl_l[(dw - E.dl_tap_l) & DL_MASK] * (1.0f / 18200.0f);
            float rr = (float)dl_r[(dw - E.dl_tap_r) & DL_MASK] * (1.0f / 18200.0f);
            E.dl_lpl += 0.28f * (rl - E.dl_lpl);
            E.dl_lpr += 0.28f * (rr - E.dl_lpr);
            dl_l[dw] = dl_q16(fx_in_l + E.dl_lpr * P.dl_fb);
            dl_r[dw] = dl_q16(fx_in_r + E.dl_lpl * P.dl_fb);
            E.dl_w = (dw + 1u) & DL_MASK;
            dl_out_l = rl * P.dl_mix;
            dl_out_r = rr * P.dl_mix;
        }

        /* 8-Line Householder FDN Reverb */
        float rv_out_l = 0.0f, rv_out_r = 0.0f;
        if (P.rv_mix > 0.01f) {
            float x = fx_mono + 0.35f * (dl_out_l + dl_out_r);
            uint32_t ap_off = 0;
            for (int a = 0; a < 4; a++) {
                uint16_t len = AP_LEN[a];
                uint16_t idx = E.ap_i[a];
                float d = ap_buf[ap_off + idx];
                float v = x + 0.60f * d;
                ap_buf[ap_off + idx] = v;
                x = d - 0.60f * v;
                if (++idx >= len) idx = 0;
                E.ap_i[a] = idx;
                ap_off += len;
            }

            float mod_s = 0.0f;
            if (E.degrade < 2u) {
                E.rv_mod += 0.37f / SR;
                if (E.rv_mod >= 1.0f) E.rv_mod -= 1.0f;
                mod_s = fm_sin_turns(E.rv_mod) * 5.0f;
            }

            float y[8], sum = 0.0f;
            for (int k = 0; k < 8; k++) {
                uint16_t cap = E.rv_cap[k];
                uint16_t w = E.rv_w[k];
                float len = E.rv_len[k];
                if (E.degrade < 2u && (k == 1 || k == 4 || k == 6)) len += (k == 4 ? -mod_s : mod_s);
                int32_t r = (int32_t)w - (int32_t)len;
                while (r < 0) r += (int32_t)cap;
                float s = (float)rv_mem[E.rv_off[k] + (uint16_t)r] * (1.0f / 4096.0f);
                E.rv_lp[k] += (1.0f - P.rv_damp) * (s - E.rv_lp[k]);
                y[k] = E.rv_lp[k];
                sum += y[k];
            }
            float h_sub = 0.25f * sum;
            for (int k = 0; k < 8; k++) {
                float fb = (y[k] - h_sub) * E.rv_g[k] + ((k & 1) ? -x : x) * 0.35f;
                uint16_t w = E.rv_w[k];
                rv_mem[E.rv_off[k] + w] = rv_q16(fb);
                if (++w >= E.rv_cap[k]) w = 0;
                E.rv_w[k] = w;
            }

            float wl = 0.42f * (y[0] - y[2] + y[4] + y[6]);
            float wr = 0.42f * (y[1] + y[3] - y[5] + y[7]);
            E.rv_dcl += 0.008f * (wl - E.rv_dcl);
            E.rv_dcr += 0.008f * (wr - E.rv_dcr);
            rv_out_l = (wl - E.rv_dcl) * P.rv_mix;
            rv_out_r = (wr - E.rv_dcr) * P.rv_mix;
        }

        /* Sum all buses: tight dry Drums + tight dry Bass + Pad + Delay + Reverb */
        float l = drum_l[i] * P.mix_drum + bass_l[i] * P.mix_bass + pl + dl_out_l + rv_out_l;
        float r = drum_r[i] * P.mix_drum + bass_r[i] * P.mix_bass + pr + dl_out_r + rv_out_r;

        /* Transient-aware master peak limiter (~0.75 ms attack, ~115 ms release -> no kick pumping) */
        float pk = fm_maxf(fm_fabsf(l), fm_fabsf(r));
        if (pk > E.lim_env) E.lim_env += (pk - E.lim_env) * 0.03f;
        else E.lim_env *= 0.9998f;
        float g_lim = 1.0f;
        if (E.lim_env > 0.68f) {
            g_lim = 0.68f / E.lim_env;
            if (g_lim < E.gr_min) E.gr_min = g_lim;
        }
        l *= g_lim;
        r *= g_lim;

        /* Soft ceiling above ±0.85 -> ±1.0 */
        if (l > 0.85f) l = 0.85f + 0.15f * fm_tanhf((l - 0.85f) * 6.0f);
        else if (l < -0.85f) l = -0.85f + 0.15f * fm_tanhf((l + 0.85f) * 6.0f);
        if (r > 0.85f) r = 0.85f + 0.15f * fm_tanhf((r - 0.85f) * 6.0f);
        else if (r < -0.85f) r = -0.85f + 0.15f * fm_tanhf((r + 0.85f) * 6.0f);

        float mp = fm_maxf(fm_fabsf(l), fm_fabsf(r));
        if (mp > mst_pk) mst_pk = mp;

        /* Master gain smoothing & flash-save ducking */
        E.gain_s += (gain - E.gain_s) * 0.004f;
        float dtgt = E.duck_on ? 0.0f : 1.0f;
        E.duck += (dtgt - E.duck) * 0.004f;
        float sc = E.gain_s * E.duck;

        lr[i * 2u]      = (int32_t)(l * sc);
        lr[i * 2u + 1u] = (int32_t)(r * sc);
    }

    /* Flush denormals & update telemetry meters */
    for (int k = 0; k < 8; k++) E.rv_lp[k] = fl_dn(E.rv_lp[k]);
    E.dl_lpl = fl_dn(E.dl_lpl);
    E.dl_lpr = fl_dn(E.dl_lpr);
    E.rv_dcl = fl_dn(E.rv_dcl);
    E.rv_dcr = fl_dn(E.rv_dcr);
    E.lim_env = fl_dn(E.lim_env);
    E.pad_level += (fm_clampf(pad_pk * 1.8f, 0.0f, 1.0f) - E.pad_level) * 0.25f;
    E.level     += (fm_clampf(mst_pk * 1.25f, 0.0f, 1.0f) - E.level) * 0.20f;

    /* 7. Join CPU2 worker; if CPU2 failed/retired mid-block, render synchronously on CPU1 */
    if (pipelined) {
        if (plat_cpu2_wait() != 0) {
            pad_voices_render(wbuf);
        }
        E.vb_w ^= 1u;
        E.vb_full = 1;
    }
}
