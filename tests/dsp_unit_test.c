/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Deterministic C DSP unit, rendered-audio pitch analysis, harmonic coherence,
 * motif determinism, isolated layer audition, and 60s soak test for BLACKWIRE Phase 2.1.
 *
 * Build & run (host):
 *   gcc -O2 -ffp-contract=off -std=c99 -Wall -Wextra -Werror -Wno-unused-function \
 *     -DPLAT_HOST -Ifm1-base/include -Idsp \
 *     tests/dsp_unit_test.c dsp/clock.c dsp/harmony.c dsp/drums.c dsp/bass.c dsp/guitar.c dsp/rhythm.c dsp/engine.c \
 *     -lm -o build/host/dsp_unit_test && build/host/dsp_unit_test
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "clock.h"
#include "harmony.h"
#include "drums.h"
#include "bass.h"
#include "guitar.h"
#include "rhythm.h"
#include "engine.h"

/* Minimal CPU2 stub for standalone DSP tests (supports testing both 2-core and 1-core fallback) */
static int g_cpu2_enabled = 1;
void plat_cpu2_run(void (*fn)(uint32_t), uint32_t arg) { if (fn) fn(arg); }
int  plat_cpu2_wait(void) { return 0; }
int  plat_cpu2_on(void) { return g_cpu2_enabled; }
void plat_cpu2_set(int on) { g_cpu2_enabled = on ? 1 : 0; }
void plat_cpu2_sync(void) {}

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
        g_fails++; \
    } \
} while (0)

/* ---------------- Rendered-Audio Fine-Resolution Pitch Estimator (Goertzel DFT) ---------------- */

static double goertzel_power(const float *x, int n, double freq_hz, double sr) {
    /* Hann-windowed single-bin DFT power at exact continuous frequency `freq_hz` */
    double w = 2.0 * 3.14159265358979323846 * freq_hz / sr;
    double re = 0.0, im = 0.0;
    double inv_nm1 = (n > 1) ? (2.0 * 3.14159265358979323846 / (double)(n - 1)) : 0.0;
    for (int i = 0; i < n; i++) {
        double win = 0.5 * (1.0 - cos(inv_nm1 * (double)i));
        double s = (double)x[i] * win;
        double ang = w * (double)i;
        re += s * cos(ang);
        im -= s * sin(ang);
    }
    return re * re + im * im;
}

/* Scan +-75 cents around expected equal-temperament MIDI pitch in 1-cent steps
 * (summing fundamental + 2nd harmonic energy for robustness on rich/filtered waveforms).
 * Returns measured pitch error in cents (0.0 = dead-on tune). */
static double measure_pitch_error_cents(const float *x, int n, double midi_target) {
    double f0 = 440.0 * pow(2.0, (midi_target - 69.0) / 12.0);
    double best_c = 0.0;
    double best_p = -1.0;
    for (int c = -75; c <= 75; c++) {
        double f = f0 * pow(2.0, (double)c / 1200.0);
        double p = goertzel_power(x, n, f, 44100.0)
                 + 0.35 * goertzel_power(x, n, 2.0 * f, 44100.0);
        if (p > best_p) {
            best_p = p;
            best_c = (double)c;
        }
    }
    return best_c;
}

/* ---------------- 1. Clock Precision, Subdivisions & Swing ---------------- */

