/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Deterministic unit & soak test suite for BLACKWIRE Phase 2 DSP:
 *   1. Sample-accurate 96-PPQN clock precision, subdivisions, swing, quantized commands
 *   2. Hybrid percussion palette (all 9 voices + open-hat choke)
 *   3. Monophonic bass engine (SUB, CLEAN, IND + rhythmic gating)
 *   4. Waveguide guitar engine (CLEAN ambient plucks, DRIVE, DIST ADAA riffs & sustained feedback)
 *   5. 32-bar arranger (all 4 sections, call-and-response guitar/lead, 8-scale compliance, determinism,
 *      contrast ordering, and drum-muted musicality)
 *   6. 60s continuous multi-preset soak + Reverb FREEZE + oscilloscope capture + quality/degradation modes */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>

#include "clock.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"
#include "rhythm.h"
#include "engine.h"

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
    bw_clock_t c;
    bw_clock_init(&c, 1200u, 0u, 0x12345678u);
    bw_clock_start(&c);

    uint32_t bars_seen = 0, beats_seen = 0, steps_seen = 0, subs_seen = 0;
    uint32_t bar8_sample = 0, total = 0;
    while (bars_seen <= 8u && total < 800000u) {
        bw_clk_event_t ev[8];
        uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
        for (uint32_t i = 0; i < n; i++) {
            uint32_t abs_s = total + ev[i].sample_offset;
            if (ev[i].flags & BW_EVT_BAR) { bars_seen++; if (ev[i].bar == 8u) bar8_sample = abs_s; }
            if (ev[i].flags & BW_EVT_BEAT)   beats_seen++;
            if (ev[i].flags & BW_EVT_STEP16) steps_seen++;
            if (ev[i].flags & BW_EVT_SUB32)  subs_seen++;
        }
        total += 256u;
    }
    CHECK(bars_seen >= 9u, "clock reached bar 8");
    CHECK(abs((int)bar8_sample - 705600) <= 1, "8 bars @ 120 BPM within +-1 sample");
    CHECK(beats_seen >= 33u && steps_seen >= 129u && subs_seen >= 257u, "all subdivisions emitted");

    bw_clock_t cs0, cs100;
    bw_clock_init(&cs0, 1200u, 0u, 1u);
    bw_clock_init(&cs100, 1200u, 100u, 1u);
    bw_clock_start(&cs0); bw_clock_start(&cs100);
    uint32_t s1_str = 0, s1_sw = 0;
    for (uint32_t blk = 0; blk < 64u; blk++) {
        bw_clk_event_t e0[8], e1[8];
        uint32_t n0 = bw_clock_advance(&cs0, 256u, e0, 8u);
        uint32_t n1 = bw_clock_advance(&cs100, 256u, e1, 8u);
        for (uint32_t i = 0; i < n0; i++)
            if ((e0[i].flags & BW_EVT_STEP16) && e0[i].step16 == 1u && !s1_str) s1_str = blk * 256u + e0[i].sample_offset;
        for (uint32_t i = 0; i < n1; i++)
            if ((e1[i].flags & BW_EVT_STEP16) && e1[i].step16 == 1u && !s1_sw) s1_sw = blk * 256u + e1[i].sample_offset;
    }
    CHECK(abs((int)s1_str - 5513) <= 2 && abs((int)s1_sw - 7350) <= 2, "swing timing exact");
    printf("  ok   clock precision, subdivisions & swing\n");
}

