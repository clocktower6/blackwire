/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 clocktower6 (BLACKWIRE)
 * Derived from OFFWORLD (Copyright (C) 2026 swtdr34mz) on fm1-base. */
/* BLACKWIRE Phase 1: Generative Rhythm Foundation.
 *
 * Controls:
 *   PLAY          Start / Stop generative playback (green LED lit when running, pulses on beat 1)
 *   27 Keys       Live polyphonic atmospheric pad synth (works alongside generative rhythm/bass)
 *   PRESET        Switch between 01 SAFEHOUSE, 02 NIGHTSTREETS, 03 KILLZONE
 *   K1..K4 (MAIN) INTENSITY, GRIT, MOTION, SPACE (with sweetspot dwell & smooth glide)
 *   SELECT        BPM (50 .. 180)
 *   ALGORITHM     TONE (-50 .. +50)
 *   OCT- / OCT+   Manual keyboard octave (-2 .. +1)
 *   HOME          MAIN page; hold 1 s to reset current preset macros to defaults
 *   SEQ / EDIT    CLOCK page (K1 BPM, K2 SWING, K3 SEED, K4 QUANT)
 *   SEL           KEY/SCALE page (K1 ROOT, K2 SCALE, K3 KEY->ROOT, K4 PRESSURE)
 *   FX            MIX page (K1 DRUMS, K2 BASS, K3 PAD, K4 FX SEND)
 *   REC           Tap: trigger fill / transition; hold 1 s: All Notes Off
 *   SAVE          Explicitly save settings to flash (clean audio duck)
 *   MIDI IN       Notes play pad synth; Program Change selects preset; CC 20..35 map K1..K4 across pages */
#include "fastmath.h"
#include "engine.h"

#define SET_MAGIC 0x31574B42u            /* "BKW1": unique BLACKWIRE Phase 1 settings magic */

typedef struct {
    uint32_t magic;
    uint8_t  m[NPRESETS][4];             /* per-preset macros: INTENSITY, GRIT, MOTION, SPACE */
    uint8_t  preset;                     /* 0..2: SAFEHOUSE, NIGHTSTREETS, KILLZONE */
    uint16_t bpm[NPRESETS];              /* per-preset BPM * 10 (500..1800) */
    uint8_t  swing[NPRESETS];            /* per-preset swing 0..100 */
    uint8_t  root[NPRESETS];             /* per-preset bass root MIDI 28..52 */
    uint8_t  scale[NPRESETS];            /* per-preset SC_* */
    uint8_t  seed_idx;                   /* 1..99 deterministic seed slot */
    uint8_t  quant;                      /* BW_Q_* quantization for preset switch */
    int8_t   tone;                       /* -50 .. +50 */
    uint8_t  vib;                        /* 0 .. 100 */
    int8_t   octave;                     /* -2 .. +1 */
    uint8_t  key_root;                   /* 0 off, 1 low keys update generative root */
    uint8_t  press;                      /* PRESS_* */
    uint8_t  pamt;                       /* 0 .. 100 */
    uint8_t  mix_drum;                   /* 0 .. 127 (default 100) */
    uint8_t  mix_bass;                   /* 0 .. 127 (default 100) */
    uint8_t  mix_pad;                    /* 0 .. 127 (default 100) */
    uint8_t  mix_fx;                     /* 0 .. 127 (default 100) */
    uint8_t  rsv[4];
} settings_t;

static settings_t set;
static uint8_t  set_dirty = 0;
static uint32_t dirty_at = 0;
static uint8_t  backup_held = 0;

#define PR (PRESETS[set.preset])
#define KM (set.m[set.preset])

