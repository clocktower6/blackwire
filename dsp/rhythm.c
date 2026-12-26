/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
/* Phase 2.1 Motif-Based Cohesive Soundtrack Arranger:
 *   - Every pitched layer (Pads, Bass, Guitar, Lead) queries the single shared bw_harmony_t.
 *   - Melodies, arpeggios, and riffs use recognizable, original motifs structured in
 *     A - A' - B - A'' phrases with deliberate repetition, rests, chord-tone emphasis,
 *     and controlled variations seeded deterministically.
 *   - Zero unintended portamento, zero random bass slides, zero out-of-scale chatter. */
#include "rhythm.h"
#include "fastmath.h"

/* ---------------- Motif Role Codes ---------------- */
enum {
    MR_REST      = 0,  /* deliberate silence */
    MR_ROOT      = 1,  /* active chord root */
    MR_THIRD     = 2,  /* active chord 3rd (or sus2) */
    MR_FIFTH     = 3,  /* active chord 5th */
    MR_EXT       = 4,  /* active chord 7th / 9th color tone */
    MR_PASS_UP   = 5,  /* diatonic passing tone +1 degree above 3rd/5th */
    MR_PASS_DN   = 6,  /* diatonic passing tone -1 degree below 5th/3rd */
    MR_APPROACH  = 7,  /* deliberate diatonic (or cadential) approach into next chord root */
    MR_OCT_ROOT  = 8,  /* chord root +1 octave (expressive peak) */
    MR_PHRYG_B2  = 9   /* scale degree +1 above tonic (deliberate Phrygian/Dorian color) */
};

/* ---------------- Curated Lead Melodic Motifs (4 per style, 16 steps each) ----------------
 * Played in RESPONSE bars (bars 2-3 & 6-7) and SPACE breakdown with generous rests!
 * Each motif has a clear contour, chord-tone anchors on strong beats, passing tones on weak beats,
 * and clean resolution on phrase endings. */

static const uint8_t LEAD_MOTIFS[BW_NSTYLES][4][16] = {
    /* STYLE_SAFEHOUSE: warm, lyrical, melancholic — slow half/quarter pacing, plenty of air */
    {
        /* Motif 0: gentle descending sigh (5th -> 3rd -> passing -> root, rest) */
        { MR_FIFTH, 0, 0, 0,  MR_THIRD, 0, 0, 0,  MR_PASS_DN, 0, MR_ROOT, 0,  0, 0, 0, 0 },
        /* Motif 1: reaching upward contemplation (3rd -> 5th -> 9th -> 5th, rest) */
        { 0, 0, MR_THIRD, 0,  0, 0, MR_FIFTH, 0,  MR_EXT, 0, 0, 0,  MR_FIFTH, 0, 0, 0 },
        /* Motif 2: suspended bell echo (root -> 5th -> 3rd, long breath) */
        { MR_ROOT, 0, 0, 0,  0, 0, MR_FIFTH, 0,  0, 0, MR_THIRD, 0,  0, 0, 0, 0 },
        /* Motif 3: warm aeolian arch (5th -> ext -> 5th -> 3rd) */
        { MR_FIFTH, 0, 0, 0,  MR_EXT, 0, 0, 0,  MR_FIFTH, 0, 0, 0,  MR_THIRD, 0, 0, 0 },
    },
    /* STYLE_NIGHTSTREETS: mysterious noir synth theme — syncopated, memorable, cinematic */
    {
        /* Motif 0: noir inquiry (5th -> ext -> 5th -> 3rd, rest) */
        { MR_FIFTH, 0, 0, MR_EXT,  0, 0, MR_FIFTH, 0,  0, 0, MR_THIRD, 0,  0, 0, 0, 0 },
        /* Motif 1: neon descent (oct -> 5th -> pass_dn -> 3rd -> root) */
        { 0, 0, MR_OCT_ROOT, 0,  0, 0, MR_FIFTH, 0,  MR_PASS_DN, 0, MR_THIRD, 0,  0, 0, MR_ROOT, 0 },
        /* Motif 2: midnight pulse (root -> 3rd -> 5th -> rest -> ext -> 5th) */
        { MR_ROOT, 0, MR_THIRD, 0,  MR_FIFTH, 0, 0, 0,  0, 0, MR_EXT, 0,  MR_FIFTH, 0, 0, 0 },
        /* Motif 3: rain-slick silhouette (3rd -> pass_up -> 5th -> rest -> approach) */
        { 0, 0, MR_THIRD, 0,  MR_PASS_UP, 0, MR_FIFTH, 0,  0, 0, 0, 0,  MR_THIRD, 0, MR_APPROACH, 0 },
    },
    /* STYLE_KILLZONE: sparse, razor-sharp Phrygian counter-stabs on turnaround/breakdown bars */
    {
        /* Motif 0: menacing Phrygian warning (5th -> b2 -> root) */
        { 0, 0, 0, 0,  MR_FIFTH, 0, 0, 0,  0, 0, MR_PHRYG_B2, 0,  MR_ROOT, 0, 0, 0 },
        /* Motif 1: high siren tension (oct -> b2 -> 5th) */
        { MR_OCT_ROOT, 0, 0, 0,  0, 0, MR_PHRYG_B2, 0,  0, 0, 0, 0,  MR_FIFTH, 0, 0, 0 },
        /* Motif 2: cold industrial answer (root -> 5th -> b2 -> root) */
        { 0, 0, MR_ROOT, 0,  0, 0, MR_FIFTH, 0,  0, 0, 0, 0,  MR_PHRYG_B2, 0, MR_ROOT, 0 },
        /* Motif 3: stark octave call (5th -> oct -> 5th) */
        { 0, 0, 0, 0,  MR_FIFTH, 0, 0, 0,  MR_OCT_ROOT, 0, 0, 0,  MR_FIFTH, 0, 0, 0 },
    },
};

