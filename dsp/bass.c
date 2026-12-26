/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "bass.h"
#include "fastmath.h"

#define BASS_SR     44100.0f
#define BASS_INV_SR (1.0f / 44100.0f)

static inline float bass_dn(float x) {
    return (x > -1e-15f && x < 1e-15f) ? 0.0f : x;
}

static inline float bass_blep(float t, float dt) {
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static inline float bass_saw(float p, float dt) {
    return 2.0f * p - 1.0f - bass_blep(p, dt);
}

static inline float bass_pulse(float p, float dt, float pw) {
    float p2 = p + pw;
    if (p2 >= 1.0f) p2 -= 1.0f;
    return 0.5f * (bass_saw(p, dt) - bass_saw(p2, dt));
}

static inline float bass_decay_k(float ms) {
    if (ms < 2.0f) ms = 2.0f;
    return fm_expf(-6.907755f / (ms * 44.1f));
}

void bw_bass_init(bw_bass_t *b) {
    b->active = 0;
    b->gate = 0;
    b->mode = BASS_CLEAN;
    b->accent = 0;
    b->delay = 0;
    b->gate_rem = 0;
    b->pitch = 36.0f;
    b->pt = 36.0f;
    b->glide_k = 0.002f;
    b->vel = 0.0f;
    b->cutoff_base = 180.0f;
    b->env_oct = 2.6f;
    b->res = 0.25f;
    b->p1 = b->p2 = b->ps = 0.0f;
    b->ea = b->ef = 0.0f;
    b->ka_a = 0.012f;
    b->kd_a = bass_decay_k(420.0f);
    b->kr_a = bass_decay_k(95.0f);
    b->kd_f = bass_decay_k(170.0f);
    b->a1 = b->b1 = b->a2 = b->b2 = 0.0f;
    b->pend = 0;
    b->level = 0.0f;
    b->notes = 0;
}

void bw_bass_panic(bw_bass_t *b) {
    b->active = 0;
    b->gate = 0;
    b->pend = 0;
    b->gate_rem = 0;
    b->ea = b->ef = 0.0f;
    b->a1 = b->b1 = b->a2 = b->b2 = 0.0f;
    b->level = 0.0f;
}

void bw_bass_config(bw_bass_t *b, uint8_t mode, float grit, float intensity, float motion, float tone) {
    b->mode = mode < BASS_NMODES ? mode : BASS_CLEAN;
    float tmul = fm_exp2f(tone * 0.9f);
    if (b->mode == BASS_SUB) {
        b->cutoff_base = (85.0f + 95.0f * intensity + 80.0f * grit) * tmul;
        b->env_oct = 1.2f + 1.0f * grit;
        b->res = 0.08f + 0.12f * grit;
        b->kd_f = bass_decay_k(190.0f + 120.0f * (1.0f - motion));
        b->kr_a = bass_decay_k(130.0f);
    } else if (b->mode == BASS_CLEAN) {
        b->cutoff_base = (140.0f + 220.0f * intensity + 160.0f * grit) * tmul;
        b->env_oct = 2.2f + 1.6f * motion;
        b->res = 0.22f + 0.28f * grit;
        b->kd_f = bass_decay_k(115.0f + 130.0f * (1.0f - motion));
        b->kr_a = bass_decay_k(85.0f);
    } else { /* BASS_IND */
        b->cutoff_base = (210.0f + 360.0f * intensity + 340.0f * grit) * tmul;
        b->env_oct = 2.8f + 1.8f * intensity;
        b->res = 0.36f + 0.34f * grit;
        b->kd_f = bass_decay_k(95.0f + 90.0f * (1.0f - motion));
        b->kr_a = bass_decay_k(65.0f);
    }
    b->cutoff_base = fm_clampf(b->cutoff_base, 55.0f, 3200.0f);
    b->res = fm_clampf(b->res, 0.05f, 0.78f);
}

static void arm_bass(bw_bass_t *b, float midi_pitch, float vel, uint32_t gate_smp, uint8_t accent, uint8_t slide) {
    float p = fm_clampf(midi_pitch, 24.0f, 64.0f);
    if (!b->active || !slide) {
        b->pitch = p;
        b->ea = fm_maxf(b->ea, 0.02f); /* keep smooth phase continuity, no click */
        b->ef = accent ? 1.15f : 0.92f;
    } else {
        b->ef = fm_maxf(b->ef, accent ? 0.95f : 0.65f);
    }
    b->pt = p;
    b->glide_k = slide ? 0.0024f : 1.0f; /* exact instant pitch by default; tight ~28ms only on deliberate slides */
    b->vel = fm_clampf(vel, 0.05f, 1.0f);
    b->accent = accent ? 1u : 0u;
    b->gate = 1;
    b->active = 1;
    b->gate_rem = gate_smp;
    b->notes++;
}

void bw_bass_trigger(bw_bass_t *b, uint16_t sample_offset, float midi_pitch, float vel,
                     uint32_t gate_samples, uint8_t accent, uint8_t slide) {
    if (sample_offset == 0u) {
        b->pend = 0;
        arm_bass(b, midi_pitch, vel, gate_samples, accent, slide);
    } else {
        b->pend = 1;
        b->delay = sample_offset;
        b->p_pitch = midi_pitch;
        b->p_vel = vel;
        b->p_gate_smp = gate_samples;
        b->p_accent = accent;
        b->p_slide = slide;
    }
}

void bw_bass_release(bw_bass_t *b) {
    b->gate = 0;
    b->gate_rem = 0;
}

void bw_bass_render(bw_bass_t *b, float *dry_l, float *dry_r, float *send_l, float *send_r,
                    uint32_t n, float grit, float space) {
    if (!b->active && !b->pend) {
        b->level *= 0.85f;
        return;
    }

    float block_peak = 0.0f;
    /* Industrial/clean grit drive + clean sub-fundamental preservation */
    float drive = (b->mode == BASS_IND) ? (2.2f + grit * 4.2f)
                : (b->mode == BASS_CLEAN) ? (1.0f + grit * 2.4f)
                : (1.0f + grit * 1.1f);
    float inv_drive = 1.0f / (1.0f + (drive - 1.0f) * 0.42f);
    float sub_keep = (b->mode == BASS_SUB) ? 0.82f : (b->mode == BASS_CLEAN) ? 0.48f : 0.38f;
    float space_send = (b->mode == BASS_SUB) ? (0.04f * space) : (0.10f * space);

    /* Update SVF coefficients every 8 samples (0.18 ms: fast & smooth without per-sample tanf cost) */
    float a1a = 0.0f, a2a = 0.0f, a3a = 0.0f;
    float a1b = 0.0f, a2b = 0.0f, a3b = 0.0f;
    float kb = 2.0f - 1.85f * b->res;

    for (uint32_t i = 0; i < n; i++) {
        if (b->pend) {
            if (b->delay == 0u) {
                b->pend = 0;
                arm_bass(b, b->p_pitch, b->p_vel, b->p_gate_smp, b->p_accent, b->p_slide);
            } else {
                b->delay--;
            }
        }
        if (!b->active) continue;

        if (b->gate && b->gate_rem > 0u) {
            b->gate_rem--;
            if (b->gate_rem == 0u) b->gate = 0;
        }

        /* Exact pitch lock unless explicit slide was requested */
        if (b->glide_k >= 0.99f) {
            b->pitch = b->pt;
        } else {
            b->pitch += (b->pt - b->pitch) * b->glide_k;
        }
        if (b->gate) {
            b->ea += (1.05f - b->ea) * b->ka_a;
            if (b->ea > 1.0f) b->ea = 1.0f;
        } else {
            b->ea *= b->kr_a;
        }
        b->ef *= b->kd_f;

        if ((i & 7u) == 0u) {
            float fc = b->cutoff_base * fm_exp2f(b->env_oct * b->ef * (b->accent ? 1.25f : 0.95f));
            fc = fm_clampf(fc, 45.0f, 11000.0f);
            float g = fm_tanf(3.14159265f * fc * BASS_INV_SR);
            a1a = 1.0f / (1.0f + g * (g + 1.41f));
            a2a = g * a1a;
            a3a = g * a2a;
            a1b = 1.0f / (1.0f + g * (g + kb));
            a2b = g * a1b;
            a3b = g * a2b;
        }

        float hz = 440.0f * fm_exp2f((b->pitch - 69.0f) * (1.0f / 12.0f));
        float dt = fm_clampf(hz * BASS_INV_SR, 0.0002f, 0.25f);
        /* Symmetric micro-detune around exact fundamental (0.0 cents center bias) */
        float det = (b->mode == BASS_IND) ? 0.0018f : 0.0009f;
        float dt1 = dt * (1.0f - det);
        float dt2 = dt * (1.0f + det);

        b->p1 += dt1;
        if (b->p1 >= 1.0f) b->p1 -= 1.0f;
        b->p2 += dt2;
        if (b->p2 >= 1.0f) b->p2 -= 1.0f;
        b->ps += dt; /* exact fundamental sine (0.0 cents bias) */
        if (b->ps >= 1.0f) b->ps -= 1.0f;

        float sub = fm_sin_turns(b->ps);
        float osc = 0.0f;
        if (b->mode == BASS_SUB) {
            float saw1 = bass_saw(b->p1, dt);
            osc = 0.72f * sub + 0.28f * saw1 * (0.25f + 0.75f * grit);
        } else if (b->mode == BASS_CLEAN) {
            float saw1 = bass_saw(b->p1, dt);
            float pls2 = bass_pulse(b->p2, dt2, 0.36f);
            osc = 0.56f * saw1 + 0.24f * pls2 + 0.38f * sub;
        } else { /* BASS_IND */
            float saw1 = bass_saw(b->p1, dt);
            float saw2 = bass_saw(b->p2, dt2);
            float pls2 = bass_pulse(b->p2, dt2, 0.28f);
            osc = 0.52f * saw1 + 0.35f * saw2 + 0.28f * pls2;
        }

        /* 24 dB cascaded TPT SVF */
        float v3 = osc - b->b1;
        float v1 = a1a * b->a1 + a2a * v3;
        float v2 = b->b1 + a2a * b->a1 + a3a * v3;
        b->a1 = 2.0f * v1 - b->a1;
        b->b1 = 2.0f * v2 - b->b1;

        v3 = v2 - b->b2;
        v1 = a1b * b->a2 + a2b * v3;
        v2 = b->b2 + a2b * b->a2 + a3b * v3;
        b->a2 = 2.0f * v1 - b->a2;
        b->b2 = 2.0f * v2 - b->b2;

        float body = v2;
        /* Asymmetric distortion + clean sub preservation for tight industrial punch */
        if (drive > 1.05f) {
            float bias = (b->mode == BASS_IND) ? (0.14f + 0.16f * grit) : 0.05f;
            body = (fm_tanhf(body * drive + bias) - fm_tanhf(bias)) * inv_drive;
        }
        float out = (body * (1.0f - sub_keep * 0.45f) + sub * sub_keep * 0.52f)
                  * b->ea * b->vel * (b->accent ? 0.74f : 0.62f);

        /* Mono-centered tight bass bus */
        dry_l[i] += out;
        dry_r[i] += out;
        if (space_send > 0.001f) {
            float mid_s = (out - sub * sub_keep * 0.45f * b->ea * b->vel) * space_send;
            send_l[i] += mid_s;
            send_r[i] += mid_s;
        }

        float ay = fm_fabsf(out);
        if (ay > block_peak) block_peak = ay;

        if (!b->gate && b->ea < 0.0005f) {
            b->active = 0;
            b->ea = 0.0f;
        }
    }

    b->a1 = bass_dn(b->a1);
    b->b1 = bass_dn(b->b1);
    b->a2 = bass_dn(b->a2);
    b->b2 = bass_dn(b->b2);
    b->level += (fm_clampf(block_peak * 1.6f, 0.0f, 1.0f) - b->level) * 0.25f;
}