/* Pages */
enum { PG_MAIN = 0, PG_CLOCK = 1, PG_KEY = 2, PG_MIX = 3, NPAGES = 4 };
static const char *const PAGE_NAMES[NPAGES] = { "MAIN", "CLOCK", "KEY", "MIX" };
static const char *const QUANT_NAMES[BW_NQ] = { "NOW", "16TH", "BEAT", "BAR" };
static const char *const PRESS_NAMES[NPRESS] = { "OFF", "FILT", "SWEL", "POWR", "VIB" };
static const char *const NOTE_NAMES[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

/* Sweetspot detent dwell on MAIN macros */
#define REST 4
typedef struct {
    int16_t raw;
    int8_t  zone;
} knob_t;
static knob_t kn[4];

static struct {
    uint8_t  page;
    uint8_t  running;
    uint32_t keys_prev, btns_prev;
    uint32_t sounding;                   /* live manually held keys */
    uint8_t  kp[NKEYS];                  /* MIDI pitch played by each manual key */
    uint8_t  press_prev[NKEYS];
    uint32_t enc_t[7];
    uint32_t rec_t0, home_t0;
    uint8_t  rec_held, home_held;
    uint8_t  redraw, head_redraw;
    uint32_t ui_at;
    char     msg[2][28];
    uint32_t msg_until;
    uint8_t  save_req, ducking;
    uint32_t duck_t;
    eng_status_t st;
} ui;

/* Palette: minimal high-contrast BLACKWIRE tactical telemetry (dark slate, amber, cyan, crimson) */
#define C_BG      RGB(10, 12, 16)
#define C_BAR     RGB(18, 22, 30)
#define C_BOX     RGB(22, 26, 34)
#define BW_LINE   RGB(42, 50, 64)
#define BW_DIM    RGB(108, 120, 138)
#define C_TXT     RGB(228, 234, 242)
#define C_AMBER   RGB(245, 165, 36)
#define C_CYAN    RGB(56, 212, 232)
#define C_RED     RGB(235, 68, 76)
#define C_GREEN   RGB(72, 214, 124)

/* ---------------- Small String / Number Helpers (zero libc snprintf needed) ---------------- */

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
    set.preset   = 0;
    set.seed_idx = 1;
    set.quant    = BW_Q_BAR;
    set.tone     = 0;
    set.vib      = 15;
    set.octave   = 0;
    set.key_root = 1;
    set.press    = PRESS_FILTER;
    set.pamt     = 50;
    set.mix_drum = 100;
    set.mix_bass = 100;
    set.mix_pad  = 100;
    set.mix_fx   = 100;
    set.rsv[0] = set.rsv[1] = set.rsv[2] = set.rsv[3] = 0;
}