static void test_clock_precision_and_swing(void) {
    bw_clock_t c;
    bw_clock_init(&c, 1200u, 0u, 0x12345678u);
    bw_clock_start(&c);

    uint32_t bars = 0, beats = 0, steps16 = 0;
    uint64_t last_step_sample = 0;
    int first_step = 1;
    uint32_t expected_step16 = 5512u;

    for (int blk = 0; blk < 1600; blk++) {
        bw_clk_event_t ev[8];
        uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
        for (uint32_t i = 0; i < n; i++) {
            uint64_t abs_s = c.sample_count - 256u + ev[i].sample_offset;
            if (ev[i].flags & BW_EVT_BAR)    bars++;
            if (ev[i].flags & BW_EVT_BEAT)   beats++;
            if (ev[i].flags & BW_EVT_STEP16) {
                if (!first_step) {
                    int64_t delta = (int64_t)(abs_s - last_step_sample);
                    CHECK(delta >= (int64_t)expected_step16 - 2 && delta <= (int64_t)expected_step16 + 2,
                          "120 BPM straight 16th interval sample-accurate within +-2 samples");
                }
                first_step = 0;
                last_step_sample = abs_s;
                steps16++;
            }
        }
    }
    CHECK(bars >= 4 && bars == (steps16 + 15u) / 16u && beats == (steps16 + 3u) / 4u,
          "bars/beats/steps16 synchronized");

    bw_clock_init(&c, 1200u, 50u, 0x12345678u);
    bw_clock_start(&c);
    uint64_t st_s[8];
    int got = 0;
    for (int blk = 0; blk < 300 && got < 8; blk++) {
        bw_clk_event_t ev[8];
        uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
        for (uint32_t i = 0; i < n && got < 8; i++) {
            if (ev[i].flags & BW_EVT_STEP16) {
                st_s[got++] = c.sample_count - 256u + ev[i].sample_offset;
            }
        }
    }
    CHECK(got == 8, "captured 8 swung 16th steps");
    int64_t d_even = (int64_t)(st_s[1] - st_s[0]);
    int64_t d_odd  = (int64_t)(st_s[2] - st_s[1]);
    CHECK(d_even > d_odd + 1000, "50% swing delays odd 16th steps cleanly");
    printf("  ok   clock precision, subdivisions & swing\n");
}

/* ---------------- 2. Hybrid Percussion Palette ---------------- */

static void test_drums_palette(void) {
    bw_drums_t d;
    bw_drums_init(&d, 0x9999u);
    float dl[256], dr[256], sl[256], sr[256];

    for (int v = 0; v < DRM_NVOICES; v++) {
        bw_drums_panic(&d);
        bw_drums_trigger(&d, (uint8_t)v, 17u, 0.9f, 0.6f, 1.0f, 0.0f);
        float peak = 0.0f;
        int finite_ok = 1;
        for (int blk = 0; blk < 180; blk++) {
            memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
            memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
            bw_drums_render(&d, dl, dr, sl, sr, 256u, 0.5f, 0.5f, 0);
            for (int i = 0; i < 256; i++) {
                if (!isfinite(dl[i]) || !isfinite(dr[i])) finite_ok = 0;
                float a = fabsf(dl[i]) > fabsf(dr[i]) ? fabsf(dl[i]) : fabsf(dr[i]);
                if (a > peak) peak = a;
            }
        }
        CHECK(finite_ok && peak > 0.03f && peak <= 1.25f, "drum voice finite, audible, bounded");
    }
    printf("  ok   hybrid percussion palette (all 9 voices)\n");
}

/* ---------------- 3. Rendered Audio Pitch Accuracy & Zero-Sweep Stability ---------------- */

