/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Waveguide / Karplus-Strong guitar-like synthesis engine for BLACKWIRE Phase 2:
 *   - 3 independent fractional-delay waveguide strings (down to low D2 = 73.4 Hz).
 *   - Clean ambient guitar plucks (GTR_CLEAN): pick-position comb excitation, warm body LP,
 *     crystal stereo ping-pong delay & expansive reverb send.
 *   - Distorted industrial riffs & sustained tones (GTR_DIST): palm-mute & sustained harmonic
 *     feedback, first-order ADAA asymmetric overdrive, and 4x12 guitar cabinet filter
 *     (95 Hz HP + resonant mid bite + 4.4 kHz speaker roll-off).
 *   - Strictly float32 (zero double, zero libm). */
#pragma once
#include <stdint.h>

#define GTR_NSTRINGS 3
#define GTR_MAX_DLY  720u   /* down to ~62 Hz (B1/C2) at 44,100 Hz with exact intonation */

enum {
    GTR_CLEAN = 0,          /* clean ambient plucked guitar */
    GTR_DRIVE = 1,          /* warm edge-of-breakup nocturnal guitar */
    GTR_DIST  = 2,          /* aggressive distorted industrial riffs & sustained tones */
    GTR_NMODES = 3
};

typedef struct {
    uint8_t  active;
    uint8_t  palm_mute;     /* 1 = tight palm-muted chug, 0 = open ringing / sustained */
    uint8_t  sustain_on;    /* 1 = gentle harmonic bow/feedback sustain for singing tones */
    uint16_t delay;         /* sub-block sample-accurate trigger offset */
    uint32_t gate_rem;      /* remaining sustain samples before natural damping */

    float    buf[GTR_MAX_DLY];
    uint16_t w;
    uint16_t dly_int;       /* integer waveguide delay samples */
    float    ap_c;          /* 1st-order Thiran allpass fractional delay coeff */
    float    ap_x1, ap_y1;  /* Thiran allpass state */
    float    lp_z;          /* string loop damping 1-pole state */
    float    dc_z;          /* post-loop output DC blocker (outside resonant loop -> zero low-note detune) */
    float    fb_gain;       /* loop decay feedback */
    float    damp;          /* loop LP damping (0.15 bright .. 0.62 muted) */
    float    vel;
    float    pan;
    float    env;           /* post-string envelope tracker */
    float    sust_ph;       /* harmonic feedback exciter phase */
    float    sust_inc;      /* fundamental phase increment */

    /* Pending delayed pluck */
    uint8_t  pend;
    uint8_t  p_mute, p_sust;
    float    p_midi, p_vel, p_bright, p_pan;
    uint32_t p_gate;
} bw_gtr_string_t;

typedef struct {
    bw_gtr_string_t s[GTR_NSTRINGS];
    uint8_t  mode;          /* GTR_CLEAN / GTR_DRIVE / GTR_DIST */
    uint8_t  rr;            /* round-robin string index */
    uint32_t rng;
    /* ADAA asymmetric drive state & 4x12 cabinet filter */
    float    adaa_x1;
    float    adaa_F1;
    float    cab_hp;
    float    cab_lp1, cab_bp1;
    float    cab_lp2;
    /* Telemetry */
    float    level;
    uint32_t plucks;
} bw_guitar_t;

void bw_guitar_init(bw_guitar_t *g, uint32_t seed);
void bw_guitar_panic(bw_guitar_t *g);
void bw_guitar_set_mode(bw_guitar_t *g, uint8_t mode);

/* Pluck a guitar string at `sample_offset` into the current block.
 * `midi_pitch`: ~38..84 (D2..C6); `bright`: 0..1 pick sharpness; `palm_mute`: 0/1;
 * `sustain`: 0/1 (sustained feedback tone); `gate_smp`: hold duration in samples. */
void bw_guitar_pluck(bw_guitar_t *g, uint16_t sample_offset, float midi_pitch, float vel,
                     float bright, uint8_t palm_mute, uint8_t sustain, uint32_t gate_smp, float pan);

/* Render `n` samples into dry (`dry_l/r`) and Space send (`send_l/r`) buffers (ADDs into buffers). */
void bw_guitar_render(bw_guitar_t *g, float *dry_l, float *dry_r, float *send_l, float *send_r,
                      uint32_t n, float grit, float space, int degrade);