/* ---------------- Curated Guitar Arpeggio & Riff Motifs ---------------- */

/* SAFEHOUSE clean ambient guitar arpeggio motifs (chord tones only -> crystal harmonic unity!) */
static const uint8_t GTR_SAFE_MOTIFS[4][16] = {
    { MR_ROOT, 0, 0, 0,  MR_FIFTH, 0, 0, 0,  MR_EXT, 0, 0, 0,  MR_THIRD, 0, 0, 0 },
    { MR_ROOT, 0, 0, MR_FIFTH,  0, 0, MR_THIRD, 0,  0, 0, MR_EXT, 0,  0, 0, 0, 0 },
    { MR_ROOT, 0, 0, 0,  0, 0, MR_FIFTH, 0,  MR_THIRD, 0, 0, 0,  MR_EXT, 0, 0, 0 },
    { 0, 0, MR_ROOT, 0,  0, 0, MR_THIRD, 0,  0, 0, MR_FIFTH, 0,  0, 0, MR_EXT, 0 },
};

/* NIGHTSTREETS nocturnal off-beat driven guitar motifs (lock into pockets between kick & bass!) */
static const uint8_t GTR_STREET_MOTIFS[4][16] = {
    { 0, 0, MR_ROOT, 0,  0, 0, MR_FIFTH, 0,  0, 0, MR_THIRD, 0,  0, 0, MR_EXT, 0 },
    { 0, 0, MR_FIFTH, 0, 0, 0, MR_THIRD, 0,  0, 0, MR_ROOT, 0,   0, 0, MR_FIFTH, 0 },
    { 0, 0, MR_ROOT, 0,  0, 0, MR_EXT, 0,    0, 0, MR_FIFTH, 0,  MR_THIRD, 0, 0, 0 },
    { 0, 0, MR_THIRD, 0, 0, 0, MR_FIFTH, 0,  0, 0, MR_EXT, 0,    0, 0, MR_ROOT, 0 },
};

/* KILLZONE distorted guitar riff templates (0=rest, 1=palm-mute root chug, 2=ringing power-5th chord,
 * 3=palm-mute b2 tension chug, 4=ringing b2/turnaround power-5th).
 * Notice steps 4,5 and 12,13 stay open so the industrial snare cracks straight through (zero mud)! */
enum {
    KR_REST = 0,
    KR_CHUG_R = 1,
    KR_RING_5 = 2,
    KR_CHUG_T = 3,
    KR_RING_T = 4
};

static const uint8_t GTR_KILL_RIFFS[4][16] = {
    /* Riff 0: Classic driving industrial chug + open power-5th accents */
    { KR_CHUG_R, 0, KR_CHUG_R, KR_CHUG_R,  0, 0, KR_RING_5, 0,  KR_CHUG_R, 0, KR_CHUG_R, 0,  0, 0, KR_RING_T, 0 },
    /* Riff 1: Heavy syncopated mechanical stomp */
    { KR_RING_5, 0, 0, KR_CHUG_R,          0, 0, KR_CHUG_R, 0,  KR_RING_5, 0, KR_CHUG_R, KR_CHUG_T, 0, 0, KR_RING_5, 0 },
    /* Riff 2: Relentless palm-mute gallop with Phrygian stab */
    { KR_CHUG_R, 0, KR_CHUG_R, KR_CHUG_T,  0, 0, KR_RING_5, 0,  KR_CHUG_R, 0, KR_CHUG_R, KR_CHUG_R, 0, 0, KR_RING_T, 0 },
    /* Riff 3: Brutal half-time power chord march */
    { KR_RING_5, 0, KR_CHUG_R, 0,          0, 0, KR_CHUG_R, KR_CHUG_R, KR_RING_5, 0, 0, KR_CHUG_T,  0, 0, KR_RING_T, 0 },
};

