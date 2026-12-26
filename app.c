/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 2: Sonic Depth, Immersion & Animated Cyberpunk Tactical HUD.
 *
 * Controls:
 *   PLAY          Start / Stop generative soundtrack playback
 *   ARP           Toggle Percussion Mute / Unmute (full ambient/melodic/guitar play without drums)
 *   27 Keys       Live polyphonic atmospheric synth (works alongside generative arrangement)
 *   PRESET        Switch between 01 SAFEHOUSE, 02 NIGHTSTREETS, 03 KILLZONE (bar-quantized)
 *   K1..K4 (MAIN) INTENSITY, GRIT, MOTION, SPACE (SPACE >= 122 engages Reverb FREEZE)
 *   SELECT        BPM (50 .. 180)
 *   ALGORITHM     TONE (-50 .. +50)
 *   OCT- / OCT+   Manual keyboard octave (-2 .. +1)
 *   HOME          MAIN page; hold 1 s to reset current preset macros
 *   SEQ / EDIT    CLOCK page (K1 BPM, K2 SWING, K3 SEED, K4 QUANT)
 *   SEL           KEY page (K1 ROOT, K2 SCALE, K3 KEY->ROOT, K4 PRESSURE)
 *   FX            MIX page (K1 DRUMS, K2 BASS, K3 GUITAR, K4 PAD)
 *   GLO           SYS page (K1 QUALITY, K2 FX SEND, K3 VIBRATO, K4 PRESS AMT)
 *   REC           Tap: queue fill/transition; hold 1 s: All Notes Off
 *   SAVE          Explicitly save settings to flash (clean audio duck)
 *   MIDI IN       Notes play pad synth; PC selects preset; CC 20..39 map K1..K4 across pages */
#include "fastmath.h"
#include "engine.h"

#define SET_MAGIC 0x32574B42u            /* "BKW2": BLACKWIRE Phase 2 settings magic */

typedef struct {
    uint32_t magic;
    uint8_t  m[NPRESETS][4];             /* per-preset macros: INTENSITY, GRIT, MOTION, SPACE */
    uint8_t  preset;
    uint16_t bpm[NPRESETS];
    uint8_t  swing[NPRESETS];
    uint8_t  root[NPRESETS];
    uint8_t  scale[NPRESETS];
    uint8_t  seed_idx;
    uint8_t  quant;
    int8_t   tone;
    uint8_t  vib;
    int8_t   octave;
    uint8_t  key_root;
    uint8_t  press;
    uint8_t  pamt;
    uint8_t  mix_drum;
    uint8_t  mix_bass;
    uint8_t  mix_gtr;
    uint8_t  mix_pad;
    uint8_t  mix_fx;
    uint8_t  drums_muted;
    uint8_t  quality_mode;               /* QUAL_AUTO / FULL / BALANCED / LITE */
    uint8_t  rsv[2];
} settings_t;

static settings_t set;
static uint8_t  set_dirty = 0;
static uint32_t dirty_at = 0;
static uint8_t  backup_held = 0;

#define PR (PRESETS[set.preset])
#define KM (set.m[set.preset])

/* Pages */
enum { PG_MAIN = 0, PG_CLOCK = 1, PG_KEY = 2, PG_MIX = 3, PG_SYS = 4, NPAGES = 5 };
static const char *const PAGE_NAMES[NPAGES]  = { "MAIN", "CLOCK", "KEY", "MIX", "SYS" };
static const char *const QUANT_NAMES[BW_NQ]  = { "NOW", "16TH", "BEAT", "BAR" };
static const char *const PRESS_NAMES[NPRESS] = { "OFF", "FILT", "SWEL", "POWR", "VIB" };
static const char *const QUAL_NAMES[QUAL_NMODES] = { "AUTO", "FULL", "BAL", "LITE" };
static const char *const NOTE_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

/* Scene-specific atmospheric tactical HUD color themes (completely original, zero OFFWORLD reuse) */
typedef struct {
    uint16_t bg;
    uint16_t bar;
    uint16_t box;
    uint16_t grid;
    uint16_t dim;
    uint16_t txt;
    uint16_t pri;        /* primary HUD accent */
    uint16_t sec;        /* secondary HUD accent */
    uint16_t hi;         /* waveform peak / flash accent */
} theme_t;

static const theme_t THEMES[NPRESETS] = {
    /* 01 SAFEHOUSE: Warm Amber + Shelter Teal on deep obsidian-slate */
    {
        RGB(8, 12, 14),  RGB(14, 21, 24), RGB(18, 28, 32), RGB(28, 44, 48),
        RGB(102, 128, 132), RGB(230, 236, 234),
        RGB(245, 178, 64), RGB(72, 206, 192), RGB(255, 226, 140)
    },
    /* 02 NIGHTSTREETS: Electric Cyan + Neon Violet on midnight indigo */
    {
        RGB(8, 10, 20),  RGB(14, 18, 34), RGB(20, 24, 44), RGB(34, 42, 74),
        RGB(110, 124, 162), RGB(228, 238, 250),
        RGB(48, 224, 246), RGB(182, 96, 255), RGB(148, 246, 255)
    },
    /* 03 KILLZONE: Tactical Crimson + Hazard Amber on charred obsidian */
    {
        RGB(14, 8, 10),  RGB(26, 14, 16), RGB(34, 18, 22), RGB(62, 30, 34),
        RGB(146, 108, 112), RGB(244, 232, 232),
        RGB(246, 66, 74), RGB(255, 172, 38), RGB(255, 128, 96)
    },
};

#define TH (THEMES[set.preset])
#define C_OK_GREEN RGB(72, 218, 128)
#define C_WARN_RED RGB(242, 68, 76)

/* Sweetspot detent dwell on MAIN macros */
#define REST 4
typedef struct {
    int16_t raw;
    int8_t  zone;
} knob_t;
static knob_t kn[4];

static const char *const SOLO_NAMES[SOLO_NMODES] = {
    "ALL", "PAD", "BAS", "GTR", "LED", "DRM"
};

static struct {
    uint8_t  page;
    uint8_t  running;
    uint8_t  solo_layer;                 /* SOLO_ALL .. SOLO_DRM (ephemeral isolated layer audition) */
    uint8_t  last_solo;
    uint32_t keys_prev, btns_prev;
    uint32_t sounding;
    uint8_t  kp[NKEYS];
    uint8_t  press_prev[NKEYS];
    uint32_t enc_t[7];
    uint32_t rec_t0, home_t0;
    uint8_t  rec_held, home_held;
    uint8_t  redraw, head_redraw;
    uint32_t ui_at;
    uint32_t anim_tick;                  /* lightweight integer animation frame counter */
    char     msg[2][28];
    uint32_t msg_until;
    uint8_t  save_req, ducking;
    uint32_t duck_t;
    eng_status_t st;
    int8_t   scope[ENG_SCOPE_N];
    uint8_t  peak_hold_l, peak_hold_r;   /* decaying peak-hold HUD indicators */
} ui;

