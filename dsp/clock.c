/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
#include "clock.h"

/* Pure 32-bit avalanche mixer (Murmur3/Jenkins-style, 32-bit ops only: safe on AC79 r3). */
static inline uint32_t mix32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

uint32_t bw_hash32(uint32_t seed, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = seed ^ 0x9E3779B9u;
    h = mix32(h ^ a);
    h = mix32(h ^ (b * 0x27D4EB2Du + 0x165667B1u));
    h = mix32(h ^ (c * 0x85EBCA6Bu + 0xC2B2AE35u));
    return h;
}

float bw_hashf(uint32_t seed, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = bw_hash32(seed, a, b, c) >> 8;  /* 24-bit mantissa precision */
    return (float)h * (1.0f / 16777216.0f);
}

static uint16_t clamp_bpm_x10(uint16_t bpm_x10) {
    if (bpm_x10 < BW_BPM_MIN * 10u) return (uint16_t)(BW_BPM_MIN * 10u);
    if (bpm_x10 > BW_BPM_MAX * 10u) return (uint16_t)(BW_BPM_MAX * 10u);
    return bpm_x10;
}

static uint8_t swing_ticks_of(uint8_t swing_pct) {
    if (swing_pct > 100u) swing_pct = 100u;
    /* 0..100% -> 0..8 ticks of 96 PPQN (on 24-tick 16ths: 24..32 vs 24..16 = 50%..66.7%) */
    return (uint8_t)((swing_pct * 8u + 50u) / 100u);
}

void bw_clock_init(bw_clock_t *c, uint16_t bpm_x10, uint8_t swing_pct, uint32_t seed) {
    c->running = 0;
    c->just_started = 0;
    c->bpm_x10 = clamp_bpm_x10(bpm_x10);
    c->swing_pct = swing_pct > 100u ? 100u : swing_pct;
    c->acc = 0;
    c->total_ticks = 0;
    c->bar = 0;
    c->tick_in_bar = 0;
    c->step16 = 0;
    c->beat = 0;
    c->seed = seed ? seed : 0xB1AC0001u;
    c->sample_count = 0;
    c->q_pending = 0;
    c->q_mode = BW_Q_NONE;
    c->q_type = 0;
    c->q_arg = 0;
}

void bw_clock_set_bpm(bw_clock_t *c, uint16_t bpm_x10) {
    c->bpm_x10 = clamp_bpm_x10(bpm_x10);
}

void bw_clock_set_swing(bw_clock_t *c, uint8_t swing_pct) {
    c->swing_pct = swing_pct > 100u ? 100u : swing_pct;
}

void bw_clock_set_seed(bw_clock_t *c, uint32_t seed) {
    c->seed = seed ? seed : 0xB1AC0001u;
}

void bw_clock_start(bw_clock_t *c) {
    c->running = 1;
    c->just_started = 1;
    c->acc = 0;
    c->total_ticks = 0;
    c->bar = 0;
    c->tick_in_bar = 0;
    c->step16 = 0;
    c->beat = 0;
    c->sample_count = 0;
}

void bw_clock_stop(bw_clock_t *c) {
    c->running = 0;
    c->just_started = 0;
    c->q_pending = 0;
}

void bw_clock_queue_cmd(bw_clock_t *c, uint8_t q_mode, uint8_t cmd_type, int16_t arg) {
    c->q_pending = 1;
    c->q_mode = q_mode < BW_NQ ? q_mode : BW_Q_BAR;
    c->q_type = cmd_type;
    c->q_arg = arg;
}