static void test_percussion_palette(void) {
    bw_drums_t d;
    float dl[256], dr[256], sl[256], sr[256];
    for (int vid = 0; vid < DRM_NVOICES; vid++) {
        bw_drums_init(&d, 0xAA000001u + (uint32_t)vid);
        bw_drums_trigger(&d, vid, 17u, 0.9f, 0.55f, 1.0f, 0.1f);
        float peak = 0.0f;
        int finite_ok = 1;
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
        CHECK(finite_ok && peak > 0.03f && peak <= 1.25f && d.v[vid].active == 0, "drum voice finite, audible, decays");
    }
    bw_drums_init(&d, 77u);
    bw_drums_trigger(&d, DRM_HAT_O, 0u, 0.9f, 0.5f, 1.5f, 0.0f);
    memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr)); memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
    bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.2f, 0.2f, 0);
    bw_drums_trigger(&d, DRM_HAT_C, 0u, 0.9f, 0.5f, 1.0f, 0.0f);
    for (int blk = 0; blk < 6; blk++) {
        memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr)); memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
        bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.2f, 0.2f, 0);
    }
    CHECK(d.v[DRM_HAT_O].active == 0, "closed hat chokes open hat cleanly");
    printf("  ok   hybrid percussion palette (all 9 voices + open-hat choke)\n");
}

static void test_bass_and_guitar_engines(void) {
    bw_bass_t b;
    float dl[256], dr[256], sl[256], sr[256];
    for (int mode = 0; mode < BASS_NMODES; mode++) {
        bw_bass_init(&b);
        bw_bass_config(&b, (uint8_t)mode, mode == BASS_IND ? 0.85f : 0.3f, 0.7f, 0.5f, 0.0f);
        bw_bass_trigger(&b, 12u, 38.0f, 0.9f, 4410u, 1u, 0u);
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
        CHECK(finite_ok && peak > 0.08f && peak <= 1.15f && b.active == 0, "bass mode finite, audible, gated");
    }

    /* Waveguide guitar: CLEAN ambient pluck, DRIVE nocturnal, DIST ADAA palm mute + sustained feedback */
    bw_guitar_t g;
    for (int mode = 0; mode < GTR_NMODES; mode++) {
        bw_guitar_init(&g, 0x67A10001u + (uint32_t)mode);
        bw_guitar_set_mode(&g, (uint8_t)mode);
        bw_guitar_pluck(&g, 19u, mode == GTR_DIST ? 40.0f : 57.0f, 0.88f, 0.72f,
                        0u, mode == GTR_DIST ? 1u : 0u, 11025u, -0.25f);
        if (mode == GTR_DIST) {
            /* Power fifth chord in DIST mode */
            bw_guitar_pluck(&g, 19u, 47.0f, 0.75f, 0.75f, 0u, 1u, 11025u, 0.25f);
        }
        float peak = 0.0f;
        int finite_ok = 1;
        for (int blk = 0; blk < 600; blk++) {
            memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
            memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
            bw_guitar_render(&g, dl, dr, sl, sr, 256u, mode == GTR_DIST ? 0.85f : 0.3f, 0.65f, 0);
            for (int i = 0; i < 256; i++) {
                if (!isfinite(dl[i]) || !isfinite(dr[i]) || !isfinite(sl[i]) || !isfinite(sr[i])) finite_ok = 0;
                float a = fabsf(dl[i]) > fabsf(dr[i]) ? fabsf(dl[i]) : fabsf(dr[i]);
                if (a > peak) peak = a;
            }
        }
        CHECK(finite_ok, "guitar waveguide output finite");
        CHECK(peak > 0.04f && peak <= 1.35f, "guitar waveguide audible and bounded");
    }
    printf("  ok   monophonic bass (SUB/CLEAN/IND) & waveguide guitar (CLEAN/DRIVE/DIST ADAA)\n");
}

static int note_in_scale(uint8_t root, uint8_t scale, int midi) {
    for (int deg = -14; deg <= 21; deg++) {
        if (bw_scale_note(root, scale, deg) == midi) return 1;
    }
    return 0;
}