/* ---------------- Curated Percussion Grids (cohesive, musical grooves) ---------------- */
static const uint8_t KICK_WT[BW_NSTYLES][16] = {
    { 82, 0, 0, 0,   0, 0, 0, 0,    44, 0, 0, 0,    0, 0, 0, 0 },
    { 98, 0, 0, 0,   0, 0, 62, 0,   88, 0, 0, 0,    0, 0, 52, 0 },
    {100, 0, 0, 52,  0, 0, 74, 0,  100, 0, 48, 0,   0, 0, 72, 0 },
};
static const uint8_t SNARE_WT[BW_NSTYLES][16] = {
    { 0, 0, 0, 0,   38, 0, 0, 0,    0, 0, 0, 0,    48, 0, 0, 0 },
    { 0, 0, 0, 0,   92, 0, 0, 22,   0, 0, 0, 0,    96, 0, 0, 24 },
    { 0, 0, 0, 0,  100, 0, 0, 28,   0, 0, 0, 0,   100, 0, 0, 32 },
};
static const uint8_t HAT_WT[BW_NSTYLES][16] = {
    { 0, 0, 24, 0,   0, 0, 20, 0,   0, 0, 26, 0,    0, 0, 20, 0 },
    { 64, 0, 82, 24, 62, 0, 84, 28, 66, 0, 82, 26,  62, 0, 86, 30 },
    { 90, 42, 94, 48, 86, 40, 96, 52, 90, 42, 94, 50, 86, 42, 96, 56 },
};
static const uint8_t METAL_WT[BW_NSTYLES][16] = {
    { 0, 0, 0, 0,    0, 0, 0, 0,    0, 0, 16, 0,    0, 0, 0, 0 },
    { 0, 0, 0, 0,    0, 0, 26, 0,   0, 0, 0, 0,     0, 0, 30, 0 },
    { 0, 0, 36, 0,   0, 0, 48, 0,   0, 0, 40, 0,    0, 0, 52, 0 },
};

/* ---------------- Motif Pitch Resolution via Centralized Harmonic Director ---------------- */

static int resolve_role_midi(const bw_harmony_t *h, uint8_t role, int min_m, int max_m,
                             int allow_chrom, uint8_t *out_chrom) {
    if (out_chrom) *out_chrom = 0;
    switch (role) {
    case MR_ROOT:
        return bw_harmony_chord_note(h, 0, min_m, max_m);
    case MR_THIRD:
        return bw_harmony_chord_note(h, 1, min_m, max_m);
    case MR_FIFTH:
        return bw_harmony_chord_note(h, 2, min_m, max_m);
    case MR_EXT:
        return bw_harmony_chord_note(h, 3, min_m, max_m);
    case MR_OCT_ROOT: {
        int m = bw_harmony_chord_note(h, 0, min_m + 7, max_m);
        return m;
    }
    case MR_PASS_UP: {
        int base = bw_harmony_chord_note(h, 1, min_m, max_m - 2);
        return bw_harmony_scale_step(h, base, 1);
    }
    case MR_PASS_DN: {
        int base = bw_harmony_chord_note(h, 2, min_m + 2, max_m);
        return bw_harmony_scale_step(h, base, -1);
    }
    case MR_PHRYG_B2: {
        /* Scale degree +1 above tonic (b2 in Phrygian, 2nd/9th in Dorian/Minor) — strictly in scale! */
        int m = bw_scale_note(h->root_midi, h->scale, 1);
        int mid = (min_m + max_m) / 2;
        while (m < min_m) m += 12;
        while (m > max_m) m -= 12;
        if (m + 12 <= max_m && (mid - m) > (m + 12 - mid)) m += 12;
        return m;
    }
    case MR_APPROACH: {
        int target = bw_scale_note(h->root_midi, h->scale, h->next_degree);
        while (target < min_m) target += 12;
        while (target > max_m) target -= 12;
        return bw_harmony_approach_note(h, target, allow_chrom, out_chrom);
    }
    default:
        return bw_harmony_chord_note(h, 0, min_m, max_m);
    }
}

/* ---------------- Lifecycle ---------------- */

void bw_rhythm_init(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale) {
    r->style = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    r->root_midi = root_midi;
    r->scale = scale < BW_NSCALES ? scale : SC_MINOR;
    r->drums_muted = 0;
    r->intensity = 0.5f;
    r->grit = 0.35f;
    r->motion = 0.5f;
    r->space = 0.5f;
    r->force_fill = 0;
    r->motif_gtr = 0;
    r->motif_lead = 0;
    r->motif_bass = 0;
    r->step_drum_mask = 0;
    r->step_bass_mask = 0;
    r->step_gtr_mask = 0;
    r->last_step16 = 0;
    r->phrase_bar = 0;
    r->section = SEC_BREATHE;
    r->in_fill = 0;
    r->call_phase = 0;
    r->layers_active = 0;
    r->fills_played = 0;
    r->lead_notes = 0;
    bw_harmony_init(&r->harm, r->style, r->root_midi, r->scale);
    r->last_bass_note = r->harm.chord.bass_midi;
    r->last_lead_note = (uint8_t)bw_harmony_chord_note(&r->harm, 2, 62, 76);
}

void bw_rhythm_set_style(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale) {
    r->style = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    r->root_midi = root_midi;
    r->scale = scale < BW_NSCALES ? scale : SC_MINOR;
    bw_harmony_set_context(&r->harm, r->style, r->root_midi, r->scale);
}

void bw_rhythm_set_macros(bw_rhythm_t *r, float intensity, float grit, float motion, float space) {
    r->intensity = fm_clampf(intensity, 0.0f, 1.0f);
    r->grit = fm_clampf(grit, 0.0f, 1.0f);
    r->motion = fm_clampf(motion, 0.0f, 1.0f);
    r->space = fm_clampf(space, 0.0f, 1.0f);
}

void bw_rhythm_set_drums_muted(bw_rhythm_t *r, uint8_t muted) {
    r->drums_muted = muted ? 1u : 0u;
}

void bw_rhythm_trigger_fill(bw_rhythm_t *r) {
    r->force_fill = 1;
}

