/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "drums.h"
#include "drum_transients.h"
#include "fastmath.h"

#define DRM_SR 44100.0f
#define DRM_INV_SR (1.0f / 44100.0f)

static inline float drm_dn(float x) {
    return (x > -1e-15f && x < 1e-15f) ? 0.0f : x;
}

static inline float drm_noise(bw_drums_t *d) {
    uint32_t x = d->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    d->rng = x;
    return (float)(int32_t)x * (1.0f / 2147483648.0f);
}

static inline float drm_decay_coeff(float ms) {
    if (ms < 1.5f) ms = 1.5f;
    /* ~-60 dB (0.001) in ms -> exp(-6.907755 / (ms * 44.1)) */
    return fm_expf(-6.907755f / (ms * 44.1f));
}

void bw_drums_init(bw_drums_t *d, uint32_t seed) {
    for (int i = 0; i < DRM_NVOICES; i++) {
        bw_drum_voice_t *v = &d->v[i];
        v->active = 0;
        v->choking = 0;
        v->delay = 0;
        v->pend = 0;
        v->env = v->env2 = v->env_atk = 0.0f;
        v->phase = v->phase2 = 0.0f;
        v->lp1 = v->bp1 = v->hp1 = 0.0f;
        v->tr = 0;
        v->tr_len = v->tr_pos = 0;
    }
    for (int i = 0; i < 6; i++) d->hat_ph[i] = (float)i * 0.17f;
    d->rng = seed ? seed : 0x51A7F00Du;
    d->kick_env = 0.0f;
    d->level = 0.0f;
    d->hits = 0;
}

void bw_drums_panic(bw_drums_t *d) {
    for (int i = 0; i < DRM_NVOICES; i++) {
        d->v[i].active = 0;
        d->v[i].choking = 0;
        d->v[i].pend = 0;
        d->v[i].env = 0.0f;
        d->v[i].env2 = 0.0f;
    }
    d->kick_env = 0.0f;
    d->level = 0.0f;
}

static void arm_voice(bw_drums_t *d, int id, float vel, float tone, float dec, float pan) {
    bw_drum_voice_t *v = &d->v[id];
    v->active = 1;
    v->choking = 0;
    v->vel = fm_clampf(vel, 0.02f, 1.0f);
    v->tone = fm_clampf(tone, 0.0f, 1.0f);
    v->decay_mul = fm_clampf(dec, 0.35f, 2.2f);
    v->pan = fm_clampf(pan, -1.0f, 1.0f);
    v->env = 1.0f;
    v->env2 = 1.0f;
    v->env_atk = 0.0f;
    v->phase = 0.0f;
    v->phase2 = 0.0f;
    v->tr = 0;
    v->tr_len = 0;
    v->tr_pos = 0;
    v->tr_lvl = 0.0f;
    d->hits++;

    switch (id) {
    case DRM_KICK_DEEP:
        v->freq  = 135.0f + 55.0f * v->tone;
        v->f_end = 39.0f + 12.0f * v->tone;
        v->f_k   = drm_decay_coeff(28.0f);
        v->d_k   = drm_decay_coeff((280.0f + 180.0f * (1.0f - v->tone)) * v->decay_mul);
        v->d_k2  = drm_decay_coeff(16.0f);
        v->tr = bw_tr_kick_click;
        v->tr_len = BW_TR_KICK_CLICK_LEN;
        v->tr_lvl = 0.24f + 0.18f * v->tone;
        v->pan = 0.0f;  /* sub kick always mono centered */
        break;

    case DRM_KICK_IND:
        v->freq  = 290.0f + 120.0f * v->tone;
        v->f_end = 44.0f + 14.0f * v->tone;
        v->f_k   = drm_decay_coeff(22.0f);
        v->d_k   = drm_decay_coeff((220.0f + 130.0f * v->decay_mul));
        v->d_k2  = drm_decay_coeff(42.0f);
        v->tr = bw_tr_ind_kick;
        v->tr_len = BW_TR_IND_KICK_LEN;
        v->tr_lvl = 0.48f + 0.22f * v->tone;
        v->pan = 0.0f;
        break;

    case DRM_SNARE:
        v->freq  = 210.0f + 65.0f * v->tone;
        v->f_end = 132.0f + 35.0f * v->tone;
        v->f_k   = drm_decay_coeff(18.0f);
        v->d_k   = drm_decay_coeff(115.0f * v->decay_mul);  /* tonal body */
        v->d_k2  = drm_decay_coeff((155.0f + 95.0f * v->tone) * v->decay_mul);  /* wire noise */
        v->tr = bw_tr_snare_snap;
        v->tr_len = BW_TR_SNARE_SNAP_LEN;
        v->tr_lvl = 0.45f;
        break;

    case DRM_BRUSH:
        /* Soft brushed ambient percussion: gentle rise then airy tail */
        v->freq  = 1100.0f + 1600.0f * v->tone;
        v->f_end = 310.0f;
        v->d_k   = drm_decay_coeff((130.0f + 110.0f * v->tone) * v->decay_mul);
        v->d_k2  = drm_decay_coeff(45.0f);
        v->env_atk = 0.0f;
        break;

    case DRM_HAT_C:
        v->d_k = drm_decay_coeff((26.0f + 38.0f * v->tone) * v->decay_mul);
        /* Auto-choke open hat cleanly */
        if (d->v[DRM_HAT_O].active) d->v[DRM_HAT_O].choking = 1;
        break;

    case DRM_HAT_O:
        v->d_k = drm_decay_coeff((190.0f + 180.0f * v->tone) * v->decay_mul);
        break;

    case DRM_METAL:
        v->freq  = 420.0f + 680.0f * v->tone;
        v->f_end = v->freq * 1.4142f;   /* inharmonic modulator ratio */
        v->d_k   = drm_decay_coeff((160.0f + 220.0f * v->decay_mul));
        v->d_k2  = drm_decay_coeff(60.0f);
        v->tr = bw_tr_metal_clang;
        v->tr_len = BW_TR_METAL_CLANG_LEN;
        v->tr_lvl = 0.42f;
        break;

    case DRM_IMPACT:
        v->freq  = 175.0f + 90.0f * v->tone;
        v->f_end = 52.0f;
        v->f_k   = drm_decay_coeff(55.0f);
        v->d_k   = drm_decay_coeff((380.0f + 280.0f * v->decay_mul));
        v->d_k2  = drm_decay_coeff(140.0f);
        v->tr = bw_tr_mech_impact;
        v->tr_len = BW_TR_MECH_IMPACT_LEN;
        v->tr_lvl = 0.65f;
        break;

    case DRM_TEX:
        /* Noise-based transitional texture (steam breath / filtered riser) */
        v->freq  = 380.0f + 1100.0f * v->tone;
        v->f_end = 2600.0f + 2400.0f * v->tone;
        v->d_k   = drm_decay_coeff((420.0f + 480.0f * v->decay_mul));
        v->env_atk = 0.0f;
        break;
    }
}

