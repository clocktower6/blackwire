/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 2.1 Cohesive Multi-Bus Soundtrack Engine:
 *   - Centralized Harmonic Director + Motif-Based Arranger (Pads, Bass, Guitar, Lead, Drums).
 *   - Studio-accurate tuning: zero unintended pitch glides, common-tone amplitude-crossfade
 *     chord transitions, symmetric detuning, Juno-grade subtle chorus modulation, and exact
 *     Thiran-allpass waveguide guitar intonation.
 *   - Isolated Layer Audition (SOLO: ALL / PAD / BAS / GTR / LED / DRM) with independent
 *     stereo Lead bus for diagnostic listening and sound design.
 *   - Restored 2048-smp 3-tap Ensemble Chorus, Tempo-Synced Ping-Pong Delay, and 38,000-smp
 *     8-line Householder FDN Reverb with FREEZE. */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "harmony.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"
#include "rhythm.h"

#define ENG_SR       44100.0f
#define ENG_NV       8                   /* 8 polyphonic pad/synth voices (allows 4-on-4 chord crossfades!) */
#define ENG_SCOPE_N  64u                 /* live oscilloscope samples for HUD */

enum {
    PAD_CINEMATIC = 0,                   /* warm detuned dual-saw cinematic pad + slow filter LFO */
    PAD_BRASS     = 1,                   /* dark analog 80s brass swell + resonant 24dB SVF */
    PAD_ETHEREAL  = 2,                   /* airy PWM + clean octave shimmer ethereal pad */
    PAD_DIGITAL   = 3,                   /* evolving 2-op octave FM digital glass texture */
    PAD_NTYPES    = 4
};

enum {
    QUAL_AUTO     = 0,                   /* full quality with automatic overload/1-core degradation */
    QUAL_FULL     = 1,                   /* force full quality (benchmarking / desktop listening) */
    QUAL_BALANCED = 2,                   /* tier 1 floor (mild CPU trim) */
    QUAL_LITE     = 3,                   /* tier 2 floor (low CPU hardware mode) */
    QUAL_NMODES   = 4
};

/* Isolated layer audition modes (cycled via SEL button or MIX/SYS page) */
enum {
    SOLO_ALL  = 0,                       /* full mix */
    SOLO_PAD  = 1,                       /* isolate Pad harmonic bed */
    SOLO_BAS  = 2,                       /* isolate Monophonic Bass */
    SOLO_GTR  = 3,                       /* isolate Waveguide Guitar */
    SOLO_LED  = 4,                       /* isolate Melodic Lead */
    SOLO_DRM  = 5,                       /* isolate Hybrid Percussion */
    SOLO_NMODES = 6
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
    /* Pad timbre (o2_semi always 0 or +12 -> never creates accidental out-of-scale fifths!) */
    float    o2_semi;
    uint8_t  o2_pulse;
    float    pw;
    float    o2_lvl, sub;
    float    cut_hz;
    float    env_oct;
    float    res;
    float    bright;
    float    env_air;                    /* subtle unpitched environmental atmosphere level 0..1 */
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
    uint8_t  solo_layer;                 /* SOLO_ALL .. SOLO_DRM */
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
    float    lvl_lead;
    float    lvl_master;
    float    gr_min;
    float    tension;
    char     chord_symbol[8];
} eng_status_t;

void eng_init(void);

void eng_sound(int preset, const uint8_t m[4], float tone, float vib, int press, float pamt,
               float mix_drum, float mix_bass, float mix_gtr, float mix_pad, float mix_fx,
               uint8_t drums_muted, uint8_t quality_mode, uint8_t solo_layer);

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