/* ---------------- Small String / Number Helpers ---------------- */

static void s_cpy(char *dst, const char *src, int maxn) {
    int i = 0;
    while (src && src[i] && i < maxn - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void s_cat(char *dst, const char *src, int maxn) {
    int i = 0;
    while (dst[i] && i < maxn - 1) i++;
    int j = 0;
    while (src && src[j] && i < maxn - 1) dst[i++] = src[j++];
    dst[i] = 0;
}

static void s_int(char *dst, int v, int maxn) {
    char tmp[16];
    int n = 0, neg = 0;
    if (v < 0) { neg = 1; v = -v; }
    do { tmp[n++] = (char)('0' + (v % 10)); v /= 10; } while (v && n < 14);
    int i = 0;
    if (neg && i < maxn - 1) dst[i++] = '-';
    while (n > 0 && i < maxn - 1) dst[i++] = tmp[--n];
    dst[i] = 0;
}

static void s_cat_int(char *dst, int v, int maxn) {
    char num[16];
    s_int(num, v, 16);
    s_cat(dst, num, maxn);
}

static void fmt_note(char *dst, int midi, int maxn) {
    int pc = ((midi % 12) + 12) % 12;
    int oct = (midi / 12) - 1;
    s_cpy(dst, NOTE_NAMES[pc], maxn);
    s_cat_int(dst, oct, maxn);
}

static int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

static void toast(const char *a, const char *b) {
    s_cpy(ui.msg[0], a ? a : "", 28);
    s_cpy(ui.msg[1], b ? b : "", 28);
    ui.msg_until = plat_ms() + 1100u;
    ui.redraw = 1;
    if (ann_on()) ann_say(a, b, ANN_NOW);
}

void app_say(const char *a, const char *b) { toast(a, b); }

/* ---------------- Settings & Persistence ---------------- */

static uint32_t seed_from_idx(uint8_t idx) {
    uint32_t x = (uint32_t)idx * 2654435761u;
    return (x ^ 0xB1AC0001u) | 1u;
}

static void settings_defaults(void) {
    set.magic = SET_MAGIC;
    for (int p = 0; p < NPRESETS; p++) {
        for (int k = 0; k < 4; k++) set.m[p][k] = PRESETS[p].m[k];
        set.bpm[p]   = PRESETS[p].bpm_x10;
        set.swing[p] = PRESETS[p].swing_pct;
        set.root[p]  = PRESETS[p].root_midi;
        set.scale[p] = PRESETS[p].scale;
    }
    set.preset       = 0;
    set.seed_idx     = 1;
    set.quant        = BW_Q_BAR;
    set.tone         = 0;
    set.vib          = 0;
    set.octave       = 0;
    set.key_root     = 0;
    set.press        = PRESS_FILTER;
    set.pamt         = 55;
    set.mix_drum     = 100;
    set.mix_bass     = 100;
    set.mix_gtr      = 100;
    set.mix_pad      = 100;
    set.mix_fx       = 100;
    set.drums_muted  = 0;
    set.quality_mode = QUAL_AUTO;
    set.rsv[0] = set.rsv[1] = 0;
}

static int settings_ok(const settings_t *s) {
    if (s->magic != SET_MAGIC) return 0;
    if (s->preset >= NPRESETS) return 0;
    if (s->seed_idx < 1 || s->seed_idx > 99) return 0;
    if (s->quant >= BW_NQ) return 0;
    if (s->tone < -50 || s->tone > 50) return 0;
    if (s->octave < -2 || s->octave > 1) return 0;
    if (s->press >= NPRESS || s->quality_mode >= QUAL_NMODES) return 0;
    for (int p = 0; p < NPRESETS; p++) {
        if (s->bpm[p] < BW_BPM_MIN * 10u || s->bpm[p] > BW_BPM_MAX * 10u) return 0;
        if (s->swing[p] > 100u || s->scale[p] >= BW_NSCALES) return 0;
        if (s->root[p] < 28u || s->root[p] > 52u) return 0;
    }
    return 1;
}

static void settings_load(void) {
    settings_t tmp;
    int got = plat_store_load(OBJ_SETTINGS, &tmp, sizeof(tmp));
    if (got == (int)sizeof(tmp) && settings_ok(&tmp)) {
        set = tmp;
    } else {
        settings_defaults();
    }
    set_dirty = 0;
}

static void settings_save(void) {
    plat_store_save(OBJ_SETTINGS, &set, sizeof(set));
    set_dirty = 0;
}

static void mark_dirty(void) {
    set_dirty = 1;
    dirty_at = plat_ms();
}

/* ---------------- Macro Sweetspots & Engine Sync ---------------- */

static int macro_zone(int k, uint8_t v) {
    const macro_t *mc = &MACROS[k];
    for (int z = 0; z < mc->nzones; z++) {
        int d = (int)v - (int)mc->centre[z];
        if (d >= -4 && d <= 4) return z;
    }
    return -1;
}

static int16_t val_to_raw(int k, uint8_t v) {
    const macro_t *mc = &MACROS[k];
    int16_t r = (int16_t)v;
    for (int z = 0; z < mc->nzones; z++) {
        if (v > mc->centre[z]) r += REST;
        else if (v == mc->centre[z]) { r += REST / 2; break; }
    }
    return r;
}

static uint8_t raw_to_val(int k, int16_t raw, int8_t *zout) {
    const macro_t *mc = &MACROS[k];
    int16_t r = raw;
    if (r < 0) r = 0;
    int16_t rmax = (int16_t)(127 + mc->nzones * REST);
    if (r > rmax) r = rmax;
    int16_t acc = 0;
    for (int z = 0; z < mc->nzones; z++) {
        int16_t z0 = (int16_t)(mc->centre[z] + acc);
        if (r < z0) { *zout = -1; return (uint8_t)(r - acc); }
        if (r <= z0 + REST) { *zout = (int8_t)z; return mc->centre[z]; }
        acc += REST;
    }
    *zout = -1;
    int v = r - acc;
    return (uint8_t)(v > 127 ? 127 : v);
}

static void knobs_from_settings(void) {
    for (int k = 0; k < 4; k++) {
        kn[k].raw = val_to_raw(k, KM[k]);
        kn[k].zone = (int8_t)macro_zone(k, KM[k]);
    }
}

static void sync_engine(void) {
    eng_sound(
        set.preset, KM,
        (float)set.tone * 0.02f,
        (float)set.vib * 0.01f,
        set.press, (float)set.pamt * 0.01f,
        (float)set.mix_drum * 0.01f,
        (float)set.mix_bass * 0.01f,
        (float)set.mix_gtr  * 0.01f,
        (float)set.mix_pad  * 0.01f,
        (float)set.mix_fx   * 0.01f,
        set.drums_muted,
        set.quality_mode,
        ui.solo_layer
    );
    eng_clock_cfg(
        set.bpm[set.preset],
        set.swing[set.preset],
        seed_from_idx(set.seed_idx),
        set.root[set.preset],
        set.scale[set.preset]
    );
}

static void select_preset(int next, int allow_quant) {
    while (next < 0) next += NPRESETS;
    next %= NPRESETS;
    set.preset = (uint8_t)next;
    knobs_from_settings();
    if (ui.running && allow_quant && set.quant != BW_Q_NONE) {
        sync_engine();
        eng_queue_cmd(set.quant, BW_QCMD_PRESET, (int16_t)next);
        toast(PR.name, QUANT_NAMES[set.quant]);
    } else {
        sync_engine();
        toast(PR.name, PR.subtitle);
    }
    mark_dirty();
    ui.head_redraw = ui.redraw = 1;
}

/* ---------------- Controls & Input ---------------- */

static int enc_accel(int idx, int32_t d, uint32_t now) {
    uint32_t dt = now - ui.enc_t[idx];
    ui.enc_t[idx] = now;
    int mul = (dt < 35u) ? 4 : (dt < 80u) ? 2 : 1;
    return (int)d * mul;
}

static void knob_turn(int k, int32_t d, uint32_t now) {
    if (!d) return;
    if (ui.page == PG_MAIN) {
        int step = enc_accel(k, d, now);
        int16_t rmax = (int16_t)(127 + MACROS[k].nzones * REST);
        kn[k].raw = (int16_t)clamp_i((int)kn[k].raw + step, 0, rmax);
        int8_t oldz = kn[k].zone;
        uint8_t v = raw_to_val(k, kn[k].raw, &kn[k].zone);
        KM[k] = v;
        if (kn[k].zone >= 0 && kn[k].zone != oldz) {
            toast(MACROS[k].name, MACROS[k].zone[kn[k].zone]);
        }
    } else if (ui.page == PG_CLOCK) {
        if (k == 0) {
            int bpm = (int)(set.bpm[set.preset] / 10u) + enc_accel(k, d, now);
            set.bpm[set.preset] = (uint16_t)(clamp_i(bpm, BW_BPM_MIN, BW_BPM_MAX) * 10);
        } else if (k == 1) {
            set.swing[set.preset] = (uint8_t)clamp_i((int)set.swing[set.preset] + (int)d * 2, 0, 100);
        } else if (k == 2) {
            set.seed_idx = (uint8_t)clamp_i((int)set.seed_idx + (int)d, 1, 99);
        } else {
            set.quant = (uint8_t)clamp_i((int)set.quant + (d > 0 ? 1 : -1), 0, BW_NQ - 1);
        }
    } else if (ui.page == PG_KEY) {
        if (k == 0) {
            set.root[set.preset] = (uint8_t)clamp_i((int)set.root[set.preset] + (int)d, 28, 52);
        } else if (k == 1) {
            set.scale[set.preset] = (uint8_t)clamp_i((int)set.scale[set.preset] + (d > 0 ? 1 : -1), 0, BW_NSCALES - 1);
        } else if (k == 2) {
            set.key_root = (uint8_t)(d > 0 ? 1 : 0);
        } else {
            set.press = (uint8_t)clamp_i((int)set.press + (d > 0 ? 1 : -1), 0, NPRESS - 1);
        }
    } else if (ui.page == PG_MIX) {
        int step = enc_accel(k, d, now) * 2;
        if (k == 0)      set.mix_drum = (uint8_t)clamp_i((int)set.mix_drum + step, 0, 127);
        else if (k == 1) set.mix_bass = (uint8_t)clamp_i((int)set.mix_bass + step, 0, 127);
        else if (k == 2) set.mix_gtr  = (uint8_t)clamp_i((int)set.mix_gtr  + step, 0, 127);
        else             set.mix_pad  = (uint8_t)clamp_i((int)set.mix_pad  + step, 0, 127);
    } else if (ui.page == PG_SYS) {
        if (k == 0)      set.quality_mode = (uint8_t)clamp_i((int)set.quality_mode + (d > 0 ? 1 : -1), 0, QUAL_NMODES - 1);
        else if (k == 1) set.mix_fx = (uint8_t)clamp_i((int)set.mix_fx + enc_accel(k, d, now) * 2, 0, 127);
        else if (k == 2) set.vib    = (uint8_t)clamp_i((int)set.vib + enc_accel(k, d, now) * 2, 0, 100);
        else             set.pamt   = (uint8_t)clamp_i((int)set.pamt + enc_accel(k, d, now) * 2, 0, 100);
    }
    sync_engine();
    mark_dirty();
    ui.redraw = ui.head_redraw = 1;
}

static void toggle_transport(void) {
    ui.running = !ui.running;
    eng_transport(ui.running);
    toast(ui.running ? "PLAY" : "STOP", PR.name);
    ui.head_redraw = ui.redraw = 1;
}

static void input(void) {
    uint32_t now = plat_ms();
    uint32_t keys = plat_keys();
    uint32_t btns = plat_buttons();
    uint32_t k_down = keys & ~ui.keys_prev;
    uint32_t k_up   = ~keys & ui.keys_prev;
    uint32_t b_down = btns & ~ui.btns_prev;
    uint32_t b_up   = ~btns & ui.btns_prev;

    /* Manual 27-key keyboard (preserved during generative playback) */
    for (uint32_t k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if (k_down & bit) {
            int midi = 53 + (int)k + (int)set.octave * 12;
            midi = clamp_i(midi, 24, 108);
            int v = touch_vel((int)k);
            float vf = v > 0 ? fm_clampf((float)v * (1.0f / 127.0f), 0.15f, 1.0f) : 0.80f;
            ui.kp[k] = (uint8_t)midi;
            ui.sounding |= bit;
            eng_note_on((int)k, (float)midi, vf);
            if (set.key_root && k < 12u) {
                int r = (midi % 12) + 36;
                if (r > 48) r -= 12;
                set.root[set.preset] = (uint8_t)clamp_i(r, 28, 52);
                sync_engine();
            }
            ui.redraw = 1;
        } else if (k_up & bit) {
            ui.sounding &= ~bit;
            ui.press_prev[k] = 0;
            eng_note_off((int)k);
            ui.redraw = 1;
        } else if ((keys & bit) && k < 20u) {
            int pr = touch_pressure((int)k);
            if (pr < 0) pr = 0;
            if (pr > 127) pr = 127;
            int diff = pr - (int)ui.press_prev[k];
            if (diff >= 3 || diff <= -3 || (pr == 0 && ui.press_prev[k] != 0)) {
                ui.press_prev[k] = (uint8_t)pr;
                eng_press((int)k, (float)pr * (1.0f / 127.0f));
            }
        }
    }

    if (b_down & (1u << B_PLAY)) toggle_transport();
    if (b_down & (1u << B_ARP)) {
        set.drums_muted = !set.drums_muted;
        sync_engine();
        mark_dirty();
        toast("PERCUSSION", set.drums_muted ? "MUTED" : "ACTIVE");
        ui.head_redraw = ui.redraw = 1;
    }
    /* Isolated Layer Audition: ENV cycles ALL -> PAD -> BAS -> GTR -> LED -> DRM -> ALL;
     * LFO instantly toggles back to ALL (full mix) or restores last auditioned layer! */
    if (b_down & (1u << B_ENV)) {
        ui.solo_layer = (uint8_t)((ui.solo_layer + 1u) % SOLO_NMODES);
        if (ui.solo_layer != SOLO_ALL) ui.last_solo = ui.solo_layer;
        sync_engine();
        toast("AUDITION", ui.solo_layer == SOLO_ALL ? "FULL MIX" : SOLO_NAMES[ui.solo_layer]);
        ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & (1u << B_LFO)) {
        if (ui.solo_layer != SOLO_ALL) {
            ui.solo_layer = SOLO_ALL;
        } else {
            ui.solo_layer = (ui.last_solo >= SOLO_PAD && ui.last_solo < SOLO_NMODES) ? ui.last_solo : SOLO_PAD;
        }
        sync_engine();
        toast("AUDITION", ui.solo_layer == SOLO_ALL ? "FULL MIX" : SOLO_NAMES[ui.solo_layer]);
        ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & (1u << B_OCTDN)) {
        set.octave = (int8_t)clamp_i((int)set.octave - 1, -2, 1);
        toast("OCTAVE", set.octave == -2 ? "-2" : set.octave == -1 ? "-1" : set.octave == 0 ? "0" : "+1");
        mark_dirty(); ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & (1u << B_OCTUP)) {
        set.octave = (int8_t)clamp_i((int)set.octave + 1, -2, 1);
        toast("OCTAVE", set.octave == -2 ? "-2" : set.octave == -1 ? "-1" : set.octave == 0 ? "0" : "+1");
        mark_dirty(); ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & ((1u << B_SEQ) | (1u << B_EDIT))) {
        ui.page = (ui.page == PG_CLOCK) ? PG_MAIN : PG_CLOCK;
        toast("PAGE", PAGE_NAMES[ui.page]); ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_SEL)) {
        ui.page = (ui.page == PG_KEY) ? PG_MAIN : PG_KEY;
        toast("PAGE", PAGE_NAMES[ui.page]); ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_FX)) {
        ui.page = (ui.page == PG_MIX) ? PG_MAIN : PG_MIX;
        toast("PAGE", PAGE_NAMES[ui.page]); ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_GLO)) {
        ui.page = (ui.page == PG_SYS) ? PG_MAIN : PG_SYS;
        toast("PAGE", PAGE_NAMES[ui.page]); ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_SAVE)) {
        ui.save_req = 1;
        toast("SAVE", "SAVING...");
    }
    if (b_down & (1u << B_HOME)) {
        ui.home_t0 = now; ui.home_held = 0; ui.page = PG_MAIN;
        ui.redraw = ui.head_redraw = 1;
    }
    if ((btns & (1u << B_HOME)) && !ui.home_held && (now - ui.home_t0 >= 1000u)) {
        ui.home_held = 1;
        for (int k = 0; k < 4; k++) KM[k] = PR.m[k];
        knobs_from_settings(); sync_engine(); mark_dirty();
        toast(PR.name, "MACROS RESET");
    }
    if (b_down & (1u << B_REC)) { ui.rec_t0 = now; ui.rec_held = 0; }
    if ((btns & (1u << B_REC)) && !ui.rec_held && (now - ui.rec_t0 >= 1000u)) {
        ui.rec_held = 1; eng_all_off(); ui.sounding = 0;
        toast("ALL NOTES", "OFF");
    }
    if ((b_up & (1u << B_REC)) && !ui.rec_held) {
        eng_trigger_fill();
        toast("FILL", "QUEUED");
    }

    int32_t d;
    if ((d = plat_enc(EN_K1)) != 0) knob_turn(0, d, now);
    if ((d = plat_enc(EN_K2)) != 0) knob_turn(1, d, now);
    if ((d = plat_enc(EN_K3)) != 0) knob_turn(2, d, now);
    if ((d = plat_enc(EN_K4)) != 0) knob_turn(3, d, now);
    if ((d = plat_enc(EN_PRESET)) != 0) select_preset((int)set.preset + (d > 0 ? 1 : -1), 1);
    if ((d = plat_enc(EN_SELECT)) != 0) {
        int bpm = (int)(set.bpm[set.preset] / 10u) + enc_accel(4, d, now);
        set.bpm[set.preset] = (uint16_t)(clamp_i(bpm, BW_BPM_MIN, BW_BPM_MAX) * 10);
        sync_engine(); mark_dirty();
        char btxt[16]; s_int(btxt, set.bpm[set.preset] / 10u, 16);
        toast("BPM", btxt); ui.head_redraw = ui.redraw = 1;
    }
    if ((d = plat_enc(EN_ALGO)) != 0) {
        set.tone = (int8_t)clamp_i((int)set.tone + enc_accel(5, d, now) * 2, -50, 50);
        sync_engine(); mark_dirty();
        char ttxt[16]; s_int(ttxt, set.tone, 16);
        toast("TONE", ttxt); ui.redraw = 1;
    }

    ui.keys_prev = keys;
    ui.btns_prev = btns;
}