static void emit_tick(bw_clock_t *c, uint16_t sample_offset, bw_clk_event_t *out, uint32_t max_events, uint32_t *n_out) {
    uint16_t tib = c->tick_in_bar;
    uint8_t sw = swing_ticks_of(c->swing_pct);
    uint8_t flags = 0;
    uint8_t step16 = c->step16;
    uint8_t sub32 = (uint8_t)(tib / BW_CLK_TICKS_32ND);
    uint8_t beat = (uint8_t)(tib / BW_CLK_TICKS_BEAT);

    if (tib == 0u) flags |= BW_EVT_BAR;
    if ((tib % BW_CLK_TICKS_BEAT) == 0u) flags |= BW_EVT_BEAT;

    /* Check 16th-note grid with swing applied to odd 16th steps (1, 3, 5, ..., 15).
     * Even 16th s occurs at s * 24; odd 16th s occurs at s * 24 + sw. */
    uint16_t pair_tick = (uint16_t)(tib % 48u);
    uint8_t  pair_idx  = (uint8_t)(tib / 48u);
    if (pair_tick == 0u) {
        step16 = (uint8_t)(pair_idx * 2u);
        flags |= BW_EVT_STEP16;
    } else if (pair_tick == (uint16_t)(24u + sw)) {
        step16 = (uint8_t)(pair_idx * 2u + 1u);
        flags |= BW_EVT_STEP16;
    }

    /* 32nd-note subdivision (follows swung 16th for odd-step rolls) */
    if (pair_tick == 0u || pair_tick == 12u ||
        pair_tick == (uint16_t)(24u + sw) || pair_tick == (uint16_t)(36u + (sw >> 1))) {
        flags |= BW_EVT_SUB32;
    }

    uint8_t q_type = 0;
    int16_t q_arg = 0;
    if (c->q_pending) {
        int fire = 0;
        if (c->q_mode == BW_Q_NONE) fire = 1;
        else if (c->q_mode == BW_Q_16TH && (flags & BW_EVT_STEP16)) fire = 1;
        else if (c->q_mode == BW_Q_BEAT && (flags & BW_EVT_BEAT)) fire = 1;
        else if (c->q_mode == BW_Q_BAR  && (flags & BW_EVT_BAR)) fire = 1;
        if (fire) {
            flags |= BW_EVT_QCMD;
            q_type = c->q_type;
            q_arg = c->q_arg;
            c->q_pending = 0;
        }
    }

    c->step16 = step16;
    c->beat = beat;

    if (flags && *n_out < max_events) {
        bw_clk_event_t *e = &out[(*n_out)++];
        e->sample_offset = sample_offset;
        e->flags = flags;
        e->step16 = step16;
        e->sub32 = sub32;
        e->beat = beat;
        e->bar = c->bar;
        e->qcmd_type = q_type;
        e->qcmd_arg = q_arg;
    }
}

uint32_t bw_clock_advance(bw_clock_t *c, uint32_t n_samples, bw_clk_event_t *out, uint32_t max_events) {
    uint32_t n_out = 0;
    if (!c->running) {
        /* Immediate unquantized commands can still fire when stopped */
        if (c->q_pending && c->q_mode == BW_Q_NONE && max_events > 0u) {
            bw_clk_event_t *e = &out[n_out++];
            e->sample_offset = 0;
            e->flags = BW_EVT_QCMD;
            e->step16 = c->step16;
            e->sub32 = 0;
            e->beat = c->beat;
            e->bar = c->bar;
            e->qcmd_type = c->q_type;
            e->qcmd_arg = c->q_arg;
            c->q_pending = 0;
        }
        return n_out;
    }

    uint32_t step_num = c->bpm_x10;
    for (uint32_t i = 0; i < n_samples; i++) {
        if (c->just_started) {
            c->just_started = 0;
            emit_tick(c, (uint16_t)i, out, max_events, &n_out);
        } else {
            c->acc += step_num;
            if (c->acc >= BW_CLK_DENOM) {
                c->acc -= BW_CLK_DENOM;
                c->total_ticks++;
                c->tick_in_bar++;
                if (c->tick_in_bar >= BW_CLK_TICKS_BAR) {
                    c->tick_in_bar = 0;
                    c->bar++;
                }
                emit_tick(c, (uint16_t)i, out, max_events, &n_out);
            }
        }
        c->sample_count++;
    }
    return n_out;
}

uint32_t bw_clock_ticks_to_samples(const bw_clock_t *c, uint32_t ticks) {
    /* samples = ticks * 275625 / bpm_x10 (using float32 avoids uint32 overflow when ticks > 15000) */
    float s = (float)ticks * ((float)BW_CLK_DENOM / (float)c->bpm_x10);
    if (s < 1.0f) return 1u;
    if (s > 1000000.0f) return 1000000u;
    return (uint32_t)(s + 0.5f);
}