/* ---------------- Main 16th-Note Cohesive Arranger ---------------- */

static void eval_step16(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out) {
    uint32_t bar  = ev->bar;
    uint8_t  st   = ev->step16;
    uint16_t off  = ev->sample_offset;
    uint32_t seed = clk->seed;
    uint8_t  sty  = r->style;
    uint8_t  pbar = (uint8_t)(bar & 7u);
    uint8_t  sec  = (uint8_t)((bar >> 3) & 3u);
    uint32_t cyc  = bar >> 5;

    /* Select primary motifs deterministically from mixed seed (+ shift every 32-bar cycle) */
    uint32_t mhash = seed * 2654435761u;
    r->motif_gtr  = (uint8_t)(((mhash >> 24) + cyc) & 3u);
    r->motif_lead = (uint8_t)(((mhash >> 20) + cyc) & 3u);
    r->motif_bass = (uint8_t)((mhash >> 16) & 1u);

    r->last_step16 = st;
    r->phrase_bar  = pbar;
    r->section     = sec;
    r->call_phase  = (uint8_t)((pbar & 2u) ? 1u : 0u); /* bars 0-1, 4-5 CALL; bars 2-3, 6-7 RESP */

    /* Update centralized Harmonic Director cleanly on every bar downbeat */
    if (st == 0u) {
        r->step_drum_mask = 0;
        r->step_bass_mask = 0;
        r->step_gtr_mask  = 0;
        r->in_fill        = 0;
        r->layers_active  = (uint8_t)(r->layers_active & (1u << 3));

        bw_harmony_set_context(&r->harm, sty, r->root_midi, r->scale);
        bw_harmony_update_bar(&r->harm, bar, sec);

        if (r->harm.chord_changed || bar == 0u) {
            out->chord_changed = 1;
            out->chord_n = r->harm.chord.pad_n;
            for (int i = 0; i < 4; i++) out->chord_midi[i] = r->harm.chord.pad_midi[i];
            if (sty == STYLE_SAFEHOUSE) {
                out->chord_vel = 0.58f + 0.24f * r->space;
            } else if (sty == STYLE_NIGHTSTREETS) {
                out->chord_vel = 0.48f + 0.24f * r->space;
            } else {
                out->chord_vel = (sec == SEC_SPACE) ? (0.48f + 0.22f * r->space)
                                                    : (0.28f + 0.18f * r->space);
            }
            r->layers_active |= (1u << 3); /* PAD active */
        }
    }

    const bw_harmony_t *H = &r->harm;

    /* Orchestration gates: clear layer roles & breathing space! */
    int breakdown_silence = (sec == SEC_SPACE && pbar < 4u);
    int intro_breath      = (sec == SEC_BREATHE && pbar < 2u && sty == STYLE_SAFEHOUSE);
    int allow_drums       = !r->drums_muted && !breakdown_silence && !intro_breath;
    int allow_bass        = !(sec == SEC_SPACE && pbar < 2u && sty == STYLE_SAFEHOUSE);
    int allow_gtr         = (sec >= SEC_EMERGE) || (pbar >= 1u) || (sty == STYLE_KILLZONE);
    /* Lead speaks in RESP bars (2-3, 6-7) & SPACE breakdown so it NEVER fights guitar CALLs! */
    int allow_lead        = (r->call_phase == 1u) || (sec == SEC_SPACE && pbar < 4u);

    float sec_energy = (sec == SEC_BREATHE) ? 0.72f
                     : (sec == SEC_EMERGE)  ? 0.92f
                     : (sec == SEC_DRIVE)   ? 1.06f
                     : 0.62f;

    int auto_fill = !r->drums_muted && (
                        (pbar == 7u && st >= 10u && r->intensity > 0.16f) ||
                        (sec == SEC_SPACE && pbar == 3u && st >= 12u)
                    );
    int is_fill = auto_fill || (!r->drums_muted && r->force_fill && st >= 8u);
    r->in_fill = (uint8_t)(is_fill ? 1 : 0);
    if (r->force_fill && st == 15u) r->force_fill = 0;
    if (is_fill && st == 12u) r->fills_played++;

    float eff_int = fm_clampf(r->intensity * sec_energy, 0.05f, 1.0f);
    uint32_t phr_seed = seed ^ ((bar >> 3) * 0x9E37u);
    float r_var   = bw_hashf(phr_seed, bar, st, 6u);
    float r_perc  = bw_hashf(phr_seed, bar, st, 2u);

    uint16_t step_bit   = (uint16_t)(1u << st);
    uint32_t step16_smp = bw_clock_ticks_to_samples(clk, BW_CLK_TICKS_16TH);

    /* ---------------- 1. PERCUSSION (supports pacing & groove, never chaotic) ---------------- */
    if (allow_drums || is_fill) {
        if (st == 0u && pbar == 0u && bar > 0u && eff_int > 0.42f && !r->drums_muted) {
            bw_drums_trigger(drums, DRM_IMPACT, off, fm_clampf(0.42f + 0.48f * eff_int, 0.3f, 0.94f),
                             0.35f + 0.40f * r->grit, 1.0f + 0.35f * r->space, 0.0f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        if ((pbar == 7u && st == 12u) || (sec == SEC_SPACE && pbar == 3u && st == 12u)) {
            if (r->space > 0.18f && !r->drums_muted) {
                bw_drums_trigger(drums, DRM_TEX, off, fm_clampf(0.24f + 0.40f * r->space, 0.18f, 0.80f),
                                 0.30f + 0.45f * eff_int, 0.9f + 0.6f * r->space, 0.0f);
                r->step_drum_mask |= step_bit;
                r->layers_active |= 1u;
            }
        }

        /* KICK: rock-solid anchor on strong beats, slight variation on secondary weights */
        float kw = (float)KICK_WT[sty][st] * 0.01f;
        if (is_fill && st >= 12u) kw = (st == 14u) ? 0.84f : 0.0f;
        if (kw > 0.0f && (kw >= 0.80f ? (eff_int > 0.08f) : (r_perc < kw * (0.35f + 0.85f * eff_int)))) {
            int use_ind = (sty == STYLE_KILLZONE && (r->grit > 0.22f || eff_int > 0.45f));
            float kvel = fm_clampf((0.46f + 0.48f * kw) * (0.46f + 0.54f * eff_int), 0.22f, 0.96f);
            if (st == 0u) kvel = fm_clampf(kvel * 1.08f, 0.26f, 1.0f);
            bw_drums_trigger(drums, use_ind ? DRM_KICK_IND : DRM_KICK_DEEP, off, kvel,
                             0.20f + 0.50f * r->grit + 0.18f * eff_int,
                             sty == STYLE_SAFEHOUSE ? 1.25f : (sty == STYLE_KILLZONE ? 0.88f : 1.0f), 0.0f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* SNARE / BRUSH */
        float sw = (float)SNARE_WT[sty][st] * 0.01f;
        if (is_fill && (st == 12u || st == 15u)) sw = 0.88f;
        if (sw > 0.0f && eff_int > 0.08f && (sw >= 0.85f ? 1 : (r_perc < sw * (0.32f + 0.85f * eff_int + 0.30f * r->motion)))) {
            int use_brush = (sty == STYLE_SAFEHOUSE) || (sty == STYLE_NIGHTSTREETS && sw < 0.50f);
            float svel = fm_clampf((0.34f + 0.56f * sw) * (0.44f + 0.56f * eff_int), 0.16f, 0.94f);
            float pan = use_brush ? ((st & 4u) ? -0.22f : 0.22f) : 0.0f;
            if (use_brush) {
                bw_drums_trigger(drums, DRM_BRUSH, off, svel, 0.30f + 0.42f * r->space, 1.05f + 0.30f * r->space, pan);
            } else {
                bw_drums_trigger(drums, DRM_SNARE, off, svel, 0.30f + 0.50f * r->grit, 0.80f + 0.35f * (1.0f - r->motion), pan);
            }
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* HI-HATS */
        float hw = (float)HAT_WT[sty][st] * 0.01f;
        if (hw > 0.0f && (eff_int > 0.12f || r->motion > 0.35f) &&
            (hw >= 0.80f ? (r->motion > 0.22f) : (bw_hashf(phr_seed, bar, st, 3u) < hw * (0.20f + 0.85f * r->motion)))) {
            int is_open = (st == 10u || st == 14u) && (sty != STYLE_SAFEHOUSE) &&
                          (bw_hashf(phr_seed, bar, st, 11u) < 0.22f * r->motion) && !is_fill;
            float accent = ((st & 3u) == 2u) ? 1.12f : ((st & 1u) ? 0.56f : 0.84f);
            float hvel = fm_clampf((0.26f + 0.48f * hw) * accent * (0.36f + 0.64f * eff_int), 0.10f, 0.84f);
            bw_drums_trigger(drums, is_open ? DRM_HAT_O : DRM_HAT_C, off, hvel,
                             0.35f + 0.42f * r->grit, is_open ? (0.82f + 0.35f * r->space) : 0.92f,
                             (st & 1u) ? 0.20f : -0.16f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* METALLIC PERC (tasteful accents only) */
        float mw = (float)METAL_WT[sty][st] * 0.01f;
        if (is_fill && st == 14u && sty == STYLE_KILLZONE) mw = 0.72f;
        if (mw > 0.0f && eff_int > 0.22f && bw_hashf(phr_seed, bar, st, 4u) < mw * (0.25f + 0.65f * r->motion)) {
            float mvel = fm_clampf((0.24f + 0.46f * mw) * (0.40f + 0.60f * eff_int), 0.12f, 0.80f);
            bw_drums_trigger(drums, (st == 14u && is_fill && sty == STYLE_KILLZONE) ? DRM_IMPACT : DRM_METAL,
                             off, mvel, 0.28f + 0.45f * r->grit, 0.72f + 0.50f * r->space, (st & 4u) ? 0.35f : -0.35f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }
    } else if (breakdown_silence && st == 12u && pbar == 3u && r->space > 0.20f && !r->drums_muted) {
        bw_drums_trigger(drums, DRM_TEX, off, 0.40f, 0.50f, 1.15f, 0.0f);
    }

    /* ---------------- 2. HARMONICALLY LOCKED MONOPHONIC BASS (zero unintended slides!) ---------------- */
    if (allow_bass) {
        int fire = 0;
        int midi = (int)H->chord.bass_midi;
        uint8_t chrom = 0;
        uint8_t accent = 0;
        uint32_t gate_smp = step16_smp * 2u;
        float bvel = 0.74f;

        if (breakdown_silence) {
            /* Clean sustained root anchor on bar downbeats during breakdown */
            if (st == 0u) {
                fire = 1;
                midi = (int)H->chord.bass_midi;
                gate_smp = step16_smp * 12u;
                bvel = 0.64f;
            }
        } else if (sty == STYLE_SAFEHOUSE) {
            /* SAFEHOUSE: slow, grounded root anchor on beat 1 + gentle approach on beat 4 before chord change */
            if (st == 0u) {
                fire = 1;
                midi = (int)H->chord.bass_midi;
                accent = 1;
                gate_smp = step16_smp * 11u;
                bvel = 0.68f + 0.18f * eff_int;
            } else if (st == 12u && H->is_pre_change && r->motion > 0.20f) {
                fire = 1;
                midi = bw_harmony_approach_note(H, (int)H->next_bass_midi, 0, &chrom);
                gate_smp = step16_smp * 4u;
                bvel = 0.52f + 0.15f * eff_int;
            }
        } else if (sty == STYLE_NIGHTSTREETS) {
            /* NIGHTSTREETS: cohesive nocturnal pulse locked to chord root, 5th, and pre-change approach */
            int groove_slot = (st == 0u || st == 6u || st == 8u || st == 12u || st == 14u);
            if (r->motif_bass == 1u && st == 3u && r->motion > 0.55f) groove_slot = 1;
            if (groove_slot) {
                fire = 1;
                if (st == 0u || st == 8u) {
                    midi = (int)H->chord.bass_midi;
                    accent = (st == 0u) ? 1u : 0u;
                    gate_smp = (st == 0u) ? (step16_smp * 4u) : (step16_smp * 3u);
                    bvel = (st == 0u) ? 0.86f : 0.72f;
                } else if (st == 14u && H->is_pre_change) {
                    /* Purposeful scale approach into upcoming chord root! */
                    midi = bw_harmony_approach_note(H, (int)H->next_bass_midi, 0, &chrom);
                    gate_smp = step16_smp * 2u;
                    bvel = 0.66f;
                } else if (st == 6u || st == 12u) {
                    /* Chord root or chord 5th (never random!) */
                    midi = (st == 12u && (pbar & 1u))
                         ? bw_harmony_chord_note(H, 2, (int)H->chord.bass_midi, (int)H->chord.bass_midi + 8)
                         : (int)H->chord.bass_midi;
                    gate_smp = step16_smp * 2u;
                    bvel = 0.64f;
                } else {
                    midi = (int)H->chord.bass_midi;
                    gate_smp = (uint32_t)((float)step16_smp * 1.4f);
                    bvel = 0.60f;
                }
                bvel *= (0.65f + 0.35f * eff_int);
            }
        } else {
            /* KILLZONE: Bass locks tightly onto the Guitar Riff's exact rhythmic pillars & chord root! */
            uint8_t kr = GTR_KILL_RIFFS[r->motif_gtr][st];
            if (kr != KR_REST) {
                fire = 1;
                if (kr == KR_CHUG_T || kr == KR_RING_T) {
                    /* Deliberate Phrygian b2 / approach tension synchronized with guitar! */
                    midi = H->is_pre_change
                         ? bw_harmony_approach_note(H, (int)H->next_bass_midi, 0, &chrom)
                         : bw_harmony_scale_step(H, (int)H->chord.bass_midi, 1);
                } else {
                    midi = (int)H->chord.bass_midi;
                }
                accent = (st == 0u || kr == KR_RING_5 || kr == KR_RING_T) ? 1u : 0u;
                gate_smp = (kr == KR_RING_5 || kr == KR_RING_T)
                         ? (uint32_t)((float)step16_smp * 1.75f)
                         : (uint32_t)((float)step16_smp * 0.72f);
                bvel = fm_clampf((accent ? 0.90f : 0.74f) * (0.65f + 0.35f * eff_int), 0.35f, 0.98f);
            }
        }

        if (fire) {
            /* Slide is ALWAYS 0 by default -> crisp, accurately tuned bass notes! */
            bw_bass_trigger(bass, off, (float)midi, fm_clampf(bvel, 0.25f, 0.98f), gate_smp, accent, 0u);
            r->step_bass_mask |= step_bit;
            r->last_bass_note = (uint8_t)midi;
            r->layers_active |= (1u << 1);
            out->bass_trig = 1;
            out->bass_midi = (uint8_t)midi;
            out->bass_chromatic = chrom;
        }
    }

    /* ---------------- 3. COORDINATED WAVEGUIDE GUITAR (Arpeggios & Recognizable Riffs) ---------------- */
    if (allow_gtr) {
        if (sty == STYLE_SAFEHOUSE) {
            /* SAFEHOUSE: Clean ambient chord-tone arpeggio in CALL bars (0-1, 4-5) & SPACE;
             * rests gracefully in RESP bars (2-3, 6-7) so the Lead speaks uninterrupted! */
            int g_bar = (r->call_phase == 0u) || (sec == SEC_SPACE && pbar < 4u);
            uint8_t role = GTR_SAFE_MOTIFS[r->motif_gtr][st];
            /* Subtle B-phrase variation on bar 4-5: swap 3rd <-> ext cleanly inside chord */
            if (pbar >= 4u && role == MR_THIRD && r->motion > 0.45f) role = MR_EXT;
            if (g_bar && role != MR_REST) {
                uint8_t chrom = 0;
                int midi = resolve_role_midi(H, role, 52, 71, 0, &chrom);
                float pan = ((st & 4u) ? 0.42f : -0.42f) * (0.6f + 0.4f * r->space);
                float vel = (st == 0u ? 0.64f : 0.50f) + 0.14f * r_var;
                bw_guitar_pluck(gtr, off, (float)midi, vel, 0.52f + 0.28f * r->space,
                                0u, 0u, step16_smp * 10u, pan);
                r->step_gtr_mask |= step_bit;
                r->layers_active |= (1u << 2);
                out->gtr_n = 1;
                out->gtr_midi[0] = (uint8_t)midi;
                out->gtr_chromatic = chrom;
            }
        } else if (sty == STYLE_NIGHTSTREETS) {
            /* NIGHTSTREETS: Cohesive off-beat noir chord arpeggio motif!
             * Full motif in CALL bars; sparse half-density accompaniment in RESP bars so Lead leads. */
            uint8_t role = GTR_STREET_MOTIFS[r->motif_gtr][st];
            if (r->call_phase == 1u && (st == 6u || st == 14u)) role = MR_REST; /* leave space for Lead */
            if (breakdown_silence && st != 2u && st != 10u) role = MR_REST;
            if (role != MR_REST) {
                uint8_t chrom = 0;
                int midi = resolve_role_midi(H, role, 53, 72, 0, &chrom);
                float pan = (st & 4u) ? 0.46f : -0.42f;
                uint8_t mute = (st == 12u) ? 1u : 0u;
                float vel = fm_clampf((0.50f + 0.24f * eff_int) * (r->call_phase == 1u ? 0.78f : 1.0f), 0.26f, 0.86f);
                bw_guitar_pluck(gtr, off, (float)midi, vel, 0.46f + 0.30f * r->grit,
                                mute, 0u, step16_smp * (mute ? 2u : 5u), pan);
                r->step_gtr_mask |= step_bit;
                r->layers_active |= (1u << 2);
                out->gtr_n = 1;
                out->gtr_midi[0] = (uint8_t)midi;
                out->gtr_chromatic = chrom;
            }
        } else {
            /* KILLZONE: Recognizable, tight, riff-driven Phrygian power-chord guitars! */
            if (breakdown_silence) {
                /* Dramatic ringing sustained power-chord pillar every 2 bars */
                if (st == 0u && (pbar & 1u) == 0u) {
                    int m0 = (int)H->chord.bass_midi;
                    int m1 = bw_harmony_chord_note(H, 1, m0 + 5, m0 + 9); /* exact scale 5th above root */
                    bw_guitar_pluck(gtr, off, (float)m0, 0.86f, 0.74f, 0u, 1u, step16_smp * 24u, -0.22f);
                    bw_guitar_pluck(gtr, off, (float)m1, 0.72f, 0.78f, 0u, 1u, step16_smp * 24u,  0.22f);
                    r->step_gtr_mask |= step_bit;
                    r->layers_active |= (1u << 2);
                    out->gtr_n = 2;
                    out->gtr_midi[0] = (uint8_t)m0;
                    out->gtr_midi[1] = (uint8_t)m1;
                }
            } else {
                uint8_t kr = GTR_KILL_RIFFS[r->motif_gtr][st];
                /* On bar 7 (cadence turnaround), let step 14 ring out strongly to propel back to i (E5) */
                if (pbar == 7u && st == 14u) kr = KR_RING_T;
                if (kr != KR_REST) {
                    int m0 = (int)H->chord.bass_midi;
                    uint8_t chrom = 0;
                    if (kr == KR_CHUG_T || kr == KR_RING_T) {
                        m0 = H->is_pre_change
                           ? bw_harmony_approach_note(H, (int)H->next_bass_midi, 0, &chrom)
                           : bw_harmony_scale_step(H, (int)H->chord.bass_midi, 1);
                    }
                    if (kr == KR_RING_5 || kr == KR_RING_T) {
                        /* Open ringing power fifth (root + exact scale 5th in E2..E4 riff register) */
                        int m1 = bw_harmony_scale_step(H, m0, 4);
                        uint8_t sust = (st == 0u && (pbar == 0u || pbar == 4u)) ? 1u : 0u;
                        uint32_t gsmp = sust ? (step16_smp * 5u) : (step16_smp * 2u);
                        bw_guitar_pluck(gtr, off, (float)m0, 0.82f + 0.14f * eff_int, 0.70f + 0.22f * r->grit,
                                        0u, sust, gsmp, -0.16f);
                        bw_guitar_pluck(gtr, off, (float)m1, 0.68f + 0.14f * eff_int, 0.74f + 0.20f * r->grit,
                                        0u, sust, gsmp,  0.16f);
                        r->step_gtr_mask |= step_bit;
                        r->layers_active |= (1u << 2);
                        out->gtr_n = 2;
                        out->gtr_midi[0] = (uint8_t)m0;
                        out->gtr_midi[1] = (uint8_t)m1;
                        out->gtr_chromatic = chrom;
                    } else {
                        /* Tight palm-muted single-string chug */
                        bw_guitar_pluck(gtr, off, (float)m0, 0.74f + 0.20f * eff_int, 0.62f + 0.24f * r->grit,
                                        1u, 0u, step16_smp, 0.0f);
                        r->step_gtr_mask |= step_bit;
                        r->layers_active |= (1u << 2);
                        out->gtr_n = 1;
                        out->gtr_midi[0] = (uint8_t)m0;
                        out->gtr_chromatic = chrom;
                    }
                }
            }
        }
    }

    /* ---------------- 4. MOTIF-BASED MELODIC LEAD (Call-and-Response, Zero Randomness!) ---------------- */
    if (allow_lead) {
        /* A - A' - B - A'' phrasing:
         *   Bar 2 (RESP A):  play primary motif clearly
         *   Bar 3 (RESP A'): echo motif tail / rest gracefully (breathe!)
         *   Bar 6 (RESP B):  contrasting motif variation (motif_lead ^ 1)
         *   Bar 7 (RESP A''): cadential resolution to chord root/5th + rest!
         * In KILLZONE, Lead speaks ONLY on bars 3, 7 and SPACE breakdown so riffs dominate cleanly. */
        int lead_bar_ok = 1;
        if (sty == STYLE_KILLZONE) {
            lead_bar_ok = (pbar == 3u || pbar == 7u || breakdown_silence);
        } else if (sty == STYLE_SAFEHOUSE) {
            /* Gentle: speak on bar 2, bar 6, and cadential resolution on bar 7 (rest bar 3 for peaceful breath!) */
            lead_bar_ok = (pbar == 2u || pbar == 6u || pbar == 7u || (breakdown_silence && (pbar == 0u || pbar == 2u)));
        } else {
            /* NIGHTSTREETS: speak on bars 2, 3, 6, 7 & breakdown bars 0, 2 */
            lead_bar_ok = !breakdown_silence || (pbar == 0u || pbar == 2u);
        }

        if (lead_bar_ok) {
            uint8_t m_idx = (pbar == 6u) ? (uint8_t)((r->motif_lead + 1u) & 3u) : r->motif_lead;
            uint8_t role  = LEAD_MOTIFS[sty][m_idx][st];

            /* Controlled phrase endings: on bar 3 or bar 7, simplify the tail so phrases resolve cleanly! */
            if (pbar == 7u) {
                if (st == 0u) role = MR_FIFTH;
                else if (st == 4u) role = (sty == STYLE_KILLZONE) ? MR_PHRYG_B2 : MR_THIRD;
                else if (st == 8u) role = MR_ROOT; /* unmistakable tonic/chord resolution! */
                else role = MR_REST;
            } else if (pbar == 3u && st >= 12u) {
                role = MR_REST; /* leave breathing room before next phrase */
            }

            if (role != MR_REST) {
                uint8_t chrom = 0;
                int min_l = (sty == STYLE_SAFEHOUSE) ? 62 : (sty == STYLE_NIGHTSTREETS ? 63 : 64);
                int max_l = (sty == STYLE_SAFEHOUSE) ? 77 : (sty == STYLE_NIGHTSTREETS ? 79 : 79);
                int lmidi = resolve_role_midi(H, role, min_l, max_l, 0, &chrom);

                /* Clean, accurately tuned notes: ZERO unintended portamento! */
                out->lead_trig      = 1;
                out->lead_midi      = (uint8_t)lmidi;
                out->lead_chromatic = chrom;
                out->lead_vel       = (sty == STYLE_SAFEHOUSE)    ? (0.44f + 0.18f * r->space)
                                    : (sty == STYLE_NIGHTSTREETS) ? (0.54f + 0.22f * eff_int)
                                    : (0.52f + 0.24f * eff_int);
                out->lead_glide     = 0.0f; /* default strictly 0: exact pitch stability! */
                out->lead_gate_smp  = step16_smp * ((sty == STYLE_SAFEHOUSE) ? 5u
                                                  : (sty == STYLE_NIGHTSTREETS ? 3u : 3u));
                if (pbar == 7u && st == 8u) out->lead_gate_smp = step16_smp * 7u; /* warm resolving hold */

                r->last_lead_note = (uint8_t)lmidi;
                r->lead_notes++;
                r->layers_active |= (1u << 4);
            }
        }
    }
}

void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out) {
    out->chord_changed  = 0;
    out->chord_n        = 0;
    out->chord_vel      = 0.5f;
    out->lead_trig      = 0;
    out->lead_release   = 0;
    out->lead_midi      = r->last_lead_note;
    out->lead_chromatic = 0;
    out->lead_vel       = 0.5f;
    out->lead_glide     = 0.0f;
    out->lead_gate_smp  = 0;
    out->bass_trig      = 0;
    out->bass_midi      = r->last_bass_note;
    out->bass_chromatic = 0;
    out->gtr_n          = 0;
    out->gtr_midi[0]    = 0;
    out->gtr_midi[1]    = 0;
    out->gtr_chromatic  = 0;

    if (ev->flags & BW_EVT_STEP16) {
        eval_step16(r, clk, ev, drums, bass, gtr, out);
    }
}
