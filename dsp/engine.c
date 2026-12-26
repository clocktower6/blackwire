/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 2.1 Cohesive Multi-Bus Atmospheric & Industrial Soundtrack Engine.
 * Strictly float32 (zero double, zero libm, zero 64-bit mul near loads). */
#include "engine.h"
#include "fastmath.h"
#include "plat.h"

#define SR         ENG_SR
#define CH         32u
#define NBLK_USE   256u
#define NCHK       (NBLK_USE / CH)

const macro_t MACROS[4] = {
    { "INTENSITY", "INT", 5, {  14,  38,  64,  92, 118 }, { "STILL", "CALM",  "PULSE",   "SURGE", "ASSAULT" } },
    { "GRIT",      "GRT", 5, {  10,  36,  64,  92, 118 }, { "CLEAN", "WARM",  "EDGE",    "DRIVE", "CRUSH"   } },
    { "MOTION",    "MOT", 5, {  12,  38,  64,  92, 118 }, { "DRIFT", "PULSE", "GROOVE",  "SWARM", "FRENZY"  } },
    { "SPACE",     "SPC", 5, {   8,  34,  62,  94, 123 }, { "DRY",   "ROOM",  "CHAMBER", "HALL",  "FREEZE"  } },
};

/* Three rebuilt Phase 2.1 presets — musical coherence, accurate tuning, and distinct identities.
 * Note: o2_semi is strictly 0.0f across all presets so pad oscillators NEVER produce out-of-scale fifths. */