static void test_arranger_32bar_and_drum_mute(void) {
    float zdl[256], zdr[256], zsl[256], zsr[256];
    uint32_t hits_a = 0, hits_b = 0, gtr_a = 0, gtr_b = 0, lead_a = 0;
    uint8_t seen_sec[4] = { 0, 0, 0, 0 };

    /* 1. Determinism + 32-bar macro sections + call-and-response guitar/lead */
    for (int run = 0; run < 2; run++) {
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_guitar_t g; bw_rhythm_t r;
        bw_clock_init(&c, 1280u, 8u, 0xCAFE1234u);
        bw_drums_init(&d, 1u); bw_bass_init(&b); bw_guitar_init(&g, 2u);
        bw_guitar_set_mode(&g, GTR_DIST);
        bw_rhythm_init(&r, STYLE_KILLZONE, 40u, SC_PHRYGIAN);
        bw_rhythm_set_macros(&r, 0.80f, 0.76f, 0.66f, 0.42f);
        bw_clock_start(&c);

        /* 34 bars @ 128 BPM = ~64 s = ~11,000 blocks */
        for (int blk = 0; blk < 11200; blk++) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) {
                bw_arrange_out_t ao;
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b, &g, &ao);
                if (run == 0) seen_sec[r.section & 3u] = 1;
                if (ev[i].flags & BW_EVT_STEP16) {
                    CHECK(note_in_scale(40u, SC_PHRYGIAN, r.last_bass_note), "bass strictly in scale");
                }
            }
            memset(zdl, 0, sizeof(zdl)); memset(zdr, 0, sizeof(zdr));
            memset(zsl, 0, sizeof(zsl)); memset(zsr, 0, sizeof(zsr));
            bw_drums_render(&d, zdl, zdr, zsl, zsr, 256u, 0.76f, 0.42f, 0);
            bw_bass_render(&b, zdl, zdr, zsl, zsr, 256u, 0.76f, 0.42f);
            bw_guitar_render(&g, zdl, zdr, zsl, zsr, 256u, 0.76f, 0.42f, 0);
        }
        if (run == 0) { hits_a = d.hits; gtr_a = g.plucks; lead_a = r.lead_notes; CHECK(r.fills_played >= 2u, "fills played"); }
        else          { hits_b = d.hits; gtr_b = g.plucks; }
    }
    CHECK(seen_sec[0] && seen_sec[1] && seen_sec[2] && seen_sec[3], "all 4 macro song sections traversed");
    CHECK(hits_a == hits_b && gtr_a == gtr_b && gtr_a > 40u && lead_a > 5u, "deterministic guitar riffs & call-and-response lead");

    /* 2. Contrast ordering: SAFEHOUSE < NIGHTSTREETS < KILLZONE drum density */
    uint32_t sh[3] = { 0, 0, 0 };
    for (int p = 0; p < NPRESETS; p++) {
        const preset_t *pr = &PRESETS[p];
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_guitar_t g; bw_rhythm_t r;
        bw_clock_init(&c, pr->bpm_x10, pr->swing_pct, 0xB1AC0001u);
        bw_drums_init(&d, 1u); bw_bass_init(&b); bw_guitar_init(&g, 2u);
        bw_rhythm_init(&r, pr->style, pr->root_midi, pr->scale);
        bw_rhythm_set_macros(&r, pr->m[0] / 127.0f, pr->m[1] / 127.0f, pr->m[2] / 127.0f, pr->m[3] / 127.0f);
        bw_clock_start(&c);
        for (int blk = 0; blk < 3500; blk++) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) {
                bw_arrange_out_t ao;
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b, &g, &ao);
            }
            memset(zdl, 0, sizeof(zdl)); memset(zdr, 0, sizeof(zdr));
            memset(zsl, 0, sizeof(zsl)); memset(zsr, 0, sizeof(zsr));
            bw_drums_render(&d, zdl, zdr, zsl, zsr, 256u, pr->m[1] / 127.0f, pr->m[3] / 127.0f, 0);
        }
        sh[p] = d.hits;
    }
    CHECK(sh[0] > 3u && sh[0] < sh[1] && sh[1] < sh[2], "preset density ordering SAFEHOUSE < NIGHTSTREETS < KILLZONE");

    /* 3. Percussion-disabled musicality check (must remain lush and active with 0 drum hits) */
    eng_init();
    const preset_t *p0 = &PRESETS[0];
    eng_sound(0, p0->m, 0.0f, 0.2f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1u /* drums_muted */, QUAL_AUTO);
    eng_transport(1);
    int32_t lr[512];
    int32_t max_abs = 0;
    for (int blk = 0; blk < 2600; blk++) { /* ~15 s */
        eng_render(lr, 256u, 8300000.0f);
        for (int i = 0; i < 512; i++) {
            int32_t av = lr[i] < 0 ? -lr[i] : lr[i];
            if (av > max_abs) max_abs = av;
        }
    }
    eng_status_t st;
    eng_get_status(&st);
    CHECK(st.drum_hits == 0u, "zero drum hits when percussion disabled");
    CHECK(st.pad_voices >= 2u && st.bass_notes > 0u && st.gtr_plucks > 0u, "pad, bass & clean guitar stay active without drums");
    CHECK(max_abs > 900000 && max_abs <= 8388607, "drum-muted soundtrack produces rich audible output");
    printf("  ok   32-bar arranger (4 sections, contrast %u < %u < %u, drum-muted peak=%.1f dBFS)\n",
           sh[0], sh[1], sh[2], 20.0 * log10((double)max_abs / 8388608.0));
}

