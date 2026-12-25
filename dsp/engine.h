/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 2 multi-bus DSP engine:
 *   - Restored full-width 3-tap dual-LFO Ensemble Chorus (2048 smp), Tempo-Synced Ping-Pong Delay,
 *     and colossal 8-line Householder FDN Reverb (38,000 smp, linear-interpolated modulation, FREEZE).
 *   - 4 expressive pad/synth archetypes (Cinematic Pad, Dark Analog Brass, Airy Ethereal, Evolving Digital)
 *     + dedicated Atmospheric Melodic Lead voice + 3-string Waveguide Guitar (Clean Plucks & ADAA Distorted Riffs)
 *     + Monophonic Bass + 9-voice Hybrid Percussion + Subtle Living Environmental Textures.
 *   - 32-bar generative arranger with call-and-response, layer entrances/exits, and drum-muted musicality.
 *   - Live 64-sample audio oscilloscope ring for the animated cyberpunk tactical HUD. */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"
#include "rhythm.h"

#define ENG_SR       44100.0f
#define ENG_NV       8                   /* 8 polyphonic pad/synth voices (lead, bass, guitar, drums are separate) */
#define ENG_SCOPE_N  64u                 /* live oscilloscope samples for HUD */

enum {
    PAD_CINEMATIC = 0,                   /* warm detuned dual-saw cinematic pad + slow filter LFO */
    PAD_BRASS     = 1,                   /* dark analog 80s brass swell + resonant 24dB SVF */
    PAD_ETHEREAL  = 2,                   /* airy PWM + octave shimmer ethereal pad */
    PAD_DIGITAL   = 3,                   /* evolving 2-op phase-modulation digital glass texture */
    PAD_NTYPES    = 4
};

enum {
    QUAL_AUTO     = 0,                   /* full quality with automatic overload/1-core degradation */
    QUAL_FULL     = 1,                   /* force full quality (for benchmarking / desktop listening) */
    QUAL_BALANCED = 2,                   /* tier 1 floor (mild CPU trim) */
    QUAL_LITE     = 3,                   /* tier 2 floor (low CPU hardware mode) */
    QUAL_NMODES   = 4
};

#define MACRO_ZONES 5
typedef struct {
    const char *name;
    const char *short_name;
    uint8_t nzones;
    uint8_t centre[MACRO_ZONES];
    const char *zone[MACRO_ZONES];
} macro_t;
extern const macro_t MACROS[4];          /* K1 INTENSITY, K2 GRIT, K3 MOTION, K4 SPACE */

typedef struct {
    const char *name;
    const char *subtitle;
    uint8_t  style;                      /* STYLE_SAFEHOUSE / STYLE_NIGHTSTREETS / STYLE_KILLZONE */
    uint8_t  pad_type;                   /* primary PAD_* archetype */
    uint8_t  pad_alt;                    /* upper-voice contrasting PAD_* archetype */
    uint8_t  bass_mode;                  /* BASS_SUB / BASS_CLEAN / BASS_IND */
    uint8_t  gtr_mode;                   /* GTR_CLEAN / GTR_DRIVE / GTR_DIST */
    uint16_t bpm_x10;
    uint8_t  swing_pct;
    uint8_t  root_midi;
    uint8_t  scale;
    /* Pad timbre */
    float    o2_semi;
    uint8_t  o2_pulse;
    float    pw;
    float    o2_lvl, sub;
    float    cut_hz;
    float    env_oct;
    float    res;
    float    bright;
    float    env_air;                    /* subtle environmental texture bed level 0..1 */
    uint8_t  m[4];                       /* default macros: INTENSITY, GRIT, MOTION, SPACE */
} preset_t;

#define NPRESETS 3
extern const preset_t PRESETS[NPRESETS]; /* SAFEHOUSE, NIGHTSTREETS, KILLZONE */

enum { PRESS_OFF, PRESS_FILTER, PRESS_SWELL, PRESS_POWER, PRESS_VIBRATO, NPRESS };

enum {
    BW_QCMD_NONE   = 0,
    BW_QCMD_PRESET = 1,
    BW_QCMD_STOP   = 2,
    BW_QCMD_SEED   = 3,
    BW_QCMD_FILL   = 4
};

typedef struct {
    uint8_t  running;
    uint8_t  drums_muted;
    uint8_t  quality_mode;
    uint16_t bpm_x10;
    uint8_t  swing_pct;
    uint32_t bar;
    uint8_t  beat;
    uint8_t  step16;
    uint8_t  phrase_bar;
    uint8_t  section;                    /* SEC_BREATHE..SEC_SPACE */
    uint8_t  call_phase;                 /* 0=CALL, 1=RESPONSE */
    uint8_t  in_fill;
    uint8_t  layers_active;              /* bitmask: DRM/BAS/GTR/PAD/LEAD */
    uint8_t  degrade;
    uint8_t  rv_freeze;
    uint8_t  pad_voices;
    uint8_t  last_bass_note;
    uint8_t  last_lead_note;
    uint16_t step_drum_mask;
    uint16_t step_bass_mask;
    uint16_t step_gtr_mask;
    uint32_t seed;
    uint32_t drum_hits;
    uint32_t bass_notes;
    uint32_t gtr_plucks;
    uint32_t lead_notes;
    uint32_t fills_played;
    uint32_t sample_count;
    float    lvl_drum;
    float    lvl_bass;
    float    lvl_gtr;
    float    lvl_pad;
    float    lvl_master;
    float    gr_min;
} eng_status_t;

void eng_init(void);

void eng_sound(int preset, const uint8_t m[4], float tone, float vib, int press, float pamt,
               float mix_drum, float mix_bass, float mix_gtr, float mix_pad, float mix_fx,
               uint8_t drums_muted, uint8_t quality_mode);

void eng_clock_cfg(uint16_t bpm_x10, uint8_t swing_pct, uint32_t seed, uint8_t root_midi, uint8_t scale);
void eng_transport(int run);
void eng_queue_cmd(uint8_t q_mode, uint8_t cmd_type, int16_t arg);
void eng_trigger_fill(void);

void eng_note_on(int id, float pitch, float vel);
void eng_note_glide(int id, float pitch, float vel, float from, float glide_s);
void eng_note_move(int old_id, int id, float pitch, float vel, float glide_s, int retrig);
void eng_note_off(int id);
void eng_press(int id, float p);
void eng_all_off(void);
void eng_panic(void);
void eng_shed(void);

void eng_render(int32_t *lr, uint32_t n, float gain);

void eng_duck(int on);
int  eng_ducked(void);
int  eng_voices(void);
float eng_level(void);
float eng_limit(void);
uint32_t eng_notes(void);
void eng_get_status(eng_status_t *out);
void eng_get_scope(int8_t out[ENG_SCOPE_N]);