static void lights(void) {
    uint32_t b = 0, bm = 0, bd = 0, k = ui.sounding, km = 0;
    if (ui.running) {
        if (ui.st.beat == 0 && (ui.st.step16 & 3u) == 0u) b |= (1u << B_PLAY);
        else bm |= (1u << B_PLAY);
    } else {
        bd |= (1u << B_PLAY);
    }
    if (!set.drums_muted)        bm |= (1u << B_ARP);
    if (ui.solo_layer != SOLO_ALL) b |= (1u << B_ENV);
    if (ui.page == PG_CLOCK)     b |= (1u << B_SEQ);
    if (ui.page == PG_KEY)       b |= (1u << B_SEL);
    if (ui.page == PG_MIX)       b |= (1u << B_FX);
    if (ui.page == PG_SYS)       b |= (1u << B_GLO);
    if (ui.st.in_fill)           b |= (1u << B_REC);
    bd |= (1u << B_HOME) | (1u << B_SAVE) | (1u << B_SEQ) | (1u << B_SEL) | (1u << B_FX) |
          (1u << B_GLO) | (1u << B_ARP) | (1u << B_ENV) | (1u << B_LFO) |
          (1u << B_REC) | (1u << B_OCTDN) | (1u << B_OCTUP);
    plat_lights(b, k, bd & ~b & ~bm, 0u, 2);
    plat_lights_mid(bm, km);
}