static int settings_ok(const settings_t *s) {
    if (s->magic != SET_MAGIC) return 0;
    if (s->preset >= NPRESETS) return 0;
    if (s->seed_idx < 1 || s->seed_idx > 99) return 0;
    if (s->quant >= BW_NQ) return 0;
    if (s->tone < -50 || s->tone > 50) return 0;
    if (s->octave < -2 || s->octave > 1) return 0;
    if (s->press >= NPRESS) return 0;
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
        (float)set.mix_pad  * 0.01f,
        (float)set.mix_fx   * 0.01f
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
        /* Quantize style/clock switch on bar/beat/16th while immediately updating macros/timbre */
        sync_engine();
        eng_queue_cmd(set.quant, BW_QCMD_PRESET, (int16_t)next);
        toast(PR.name, QUANT_NAMES[set.quant]);
    } else {
        sync_engine();
        toast(PR.name, "LOADED");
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

static int clamp_i(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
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
        else if (k == 2) set.mix_pad  = (uint8_t)clamp_i((int)set.mix_pad  + step, 0, 127);
        else             set.mix_fx   = (uint8_t)clamp_i((int)set.mix_fx   + step, 0, 127);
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

    /* Manual 27-key keyboard (F3=MIDI 53 .. G5=MIDI 79, shifted by octave) */
    for (uint32_t k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if (k_down & bit) {
            int midi = 53 + (int)k + (int)set.octave * 12;
            midi = clamp_i(midi, 24, 108);
            int v = touch_vel((int)k);
            float vf = v > 0 ? fm_clampf((float)v * (1.0f / 127.0f), 0.15f, 1.0f) : 0.78f;
            ui.kp[k] = (uint8_t)midi;
            ui.sounding |= bit;
            eng_note_on((int)k, (float)midi, vf);
            /* Optional live root follow from bottom octave keys (F3..E4 = k 0..11) */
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

    /* Buttons */
    if (b_down & (1u << B_PLAY)) {
        toggle_transport();
    }
    if (b_down & (1u << B_OCTDN)) {
        set.octave = (int8_t)clamp_i((int)set.octave - 1, -2, 1);
        toast("OCTAVE", set.octave == -2 ? "-2" : set.octave == -1 ? "-1" : set.octave == 0 ? "0" : "+1");
        mark_dirty();
        ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & (1u << B_OCTUP)) {
        set.octave = (int8_t)clamp_i((int)set.octave + 1, -2, 1);
        toast("OCTAVE", set.octave == -2 ? "-2" : set.octave == -1 ? "-1" : set.octave == 0 ? "0" : "+1");
        mark_dirty();
        ui.head_redraw = ui.redraw = 1;
    }
    if (b_down & ((1u << B_SEQ) | (1u << B_EDIT))) {
        ui.page = (ui.page == PG_CLOCK) ? PG_MAIN : PG_CLOCK;
        toast("PAGE", PAGE_NAMES[ui.page]);
        ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_SEL)) {
        ui.page = (ui.page == PG_KEY) ? PG_MAIN : PG_KEY;
        toast("PAGE", PAGE_NAMES[ui.page]);
        ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_FX)) {
        ui.page = (ui.page == PG_MIX) ? PG_MAIN : PG_MIX;
        toast("PAGE", PAGE_NAMES[ui.page]);
        ui.redraw = ui.head_redraw = 1;
    }
    if (b_down & (1u << B_SAVE)) {
        ui.save_req = 1;
        toast("SAVE", "SAVING...");
    }
    if (b_down & (1u << B_HOME)) {
        ui.home_t0 = now;
        ui.home_held = 0;
        ui.page = PG_MAIN;
        ui.redraw = ui.head_redraw = 1;
    }
    if ((btns & (1u << B_HOME)) && !ui.home_held && (now - ui.home_t0 >= 1000u)) {
        ui.home_held = 1;
        for (int k = 0; k < 4; k++) KM[k] = PR.m[k];
        knobs_from_settings();
        sync_engine();
        mark_dirty();
        toast(PR.name, "MACROS RESET");
    }
    if (b_down & (1u << B_REC)) {
        ui.rec_t0 = now;
        ui.rec_held = 0;
    }
    if ((btns & (1u << B_REC)) && !ui.rec_held && (now - ui.rec_t0 >= 1000u)) {
        ui.rec_held = 1;
        eng_all_off();
        ui.sounding = 0;
        toast("ALL NOTES", "OFF");
    }
    if ((b_up & (1u << B_REC)) && !ui.rec_held) {
        eng_trigger_fill();
        toast("FILL", "QUEUED");
    }

    /* Encoders */
    int32_t d;
    if ((d = plat_enc(EN_K1)) != 0) knob_turn(0, d, now);
    if ((d = plat_enc(EN_K2)) != 0) knob_turn(1, d, now);
    if ((d = plat_enc(EN_K3)) != 0) knob_turn(2, d, now);
    if ((d = plat_enc(EN_K4)) != 0) knob_turn(3, d, now);
    if ((d = plat_enc(EN_PRESET)) != 0) {
        select_preset((int)set.preset + (d > 0 ? 1 : -1), 1);
    }
    if ((d = plat_enc(EN_SELECT)) != 0) {
        int bpm = (int)(set.bpm[set.preset] / 10u) + enc_accel(4, d, now);
        set.bpm[set.preset] = (uint16_t)(clamp_i(bpm, BW_BPM_MIN, BW_BPM_MAX) * 10);
        sync_engine();
        mark_dirty();
        char btxt[16]; s_int(btxt, set.bpm[set.preset] / 10u, 16);
        toast("BPM", btxt);
        ui.head_redraw = ui.redraw = 1;
    }
    if ((d = plat_enc(EN_ALGO)) != 0) {
        set.tone = (int8_t)clamp_i((int)set.tone + enc_accel(5, d, now) * 2, -50, 50);
        sync_engine();
        mark_dirty();
        char ttxt[16]; s_int(ttxt, set.tone, 16);
        toast("TONE", ttxt);
        ui.redraw = 1;
    }

    ui.keys_prev = keys;
    ui.btns_prev = btns;
}

static void lights(void) {
    uint32_t b = 0, bm = 0, bd = 0, k = ui.sounding, km = 0;
    if (ui.running) {
        /* PLAY LED solid bright, pulses on beat 1 */
        if (ui.st.beat == 0 && (ui.st.step16 & 3u) == 0u) b |= (1u << B_PLAY);
        else bm |= (1u << B_PLAY);
    } else {
        bd |= (1u << B_PLAY);
    }
    if (ui.page == PG_CLOCK) b |= (1u << B_SEQ);
    if (ui.page == PG_KEY)   b |= (1u << B_SEL);
    if (ui.page == PG_MIX)   b |= (1u << B_FX);
    if (ui.st.in_fill)       b |= (1u << B_REC);
    bd |= (1u << B_HOME) | (1u << B_SAVE) | (1u << B_SEQ) | (1u << B_SEL) | (1u << B_FX) | (1u << B_REC) | (1u << B_OCTDN) | (1u << B_OCTUP);
    plat_lights(b, k, bd & ~b & ~bm, 0u, 2);
    plat_lights_mid(bm, km);
}

/* ---------------- MIDI CC Mapping (CC 20..35) ---------------- */

static void cc_in(uint32_t cc, uint32_t val) {
    if (cc >= 20u && cc <= 23u) {
        int k = (int)(cc - 20u);
        KM[k] = (uint8_t)val;
        knobs_from_settings();
        sync_engine();
        mark_dirty();
        ui.redraw = 1;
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
    } else if (cc >= 32u && cc <= 35u) {
        uint8_t v = (uint8_t)val;
        if (cc == 32u) set.mix_drum = v;
        else if (cc == 33u) set.mix_bass = v;
        else if (cc == 34u) set.mix_pad = v;
        else set.mix_fx = v;
        sync_engine(); ui.redraw = 1;
    }
}

/* ---------------- Clean Minimal Phase 1 Tactical Telemetry UI ---------------- */

static void draw_head(void) {
    cv_begin(240, 24, C_BAR);
    cv_text(6, 5, &FONT_B, "BLACKWIRE", C_AMBER);

    /* RUN / STOP chip */
    cv_rect(96, 4, 34, 15, ui.running ? C_GREEN : C_BOX);
    cv_text(100, 6, &FONT_XS, ui.running ? "RUN" : "STP", ui.running ? C_BG : BW_DIM);

    /* BPM */
    char buf[24];
    s_int(buf, (int)(ui.st.bpm_x10 / 10u), 24);
    cv_text(136, 6, &FONT_XS, buf, C_TXT);

    /* Bar.Beat */
    s_cpy(buf, "B", 24);
    s_cat_int(buf, (int)((ui.st.bar % 99u) + 1u), 24);
    s_cat(buf, ".", 24);
    s_cat_int(buf, (int)(ui.st.beat + 1u), 24);
    cv_text(164, 6, &FONT_XS, buf, C_CYAN);

    /* CPU% & Degradation badge */
    int cpu = (int)plat_cpu_pct();
    s_int(buf, cpu, 24);
    s_cat(buf, "%", 24);
    uint16_t cc = ui.st.degrade >= 2 ? C_RED : ui.st.degrade == 1 ? C_AMBER : BW_DIM;
    cv_text(204, 6, &FONT_XS, buf, cc);

    cv_line(0, 23, 239, 23, BW_LINE);
    cv_blit(0, 0);
}

static void draw_meter(int x, int y, int w, const char *lbl, float lvl, uint16_t col) {
    cv_text(x, y, &FONT_XS, lbl, BW_DIM);
    int bx = x + 28, bw = w - 28;
    cv_rect(bx, y + 2, bw, 8, C_BOX);
    int fill = (int)(fm_clampf(lvl, 0.0f, 1.0f) * (float)(bw - 2));
    if (fill > 0) cv_rect(bx + 1, y + 3, fill, 6, col);
}

static void draw_telemetry(void) {
    cv_begin(240, 120, C_BG);

    /* Preset title & index */
    char hdr[32];
    s_cpy(hdr, "0", 32);
    s_cat_int(hdr, (int)set.preset + 1, 32);
    cv_rect(6, 6, 22, 16, C_AMBER);
    cv_text(10, 7, &FONT_B, hdr, C_BG);
    cv_text(34, 6, &FONT_B, PR.name, C_TXT);

    /* Page badge right-aligned */
    const char *pn = PAGE_NAMES[ui.page];
    cv_text(234 - text_w(&FONT_XS, pn), 8, &FONT_XS, pn, C_CYAN);

    /* Harmony / Clock summary line */
    char info[48], rnote[8];
    fmt_note(rnote, set.root[set.preset], 8);
    s_cpy(info, rnote, 48);
    s_cat(info, " ", 48);
    s_cat(info, BW_SCALE_NAMES[set.scale[set.preset]], 48);
    s_cat(info, "  SW:", 48);
    s_cat_int(info, set.swing[set.preset], 48);
    s_cat(info, "%  SD:", 48);
    s_cat_int(info, set.seed_idx, 48);
    cv_text(6, 28, &FONT_XS, info, BW_DIM);

    /* 16-step live playhead + drum/bass step activity */
    cv_text(6, 44, &FONT_XS, "STEP", BW_DIM);
    char ph[16];
    s_cpy(ph, "PH ", 16);
    s_cat_int(ph, (int)ui.st.phrase_bar + 1, 16);
    s_cat(ph, "/8", 16);
    if (ui.st.in_fill) s_cat(ph, " FILL", 16);
    cv_text(154, 44, &FONT_XS, ph, ui.st.in_fill ? C_RED : C_AMBER);

    for (int s = 0; s < 16; s++) {
        int sx = 6 + s * 14 + (s / 4) * 2;
        uint16_t bit = (uint16_t)(1u << s);
        int cur = ui.running && (ui.st.step16 == (uint8_t)s);
        uint16_t c_top = cur ? C_TXT : ((ui.st.step_drum_mask & bit) ? C_AMBER : C_BOX);
        uint16_t c_bot = cur ? C_CYAN : ((ui.st.step_bass_mask & bit) ? C_CYAN : C_BOX);
        cv_rect(sx, 58, 11, 7, c_top);
        cv_rect(sx, 67, 11, 5, c_bot);
    }

    /* 4 Bus activity meters */
    draw_meter(6,   80, 110, "DRM", ui.st.lvl_drum,   C_AMBER);
    draw_meter(124, 80, 110, "BAS", ui.st.lvl_bass,   C_CYAN);
    draw_meter(6,   96, 110, "PAD", ui.st.lvl_pad,    C_GREEN);
    draw_meter(124, 96, 110, "MST", ui.st.lvl_master, ui.st.gr_min < 0.85f ? C_RED : C_TXT);

    /* Degradation / Core status line */
    char foot[40];
    s_cpy(foot, plat_cpu2_on() ? "2-CORE" : "1-CORE", 40);
    s_cat(foot, "  DEG:", 40);
    s_cat_int(foot, ui.st.degrade, 40);
    s_cat(foot, "  PAD:", 40);
    s_cat_int(foot, ui.st.pad_voices, 40);
    s_cat(foot, "  XR:", 40);
    s_cat_int(foot, (int)plat_xruns(), 40);
    cv_text(6, 108, &FONT_XS, foot, ui.st.degrade ? C_AMBER : BW_DIM);

    cv_line(0, 119, 239, 119, BW_LINE);
    cv_blit(0, 24);
}

static void draw_macro_box(int idx, const char *lbl, const char *val_s, int frac_127, int hot) {
    int x = 4 + idx * 59;
    cv_rect(x, 22, 56, 44, C_BOX);
    cv_text(x + 4, 25, &FONT_XS, lbl, hot ? C_AMBER : BW_DIM);
    cv_text(x + 4, 40, &FONT_XS, val_s, C_TXT);
    cv_rect(x + 4, 56, 48, 6, C_BG);
    int fw = (clamp_i(frac_127, 0, 127) * 46) / 127;
    if (fw > 0) cv_rect(x + 5, 57, fw, 4, hot ? C_AMBER : C_CYAN);
}

static void draw_panel(void) {
    cv_begin(240, 96, C_BG);

    /* Toast or sub-banner */
    if (ui.msg_until && plat_ms() < ui.msg_until) {
        cv_rect(4, 2, 232, 16, C_BAR);
        cv_text(8, 4, &FONT_XS, ui.msg[0], C_AMBER);
        if (ui.msg[1][0]) cv_text(112, 4, &FONT_XS, ui.msg[1], C_CYAN);
    } else {
        cv_text(6, 4, &FONT_XS, ui.page == PG_MAIN ? "MACROS (K1-K4)" : PAGE_NAMES[ui.page], BW_DIM);
        if (set_dirty) cv_text(194, 4, &FONT_XS, "*MOD", C_AMBER);
    }

    /* 4 Parameter gauges for active page */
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
            if (k == 0) { lbl = "BPM";   s_int(vs, set.bpm[set.preset] / 10u, 16); frac = ((set.bpm[set.preset] / 10u - BW_BPM_MIN) * 127) / (BW_BPM_MAX - BW_BPM_MIN); }
            else if (k == 1) { lbl = "SWG"; s_int(vs, set.swing[set.preset], 16); frac = (set.swing[set.preset] * 127) / 100; }
            else if (k == 2) { lbl = "SED"; s_int(vs, set.seed_idx, 16); frac = (set.seed_idx * 127) / 99; }
            else { lbl = "QNT"; s_cpy(vs, QUANT_NAMES[set.quant], 16); frac = (set.quant * 127) / (BW_NQ - 1); }
        } else if (ui.page == PG_KEY) {
            if (k == 0) { lbl = "ROT"; fmt_note(vs, set.root[set.preset], 16); frac = ((set.root[set.preset] - 28) * 127) / 24; }
            else if (k == 1) { lbl = "SCL"; s_cpy(vs, BW_SCALE_NAMES[set.scale[set.preset]], 16); frac = (set.scale[set.preset] * 127) / (BW_NSCALES - 1); }
            else if (k == 2) { lbl = "K>R"; s_cpy(vs, set.key_root ? "ON" : "OFF", 16); frac = set.key_root ? 127 : 0; hot = set.key_root; }
            else { lbl = "PRS"; s_cpy(vs, PRESS_NAMES[set.press], 16); frac = (set.press * 127) / (NPRESS - 1); }
        } else {
            if (k == 0) { lbl = "DRM"; s_int(vs, set.mix_drum, 16); frac = set.mix_drum; }
            else if (k == 1) { lbl = "BAS"; s_int(vs, set.mix_bass, 16); frac = set.mix_bass; }
            else if (k == 2) { lbl = "PAD"; s_int(vs, set.mix_pad,  16); frac = set.mix_pad; }
            else { lbl = "FX";  s_int(vs, set.mix_fx,   16); frac = set.mix_fx; }
        }
        draw_macro_box(k, lbl, vs, frac, hot);
    }

    /* Compact 27-key live manual keyboard strip at bottom */
    for (int k = 0; k < NKEYS; k++) {
        int kx = 5 + k * 8 + (k >= 12 ? 4 : 0);
        int held = (ui.sounding >> k) & 1u;
        int pc = (53 + k) % 12;
        int is_blk = (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10);
        uint16_t kc = held ? C_AMBER : (is_blk ? C_BAR : BW_LINE);
        cv_rect(kx, is_blk ? 72 : 76, 6, is_blk ? 14 : 16, kc);
    }

    cv_blit(0, 144);
}

