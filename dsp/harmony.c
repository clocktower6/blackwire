/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE) */
#include "harmony.h"

typedef struct {
    uint8_t n;
    uint8_t semi[7];
} bw_scale_def_t;

static const bw_scale_def_t SCALES[BW_NSCALES] = {
    { 7, { 0, 2, 3, 5, 7, 8, 10 } }, /* SC_MINOR      */
    { 7, { 0, 2, 3, 5, 7, 9, 10 } }, /* SC_DORIAN     */
    { 7, { 0, 1, 3, 5, 7, 8, 10 } }, /* SC_PHRYGIAN   */
    { 7, { 0, 2, 3, 5, 7, 8, 11 } }, /* SC_HARM_MINOR */
    { 7, { 0, 2, 4, 5, 7, 9, 11 } }, /* SC_MAJOR      */
    { 7, { 0, 2, 4, 6, 7, 9, 11 } }, /* SC_LYDIAN     */
    { 5, { 0, 3, 5, 7, 10, 0, 0 } }, /* SC_PENTATONIC */
    { 7, { 0, 1, 4, 5, 7, 8, 11 } }, /* SC_ARABIC     */
};

const char *const BW_SCALE_NAMES[BW_NSCALES] = {
    "MINOR", "DORIAN", "PHRYGIAN", "HARM MIN", "MAJOR", "LYDIAN", "PENTA", "ARABIC"
};

const char *const BW_SECTION_NAMES[BW_NSECTIONS] = {
    "BREATHE", "EMERGE", "DRIVE", "SPACE"
};

static const char *const PC_NAMES[12] = {
    "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"
};

/* Intentional 4-chord x 2-bar harmonic progressions (2 banks per style: A primary, B evolving).
 * Every progression has clear tonic gravity, deliberate harmonic motion, and musical resolution:
 *
 * SAFEHOUSE (D Natural Minor):
 *   Bank A: i (Dm9)   -> bVI (Bbmaj7) -> bIII (Fadd9) -> iv (Gm7)    [warm, melancholic, resolves to i]
 *   Bank B: i (Dm9)   -> bVII (Cadd9) -> bVI (Bbmaj7) -> v7 (Am7)    [gentle aeolian descent to i]
 *
 * NIGHTSTREETS (F Dorian):
 *   Bank A: i (Fm9)   -> bVII (Ebadd9)-> IV (Bbadd9)  -> i (Fm7)     [signature cinematic Dorian IV lift]
 *   Bank B: i (Fm9)   -> bIII (Abmaj7)-> IV (Bb)      -> v (Cm7)     [mysterious nocturnal cadence to i]
 *
 * KILLZONE (E Phrygian):
 *   Bank A: i (E5)    -> bVI (C5)     -> bVII (D5)    -> bII (F5)    [purposeful Phrygian bII->i slam]
 *   Bank B: i (E5)    -> bII (F5)     -> bIII (G5)    -> bVII (D5)   [driving industrial ascent to i]
 */
typedef struct {
    int8_t  deg;
    uint8_t flavor;
    uint8_t tension; /* 0..100 */
} prog_slot_t;

static const prog_slot_t PROG[BW_NSTYLES][2][4] = {
    /* STYLE_SAFEHOUSE */
    {
        { { 0, CH_ADD9, 15 }, { 5, CH_SEVENTH, 32 }, { 2, CH_ADD9, 44 }, { 3, CH_SEVENTH, 62 } },
        { { 0, CH_ADD9, 18 }, { 6, CH_ADD9,    36 }, { 5, CH_SEVENTH, 52 }, { 4, CH_SEVENTH, 68 } },
    },
    /* STYLE_NIGHTSTREETS */
    {
        { { 0, CH_ADD9, 22 }, { 6, CH_SUS2,    42 }, { 3, CH_ADD9, 64 }, { 0, CH_SEVENTH, 35 } },
        { { 0, CH_ADD9, 25 }, { 2, CH_SEVENTH, 48 }, { 3, CH_TRIAD, 70 }, { 4, CH_SEVENTH, 78 } },
    },
    /* STYLE_KILLZONE */
    {
        { { 0, CH_POWER5, 38 }, { 5, CH_POWER5, 58 }, { 6, CH_POWER5, 74 }, { 1, CH_POWER5, 92 } },
        { { 0, CH_POWER5, 44 }, { 1, CH_POWER5, 76 }, { 2, CH_POWER5, 68 }, { 6, CH_POWER5, 86 } },
    },
};