/* ---------------- MIDI CC Mapping (CC 20..39) ---------------- */

static void cc_in(uint32_t cc, uint32_t val) {
    if (cc >= 20u && cc <= 23u) {
        KM[cc - 20u] = (uint8_t)val;
        knobs_from_settings(); sync_engine(); mark_dirty(); ui.redraw = 1;
    } else if (cc == 24u) {
        set.bpm[set.preset] = (uint16_t)((BW_BPM_MIN + (val * (BW_BPM_MAX - BW_BPM_MIN) + 63u) / 127u) * 10u);
        sync_engine(); ui.head_redraw = ui.redraw = 1;
    } else if (cc == 25u) {
        set.swing[set.preset] = (uint8_t)((val * 100u + 63u) / 127u);
        sync_engine(); ui.redraw = 1;
    } else if (cc == 26u) {
        set.seed_idx = (uint8_t)(1u + (val * 98u + 63u) / 127u);
        sync_engine(); ui.redraw = 1;
    } else if (cc == 27u) {
        set.quant = (uint8_t)((val * (BW_NQ - 1u) + 63u) / 127u);
        ui.redraw = 1;
    } else if (cc == 28u) {
        set.root[set.preset] = (uint8_t)(28u + (val * 24u + 63u) / 127u);
        sync_engine(); ui.redraw = 1;
    } else if (cc == 29u) {
        set.scale[set.preset] = (uint8_t)((val * (BW_NSCALES - 1u) + 63u) / 127u);
        sync_engine(); ui.redraw = 1;
    } else if (cc == 30u) {
        set.drums_muted = (uint8_t)(val >= 64u ? 1u : 0u);
        sync_engine(); ui.head_redraw = ui.redraw = 1;
    } else if (cc == 31u) {
        ui.solo_layer = (uint8_t)((val * (SOLO_NMODES - 1u) + 63u) / 127u);
        sync_engine(); ui.head_redraw = ui.redraw = 1;
    } else if (cc >= 32u && cc <= 36u) {
        uint8_t v = (uint8_t)val;
        if (cc == 32u) set.mix_drum = v;
        else if (cc == 33u) set.mix_bass = v;
        else if (cc == 34u) set.mix_gtr  = v;
        else if (cc == 35u) set.mix_pad  = v;
        else                set.mix_fx   = v;
        sync_engine(); ui.redraw = 1;
    }
}

