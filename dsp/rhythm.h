/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Phase 2 Long-Form Generative Soundtrack Arranger for BLACKWIRE:
 *   - 32-bar macro song arc (4 sections x 8 bars: BREATHE, EMERGE, DRIVE, SPACE/BREAKDOWN)
 *     with layer entrances/exits, tasteful silence, and phrase-level motif evolution.
 *   - Coordinates Drums, Scale-Aware Bass, Waveguide Guitar (clean plucks & distorted riffs),
 *     Slowly Evolving 4-Voice Harmonic Pad Chords, and Sparse Call-and-Response Melodic Lead.
 *   - Works completely independently of percussion (rich evolving soundtrack even with drums muted). */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"

enum {
    STYLE_SAFEHOUSE    = 0,  /* warm, spacious, contemplative */
    STYLE_NIGHTSTREETS = 1,  /* mysterious nocturnal metropolis */
    STYLE_KILLZONE     = 2,  /* aggressive, industrial, guitar-driven */
    BW_NSTYLES         = 3
};

enum {
    SEC_BREATHE = 0,         /* bars  0..7 : atmospheric intro, sparse layers */
    SEC_EMERGE  = 1,         /* bars  8..15: groove & call-and-response emerge */
    SEC_DRIVE   = 2,         /* bars 16..23: full arrangement peak */
    SEC_SPACE   = 3,         /* bars 24..31: breakdown / silence / reverb breath -> build back */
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

/* Musical directives emitted back to eng_render() for Poly Pad Chords & Melodic Lead */
typedef struct {
    uint8_t  chord_changed;
    uint8_t  chord_n;        /* 0..4 evolving chord voices */
    uint8_t  chord_midi[4];
    float    chord_vel;
    float    chord_glide;    /* voice-leading glide seconds */

    uint8_t  lead_trig;      /* 1 = trigger atmospheric melodic lead note */
    uint8_t  lead_release;   /* 1 = release lead note */
    uint8_t  lead_midi;
    float    lead_vel;
    float    lead_glide;
    uint32_t lead_gate_smp;
} bw_arrange_out_t;

typedef struct {
    uint8_t style;           /* STYLE_* */
    uint8_t root_midi;       /* bass root MIDI note (e.g. 36..48 = C2..C3) */
    uint8_t scale;           /* SC_* */
    uint8_t drums_muted;     /* 1 = percussion muted; arrangement remains rich & musical */
    float   intensity;       /* 0..1 (K1 INTENSITY) */
    float   grit;            /* 0..1 (K2 GRIT) */
    float   motion;          /* 0..1 (K3 MOTION) */
    float   space;           /* 0..1 (K4 SPACE) */
    uint8_t force_fill;

    /* Telemetry for HUD & deterministic tests */
    uint16_t step_drum_mask;
    uint16_t step_bass_mask;
    uint16_t step_gtr_mask;
    uint8_t  last_step16;
    uint8_t  phrase_bar;     /* 0..7 within 8-bar phrase */
    uint8_t  section;        /* SEC_BREATHE / SEC_EMERGE / SEC_DRIVE / SEC_SPACE */
    uint8_t  in_fill;
    uint8_t  call_phase;     /* 0 = CALL (guitar/chord), 1 = RESPONSE (lead/counter) */
    uint8_t  layers_active;  /* bitmask: bit0=DRM, bit1=BAS, bit2=GTR, bit3=PAD, bit4=LEAD */
    uint32_t fills_played;
    uint32_t lead_notes;
    uint8_t  last_bass_note;
    uint8_t  last_lead_note;
} bw_rhythm_t;

extern const char *const BW_SCALE_NAMES[BW_NSCALES];
extern const char *const BW_SECTION_NAMES[BW_NSECTIONS];

int  bw_scale_note(uint8_t root_midi, uint8_t scale, int degree);

void bw_rhythm_init(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_style(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_macros(bw_rhythm_t *r, float intensity, float grit, float motion, float space);
void bw_rhythm_set_drums_muted(bw_rhythm_t *r, uint8_t muted);
void bw_rhythm_trigger_fill(bw_rhythm_t *r);

/* Evaluate one sample-accurate clock event: triggers Drums, Bass, and Guitar directly,
 * and populates `out` with evolving harmonic chord voicings and call-and-response lead notes. */
void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out);
