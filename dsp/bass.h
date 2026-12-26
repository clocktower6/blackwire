/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Resource-efficient monophonic bass engine for BLACKWIRE:
 *   - Sub-bass (pure fundamental + warm sub harmonic)
 *   - Clean synth bass (polyBLEP saw + sub through punchy 24 dB TPT SVF)
 *   - Distorted industrial bass (dual detuned saw/pulse + acidic SVF + asymmetric drive w/ sub preservation)
 *   - Sample-accurate sub-block triggers, sample-accurate gate length (rhythmic pulses), accent & glide. */
#pragma once
#include <stdint.h>

enum {
    BASS_SUB   = 0,
    BASS_CLEAN = 1,
    BASS_IND   = 2,
    BASS_NMODES = 3
};

typedef struct {
    uint8_t  active;
    uint8_t  gate;
    uint8_t  mode;          /* BASS_SUB / BASS_CLEAN / BASS_IND */
    uint8_t  accent;
    uint16_t delay;         /* sample offset inside current block before pending trigger fires */
    uint32_t gate_rem;      /* remaining gate samples before auto-release (0 = manual/sustained) */

    float    pitch;         /* current MIDI pitch (smoothed by glide) */
    float    pt;            /* target MIDI pitch */
    float    glide_k;       /* per-sample glide coeff */
    float    vel;           /* 0..1 */
    float    cutoff_base;   /* base cutoff Hz */
    float    env_oct;       /* filter envelope octave sweep */
    float    res;           /* filter resonance 0..0.85 */

    float    p1, p2, ps;    /* osc1 saw, osc2 saw/pulse, sub sine */
    float    ea, ef;        /* amp & filter envelopes */
    float    ka_a, kd_a, kr_a;
    float    kd_f;
    float    a1, b1, a2, b2; /* cascaded 24 dB TPT SVF state */

    /* Pending delayed note */
    uint8_t  pend;
    uint8_t  p_mode, p_accent, p_slide;
    float    p_pitch, p_vel;
    uint32_t p_gate_smp;

    float    level;         /* smoothed meter 0..1 */
    uint32_t notes;         /* note trigger counter (for tests) */
} bw_bass_t;

void bw_bass_init(bw_bass_t *b);
void bw_bass_panic(bw_bass_t *b);

/* Configure bass timbre from preset + macros (`grit` 0..1, `intensity` 0..1, `motion` 0..1, `tone` -1..1). */
void bw_bass_config(bw_bass_t *b, uint8_t mode, float grit, float intensity, float motion, float tone);

/* Trigger a bass note at `sample_offset` inside the block.
 * `gate_samples` > 0 automatically releases after that many samples (tight rhythmic pulses).
 * `slide` != 0 glides smoothly from previous pitch without re-attacking click. */
void bw_bass_trigger(bw_bass_t *b, uint16_t sample_offset, float midi_pitch, float vel,
                     uint32_t gate_samples, uint8_t accent, uint8_t slide);

void bw_bass_release(bw_bass_t *b);

/* Render `n` samples into dry (`dry_l/r`) and Space send (`send_l/r`) buffers (ADDs into buffers). */
void bw_bass_render(bw_bass_t *b, float *dry_l, float *dry_r, float *send_l, float *send_r,
                    uint32_t n, float grit, float space);
