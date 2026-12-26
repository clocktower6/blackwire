/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Hybrid percussion engine for BLACKWIRE:
 *   - Real-time float32 synthesis (per-sample pitch/amp envelopes, 2-op FM, 6-osc metallic hats,
 *     state-variable filtered noise) layered with compact original 8-bit transient ROM tables in XIP flash.
 *   - Sample-accurate sub-block trigger offsets (zero 256-frame block jitter).
 *   - Separate dry/punchy bus + Space reverb/delay send bus (kicks stay dry and mono-tight). */
#pragma once
#include <stdint.h>

enum {
    DRM_KICK_DEEP = 0,   /* warm sub-heavy atmospheric/moody kick */
    DRM_KICK_IND  = 1,   /* aggressive distorted industrial stomp */
    DRM_SNARE     = 2,   /* crisp/crushed electronic-industrial snare */
    DRM_BRUSH     = 3,   /* soft brushed ambient percussion */
    DRM_HAT_C     = 4,   /* closed hi-hat (chokes DRM_HAT_O) */
    DRM_HAT_O     = 5,   /* open hi-hat */
    DRM_METAL     = 6,   /* inharmonic metallic perc / pipe clang */
    DRM_IMPACT    = 7,   /* heavy mechanical / hydraulic slam */
    DRM_TEX       = 8,   /* noise-based transitional texture / riser / steam */
    DRM_NVOICES   = 9
};

typedef struct {
    uint8_t  active;
    uint8_t  choking;
    uint16_t delay;      /* sample offset before trigger fires within block */
    float    vel;        /* 0..1 */
    float    tone;       /* 0..1 timbral/pitch brightness */
    float    decay_mul;  /* 0.4..2.0 decay length multiplier */
    float    pan;        /* -1..1 */

    /* Oscillator / FM / filter / envelope states */
    float    env;
    float    env2;
    float    env_atk;
    float    phase;
    float    phase2;
    float    freq;
    float    f_end;
    float    f_k;
    float    d_k;
    float    d_k2;
    float    lp1, bp1;   /* 2-pole SVF state */
    float    hp1;        /* 1-pole HP state */

    /* Compact transient ROM playback */
    const int8_t *tr;
    uint16_t tr_len;
    uint16_t tr_pos;
    float    tr_lvl;

    /* Pending delayed trigger parameters */
    uint8_t  pend;
    float    p_vel, p_tone, p_decay, p_pan;
} bw_drum_voice_t;

typedef struct {
    bw_drum_voice_t v[DRM_NVOICES];
    uint32_t rng;
    float    hat_ph[6];  /* 6-osc inharmonic metallic cluster shared by closed/open hats */
    float    kick_env;   /* smoothed kick energy 0..1 for optional pad sidechain ducking */
    float    level;      /* smoothed drum bus meter 0..1 */
    uint32_t hits;       /* total drum hits triggered (for deterministic testing) */
} bw_drums_t;

void bw_drums_init(bw_drums_t *d, uint32_t seed);
void bw_drums_panic(bw_drums_t *d);

/* Trigger a percussion voice at `sample_offset` frames into the current block.
 * `vel` in 0..1, `tone` in 0..1 (0.5 default), `decay_mul` in 0.4..2.0 (1.0 default), `pan` in -1..1. */
void bw_drums_trigger(bw_drums_t *d, int voice_id, uint16_t sample_offset,
                      float vel, float tone, float decay_mul, float pan);

/* Render `n` samples into separate dry (`dry_l/r`) and reverb/delay send (`send_l/r`) buffers
 * (buffers are ADDED into, not overwritten). `grit` 0..1, `space` 0..1, `degrade` 0..3. */
void bw_drums_render(bw_drums_t *d, float *dry_l, float *dry_r, float *send_l, float *send_r,
                     uint32_t n, float grit, float space, int degrade);
