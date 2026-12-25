/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Deterministic unit & soak test suite for BLACKWIRE Phase 1 DSP:
 *   1. Sample-accurate 96-PPQN clock precision, subdivisions, swing, quantized commands
 *   2. Hybrid percussion palette (all 9 voices + open-hat choke + clean decay)
 *   3. Monophonic bass engine (SUB, CLEAN, IND modes, rhythmic gating, glide)
 *   4. Generative rhythm & scale-aware bass (determinism, variation, fills, scale compliance, density ordering)
 *   5. Continuous 60-second multi-preset soak + smooth macro sweeps + audio safety (zero NaN/Inf/DC/overflow)
 *   6. Multi-tier graceful overload degradation & single-core fallback */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#include "clock.h"
#include "drums.h"
#include "bass.h"
#include "rhythm.h"
#include "engine.h"

/* Minimal platform stubs for direct C DSP testing */
static int g_cpu2_enabled = 1;
int  plat_cpu2_on(void) { return g_cpu2_enabled; }
void plat_cpu2_run(void (*fn)(uint32_t), uint32_t arg) { fn(arg); }
int  plat_cpu2_wait(void) { return 0; }
void plat_cpu2_sync(void) {}

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        exit(1); \
    } \
} while (0)

static void test_clock_precision_and_swing(void) {
    /* 1. Exact sample timing across 8 bars at 120.0 BPM (exact: 8 * 4 * 0.5 s = 16.0 s = 705,600 samples) */
    bw_clock_t c;
    bw_clock_init(&c, 1200u, 0u, 0x12345678u);
    bw_clock_start(&c);

    uint32_t bars_seen = 0, beats_seen = 0, steps_seen = 0, subs_seen = 0;
    uint32_t bar8_sample = 0;
    uint32_t total = 0;
    while (bars_seen <= 8u && total < 800000u) {
        bw_clk_event_t ev[8];
        uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t abs_s = total + ev[i].sample_offset;
            if (ev[i].flags & BW_EVT_BAR) {
                bars_seen++;
                if (ev[i].bar == 8u) bar8_sample = abs_s;
            }
            if (ev[i].flags & BW_EVT_BEAT)   beats_seen++;
            if (ev[i].flags & BW_EVT_STEP16) steps_seen++;
            if (ev[i].flags & BW_EVT_SUB32)  subs_seen++;
        }
        total += 256u;
    }
    CHECK(bars_seen >= 9u, "clock reached bar 8");
    CHECK(abs((int)bar8_sample - 705600) <= 1, "8 bars @ 120 BPM within +-1 sample (zero drift)");
    CHECK(beats_seen >= 33u, "at least 33 beats emitted across 8 bars + downbeat");
    CHECK(steps_seen >= 129u, "at least 129 16th steps emitted");
    CHECK(subs_seen >= 257u, "at least 257 32nd subdivisions emitted");

    /* 2. Swing verification at 120 BPM: odd 16th step delayed cleanly vs straight */
    bw_clock_t cs0, cs100;
    bw_clock_init(&cs0, 1200u, 0u, 1u);
    bw_clock_init(&cs100, 1200u, 100u, 1u);
    bw_clock_start(&cs0);
    bw_clock_start(&cs100);

    uint32_t s1_straight = 0, s1_swung = 0;
    for (uint32_t blk = 0; blk < 64u; blk++) {
        bw_clk_event_t e0[8], e1[8];
        uint32_t n0 = bw_clock_advance(&cs0, 256u, e0, 8u);
        uint32_t n1 = bw_clock_advance(&cs100, 256u, e1, 8u);
        for (uint32_t i = 0; i < n0; i++)
            if ((e0[i].flags & BW_EVT_STEP16) && e0[i].step16 == 1u && !s1_straight)
                s1_straight = blk * 256u + e0[i].sample_offset;
        for (uint32_t i = 0; i < n1; i++)
            if ((e1[i].flags & BW_EVT_STEP16) && e1[i].step16 == 1u && !s1_swung)
                s1_swung = blk * 256u + e1[i].sample_offset;
    }
    /* At 120 BPM: 16th = 5512.5 samples; 100% swing adds 8/24 = +1/3 of a 16th (~1837.5 samples -> 7350) */
    CHECK(abs((int)s1_straight - 5513) <= 2, "straight step 1 at exact 16th sample");
    CHECK(abs((int)s1_swung - 7350) <= 2, "100% swing delays odd 16th to exact triplet position (66.7%)");

    /* 3. Quantized command fires on exact bar boundary */
    bw_clock_init(&c, 1280u, 0u, 42u);
    bw_clock_start(&c);
    bw_clk_event_t ev[8];
    bw_clock_advance(&c, 256u, ev, 8u); /* pass bar 0 downbeat */
    bw_clock_queue_cmd(&c, BW_Q_BAR, BW_QCMD_PRESET, 2);
    int fired = 0;
    uint32_t fired_bar = 999u;
    for (uint32_t blk = 0; blk < 500u && !fired; blk++) {
        uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
        for (uint32_t i = 0; i < n; i++) {
            if (ev[i].flags & BW_EVT_QCMD) {
                fired = 1;
                fired_bar = ev[i].bar;
                CHECK((ev[i].flags & BW_EVT_BAR) != 0, "BW_Q_BAR command aligned to bar boundary");
                CHECK(ev[i].qcmd_type == BW_QCMD_PRESET && ev[i].qcmd_arg == 2, "quantized command payload intact");
            }
        }
    }
    CHECK(fired && fired_bar == 1u, "quantized command fired cleanly on bar 1");
    printf("  ok   clock precision, subdivisions, swing & quantized events\n");
}

