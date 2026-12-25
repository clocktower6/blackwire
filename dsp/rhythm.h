/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Generative cyberpunk rhythm and scale-aware bass pattern engine for BLACKWIRE.
 *
 * Design principles:
 *   - 8-bar phrase grammar (anchor bars 0..2, turnaround bar 3, evolved B-phrase bars 4..6, fill bar 7)
 *     so patterns maintain strong musical identity without becoming purely random or 1-bar monotonous loops.
 *   - Seeded deterministic variation via bw_hashf(seed, ...): reproducible in automated tests.
 *   - Driven continuously by the 4 primary macros (INTENSITY, GRIT, MOTION, SPACE) and 3 style archetypes
 *     (SAFEHOUSE, NIGHTSTREETS, KILLZONE). */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "drums.h"
#include "bass.h"

enum {
    STYLE_SAFEHOUSE    = 0,  /* soft atmospheric, minimal brushed/deep perc, subtle sub anchor */
    STYLE_NIGHTSTREETS = 1,  /* moody mid-tempo pads, hypnotic bass pulse, restrained groove */
    STYLE_KILLZONE     = 2,  /* aggressive industrial stomp, metallic perc, distorted riff bass */
    BW_NSTYLES         = 3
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

typedef struct {
    uint8_t style;           /* STYLE_* */
    uint8_t root_midi;       /* bass root MIDI note (e.g. 36..48 = C2..C3) */
    uint8_t scale;           /* SC_* */
    float   intensity;       /* 0..1 (K1 INTENSITY) */
    float   grit;            /* 0..1 (K2 GRIT) */
    float   motion;          /* 0..1 (K3 MOTION) */
    float   space;           /* 0..1 (K4 SPACE) */
    uint8_t force_fill;      /* manual fill request for current/next beat 3-4 */

    /* Telemetry for UI & deterministic tests */
    uint16_t step_drum_mask; /* 16-bit mask of drum activity seen in current bar */
    uint16_t step_bass_mask; /* 16-bit mask of bass activity seen in current bar */
    uint8_t  last_step16;
    uint8_t  phrase_bar;     /* 0..7 */
    uint8_t  in_fill;
    uint32_t fills_played;
    uint8_t  last_bass_note;
} bw_rhythm_t;

extern const char *const BW_SCALE_NAMES[BW_NSCALES];

/* Snap/map a scale degree (-7..+14) from `root_midi` into the active scale. */
int bw_scale_note(uint8_t root_midi, uint8_t scale, int degree);

void bw_rhythm_init(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_style(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_macros(bw_rhythm_t *r, float intensity, float grit, float motion, float space);
void bw_rhythm_trigger_fill(bw_rhythm_t *r);

/* Evaluate one sample-accurate clock event and trigger drum/bass voices directly inside eng_render(). */
void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass);