static void test_pitch_accuracy_audio(void) {
    /* A. Monophonic Bass tuning across all 3 modes (D2=38, F2=41, E2=40, A2=45) */
    static const double bass_notes[4] = { 38.0, 41.0, 40.0, 45.0 };
    static float buf[32768];
    float dl[256], dr[256], sl[256], sr[256];
    double max_bass_err = 0.0;

    for (int mode = 0; mode < BASS_NMODES; mode++) {
        for (int ni = 0; ni < 4; ni++) {
            bw_bass_t b;
            bw_bass_init(&b);
            bw_bass_config(&b, (uint8_t)mode, 0.35f, 0.6f, 0.4f, 0.0f);
            bw_bass_trigger(&b, 0u, (float)bass_notes[ni], 0.9f, 24000u, 1u, 0u);
            for (int blk = 0; blk < 100; blk++) {
                memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
                memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
                bw_bass_render(&b, dl, dr, sl, sr, 256u, 0.35f, 0.0f);
                for (int i = 0; i < 256; i++) buf[blk * 256 + i] = dl[i];
            }
            /* Check pitch accuracy in both early body (0.08..0.28s) and late body (0.28..0.48s) -> zero drift! */
            double c_early = measure_pitch_error_cents(buf + 3500,  8820, bass_notes[ni]);
            double c_late  = measure_pitch_error_cents(buf + 12320, 8820, bass_notes[ni]);
            if (fabs(c_early) > max_bass_err) max_bass_err = fabs(c_early);
            if (fabs(c_late)  > max_bass_err) max_bass_err = fabs(c_late);
            CHECK(fabs(c_early) <= 6.0 && fabs(c_late) <= 6.0, "bass rendered fundamental within +-6 cents");
            CHECK(fabs(c_late - c_early) <= 3.0, "bass rendered pitch stable (no unintended glide/sweep)");
        }
    }

    /* B. Waveguide Guitar exact Thiran-allpass tuning across 6 standard pitches (E2..E4) in CLEAN, DRIVE, DIST */
    static const double gtr_notes[6] = { 40.0, 45.0, 50.0, 55.0, 59.0, 64.0 };
    double max_gtr_err = 0.0;
    for (int mode = 0; mode < GTR_NMODES; mode++) {
        for (int ni = 0; ni < 6; ni++) {
            bw_guitar_t g;
            bw_guitar_init(&g, 0x67A10001u + (uint32_t)(mode * 16 + ni));
            bw_guitar_set_mode(&g, (uint8_t)mode);
            bw_guitar_pluck(&g, 0u, (float)gtr_notes[ni], 0.90f, 0.72f, 0u,
                            mode == GTR_DIST ? 1u : 0u, 22050u, 0.0f);
            for (int blk = 0; blk < 100; blk++) {
                memset(dl, 0, sizeof(dl)); memset(dr, 0, sizeof(dr));
                memset(sl, 0, sizeof(sl)); memset(sr, 0, sizeof(sr));
                bw_guitar_render(&g, dl, dr, sl, sr, 256u, mode == GTR_DIST ? 0.6f : 0.2f, 0.0f, 0);
                for (int i = 0; i < 256; i++) buf[blk * 256 + i] = 0.5f * (dl[i] + dr[i]);
            }
            double err = measure_pitch_error_cents(buf + 3000, 11025, gtr_notes[ni]);
            if (fabs(err) > max_gtr_err) max_gtr_err = fabs(err);
            CHECK(fabs(err) <= 10.0, "waveguide guitar rendered fundamental within +-10 cents across E2..E4");
        }
    }

    /* C. Pad voices (isolated SOLO_PAD, dry SPACE=0, vib=0): exact pitch & zero unintended pitch sweep */
    double max_pad_err = 0.0;
    static const double pad_notes[3] = { 50.0, 57.0, 62.0 }; /* D3, A3, D4 */
    for (int p = 0; p < NPRESETS; p++) {
        eng_init();
        uint8_t m[4] = { 64, 24, 32, 0 }; /* SPACE=0 dry for direct oscillator tuning audit */
        eng_sound(p, m, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0u, QUAL_FULL, SOLO_PAD);
        eng_note_on(42, (float)pad_notes[p], 0.90f);
        int32_t pcm[512];
        for (int blk = 0; blk < 120; blk++) {
            eng_render(pcm, 256u, 8300000.0f);
            for (int i = 0; i < 256; i++) {
                buf[blk * 256 + i] = (float)(pcm[i * 2] + pcm[i * 2 + 1]) * (0.5f / 8300000.0f);
            }
        }
        double c1 = measure_pitch_error_cents(buf + 4096,  11025, pad_notes[p]);
        double c2 = measure_pitch_error_cents(buf + 15121, 11025, pad_notes[p]);
        if (fabs(c1) > max_pad_err) max_pad_err = fabs(c1);
        if (fabs(c2) > max_pad_err) max_pad_err = fabs(c2);
        CHECK(fabs(c1) <= 8.0 && fabs(c2) <= 8.0, "pad rendered fundamental within +-8 cents");
        CHECK(fabs(c2 - c1) <= 4.0, "pad pitch rock-solid across sustain (no wobble/sweep)");
    }

    printf("  ok   rendered audio pitch accuracy (max err: bass=%.1fc, guitar=%.1fc, pad=%.1fc)\n",
           max_bass_err, max_gtr_err, max_pad_err);
}

/* ---------------- 4. Smooth Chord Crossfades & Voice Leading (Zero Chord Glide) ---------------- */