const preset_t PRESETS[NPRESETS] = {
    /* 01 SAFEHOUSE: Peaceful, melancholic, warm, slow-moving (D2 Minor: Dm9 -> Bbmaj7 -> Fadd9 -> Gm7) */
    {
        "SAFEHOUSE", "SHELTER AMBIENT",
        STYLE_SAFEHOUSE, PAD_CINEMATIC, PAD_ETHEREAL, BASS_SUB, GTR_CLEAN,
        740u, 10u, 38u, SC_MINOR,
        0.0f, 0, 0.50f, 0.88f, 0.42f, 210.0f, 3.6f, 0.14f, 0.48f, 0.44f,
        { 28, 12, 34, 100 }
    },
    /* 02 NIGHTSTREETS: Mysterious, nocturnal, rhythmically cohesive (F2 Dorian: Fm9 -> Ebsus2 -> Bbadd9 -> Fm7) */
    {
        "NIGHTSTREETS", "NOCTURNAL METRO",
        STYLE_NIGHTSTREETS, PAD_BRASS, PAD_DIGITAL, BASS_CLEAN, GTR_DRIVE,
        1020u, 16u, 41u, SC_DORIAN,
        0.0f, 1, 0.36f, 0.84f, 0.34f, 240.0f, 4.1f, 0.24f, 0.60f, 0.34f,
        { 60, 40, 62, 84 }
    },
    /* 03 KILLZONE: Aggressive, driving, purposeful, riff-centric (E2 Phrygian: E5 -> C5 -> D5 -> F5) */
    {
        "KILLZONE", "INDUSTRIAL ASSAULT",
        STYLE_KILLZONE, PAD_BRASS, PAD_DIGITAL, BASS_IND, GTR_DIST,
        1280u, 6u, 40u, SC_PHRYGIAN,
        0.0f, 1, 0.28f, 0.72f, 0.32f, 260.0f, 3.9f, 0.30f, 0.68f, 0.20f,
        { 100, 92, 80, 52 }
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

static inline float rnd_s(uint32_t *s) {
    return (float)(int32_t)xorsh(s) * (1.0f / 2147483648.0f);
}

static inline float rnd_u(uint32_t *s) {
    return (float)(xorsh(s) >> 8) * (1.0f / 16777216.0f);
}

static inline float curve_f(float x, float a, float b, float c) {
    return x < 0.5f ? a + (b - a) * (x * 2.0f) : b + (c - b) * ((x - 0.5f) * 2.0f);
}

/* ---------------- Seqlock Parameter & Clock Staging ---------------- */

typedef struct {
    int     preset;
    uint8_t style, pad_type, pad_alt, bass_mode, gtr_mode;
    uint8_t drums_muted, quality_mode, solo_layer;
    float   intensity, grit, motion, space;
    float   tone_mul, vib_d;
    int     press_t;
    float   press_a;
    float   mix_drum, mix_bass, mix_gtr, mix_pad, mix_fx;
    float   o2_semi, o2_lvl, sub, pw;
    uint8_t o2_pulse;
    float   cut_hz, env_oct, res_k, bright, env_air;
    float   ka_a, kd_a, kr_a, ka_f, kd_f, kr_f, s_f;
    float   det_c, drift_c, spread, ens, drv;
    float   rv_mix, rv_size, rv_decay, rv_damp;
    float   dl_mix, dl_fb;
    uint8_t rv_freeze;
} prm_t;

static prm_t P, T, P_next;
static volatile uint32_t p_seq = 0;
static uint32_t p_took = 0;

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

/* ---------------- Polyphonic Pad & Synth Voices (8 voices = 4-on-4 chord crossfade) ---------------- */

typedef struct {
    int      id;
    uint8_t  on, rel, sa, sf, kill, steal, c_ok;
    uint8_t  archetype;
    uint32_t age, born;
    float    pitch, pt, kg, vel;
    float    p1, p2, ps;
    float    ea, ea_prev, ef;
    float    a1, b1, a2, b2;
    float    drift, drift_to, vib_e;
    float    press, ptarget;
    float    c_prev[6], vg_prev;
    int      pend_id;
    uint8_t  pend_arch;
    float    pend_pitch, pend_vel, pend_from, pend_kg;
    uint32_t rng;
} pad_voice_t;

static pad_voice_t V[ENG_NV];
static uint32_t born_seq = 0;
static uint32_t g_notes = 0;

static const float PANS[ENG_NV] = { -0.84f, 0.84f, -0.48f, 0.48f, -0.20f, 0.20f, -0.68f, 0.68f };

/* ---------------- Dedicated Atmospheric Melodic Lead Voice (independent stereo bus!) ---------------- */

typedef struct {
    uint8_t  active, gate;
    uint32_t gate_rem, age;
    float    pitch, pt, glide_k, vel;
    float    p1, p2, ea, ef, vib_e;
    float    a1, b1;
    float    pan_ph;
    float    level;
} bw_lead_t;

static bw_lead_t LEAD;

/* ---------------- Subtle Unpitched Environmental Atmosphere State ---------------- */

typedef struct {
    uint32_t rng;
    float    hl_lp, hl_hp, hr_lp, hr_hp;
    float    r1, r2;
    float    drop_e[3], drop_to[3], drop_pan[3], drop_hp[3], drop_lp[3];
    float    swirl_ph;
} bw_env_t;

static bw_env_t ENV;

/* ---------------- Lock-Free Event Queue ---------------- */

enum {
    EV_ON = 1, EV_OFF, EV_MOVE, EV_PRESS, EV_ALL_OFF, EV_PANIC,
    EV_TRANS, EV_QCMD, EV_FILL
};

typedef struct {
    uint8_t  t, a8, b8;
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

/* ---------------- Restored Lush `.pool` FX Buffers ---------------- */

#define ENS_N      2048u     /* 46.4 ms 3-tap dual-LFO analog ensemble (8,192 B) */
#define ENS_MASK   (ENS_N - 1u)
#define DL_N       16384u    /* 0.372 s tempo-synced stereo ping-pong delay (65,536 B) */
#define DL_MASK    (DL_N - 1u)
#define RV_POOL    38000u    /* 76,000 B lush 8-line Householder FDN reverb */
#define AP_TOTAL   905u      /* 3,620 B 4-stage Schroeder input diffusion */

static float   PLAT_POOL ens_buf[ENS_N];
static int16_t PLAT_POOL dl_l[DL_N];
static int16_t PLAT_POOL dl_r[DL_N];
static int16_t PLAT_POOL rv_mem[RV_POOL];
static float   PLAT_POOL ap_buf[AP_TOTAL];

static const uint16_t AP_LEN[4]  = { 142u, 107u, 379u, 277u };
static const uint16_t RV_BASE[8] = { 1153u, 1361u, 1597u, 1847u, 2083u, 2399u, 2711u, 3023u };

/* Independent per-layer audio buses & oscilloscope ring in `.bss` */
static float pad_l[2][NBLK_USE];
static float pad_r[2][NBLK_USE];
static float drum_l[NBLK_USE], drum_r[NBLK_USE];
static float bass_l[NBLK_USE], bass_r[NBLK_USE];
static float gtr_l[NBLK_USE],  gtr_r[NBLK_USE];
static float lead_l[NBLK_USE], lead_r[NBLK_USE];
static float send_drm_l[NBLK_USE], send_drm_r[NBLK_USE];
static float send_bas_l[NBLK_USE], send_bas_r[NBLK_USE];
static float send_gtr_l[NBLK_USE], send_gtr_r[NBLK_USE];
static float send_led_l[NBLK_USE], send_led_r[NBLK_USE];
static float blk_lfo[NCHK], blk_wow[NCHK], blk_filt_lfo[NCHK], blk_pan_lfo[NCHK];
static int8_t scope_buf[ENG_SCOPE_N];

/* Sub-engines */
static bw_clock_t  CLK;
static bw_drums_t  DRM;
static bw_bass_t   BAS;
static bw_guitar_t GTR;
static bw_rhythm_t RHY;

/* Master FX, Limiter, Overload & Crossfade Bed State */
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

    float    lfo, wow1, wow2, filt_lfo, pan_lfo;
    float    lim_env, gr_min, level, pad_level;
    float    gain_s, duck;
    uint8_t  duck_on;

    uint8_t  vb_w, vb_full;
    uint8_t  degrade;
    uint16_t clean_blocks;
    uint32_t cur_n;

    /* Common-tone crossfade pad bed tracker (IDs 900..907 across 2 alternating banks) */
    uint8_t  bed_active;
    uint8_t  bed_n;
    int      bed_ids[4];
    uint8_t  bed_midi[4];
    uint8_t  bed_next_id;
} fx_t;

static fx_t E;

/* ---------------- Parameter Derivation ---------------- */

static void compute_params(prm_t *p, int pi, const uint8_t m[4], float tone, float vib, int press, float pamt,
                           float mix_drum, float mix_bass, float mix_gtr, float mix_pad, float mix_fx,
                           uint8_t drums_muted, uint8_t quality_mode, uint8_t solo_layer) {
    if (pi < 0 || pi >= NPRESETS) pi = 0;
    const preset_t *pr = &PRESETS[pi];

    float inten = (float)m[0] * (1.0f / 127.0f);
    float grit  = (float)m[1] * (1.0f / 127.0f);
    float mot   = (float)m[2] * (1.0f / 127.0f);
    float spc   = (float)m[3] * (1.0f / 127.0f);

    p->preset       = pi;
    p->style        = pr->style;
    p->pad_type     = pr->pad_type;
    p->pad_alt      = pr->pad_alt;
    p->bass_mode    = pr->bass_mode;
    p->gtr_mode     = pr->gtr_mode;
    p->drums_muted  = drums_muted ? 1u : 0u;
    p->quality_mode = quality_mode < QUAL_NMODES ? quality_mode : QUAL_AUTO;
    p->solo_layer   = solo_layer < SOLO_NMODES ? solo_layer : SOLO_ALL;

    p->intensity = inten;
    p->grit      = grit;
    p->motion    = mot;
    p->space     = spc;
    p->tone_mul  = fm_exp2f(fm_clampf(tone, -1.0f, 1.0f) * 1.4f);
    /* Subtle musical vibrato (<= 10 cents max when explicitly dialed up; 0 when vib=0) */
    p->vib_d     = fm_clampf(vib, 0.0f, 1.0f) * 0.12f;
    p->press_t   = (press >= 0 && press < NPRESS) ? press : PRESS_OFF;
    p->press_a   = fm_clampf(pamt, 0.0f, 1.0f);
    p->mix_drum  = fm_clampf(mix_drum, 0.0f, 1.4f);
    p->mix_bass  = fm_clampf(mix_bass, 0.0f, 1.4f);
    p->mix_gtr   = fm_clampf(mix_gtr,  0.0f, 1.4f);
    p->mix_pad   = fm_clampf(mix_pad,  0.0f, 1.4f);
    p->mix_fx    = fm_clampf(mix_fx,   0.0f, 1.4f);

    p->o2_semi   = pr->o2_semi; /* strictly 0.0f -> zero accidental out-of-scale fifths */
    p->o2_pulse  = pr->o2_pulse;
    p->pw        = pr->pw;
    p->o2_lvl    = pr->o2_lvl;
    p->sub       = pr->sub;
    p->cut_hz    = pr->cut_hz * (0.76f + 0.85f * inten);
    p->env_oct   = pr->env_oct * (0.80f + 0.40f * inten);
    p->res_k     = 2.0f - 1.82f * fm_clampf(pr->res + 0.18f * grit, 0.0f, 0.84f);
    p->bright    = pr->bright;
    p->env_air   = pr->env_air * (0.35f + 0.85f * spc);

    /* Smooth overlapping amplitude crossfade envelopes for chord changes (zero pitch sliding!) */
    float atk_a = curve_f(spc, 0.040f, 0.45f, 1.35f) * (1.15f - 0.45f * inten);
    float rel_a = curve_f(spc, 0.45f,  1.65f, 3.40f);
    float atk_f = curve_f(spc, 0.060f, 0.58f, 1.90f) * (1.15f - 0.40f * inten);
    p->ka_a = k_chk(atk_a);
    p->kd_a = k_chk(1.8f);
    p->kr_a = k_chk(rel_a);
    p->ka_f = k_chk(atk_f);
    p->kd_f = k_chk(1.4f);
    p->kr_f = k_chk(rel_a * 0.85f);
    p->s_f  = 0.48f + 0.32f * inten;

    /* Studio-accurate analog warmth: tight symmetric detune & micro-drift (never out of tune!) */
    p->det_c   = 3.0f + 4.5f * grit + 1.5f * mot;   /* 3..9 cents total spread (±1.5..4.5c symmetric) */
    p->drift_c = 0.5f + 1.2f * mot + 0.5f * grit;   /* <= ±2.2 cents organic analog warmth */
    p->spread  = 0.55f + 0.42f * spc;
    p->ens     = curve_f(mot, 0.24f, 0.50f, 0.72f) * (0.70f + 0.30f * spc);
    p->drv     = 1.0f + 2.0f * grit * grit;

    /* Lush spatial FX with stable, pitch-clean reverb & tempo-synced ping-pong delay */
    p->dl_mix    = curve_f(spc, 0.02f, 0.28f, 0.48f) * (0.65f + 0.35f * mot);
    p->dl_fb     = curve_f(spc, 0.16f, 0.42f, 0.62f);
    p->rv_mix    = curve_f(spc, 0.08f, 0.46f, 0.78f);
    p->rv_size   = curve_f(spc, 0.72f, 1.38f, 2.05f);
    p->rv_decay  = curve_f(spc, 1.2f,  7.0f,  22.0f);
    p->rv_damp   = curve_f(spc, 0.20f, 0.40f, 0.58f);
    p->rv_freeze = (m[3] >= 122u) ? 1u : 0u;
}

static void params_take(void) {
    uint32_t s = p_seq;
    if (s == p_took || (s & 1u)) return;
    prm_t tmp = P_next;
    plat_cpu2_sync();
    if (p_seq == s) { T = tmp; p_took = s; }
}

static void params_glide(void) {
    const float k = 0.14f;
    int preset_changed = (P.preset != T.preset);
    P.preset       = T.preset;
    P.style        = T.style;
    P.pad_type     = T.pad_type;
    P.pad_alt      = T.pad_alt;
    P.bass_mode    = T.bass_mode;
    P.gtr_mode     = T.gtr_mode;
    P.drums_muted  = T.drums_muted;
    P.quality_mode = T.quality_mode;
    P.solo_layer   = T.solo_layer;
    P.o2_pulse     = T.o2_pulse;
    P.o2_semi      = T.o2_semi; /* snap immediately -> never pitch-sweeps osc2 on preset change! */
    P.press_t      = T.press_t;
    P.rv_freeze    = T.rv_freeze;
#define GL(f) P.f += (T.f - P.f) * k
    GL(intensity); GL(grit); GL(motion); GL(space);
    GL(tone_mul); GL(vib_d); GL(press_a);
    GL(mix_drum); GL(mix_bass); GL(mix_gtr); GL(mix_pad); GL(mix_fx);
    GL(o2_lvl); GL(sub); GL(pw);
    GL(cut_hz); GL(env_oct); GL(res_k); GL(bright); GL(env_air);
    GL(ka_a); GL(kd_a); GL(kr_a); GL(ka_f); GL(kd_f); GL(kr_f); GL(s_f);
    GL(det_c); GL(drift_c); GL(spread); GL(ens); GL(drv);
    GL(rv_mix); GL(rv_decay); GL(rv_damp);
    GL(dl_mix); GL(dl_fb);
#undef GL
    if (preset_changed) {
        /* Snap rv_size cleanly on preset change instead of slewing delay lengths (no pitch-bending tail!) */
        P.rv_size = T.rv_size;
        for (int i = 0; i < 8; i++) {
            float want = fm_clampf((float)RV_BASE[i] * P.rv_size, 360.0f, (float)(E.rv_cap[i] - 12u));
            E.rv_len[i] = want;
        }
    } else {
        P.rv_size += (T.rv_size - P.rv_size) * 0.06f;
    }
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
        bw_rhythm_set_style(&RHY, RHY.style, tmp.root_midi, tmp.scale);
        c_took = s;
    }
}

/* ---------------- Polyphonic Pad & Synth Voices (Zero-Slide Amplitude Crossfades!) ---------------- */

static inline int max_pad_voices(void) {
    if (E.degrade >= 3) return 4;
    if (E.degrade == 2) return 5;
    if (E.degrade == 1) return 6;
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

static void v_begin(pad_voice_t *v, int id, float pitch, float vel, float from, float kg, uint8_t arch) {
    v->id = id;
    v->archetype = arch < PAD_NTYPES ? arch : PAD_CINEMATIC;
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

static void pad_start(int id, float pitch, float vel, float from, float kg, uint8_t arch) {
    int cap = max_pad_voices();
    for (int i = 0; i < ENG_NV; i++) {
        if (V[i].on && !V[i].steal && V[i].id == id) {
            v_begin(&V[i], id, pitch, vel, from, kg, arch);
            return;
        }
    }
    for (int i = 0; i < cap; i++) {
        if (!V[i].on) {
            v_fresh(&V[i]);
            v_begin(&V[i], id, pitch, vel, from, kg, arch);
            return;
        }
    }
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
        v_begin(v, id, pitch, vel, from, kg, arch);
    } else {
        v->steal = 1;
        v->rel = 1;
        v->pend_id = id;
        v->pend_arch = arch;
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
    for (int i = 0; i < E.bed_n; i++) {
        if (E.bed_ids[i] > 0) pad_off(E.bed_ids[i]);
        E.bed_ids[i] = 0;
        E.bed_midi[i] = 0;
    }
    E.bed_active = 0;
    E.bed_n = 0;
}

/* Smooth common-tone amplitude crossfade for chord transitions (ZERO pitch sliding!):
 *   1. Any currently sustaining bed voice whose exact MIDI pitch is in the new chord stays held
 *      motionlessly (common-tone retention, zero pitch bend, zero re-trigger!).
 *   2. Outgoing voices not in the new chord are cleanly released (`pad_off`) to fade out through
 *      their warm release envelope.
 *   3. New pitches are spawned on fresh rotating IDs (`900..931`) at exact target pitch (`kg = 0.0f`),
 *      overlapping seamlessly with the fading outgoing voices across the 8-voice pool! */
static void pad_bed_apply(const bw_arrange_out_t *ao) {
    int want = (int)ao->chord_n;
    if (want > 4) want = 4;
    if (E.degrade >= 3 && want > 2) want = 2;
    else if (E.degrade == 2 && want > 3) want = 3;

    uint8_t kept_old[4] = { 0, 0, 0, 0 };
    uint8_t matched_new[4] = { 0, 0, 0, 0 };
    int     new_ids[4] = { 0, 0, 0, 0 };
    uint8_t new_midi[4] = { 0, 0, 0, 0 };

    /* Pass 1: Retain common tones that already sound at exact MIDI pitch */
    if (E.bed_active) {
        for (int n = 0; n < want; n++) {
            uint8_t m = ao->chord_midi[n];
            for (int o = 0; o < E.bed_n; o++) {
                if (!kept_old[o] && E.bed_ids[o] > 0 && E.bed_midi[o] == m) {
                    /* Verify voice is still active and not released */
                    int alive = 0;
                    for (int vi = 0; vi < ENG_NV; vi++) {
                        if (V[vi].on && !V[vi].steal && !V[vi].rel && V[vi].id == E.bed_ids[o]) {
                            float v_scale = (n < 2) ? 1.0f : 0.78f;
                            V[vi].vel = ao->chord_vel * v_scale;
                            V[vi].archetype = (n < 2) ? P.pad_type : P.pad_alt;
                            V[vi].kg = 0.0f; /* strictly zero pitch glide! */
                            alive = 1;
                            break;
                        }
                    }
                    if (alive) {
                        kept_old[o] = 1;
                        matched_new[n] = 1;
                        new_ids[n] = E.bed_ids[o];
                        new_midi[n] = m;
                        break;
                    }
                }
            }
        }
        /* Pass 2: Gracefully release outgoing voices not shared with the new chord */
        for (int o = 0; o < E.bed_n; o++) {
            if (!kept_old[o] && E.bed_ids[o] > 0) {
                pad_off(E.bed_ids[o]);
            }
        }
    }

    /* Pass 3: Crossfade in new chord tones on fresh voices at exact target pitch (kg = 0.0f!) */
    for (int n = 0; n < want; n++) {
        if (matched_new[n]) continue;
        uint8_t m = ao->chord_midi[n];
        uint8_t arch = (n < 2) ? P.pad_type : P.pad_alt;
        float v_scale = (n < 2) ? 1.0f : 0.78f;
        int id = 900 + (int)(E.bed_next_id++ & 31u);
        pad_start(id, (float)m, ao->chord_vel * v_scale, (float)m, 0.0f, arch);
        new_ids[n] = id;
        new_midi[n] = m;
    }

    for (int i = 0; i < 4; i++) {
        E.bed_ids[i] = (i < want) ? new_ids[i] : 0;
        E.bed_midi[i] = (i < want) ? new_midi[i] : 0;
    }
    E.bed_active = (want > 0) ? 1u : 0u;
    E.bed_n = (uint8_t)want;
}

static void pad_voice_chunk(pad_voice_t *v, int vi, float *L, float *R, uint32_t m,
                            float lfo, float wow, float filt_lfo, float pan_lfo) {
    float ea0 = v->ea;
    if (v->steal)      v->ea *= 0.65f;
    else if (v->kill)  v->ea *= 0.88f;
    else if (v->rel)   v->ea += (0.0f - v->ea) * P.kr_a;
    else if (!v->sa) { v->ea += (1.3f - v->ea) * P.ka_a; if (v->ea >= 1.0f) { v->ea = 1.0f; v->sa = 1; } }
    else               v->ea += (0.90f - v->ea) * P.kd_a;

    if (v->rel || v->steal) v->ef += (0.0f - v->ef) * P.kr_f;
    else if (!v->sf) { v->ef += (1.3f - v->ef) * P.ka_f; if (v->ef >= 1.0f) { v->ef = 1.0f; v->sf = 1; } }
    else               v->ef += (P.s_f - v->ef) * P.kd_f;

    if ((xorsh(&v->rng) & 1023u) < 2u) {
        v->drift_to = rnd_s(&v->rng) * P.drift_c;
    }
    v->drift += (v->drift_to - v->drift) * 0.0030f;
    v->age++;
    if (v->age > 560u && !v->rel) {
        v->vib_e += 0.0008f;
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
        if (P.press_t == PRESS_FILTER) p_oct = pr * 2.6f;
        else if (P.press_t == PRESS_SWELL) { p_oct = pr * 1.5f; p_amp = 1.0f + pr * 0.45f; }
        else if (P.press_t == PRESS_POWER) { p_oct = pr * 2.0f; p_amp = 1.0f + pr * 0.35f; p_det = pr * 6.0f; p_drv = pr * 1.5f; }
        else if (P.press_t == PRESS_VIBRATO) p_vib = pr * 0.14f;
    }

    /* Rock-solid center tuning: micro-drift + micro-wow + subtle vibrato (only if enabled!) */
    float cents = v->drift + wow + lfo * (P.vib_d * v->vib_e + p_vib);
    float semi  = v->pitch + cents * 0.01f;
    /* Strictly octave (0 or +12) on oscillator 2 -> NEVER generates out-of-scale fifths! */
    float o2_s  = (v->archetype == PAD_ETHEREAL || v->archetype == PAD_DIGITAL) ? 12.0f : P.o2_semi;

    float half_det = (P.det_c + p_det) * 0.005f;
    float f1 = 440.0f * fm_exp2f((semi - 69.0f - half_det) * (1.0f / 12.0f));
    float f2 = 440.0f * fm_exp2f((semi - 69.0f + o2_s + half_det) * (1.0f / 12.0f));
    float i1 = fm_clampf(f1 / SR, 0.0002f, 0.45f);
    float i2 = fm_clampf(f2 / SR, 0.0002f, 0.45f);
    float is = 0.5f * i1;

    /* Slow breathing filter LFO gives warm analog movement without touching pitch! */
    float arch_cut = (v->archetype == PAD_ETHEREAL) ? 1.50f
                   : (v->archetype == PAD_DIGITAL)  ? 1.32f
                   : (v->archetype == PAD_BRASS)    ? 1.08f
                   : 0.94f;
    float breathe = filt_lfo * (0.30f + 0.48f * P.motion) * ((vi & 1) ? 1.0f : -0.7f);
    float fc = P.cut_hz * arch_cut * P.tone_mul
             * fm_exp2f((v->pitch - 60.0f) * (0.48f / 12.0f))
             * fm_exp2f(P.env_oct * v->ef * (1.0f - P.bright + P.bright * v->vel) + p_oct + breathe);
    fc = fm_clampf(fc, 38.0f, 14000.0f);
    float g = fm_tanf(3.14159265f * fc / SR);
    float a1a = 1.0f / (1.0f + g * (g + 1.41f)), a2a = g * a1a, a3a = g * a2a;
    float a1b = 1.0f / (1.0f + g * (g + P.res_k)), a2b = g * a1b, a3b = g * a2b;

    float inv_m = 1.0f / (float)m;
    float dea = (v->ea - ea0) * inv_m;
    float vg1 = (0.36f + 0.64f * v->vel) * p_amp * 0.23f;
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

    float pan_shift = pan_lfo * (0.16f + 0.20f * P.motion) * ((vi & 1) ? -1.0f : 1.0f);
    float pan = fm_clampf(PANS[vi] * P.spread + pan_shift, -0.95f, 0.95f);
    float pl = 0.7071f * (1.0f - 0.52f * pan);
    float pr_g = 0.7071f * (1.0f + 0.52f * pan);

    float p1 = v->p1, p2 = v->p2, ps = v->ps;
    float sa1 = v->a1, sb1 = v->b1, sa2 = v->a2, sb2 = v->b2;
    float fm_idx = (0.14f + 0.18f * P.motion + 0.10f * filt_lfo) * (0.4f + 0.6f * v->ef);
    float pwm_w = fm_clampf(P.pw + 0.12f * filt_lfo, 0.20f, 0.80f);

    for (uint32_t j = 0; j < m; j++) {
        p1 += i1; if (p1 >= 1.0f) p1 -= 1.0f;
        p2 += i2; if (p2 >= 1.0f) p2 -= 1.0f;
        ps += is; if (ps >= 1.0f) ps -= 1.0f;

        float x;
        if (v->archetype == PAD_DIGITAL) {
            /* Clean 2:1 octave harmonic FM digital glass (pure in-key overtones, zero clashing fifths!) */
            float mod = fm_sin_turns(p2) * fm_idx;
            float pm = p1 + mod;
            if (pm >= 1.0f) pm -= 1.0f;
            if (pm < 0.0f) pm += 1.0f;
            x = fm_sin_turns(pm) * 0.95f + 0.32f * saw_osc(p1, i1);
        } else if (v->archetype == PAD_ETHEREAL) {
            float o1 = pulse_osc(p1, i1, pwm_w);
            float o2 = 0.58f * fm_sin_turns(p2) + 0.30f * pulse_osc(p2, i2, 0.34f);
            x = o1 + 0.72f * o2;
        } else {
            float o1 = saw_osc(p1, i1);
            float o2 = (P.o2_pulse && v->archetype == PAD_BRASS) ? pulse_osc(p2, i2, pwm_w) : saw_osc(p2, i2);
            float q = ps < 0.5f ? ps : ps - 0.5f;
            float sub = 16.0f * q * (0.5f - q);
            if (ps >= 0.5f) sub = -sub;
            x = o1 + P.o2_lvl * o2 + P.sub * sub;
        }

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
        if (drv > 1.05f && v->archetype != PAD_ETHEREAL) {
            y = fm_tanhf(y * drv) / (1.0f + (drv - 1.0f) * 0.55f);
        }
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
        uint8_t pa = v->pend_arch;
        float pp = v->pend_pitch, pv = v->pend_vel, pf = v->pend_from, pk = v->pend_kg;
        v_fresh(v);
        v_begin(v, pid, pp, pv, pf, pk, pa);
    } else if ((v->rel || v->kill) && v->ea < 0.0005f) {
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
        float lfo = blk_lfo[c], wow = blk_wow[c], flfo = blk_filt_lfo[c], plfo = blk_pan_lfo[c];
        for (int i = 0; i < ENG_NV; i++) {
            if (V[i].on) pad_voice_chunk(&V[i], i, L + off, R + off, m, lfo, wow, flfo, plfo);
        }
    }
}

/* ---------------- Dedicated Atmospheric Melodic Lead Renderer (Exact Tuning, Zero Accidental Glide) ---------------- */

static void lead_trigger(float midi, float vel, float glide_s, uint32_t gate_smp) {
    /* Default (glide_s <= 0.002f): SNAP IMMEDIATELY to exact target pitch!
     * Never accidentally glide across rests or between unrelated phrases! */
    if (!LEAD.active || glide_s <= 0.002f) {
        LEAD.pitch = midi;
        LEAD.glide_k = 1.0f;
        /* Softly dip amplitude if re-articulating from active tail so attack stays crisp & click-free */
        if (LEAD.ea > 0.25f) LEAD.ea = 0.25f;
    } else {
        LEAD.glide_k = 1.0f - fm_expf(-1.0f / (glide_s * SR));
    }
    LEAD.pt = midi;
    LEAD.vel = fm_clampf(vel, 0.1f, 1.0f);
    LEAD.active = 1;
    LEAD.gate = 1;
    LEAD.gate_rem = gate_smp;
    LEAD.age = 0;
    LEAD.vib_e = 0.0f;
    LEAD.ef = 1.0f;
}

static void lead_render(float *dry_l, float *dry_r, float *send_l, float *send_r, uint32_t n) {
    if (!LEAD.active) {
        LEAD.level *= 0.86f;
        return;
    }
    float a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float k_res = 2.0f - 1.50f * (0.24f + 0.26f * P.grit);
    float s_send = 0.62f + 0.34f * P.space;
    float blk_pk = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        if (LEAD.gate && LEAD.gate_rem > 0u) {
            LEAD.gate_rem--;
            if (LEAD.gate_rem == 0u) LEAD.gate = 0;
        }
        if (LEAD.glide_k >= 0.99f) {
            LEAD.pitch = LEAD.pt;
        } else {
            LEAD.pitch += (LEAD.pt - LEAD.pitch) * LEAD.glide_k;
        }
        LEAD.age++;
        /* Subtle tasteful vibrato ONLY on long sustained notes (>0.35s hold), capped at ±5 cents */
        if (LEAD.age > 15500u && LEAD.gate) {
            LEAD.vib_e += 0.00006f;
            if (LEAD.vib_e > 1.0f) LEAD.vib_e = 1.0f;
        }
        if (LEAD.gate) {
            LEAD.ea += (1.0f - LEAD.ea) * 0.0022f; /* smooth ~10 ms attack */
        } else {
            LEAD.ea *= 0.99985f; /* clean singing ~0.45 s release */
        }
        LEAD.ef *= 0.99991f;

        if ((i & 7u) == 0u) {
            float fc = fm_clampf((580.0f + 2100.0f * LEAD.ef + 800.0f * P.intensity) * P.tone_mul, 180.0f, 9200.0f);
            float g = fm_tanf(3.14159265f * fc / SR);
            a1 = 1.0f / (1.0f + g * (g + k_res));
            a2 = g * a1;
            a3 = g * a2;
        }

        float vib = blk_lfo[i >> 5] * (0.05f * LEAD.vib_e); /* max ±5 cents on sustained tail */
        float hz = 440.0f * fm_exp2f((LEAD.pitch + vib - 69.0f) * (1.0f / 12.0f));
        float dt = fm_clampf(hz / SR, 0.0002f, 0.42f);
        /* Symmetric micro-detune around exact pitch (0.0 cents bias!) */
        LEAD.p1 += dt * 0.9990f; if (LEAD.p1 >= 1.0f) LEAD.p1 -= 1.0f;
        LEAD.p2 += dt * 1.0010f; if (LEAD.p2 >= 1.0f) LEAD.p2 -= 1.0f;

        float osc = 0.55f * saw_osc(LEAD.p1, dt) + 0.45f * pulse_osc(LEAD.p2, dt, 0.38f);
        float v3 = osc - LEAD.b1;
        float v1 = a1 * LEAD.a1 + a2 * v3;
        float v2 = LEAD.b1 + a2 * LEAD.a1 + a3 * v3;
        LEAD.a1 = 2.0f * v1 - LEAD.a1; LEAD.b1 = 2.0f * v2 - LEAD.b1;

        float y = fm_tanhf(v2 * (1.08f + 0.75f * P.grit)) * LEAD.ea * LEAD.vel * 0.36f;
        LEAD.pan_ph += 0.14f / SR; if (LEAD.pan_ph >= 1.0f) LEAD.pan_ph -= 1.0f;
        float pan = 0.36f * fm_sin_turns(LEAD.pan_ph);
        float pl = 0.7071f * (1.0f - 0.45f * pan);
        float pr = 0.7071f * (1.0f + 0.45f * pan);

        dry_l[i]  += y * pl;
        dry_r[i]  += y * pr;
        send_l[i] += y * pl * s_send;
        send_r[i] += y * pr * s_send;

        float ay = fm_fabsf(y);
        if (ay > blk_pk) blk_pk = ay;

        if (!LEAD.gate && LEAD.ea < 0.0006f) {
            LEAD.active = 0;
            LEAD.ea = 0.0f;
            break;
        }
    }
    LEAD.a1 = fl_dn(LEAD.a1);
    LEAD.b1 = fl_dn(LEAD.b1);
    LEAD.level += (fm_clampf(blk_pk * 2.6f, 0.0f, 1.0f) - LEAD.level) * 0.25f;
}

/* ---------------- Subtle Unpitched Environmental Texture Layer (100% Key-Safe!) ---------------- */

static void env_sample(float *ol, float *or_, float *send_m, float air_lvl, uint8_t style, float kick_duck) {
    if (air_lvl < 0.01f) { *ol = *or_ = *send_m = 0.0f; return; }
    float nl = rnd_s(&ENV.rng);
    float nr = rnd_s(&ENV.rng);
    ENV.hl_lp += 0.34f * (nl - ENV.hl_lp);
    ENV.hl_hp += 0.06f * (ENV.hl_lp - ENV.hl_hp);
    ENV.hr_lp += 0.34f * (nr - ENV.hr_lp);
    ENV.hr_hp += 0.06f * (ENV.hr_lp - ENV.hr_hp);
    float air_l = (ENV.hl_lp - ENV.hl_hp);
    float air_r = (ENV.hr_lp - ENV.hr_hp);

    ENV.r1 += 0.005f * (nl - ENV.r1);
    ENV.r2 += 0.005f * (ENV.r1 - ENV.r2);
    float rum = ENV.r2 * 13.0f;

    float l = 0.0f, r = 0.0f;
    if (style == STYLE_SAFEHOUSE) {
        /* Warm distant shelter rain hush + occasional soft raindrop tick */
        l = air_l * 0.050f + rum * 0.042f;
        r = air_r * 0.050f + rum * 0.042f;
        if (rnd_u(&ENV.rng) < 0.00016f * air_lvl) {
            for (int i = 0; i < 3; i++) {
                if (ENV.drop_e[i] < 0.01f) {
                    ENV.drop_e[i] = 0.0f;
                    ENV.drop_to[i] = (0.3f + 0.7f * rnd_u(&ENV.rng)) * 0.14f;
                    ENV.drop_pan[i] = rnd_u(&ENV.rng);
                    break;
                }
            }
        }
        for (int i = 0; i < 3; i++) {
            if (ENV.drop_to[i] > 0.0f || ENV.drop_e[i] > 0.0004f) {
                if (ENV.drop_to[i] > 0.0f) {
                    ENV.drop_e[i] += (ENV.drop_to[i] - ENV.drop_e[i]) * 0.05f;
                    if (ENV.drop_e[i] > ENV.drop_to[i] * 0.9f) ENV.drop_to[i] = 0.0f;
                } else {
                    ENV.drop_e[i] *= 0.995f;
                }
                float d = rnd_s(&ENV.rng) * ENV.drop_e[i];
                ENV.drop_hp[i] += 0.34f * (d - ENV.drop_hp[i]);
                ENV.drop_lp[i] += 0.09f * (ENV.drop_hp[i] - ENV.drop_lp[i]);
                float bp = ENV.drop_hp[i] - ENV.drop_lp[i];
                l += bp * (1.0f - ENV.drop_pan[i]);
                r += bp * ENV.drop_pan[i];
            }
        }
    } else if (style == STYLE_NIGHTSTREETS) {
        /* Purely unpitched swirling wet nocturnal city wind/air (zero out-of-key fixed-Hz hum!) */
        ENV.swirl_ph += 0.09f / SR; if (ENV.swirl_ph >= 1.0f) ENV.swirl_ph -= 1.0f;
        float sw = 0.5f + 0.5f * fm_sin_turns(ENV.swirl_ph);
        l = air_l * (0.036f + 0.024f * sw) + rum * 0.050f;
        r = air_r * (0.060f - 0.024f * sw) + rum * 0.050f;
    } else {
        /* KILLZONE: tense industrial sub-reactor air (ducked by kick) */
        l = air_l * 0.028f + rum * 0.068f;
        r = air_r * 0.028f + rum * 0.068f;
    }

    float g = air_lvl * kick_duck;
    *ol = l * g;
    *or_ = r * g;
    *send_m = 0.32f * (*ol + *or_);
}

/* ---------------- Lush Reverb & Delay Helpers ---------------- */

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

static inline float rv_read_interp(int k, float d) {
    uint16_t cap = E.rv_cap[k];
    float pos = (float)E.rv_w[k] + (float)cap - d;
    while (pos >= (float)cap) pos -= (float)cap;
    while (pos < 0.0f) pos += (float)cap;
    uint16_t i0 = (uint16_t)pos;
    uint16_t i1 = (uint16_t)(i0 + 1u >= cap ? 0u : i0 + 1u);
    float fr = pos - (float)i0;
    const int16_t *b = rv_mem + E.rv_off[k];
    return ((float)b[i0] + fr * (float)(b[i1] - b[i0])) * (1.0f / 4096.0f);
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
        uint32_t cap = (uint32_t)((float)RV_BASE[i] * 2.28f) + 16u;
        if (off + cap > RV_POOL) cap = RV_POOL - off;
        E.rv_off[i] = (uint16_t)off;
        E.rv_cap[i] = (uint16_t)cap;
        E.rv_w[i] = 0;
        E.rv_len[i] = (float)RV_BASE[i];
        E.rv_lp[i] = 0.0f;
        E.rv_g[i] = 0.85f;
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
    pad_bed_release();
    bw_bass_release(&BAS);
    LEAD.gate = 0;
    bw_rhythm_set_style(&RHY, pr->style, pr->root_midi, pr->scale);
    bw_clock_set_bpm(&CLK, pr->bpm_x10);
    bw_clock_set_swing(&CLK, pr->swing_pct);
    bw_guitar_set_mode(&GTR, pr->gtr_mode);
    P.preset = T.preset = pi;
    P.style = T.style = pr->style;
    P.pad_type = T.pad_type = pr->pad_type;
    P.pad_alt = T.pad_alt = pr->pad_alt;
    P.bass_mode = T.bass_mode = pr->bass_mode;
    P.gtr_mode = T.gtr_mode = pr->gtr_mode;
    P.o2_semi = T.o2_semi = pr->o2_semi;
}

static void drain_events(void) {
    while (q_r != q_w) {
        ev_t e = Q[q_r & (QN - 1u)];
        plat_cpu2_sync();
        q_r = q_r + 1u;
        switch (e.t) {
        case EV_ON:
            pad_start(e.id, e.a, e.b, e.c, e.old_id > 0 ? k_chk((float)e.old_id * 0.001f) : 0.0f, P.pad_type);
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
            if (!found) pad_start(e.id, e.a, e.b, e.a, 0.0f, P.pad_type);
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
            LEAD.gate = 0;
            break;
        case EV_PANIC:
            for (int i = 0; i < ENG_NV; i++) { V[i].on = 0; V[i].ea = 0.0f; }
            bw_drums_panic(&DRM);
            bw_bass_panic(&BAS);
            bw_guitar_panic(&GTR);
            LEAD.active = 0; LEAD.ea = 0.0f; LEAD.level = 0.0f;
            bw_clock_stop(&CLK);
            E.bed_active = 0; E.bed_n = 0;
            break;
        case EV_TRANS:
            if (e.a8) {
                bw_clock_start(&CLK);
            } else {
                bw_clock_stop(&CLK);
                bw_bass_release(&BAS);
                LEAD.gate = 0;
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
    for (uint32_t i = 0; i < ENG_SCOPE_N; i++) scope_buf[i] = 0;

    LEAD.active = 0; LEAD.gate = 0; LEAD.ea = LEAD.ef = LEAD.level = 0.0f;
    LEAD.a1 = LEAD.b1 = LEAD.p1 = LEAD.p2 = LEAD.pan_ph = 0.0f;
    LEAD.glide_k = 1.0f;

    ENV.rng = 0xE11A5001u;
    ENV.hl_lp = ENV.hl_hp = ENV.hr_lp = ENV.hr_hp = 0.0f;
    ENV.r1 = ENV.r2 = ENV.swirl_ph = 0.0f;
    for (int i = 0; i < 3; i++) ENV.drop_e[i] = ENV.drop_to[i] = ENV.drop_pan[i] = ENV.drop_hp[i] = ENV.drop_lp[i] = 0.0f;

    E.ens_w = 0; E.ens_p1 = 0.0f; E.ens_p2 = 0.0f;
    E.dl_w = 0; E.dl_tap_l = 8000u; E.dl_tap_r = 12000u;
    E.dl_lpl = E.dl_lpr = 0.0f;
    for (int i = 0; i < 4; i++) { E.ap_i[i] = 0; E.bed_ids[i] = 0; E.bed_midi[i] = 0; }
    E.rv_mod = E.rv_dcl = E.rv_dcr = 0.0f;
    E.lfo = E.wow1 = E.wow2 = E.filt_lfo = E.pan_lfo = 0.0f;
    E.lim_env = 0.0f; E.gr_min = 1.0f; E.level = 0.0f; E.pad_level = 0.0f;
    E.gain_s = 0.0f; E.duck = 1.0f; E.duck_on = 0;
    E.vb_w = 0; E.vb_full = 0; E.degrade = 0; E.clean_blocks = 0; E.cur_n = NBLK_USE;
    E.bed_active = 0; E.bed_n = 0; E.bed_next_id = 0;

    init_reverb_layout();

    const preset_t *p0 = &PRESETS[0];
    bw_clock_init(&CLK, p0->bpm_x10, p0->swing_pct, 0xB1AC0001u);
    bw_drums_init(&DRM, 0xD40A0001u);
    bw_bass_init(&BAS);
    bw_guitar_init(&GTR, 0x67A17A01u);
    bw_guitar_set_mode(&GTR, p0->gtr_mode);
    bw_rhythm_init(&RHY, p0->style, p0->root_midi, p0->scale);

    compute_params(&P, 0, p0->m, 0.0f, 0.0f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_AUTO, SOLO_ALL);
    T = P; P_next = P;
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
               float mix_drum, float mix_bass, float mix_gtr, float mix_pad, float mix_fx,
               uint8_t drums_muted, uint8_t quality_mode, uint8_t solo_layer) {
    prm_t tmp;
    compute_params(&tmp, preset, m, tone, vib, press, pamt,
                   mix_drum, mix_bass, mix_gtr, mix_pad, mix_fx, drums_muted, quality_mode, solo_layer);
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
    e->t = EV_QCMD; e->a8 = q_mode; e->b8 = cmd_type; e->id = (int)arg;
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
    if (P.quality_mode == QUAL_FULL) return;
    if (E.degrade < 3u) E.degrade++;
    E.clean_blocks = 0;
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
    out->drums_muted    = RHY.drums_muted;
    out->quality_mode   = P.quality_mode;
    out->solo_layer     = P.solo_layer;
    out->bpm_x10        = CLK.bpm_x10;
    out->swing_pct      = CLK.swing_pct;
    out->bar            = CLK.bar;
    out->beat           = CLK.beat;
    out->step16         = CLK.step16;
    out->phrase_bar     = RHY.phrase_bar;
    out->section        = RHY.section;
    out->call_phase     = RHY.call_phase;
    out->in_fill        = RHY.in_fill;
    out->layers_active  = RHY.layers_active;
    out->degrade        = E.degrade;
    out->rv_freeze      = P.rv_freeze;
    out->pad_voices     = (uint8_t)eng_voices();
    out->last_bass_note = RHY.last_bass_note;
    out->last_lead_note = RHY.last_lead_note;
    out->step_drum_mask = RHY.step_drum_mask;
    out->step_bass_mask = RHY.step_bass_mask;
    out->step_gtr_mask  = RHY.step_gtr_mask;
    out->seed           = CLK.seed;
    out->drum_hits      = DRM.hits;
    out->bass_notes     = BAS.notes;
    out->gtr_plucks     = GTR.plucks;
    out->lead_notes     = RHY.lead_notes;
    out->fills_played   = RHY.fills_played;
    out->sample_count   = CLK.sample_count;
    out->lvl_drum       = DRM.level;
    out->lvl_bass       = BAS.level;
    out->lvl_gtr        = GTR.level;
    out->lvl_pad        = E.pad_level;
    out->lvl_lead       = LEAD.level;
    out->lvl_master     = E.level;
    out->gr_min         = E.gr_min;
    out->tension        = RHY.harm.tension;
    for (int i = 0; i < 8; i++) out->chord_symbol[i] = RHY.harm.chord.symbol[i];
}

void eng_get_scope(int8_t out[ENG_SCOPE_N]) {
    for (uint32_t i = 0; i < ENG_SCOPE_N; i++) out[i] = scope_buf[i];
}

/* ---------------- Main Audio Render Block ---------------- */

static void update_tempo_delay(void) {
    uint32_t tl = bw_clock_ticks_to_samples(&CLK, 48u);
    uint32_t tr = bw_clock_ticks_to_samples(&CLK, 72u);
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

    params_take();
    params_glide();
    clock_cfg_take();
    drain_events();

    int min_deg = 0;
    if (P.quality_mode == QUAL_BALANCED) min_deg = 1;
    else if (P.quality_mode == QUAL_LITE) min_deg = 2;
    else if (P.quality_mode == QUAL_AUTO && !plat_cpu2_on()) min_deg = 1;

    if (P.quality_mode == QUAL_FULL) {
        E.degrade = 0;
    } else {
        if ((int)E.degrade < min_deg) E.degrade = (uint8_t)min_deg;
        if (E.degrade > (uint8_t)min_deg) {
            if (++E.clean_blocks >= 64u) { E.clean_blocks = 0; E.degrade--; }
        }
    }

    bw_rhythm_set_style(&RHY, P.style, RHY.root_midi, RHY.scale);
    bw_rhythm_set_macros(&RHY, P.intensity, P.grit, P.motion, P.space);
    bw_rhythm_set_drums_muted(&RHY, P.drums_muted || P.mix_drum < 0.01f);
    bw_bass_config(&BAS, P.bass_mode, P.grit, P.intensity, P.motion, (P.tone_mul - 1.0f) * 0.5f);
    bw_guitar_set_mode(&GTR, P.gtr_mode);

    /* Subtle analog LFOs: rock-solid pitch (wow <= ±2 cents), rich filter/pan breathing */
    for (uint32_t c = 0; c * CH < n; c++) {
        E.lfo += 4.8f * ((float)CH / SR); if (E.lfo >= 1.0f) E.lfo -= 1.0f;
        E.wow1 += 0.42f * ((float)CH / SR); if (E.wow1 >= 1.0f) E.wow1 -= 1.0f;
        E.wow2 += 0.17f * ((float)CH / SR); if (E.wow2 >= 1.0f) E.wow2 -= 1.0f;
        E.filt_lfo += (0.11f + 0.14f * P.motion) * ((float)CH / SR); if (E.filt_lfo >= 1.0f) E.filt_lfo -= 1.0f;
        E.pan_lfo  += 0.08f * ((float)CH / SR); if (E.pan_lfo >= 1.0f) E.pan_lfo -= 1.0f;

        blk_lfo[c]      = fm_sin_turns(E.lfo);
        blk_wow[c]      = (0.7f * fm_sin_turns(E.wow1) + 0.3f * fm_sin_turns(E.wow2)) * (0.4f + P.grit * 1.4f);
        blk_filt_lfo[c] = fm_sin_turns(E.filt_lfo);
        blk_pan_lfo[c]  = fm_sin_turns(E.pan_lfo);
    }

    /* 2. Sample-accurate musical clock, Harmonic Director & motif arranger */
    bw_clk_event_t evs[8];
    uint32_t nevs = bw_clock_advance(&CLK, n, evs, 8u);
    for (uint32_t k = 0; k < nevs; k++) {
        if (evs[k].flags & BW_EVT_QCMD) {
            if (evs[k].qcmd_type == BW_QCMD_PRESET) {
                apply_preset_now((int)evs[k].qcmd_arg);
            } else if (evs[k].qcmd_type == BW_QCMD_STOP) {
                bw_clock_stop(&CLK);
                bw_bass_release(&BAS);
                LEAD.gate = 0;
                pad_bed_release();
                continue;
            } else if (evs[k].qcmd_type == BW_QCMD_SEED) {
                bw_clock_set_seed(&CLK, (uint32_t)(evs[k].qcmd_arg * 2654435761u) ^ 0xB1AC0001u);
            } else if (evs[k].qcmd_type == BW_QCMD_FILL) {
                bw_rhythm_trigger_fill(&RHY);
            }
        }
        bw_arrange_out_t ao;
        bw_rhythm_on_event(&RHY, &CLK, &evs[k], &DRM, &BAS, &GTR, &ao);
        if (ao.chord_changed) {
            pad_bed_apply(&ao);
        }
        if (ao.lead_trig) {
            lead_trigger((float)ao.lead_midi, ao.lead_vel, ao.lead_glide, ao.lead_gate_smp);
        }
    }

    /* 3. CPU2 pipelined 8-voice Pad render */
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

    /* 4. CPU1 synchronous Drums + Bass + Guitar + independent Lead buses */
    for (uint32_t i = 0; i < n; i++) {
        drum_l[i] = drum_r[i] = 0.0f;
        bass_l[i] = bass_r[i] = 0.0f;
        gtr_l[i]  = gtr_r[i]  = 0.0f;
        lead_l[i] = lead_r[i] = 0.0f;
        send_drm_l[i] = send_drm_r[i] = 0.0f;
        send_bas_l[i] = send_bas_r[i] = 0.0f;
        send_gtr_l[i] = send_gtr_r[i] = 0.0f;
        send_led_l[i] = send_led_r[i] = 0.0f;
    }
    bw_drums_render(&DRM, drum_l, drum_r, send_drm_l, send_drm_r, n, P.grit, P.space, (int)E.degrade);
    bw_bass_render(&BAS, bass_l, bass_r, send_bas_l, send_bas_r, n, P.grit, P.space);
    bw_guitar_render(&GTR, gtr_l, gtr_r, send_gtr_l, send_gtr_r, n, P.grit, P.space, (int)E.degrade);
    lead_render(lead_l, lead_r, send_led_l, send_led_r, n);

    /* Isolated Layer Audition gain gates (SOLO_ALL passes everything; SOLO_* cleanly isolates 1 bus!) */
    uint8_t solo = P.solo_layer;
    float g_drm = (solo == SOLO_ALL || solo == SOLO_DRM) ? P.mix_drum : 0.0f;
    float g_bas = (solo == SOLO_ALL || solo == SOLO_BAS) ? P.mix_bass : 0.0f;
    float g_gtr = (solo == SOLO_ALL || solo == SOLO_GTR) ? P.mix_gtr  : 0.0f;
    float g_pad = (solo == SOLO_ALL || solo == SOLO_PAD) ? P.mix_pad  : 0.0f;
    float g_led = (solo == SOLO_ALL || solo == SOLO_LED) ? P.mix_pad  : 0.0f;
    float g_air = (solo == SOLO_ALL) ? 1.0f : 0.0f;

    /* 5. Update tempo-synced delay & stable FDN reverb geometry */
    update_tempo_delay();
    for (int i = 0; i < 8; i++) {
        float want = fm_clampf((float)RV_BASE[i] * P.rv_size, 360.0f, (float)(E.rv_cap[i] - 12u));
        float d = want - E.rv_len[i];
        if (d > 0.5f) d = 0.5f;
        else if (d < -0.5f) d = -0.5f;
        E.rv_len[i] += d;
        if (P.rv_freeze) {
            E.rv_g[i] = 0.99997f;
        } else {
            float t60 = P.rv_decay > 0.3f ? P.rv_decay : 0.3f;
            E.rv_g[i] = fm_expf(-6.907755f * E.rv_len[i] / (t60 * SR));
            if (E.rv_g[i] > 0.9985f) E.rv_g[i] = 0.9985f;
        }
    }

    const float *PL = E.vb_full ? pad_l[rbuf] : 0;
    const float *PR = E.vb_full ? pad_r[rbuf] : 0;
    float pad_pk = 0.0f, mst_pk = 0.0f;
    float air_lvl = ((CLK.running || eng_voices() > 0) ? P.env_air * P.mix_fx : P.env_air * 0.25f * P.mix_fx) * g_air;

    /* 6. Multi-Bus Spatial FX & Master Mix */
    for (uint32_t i = 0; i < n; i++) {
        float pl = PL ? PL[i] : 0.0f;
        float pr = PR ? PR[i] : 0.0f;

        float duck_k = (solo == SOLO_ALL)
                     ? (1.0f - fm_clampf(DRM.kick_env * (0.14f + 0.26f * P.intensity), 0.0f, 0.44f))
                     : 1.0f;
        pl *= duck_k * g_pad;
        pr *= duck_k * g_pad;

        /* Lush, pitch-clean Juno-grade 3-Tap Dual-LFO Ensemble Chorus (<= ±4.2 cents Doppler!) */
        if (E.degrade < 2u && P.ens > 0.02f && g_pad > 0.001f) {
            uint32_t ew = E.ens_w;
            ens_buf[ew] = 0.5f * (pl + pr);
            E.ens_w = (ew + 1u) & ENS_MASK;
            E.ens_p1 += 0.32f / SR; if (E.ens_p1 >= 1.0f) E.ens_p1 -= 1.0f;
            E.ens_p2 += 1.45f / SR; if (E.ens_p2 >= 1.0f) E.ens_p2 -= 1.0f;

            float tap[3];
            int ntaps = (E.degrade == 0u) ? 3 : 1;
            for (int t = 0; t < ntaps; t++) {
                float ph1 = E.ens_p1 + (float)t * 0.333333f; if (ph1 >= 1.0f) ph1 -= 1.0f;
                float ph2 = E.ens_p2 + (float)t * 0.333333f; if (ph2 >= 1.0f) ph2 -= 1.0f;
                float dly = 320.0f + 38.0f * fm_sin_turns(ph1) + 5.0f * fm_sin_turns(ph2);
                float pos = (float)ew + (float)ENS_N - dly;
                if (pos >= (float)ENS_N) pos -= (float)ENS_N;
                uint32_t i0 = (uint32_t)pos & ENS_MASK;
                uint32_t i1 = (i0 + 1u) & ENS_MASK;
                float fr = pos - (float)(uint32_t)pos;
                tap[t] = ens_buf[i0] + fr * (ens_buf[i1] - ens_buf[i0]);
            }
            if (ntaps == 3) {
                pl = pl * (1.0f - 0.34f * P.ens) + P.ens * (tap[0] + 0.5f * tap[1]) * 0.78f;
                pr = pr * (1.0f - 0.34f * P.ens) + P.ens * (tap[2] + 0.5f * tap[1]) * 0.78f;
            } else {
                pl += P.ens * tap[0] * 0.48f;
                pr -= P.ens * tap[0] * 0.48f;
            }
        }
        float ap = fm_maxf(fm_fabsf(pl), fm_fabsf(pr));
        if (ap > pad_pk) pad_pk = ap;

        float env_l = 0.0f, env_r = 0.0f, env_send = 0.0f;
        env_sample(&env_l, &env_r, &env_send, air_lvl, P.style, duck_k);

        /* Respect solo isolation on spatial FX sends too! */
        float s_l = send_drm_l[i] * g_drm + send_bas_l[i] * g_bas + send_gtr_l[i] * g_gtr + send_led_l[i] * g_led;
        float s_r = send_drm_r[i] * g_drm + send_bas_r[i] * g_bas + send_gtr_r[i] * g_gtr + send_led_r[i] * g_led;
        float fx_in_l = (pl * 0.85f + s_l) * P.mix_fx;
        float fx_in_r = (pr * 0.85f + s_r) * P.mix_fx;

        float dl_out_l = 0.0f, dl_out_r = 0.0f;
        if (P.dl_mix > 0.005f) {
            uint32_t dw = E.dl_w;
            float rl = (float)dl_l[(dw - E.dl_tap_l) & DL_MASK] * (1.0f / 18200.0f);
            float rr = (float)dl_r[(dw - E.dl_tap_r) & DL_MASK] * (1.0f / 18200.0f);
            E.dl_lpl += 0.25f * (rl - E.dl_lpl);
            E.dl_lpr += 0.25f * (rr - E.dl_lpr);
            dl_l[dw] = dl_q16(fx_in_l + E.dl_lpr * P.dl_fb);
            dl_r[dw] = dl_q16(fx_in_r + E.dl_lpl * P.dl_fb);
            E.dl_w = (dw + 1u) & DL_MASK;
            dl_out_l = E.dl_lpl * P.dl_mix * 0.88f;
            dl_out_r = E.dl_lpr * P.dl_mix * 0.88f;
        }

        float rv_out_l = 0.0f, rv_out_r = 0.0f;
        if (P.rv_mix > 0.01f) {
            float x = P.rv_freeze ? 0.0f : (0.5f * (fx_in_l + fx_in_r) * 0.72f + 0.38f * (dl_out_l + dl_out_r) + env_send);
            uint32_t ap_off = 0;
            for (int a = 0; a < 4; a++) {
                uint16_t len = AP_LEN[a];
                uint16_t idx = E.ap_i[a];
                float d = ap_buf[ap_off + idx];
                float v = x - 0.62f * d;
                ap_buf[ap_off + idx] = v;
                x = d + 0.62f * v;
                if (++idx >= len) idx = 0;
                E.ap_i[a] = idx;
                ap_off += len;
            }

            /* Ultra-subtle reverb shimmer (<= 0.25 cents Doppler -> crystal-clear pitch!) */
            float mod_s = 0.0f;
            if (E.degrade < 2u) {
                E.rv_mod += 0.23f / SR;
                if (E.rv_mod >= 1.0f) E.rv_mod -= 1.0f;
                mod_s = fm_sin_turns(E.rv_mod) * 2.0f;
            }

            float y[8], sum = 0.0f;
            for (int k = 0; k < 8; k++) {
                float yy;
                if (E.degrade < 2u && (k == 1 || k == 4 || k == 6)) {
                    yy = rv_read_interp(k, E.rv_len[k] + (k == 4 ? -mod_s : mod_s));
                } else {
                    uint16_t cap = E.rv_cap[k];
                    int32_t r = (int32_t)E.rv_w[k] - (int32_t)E.rv_len[k];
                    while (r < 0) r += (int32_t)cap;
                    yy = (float)rv_mem[E.rv_off[k] + (uint16_t)r] * (1.0f / 4096.0f);
                }
                if (!P.rv_freeze) {
                    E.rv_lp[k] += (1.0f - P.rv_damp) * (yy - E.rv_lp[k]);
                    yy = E.rv_lp[k];
                }
                y[k] = yy;
                sum += yy;
            }
            float h_sub = 0.25f * sum;
            for (int k = 0; k < 8; k++) {
                float fb = (y[k] - h_sub) * E.rv_g[k] + ((k & 1) ? -x : x) * 0.85f;
                uint16_t w = E.rv_w[k];
                rv_mem[E.rv_off[k] + w] = rv_q16(fb);
                if (++w >= E.rv_cap[k]) w = 0;
                E.rv_w[k] = w;
            }

            float wl = 0.45f * (y[0] - y[2] + y[4] + y[6]);
            float wr = 0.45f * (y[1] + y[3] - y[5] + y[7]);
            E.rv_dcl += 0.008f * (wl - E.rv_dcl);
            E.rv_dcr += 0.008f * (wr - E.rv_dcr);
            rv_out_l = (wl - E.rv_dcl) * P.rv_mix * 1.44f;
            rv_out_r = (wr - E.rv_dcr) * P.rv_mix * 1.44f;
        }

        float l = drum_l[i] * g_drm + bass_l[i] * g_bas + gtr_l[i] * g_gtr + lead_l[i] * g_led
                + pl + env_l + dl_out_l + rv_out_l;
        float r = drum_r[i] * g_drm + bass_r[i] * g_bas + gtr_r[i] * g_gtr + lead_r[i] * g_led
                + pr + env_r + dl_out_r + rv_out_r;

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

        if (l > 0.85f) l = 0.85f + 0.15f * fm_tanhf((l - 0.85f) * 6.0f);
        else if (l < -0.85f) l = -0.85f + 0.15f * fm_tanhf((l + 0.85f) * 6.0f);
        if (r > 0.85f) r = 0.85f + 0.15f * fm_tanhf((r - 0.85f) * 6.0f);
        else if (r < -0.85f) r = -0.85f + 0.15f * fm_tanhf((r + 0.85f) * 6.0f);

        float mp = fm_maxf(fm_fabsf(l), fm_fabsf(r));
        if (mp > mst_pk) mst_pk = mp;

        if ((i & 3u) == 0u) {
            uint32_t si = i >> 2;
            if (si < ENG_SCOPE_N) {
                float mono_s = 0.5f * (l + r);
                int sv = (int)(mono_s * 120.0f);
                if (sv > 127) sv = 127;
                else if (sv < -127) sv = -127;
                scope_buf[si] = (int8_t)sv;
            }
        }

        E.gain_s += (gain - E.gain_s) * 0.004f;
        float dtgt = E.duck_on ? 0.0f : 1.0f;
        E.duck += (dtgt - E.duck) * 0.004f;
        float sc = E.gain_s * E.duck;

        lr[i * 2u]      = (int32_t)(l * sc);
        lr[i * 2u + 1u] = (int32_t)(r * sc);
    }

    for (int k = 0; k < 8; k++) E.rv_lp[k] = fl_dn(E.rv_lp[k]);
    E.dl_lpl = fl_dn(E.dl_lpl);
    E.dl_lpr = fl_dn(E.dl_lpr);
    E.rv_dcl = fl_dn(E.rv_dcl);
    E.rv_dcr = fl_dn(E.rv_dcr);
    E.lim_env = fl_dn(E.lim_env);
    E.pad_level += (fm_clampf(pad_pk * 1.9f, 0.0f, 1.0f) - E.pad_level) * 0.24f;
    E.level     += (fm_clampf(mst_pk * 1.25f, 0.0f, 1.0f) - E.level) * 0.20f;

    if (pipelined) {
        if (plat_cpu2_wait() != 0) pad_voices_render(wbuf);
        E.vb_w ^= 1u;
        E.vb_full = 1;
    }
}