void bw_drums_trigger(bw_drums_t *d, int voice_id, uint16_t sample_offset,
                      float vel, float tone, float decay_mul, float pan) {
    if (voice_id < 0 || voice_id >= DRM_NVOICES) return;
    bw_drum_voice_t *v = &d->v[voice_id];
    if (sample_offset == 0u) {
        v->pend = 0;
        arm_voice(d, voice_id, vel, tone, decay_mul, pan);
    } else {
        v->pend = 1;
        v->delay = sample_offset;
        v->p_vel = vel;
        v->p_tone = tone;
        v->p_decay = decay_mul;
        v->p_pan = pan;
    }
}

/* 6 inharmonic square ratios for metallic hi-hats (classic industrial/808 metallic cluster) */
static const float HAT_INC[6] = {
    263.0f / DRM_SR,
    400.0f / DRM_SR,
    421.0f / DRM_SR,
    474.0f / DRM_SR,
    587.0f / DRM_SR,
    845.0f / DRM_SR
};

void bw_drums_render(bw_drums_t *d, float *dry_l, float *dry_r, float *send_l, float *send_r,
                     uint32_t n, float grit, float space, int degrade) {
    const float choke_k = drm_decay_coeff(3.5f);
    const float drive = 1.0f + grit * 2.4f;
    const float inv_drive = 1.0f / (1.0f + grit * 0.9f);
    const float space_send = 0.16f + space * 0.55f;

    float block_peak = 0.0f;
    int active_hats = d->v[DRM_HAT_C].active || d->v[DRM_HAT_O].active ||
                      d->v[DRM_HAT_C].pend   || d->v[DRM_HAT_O].pend;

    for (uint32_t i = 0; i < n; i++) {
        /* Fire any sample-accurate pending triggers on this exact frame */
        for (int id = 0; id < DRM_NVOICES; id++) {
            bw_drum_voice_t *v = &d->v[id];
            if (v->pend) {
                if (v->delay == 0u) {
                    v->pend = 0;
                    arm_voice(d, id, v->p_vel, v->p_tone, v->p_decay, v->p_pan);
                    if (id == DRM_HAT_C || id == DRM_HAT_O) active_hats = 1;
                } else {
                    v->delay--;
                }
            }
        }

        float metal_hat = 0.0f;
        if (active_hats) {
            int n_osc = degrade >= 2 ? 3 : 6;
            float sum = 0.0f;
            for (int k = 0; k < n_osc; k++) {
                float p = d->hat_ph[k] + HAT_INC[k];
                if (p >= 1.0f) p -= 1.0f;
                d->hat_ph[k] = p;
                sum += (p < 0.5f) ? 1.0f : -1.0f;
            }
            metal_hat = sum * (1.0f / (float)n_osc);
        }

        float dl = 0.0f, dr = 0.0f;
        float sl = 0.0f, sr = 0.0f;
        float k_inst = 0.0f;

        for (int id = 0; id < DRM_NVOICES; id++) {
            bw_drum_voice_t *v = &d->v[id];
            if (!v->active) continue;

            /* Read compact original transient ROM if still in attack window */
            float tr_s = 0.0f;
            if (v->tr && v->tr_pos < v->tr_len) {
                tr_s = (float)v->tr[v->tr_pos++] * (1.0f / 127.0f) * v->tr_lvl;
            }

            float y = 0.0f;
            float send_amt = 0.0f;

            switch (id) {
            case DRM_KICK_DEEP: {
                v->freq = v->f_end + (v->freq - v->f_end) * v->f_k;
                v->phase += v->freq * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float body = fm_sin_turns(v->phase);
                /* Gentle 2nd-harmonic warmth scaled by grit */
                float warm = fm_tanhf((body * (1.25f + grit * 0.9f) + tr_s * 1.1f)) * 0.88f;
                y = warm * v->env * v->vel * 0.92f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                float ay = fm_fabsf(y);
                if (ay > k_inst) k_inst = ay;
                send_amt = 0.0f; /* dry mono kick */
                break;
            }

            case DRM_KICK_IND: {
                v->freq = v->f_end + (v->freq - v->f_end) * v->f_k;
                v->phase += v->freq * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float raw = fm_sin_turns(v->phase) + 0.30f * fm_sin_turns(v->phase * 2.0f) * v->env2 + tr_s * 1.35f;
                /* Industrial asymmetric saturation + punch */
                float sat = fm_tanhf((raw * (2.1f + grit * 2.6f)) + 0.12f * grit) - 0.10f * grit;
                y = sat * v->env * v->vel * 0.86f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                float ay = fm_fabsf(y);
                if (ay > k_inst) k_inst = ay;
                send_amt = 0.04f * space; /* trace industrial room air only */
                break;
            }

            case DRM_SNARE: {
                v->freq = v->f_end + (v->freq - v->f_end) * v->f_k;
                v->phase += v->freq * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float body = fm_sin_turns(v->phase) * v->env * 0.52f;
                float nz = drm_noise(d);
                /* 2-pole SVF bandpass/highpass for snare wires */
                float f = 0.24f + 0.26f * v->tone;
                v->lp1 += f * v->bp1;
                float hp = nz - v->lp1 - 0.75f * v->bp1;
                v->bp1 += f * hp;
                float wires = (0.65f * v->bp1 + 0.35f * hp) * v->env2 * 0.72f;
                float raw = body + wires + tr_s;
                y = fm_tanhf(raw * (1.15f + grit * 1.9f)) * v->vel * 0.76f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                send_amt = 0.32f * space_send;
                break;
            }

            case DRM_BRUSH: {
                /* Soft attack ramp (~9 ms) -> airy filtered noise brush + soft woody tap */
                v->env_atk += (1.0f - v->env_atk) * 0.0045f;
                float nz = drm_noise(d);
                float f = 0.18f + 0.24f * v->tone;
                v->lp1 += f * v->bp1;
                float hp = nz - v->lp1 - 0.90f * v->bp1;
                v->bp1 += f * hp;
                v->phase += v->f_end * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float tap = fm_sin_turns(v->phase) * v->env2 * 0.18f;
                y = (v->bp1 * 0.62f + tap) * v->env_atk * v->env * v->vel * 0.65f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                send_amt = 0.55f * space_send;
                break;
            }

            case DRM_HAT_C:
            case DRM_HAT_O: {
                float nz = drm_noise(d);
                float mix = 0.62f * metal_hat + 0.38f * nz;
                /* Crisp 1-pole + SVF high-pass */
                v->hp1 += 0.55f * (mix - v->hp1);
                float hp = mix - v->hp1;
                float f = 0.42f + 0.28f * v->tone;
                v->lp1 += f * v->bp1;
                float hp2 = hp - v->lp1 - 0.70f * v->bp1;
                v->bp1 += f * hp2;
                float raw = (0.55f * hp2 + 0.45f * v->bp1) * (1.0f + grit * 0.8f);
                y = fm_tanhf(raw) * v->env * v->vel * (id == DRM_HAT_O ? 0.42f : 0.36f);
                v->env *= (v->choking ? choke_k : v->d_k);
                send_amt = (id == DRM_HAT_O ? 0.28f : 0.14f) * space_send;
                break;
            }

            case DRM_METAL: {
                /* 2-op inharmonic FM pipe/anvil + resonant BP */
                v->phase2 += v->f_end * DRM_INV_SR;
                if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
                float mod = fm_sin_turns(v->phase2) * (1.8f + 2.2f * grit) * v->env2;
                v->phase += v->freq * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float p = v->phase + mod * 0.18f;
                p -= (float)(int)p;
                if (p < 0.0f) p += 1.0f;
                float fm_sig = fm_sin_turns(p) * 0.55f + tr_s;
                float f = 0.18f + 0.35f * v->tone;
                v->lp1 += f * v->bp1;
                float hp = fm_sig - v->lp1 - 0.42f * v->bp1;
                v->bp1 += f * hp;
                y = fm_tanhf((0.6f * v->bp1 + 0.4f * fm_sig) * (1.1f + grit * 1.4f)) * v->env * v->vel * 0.56f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                send_amt = 0.65f * space_send;
                break;
            }

            case DRM_IMPACT: {
                /* Heavy mechanical/hydraulic slam: dropping FM thud + latch transient */
                v->freq = v->f_end + (v->freq - v->f_end) * v->f_k;
                v->phase2 += (v->freq * 2.37f) * DRM_INV_SR;
                if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
                v->phase += v->freq * DRM_INV_SR;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float mod = fm_sin_turns(v->phase2) * 0.28f * v->env2;
                float p = v->phase + mod;
                if (p >= 1.0f) p -= 1.0f;
                if (p < 0.0f) p += 1.0f;
                float raw = fm_sin_turns(p) * 0.65f + tr_s * 1.25f;
                y = fm_tanhf(raw * (1.6f + grit * 1.8f)) * v->env * v->vel * 0.78f;
                v->env *= v->d_k;
                v->env2 *= v->d_k2;
                send_amt = 0.85f * space_send;
                break;
            }

            case DRM_TEX: {
                /* Sweeping resonant noise riser / steam transition */
                v->env_atk += (1.0f - v->env_atk) * 0.00045f; /* ~50 ms rise */
                float nz = drm_noise(d);
                float sweep = v->freq + (v->f_end - v->freq) * (1.0f - v->env);
                float f = fm_clampf(sweep * (6.283185f * DRM_INV_SR), 0.03f, 0.72f);
                v->lp1 += f * v->bp1;
                float hp = nz - v->lp1 - 0.52f * v->bp1;
                v->bp1 += f * hp;
                y = v->bp1 * v->env_atk * v->env * v->vel * 0.58f;
                v->env *= v->d_k;
                send_amt = 0.95f * space_send;
                break;
            }
            }

            /* Stereo pan + bus accumulation */
            float pl = 0.7071f * (1.0f - 0.5f * v->pan);
            float pr = 0.7071f * (1.0f + 0.5f * v->pan);
            dl += y * pl;
            dr += y * pr;
            if (send_amt > 0.001f) {
                sl += y * pl * send_amt;
                sr += y * pr * send_amt;
            }

            /* Auto-retire quiet voices */
            float floor_e = (id == DRM_SNARE) ? (v->env > v->env2 ? v->env : v->env2) : v->env;
            if (floor_e < 0.0005f && v->tr_pos >= v->tr_len) {
                v->active = 0;
                v->choking = 0;
                v->lp1 = drm_dn(v->lp1);
                v->bp1 = drm_dn(v->bp1);
                v->hp1 = drm_dn(v->hp1);
            }
        }

        /* Drum bus glue saturation (keeps punch without hard digital clipping) */
        if (grit > 0.05f) {
            dl = fm_tanhf(dl * drive) * inv_drive;
            dr = fm_tanhf(dr * drive) * inv_drive;
        }

        dry_l[i]  += dl;
        dry_r[i]  += dr;
        send_l[i] += sl;
        send_r[i] += sr;

        /* Track kick envelope for subtle pad ducking */
        if (k_inst > d->kick_env) d->kick_env += (k_inst - d->kick_env) * 0.08f;
        else d->kick_env *= 0.9994f;

        float pk = fm_maxf(fm_fabsf(dl), fm_fabsf(dr));
        if (pk > block_peak) block_peak = pk;
    }

    /* Flush denormals once per block */
    for (int id = 0; id < DRM_NVOICES; id++) {
        d->v[id].lp1 = drm_dn(d->v[id].lp1);
        d->v[id].bp1 = drm_dn(d->v[id].bp1);
        d->v[id].hp1 = drm_dn(d->v[id].hp1);
    }
    d->kick_env = drm_dn(d->kick_env);
    d->level += (fm_clampf(block_peak * 1.4f, 0.0f, 1.0f) - d->level) * 0.25f;
}
