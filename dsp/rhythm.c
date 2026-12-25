/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "rhythm.h"
#include "fastmath.h"

/* Scale interval tables (semitones from root) */
typedef struct {
    uint8_t n;
    uint8_t semi[7];
} bw_scale_t;

static const bw_scale_t SCALES[BW_NSCALES] = {
    { 7, { 0, 2, 3, 5, 7, 8, 10 } }, /* MINOR */
    { 7, { 0, 2, 3, 5, 7, 9, 10 } }, /* DORIAN */
    { 7, { 0, 1, 3, 5, 7, 8, 10 } }, /* PHRYGIAN */
    { 7, { 0, 2, 3, 5, 7, 8, 11 } }, /* HARM MINOR */
    { 7, { 0, 2, 4, 5, 7, 9, 11 } }, /* MAJOR */
    { 7, { 0, 2, 4, 6, 7, 9, 11 } }, /* LYDIAN */
    { 5, { 0, 3, 5, 7, 10, 0, 0 } }, /* PENTATONIC */
    { 7, { 0, 1, 4, 5, 7, 8, 11 } }, /* ARABIC */
};

const char *const BW_SCALE_NAMES[BW_NSCALES] = {
    "MINOR", "DORIAN", "PHRYGIAN", "HARM MIN", "MAJOR", "LYDIAN", "PENTA", "ARABIC"
};

int bw_scale_note(uint8_t root_midi, uint8_t scale, int degree) {
    if (scale >= BW_NSCALES) scale = SC_MINOR;
    const bw_scale_t *sc = &SCALES[scale];
    int n = (int)sc->n;
    int oct = 0;
    while (degree < 0) { degree += n; oct--; }
    while (degree >= n) { degree -= n; oct++; }
    return (int)root_midi + oct * 12 + (int)sc->semi[degree];
}

void bw_rhythm_init(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale) {
    r->style = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    r->root_midi = root_midi;
    r->scale = scale < BW_NSCALES ? scale : SC_MINOR;
    r->intensity = 0.5f;
    r->grit = 0.35f;
    r->motion = 0.5f;
    r->space = 0.5f;
    r->force_fill = 0;
    r->step_drum_mask = 0;
    r->step_bass_mask = 0;
    r->last_step16 = 0;
    r->phrase_bar = 0;
    r->in_fill = 0;
    r->fills_played = 0;
    r->last_bass_note = root_midi;
}

void bw_rhythm_set_style(bw_rhythm_t *r, uint8_t style, uint8_t root_midi, uint8_t scale) {
    r->style = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    r->root_midi = root_midi;
    r->scale = scale < BW_NSCALES ? scale : SC_MINOR;
}

void bw_rhythm_set_macros(bw_rhythm_t *r, float intensity, float grit, float motion, float space) {
    r->intensity = fm_clampf(intensity, 0.0f, 1.0f);
    r->grit = fm_clampf(grit, 0.0f, 1.0f);
    r->motion = fm_clampf(motion, 0.0f, 1.0f);
    r->space = fm_clampf(space, 0.0f, 1.0f);
}

void bw_rhythm_trigger_fill(bw_rhythm_t *r) {
    r->force_fill = 1;
}

/* Phrase-level chord root degree offsets across an 8-bar cyberpunk progression (0..7).
 * Subtle, dark modal movement (keeps root gravity while preventing 1-bar monotony). */
static const int8_t PROG_SAFE[8]   = { 0, 0, 0, -2, 0, 0, 3, -1 };
static const int8_t PROG_STREET[8] = { 0, 0, 3, 2,  0, 0, 4, 3  };
static const int8_t PROG_KILL[8]   = { 0, 0, 0, 1,  0, 0, 5, 1  };

/* Anchor 16-step weight tables (0..100): 100 = core identity hit, 40..75 = groove/syncopation,
 * 15..35 = motion-gated ghost/variation. */
static const uint8_t KICK_WT[BW_NSTYLES][16] = {
    /* SAFEHOUSE: sparse breathing pulse */
    { 92, 0, 0, 0,  0, 0, 26, 0,  48, 0, 0, 18,  0, 0, 28, 0 },
    /* NIGHTSTREETS: dark syncopated pulse */
    { 98, 0, 0, 28, 0, 0, 62, 0,  86, 0, 38, 0,  0, 26, 52, 0 },
    /* KILLZONE: heavy driving industrial stomp + syncopated double */
    {100, 0, 24, 52, 95, 0, 36, 22, 100, 0, 48, 30, 94, 0, 58, 34 },
};