/* ---------------- Original Animated Cyberpunk Tactical HUD ---------------- */

static void draw_head(void) {
    cv_begin(240, 24, TH.bar);
    cv_text(6, 5, &FONT_B, "BLACKWIRE", TH.pri);

    /* RUN / STP / FREEZE chip */
    if (ui.st.rv_freeze) {
        cv_rect(94, 4, 38, 15, TH.sec);
        cv_text(97, 6, &FONT_XS, "FRZ", TH.bg);
    } else {
        cv_rect(94, 4, 34, 15, ui.running ? C_OK_GREEN : TH.box);
        cv_text(98, 6, &FONT_XS, ui.running ? "RUN" : "STP", ui.running ? TH.bg : TH.dim);
    }

    char buf[24];
    s_int(buf, (int)(ui.st.bpm_x10 / 10u), 24);
    cv_text(134, 6, &FONT_XS, buf, TH.txt);

    s_cpy(buf, "B", 24);
    s_cat_int(buf, (int)((ui.st.bar % 99u) + 1u), 24);
    s_cat(buf, ".", 24);
    s_cat_int(buf, (int)(ui.st.beat + 1u), 24);
    cv_text(162, 6, &FONT_XS, buf, TH.sec);

    int cpu = (int)plat_cpu_pct();
    s_int(buf, cpu, 24);
    s_cat(buf, "%", 24);
    uint16_t cc = ui.st.degrade >= 2 ? C_WARN_RED : ui.st.degrade == 1 ? TH.pri : TH.dim;
    cv_text(204, 6, &FONT_XS, buf, cc);

    cv_line(0, 23, 239, 23, TH.grid);
    cv_blit(0, 0);
}

/* Animated tactical viewport (240x120): live 64-pt oscilloscope, scene-specific cyberpunk HUD treatment,
 * 3-layer step timeline (DRM / GTR / BAS), and live 5-layer activity indicators. */