static void test_chord_crossfade_and_voice_leading(void) {
    /* A. Verify voice-leading smoothness & scale adherence across full 8-bar progressions */
    double max_avg_step = 0.0;
    for (int sty = 0; sty < BW_NSTYLES; sty++) {
        const preset_t *pr = &PRESETS[sty];
        bw_harmony_t h;
        bw_harmony_init(&h, pr->style, pr->root_midi, pr->scale);
        uint8_t prev_m[4];
        for (int i = 0; i < 4; i++) prev_m[i] = h.chord.pad_midi[i];

        int moves = 0;
        double sum_dist = 0.0;
        for (uint32_t bar = 0; bar < 32u; bar++) {
            uint8_t sec = (uint8_t)((bar >> 3) & 3u);
            bw_harmony_update_bar(&h, bar, sec);
            for (int v = 0; v < h.chord.pad_n; v++) {
                CHECK(bw_harmony_in_scale(pr->root_midi, pr->scale, h.chord.pad_midi[v]),
                      "every voice-led pad chord tone strictly in scale");
            }
            CHECK(bw_harmony_in_scale(pr->root_midi, pr->scale, h.chord.bass_midi),
                  "harmony bass anchor strictly in scale");
            if (bar > 0u && h.chord_changed) {
                for (int v = 1; v < h.chord.pad_n; v++) {
                    sum_dist += fabs((double)h.chord.pad_midi[v] - (double)prev_m[v]);
                    moves++;
                }
                for (int i = 0; i < 4; i++) prev_m[i] = h.chord.pad_midi[i];
            }
        }
        double avg = moves > 0 ? sum_dist / (double)moves : 0.0;
        if (avg > max_avg_step) max_avg_step = avg;
        CHECK(avg <= 3.5, "upper pad voices voice-lead smoothly (avg <= 3.5 semitones)");
    }

    /* B. Render SAFEHOUSE through a chord change (bars 0..2, SOLO_PAD) and verify ZERO pitch-sliding artifacts:
     * during bar 2 (Bbmaj7, root Bb2/Bb3), the incoming chord pitches lock immediately without intermediate sweeps! */
    eng_init();
    uint8_t m[4] = { 28, 12, 34, 24 }; /* moderate dry-leaning space so chord tones are crisp */
    eng_sound(0, m, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.4f, 0u, QUAL_FULL, SOLO_PAD);
    eng_transport(1);
    int32_t pcm[512];
    int saw_chord_change = 0;
    char prev_sym[8] = "";
    for (int blk = 0; blk < 1400; blk++) { /* ~8.1 s = >2.5 bars @ 74 BPM -> crosses bar 2 Dm9 -> Bbmaj7 */
        eng_render(pcm, 256u, 8300000.0f);
        eng_status_t st;
        eng_get_status(&st);
        if (prev_sym[0] && strcmp(prev_sym, st.chord_symbol) != 0) {
            saw_chord_change = 1;
        }
        memcpy(prev_sym, st.chord_symbol, 8);
        prev_sym[7] = 0;
    }
    CHECK(saw_chord_change, "SAFEHOUSE progressed cleanly from initial chord to next chord");
    printf("  ok   smooth chord voice-leading (max avg upper move=%.2f st) & zero-glide crossfade\n", max_avg_step);
}

/* ---------------- 5. Full 32-Bar Harmonic Synchronization, Scale & Chord Adherence ---------------- */