/* ---------------- Platform Contract ---------------- */

void app_init(void) {
    eng_init();
    plat_cpu2_set(1);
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
    lcd_fill(0, 0, 240, 240, C_BG);
    cv_begin(240, 80, C_BG);
    cv_text(24, 16, &FONT_L, "BLACKWIRE", C_AMBER);
    cv_text(24, 56, &FONT_XS, "PHASE 1  GENERATIVE RHYTHM", C_CYAN);
    cv_blit(0, 80);
}

void app_ui_init(void) {
    touch_on(1);
    lcd_fill(0, 0, 240, 240, C_BG);
    ui.page = PG_MAIN;
    ui.running = 0;
    ui.sounding = 0;
    ui.keys_prev = ui.btns_prev = 0;
    ui.save_req = ui.ducking = 0;
    ui.redraw = ui.head_redraw = 1;
    ui.ui_at = plat_ms();
    eng_get_status(&ui.st);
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

    /* Drain USB-MIDI & TRS MIDI IN */
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        int id = 300 + (int)d1;
        (void)port;
        if ((st & 0xF0u) == 0x90u && d2) {
            eng_note_on(id, (float)d1, (float)d2 * (1.0f / 127.0f));
        } else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u) {
            eng_note_off(id);
        } else if ((st & 0xF0u) == 0xA0u) {
            eng_press(id, (float)d2 * (1.0f / 127.0f));
        } else if ((st & 0xF0u) == 0xB0u && (d1 == 120u || d1 == 123u)) {
            eng_all_off();
        } else if ((st & 0xF0u) == 0xB0u) {
            cc_in(d1, d2);
        } else if ((st & 0xF0u) == 0xC0u) {
            select_preset((int)(d1 % NPRESETS), 1);
        }
    }

    if (ann_on() && ann_where()) {
        char t[48];
        s_cpy(t, "BLACKWIRE. ", 48);
        s_cat(t, PR.name, 48);
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(now);

    /* Safe flash save: explicit SAVE button, OR quiet-moment auto-save when transport is STOPPED
     * (never deadlocks during continuous playback, never writes during active USB backup). */
    int want_save = ui.save_req || (!backup_held && set_dirty && !ui.running &&
                                    (now - dirty_at > 3000u) && eng_voices() == 0);
    if (want_save && !backup_held) {
        if (!ui.ducking) {
            eng_duck(1);
            ui.ducking = 1;
            ui.duck_t = now;
        } else if (eng_ducked() || (now - ui.duck_t > 250u)) {
            settings_save();
            eng_duck(0);
            ui.ducking = 0;
            if (ui.save_req) {
                ui.save_req = 0;
                toast("SAVED", PR.name);
            }
        }
    } else if (ui.ducking) {
        eng_duck(0);
        ui.ducking = 0;
    }

    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }

    /* Telemetry UI refresh at ~15 Hz (never drives musical clock!) */
    if (now - ui.ui_at >= 66u) {
        ui.ui_at = now;
        ui.head_redraw = 1;
        draw_telemetry();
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

/* ---------------- USB Backup Hooks (Fixes OFFWORLD's no-op hold bug) ---------------- */

int app_backup_playing(void) {
    return ui.running || ui.sounding != 0 || eng_voices() > 0;
}

void app_backup_flush(void) {
    if (set_dirty) settings_save();
}

void app_backup_hold(int on) {
    backup_held = (uint8_t)(on ? 1u : 0u);
}

void app_backup_restored(void) {
    settings_load();
    knobs_from_settings();
    sync_engine();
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
    else if (!strcmp(what, "bpm"))          *got = (int)(st.bpm_x10 / 10u);
    else if (!strcmp(what, "swing"))        *got = st.swing_pct;
    else if (!strcmp(what, "bar"))          *got = (int)st.bar;
    else if (!strcmp(what, "beat"))         *got = st.beat;
    else if (!strcmp(what, "step16"))       *got = st.step16;
    else if (!strcmp(what, "phrase_bar"))   *got = st.phrase_bar;
    else if (!strcmp(what, "in_fill"))      *got = st.in_fill;
    else if (!strcmp(what, "degrade"))      *got = st.degrade;
    else if (!strcmp(what, "voices"))       *got = st.pad_voices;
    else if (!strcmp(what, "drum_hits"))    *got = (int)st.drum_hits;
    else if (!strcmp(what, "bass_notes"))   *got = (int)st.bass_notes;
    else if (!strcmp(what, "fills"))        *got = (int)st.fills_played;
    else if (!strcmp(what, "last_bass"))    *got = st.last_bass_note;
    else if (!strcmp(what, "drum_mask"))    *got = (int)st.step_drum_mask;
    else if (!strcmp(what, "bass_mask"))    *got = (int)st.step_bass_mask;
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