int bw_scale_note(uint8_t root_midi, uint8_t scale, int degree) {
    if (scale >= BW_NSCALES) scale = SC_MINOR;
    const bw_scale_def_t *sc = &SCALES[scale];
    int n = (int)sc->n;
    int oct = 0;
    while (degree < 0) { degree += n; oct--; }
    while (degree >= n) { degree -= n; oct++; }
    return (int)root_midi + oct * 12 + (int)sc->semi[degree];
}

int bw_harmony_in_scale(uint8_t root_midi, uint8_t scale, int midi) {
    if (scale >= BW_NSCALES) scale = SC_MINOR;
    const bw_scale_def_t *sc = &SCALES[scale];
    int rel = (midi - (int)root_midi) % 12;
    if (rel < 0) rel += 12;
    for (uint8_t i = 0; i < sc->n; i++) {
        if ((int)sc->semi[i] == rel) return 1;
    }
    return 0;
}

int bw_harmony_in_chord(const bw_harmony_t *h, int midi) {
    int pc = midi % 12;
    if (pc < 0) pc += 12;
    for (uint8_t i = 0; i < h->chord.tone_n; i++) {
        if ((int)h->chord.tone_pc[i] == pc) return 1;
    }
    return 0;
}

static int clamp_bass_register(int midi, uint8_t tonic_root) {
    /* Anchor bass cleanly around tonic_root without sudden octave flips:
     * keep within [tonic_root - 5 .. tonic_root + 9] and absolute [31 .. 50]. */
    int lo = (int)tonic_root - 5;
    int hi = (int)tonic_root + 9;
    if (lo < 31) lo = 31;
    if (hi > 50) hi = 50;
    while (midi > hi) midi -= 12;
    while (midi < lo) midi += 12;
    return midi;
}

static int nearest_midi_for_pc(int pc, int ref_midi, int min_m, int max_m) {
    int best = -1;
    int best_d = 999;
    for (int m = min_m; m <= max_m; m++) {
        if ((m % 12) == pc) {
            int d = m - ref_midi;
            if (d < 0) d = -d;
            if (d < best_d) { best_d = d; best = m; }
        }
    }
    if (best < 0) {
        best = min_m + ((pc - (min_m % 12) + 12) % 12);
    }
    return best;
}