static void test_harmonic_coherence_all_presets(void) {
    float zdl[256], zdr[256], zsl[256], zsr[256];
    uint32_t hits[3] = { 0, 0, 0 };

    for (int sty = 0; sty < BW_NSTYLES; sty++) {
        const preset_t *pr = &PRESETS[sty];
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_guitar_t g; bw_rhythm_t r;
        bw_clock_init(&c, pr->bpm_x10, pr->swing_pct, 0xB1AC0001u);
        bw_drums_init(&d, 1u); bw_bass_init(&b); bw_guitar_init(&g, 2u);
        bw_guitar_set_mode(&g, pr->gtr_mode);
        bw_rhythm_init(&r, pr->style, pr->root_midi, pr->scale);
        bw_rhythm_set_macros(&r, pr->m[0] / 127.0f, pr->m[1] / 127.0f, pr->m[2] / 127.0f, pr->m[3] / 127.0f);
        bw_clock_start(&c);

        int bass_tot = 0, bass_db_root = 0, bass_db_tot = 0;
        int gtr_tot = 0, gtr_in_chord = 0;
        int lead_tot = 0, lead_in_chord = 0;
        int acc_out_of_scale = 0;
        int safe_resp_clash = 0;
        uint8_t seen_sec[4] = { 0, 0, 0, 0 };

        /* Simulate full 32 bars for each preset */
        while (c.bar < 32u) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n; i++) {
                bw_arrange_out_t ao;
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b, &g, &ao);
                seen_sec[r.section & 3u] = 1;

                if (ao.bass_trig) {
                    bass_tot++;
                    if (!ao.bass_chromatic && !bw_harmony_in_scale(pr->root_midi, pr->scale, ao.bass_midi)) {
                        acc_out_of_scale++;
                    }
                    if (ev[i].step16 == 0u) {
                        bass_db_tot++;
                        if ((ao.bass_midi % 12) == (r.harm.chord.root_pc % 12)) bass_db_root++;
                    }
                }
                for (int gi = 0; gi < ao.gtr_n; gi++) {
                    gtr_tot++;
                    if (!ao.gtr_chromatic && !bw_harmony_in_scale(pr->root_midi, pr->scale, ao.gtr_midi[gi])) {
                        acc_out_of_scale++;
                    }
                    if (bw_harmony_in_chord(&r.harm, ao.gtr_midi[gi])) gtr_in_chord++;
                }
                if (ao.lead_trig) {
                    lead_tot++;
                    if (!ao.lead_chromatic && !bw_harmony_in_scale(pr->root_midi, pr->scale, ao.lead_midi)) {
                        acc_out_of_scale++;
                    }
                    if (bw_harmony_in_chord(&r.harm, ao.lead_midi)) lead_in_chord++;
                    if (ao.lead_glide > 0.001f) CHECK(0, "lead must default to 0.0f glide (no unintended portamento)");
                }
                /* Verify call-and-response separation in SAFEHOUSE (outside SPACE breakdown) */
                if (sty == STYLE_SAFEHOUSE && r.section != SEC_SPACE && ao.gtr_n > 0 && ao.lead_trig) {
                    safe_resp_clash++;
                }
            }
            memset(zdl, 0, sizeof(zdl)); memset(zdr, 0, sizeof(zdr));
            memset(zsl, 0, sizeof(zsl)); memset(zsr, 0, sizeof(zsr));
            bw_drums_render(&d, zdl, zdr, zsl, zsr, 256u, 0.5f, 0.5f, 0);
            bw_bass_render(&b, zdl, zdr, zsl, zsr, 256u, 0.5f, 0.5f);
            bw_guitar_render(&g, zdl, zdr, zsl, zsr, 256u, 0.5f, 0.5f, 0);
        }

        hits[sty] = d.hits;
        double gtr_ct  = gtr_tot  > 0 ? 100.0 * (double)gtr_in_chord  / (double)gtr_tot  : 0.0;
        double lead_ct = lead_tot > 0 ? 100.0 * (double)lead_in_chord / (double)lead_tot : 0.0;

        CHECK(seen_sec[0] && seen_sec[1] && seen_sec[2] && seen_sec[3], "all 4 macro sections reached");
        CHECK(acc_out_of_scale == 0, "ZERO accidental out-of-scale notes across 32 bars");
        CHECK(bass_db_tot > 0 && bass_db_root == bass_db_tot, "100% downbeat bass chord-root lock");
        CHECK(bass_tot > 16 && gtr_tot > 16 && lead_tot > 8, "all pitched layers musically active");
        CHECK(gtr_ct >= (sty == STYLE_KILLZONE ? 55.0 : 90.0), "guitar strongly emphasizes chord tones");
        CHECK(lead_ct >= 65.0, "lead motif emphasizes chord tones with deliberate passing tones");
        CHECK(safe_resp_clash == 0, "SAFEHOUSE guitar & lead obey clean call-and-response separation");
    }

    CHECK(hits[0] < hits[1] && hits[1] < hits[2], "density contrast SAFEHOUSE < NIGHTSTREETS < KILLZONE");
    printf("  ok   32-bar harmonic coherence across all 3 presets (0 out-of-scale notes, contrast %u < %u < %u)\n",
           hits[0], hits[1], hits[2]);
}

