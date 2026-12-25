/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 1 multi-bus DSP engine:
 *   - Sample-accurate 96-PPQN musical clock (dsp/clock.c) driving generative rhythm & scale-aware bass (dsp/rhythm.c)
 *   - Hybrid percussion engine (dsp/drums.c + original ROM transients in XIP flash)
 *   - Dedicated monophonic bass engine (dsp/bass.c: sub / clean synth / distorted industrial)
 *   - 6-voice polyphonic atmospheric pad synth (CPU2 pipelined) for both generative beds and live keyboard play
 *   - Multi-bus FX: Pad Ensemble Chorus -> Tempo-synced Ping-Pong Delay -> 8-line Householder FDN Reverb -> Master Glue
 *   - Multi-tier graceful degradation under CPU load & single-core fallback. */
#pragma once
#include <stdint.h>
#include "clock.h"
#include "drums.h"
#include "bass.h"
#include "rhythm.h"

#define ENG_SR  44100.0f
#define ENG_NV  6                        /* polyphonic pad voices (dedicated bass + 9 drum voices are separate) */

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
    uint8_t  style;                      /* STYLE_SAFEHOUSE / STYLE_NIGHTSTREETS / STYLE_KILLZONE */
    uint8_t  bass_mode;                  /* BASS_SUB / BASS_CLEAN / BASS_IND */
    uint16_t bpm_x10;                    /* default BPM * 10 */
    uint8_t  swing_pct;                  /* default swing 0..100 */
    uint8_t  root_midi;                  /* default bass root MIDI note */
    uint8_t  scale;                      /* default SC_* */
    /* Pad voice timbre */
    float    o2_semi;
    uint8_t  o2_pulse;
    float    pw;
    float    o2_lvl, sub;
    float    cut_hz;
    float    env_oct;
    float    res;
    float    bright;
    uint8_t  m[4];                       /* default macros: INTENSITY, GRIT, MOTION, SPACE */
} preset_t;

#define NPRESETS 3
extern const preset_t PRESETS[NPRESETS]; /* SAFEHOUSE, NIGHTSTREETS, KILLZONE */

enum { PRESS_OFF, PRESS_FILTER, PRESS_SWELL, PRESS_POWER, PRESS_VIBRATO, NPRESS };

/* Quantized command types routed through the sample-accurate clock */
enum {
    BW_QCMD_NONE   = 0,
    BW_QCMD_PRESET = 1,
    BW_QCMD_STOP   = 2,
    BW_QCMD_SEED   = 3,
    BW_QCMD_FILL   = 4
};

/* Snapshot of live engine telemetry (lock-free read from app_frame / tests) */
typedef struct {
    uint8_t  running;
    uint16_t bpm_x10;
    uint8_t  swing_pct;
    uint32_t bar;
    uint8_t  beat;
    uint8_t  step16;
    uint8_t  phrase_bar;
    uint8_t  in_fill;
    uint8_t  degrade;
    uint8_t  pad_voices;
    uint8_t  last_bass_note;
    uint16_t step_drum_mask;
    uint16_t step_bass_mask;
    uint32_t seed;
    uint32_t drum_hits;
    uint32_t bass_notes;
    uint32_t fills_played;
    uint32_t sample_count;
    float    lvl_drum;
    float    lvl_bass;
    float    lvl_pad;
    float    lvl_master;
    float    gr_min;
} eng_status_t;

void eng_init(void);

/* Configure core sound & mix parameters (lock-free seqlock into eng_render). */
void eng_sound(int preset, const uint8_t m[4], float tone, float vib, int press, float pamt,
               float mix_drum, float mix_bass, float mix_pad, float mix_fx);

/* Configure musical clock & generative harmony. */
void eng_clock_cfg(uint16_t bpm_x10, uint8_t swing_pct, uint32_t seed, uint8_t root_midi, uint8_t scale);
void eng_transport(int run);
void eng_queue_cmd(uint8_t q_mode, uint8_t cmd_type, int16_t arg);
void eng_trigger_fill(void);

/* Manual pad keyboard voice control (works independently alongside generative drums/bass). */
void eng_note_on(int id, float pitch, float vel);
void eng_note_glide(int id, float pitch, float vel, float from, float glide_s);
void eng_note_move(int old_id, int id, float pitch, float vel, float glide_s, int retrig);
void eng_note_off(int id);
void eng_press(int id, float p);
void eng_all_off(void);
void eng_panic(void);

/* Overload hook called from audio ISR when block render > 90% budget. */
void eng_shed(void);

/* Main audio callback: advances sample-accurate clock, rhythm, drums, bass, pads, FX, and output. */
void eng_render(int32_t *lr, uint32_t n, float gain);

/* Flash-save ducking & status telemetry */
void eng_duck(int on);
int  eng_ducked(void);
int  eng_voices(void);
float eng_level(void);
float eng_limit(void);
uint32_t eng_notes(void);
void eng_get_status(eng_status_t *out);