static void test_percussion_palette(void) {
    bw_drums_t d;
    float dl[256], dr[256], sl[256], sr[256];

    for (int vid = 0; vid < DRM_NVOICES; vid++) {
        bw_drums_init(&d, 0xAA000001u + (uint32_t)vid);
        bw_drums_trigger(&d, vid, 17u, 0.9f, 0.55f, 1.0f, 0.1f);
        float peak = 0.0f;
        int finite_ok = 1;
        /* Render ~2.2 seconds to verify attack, sustain, and clean decay */
        for (int blk = 0; blk < 380; blk++) {
            memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
            memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
            bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.45f, 0.5f, 0);
            for (int i = 0; i < 256; i++) {
                if (!isfinite(dl[i]) || !isfinite(dr[i]) || !isfinite(sl[i]) || !isfinite(sr[i])) finite_ok = 0;
                float a = fabsf(dl[i]) > fabsf(dr[i]) ? fabsf(dl[i]) : fabsf(dr[i]);
                if (a > peak) peak = a;
            }
        }
        CHECK(finite_ok, "drum voice output strictly finite");
        CHECK(peak > 0.03f && peak <= 1.25f, "drum voice produces audible, bounded output");
        CHECK(d.v[vid].active == 0, "drum voice decays cleanly to inactive");
    }

    /* Verify closed hat chokes open hat cleanly within ~15 ms */
    bw_drums_init(&d, 77u);
    bw_drums_trigger(&d, DRM_HAT_O, 0u, 0.9f, 0.5f, 1.5f, 0.0f);
    memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
    memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
    bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.2f, 0.2f, 0);
    CHECK(d.v[DRM_HAT_O].active == 1, "open hat active before choke");
    bw_drums_trigger(&d, DRM_HAT_C, 0u, 0.9f, 0.5f, 1.0f, 0.0f);
    CHECK(d.v[DRM_HAT_O].choking == 1, "closed hat sets choke flag on open hat");
    for (int blk = 0; blk < 6; blk++) {
        memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
        memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
        bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.2f, 0.2f, 0);
    }
    CHECK(d.v[DRM_HAT_O].active == 0, "open hat choked silently within ~35 ms");
    printf("  ok   hybrid percussion palette (all 9 voices + hat choke)\n");
}

static void test_bass_modes(void) {
    bw_bass_t b;
    float dl[256], dr[256], sl[256], sr[256];
    for (int mode = 0; mode < BASS_NMODES; mode++) {
        bw_bass_init(&b);
        bw_bass_config(&b, (uint8_t)mode, mode == BASS_IND ? 0.85f : 0.3f, 0.7f, 0.5f, 0.0f);
        bw_bass_trigger(&b, 12u, 38.0f, 0.9f, 4410u, 1u, 0u); /* 100 ms pulse */
        float peak = 0.0f;
        int finite_ok = 1;
        for (int blk = 0; blk < 120; blk++) {
            memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
            memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
            bw_bass_render(&b, dl, dr, sl, sr, 256u, mode == BASS_IND ? 0.85f : 0.3f, 0.4f);
            for (int i = 0; i < 256; i++) {
                if (!isfinite(dl[i]) || !isfinite(dr[i])) finite_ok = 0;
                if (fabsf(dl[i]) > peak) peak = fabsf(dl[i]);
            }
        }
        CHECK(finite_ok, "bass output finite");
        CHECK(peak > 0.08f && peak <= 1.15f, "bass produces audible, bounded signal");
        CHECK(b.active == 0, "gated rhythmic bass pulse releases cleanly to idle");
    }
    printf("  ok   monophonic bass modes (SUB, CLEAN, IND + rhythmic gating)\n");
}