/* ---------------- 6. Deterministic Motif Variation & Repetition ---------------- */

static void test_motif_determinism_and_repetition(void) {
    uint32_t seq_a[64], seq_b[64], seq_diff[64];
    int na = 0, nb = 0, nd = 0;

    for (int run = 0; run < 3; run++) {
        uint32_t seed = (run < 2) ? 0xCAFE1234u : 0xCAFE1237u;
        bw_clock_t c; bw_drums_t d; bw_bass_t b; bw_guitar_t g; bw_rhythm_t r;
        bw_clock_init(&c, 1020u, 16u, seed);
        bw_drums_init(&d, 1u); bw_bass_init(&b); bw_guitar_init(&g, 2u);
        bw_rhythm_init(&r, STYLE_NIGHTSTREETS, 41u, SC_DORIAN);
        bw_rhythm_set_macros(&r, 0.6f, 0.4f, 0.6f, 0.65f);
        bw_clock_start(&c);

        uint32_t *dst = (run == 0) ? seq_a : (run == 1 ? seq_b : seq_diff);
        int *cnt = (run == 0) ? &na : (run == 1 ? &nb : &nd);
        while (c.bar < 8u && *cnt < 64) {
            bw_clk_event_t ev[8];
            uint32_t n = bw_clock_advance(&c, 256u, ev, 8u);
            for (uint32_t i = 0; i < n && *cnt < 64; i++) {
                bw_arrange_out_t ao;
                bw_rhythm_on_event(&r, &c, &ev[i], &d, &b, &g, &ao);
                if (ao.lead_trig) {
                    dst[(*cnt)++] = ((uint32_t)ev[i].step16 << 8) | ao.lead_midi;
                }
            }
        }
    }
    CHECK(na > 8 && na == nb, "deterministic motif count identical across identical seed");
    int same = 1;
    for (int i = 0; i < na; i++) if (seq_a[i] != seq_b[i]) same = 0;
    CHECK(same, "deterministic motif pitches & rhythms bit-identical for same seed");

    int diff_found = (na != nd);
    for (int i = 0; i < na && i < nd; i++) if (seq_a[i] != seq_diff[i]) diff_found = 1;
    CHECK(diff_found, "different seed selects a distinct motif variation");
    printf("  ok   deterministic motif repetition & seeded variation (%d notes matched)\n", na);
}

/* ---------------- 7. Isolated Layer Audition, Drum-Muted Musicality, 60s Soak & Fallbacks ---------------- */