static const uint8_t SNARE_WT[BW_NSTYLES][16] = {
    /* SAFEHOUSE: brushed/distant backbeat on 4 & 12 */
    { 0, 0, 0, 0,  42, 0, 0, 16,  0, 0, 0, 0,  58, 0, 22, 0 },
    /* NIGHTSTREETS: crisp restrained backbeat + ghosts */
    { 0, 0, 0, 18, 88, 0, 0, 32,  0, 22, 0, 0, 94, 0, 0, 36 },
    /* KILLZONE: slamming industrial snare + syncopated ghosts */
    { 0, 0, 18, 0, 100, 0, 24, 42, 0, 32, 0, 28, 100, 0, 36, 48 },
};

static const uint8_t HAT_WT[BW_NSTYLES][16] = {
    /* SAFEHOUSE: delicate sporadic ticks */
    { 0, 0, 28, 0,  0, 0, 22, 0,  0, 0, 34, 0,  0, 0, 26, 18 },
    /* NIGHTSTREETS: hypnotic 8th/16th motion */
    { 64, 24, 82, 34, 62, 28, 86, 38, 66, 26, 84, 42, 62, 30, 88, 46 },
    /* KILLZONE: relentless 16th industrial drive */
    { 92, 58, 96, 66, 88, 62, 98, 72, 92, 60, 96, 70, 88, 66, 98, 78 },
};

static const uint8_t METAL_WT[BW_NSTYLES][16] = {
    /* SAFEHOUSE: eerie distant pipe hits */
    { 0, 0, 0, 22,  0, 0, 0, 0,   0, 0, 18, 0,  0, 24, 0, 0 },
    /* NIGHTSTREETS: off-beat metallic accents */
    { 0, 0, 26, 0,  0, 32, 0, 22, 0, 0, 34, 0,  0, 28, 0, 24 },
    /* KILLZONE: syncopated factory clangs */
    { 0, 38, 0, 56, 0, 0, 64, 0,  0, 44, 0, 62, 0, 48, 0, 52 },
};

static const uint8_t BASS_WT[BW_NSTYLES][16] = {
    /* SAFEHOUSE: long low sub anchors */
    { 88, 0, 0, 0,  0, 0, 0, 0,   42, 0, 0, 0,  0, 0, 24, 0 },
    /* NIGHTSTREETS: pulsing cyberpunk 8th/16th synth bass */
    { 96, 0, 64, 34, 78, 0, 68, 38, 92, 0, 66, 44, 76, 32, 72, 42 },
    /* KILLZONE: driving 16th industrial riff */
    {100, 44, 84, 68, 92, 48, 88, 62, 100, 52, 86, 72, 90, 56, 88, 76 },
};