static void draw_hud(void) {
    cv_begin(240, 120, TH.bg);

    /* Row 1: Preset badge, title, section & call/response tag */
    char idx[8];
    s_cpy(idx, "0", 8);
    s_cat_int(idx, (int)set.preset + 1, 8);
    cv_rect(6, 4, 20, 14, TH.pri);
    cv_text(9, 5, &FONT_XS, idx, TH.bg);
    cv_text(30, 3, &FONT_B, PR.name, TH.txt);

    const char *sec_name = BW_SECTION_NAMES[ui.st.section & 3u];
    int sw = text_w(&FONT_XS, sec_name);
    cv_rect(230 - sw, 4, sw + 6, 13, TH.box);
    cv_text(233 - sw, 5, &FONT_XS, sec_name, ui.st.in_fill ? C_WARN_RED : TH.sec);

    /* Signal Oscilloscope & Scene-Specific Tactical Frame (x=6..233, y=22..76, 228x54) */
    int fx = 6, fy = 22, fw = 228, fh = 54, cy = fy + fh / 2;
    cv_rect(fx, fy, fw, fh, TH.bar);

    /* Tactical grid & scene-specific animated backdrop */
    cv_line(fx + 1, cy, fx + fw - 2, cy, TH.grid);
    for (int gx = fx + 38; gx < fx + fw - 4; gx += 38) {
        cv_line(gx, fy + 2, gx, fy + fh - 3, TH.grid);
    }

    if (set.preset == 0) {
        /* SAFEHOUSE: Calm breathing shelter horizon + sweeping amber scanline + floating harmonic beacons */
        int scan_x = fx + 2 + (int)((ui.anim_tick * 3u) % (uint32_t)(fw - 4));
        cv_line(scan_x, fy + 2, scan_x, fy + fh - 3, TH.box);
        int breath = (int)(ui.st.lvl_pad * 16.0f);
        cv_line(fx + 6, cy - 10 - breath / 2, fx + 24, cy - 10 - breath / 2, TH.sec);
        cv_line(fx + fw - 24, cy + 10 + breath / 2, fx + fw - 6, cy + 10 + breath / 2, TH.sec);
    } else if (set.preset == 1) {
        /* NIGHTSTREETS: Nocturnal cyberdeck vertical frequency pillars + sweeping cyan phase beam */
        int beam = fx + 2 + (int)(((uint32_t)ui.st.step16 * (uint32_t)(fw - 4)) / 16u);
        cv_line(beam, fy + 2, beam, fy + fh - 3, TH.sec);
        int h_b = (int)(ui.st.lvl_bass * 20.0f);
        int h_g = (int)(ui.st.lvl_gtr  * 22.0f);
        int h_p = (int)(ui.st.lvl_pad  * 18.0f);
        if (h_b > 1) cv_rect(fx + 8,  fy + fh - 3 - h_b, 4, h_b, TH.sec);
        if (h_g > 1) cv_rect(fx + 14, fy + fh - 3 - h_g, 4, h_g, TH.pri);
        if (h_p > 1) cv_rect(fx + 20, fy + fh - 3 - h_p, 4, h_p, TH.hi);
    } else {
        /* KILLZONE: Aggressive crimson threat brackets + kick-reactive peak sidebars */
        int kh = (int)(ui.st.lvl_drum * 48.0f);
        if (kh > 48) kh = 48;
        if (kh > (int)ui.peak_hold_l) ui.peak_hold_l = (uint8_t)kh;
        else if (ui.peak_hold_l > 1) ui.peak_hold_l -= 2;
        int gh = (int)(ui.st.lvl_gtr * 48.0f);
        if (gh > 48) gh = 48;
        if (gh > (int)ui.peak_hold_r) ui.peak_hold_r = (uint8_t)gh;
        else if (ui.peak_hold_r > 1) ui.peak_hold_r -= 2;
        if (kh > 1) cv_rect(fx + 3, fy + fh - 3 - kh, 4, kh, TH.pri);
        if (gh > 1) cv_rect(fx + fw - 7, fy + fh - 3 - gh, 4, gh, TH.sec);
        cv_rect(fx + 3, fy + fh - 3 - ui.peak_hold_l, 4, 2, TH.hi);
        cv_rect(fx + fw - 7, fy + fh - 3 - ui.peak_hold_r, 4, 2, TH.hi);
    }

    /* Corner tactical brackets (original HUD framing) */
    uint16_t bcol = (set.preset == 2 && ui.st.lvl_drum > 0.65f) ? TH.hi : TH.pri;
    cv_line(fx, fy, fx + 9, fy, bcol); cv_line(fx, fy, fx, fy + 7, bcol);
    cv_line(fx + fw - 10, fy, fx + fw - 1, fy, bcol); cv_line(fx + fw - 1, fy, fx + fw - 1, fy + 7, bcol);
    cv_line(fx, fy + fh - 1, fx + 9, fy + fh - 1, bcol); cv_line(fx, fy + fh - 8, fx, fy + fh - 1, bcol);
    cv_line(fx + fw - 10, fy + fh - 1, fx + fw - 1, fy + fh - 1, bcol); cv_line(fx + fw - 1, fy + fh - 8, fx + fw - 1, fy + fh - 1, bcol);

    /* Live 64-point audio waveform oscilloscope */
    int prev_x = fx + 10;
    int prev_y = cy - ((int)ui.scope[0] * 22) / 127;
    uint16_t wcol = (ui.st.lvl_master > 0.62f) ? TH.hi : TH.pri;
    for (uint32_t i = 1; i < ENG_SCOPE_N; i++) {
        int x = fx + 10 + (int)((i * (uint32_t)(fw - 20)) / (ENG_SCOPE_N - 1u));
        int y = cy - ((int)ui.scope[i] * 22) / 127;
        y = clamp_i(y, fy + 3, fy + fh - 4);
        cv_line(prev_x, prev_y, x, y, wcol);
        /* Subtle bright center spark on peaks */
        if (y < cy - 11 || y > cy + 11) cv_pset(x, y, TH.hi);
        prev_x = x;
        prev_y = y;
    }

    /* Micro HUD overlay inside oscilloscope: key/scale, live chord symbol, and CALL/RESP/FILL */
    char key_s[24], rnote[8];
    fmt_note(rnote, set.root[set.preset], 8);
    s_cpy(key_s, rnote, 24);
    s_cat(key_s, " ", 24);
    s_cat(key_s, BW_SCALE_NAMES[set.scale[set.preset]], 24);
    cv_text(fx + 10, fy + 3, &FONT_XS, key_s, TH.dim);

    if (ui.st.chord_symbol[0]) {
        int cw = text_w(&FONT_XS, ui.st.chord_symbol);
        cv_text(fx + (fw - cw) / 2 + 12, fy + 3, &FONT_XS, ui.st.chord_symbol, TH.txt);
    }

    const char *cr = ui.st.in_fill ? "FILL" : (ui.st.call_phase ? "RESP" : "CALL");
    cv_text(fx + fw - 10 - text_w(&FONT_XS, cr), fy + 3, &FONT_XS, cr, ui.st.call_phase ? TH.sec : TH.pri);

    /* 16-Step 3-Layer Matrix (Top: Drums, Mid: Guitar, Bot: Bass) y=80..98 */
    for (int s = 0; s < 16; s++) {
        int sx = 6 + s * 14 + (s / 4) * 2;
        uint16_t bit = (uint16_t)(1u << s);
        int cur = ui.running && (ui.st.step16 == (uint8_t)s);
        uint16_t c_drm = cur ? TH.hi  : ((ui.st.step_drum_mask & bit) ? TH.pri : TH.box);
        uint16_t c_gtr = cur ? TH.txt : ((ui.st.step_gtr_mask  & bit) ? TH.sec : TH.box);
        uint16_t c_bas = cur ? TH.pri : ((ui.st.step_bass_mask & bit) ? TH.txt : TH.box);
        if (set.drums_muted && !cur) c_drm = TH.bar;
        cv_rect(sx, 80, 11, 5, c_drm);
        cv_rect(sx, 86, 11, 5, c_gtr);
        cv_rect(sx, 92, 11, 4, c_bas);
    }

    /* 5 Live Layer Telemetry Badges (DRM / BAS / GTR / PAD / LED) y=100..115 with Solo Audition highlight */
    const char *lbls[5] = { "DRM", "BAS", "GTR", "PAD", "LED" };
    const uint8_t solo_map[5] = { SOLO_DRM, SOLO_BAS, SOLO_GTR, SOLO_PAD, SOLO_LED };
    float lvls[5] = {
        set.drums_muted ? 0.0f : ui.st.lvl_drum,
        ui.st.lvl_bass,
        ui.st.lvl_gtr,
        ui.st.lvl_pad,
        ui.st.lvl_lead
    };
    for (int i = 0; i < 5; i++) {
        int bx = 6 + i * 46;
        int is_soloed = (ui.solo_layer != SOLO_ALL && ui.solo_layer == solo_map[i]);
        int solo_muted = (ui.solo_layer != SOLO_ALL && !is_soloed);
        int muted = (i == 0 && set.drums_muted) || solo_muted;
        int active = !muted && (lvls[i] > 0.05f);
        uint16_t bg_c = is_soloed ? TH.grid : (muted ? TH.bar : TH.box);
        cv_rect(bx, 100, 42, 16, bg_c);
        int mw = muted ? 0 : (int)(fm_clampf(lvls[i], 0.0f, 1.0f) * 38.0f);
        if (mw > 0) cv_rect(bx + 2, 113, mw, 2, (i == 2 || i == 4) ? TH.sec : TH.pri);
        uint16_t tc = (i == 0 && set.drums_muted) ? C_WARN_RED
                    : is_soloed ? TH.hi
                    : muted ? TH.grid
                    : (active ? TH.txt : TH.dim);
        cv_text(bx + 12, 101, &FONT_XS, (i == 0 && set.drums_muted) ? "D-X" : lbls[i], tc);
    }

    cv_line(0, 119, 239, 119, TH.grid);
    cv_blit(0, 24);
}