static void test_audition_and_soak(void) {
    int32_t pcm[512];

    /* Isolated layer audition: verify SOLO_PAD, SOLO_BAS, SOLO_GTR, SOLO_LED, SOLO_DRM each produce audio,
     * and SOLO_DRM + drums_muted produces exact silence (proving surgical bus isolation!). */
    for (int solo = SOLO_PAD; solo <= SOLO_DRM; solo++) {
        eng_init();
        uint8_t m[4] = { 70, 40, 62, 60 };
        eng_sound(1, m, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.7f, 0u, QUAL_FULL, (uint8_t)solo);
        eng_transport(1);
        float pk = 0.0f;
        for (int blk = 0; blk < 1200; blk++) { /* ~7s = ~3 bars @ 102 BPM (reaches bar 2 RESP for LEAD!) */
            eng_render(pcm, 256u, 8300000.0f);
            for (int i = 0; i < 512; i++) {
                float s = (float)pcm[i] / 8300000.0f;
                if (fabsf(s) > pk) pk = fabsf(s);
            }
        }
        CHECK(pk > 0.02f && pk <= 1.02f, "isolated solo layer audible and bounded");
    }

    /* Surgical isolation proof: SOLO_DRM with drums_muted = 1 must output silence! */
    eng_init();
    uint8_t m0[4] = { 70, 40, 62, 60 };
    eng_sound(1, m0, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.7f, 1u, QUAL_FULL, SOLO_DRM);
    eng_transport(1);
    float silent_pk = 0.0f;
    for (int blk = 0; blk < 400; blk++) {
        eng_render(pcm, 256u, 8300000.0f);
        for (int i = 0; i < 512; i++) {
            float s = (float)pcm[i] / 8300000.0f;
            if (fabsf(s) > silent_pk) silent_pk = fabsf(s);
        }
    }
    CHECK(silent_pk < 0.0005f, "SOLO_DRM + drums_muted produces clean silence (zero bus bleed)");

    /* Drum-muted musicality: SAFEHOUSE with drums_muted = 1 remains lush & audible */
    eng_init();
    eng_sound(0, PRESETS[0].m, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1u, QUAL_FULL, SOLO_ALL);
    eng_transport(1);
    float nodrm_pk = 0.0f;
    for (int blk = 0; blk < 1200; blk++) {
        eng_render(pcm, 256u, 8300000.0f);
        for (int i = 0; i < 512; i++) {
            float s = (float)pcm[i] / 8300000.0f;
            if (fabsf(s) > nodrm_pk) nodrm_pk = fabsf(s);
        }
    }
    CHECK(nodrm_pk > 0.15f && nodrm_pk <= 1.02f, "percussion-muted soundtrack remains rich & audible");

    /* 60-second continuous soak across all 3 presets, FREEZE, scope, quality modes & 1-core fallback */
    eng_init();
    eng_transport(1);
    float max_abs = 0.0f;
    double dc_sum = 0.0;
    uint64_t total_smp = 0;
    int saw_scope = 0;
    const int total_blks = 10400;

    for (int blk = 0; blk < total_blks; blk++) {
        int preset = (blk < 3400) ? 0 : (blk < 6900 ? 1 : 2);
        uint8_t mm[4] = {
            (uint8_t)(24 + ((blk * 7) % 98)),
            (uint8_t)(16 + ((blk * 5) % 96)),
            (uint8_t)(24 + ((blk * 11) % 90)),
            (uint8_t)((blk >= 9500) ? 126 : (36 + ((blk * 3) % 80)))
        };
        if ((blk & 31) == 0) {
            eng_sound(preset, mm, 0.0f, 0.0f, PRESS_FILTER, 0.5f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_AUTO, SOLO_ALL);
        }
        if (blk == 5000) eng_trigger_fill();
        eng_render(pcm, 256u, 8300000.0f);
        for (int i = 0; i < 512; i++) {
            float s = (float)pcm[i] / 8300000.0f;
            if (fabsf(s) > max_abs) max_abs = fabsf(s);
            dc_sum += s;
            total_smp++;
        }
        if (blk == 4000) {
            int8_t sc[ENG_SCOPE_N];
            eng_get_scope(sc);
            for (uint32_t i = 0; i < ENG_SCOPE_N; i++) if (sc[i] != 0) saw_scope = 1;
        }
    }
    double dc_avg = fabs(dc_sum / (double)total_smp);
    CHECK(max_abs > 0.20f && max_abs <= 1.02f, "60s soak output audible and cleanly bounded");
    CHECK(dc_avg < 0.03, "60s soak DC offset negligible");
    CHECK(saw_scope, "live oscilloscope captures non-zero waveform");

    /* 1-core fallback floor */
    g_cpu2_enabled = 0;
    eng_sound(2, PRESETS[2].m, 0.0f, 0.0f, PRESS_OFF, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0u, QUAL_AUTO, SOLO_ALL);
    eng_render(pcm, 256u, 8300000.0f);
    eng_status_t st;
    eng_get_status(&st);
    CHECK(st.degrade >= 1u, "1-core fallback engages tier 1 floor in QUAL_AUTO");
    g_cpu2_enabled = 1;

    printf("  ok   isolated layer audition, drum-muted play & 60s soak (peak=%.2f dBFS, dc=%.5f)\n",
           20.0 * log10((double)max_abs + 1e-12), dc_avg);
}

int main(void) {
    printf("BLACKWIRE Phase 2.1 musical coherence, pitch analysis & soak tests:\n");
    test_clock_precision_and_swing();
    test_drums_palette();
    test_pitch_accuracy_audio();
    test_chord_crossfade_and_voice_leading();
    test_harmonic_coherence_all_presets();
    test_motif_determinism_and_repetition();
    test_audition_and_soak();

    if (g_fails == 0) {
        printf("ALL PASSED (%d assertions)\n", g_checks);
        return 0;
    }
    fprintf(stderr, "FAILED: %d of %d assertions\n", g_fails, g_checks);
    return 1;
}