static int note_in_scale(uint8_t root, uint8_t scale, int midi) {
    for (int deg = -14; deg <= 21; deg++) {
        if (bw_scale_note(root, scale, deg) == midi) return 1;
    }
    return 0;
}

static void test_generative_rhythm_and_determinism(void) {
    /* 1. Bit-exact determinism for same seed */
    uint32_t hits_a = 0, hits_b = 0, bass_a = 0, bass_b = 0;
    uint16_t masks_a[8], masks_b[8];
    float zdl[256], zdr[256], zsl[256], zsr[256];
    for (int run = 0; run < 2; run++) {
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_rhythm_t r;
        bw_clock_init(&c, 1280u, 15u, 0xCAFE1234u);
        bw_drums_init(&d, 1u);
        bw_bass_init(&b);
        bw_rhythm_init(&r, STYLE_KILLZONE, 40u, SC_PHRYGIAN);
        bw_rhythm_set_macros(&r, 0.82f, 0.78f, 0.70f, 0.35f);
        bw_clock_start(&c);
        uint32_t last_bar = 0;
        for (int blk = 0; blk < 2800; blk++) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) {
                if (ev[i].bar > last_bar && last_bar < 8u) {
                    if (run == 0) masks_a[last_bar] = r.step_drum_mask;
                    else          masks_b[last_bar] = r.step_drum_mask;
                    last_bar = ev[i].bar;
                }
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b);
                if (ev[i].flags & BW_EVT_STEP16) {
                    CHECK(note_in_scale(40u, SC_PHRYGIAN, r.last_bass_note), "bass note strictly in Phrygian scale");
                }
            }
            memset(zdl, 0, sizeof(zdl)); memset(zdr, 0, sizeof(zdr));
            memset(zsl, 0, sizeof(zsl)); memset(zsr, 0, sizeof(zsr));
            bw_drums_render(&d, zdl, zdr, zsl, zsr, 256u, 0.78f, 0.35f, 0);
            bw_bass_render(&b, zdl, zdr, zsl, zsr, 256u, 0.78f, 0.35f);
        }
        if (run == 0) { hits_a = d.hits; bass_a = b.notes; CHECK(r.fills_played >= 1u, "phrase fill played in 8+ bars"); }
        else          { hits_b = d.hits; bass_b = b.notes; }
    }
    CHECK(hits_a > 100u && bass_a > 50u, "KILLZONE generates substantial drum and bass activity");
    CHECK(hits_a == hits_b && bass_a == bass_b, "identical seed produces identical hit/note counts");
    int distinct_bars = 0;
    for (int k = 0; k < 8; k++) {
        CHECK(masks_a[k] == masks_b[k], "identical seed produces identical per-bar drum masks");
        if (k > 0 && masks_a[k] != masks_a[0]) distinct_bars++;
    }
    CHECK(distinct_bars >= 2, "8-bar phrase evolves (not a monotonous 1-bar loop)");

    /* 2. Scale compliance across all 8 scales */
    for (uint8_t sc = 0; sc < BW_NSCALES; sc++) {
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_rhythm_t r;
        bw_clock_init(&c, 1100u, 20u, 0x100u + sc);
        bw_drums_init(&d, 1u);
        bw_bass_init(&b);
        bw_rhythm_init(&r, STYLE_NIGHTSTREETS, 38u, sc);
        bw_rhythm_set_macros(&r, 0.65f, 0.50f, 0.65f, 0.50f);
        bw_clock_start(&c);
        for (int blk = 0; blk < 1500; blk++) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) {
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b);
                CHECK(note_in_scale(38u, sc, r.last_bass_note), "generated bass note strictly in active scale");
            }
        }
    }

    /* 3. Contrast ordering: SAFEHOUSE < NIGHTSTREETS < KILLZONE density */
    uint32_t style_hits[3] = { 0, 0, 0 };
    for (int p = 0; p < NPRESETS; p++) {
        const preset_t *pr = &PRESETS[p];
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_rhythm_t r;
        bw_clock_init(&c, pr->bpm_x10, pr->swing_pct, 0xB1AC0001u);
        bw_drums_init(&d, 1u);
        bw_bass_init(&b);
        bw_rhythm_init(&r, pr->style, pr->root_midi, pr->scale);
        bw_rhythm_set_macros(&r, pr->m[0] / 127.0f, pr->m[1] / 127.0f, pr->m[2] / 127.0f, pr->m[3] / 127.0f);
        bw_clock_start(&c);
        for (int blk = 0; blk < 2000; blk++) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) bw_rhythm_on_event(&r, &c, &ev[i], &d, &b);
            memset(zdl, 0, sizeof(zdl)); memset(zdr, 0, sizeof(zdr));
            memset(zsl, 0, sizeof(zsl)); memset(zsr, 0, sizeof(zsr));
            bw_drums_render(&d, zdl, zdr, zsl, zsr, 256u, pr->m[1] / 127.0f, pr->m[3] / 127.0f, 0);
        }
        style_hits[p] = d.hits;
    }
    CHECK(style_hits[0] > 5u && style_hits[0] < style_hits[1] && style_hits[1] < style_hits[2],
          "density ordering SAFEHOUSE < NIGHTSTREETS < KILLZONE");
    printf("  ok   generative rhythm determinism, evolution, 8-scale compliance & preset contrast (%u < %u < %u hits)\n",
           style_hits[0], style_hits[1], style_hits[2]);
}