static void draw_macro_box(int idx, const char *lbl, const char *val_s, int frac_127, int hot) {
    int x = 4 + idx * 59;
    cv_rect(x, 22, 56, 44, TH.box);
    cv_text(x + 4, 25, &FONT_XS, lbl, hot ? TH.pri : TH.dim);
    cv_text(x + 4, 40, &FONT_XS, val_s, TH.txt);
    cv_rect(x + 4, 56, 48, 6, TH.bg);
    int fw = (clamp_i(frac_127, 0, 127) * 46) / 127;
    if (fw > 0) cv_rect(x + 5, 57, fw, 4, hot ? TH.pri : TH.sec);
}

static void draw_panel(void) {
    cv_begin(240, 96, TH.bg);

    if (ui.msg_until && plat_ms() < ui.msg_until) {
        cv_rect(4, 2, 232, 16, TH.bar);
        cv_text(8, 4, &FONT_XS, ui.msg[0], TH.pri);
        if (ui.msg[1][0]) cv_text(108, 4, &FONT_XS, ui.msg[1], TH.sec);
    } else {
        char st_line[32];
        s_cpy(st_line, ui.page == PG_MAIN ? "MACROS" : PAGE_NAMES[ui.page], 32);
        if (ui.solo_layer != SOLO_ALL) {
            s_cat(st_line, " [SOLO:", 32);
            s_cat(st_line, SOLO_NAMES[ui.solo_layer], 32);
            s_cat(st_line, "]", 32);
        } else if (set.drums_muted) {
            s_cat(st_line, "  [NO DRM]", 32);
        } else if (set.quality_mode != QUAL_AUTO) {
            s_cat(st_line, "  Q:", 32);
            s_cat(st_line, QUAL_NAMES[set.quality_mode], 32);
        }
        cv_text(6, 4, &FONT_XS, st_line, ui.solo_layer != SOLO_ALL ? TH.hi : TH.dim);
        if (set_dirty) cv_text(196, 4, &FONT_XS, "*MOD", TH.pri);
    }

    for (int k = 0; k < 4; k++) {
        char vs[16];
        const char *lbl = "";
        int frac = 0, hot = 0;
        if (ui.page == PG_MAIN) {
            lbl = MACROS[k].short_name;
            int z = kn[k].zone;
            if (z >= 0) { s_cpy(vs, MACROS[k].zone[z], 16); hot = 1; }
            else s_int(vs, KM[k], 16);
            frac = KM[k];
        } else if (ui.page == PG_CLOCK) {
            if (k == 0)      { lbl = "BPM"; s_int(vs, set.bpm[set.preset] / 10u, 16); frac = ((set.bpm[set.preset] / 10u - BW_BPM_MIN) * 127) / (BW_BPM_MAX - BW_BPM_MIN); }
            else if (k == 1) { lbl = "SWG"; s_int(vs, set.swing[set.preset], 16); frac = (set.swing[set.preset] * 127) / 100; }
            else if (k == 2) { lbl = "SED"; s_int(vs, set.seed_idx, 16); frac = (set.seed_idx * 127) / 99; }
            else             { lbl = "QNT"; s_cpy(vs, QUANT_NAMES[set.quant], 16); frac = (set.quant * 127) / (BW_NQ - 1); }
        } else if (ui.page == PG_KEY) {
            if (k == 0)      { lbl = "ROT"; fmt_note(vs, set.root[set.preset], 16); frac = ((set.root[set.preset] - 28) * 127) / 24; }
            else if (k == 1) { lbl = "SCL"; s_cpy(vs, BW_SCALE_NAMES[set.scale[set.preset]], 16); frac = (set.scale[set.preset] * 127) / (BW_NSCALES - 1); }
            else if (k == 2) { lbl = "K>R"; s_cpy(vs, set.key_root ? "ON" : "OFF", 16); frac = set.key_root ? 127 : 0; hot = set.key_root; }
            else             { lbl = "PRS"; s_cpy(vs, PRESS_NAMES[set.press], 16); frac = (set.press * 127) / (NPRESS - 1); }
        } else if (ui.page == PG_MIX) {
            if (k == 0)      { lbl = "DRM"; s_int(vs, set.mix_drum, 16); frac = set.mix_drum; }
            else if (k == 1) { lbl = "BAS"; s_int(vs, set.mix_bass, 16); frac = set.mix_bass; }
            else if (k == 2) { lbl = "GTR"; s_int(vs, set.mix_gtr,  16); frac = set.mix_gtr;  }
            else             { lbl = "PAD"; s_int(vs, set.mix_pad,  16); frac = set.mix_pad;  }
        } else {
            if (k == 0)      { lbl = "QUL"; s_cpy(vs, QUAL_NAMES[set.quality_mode], 16); frac = (set.quality_mode * 127) / (QUAL_NMODES - 1); hot = 1; }
            else if (k == 1) { lbl = "FX";  s_int(vs, set.mix_fx, 16); frac = set.mix_fx; }
            else if (k == 2) { lbl = "VIB"; s_int(vs, set.vib,    16); frac = (set.vib * 127) / 100; }
            else             { lbl = "AMT"; s_int(vs, set.pamt,   16); frac = (set.pamt * 127) / 100; }
        }
        draw_macro_box(k, lbl, vs, frac, hot);
    }

    /* Compact 27-key live manual keyboard strip */
    for (int k = 0; k < NKEYS; k++) {
        int kx = 5 + k * 8 + (k >= 12 ? 4 : 0);
        int held = (ui.sounding >> k) & 1u;
        int pc = (53 + k) % 12;
        int is_blk = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);
        uint16_t kc = held ? TH.pri : (is_blk ? TH.bar : TH.grid);
        cv_rect(kx, is_blk ? 72 : 76, 6, is_blk ? 14 : 16, kc);
    }

    cv_blit(0, 144);
}

/* ---------------- Platform Contract ---------------- */

void app_init(void) {
    eng_init();
    plat_cpu2_set(1);
    ui.solo_layer = SOLO_ALL;
    ui.last_solo = SOLO_PAD;
    settings_load();
    knobs_from_settings();
    sync_engine();
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12) {
    eng_render(lr, n, (float)master_q12 * (1.0f / 4096.0f) * 8300000.0f);
}