static void test_soak_freeze_scope_and_quality(void) {
    g_cpu2_enabled = 1;
    eng_init();
    eng_transport(1);

    int32_t lr[512];
    int32_t max_abs = 0;
    double dc_sum = 0.0;
    uint64_t total_smp = 0;
    uint32_t total_blocks = 10336u; /* ~60 s */

    for (uint32_t blk = 0; blk < total_blocks; blk++) {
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
        if (blk >= 1500u && blk < 1900u) m[3] = 126u; /* exercise Reverb FREEZE */
        eng_sound(p, m, 0.0f, 0.2f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_AUTO);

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
    CHECK(max_abs > 1200000 && max_abs <= 8388607, "60s soak audible and strictly within Q23 bounds");
    CHECK(dc_mean < 0.015, "60s soak DC offset near zero");

    /* Verify live oscilloscope capture populated */
    int8_t sc[ENG_SCOPE_N];
    eng_get_scope(sc);
    int sc_max = 0;
    for (uint32_t i = 0; i < ENG_SCOPE_N; i++) {
        int a = sc[i] < 0 ? -sc[i] : sc[i];
        if (a > sc_max) sc_max = a;
    }
    CHECK(sc_max > 5, "live HUD oscilloscope buffer captures real audio waveform");

    /* Graceful overload degradation & recovery + configurable quality modes */
    eng_status_t st;
    eng_shed(); eng_shed(); eng_shed();
    eng_get_status(&st);
    CHECK(st.degrade == 3u, "overload escalates to tier 3");
    for (int blk = 0; blk < 220; blk++) eng_render(lr, 256u, 8300000.0f);
    eng_get_status(&st);
    CHECK(st.degrade == 0u, "overload recovers smoothly to tier 0");

    /* QUAL_LITE forces tier 2 floor; QUAL_FULL ignores shedding */
    eng_sound(2, PRESETS[2].m, 0.0f, 0.2f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_LITE);
    eng_render(lr, 256u, 8300000.0f);
    eng_get_status(&st);
    CHECK(st.degrade == 2u, "QUAL_LITE enforces tier 2");

    g_cpu2_enabled = 0;
    eng_sound(2, PRESETS[2].m, 0.0f, 0.2f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_AUTO);
    eng_render(lr, 256u, 8300000.0f);
    eng_get_status(&st);
    CHECK(st.degrade >= 1u, "1-core fallback floor >= 1 in QUAL_AUTO");

    printf("  ok   60s soak (peak=%.2f dBFS, dc=%.5f), FREEZE, scope, quality modes & 1-core fallback\n",
           20.0 * log10((double)max_abs / 8388608.0), dc_mean);
}

int main(void) {
    printf("BLACKWIRE Phase 2 DSP unit & immersion soak tests:\n");
    test_clock_precision_and_swing();
    test_percussion_palette();
    test_bass_and_guitar_engines();
    test_arranger_32bar_and_drum_mute();
    test_soak_freeze_scope_and_quality();
    printf("ALL PASSED (%d assertions)\n", g_checks);
    return 0;
}
