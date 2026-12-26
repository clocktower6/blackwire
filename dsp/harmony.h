/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Centralized Harmonic Director for BLACKWIRE Phase 2.1:
 *   - Single source of musical truth shared by Pads, Bass, Guitar, Lead, and Percussion pacing.
 *   - Manages active root, scale/mode, 8-bar deliberate chord progressions (A/B cycles),
 *     minimal-distance voice leading (common-tone retention), tension curve, and upcoming
 *     harmonic change anticipation.
 *   - Guarantees every pitched voice draws from the exact same harmony and scale, with
 *     explicit tracking of chord tones vs diatonic passing tones vs intentional chromatic approaches. */
#pragma once
#include <stdint.h>

enum {
    STYLE_SAFEHOUSE    = 0,  /* peaceful, melancholic, warm, slow-moving */
    STYLE_NIGHTSTREETS = 1,  /* mysterious, atmospheric, rhythmically cohesive */
    STYLE_KILLZONE     = 2,  /* aggressive, driving, purposeful, riff-centric */
    BW_NSTYLES         = 3
};

enum {
    SEC_BREATHE = 0,         /* bars  0..7 : spacious opening, calm introduction */
    SEC_EMERGE  = 1,         /* bars  8..15: groove & melodic motif establish */
    SEC_DRIVE   = 2,         /* bars 16..23: full arrangement peak & variation */
    SEC_SPACE   = 3,         /* bars 24..31: breakdown / atmospheric breath -> return */
    BW_NSECTIONS = 4
};

enum {
    SC_MINOR = 0,
    SC_DORIAN,
    SC_PHRYGIAN,
    SC_HARM_MINOR,
    SC_MAJOR,
    SC_LYDIAN,
    SC_PENTATONIC,
    SC_ARABIC,
    BW_NSCALES
};

enum {
    CH_TRIAD   = 0,          /* root, 3rd, 5th */
    CH_SEVENTH = 1,          /* root, 3rd, 5th, 7th */
    CH_ADD9    = 2,          /* root, 3rd, 5th, 9th */
    CH_SUS2    = 3,          /* root, 2nd, 5th, 9th */
    CH_POWER5  = 4           /* root, 5th, octave (tight industrial foundation) */
};

/* Active chord state shared across all instruments */
typedef struct {
    int8_t   degree;         /* scale degree of chord root (0..6) */
    uint8_t  flavor;         /* CH_* */
    uint8_t  root_pc;        /* pitch class 0..11 of chord root */
    uint8_t  bass_midi;      /* stable anchor bass MIDI note (33..48) */
    uint8_t  tone_n;         /* active chord tones (3 or 4) */
    uint8_t  tone_pc[4];     /* pitch classes 0..11 of chord tones (root, 3rd/2nd, 5th, 7th/9th/oct) */
    int8_t   tone_deg[4];    /* scale degrees of the 4 chord tones relative to tonic */
    uint8_t  pad_midi[4];    /* voice-led MIDI notes for the Pad bed (smooth common-tone retention) */
    uint8_t  pad_n;          /* number of pad voices to sound (2..4) */
    char     symbol[8];      /* human-readable chord symbol e.g. "Dm9", "Bbmaj7", "E5" */
} bw_chord_t;

typedef struct {
    uint8_t    style;
    uint8_t    root_midi;    /* tonic root MIDI (e.g. 38=D2, 41=F2, 40=E2) */
    uint8_t    scale;        /* SC_* */
    uint8_t    section;      /* SEC_* */
    uint8_t    phrase_bar;   /* 0..7 within 8-bar progression */
    uint32_t   bar;
    uint8_t    prog_bank;    /* 0 = primary A-cycle, 1 = contrasting B-cycle */
    uint8_t    has_prev;     /* 1 after first chord emitted (enables voice leading) */
    uint8_t    chord_changed;/* 1 on bar downbeat where chord changed */
    uint8_t    is_pre_change;/* 1 on the bar immediately preceding a chord change */
    uint8_t    is_cadence;   /* 1 on bars 6..7 resolving back to tonic */
    float      tension;      /* 0.0 (tonic calm) .. 1.0 (cadential peak) */

    bw_chord_t chord;        /* current sounding harmony */

    /* Upcoming chord lookahead so Bass/Guitar/Lead can prepare musical approaches */
    int8_t     next_degree;
    uint8_t    next_root_pc;
    uint8_t    next_bass_midi;
} bw_harmony_t;

extern const char *const BW_SCALE_NAMES[BW_NSCALES];
extern const char *const BW_SECTION_NAMES[BW_NSECTIONS];

/* Core scale math */
int     bw_scale_note(uint8_t root_midi, uint8_t scale, int degree);
int     bw_harmony_in_scale(uint8_t root_midi, uint8_t scale, int midi);
int     bw_harmony_in_chord(const bw_harmony_t *h, int midi);

/* Lifecycle & per-bar harmonic update (called once at step16 == 0 of each bar) */
void    bw_harmony_init(bw_harmony_t *h, uint8_t style, uint8_t root_midi, uint8_t scale);
void    bw_harmony_set_context(bw_harmony_t *h, uint8_t style, uint8_t root_midi, uint8_t scale);
void    bw_harmony_update_bar(bw_harmony_t *h, uint32_t bar, uint8_t section);

/* Instrument query helpers: all instruments pull notes strictly through these! */
int     bw_harmony_chord_note(const bw_harmony_t *h, int tone_idx, int min_midi, int max_midi);
int     bw_harmony_scale_step(const bw_harmony_t *h, int from_midi, int degree_delta);
int     bw_harmony_approach_note(const bw_harmony_t *h, int target_midi, int allow_chromatic,
                                 uint8_t *out_is_chromatic);