static void test_soak_audio_safety_and_degradation(void) {
    g_cpu2_enabled = 1;
    eng_init();
    eng_transport(1);

    int32_t lr[512];
    int32_t max_abs = 0;
    double dc_sum = 0.0;
    uint64_t total_smp = 0;
    uint32_t total_blocks = 10336u; /* ~60.0 seconds @ 256 frames / 44.1 kHz */

    for (uint32_t blk = 0; blk < total_blocks; blk++) {
        /* Switch presets every 20 seconds and smoothly sweep macros + live manual chord */
        int p = (blk < 3445u) ? 0 : (blk < 6890u) ? 1 : 2;
        if (blk == 3445u || blk == 6890u) {
            const preset_t *pr = &PRESETS[p];
            eng_clock_cfg(pr->bpm_x10, pr->swing_pct, 0xB1AC0001u, pr->root_midi, pr->scale);
        }
        float phase = (float)(blk % 1000u) / 1000.0f;
        uint8_t m[4];
        for (int k = 0; k < 4; k++) {
            int v = (int)PRESETS[p].m[k] + (int)(sinf(phase * 6.283185f + (float)k) * 24.0f);
            if (v < 0) v = 0;
            if (v > 127) v = 127;
            m[k] = (uint8_t)v;
        }
        eng_sound(p, m, 0.0f, 0.2f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f);

        if (blk == 200u) { eng_note_on(1, 62.0f, 0.8f); eng_note_on(2, 69.0f, 0.75f); }
        if (blk == 700u) { eng_note_off(1); eng_note_off(2); }

        eng_render(lr, 256u, 8300000.0f);
        for (int i = 0; i < 512; i++) {
            int32_t v = lr[i];
            int32_t av = v < 0 ? -v : v;
            if (av > max_abs) max_abs = av;
            dc_sum += (double)v / 8388608.0;
            total_smp++;
        }
    }
    double dc_mean = fabs(dc_sum / (double)total_smp);
    CHECK(max_abs > 1000000 && max_abs <= 8388607, "60s soak output audible and strictly within Q23 bounds");
    CHECK(dc_mean < 0.015, "60s soak DC offset near zero");

    /* Graceful overload degradation & recovery */
    eng_status_t st;
    eng_shed(); eng_shed(); eng_shed();
    eng_get_status(&st);
    CHECK(st.degrade == 3u, "overload escalates gracefully to tier 3");
    for (int blk = 0; blk < 220; blk++) eng_render(lr, 256u, 8300000.0f);
    eng_get_status(&st);
    CHECK(st.degrade == 0u, "overload recovers smoothly to tier 0 after sustained clean blocks");

    /* Single-core fallback floor */
    g_cpu2_enabled = 0;
    eng_render(lr, 256u, 8300000.0f);
    eng_get_status(&st);
    CHECK(st.degrade >= 1u, "single-core fallback automatically enforces degradation floor >= 1");

    printf("  ok   60s continuous soak (peak=%.2f dBFS, dc=%.5f), overload degradation & 1-core fallback\n",
           20.0 * log10((double)max_abs / 8388608.0), dc_mean);
}

int main(void) {
    printf("BLACKWIRE Phase 1 DSP unit & safety tests:\n");
    test_clock_precision_and_swing();
    test_percussion_palette();
    test_bass_modes();
    test_generative_rhythm_and_determinism();
    test_soak_audio_safety_and_degradation();
    printf("ALL PASSED (%d assertions)\n", g_checks);
    return 0;
}