static void eval_step16(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass) {
    uint32_t bar  = ev->bar;
    uint8_t  st   = ev->step16;
    uint16_t off  = ev->sample_offset;
    uint32_t seed = clk->seed;
    uint8_t  sty  = r->style;
    uint8_t  pbar = (uint8_t)(bar & 7u);      /* 8-bar phrase position */
    uint32_t phr  = bar >> 3;                 /* phrase index (slow macro evolution) */

    r->last_step16 = st;
    r->phrase_bar = pbar;
    if (st == 0u) {
        r->step_drum_mask = 0;
        r->step_bass_mask = 0;
        r->in_fill = 0;
    }

    /* Phrase fill: active on beats 3-4 (steps 8..15) of bar 7, or bar 3 when MOTION > 0.65,
     * or whenever manual fill was triggered. */
    int auto_fill = (pbar == 7u && st >= 8u && r->intensity > 0.14f) ||
                    (pbar == 3u && st >= 12u && r->motion > 0.65f && r->intensity > 0.25f);
    int is_fill = auto_fill || (r->force_fill && st >= 8u);
    r->in_fill = (uint8_t)(is_fill ? 1 : 0);
    if (r->force_fill && st == 15u) r->force_fill = 0;
    if (is_fill && st == 12u) r->fills_played++;

    /* Effective energy scales gracefully from ambient stillness (intensity=0) to full attack (1) */
    float dens = fm_clampf(0.18f + 0.72f * r->intensity + 0.35f * r->motion, 0.05f, 1.25f);
    /* B-phrase (bars 4..6) adds slight lift in density & syncopation */
    float phrase_lift = (pbar >= 4u && pbar <= 6u) ? 0.10f : 0.0f;

    /* Subtle phrase-level deterministic variation: shifts one syncopated slot per phrase */
    uint32_t var_seed = seed ^ (phr * 0x9E37u);
    float r_kick  = bw_hashf(var_seed, bar, st, 1u);
    float r_snare = bw_hashf(var_seed, bar, st, 2u);
    float r_hat   = bw_hashf(var_seed, bar, st, 3u);
    float r_metal = bw_hashf(var_seed, bar, st, 4u);
    float r_bass  = bw_hashf(var_seed, bar, st, 5u);
    float r_var   = bw_hashf(seed, phr, st, 6u); /* stable within an 8-bar phrase for motif cohesion */

    uint16_t step_bit = (uint16_t)(1u << st);
    uint32_t step16_smp = bw_clock_ticks_to_samples(clk, BW_CLK_TICKS_16TH);

    /* ---------------- 1. PERCUSSION ---------------- */

    /* Downbeat mechanical impact on bar 0 of a phrase when intense, or after a fill */
    if (st == 0u && pbar == 0u && bar > 0u && r->intensity > 0.42f) {
        float ivel = fm_clampf(0.42f + 0.55f * r->intensity, 0.3f, 0.98f);
        bw_drums_trigger(drums, DRM_IMPACT, off, ivel, 0.35f + 0.45f * r->grit, 1.0f + 0.4f * r->space, 0.0f);
        r->step_drum_mask |= step_bit;
    }

    /* Transitional noise breath / riser on bar 7 beat 4 (step 12) or SAFEHOUSE bar 3 step 12 */
    if ((pbar == 7u && st == 12u && r->intensity > 0.12f) ||
        (sty == STYLE_SAFEHOUSE && pbar == 3u && st == 12u && r->space > 0.25f)) {
        float tvel = 0.28f + 0.48f * r->space + 0.20f * r->intensity;
        bw_drums_trigger(drums, DRM_TEX, off, fm_clampf(tvel, 0.18f, 0.92f),
                         0.35f + 0.45f * r->intensity, 0.85f + 0.65f * r->space,
                         (r_var - 0.5f) * 0.5f);
        r->step_drum_mask |= step_bit;
    }

    /* KICK: Deep Kick for ambient/moody, Industrial Kick for high grit/intensity or KILLZONE */
    float kw = (float)KICK_WT[sty][st] * 0.01f;
    /* Phrase-consistent syncopation accent (e.g. step 6 or 10) when MOTION is raised */
    if (kw == 0.0f && (st == 6u || st == 10u || st == 14u) && r->motion > 0.55f && r_var < (r->motion - 0.45f) * 0.65f) {
        kw = 0.42f;
    }
    if (is_fill && st >= 12u) {
        /* Coherent fill kickoff: double kick on 14, drop beat 12 for snare/impact turnaround */
        kw = (st == 14u) ? 0.85f : (st == 12u ? 0.15f : kw * 0.5f);
    }
    float k_prob = kw * (0.28f + 0.95f * r->intensity + phrase_lift);
    if (kw > 0.0f && (kw >= 0.90f ? (r->intensity > 0.06f) : (r_kick < k_prob))) {
        int use_ind = (sty == STYLE_KILLZONE && (r->grit > 0.22f || r->intensity > 0.45f)) ||
                      (r->grit > 0.62f && r->intensity > 0.55f);
        float kvel = fm_clampf((0.46f + 0.50f * kw) * (0.45f + 0.55f * r->intensity), 0.22f, 1.0f);
        if (st == 0u) kvel = fm_clampf(kvel * 1.12f, 0.25f, 1.0f);
        float ktone = 0.22f + 0.55f * r->grit + 0.20f * r->intensity;
        float kdec  = (sty == STYLE_SAFEHOUSE) ? 1.25f : (sty == STYLE_KILLZONE ? 0.85f : 1.0f);
        bw_drums_trigger(drums, use_ind ? DRM_KICK_IND : DRM_KICK_DEEP, off, kvel, ktone, kdec, 0.0f);
        /* Layer subtle deep sub under industrial kick at very high intensity */
        if (use_ind && st == 0u && r->intensity > 0.72f) {
            bw_drums_trigger(drums, DRM_KICK_DEEP, off, kvel * 0.45f, 0.15f, 0.9f, 0.0f);
        }
        r->step_drum_mask |= step_bit;
    }

    /* SNARE / SOFT BRUSHED PERC */
    float sw = (float)SNARE_WT[sty][st] * 0.01f;
    if (is_fill && st >= 10u) {
        /* Industrial / rhythmic snare fill pattern on 10, 12, 13, 15 */
        if (st == 10u || st == 12u || st == 15u) sw = 0.86f;
        else if (st == 13u && r->motion > 0.35f) sw = 0.68f;
    }
    float s_prob = sw * (0.25f + 0.92f * dens + phrase_lift);
    if (sw > 0.0f && r_snare < s_prob && r->intensity > 0.08f) {
        /* SAFEHOUSE or very low intensity/grit uses Soft Brushed Percussion */
        int use_brush = (sty == STYLE_SAFEHOUSE && r->grit < 0.55f) ||
                        (sty == STYLE_NIGHTSTREETS && (sw < 0.50f || r->intensity < 0.32f));
        float svel = fm_clampf((0.32f + 0.62f * sw) * (0.42f + 0.58f * r->intensity), 0.16f, 0.98f);
        float pan = use_brush ? ((st & 4u) ? -0.22f : 0.22f) : ((sw < 0.50f) ? -0.14f : 0.04f);
        if (use_brush) {
            bw_drums_trigger(drums, DRM_BRUSH, off, svel, 0.30f + 0.50f * r->space, 1.0f + 0.3f * r->space, pan);
        } else {
            bw_drums_trigger(drums, DRM_SNARE, off, svel, 0.30f + 0.55f * r->grit, 0.75f + 0.45f * (1.0f - r->motion), pan);
            /* Subtle mechanical impact accent on beat 4 (step 12) in KILLZONE */
            if (sty == STYLE_KILLZONE && st == 12u && r->intensity > 0.62f && (pbar & 1u)) {
                bw_drums_trigger(drums, DRM_IMPACT, off, svel * 0.65f, 0.5f + 0.35f * r->grit, 0.85f, 0.18f);
            }
        }
        r->step_drum_mask |= step_bit;
    }

    /* CLOSED / OPEN HI-HATS (velocity accents + off-beat open hat shimmer) */
    float hw = (float)HAT_WT[sty][st] * 0.01f;
    float h_prob = hw * (0.15f + 0.85f * r->motion + 0.40f * r->intensity + phrase_lift);
    if (hw > 0.0f && r_hat < h_prob && (r->intensity > 0.10f || r->motion > 0.35f)) {
        /* Open hat on syncopated off-beats (2, 10, 14) with controlled probability */
        int open_slot = (st == 2u || st == 10u || st == 14u);
        int is_open = open_slot && (bw_hashf(seed, bar, st, 11u) < (0.18f + 0.38f * r->motion)) && !is_fill;
        float accent = ((st & 3u) == 2u) ? 1.18f : ((st & 1u) ? 0.62f : 0.88f);
        float hvel = fm_clampf((0.28f + 0.55f * hw) * accent * (0.35f + 0.65f * r->intensity), 0.12f, 0.92f);
        float hpan = (st & 1u) ? 0.24f : -0.18f;
        bw_drums_trigger(drums, is_open ? DRM_HAT_O : DRM_HAT_C, off, hvel,
                         0.35f + 0.50f * r->grit, is_open ? (0.85f + 0.45f * r->space) : 0.95f, hpan);
        r->step_drum_mask |= step_bit;
    }

    /* METALLIC PERCUSSION & MECHANICAL IMPACT accents */
    float mw = (float)METAL_WT[sty][st] * 0.01f;
    if (is_fill && (st == 9u || st == 11u || st == 14u)) mw = fm_maxf(mw, 0.65f);
    float m_prob = mw * (0.20f + 0.78f * r->motion + 0.45f * r->grit + phrase_lift);
    if (mw > 0.0f && r_metal < m_prob && r->intensity > 0.12f) {
        float mvel = fm_clampf((0.26f + 0.52f * mw) * (0.40f + 0.60f * r->intensity), 0.14f, 0.88f);
        float mtone = fm_clampf(0.20f + 0.60f * bw_hashf(seed, phr, st, 17u) + 0.25f * r->grit, 0.1f, 0.95f);
        float mpan = (bw_hashf(seed, bar, st, 19u) - 0.5f) * 1.1f;
        if (st == 14u && is_fill && sty == STYLE_KILLZONE) {
            bw_drums_trigger(drums, DRM_IMPACT, off, mvel * 0.95f, mtone, 0.9f, mpan * 0.4f);
        } else {
            bw_drums_trigger(drums, DRM_METAL, off, mvel, mtone, 0.75f + 0.65f * r->space, mpan);
        }
        r->step_drum_mask |= step_bit;
    }

    /* ---------------- 2. SCALE-AWARE MONOPHONIC BASS ---------------- */
    float bw = (float)BASS_WT[sty][st] * 0.01f;
    float b_prob = bw * (0.28f + 0.70f * r->motion + 0.50f * r->intensity + phrase_lift);
    if (bw > 0.0f && (bw >= 0.90f ? (r->intensity > 0.05f || sty == STYLE_SAFEHOUSE) : (r_bass < b_prob))) {
        int bar_deg = (sty == STYLE_SAFEHOUSE) ? PROG_SAFE[pbar]
                    : (sty == STYLE_NIGHTSTREETS) ? PROG_STREET[pbar]
                    : PROG_KILL[pbar];

        /* Phrase-cohesive melodic bass degree offset (not purely random per bar) */
        int deg_off = 0;
        if (st == 0u) {
            deg_off = 0; /* anchor the root/progression tone on beat 1 */
        } else if (sty == STYLE_SAFEHOUSE) {
            deg_off = (st >= 8u && r_var > 0.55f) ? 4 : 0; /* root or 5th */
        } else if (sty == STYLE_NIGHTSTREETS) {
            /* Hypnotic octave & 5th/b7 movement */
            if (st == 6u || st == 14u) deg_off = (r_var > 0.40f) ? 7 : 4;  /* +oct or +5th */
            else if (st == 10u)        deg_off = (r_var > 0.50f) ? 6 : 2;  /* b7 or 3rd */
            else if ((st & 1u) && r_var > 0.68f) deg_off = 7;              /* pulsing octave pop */
        } else { /* KILLZONE: aggressive Phrygian/minor industrial riff */
            if (st == 3u || st == 11u) deg_off = 1;                        /* tense b2 / 2nd */
            else if (st == 6u)         deg_off = (r_var > 0.45f) ? 4 : 3;  /* 5th or 4th */
            else if (st == 14u || st == 15u) deg_off = (pbar == 7u) ? 7 : (r_var > 0.50f ? 6 : 1);
            else if ((st & 3u) == 2u && r_var > 0.62f) deg_off = 7;        /* octave stab */
        }

        int midi = bw_scale_note(r->root_midi, r->scale, bar_deg + deg_off);
        while (midi < 28) midi += 12;
        while (midi > 55) midi -= 12;

        uint8_t accent = (st == 0u || (sty == STYLE_KILLZONE && (st == 6u || st == 14u)) ||
                          (r_bass < 0.14f && r->intensity > 0.55f)) ? 1u : 0u;
        uint8_t slide  = (st > 0u && deg_off != 0 && (sty != STYLE_SAFEHOUSE) &&
                          bw_hashf(seed, phr, st, 23u) < (0.15f + 0.25f * r->motion)) ? 1u : 0u;

        /* Rhythmic gate length: long sustained anchor in SAFEHOUSE, tight pulses in NIGHTSTREETS/KILLZONE */
        uint32_t gate_smp;
        if (sty == STYLE_SAFEHOUSE) {
            gate_smp = step16_smp * 6u;
        } else if (sty == STYLE_NIGHTSTREETS) {
            gate_smp = (uint32_t)((float)step16_smp * (slide ? 1.15f : (0.52f + 0.35f * (1.0f - r->motion))));
        } else {
            gate_smp = (uint32_t)((float)step16_smp * (accent ? 0.78f : 0.48f));
        }

        float bvel = fm_clampf((0.48f + 0.45f * bw) * (0.45f + 0.55f * r->intensity), 0.22f, 1.0f);
        bw_bass_trigger(bass, off, (float)midi, bvel, gate_smp, accent, slide);
        r->step_bass_mask |= step_bit;
        r->last_bass_note = (uint8_t)midi;
    }
}

void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass) {
    if (ev->flags & BW_EVT_STEP16) {
        eval_step16(r, clk, ev, drums, bass);
    } else if ((ev->flags & BW_EVT_SUB32) && r->in_fill && r->style == STYLE_KILLZONE &&
               r->motion > 0.45f && ev->sub32 >= 26u) {
        /* 32nd-note industrial snare/hat ratchet on fill climax */
        float rvel = 0.35f + 0.45f * r->intensity;
        bw_drums_trigger(drums, (ev->sub32 & 1u) ? DRM_SNARE : DRM_HAT_C,
                         ev->sample_offset, rvel, 0.65f + 0.25f * r->grit, 0.55f, 0.0f);
    }
}
