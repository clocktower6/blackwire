/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* Sample-accurate musical clock for BLACKWIRE (96 PPQN at 44,100 Hz).
 *
 * Uses a pure uint32_t Bresenham rational accumulator:
 *   ticks_per_sample = (bpm_x10 * 96) / (600 * 44100) = bpm_x10 / 275625
 * Exact integer denominator (zero long-term drift, zero double precision, zero 64-bit multiplies).
 *
 * Subdivisions per bar (4/4):
 *   1 bar = 384 ticks, 1 beat (quarter) = 96, 8th = 48, 16th = 24, 32nd = 12, 16th-triplet = 16.
 * Swing shifts odd 16th-note subdivisions forward by 0..8 ticks (50% straight .. 66.7% triplet feel). */
#pragma once
#include <stdint.h>

#define BW_CLK_PPQN        96u
#define BW_CLK_TICKS_BEAT  96u
#define BW_CLK_TICKS_BAR   384u
#define BW_CLK_TICKS_16TH  24u
#define BW_CLK_TICKS_32ND  12u
#define BW_CLK_DENOM       275625u  /* 600 * 44100 / 96 (exact) */

#define BW_BPM_MIN         50u
#define BW_BPM_MAX         180u

/* Quantization boundaries for scheduled musical commands */
enum {
    BW_Q_NONE = 0,
    BW_Q_16TH = 1,
    BW_Q_BEAT = 2,
    BW_Q_BAR  = 3,
    BW_NQ     = 4
};

/* Quantized musical event types emitted on exact sample offsets within a render block */
enum {
    BW_EVT_NONE   = 0,
    BW_EVT_STEP16 = 1 << 0,   /* swung 16th-note step (0..15 within bar) */
    BW_EVT_SUB32  = 1 << 1,   /* 32nd-note subdivision (0..31 within bar, for rolls/ratchets) */
    BW_EVT_BEAT   = 1 << 2,   /* quarter-note beat boundary (0..3) */
    BW_EVT_BAR    = 1 << 3,   /* bar downbeat */
    BW_EVT_QCMD   = 1 << 4    /* queued quantized command fired */
};

typedef struct {
    uint16_t sample_offset;   /* exact frame index [0..n-1] inside the current audio block */
    uint8_t  flags;           /* bitmask of BW_EVT_* */
    uint8_t  step16;          /* 0..15 within bar */
    uint8_t  sub32;           /* 0..31 within bar */
    uint8_t  beat;            /* 0..3 within bar */
    uint32_t bar;             /* bar index since start (0, 1, 2, ...) */
    uint8_t  qcmd_type;       /* fired quantized command type, if BW_EVT_QCMD */
    int16_t  qcmd_arg;        /* fired quantized command payload */
} bw_clk_event_t;

typedef struct {
    uint8_t  running;
    uint8_t  just_started;    /* emits initial downbeat (bar 0, step 0) at sample 0 */
    uint16_t bpm_x10;         /* 500 .. 1800 (50.0 .. 180.0 BPM) */
    uint8_t  swing_pct;       /* 0 .. 100 -> 0 .. 8 ticks on odd 16th steps */
    uint32_t acc;             /* Bresenham accumulator [0 .. BW_CLK_DENOM - 1] */
    uint32_t total_ticks;     /* monotonic 96-PPQN tick count since start */
    uint32_t bar;             /* current bar index */
    uint16_t tick_in_bar;     /* 0 .. 383 */
    uint8_t  step16;          /* most recent emitted 16th step (0..15) */
    uint8_t  beat;            /* current beat (0..3) */
    uint32_t seed;            /* deterministic generative seed */
    uint32_t sample_count;    /* samples elapsed while running */

    /* Pending quantized command slot (1-deep, last-write-wins before boundary) */
    uint8_t  q_pending;
    uint8_t  q_mode;          /* BW_Q_* */
    uint8_t  q_type;
    int16_t  q_arg;
} bw_clock_t;

/* Deterministic 32-bit hash for seeded generative variation (zero state mutation, zero 64-bit mul) */
uint32_t bw_hash32(uint32_t seed, uint32_t a, uint32_t b, uint32_t c);
/* Uniform float in [0, 1) derived from bw_hash32 */
float    bw_hashf(uint32_t seed, uint32_t a, uint32_t b, uint32_t c);

void bw_clock_init(bw_clock_t *c, uint16_t bpm_x10, uint8_t swing_pct, uint32_t seed);
void bw_clock_set_bpm(bw_clock_t *c, uint16_t bpm_x10);
void bw_clock_set_swing(bw_clock_t *c, uint8_t swing_pct);
void bw_clock_set_seed(bw_clock_t *c, uint32_t seed);
void bw_clock_start(bw_clock_t *c);
void bw_clock_stop(bw_clock_t *c);
void bw_clock_queue_cmd(bw_clock_t *c, uint8_t q_mode, uint8_t cmd_type, int16_t arg);

/* Advance clock across `n_samples` audio frames.
 * Writes up to `max_events` sample-accurate events into `out` and returns event count. */
uint32_t bw_clock_advance(bw_clock_t *c, uint32_t n_samples, bw_clk_event_t *out, uint32_t max_events);

/* Exact delay length in samples for a given number of 96-PPQN ticks at current BPM (clamped). */
uint32_t bw_clock_ticks_to_samples(const bw_clock_t *c, uint32_t ticks);
