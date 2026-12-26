/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "guitar.h"
#include "fastmath.h"

#define GTR_SR     44100.0f
#define GTR_INV_SR (1.0f / 44100.0f)

static inline float gtr_dn(float x) {
    return (x > -1e-15f && x < 1e-15f) ? 0.0f : x;
}

static inline float gtr_noise(bw_guitar_t *g) {
    uint32_t x = g->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g->rng = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

/* Smooth float32 antiderivative of soft-clipper f(x) = x / sqrt(1 + x^2):
 * F(x) = sqrt(1 + x^2) - 1  (fast, exact algebraic ADAA, zero log/cosh overflow!).
 * Derivative f(x) saturates smoothly to +-1 with warm tube-like harmonic roll-off. */
static inline float fast_sqrtf(float x) {
    if (x <= 0.0f) return 0.0f;
    /* 2 Newton-Raphson iterations from log2/exp2 seed -> ~22-bit float32 accuracy */
    float y = fm_exp2f(0.5f * fm_log2f(x));
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    return y;
}

static inline float adaa_F(float x) {
    return fast_sqrtf(1.0f + x * x) - 1.0f;
}

static inline float adaa_f(float x) {
    return x / fast_sqrtf(1.0f + x * x);
}

static inline float adaa_drive(bw_guitar_t *g, float x) {
    float F0 = adaa_F(x);
    float dx = x - g->adaa_x1;
    float y;
    if (fm_fabsf(dx) > 1e-4f) {
        y = (F0 - g->adaa_F1) / dx;
    } else {
        y = adaa_f(0.5f * (x + g->adaa_x1));
    }
    g->adaa_x1 = x;
    g->adaa_F1 = F0;
    return y;
}

static inline float fast_atanf(float u) {
    /* Accurate float32 atan approximation for |u| <= 1 (<= 0.005 rad error) */
    float a = fm_fabsf(u);
    if (a <= 1.0f) {
        return u / (1.0f + 0.28f * u * u);
    }
    float inv = 1.0f / u;
    float r = inv / (1.0f + 0.28f * inv * inv);
    return (u > 0.0f ? 1.5707963f : -1.5707963f) - r;
}

void bw_guitar_init(bw_guitar_t *g, uint32_t seed) {
    for (int i = 0; i < GTR_NSTRINGS; i++) {
        bw_gtr_string_t *s = &g->s[i];
        s->active = 0;
        s->pend = 0;
        s->w = 0;
        s->dly_int = 200u;
        s->ap_c = 0.0f;
        s->ap_x1 = s->ap_y1 = 0.0f;
        s->lp_z = s->dc_z = 0.0f;
        s->env = 0.0f;
        s->sust_ph = 0.0f;
        s->sust_inc = 0.004f;
        for (uint32_t k = 0; k < GTR_MAX_DLY; k++) s->buf[k] = 0.0f;
    }
    g->mode = GTR_CLEAN;
    g->rr = 0;
    g->rng = seed ? seed : 0x67A17A01u;
    g->adaa_x1 = 0.0f;
    g->adaa_F1 = 0.0f;
    g->cab_hp = g->cab_lp1 = g->cab_bp1 = g->cab_lp2 = 0.0f;
    g->level = 0.0f;
    g->plucks = 0;
}

void bw_guitar_panic(bw_guitar_t *g) {
    for (int i = 0; i < GTR_NSTRINGS; i++) {
        g->s[i].active = 0;
        g->s[i].pend = 0;
        g->s[i].env = 0.0f;
        for (uint32_t k = 0; k < GTR_MAX_DLY; k++) g->s[i].buf[k] = 0.0f;
    }
    g->level = 0.0f;
}

void bw_guitar_set_mode(bw_guitar_t *g, uint8_t mode) {
    g->mode = mode < GTR_NMODES ? mode : GTR_CLEAN;
}

static void arm_string(bw_guitar_t *g, bw_gtr_string_t *s, float midi, float vel,
                       float bright, uint8_t mute, uint8_t sust, uint32_t gate_smp, float pan) {
    midi = fm_clampf(midi, 36.0f, 86.0f); /* C2 .. D6 */
    float hz = 440.0f * fm_exp2f((midi - 69.0f) * (1.0f / 12.0f));
    float period = GTR_SR / hz;

    /* Damping & feedback tuned for natural acoustic/electric decay vs tight industrial palm mute */
    if (mute) {
        s->damp = 0.50f;
        s->fb_gain = 0.962f;
    } else if (sust) {
        s->damp = 0.22f + 0.14f * (1.0f - bright);
        s->fb_gain = 0.9965f;
    } else {
        s->damp = 0.16f + 0.26f * (1.0f - bright);
        float norm_p = fm_clampf((midi - 40.0f) * (1.0f / 40.0f), 0.0f, 1.0f);
        s->fb_gain = 0.9950f - 0.0040f * norm_p;
    }

    /* Exact phase delay of 1-pole loop lowpass H(z) = (1-a)/(1 - a*z^-1) at fundamental omega:
     *   tau_lp = (1/omega) * atan( (a*sin(omega)) / (1 - a*cos(omega)) ) */
    float f_norm = hz * GTR_INV_SR;
    float omega  = 6.2831853f * f_norm;
    float sw     = fm_sinf(omega);
    float cw     = fm_cosf(omega);
    float a      = s->damp;
    float denom  = 1.0f - a * cw;
    float tau_lp = (omega > 1e-4f && denom > 1e-4f)
                 ? (fast_atanf((a * sw) / denom) / omega)
                 : (a / (1.0f - a));

    /* Split remaining delay into integer ring buffer delay D + 1st-order Thiran allpass delta in [0.5, 1.5) */
    float rem = fm_clampf(period - tau_lp, 12.5f, (float)(GTR_MAX_DLY - 4u));
    int32_t d_int = (int32_t)(rem - 0.5f);
    if (d_int < 12) d_int = 12;
    if (d_int >= (int32_t)(GTR_MAX_DLY - 2u)) d_int = (int32_t)(GTR_MAX_DLY - 2u);
    float frac = rem - (float)d_int; /* in [0.5, 1.5) -> unconditionally stable Thiran allpass */
    float ap_c = (1.0f - frac) / (1.0f + frac);

    uint32_t N = (uint32_t)d_int;
    s->active = 1;
    s->palm_mute = mute ? 1u : 0u;
    s->sustain_on = sust ? 1u : 0u;
    s->dly_int = (uint16_t)N;
    s->ap_c = ap_c;
    s->ap_x1 = 0.0f;
    s->ap_y1 = 0.0f;
    s->gate_rem = gate_smp;
    s->vel = fm_clampf(vel, 0.08f, 1.0f);
    s->pan = fm_clampf(pan, -1.0f, 1.0f);
    s->env = 1.0f;
    s->w = (uint16_t)N;
    s->lp_z = s->dc_z = 0.0f;
    s->sust_ph = 0.0f;
    s->sust_inc = f_norm;

    /* Synthesize pick-position comb-filtered burst directly into the string buffer:
     * low-pass shaped noise + fundamental warmth + pick-position cancellation */
    float lp = 0.0f;
    float p_cut = 0.22f + 0.62f * fm_clampf(bright, 0.0f, 1.0f);
    uint32_t pick_d = (uint32_t)((float)N * (mute ? 0.14f : 0.23f));
    if (pick_d < 2u) pick_d = 2u;
    if (pick_d >= N) pick_d = N - 1u;

    float mean = 0.0f;
    for (uint32_t i = 0; i < N; i++) {
        float nz = gtr_noise(g);
        lp += p_cut * (nz - lp);
        float body = 0.28f * fm_sin_turns((float)i / (float)N);
        s->buf[i] = (lp * 0.74f + body) * s->vel;
        mean += s->buf[i];
    }
    mean /= (float)N;
    for (uint32_t i = 0; i < N; i++) s->buf[i] -= mean;
    for (uint32_t i = N; i > pick_d; i--) {
        s->buf[i - 1u] -= 0.42f * s->buf[i - 1u - pick_d];
    }
    /* Re-zero DC after pick comb so feedback loop stays cleanly centered with zero DC drift */
    mean = 0.0f;
    for (uint32_t i = 0; i < N; i++) mean += s->buf[i];
    mean /= (float)N;
    for (uint32_t i = 0; i < N; i++) s->buf[i] -= mean;
    for (uint32_t i = N; i < GTR_MAX_DLY; i++) s->buf[i] = 0.0f;
    g->plucks++;
}

void bw_guitar_pluck(bw_guitar_t *g, uint16_t sample_offset, float midi_pitch, float vel,
                     float bright, uint8_t palm_mute, uint8_t sustain, uint32_t gate_smp, float pan) {
    int pick = -1;
    for (int i = 0; i < GTR_NSTRINGS; i++) {
        if (!g->s[i].active && !g->s[i].pend) { pick = i; break; }
    }
    if (pick < 0) {
        pick = (int)(g->rr++ % GTR_NSTRINGS);
    }
    bw_gtr_string_t *s = &g->s[pick];
    if (sample_offset == 0u) {
        s->pend = 0;
        arm_string(g, s, midi_pitch, vel, bright, palm_mute, sustain, gate_smp, pan);
    } else {
        s->pend = 1;
        s->delay = sample_offset;
        s->p_midi = midi_pitch;
        s->p_vel = vel;
        s->p_bright = bright;
        s->p_mute = palm_mute;
        s->p_sust = sustain;
        s->p_gate = gate_smp;
        s->p_pan = pan;
    }
}

void bw_guitar_render(bw_guitar_t *g, float *dry_l, float *dry_r, float *send_l, float *send_r,
                      uint32_t n, float grit, float space, int degrade) {
    int max_s = (degrade >= 2) ? 2 : GTR_NSTRINGS;
    int any = 0;
    for (int i = 0; i < max_s; i++) {
        if (g->s[i].active || g->s[i].pend) { any = 1; break; }
    }
    if (!any) {
        g->level *= 0.86f;
        return;
    }

    float mode_drv = (g->mode == GTR_DIST)  ? (5.2f + grit * 9.0f)
                   : (g->mode == GTR_DRIVE) ? (1.7f + grit * 3.4f)
                   : (1.0f + grit * 0.9f);
    float space_send = (g->mode == GTR_CLEAN) ? (0.48f + 0.48f * space)
                     : (g->mode == GTR_DRIVE) ? (0.34f + 0.40f * space)
                     : (0.14f + 0.24f * space);

    float block_pk = 0.0f;

    for (uint32_t i = 0; i < n; i++) {
        float sum_l = 0.0f, sum_r = 0.0f;
        float dist_bus = 0.0f;

        for (int k = 0; k < max_s; k++) {
            bw_gtr_string_t *s = &g->s[k];
            if (s->pend) {
                if (s->delay == 0u) {
                    s->pend = 0;
                    arm_string(g, s, s->p_midi, s->p_vel, s->p_bright, s->p_mute, s->p_sust, s->p_gate, s->p_pan);
                } else {
                    s->delay--;
                }
            }
            if (!s->active) continue;

            /* Integer ring-buffer read + 1st-order Thiran allpass fractional delay (flat unity magnitude) */
            int32_t ri = (int32_t)s->w - (int32_t)s->dly_int;
            if (ri < 0) ri += (int32_t)GTR_MAX_DLY;
            float rd = s->buf[ri];
            float ap = s->ap_c * rd + s->ap_x1 - s->ap_c * s->ap_y1;
            s->ap_x1 = rd;
            s->ap_y1 = ap;

            /* String loop damping 1-pole LP (phase delay exactly compensated in arm_string) */
            s->lp_z += (1.0f - s->damp) * (ap - s->lp_z);
            float loop_v = s->lp_z;

            /* Gate release & optional sustained harmonic feedback */
            float fb = s->fb_gain;
            float exc = 0.0f;
            if (s->gate_rem > 0u) {
                s->gate_rem--;
                if (s->sustain_on) {
                    s->sust_ph += s->sust_inc;
                    if (s->sust_ph >= 1.0f) s->sust_ph -= 1.0f;
                    exc = (0.008f * fm_sin_turns(s->sust_ph) + 0.004f * fm_sin_turns(s->sust_ph * 2.0f)) * s->vel;
                }
            } else {
                fb *= s->palm_mute ? 0.94f : 0.992f;
            }

            float next_v = loop_v * fb + exc;
            if (next_v > 1.5f) next_v = 1.5f;
            else if (next_v < -1.5f) next_v = -1.5f;
            s->buf[s->w] = next_v;
            if (++s->w >= GTR_MAX_DLY) s->w = 0u;

            /* Output DC blocker outside resonant loop so low strings stay dead-on pitch */
            s->dc_z += 0.003f * (loop_v - s->dc_z);
            float flt = loop_v - s->dc_z;

            float ay = fm_fabsf(flt);
            s->env = ay > s->env ? s->env + (ay - s->env) * 0.1f : s->env * 0.9993f;
            if (s->env < 0.0004f && s->gate_rem == 0u) {
                s->active = 0;
                continue;
            }

            if (g->mode == GTR_DIST) {
                dist_bus += flt;
            } else {
                float pl = 0.7071f * (1.0f - 0.55f * s->pan);
                float pr = 0.7071f * (1.0f + 0.55f * s->pan);
                sum_l += flt * pl;
                sum_r += flt * pr;
            }
        }

        float ol = 0.0f, or_ = 0.0f;
        if (g->mode == GTR_DIST) {
            /* High-pass before overdrive tightens industrial low-end chug (no mud!) */
            g->cab_hp += 0.015f * (dist_bus - g->cab_hp);
            float pre = (dist_bus - g->cab_hp) * mode_drv + 0.18f;
            float drv = (degrade >= 2) ? fm_tanhf(pre) : adaa_drive(g, pre);
            /* Remove asymmetric DC shift */
            float drv_dc = (degrade >= 2) ? fm_tanhf(0.18f) : adaa_f(0.18f);
            drv -= drv_dc;

            /* 4x12 Cabinet EQ: resonant mid-bite (~1.7 kHz) + speaker LP roll-off (~4.2 kHz) */
            g->cab_lp1 += 0.24f * g->cab_bp1;
            float hp1 = drv - g->cab_lp1 - 0.85f * g->cab_bp1;
            g->cab_bp1 += 0.24f * hp1;
            float cab = 0.62f * g->cab_lp1 + 0.42f * g->cab_bp1;
            g->cab_lp2 += 0.48f * (cab - g->cab_lp2);
            float out = g->cab_lp2 * 0.52f;
            /* Slight stereo spread via direct + subtle filtered width */
            ol  = out * 0.96f;
            or_ = out * 1.04f;
        } else if (g->mode == GTR_DRIVE) {
            float l1 = fm_tanhf(sum_l * mode_drv * 0.6f) * 0.72f;
            float r1 = fm_tanhf(sum_r * mode_drv * 0.6f) * 0.72f;
            ol = l1;
            or_ = r1;
        } else {
            /* Clean ambient guitar: crystal clarity */
            ol  = sum_l * 0.85f;
            or_ = sum_r * 0.85f;
        }

        dry_l[i]  += ol;
        dry_r[i]  += or_;
        send_l[i] += ol * space_send;
        send_r[i] += or_ * space_send;

        float pk = fm_maxf(fm_fabsf(ol), fm_fabsf(or_));
        if (pk > block_pk) block_pk = pk;
    }

    for (int k = 0; k < GTR_NSTRINGS; k++) {
        g->s[k].lp_z  = gtr_dn(g->s[k].lp_z);
        g->s[k].dc_z  = gtr_dn(g->s[k].dc_z);
        g->s[k].ap_x1 = gtr_dn(g->s[k].ap_x1);
        g->s[k].ap_y1 = gtr_dn(g->s[k].ap_y1);
    }
    g->cab_hp  = gtr_dn(g->cab_hp);
    g->cab_lp1 = gtr_dn(g->cab_lp1);
    g->cab_bp1 = gtr_dn(g->cab_bp1);
    g->cab_lp2 = gtr_dn(g->cab_lp2);
    g->level += (fm_clampf(block_pk * 1.7f, 0.0f, 1.0f) - g->level) * 0.24f;
}
