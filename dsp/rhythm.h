/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Phase 2.1 Motif-Based Cohesive Soundtrack Arranger for BLACKWIRE:
 *   - Driven by the centralized Harmonic Director (dsp/harmony.h) so Pads, Bass, Guitar,
 *     and Lead share one harmonic truth (root, scale, chord, progression, tension, lookahead).
 *   - Replaces random note selection with curated, repeatable musical motifs arranged in
 *     A - A' - B - A'' 8-bar phrases across a 32-bar macro song arc.
 *   - Coordinates distinct non-competing instrument roles, deliberate call-and-response,
 *     rests, chord-tone emphasis, and clean harmonic resolution.
 *   - Works completely independently of percussion (rich evolving soundtrack with drums muted). */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "harmony.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"

/* Musical directives & harmonic verification telemetry emitted per clock event */
typedef struct {
    uint8_t  chord_changed;
    uint8_t  chord_n;          /* 0..4 voice-led pad chord voices */
    uint8_t  chord_midi[4];
    float    chord_vel;

    uint8_t  lead_trig;        /* 1 = trigger atmospheric melodic lead note */
    uint8_t  lead_release;     /* 1 = release lead note */
    uint8_t  lead_midi;
    uint8_t  lead_chromatic;   /* 1 = deliberate chromatic approach tone */
    float    lead_vel;
    float    lead_glide;       /* 0.0f by default (instant exact pitch) */
    uint32_t lead_gate_smp;

    /* Per-event telemetry for harmonic adherence & synchronization tests */
    uint8_t  bass_trig;
    uint8_t  bass_midi;
    uint8_t  bass_chromatic;
    uint8_t  gtr_n;            /* 0..2 guitar notes triggered on this event */
    uint8_t  gtr_midi[2];
    uint8_t  gtr_chromatic;
} bw_arrange_out_t;

typedef struct {
    bw_harmony_t harm;         /* centralized Harmonic Director */

    uint8_t style;             /* STYLE_* */
    uint8_t root_midi;         /* bass root MIDI note (e.g. 38=D2, 41=F2, 40=E2) */
    uint8_t scale;             /* SC_* */
    uint8_t drums_muted;       /* 1 = percussion muted; arrangement remains rich & musical */
    float   intensity;         /* 0..1 (K1 INTENSITY) */
    float   grit;              /* 0..1 (K2 GRIT) */
    float   motion;            /* 0..1 (K3 MOTION) */
    float   space;             /* 0..1 (K4 SPACE) */
    uint8_t force_fill;

    /* Active motif indices (selected deterministically from seed) */
    uint8_t motif_gtr;         /* 0..3 */
    uint8_t motif_lead;        /* 0..3 */
    uint8_t motif_bass;        /* 0..1 */

    /* Telemetry for HUD & deterministic tests */
    uint16_t step_drum_mask;
    uint16_t step_bass_mask;
    uint16_t step_gtr_mask;
    uint8_t  last_step16;
    uint8_t  phrase_bar;       /* 0..7 within 8-bar phrase */
    uint8_t  section;          /* SEC_BREATHE / SEC_EMERGE / SEC_DRIVE / SEC_SPACE */
    uint8_t  in_fill;
    uint8_t  call_phase;       /* 0 = CALL (guitar/chord), 1 = RESPONSE (lead/counter) */
    uint8_t  layers_active;    /* bitmask: bit0=DRM, bit1=BAS, bit2=GTR, bit3=PAD, bit4=LEAD */
    uint32_t fills_played;
    uint32_t lead_notes;
    uint8_t  last_bass_note;
    uint8_t  last_lead_note;
} bw_rhythm_t;

void bw_rhythm_init(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_style(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale);
void bw_rhythm_set_macros(bw_rhythm_t *r, float intensity, float grit, float motion, float space);
void bw_rhythm_set_drums_muted(bw_rhythm_t *r, uint8_t muted);
void bw_rhythm_trigger_fill(bw_rhythm_t *r);

/* Evaluate one sample-accurate clock event through the Harmonic Director and motif arranger. */
void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out);