void app_panic(void) {
    eng_panic();
    ui.running = 0;
    ui.sounding = 0;
    ui.head_redraw = ui.redraw = 1;
}

void app_overload(void) { eng_shed(); }

void app_splash(void) {
    lcd_fill(0, 0, 240, 240, THEMES[0].bg);
    cv_begin(240, 88, THEMES[0].bg);
    cv_line(20, 8, 220, 8, THEMES[0].pri);
    cv_text(22, 18, &FONT_L, "BLACKWIRE", THEMES[0].pri);
    cv_text(22, 58, &FONT_XS, "PHASE 2.1  COHERENCE", THEMES[0].sec);
    cv_line(20, 78, 220, 78, THEMES[0].grid);
    cv_blit(0, 76);
}

void app_ui_init(void) {
    touch_on(1);
    lcd_fill(0, 0, 240, 240, TH.bg);
    ui.page = PG_MAIN;
    ui.running = 0;
    ui.solo_layer = SOLO_ALL;
    ui.last_solo = SOLO_PAD;
    ui.sounding = 0;
    ui.keys_prev = ui.btns_prev = 0;
    ui.save_req = ui.ducking = 0;
    ui.anim_tick = 0;
    ui.peak_hold_l = ui.peak_hold_r = 0;
    ui.redraw = ui.head_redraw = 1;
    ui.ui_at = plat_ms();
    eng_get_status(&ui.st);
    eng_get_scope(ui.scope);
}

void app_redraw(void) { ui.redraw = ui.head_redraw = 1; }
void app_input_only(void) { input(); }

void app_frame(void) {
    uint32_t now = plat_ms(), pkt;
    int port;
    input();
    eng_get_status(&ui.st);
    ui.running = ui.st.running;
    lights();

    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        int id = 300 + (int)d1;
        (void)port;
        if ((st & 0xF0u) == 0x90u && d2) eng_note_on(id, (float)d1, (float)d2 * (1.0f / 127.0f));
        else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u) eng_note_off(id);
        else if ((st & 0xF0u) == 0xA0u) eng_press(id, (float)d2 * (1.0f / 127.0f));
        else if ((st & 0xF0u) == 0xB0u && (d1 == 120u || d1 == 123u)) eng_all_off();
        else if ((st & 0xF0u) == 0xB0u) cc_in(d1, d2);
        else if ((st & 0xF0u) == 0xC0u) select_preset((int)(d1 % NPRESETS), 1);
    }

    if (ann_on() && ann_where()) {
        char t[48];
        s_cpy(t, "BLACKWIRE. ", 48);
        s_cat(t, PR.name, 48);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(now);

    int want_save = ui.save_req || (!backup_held && set_dirty && !ui.running &&
                                    (now - dirty_at > 3000u) && eng_voices() == 0);
    if (want_save && !backup_held) {
        if (!ui.ducking) {
            eng_duck(1); ui.ducking = 1; ui.duck_t = now;
        } else if (eng_ducked() || (now - ui.duck_t > 250u)) {
            settings_save();
            eng_duck(0); ui.ducking = 0;
            if (ui.save_req) { ui.save_req = 0; toast("SAVED", PR.name); }
        }
    } else if (ui.ducking) {
        eng_duck(0); ui.ducking = 0;
    }

    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }

    /* Lightweight animated HUD at ~22 fps (45 ms): purely integer drawing, never drives musical clock */
    if (now - ui.ui_at >= 45u) {
        ui.ui_at = now;
        ui.anim_tick++;
        eng_get_scope(ui.scope);
        draw_hud();
        if ((ui.anim_tick & 3u) == 0u) ui.head_redraw = 1;
    }
    if (ui.head_redraw) {
        ui.head_redraw = 0;
        draw_head();
    }
    if (ui.redraw) {
        ui.redraw = 0;
        draw_panel();
    }
}

/* ---------------- USB Backup Hooks ---------------- */

int  app_backup_playing(void) { return ui.running || ui.sounding != 0 || eng_voices() > 0; }
void app_backup_flush(void)   { if (set_dirty) settings_save(); }
void app_backup_hold(int on)  { backup_held = (uint8_t)(on ? 1u : 0u); }
void app_backup_restored(void) {
    settings_load(); knobs_from_settings(); sync_engine();
    ui.redraw = ui.head_redraw = 1;
}

/* ---------------- Host Simulator Test Inspection Hooks ---------------- */

#ifdef PLAT_HOST
int app_expect(const char *what, int *got) {
    eng_status_t st;
    eng_get_status(&st);
    if (!strncmp(what, "km", 2) && what[2] >= '0' && what[2] <= '3') *got = KM[what[2] - '0'];
    else if (!strcmp(what, "preset"))       *got = set.preset;
    else if (!strcmp(what, "running"))      *got = st.running;
    else if (!strcmp(what, "drums_muted"))  *got = st.drums_muted;
    else if (!strcmp(what, "solo_layer"))   *got = st.solo_layer;
    else if (!strcmp(what, "quality"))      *got = st.quality_mode;
    else if (!strcmp(what, "bpm"))          *got = (int)(st.bpm_x10 / 10u);
    else if (!strcmp(what, "swing"))        *got = st.swing_pct;
    else if (!strcmp(what, "bar"))          *got = (int)st.bar;
    else if (!strcmp(what, "beat"))         *got = st.beat;
    else if (!strcmp(what, "step16"))       *got = st.step16;
    else if (!strcmp(what, "phrase_bar"))   *got = st.phrase_bar;
    else if (!strcmp(what, "section"))      *got = st.section;
    else if (!strcmp(what, "in_fill"))      *got = st.in_fill;
    else if (!strcmp(what, "rv_freeze"))    *got = st.rv_freeze;
    else if (!strcmp(what, "degrade"))      *got = st.degrade;
    else if (!strcmp(what, "voices"))       *got = st.pad_voices;
    else if (!strcmp(what, "drum_hits"))    *got = (int)st.drum_hits;
    else if (!strcmp(what, "bass_notes"))   *got = (int)st.bass_notes;
    else if (!strcmp(what, "gtr_plucks"))   *got = (int)st.gtr_plucks;
    else if (!strcmp(what, "lead_notes"))   *got = (int)st.lead_notes;
    else if (!strcmp(what, "fills"))        *got = (int)st.fills_played;
    else if (!strcmp(what, "seed_idx"))     *got = set.seed_idx;
    else if (!strcmp(what, "root"))         *got = set.root[set.preset];
    else if (!strcmp(what, "scale"))        *got = set.scale[set.preset];
    else if (!strcmp(what, "octave"))       *got = set.octave;
    else if (!strcmp(what, "tone"))         *got = set.tone;
    else if (!strcmp(what, "page"))         *got = ui.page;
    else if (!strcmp(what, "dirty"))        *got = set_dirty;
    else if (!strcmp(what, "notes"))        *got = (int)eng_notes();
    else return 0;
    return 1;
}
#endif
