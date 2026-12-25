/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "rhythm.h"
#include "fastmath.h"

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

const char *const BW_SECTION_NAMES[BW_NSECTIONS] = {
    "BREATHE", "EMERGE", "DRIVE", "SPACE"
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
    r->drums_muted = 0;
    r->intensity = 0.5f;
    r->grit = 0.35f;
    r->motion = 0.5f;
    r->space = 0.5f;
    r->force_fill = 0;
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
    r->last_bass_note = root_midi;
    r->last_lead_note = (uint8_t)(root_midi + 24u);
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

void bw_rhythm_set_drums_muted(bw_rhythm_t *r, uint8_t muted) {
    r->drums_muted = muted ? 1u : 0u;
}

void bw_rhythm_trigger_fill(bw_rhythm_t *r) {
    r->force_fill = 1;
}

/* 8-bar modal progressions (scale degrees relative to root):
 *   SAFEHOUSE   : contemplative warm i -> bVI -> bIII -> iv
 *   NIGHTSTREETS: mysterious noir Dorian i -> IV -> bVII -> i
 *   KILLZONE    : menacing industrial Phrygian i -> bII -> i -> bVII */
static const int8_t PROG[BW_NSTYLES][8] = {
    { 0, 0, -2, -2,  2, 2, 3, 3 },   /* SAFEHOUSE */
    { 0, 0,  3,  3, -1,-1, 0, 4 },   /* NIGHTSTREETS */
    { 0, 0,  1,  1,  0, 0,-1, 1 },   /* KILLZONE */
};

/* Anchor 16-step percussion & bass weights (0..100) */
static const uint8_t KICK_WT[BW_NSTYLES][16] = {
    { 78, 0, 0, 0,   0, 0, 18, 0,   38, 0, 0, 0,    0, 0, 18, 0 },
    { 96, 0, 0, 26,  0, 0, 56, 0,   84, 0, 34, 0,   0, 24, 48, 0 },
    {100, 0, 22, 46, 94, 0, 32, 0,  100, 0, 46, 26, 92, 0, 54, 28 },
};
static const uint8_t SNARE_WT[BW_NSTYLES][16] = {
    { 0, 0, 0, 0,   38, 0, 0, 12,   0, 0, 0, 0,    48, 0, 16, 0 },
    { 0, 0, 0, 16,  86, 0, 0, 28,   0, 20, 0, 0,   92, 0, 0, 30 },
    { 0, 0, 14, 0, 100, 0, 20, 36,  0, 26, 0, 22, 100, 0, 30, 42 },
};
static const uint8_t HAT_WT[BW_NSTYLES][16] = {
    { 0, 0, 22, 0,   0, 0, 18, 0,   0, 0, 26, 0,    0, 0, 20, 14 },
    { 60, 22, 78, 30, 58, 24, 82, 34, 62, 24, 80, 36, 58, 26, 84, 40 },
    { 90, 54, 94, 62, 86, 56, 96, 68, 90, 56, 94, 66, 86, 60, 96, 72 },
};
static const uint8_t METAL_WT[BW_NSTYLES][16] = {
    { 0, 0, 0, 18,   0, 0, 0, 0,    0, 0, 14, 0,    0, 18, 0, 0 },
    { 0, 0, 24, 0,   0, 28, 0, 18,  0, 0, 30, 0,    0, 24, 0, 20 },
    { 0, 34, 0, 52,  0, 0, 58, 0,   0, 40, 0, 56,   0, 42, 0, 48 },
};
static const uint8_t BASS_WT[BW_NSTYLES][16] = {
    { 82, 0, 0, 0,   0, 0, 0, 0,    34, 0, 0, 0,    0, 0, 18, 0 },
    { 94, 0, 62, 30, 74, 0, 64, 34, 90, 0, 62, 40,  72, 28, 68, 38 },
    {100, 38, 82, 62, 88, 40, 84, 54, 98, 44, 82, 66, 86, 48, 82, 68 },
};

/* Build slowly evolving 4-voice chord voicing (root, 5th, color 3rd/sus2, upper 7th/9th)
 * using smooth voice-leading so pads bloom with cinematic depth. */
static void emit_chord(bw_rhythm_t *r, uint32_t bar, uint8_t pbar, uint8_t sec,
                       uint32_t seed, bw_arrange_out_t *out) {
    uint8_t sty = r->style;
    /* SAFEHOUSE & NIGHTSTREETS evolve every 2 bars; KILLZONE updates on 2-bar riff pillars */
    if ((pbar & 1u) != 0u && bar > 0u) return;

    int deg = PROG[sty][pbar];
    int base = (int)r->root_midi + 12; /* C3..C4 warm pad octave */
    float rv = bw_hashf(seed, bar >> 1, sec, 91u);

    out->chord_changed = 1;
    out->chord_glide = (sty == STYLE_SAFEHOUSE) ? 0.85f : (sty == STYLE_NIGHTSTREETS ? 0.55f : 0.25f);

    if (sty == STYLE_SAFEHOUSE) {
        /* Lush 4-voice cinematic add9 / maj7 / sus2 voicing */
        int v0 = bw_scale_note((uint8_t)base, r->scale, deg);
        int v1 = bw_scale_note((uint8_t)base, r->scale, deg + 4);               /* 5th */
        int v2 = bw_scale_note((uint8_t)base, r->scale, deg + (rv > 0.45f ? 2 : 1)); /* 3rd or sus2 */
        int v3 = bw_scale_note((uint8_t)base, r->scale, deg + (rv > 0.55f ? 8 : 6)); /* 9th or 7th */
        out->chord_n = 4;
        out->chord_midi[0] = (uint8_t)v0;
        out->chord_midi[1] = (uint8_t)v1;
        out->chord_midi[2] = (uint8_t)v2;
        out->chord_midi[3] = (uint8_t)v3;
        out->chord_vel = 0.56f + 0.28f * r->space;
    } else if (sty == STYLE_NIGHTSTREETS) {
        /* Mysterious noir Dorian brass/digital voicing (root, 5th, 9th, b7/3rd) */
        int v0 = bw_scale_note((uint8_t)base, r->scale, deg);
        int v1 = bw_scale_note((uint8_t)base, r->scale, deg + 4);
        int v2 = bw_scale_note((uint8_t)base, r->scale, deg + (sec == SEC_SPACE ? 8 : 6));
        int v3 = bw_scale_note((uint8_t)base, r->scale, deg + 2 + ((pbar >= 4u) ? 7 : 0));
        out->chord_n = (sec == SEC_BREATHE) ? 3 : 4;
        out->chord_midi[0] = (uint8_t)v0;
        out->chord_midi[1] = (uint8_t)v1;
        out->chord_midi[2] = (uint8_t)v2;
        out->chord_midi[3] = (uint8_t)v3;
        out->chord_vel = 0.46f + 0.26f * r->space;
    } else {
        /* KILLZONE: tight dark Phrygian power-fifth + octave drone (leaves midrange clear for guitars!) */
        int v0 = bw_scale_note((uint8_t)base, r->scale, deg);
        int v1 = bw_scale_note((uint8_t)base, r->scale, deg + 4);
        int v2 = bw_scale_note((uint8_t)base, r->scale, deg + (sec == SEC_SPACE ? 1 : 7));
        out->chord_n = (sec == SEC_SPACE) ? 3 : 2;
        out->chord_midi[0] = (uint8_t)v0;
        out->chord_midi[1] = (uint8_t)v1;
        out->chord_midi[2] = (uint8_t)v2;
        out->chord_vel = (sec == SEC_SPACE) ? (0.48f + 0.25f * r->space) : (0.30f + 0.22f * r->space);
    }
    r->layers_active |= (1u << 3); /* PAD active */
}

static void eval_step16(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out) {
    uint32_t bar  = ev->bar;
    uint8_t  st   = ev->step16;
    uint16_t off  = ev->sample_offset;
    uint32_t seed = clk->seed;
    uint8_t  sty  = r->style;
    uint8_t  pbar = (uint8_t)(bar & 7u);
    uint8_t  sec  = (uint8_t)((bar >> 3) & 3u);  /* 32-bar song arc */
    uint32_t cyc  = bar >> 5;                    /* long-form cycle evolution */

    r->last_step16 = st;
    r->phrase_bar = pbar;
    r->section = sec;
    r->call_phase = (uint8_t)((pbar & 2u) ? 1u : 0u); /* bars 0-1 CALL, bars 2-3 RESPONSE */

    if (st == 0u) {
        r->step_drum_mask = 0;
        r->step_bass_mask = 0;
        r->step_gtr_mask = 0;
        r->in_fill = 0;
        r->layers_active = (uint8_t)(r->layers_active & (1u << 3)); /* preserve PAD bit */
        emit_chord(r, bar, pbar, sec, seed ^ (cyc * 0x51A7u), out);
    }

    /* Section energy & tasteful silence/breakdown gates:
     *   SEC_BREATHE (0): bars 0-1 sparse intro (drums breathe lightly or rest), builds bars 4-7
     *   SEC_EMERGE  (1): groove + call-and-response established
     *   SEC_DRIVE   (2): peak intensity & full layering
     *   SEC_SPACE   (3): bars 0-3 breakdown (drums drop out cleanly for space & atmosphere!), bars 4-7 rebuild */
    int breakdown_silence = (sec == SEC_SPACE && pbar < 4u);
    int intro_breath      = (sec == SEC_BREATHE && pbar < 2u && sty == STYLE_SAFEHOUSE);
    int allow_drums       = !r->drums_muted && !breakdown_silence && !intro_breath;
    int allow_bass        = !(sec == SEC_SPACE && pbar < 2u && sty == STYLE_SAFEHOUSE);
    int allow_gtr         = (sec >= SEC_EMERGE) || (pbar >= 1u) || (sty == STYLE_KILLZONE);
    int allow_lead        = (r->call_phase == 1u) || (sec == SEC_SPACE);

    float sec_energy = (sec == SEC_BREATHE) ? 0.72f
                     : (sec == SEC_EMERGE)  ? 0.92f
                     : (sec == SEC_DRIVE)   ? 1.08f
                     : 0.62f;

    int auto_fill = !r->drums_muted && (
                        (pbar == 7u && st >= 8u && r->intensity > 0.14f) ||
                        (sec == SEC_SPACE && pbar == 3u && st >= 12u) ||
                        (pbar == 3u && st >= 12u && r->motion > 0.65f && r->intensity > 0.28f && !breakdown_silence)
                    );
    int is_fill = auto_fill || (!r->drums_muted && r->force_fill && st >= 8u);
    r->in_fill = (uint8_t)(is_fill ? 1 : 0);
    if (r->force_fill && st == 15u) r->force_fill = 0;
    if (is_fill && st == 12u) r->fills_played++;

    float eff_int = fm_clampf(r->intensity * sec_energy, 0.04f, 1.0f);
    float dens    = fm_clampf(0.16f + 0.72f * eff_int + 0.34f * r->motion, 0.05f, 1.25f);
    float phrase_lift = (pbar >= 4u && pbar <= 6u) ? 0.08f : 0.0f;

    uint32_t phr_seed = seed ^ ((bar >> 3) * 0x9E37u);
    float r_kick  = bw_hashf(phr_seed, bar, st, 1u);
    float r_snare = bw_hashf(phr_seed, bar, st, 2u);
    float r_hat   = bw_hashf(phr_seed, bar, st, 3u);
    float r_metal = bw_hashf(phr_seed, bar, st, 4u);
    float r_bass  = bw_hashf(phr_seed, bar, st, 5u);
    float r_var   = bw_hashf(seed, bar >> 3, st, 6u);
    float r_gtr   = bw_hashf(phr_seed, bar, st, 7u);
    float r_lead  = bw_hashf(phr_seed, bar, st, 8u);

    uint16_t step_bit = (uint16_t)(1u << st);
    uint32_t step16_smp = bw_clock_ticks_to_samples(clk, BW_CLK_TICKS_16TH);
    int bar_deg = PROG[sty][pbar];

    /* ---------------- 1. PERCUSSION (gracefully skipped when muted or in breakdown) ---------------- */
    if (allow_drums || is_fill) {
        /* Downbeat mechanical impact entering EMERGE / DRIVE or after phrase fill */
        if (st == 0u && pbar == 0u && bar > 0u && eff_int > 0.38f && !r->drums_muted) {
            bw_drums_trigger(drums, DRM_IMPACT, off, fm_clampf(0.45f + 0.50f * eff_int, 0.3f, 0.96f),
                             0.35f + 0.45f * r->grit, 1.0f + 0.4f * r->space, 0.0f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* Transitional noise breath / riser before section transitions */
        if ((pbar == 7u && st == 12u) || (sec == SEC_SPACE && pbar == 3u && st == 12u)) {
            if (r->space > 0.15f && !r->drums_muted) {
                bw_drums_trigger(drums, DRM_TEX, off, fm_clampf(0.28f + 0.45f * r->space, 0.2f, 0.88f),
                                 0.32f + 0.48f * eff_int, 0.9f + 0.65f * r->space, (r_var - 0.5f) * 0.5f);
                r->step_drum_mask |= step_bit;
                r->layers_active |= 1u;
            }
        }

        /* KICK */
        float kw = (float)KICK_WT[sty][st] * 0.01f;
        if (kw == 0.0f && (st == 6u || st == 10u || st == 14u) && r->motion > 0.58f && r_var < (r->motion - 0.48f) * 0.6f) {
            kw = 0.38f;
        }
        if (is_fill && st >= 12u) {
            kw = (st == 14u) ? 0.84f : (st == 12u ? 0.12f : kw * 0.45f);
        }
        float k_prob = kw * (0.26f + 0.95f * eff_int + phrase_lift);
        if (kw > 0.0f && (kw >= 0.90f ? (eff_int > 0.08f) : (r_kick < k_prob))) {
            int use_ind = (sty == STYLE_KILLZONE && (r->grit > 0.22f || eff_int > 0.45f)) ||
                          (r->grit > 0.65f && eff_int > 0.55f);
            float kvel = fm_clampf((0.44f + 0.50f * kw) * (0.45f + 0.55f * eff_int), 0.20f, 0.98f);
            if (st == 0u) kvel = fm_clampf(kvel * 1.10f, 0.24f, 1.0f);
            bw_drums_trigger(drums, use_ind ? DRM_KICK_IND : DRM_KICK_DEEP, off, kvel,
                             0.20f + 0.55f * r->grit + 0.20f * eff_int,
                             sty == STYLE_SAFEHOUSE ? 1.25f : (sty == STYLE_KILLZONE ? 0.86f : 1.0f), 0.0f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* SNARE / SOFT BRUSHED PERC */
        float sw = (float)SNARE_WT[sty][st] * 0.01f;
        if (is_fill && (st == 10u || st == 12u || st == 15u)) sw = 0.84f;
        float s_prob = sw * (0.24f + 0.90f * dens + phrase_lift);
        if (sw > 0.0f && r_snare < s_prob && eff_int > 0.08f) {
            int use_brush = (sty == STYLE_SAFEHOUSE && r->grit < 0.55f) ||
                            (sty == STYLE_NIGHTSTREETS && (sw < 0.50f || eff_int < 0.34f));
            float svel = fm_clampf((0.30f + 0.60f * sw) * (0.42f + 0.58f * eff_int), 0.14f, 0.96f);
            float pan = use_brush ? ((st & 4u) ? -0.25f : 0.25f) : ((sw < 0.50f) ? -0.14f : 0.04f);
            if (use_brush) {
                bw_drums_trigger(drums, DRM_BRUSH, off, svel, 0.30f + 0.48f * r->space, 1.05f + 0.35f * r->space, pan);
            } else {
                bw_drums_trigger(drums, DRM_SNARE, off, svel, 0.30f + 0.55f * r->grit, 0.78f + 0.42f * (1.0f - r->motion), pan);
            }
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* HI-HATS */
        float hw = (float)HAT_WT[sty][st] * 0.01f;
        float h_prob = hw * (0.14f + 0.84f * r->motion + 0.38f * eff_int + phrase_lift);
        if (hw > 0.0f && r_hat < h_prob && (eff_int > 0.10f || r->motion > 0.35f)) {
            int is_open = (st == 2u || st == 10u || st == 14u) &&
                          (bw_hashf(seed, bar, st, 11u) < (0.16f + 0.34f * r->motion)) && !is_fill;
            float accent = ((st & 3u) == 2u) ? 1.15f : ((st & 1u) ? 0.58f : 0.85f);
            float hvel = fm_clampf((0.26f + 0.52f * hw) * accent * (0.34f + 0.66f * eff_int), 0.10f, 0.88f);
            bw_drums_trigger(drums, is_open ? DRM_HAT_O : DRM_HAT_C, off, hvel,
                             0.35f + 0.48f * r->grit, is_open ? (0.85f + 0.45f * r->space) : 0.95f,
                             (st & 1u) ? 0.24f : -0.18f);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }

        /* METALLIC PERC */
        float mw = (float)METAL_WT[sty][st] * 0.01f;
        if (is_fill && (st == 9u || st == 11u || st == 14u)) mw = fm_maxf(mw, 0.62f);
        float m_prob = mw * (0.18f + 0.75f * r->motion + 0.42f * r->grit + phrase_lift);
        if (mw > 0.0f && r_metal < m_prob && eff_int > 0.12f) {
            float mvel = fm_clampf((0.24f + 0.50f * mw) * (0.38f + 0.62f * eff_int), 0.12f, 0.84f);
            float mtone = fm_clampf(0.20f + 0.60f * bw_hashf(seed, bar >> 3, st, 17u) + 0.22f * r->grit, 0.1f, 0.95f);
            float mpan = (bw_hashf(seed, bar, st, 19u) - 0.5f) * 1.1f;
            bw_drums_trigger(drums, (st == 14u && is_fill && sty == STYLE_KILLZONE) ? DRM_IMPACT : DRM_METAL,
                             off, mvel, mtone, 0.75f + 0.65f * r->space, mpan);
            r->step_drum_mask |= step_bit;
            r->layers_active |= 1u;
        }
    } else if (breakdown_silence && st == 12u && pbar == 3u && r->space > 0.20f && !r->drums_muted) {
        /* Subtle riser out of silent breakdown back into groove */
        bw_drums_trigger(drums, DRM_TEX, off, 0.45f, 0.55f, 1.2f, 0.0f);
    }

    /* ---------------- 2. SCALE-AWARE MONOPHONIC BASS ---------------- */
    if (allow_bass) {
        float bw = (float)BASS_WT[sty][st] * 0.01f;
        if (breakdown_silence) bw = (st == 0u) ? 0.92f : (st == 8u ? 0.35f : 0.0f); /* long dramatic sub anchor in breakdown */
        float b_prob = bw * (0.28f + 0.68f * r->motion + 0.48f * eff_int + phrase_lift);
        if (bw > 0.0f && (bw >= 0.90f ? 1 : (r_bass < b_prob))) {
            int deg_off = 0;
            if (st == 0u) deg_off = 0;
            else if (sty == STYLE_SAFEHOUSE) deg_off = (st >= 8u && r_var > 0.55f) ? 4 : 0;
            else if (sty == STYLE_NIGHTSTREETS) {
                if (st == 6u || st == 14u) deg_off = (r_var > 0.42f) ? 7 : 4;
                else if (st == 10u)        deg_off = (r_var > 0.50f) ? 6 : 2;
                else if ((st & 1u) && r_var > 0.70f) deg_off = 7;
            } else {
                if (st == 3u || st == 11u) deg_off = 1;
                else if (st == 6u)         deg_off = (r_var > 0.45f) ? 4 : 3;
                else if (st == 14u || st == 15u) deg_off = (pbar == 7u) ? 7 : (r_var > 0.50f ? 6 : 1);
            }

            int midi = bw_scale_note(r->root_midi, r->scale, bar_deg + deg_off);
            while (midi < 28) midi += 12;
            while (midi > 54) midi -= 12;

            uint8_t accent = (st == 0u || (sty == STYLE_KILLZONE && (st == 6u || st == 14u))) ? 1u : 0u;
            uint8_t slide  = (st > 0u && deg_off != 0 && sty != STYLE_SAFEHOUSE &&
                              bw_hashf(seed, bar >> 3, st, 23u) < (0.14f + 0.24f * r->motion)) ? 1u : 0u;

            uint32_t gate_smp = (sty == STYLE_SAFEHOUSE || breakdown_silence)
                                ? step16_smp * 7u
                                : (sty == STYLE_NIGHTSTREETS)
                                ? (uint32_t)((float)step16_smp * (slide ? 1.15f : (0.54f + 0.34f * (1.0f - r->motion))))
                                : (uint32_t)((float)step16_smp * (accent ? 0.76f : 0.46f));

            float bvel = fm_clampf((0.48f + 0.45f * bw) * (0.48f + 0.52f * eff_int), 0.24f, 0.98f);
            bw_bass_trigger(bass, off, (float)midi, bvel, gate_smp, accent, slide);
            r->step_bass_mask |= step_bit;
            r->last_bass_note = (uint8_t)midi;
            r->layers_active |= (1u << 1);
        }
    }

    /* ---------------- 3. WAVEGUIDE GUITAR (CALL-AND-RESPONSE + RIFFS) ---------------- */
    if (allow_gtr) {
        if (sty == STYLE_SAFEHOUSE) {
            /* Clean ambient guitar plucks: contemplative sparse arpeggio in CALL bars (0-1, 4-5) & SPACE */
            int g_slot = (st == 0u || st == 3u || st == 6u || st == 10u || st == 14u);
            int g_bar  = (r->call_phase == 0u) || (sec == SEC_SPACE);
            if (g_slot && g_bar && r_gtr < (0.34f + 0.42f * r->motion + 0.18f * r->space)) {
                static const int8_t ARP_D[5] = { 0, 4, 7, 8, 9 }; /* root, 5th, oct, 9th, 10th */
                int idx = (st == 0u) ? 0 : (st == 3u) ? 1 : (st == 6u) ? 2 : (st == 10u) ? 3 : 4;
                int midi = bw_scale_note((uint8_t)(r->root_midi + 12u), r->scale, bar_deg + ARP_D[idx]);
                float pan = ((idx & 1) ? 0.48f : -0.48f) * (0.6f + 0.4f * r->space);
                bw_guitar_pluck(gtr, off, (float)midi, 0.48f + 0.26f * r_var,
                                0.55f + 0.30f * r->space, 0u, 0u, step16_smp * 10u, pan);
                r->step_gtr_mask |= step_bit;
                r->layers_active |= (1u << 2);
            }
        } else if (sty == STYLE_NIGHTSTREETS) {
            /* Nocturnal plucked arpeggio & off-beat answering tones */
            int g_slot = (st == 2u || st == 6u || st == 10u || st == 12u || st == 15u);
            float gp = (r->call_phase == 0u ? 0.44f : 0.24f) + 0.35f * r->motion;
            if (g_slot && r_gtr < gp) {
                static const int8_t NOIR_D[5] = { 4, 6, 7, 9, 2 };
                int idx = (int)((st + pbar) % 5u);
                int midi = bw_scale_note((uint8_t)(r->root_midi + 12u), r->scale, bar_deg + NOIR_D[idx]);
                float pan = (st & 4u) ? 0.52f : -0.45f;
                uint8_t mute = (st == 12u || st == 15u) ? 1u : 0u;
                bw_guitar_pluck(gtr, off, (float)midi, 0.52f + 0.28f * eff_int,
                                0.48f + 0.35f * r->grit, mute, 0u, step16_smp * (mute ? 2u : 6u), pan);
                r->step_gtr_mask |= step_bit;
                r->layers_active |= (1u << 2);
            }
        } else {
            /* KILLZONE: Aggressive guitar-driven Phrygian riffs & sustained power tones!
             * Deliberate breathing pockets on steps 4, 5, 12, 13 let snare/kick hit cleanly (no wall of noise!). */
            if (sec == SEC_SPACE && pbar < 4u) {
                /* Breakdown: lone howling sustained distorted power-chord tone every 2 bars */
                if (st == 0u && (pbar & 1u) == 0u) {
                    int m0 = bw_scale_note(r->root_midi, r->scale, bar_deg);
                    int m1 = bw_scale_note(r->root_midi, r->scale, bar_deg + 4);
                    bw_guitar_pluck(gtr, off, (float)m0, 0.88f, 0.78f, 0u, 1u, step16_smp * 22u, -0.25f);
                    bw_guitar_pluck(gtr, off, (float)m1, 0.74f, 0.82f, 0u, 1u, step16_smp * 22u,  0.25f);
                    r->step_gtr_mask |= step_bit;
                    r->layers_active |= (1u << 2);
                }
            } else {
                /* Driving riff: palm-muted chugs on 0, 2, 3, 8, 10 + ringing power accents on 6 & 14 */
                int chug = (st == 0u || st == 2u || st == 3u || st == 8u || st == 10u);
                int ring = (st == 6u || st == 14u || (st == 0u && (pbar == 2u || pbar == 6u)));
                if (ring && r_gtr < (0.68f + 0.28f * eff_int)) {
                    int riff_deg = (st == 14u) ? 1 : (st == 6u ? 4 : 0);
                    int m0 = bw_scale_note(r->root_midi, r->scale, bar_deg + riff_deg);
                    int m1 = bw_scale_note(r->root_midi, r->scale, bar_deg + riff_deg + 4);
                    uint8_t sust = (st == 0u && (pbar == 2u || pbar == 6u)) ? 1u : 0u;
                    uint32_t gsmp = sust ? step16_smp * 10u : step16_smp * 3u;
                    bw_guitar_pluck(gtr, off, (float)m0, 0.82f + 0.16f * eff_int, 0.72f + 0.22f * r->grit, 0u, sust, gsmp, -0.18f);
                    bw_guitar_pluck(gtr, off, (float)m1, 0.68f + 0.16f * eff_int, 0.76f + 0.20f * r->grit, 0u, sust, gsmp,  0.18f);
                    r->step_gtr_mask |= step_bit;
                    r->layers_active |= (1u << 2);
                } else if (chug && r_gtr < (0.48f + 0.45f * r->motion + 0.25f * eff_int)) {
                    int riff_deg = (st == 3u) ? 1 : 0;
                    int m0 = bw_scale_note(r->root_midi, r->scale, bar_deg + riff_deg);
                    bw_guitar_pluck(gtr, off, (float)m0, 0.72f + 0.22f * eff_int, 0.65f + 0.25f * r->grit, 1u, 0u, step16_smp, 0.0f);
                    r->step_gtr_mask |= step_bit;
                    r->layers_active |= (1u << 2);
                }
            }
        }
    }

    /* ---------------- 4. SPARSE ATMOSPHERIC MELODIC LEAD (CALL-AND-RESPONSE) ---------------- */
    if (allow_lead && (r->space > 0.12f || sty != STYLE_KILLZONE)) {
        /* Sparse 2-4 note haunting response motifs on bars 2-3 & 6-7 (leaves plenty of silence!) */
        int l_slot = (sty == STYLE_SAFEHOUSE)    ? (st == 4u || st == 10u)
                   : (sty == STYLE_NIGHTSTREETS) ? (st == 0u || st == 6u || st == 10u || st == 14u)
                   : (st == 4u || st == 12u); /* KILLZONE: piercing response hits in snare/space pockets */
        float l_prob = (sty == STYLE_SAFEHOUSE)    ? (0.28f + 0.26f * r->space)
                     : (sty == STYLE_NIGHTSTREETS) ? (0.36f + 0.30f * r->motion)
                     : (sec == SEC_SPACE ? 0.52f : 0.22f);

        if (l_slot && r_lead < l_prob) {
            static const int8_t MEL_SAFE[4]   = { 7, 9, 11, 8 };   /* high lyrical 8ve, 10th, 12th, 9th */
            static const int8_t MEL_STREET[4] = { 7, 6, 4, 9 };    /* noir descending/reaching melody */
            static const int8_t MEL_KILL[4]   = { 7, 8, 11, 14 };  /* tense Phrygian b9 / 5th / 8ve */
            int midx = (int)((pbar + (st >> 2)) & 3u);
            int mdeg = (sty == STYLE_SAFEHOUSE) ? MEL_SAFE[midx]
                     : (sty == STYLE_NIGHTSTREETS) ? MEL_STREET[midx]
                     : MEL_KILL[midx];
            int lmidi = bw_scale_note((uint8_t)(r->root_midi + 24u), r->scale, bar_deg + mdeg - 7);
            while (lmidi > 84) lmidi -= 12;
            while (lmidi < 55) lmidi += 12;

            out->lead_trig = 1;
            out->lead_midi = (uint8_t)lmidi;
            out->lead_vel  = (sty == STYLE_SAFEHOUSE) ? (0.44f + 0.22f * r->space)
                           : (sty == STYLE_NIGHTSTREETS) ? (0.56f + 0.24f * eff_int)
                           : (0.52f + 0.26f * eff_int);
            out->lead_glide = (sty == STYLE_NIGHTSTREETS) ? 0.14f : (sty == STYLE_SAFEHOUSE ? 0.22f : 0.05f);
            out->lead_gate_smp = step16_smp * ((sty == STYLE_SAFEHOUSE) ? 8u : (sty == STYLE_NIGHTSTREETS ? 5u : 4u));
            r->last_lead_note = (uint8_t)lmidi;
            r->lead_notes++;
            r->layers_active |= (1u << 4);
        }
    }
}

void bw_rhythm_on_event(bw_rhythm_t *r, const bw_clock_t *clk, const bw_clk_event_t *ev,
                        bw_drums_t *drums, bw_bass_t *bass, bw_guitar_t *gtr,
                        bw_arrange_out_t *out) {
    out->chord_changed = 0;
    out->lead_trig = 0;
    out->lead_release = 0;

    if (ev->flags & BW_EVT_STEP16) {
        eval_step16(r, clk, ev, drums, bass, gtr, out);
    } else if ((ev->flags & BW_EVT_SUB32) && !r->drums_muted && r->in_fill &&
               r->style == STYLE_KILLZONE && r->motion > 0.45f && ev->sub32 >= 26u) {
        float rvel = 0.34f + 0.44f * r->intensity;
        bw_drums_trigger(drums, (ev->sub32 & 1u) ? DRM_SNARE : DRM_HAT_C,
                         ev->sample_offset, rvel, 0.65f + 0.25f * r->grit, 0.55f, 0.0f);
    }
}