static void s_cpy(char *dst, const char *src, int max) {
    int i = 0;
    while (i < max - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void s_cat(char *dst, const char *src, int max) {
    int i = 0;
    while (i < max - 1 && dst[i]) i++;
    int j = 0;
    while (i < max - 1 && src[j]) dst[i++] = src[j++];
    dst[i] = 0;
}

static void format_chord_symbol(bw_chord_t *ch, uint8_t root_midi, uint8_t scale) {
    int r_m = bw_scale_note(root_midi, scale, ch->tone_deg[0]);
    int t_m = bw_scale_note(root_midi, scale, ch->tone_deg[1]);
    int f_m = bw_scale_note(root_midi, scale, ch->tone_deg[2]);
    int e_m = bw_scale_note(root_midi, scale, ch->tone_deg[3]);
    int i3 = (t_m - r_m) % 12; if (i3 < 0) i3 += 12;
    int i5 = (f_m - r_m) % 12; if (i5 < 0) i5 += 12;
    int ie = (e_m - r_m) % 12; if (ie < 0) ie += 12;

    s_cpy(ch->symbol, PC_NAMES[ch->root_pc % 12u], 8);
    if (ch->flavor == CH_POWER5) {
        s_cat(ch->symbol, "5", 8);
    } else if (ch->flavor == CH_SUS2) {
        s_cat(ch->symbol, "sus2", 8);
    } else if (i3 == 3 && i5 == 6) {
        s_cat(ch->symbol, "dim", 8);
    } else if (i3 == 3) {
        if (ch->flavor == CH_ADD9) s_cat(ch->symbol, "m9", 8);
        else if (ch->flavor == CH_SEVENTH) s_cat(ch->symbol, "m7", 8);
        else s_cat(ch->symbol, "m", 8);
    } else if (i3 == 4) {
        if (ch->flavor == CH_ADD9) s_cat(ch->symbol, "add9", 8);
        else if (ch->flavor == CH_SEVENTH) s_cat(ch->symbol, ie == 11 ? "maj7" : "7", 8);
    } else {
        s_cat(ch->symbol, "5", 8);
    }
}

static void build_chord_voicing(bw_harmony_t *h, const prog_slot_t *slot, uint8_t section) {
    bw_chord_t prev = h->chord;
    int had_prev = (int)h->has_prev;

    bw_chord_t ch;
    ch.degree = slot->deg;
    ch.flavor = slot->flavor;

    /* Determine diatonic scale degrees of chord tones (strictly in scale!) */
    int d0 = (int)slot->deg;
    int d1, d2, d3;
    if (slot->flavor == CH_POWER5) {
        d1 = d0 + 4; /* 5th */
        d2 = d0 + 7; /* octave */
        d3 = d0 + 2; /* modal 3rd kept available for melodic/breakdown color, pad uses 0..2 */
        ch.tone_n = 3;
    } else if (slot->flavor == CH_SUS2) {
        d1 = d0 + 1; /* 2nd */
        d2 = d0 + 4; /* 5th */
        d3 = d0 + 6; /* 7th */
        ch.tone_n = 4;
    } else if (slot->flavor == CH_ADD9) {
        d1 = d0 + 2; /* 3rd */
        d2 = d0 + 4; /* 5th */
        d3 = d0 + 8; /* 9th */
        ch.tone_n = 4;
    } else if (slot->flavor == CH_SEVENTH) {
        d1 = d0 + 2; /* 3rd */
        d2 = d0 + 4; /* 5th */
        d3 = d0 + 6; /* 7th */
        ch.tone_n = 4;
    } else { /* CH_TRIAD */
        d1 = d0 + 2; /* 3rd */
        d2 = d0 + 4; /* 5th */
        d3 = d0 + 7; /* octave */
        ch.tone_n = 3;
    }

    /* Handle 5-note pentatonic gracefully (offsets stay in scale via bw_scale_note) */
    ch.tone_deg[0] = (int8_t)d0;
    ch.tone_deg[1] = (int8_t)d1;
    ch.tone_deg[2] = (int8_t)d2;
    ch.tone_deg[3] = (int8_t)d3;

    int raw_m[4];
    for (int i = 0; i < 4; i++) {
        raw_m[i] = bw_scale_note(h->root_midi, h->scale, ch.tone_deg[i]);
        int pc = raw_m[i] % 12;
        if (pc < 0) pc += 12;
        ch.tone_pc[i] = (uint8_t)pc;
    }
    ch.root_pc = ch.tone_pc[0];
    ch.bass_midi = (uint8_t)clamp_bass_register(raw_m[0], h->root_midi);

    /* Pad voice count tailored per style & section so midrange never turns muddy */
    uint8_t want_n = 4;
    if (h->style == STYLE_KILLZONE) {
        want_n = (section == SEC_SPACE) ? 3u : 2u; /* tight root+5th bed in combat, open triad in breakdown */
    } else if (h->style == STYLE_NIGHTSTREETS && section == SEC_BREATHE) {
        want_n = 3u;
    }
    ch.pad_n = want_n;

    /* Minimal-distance voice leading for Pad bed (register: 48..74 = C3..D5):
     *   Voice 0 anchors the chord root smoothly around root_midi + 12 (C3..C4).
     *   Upper voices (1..3) preserve common tones verbatim first, then assign remaining
     *   chord tones to nearest octaves to previous voices for velvet transitions! */
    int pad_base = (int)h->root_midi + 12;
    if (pad_base < 48) pad_base += 12;
    if (pad_base > 60) pad_base -= 12;

    if (!had_prev || prev.pad_n == 0u) {
        /* Initial clean open voicing: root, 5th, 3rd/2nd (+oct if cramped), 7th/9th */
        int m0 = nearest_midi_for_pc(ch.tone_pc[0], pad_base, 46, 60);
        int m1 = nearest_midi_for_pc(ch.tone_pc[2], m0 + 7,   53, 69); /* 5th above root */
        int m2 = nearest_midi_for_pc(ch.tone_pc[1], m0 + 15,  55, 72); /* 3rd/10th warm open spread */
        int m3 = nearest_midi_for_pc(ch.tone_pc[3], m2 + 5,   60, 76); /* 7th/9th shimmer */
        if (slot->flavor == CH_POWER5) {
            m1 = nearest_midi_for_pc(ch.tone_pc[1], m0 + 7, 52, 67);
            m2 = m0 + 12;
            m3 = nearest_midi_for_pc(ch.tone_pc[3], m0 + 15, 55, 72);
        }
        ch.pad_midi[0] = (uint8_t)m0;
        ch.pad_midi[1] = (uint8_t)m1;
        ch.pad_midi[2] = (uint8_t)m2;
        ch.pad_midi[3] = (uint8_t)m3;
    } else {
        /* Voice 0: chord root in warm low-mid pad range (close to prev[0]) */
        ch.pad_midi[0] = (uint8_t)nearest_midi_for_pc(ch.tone_pc[0], (int)prev.pad_midi[0], 46, 60);

        /* Collect upper target pitch classes */
        uint8_t target_pc[3];
        if (slot->flavor == CH_POWER5) {
            target_pc[0] = ch.tone_pc[1]; /* 5th */
            target_pc[1] = ch.tone_pc[0]; /* octave */
            target_pc[2] = ch.tone_pc[3]; /* modal color */
        } else {
            target_pc[0] = ch.tone_pc[2]; /* 5th */
            target_pc[1] = ch.tone_pc[1]; /* 3rd/sus2 */
            target_pc[2] = ch.tone_pc[3]; /* 7th/9th */
        }

        uint8_t used_t[3] = { 0, 0, 0 };
        uint8_t filled[3] = { 0, 0, 0 };
        int     placed[3] = { 0, 0, 0 };

        /* Pass 1: Keep exact common tones in place (0 semitone movement!) */
        for (int s = 0; s < 3; s++) {
            int pm = (int)prev.pad_midi[s + 1];
            int ppc = pm % 12;
            if (pm >= 52 && pm <= 76 && pm != (int)ch.pad_midi[0]) {
                for (int t = 0; t < 3; t++) {
                    if (!used_t[t] && (int)target_pc[t] == ppc) {
                        placed[s] = pm;
                        filled[s] = 1;
                        used_t[t] = 1;
                        break;
                    }
                }
            }
        }

        /* Pass 2: Assign remaining target pitch classes to closest remaining slots */
        for (int s = 0; s < 3; s++) {
            if (filled[s]) continue;
            int ref = (int)prev.pad_midi[s + 1];
            if (ref < 52 || ref > 76) ref = (int)ch.pad_midi[0] + 7 + s * 4;
            int best_t = -1, best_m = 60, best_d = 999;
            for (int t = 0; t < 3; t++) {
                if (used_t[t]) continue;
                int cand = nearest_midi_for_pc(target_pc[t], ref, 52, 76);
                /* Avoid colliding with voice 0 or already placed upper voices */
                if (cand == (int)ch.pad_midi[0]) cand += 12;
                int d = cand - ref;
                if (d < 0) d = -d;
                if (d < best_d) { best_d = d; best_t = t; best_m = cand; }
            }
            if (best_t >= 0) {
                used_t[best_t] = 1;
                placed[s] = best_m;
            } else {
                placed[s] = (int)ch.pad_midi[0] + 12;
            }
        }
        for (int s = 0; s < 3; s++) ch.pad_midi[s + 1] = (uint8_t)placed[s];
    }

    format_chord_symbol(&ch, h->root_midi, h->scale);
    h->chord = ch;
    h->has_prev = 1;
}

void bw_harmony_init(bw_harmony_t *h, uint8_t style, uint8_t root_midi, uint8_t scale) {
    h->style = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    h->root_midi = root_midi;
    h->scale = scale < BW_NSCALES ? scale : SC_MINOR;
    h->section = SEC_BREATHE;
    h->phrase_bar = 0;
    h->bar = 0;
    h->prog_bank = 0;
    h->has_prev = 0;
    h->chord_changed = 0;
    h->is_pre_change = 0;
    h->is_cadence = 0;
    h->tension = 0.2f;
    h->next_degree = 0;
    h->next_root_pc = (uint8_t)(root_midi % 12u);
    h->next_bass_midi = root_midi;
    bw_harmony_update_bar(h, 0u, SEC_BREATHE);
}

void bw_harmony_set_context(bw_harmony_t *h, uint8_t style, uint8_t root_midi, uint8_t scale) {
    uint8_t ns = style < BW_NSTYLES ? style : STYLE_NIGHTSTREETS;
    uint8_t nsc = scale < BW_NSCALES ? scale : SC_MINOR;
    if (ns != h->style || root_midi != h->root_midi || nsc != h->scale) {
        h->style = ns;
        h->root_midi = root_midi;
        h->scale = nsc;
        h->has_prev = 0; /* rebuild clean open voicing in the new key/style */
        bw_harmony_update_bar(h, h->bar, h->section);
        h->chord_changed = 1;
    }
}

void bw_harmony_update_bar(bw_harmony_t *h, uint32_t bar, uint8_t section) {
    h->bar = bar;
    h->section = section < BW_NSECTIONS ? section : SEC_BREATHE;
    h->phrase_bar = (uint8_t)(bar & 7u);

    /* Alternate between Bank A (BREATHE / DRIVE) and Bank B (EMERGE / SPACE) for coherent long-form arc */
    uint8_t bank = (h->section == SEC_EMERGE || h->section == SEC_SPACE) ? 1u : 0u;
    h->prog_bank = bank;

    uint8_t slot_idx = (uint8_t)(h->phrase_bar >> 1); /* 2 bars per chord -> slow, natural pacing */
    uint8_t next_idx = (uint8_t)((slot_idx + 1u) & 3u);
    uint8_t next_bank = (next_idx == 0u) ? ((h->section == SEC_BREATHE || h->section == SEC_DRIVE) ? 1u : 0u) : bank;

    const prog_slot_t *cur = &PROG[h->style][bank][slot_idx];
    const prog_slot_t *nxt = &PROG[h->style][next_bank][next_idx];

    h->is_pre_change = (uint8_t)((h->phrase_bar & 1u) == 1u ? 1u : 0u);
    h->is_cadence    = (uint8_t)(h->phrase_bar >= 6u ? 1u : 0u);

    /* Smooth tension curve: chord harmonic tension + gentle pre-change anticipation */
    float t = (float)cur->tension * 0.01f + (h->is_pre_change ? 0.08f : 0.0f);
    if (h->section == SEC_DRIVE) t += 0.10f;
    else if (h->section == SEC_SPACE) t *= 0.72f;
    if (t > 1.0f) t = 1.0f;
    h->tension = t;

    /* Upcoming chord lookahead */
    h->next_degree = nxt->deg;
    int next_raw = bw_scale_note(h->root_midi, h->scale, nxt->deg);
    int npc = next_raw % 12;
    if (npc < 0) npc += 12;
    h->next_root_pc = (uint8_t)npc;
    h->next_bass_midi = (uint8_t)clamp_bass_register(next_raw, h->root_midi);

    /* Emit new voice-led chord on bar 0 or every 2 bars (slot boundary) */
    if (!h->has_prev || (h->phrase_bar & 1u) == 0u) {
        build_chord_voicing(h, cur, h->section);
        h->chord_changed = 1;
    } else {
        h->chord_changed = 0;
    }
}

int bw_harmony_chord_note(const bw_harmony_t *h, int tone_idx, int min_midi, int max_midi) {
    if (tone_idx < 0) tone_idx = 0;
    if (tone_idx >= 4) tone_idx &= 3;
    int deg = (int)h->chord.tone_deg[tone_idx];
    int m = bw_scale_note(h->root_midi, h->scale, deg);
    int mid = (min_midi + max_midi) / 2;
    /* Place cleanly inside [min_midi, max_midi] nearest to center */
    while (m < min_midi) m += 12;
    while (m > max_midi) m -= 12;
    if (m + 12 <= max_midi && (mid - m) > (m + 12 - mid)) m += 12;
    if (m - 12 >= min_midi && (m - mid) > (mid - (m - 12))) m -= 12;
    return m;
}

int bw_harmony_scale_step(const bw_harmony_t *h, int from_midi, int degree_delta) {
    /* Find closest scale degree to from_midi, then step by degree_delta strictly within scale */
    int best_deg = 0;
    int best_d = 999;
    for (int deg = -21; deg <= 42; deg++) {
        int m = bw_scale_note(h->root_midi, h->scale, deg);
        int d = m - from_midi;
        if (d < 0) d = -d;
        if (d < best_d) { best_d = d; best_deg = deg; }
    }
    return bw_scale_note(h->root_midi, h->scale, best_deg + degree_delta);
}

int bw_harmony_approach_note(const bw_harmony_t *h, int target_midi, int allow_chromatic,
                             uint8_t *out_is_chromatic) {
    /* First prefer a natural diatonic step (1 or 2 semitones) approaching target_midi */
    int below = bw_harmony_scale_step(h, target_midi, -1);
    int above = bw_harmony_scale_step(h, target_midi,  1);
    int d_below = target_midi - below;
    int d_above = above - target_midi;

    /* Phrygian b2 -> 1 descending half-step is iconic & strictly diatonic! */
    if (d_above == 1) {
        if (out_is_chromatic) *out_is_chromatic = 0;
        return above;
    }
    if (d_below == 1 || d_below == 2) {
        if (out_is_chromatic) *out_is_chromatic = 0;
        return below;
    }
    if (allow_chromatic) {
        /* Deliberate half-step leading-tone approach into strong cadence */
        if (out_is_chromatic) *out_is_chromatic = 1;
        return target_midi - 1;
    }
    if (out_is_chromatic) *out_is_chromatic = 0;
    return d_above <= d_below ? above : below;
}
