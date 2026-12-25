# BLACKWIRE — Phase 0 Technical Audit (OFFWORLD Baseline)

Baseline audited: **OFFWORLD `v0.7.0`** (`1e587ef`), `fm1-base` (`b0c384b`), `felucca-bsp` (`7b77bfb`).

---

## 1. Application Architecture & Code Organization

OFFWORLD is a compact bare-metal C application built against the `fm1-base` platform abstraction and `felucca-bsp` hardware support package:

| File / Path | Role | Compilation Target |
| --- | --- | --- |
| `app.h` | Platform hooks (`APP_BLOCK = 256`, `APP_OVERLOAD_HOOK`, `APP_STORE_MAP`, `APP_BACKUP_MAGIC = "OOFW"`, `APP_BATTERY_RAW`) | All targets |
| `app.c` (~2,265 lines) | Application state (`ui`, `set`), control/MIDI handling, split/scale/glide/cue/story logic, 3-band display layout, flash save orchestration, backup hooks | Unity build (`-Os` on FM-1) |
| `dsp/engine.h`, `dsp/engine.c` (~1,325 lines) | Complete DSP engine: 8-voice synth, ensemble chorus, MEMORY granular cloud, rain/thunder, WORLD ambience/SFX, ping-pong delay, 8-line FDN reverb, limiter, CPU1/CPU2 pipeline | Isolated `-O2` object (`fm1.toml: o2 = ["dsp/engine.c"]`) |
| `film.c` | 8 procedural 240×120 cyberpunk scenes, parallax/glitch renderer, 24 log lines, weather/note reactivity | Included by `app.c:1479` |
| `ui_gfx.h` | Anti-aliased 270° ring dials (`ring_arc`), additive glow/bloom, 24-bit blending helpers | Included by `app.c:1478` |
| `fm1.toml` | Build manifest (`name`, `id_prefix = "FM-1_575"`, `o2`, `cpu2 = true`, `cpu2_fallback = true`, `mirror = true`, `backup = true`, `ble = false`) | Read by `fm1-base/tools/build.py` |
| `words.tsv` | Screen-reader word overrides (`OFFWORLD`, `EPIC`) merged with 51 common entries into `web/words/8a2673bcb6.json` | Build-time codegen |
| `tests/*.txt` | 5 deterministic host-simulator test scripts (`basic`, `split`, `glide`, `world`, `midi`) | Host simulator (`--host`) |
| `fm1-base/` | Reusable FM-1 platform layer: unity build, storage, mirror, screen reader, touch/pressure, host simulator, Wasm emulator, OTA/backup/remote tools | Submodule |
| `fm1-base/bsp/` | `felucca-bsp` low-level AC791N/WL82 register drivers (clocks, flash, I2S audio, SPI1 LCD, 74HC595 key matrix, SARADC, USB0, UART1 TRS, CPU1 worker, rescue loader) | Nested submodule |

### Execution Contexts on FM-1 Hardware

1. **`fm1_timer5_irq` (10 kHz, IRQ priority 4 — highest regular ISR)**: Scans 1 column/tick of the 11×6 key/button/encoder matrix (909 Hz full scan), drives SARADC key/pot/battery sampling, polls full-speed USB0 at 2 kHz (UAC isochronous service nests inside audio render), polls TRS MIDI UART1 DMA ring, increments `fm1_ms`.
2. **`fm1_alnk0_irq` (~172.3 Hz = every 5.803 ms, IRQ priority 3)**: Audio DMA half-buffer callback (`APP_BLOCK = 256` frames). Calls `app_render(lr, 256, gain)` → `eng_render()`. If render exceeds **90% of nominal block budget (~5.22 ms)**, `main_fm1.c:110-112` triggers `app_overload()` → `eng_shed()`.
3. **CPU2 worker (`fm1_cpu1_main`, `.c1_text`)**: Executes `job_voices()` in parallel with CPU1's FX chain under a 1-block pipeline (`fm1_cpu1.h`, 2,816 B user stack, 8 ms job timeout).
4. **Main loop (`main_fm1.c:1436-1571`, unprivileged background context)**: Feeds 8 s hardware WDT, services USB/OTA/SysEx/mirror/backup, smooths MASTER pot and battery ADC, calls `app_frame()` every **≥16 ms (~60 Hz)** (film updates at 25 fps / 40 ms; controls sheet at 5 fps / 200 ms; panel at dirty or ~3.1 Hz) and `app_input_only()` on intermediate passes.

---

## 2. Synthesis Engine & Audio Signal Flow

### Timing, Numeric Types & FPU Rules
- **Nominal DSP sample rate**: `ENG_SR = 44100.0f` (`dsp/engine.h:21`). Hardware I2S clock is `24,000,000 / 544 = 44,117.647 Hz` (+400 ppm; `fm1_audio.h:7`).
- **Audio block**: `APP_BLOCK = 256` frames (5.803 ms). Control chunk: `CH = 32` frames (0.726 ms, 8 chunks/block). Envelopes, glide, LFOs, and filter targets update per chunk; `ea`, `vamp`, and all 6 SVF coefficients linearly ramp sample-by-sample across each 32-frame chunk (`dsp/engine.c:926-942`).
- **Strict single-precision `float`**: Hardware FPU (`-mcpu=r3 -mfprev1 -ffp-contract=off`) has no `double` and no FMA. `build.py:1332-1339` **fails the firmware build** if any soft-double symbol (`__*df*`) is linked. Math uses `fm1-base/include/fastmath.h` (no `libm`). Denormals are manually flushed (`|x| < 1e-15f → 0`) per chunk.
- **Compressed `.pool` buffers**: Ping-pong delay uses `int16_t` Q1.14 (`tanh` soft-clipped); FDN reverb uses `int16_t` Q3.12 (`q16()` soft knee above ±4.0); MEMORY cloud uses 8-bit μ-law (`int8_t`) at 22,050 Hz via 15-tap half-band FIR (`dsp/engine.c:455-505`).

### Exact Signal Flow (`dsp/engine.c:848-1320`)

```text
[Seqlock params_take -> 40ms params_glide -> drain Q[64] -> chunk LFOs (5.3Hz vib, 0.71+0.23Hz wow)]
        │
        ▼ (CPU2 renders Block N while CPU1 processes Block N-1 FX)
┌──────────────────────────────────────────────────────────────────────────────┐
│ 8 Voices (V[0..7], polyBLEP Saw + Saw/Pulse + parabolic -1oct Sub)          │
│  -> Cascaded 24 dB TPT SVF (Stage1 k=1.41, Stage2 resonant k=2.0-1.9*res)   │
│  -> Optional tanh drive (BROKEN / PRESS_POWER) -> Amp Env (ea) -> Stereo Pan│
└──────────────────────────────────────────────────────────────────────────────┘
        │ vb_l / vb_r
        ▼ (CPU1 master FX chain)
  1. Ensemble Chorus (mono sum -> 2048-smp float ring, 3 taps @ 120°, 0.55Hz + 6.2Hz LFO)
        │
  2. MEMORY Cloud (records post-ensemble mono via 15-tap half-band FIR @ 22.05 kHz, 3.0s μ-law;
     when frozen: 4 overlapping Hann² grains -> main L/R + 0.4× reverb send)
        │
  3. Procedural Rain (stereo BP hiss, 3 drop voices, double-LP rumble, thunder)
     + WORLD Bed & 5 Procedural SFX (FLYBY, ZAP, FLAME, SIREN, CLINK)
        │
  4. Ping-Pong Delay (fixed 0.36s L [15,876] / 0.54s R [23,814] int16 Q1.14, 1-pole LP feedback, tanh)
        │
  5. 8-Line Householder FDN Reverb (4 series Schroeder all-passes -> 8 prime int16 lines
     1153..3023 scaled 0.45..2.3×, lines 1/4/6 modulated ±6 smp @ 0.37Hz, per-line damping LP,
     Householder matrix, up to 30s T60 or FREEZE g=0.99997, DC-block HP, wet/dry mix)
        │
  6. Master Peak Limiter (2.3ms attack / 0.75s release, thresh 0.55)
     -> Soft Clipper (>±0.8 tanh ceiling 1.0)
     -> Smoothed Master Gain (quadratic pot -> ±8,300,000 Q23)
     -> Flash-Save Ducking (7.5ms τ) -> I2S Stereo int32_t Output
```

---

## 3. Generative & Sequencing Capabilities (Current Baseline)

| Feature | Implementation | Capabilities & Limitations |
| --- | --- | --- |
| **DRONE + Deep Root** | `app.c:611-659`, `PLAY` | Latches chord; new key when none held replaces chord; adds `DEEP_ID` voice 1 octave below lowest latched note. |
| **EPIC** | `app.c:510-552`, `ARP` | Stacks root (`1.0×`), fifth (`0.85×`, scale-snapped under FOLLOW), octave (`0.80×`). Triples voice usage (max 2 full EPIC chords in 8 voices). |
| **SPLIT + LOW HOLD + FOLLOW** | `app.c:78-94, 440-506`, `SEL`/`SEQ` | Left split shifted `-1..-3` octaves; LOW HOLD latches left hand; FOLLOW snaps right hand (`SNAP` or `WHITE` keys) to 8 scales (`MINOR`, `DORIAN`, `PHRYGIAN`, `HARM MINOR`, `MAJOR`, `LYDIAN`, `PENTATONIC`, `ARABIC`) rooted on lowest left note. |
| **GLIDE** | `app.c:554-591`, `EDIT` | Independent left/right glide (`0..3.0 s` quadratic) and modes (`POLY`, `MONO`, `LEGATO`). |
| **PRESSURE** | `app.c:1174-1190`, `GLO` | Per-key pressure (keys `0..19` only) + MIDI poly aftertouch (`0xA0`) → `FILTER`, `SWELL`, `POWER`, or `VIBRATO`. |
| **CUES** | `app.c:718-822`, `ENV`/`SAVE` | 8 slots storing up to 6 sorted MIDI note numbers each (pitches only — no preset, macro, velocity, or rhythm). Voice-leads over `FADE` (`0.3..30 s`); `AUTO` cycles every `HOLD` (`4..60 s`) polled from `app_frame()`. |
| **MEMORY** | `dsp/engine.c:654-688`, `REC` | Freezes last 3.0 s of post-ensemble audio into 4-grain cloud. |
| **STORY** | `app.c:824-863`, `FX` | 24-minute cyclic clock (`19:00..07:00`) modulating rain intensity and sky palette; scrubbable in 10-min steps. |
| **WORLD + LOGS** | `dsp/engine.c:515-651`, `film.c` | 8 scene ambience beds + 5 procedural SFX triggered stochastically from 25 Hz `film_step()`; 24 visual-only log strings. |
| **Absent in Baseline** | — | **No BPM/master clock, no step or pattern sequencer, no swing/quantization, no MIDI Clock (`0xF8`/`0xFA`/`0xFC`), no channel filtering, no Pitch Bend/Mod Wheel/Sustain, no MIDI OUT.** `B_LFO` is an unimplemented stub (`"LFO COMING SOON"`). |

---

## 4. Voice Allocation, CPU Utilization & Multicore Pipeline

- **Polyphony**: `ENG_NV = 8` homogeneous voices (`voice_t` = 156 B, `V[8]` = 1,248 B).
- **Allocation & Clickless Stealing (`dsp/engine.c:377-435, 983-987`)**: Retriggers matching ID → allocates free slot → steals quietest releasing voice → steals oldest voice. Stolen voices with `ea >= 0.003` ramp down rapidly (`0.35`/chunk ≈ 8 ms) before launching the pending note (`pend_*`) clicklessly.
- **Overload Shedding (`eng_shed()`, `dsp/engine.c:765-778`)**: When render time > 90% of 5.8 ms, kills the quietest voice (~17 ms decay).
- **Actual CPU1/CPU2 Split (Comment Discrepancy Found)**: Comments in `fm1.toml:14` and `app.c:2096` state *"half the voices on the second core"*, but the actual code (`dsp/engine.c:1038-1042, 1073-1083, 1312-1318`) runs a **1-block (5.8 ms) pipeline**:
  - **CPU2** renders **all 8 voices** for Block `N` into `vb_l[vb_w]`/`vb_r[vb_w]`.
  - **CPU1** simultaneously runs the entire FX/MEMORY/Rain/World/Limiter chain on Block `N-1`.
  - **Single-core fallback (`cpu2_fallback = true`)**: If CPU2 misreads shared RAM, faults, or exceeds 8 ms timeout, CPU2 is retired without reboot; `plat_cpu2_wait() != 0` triggers synchronous voice rendering on CPU1 for that block and all subsequent blocks.
- **`.ram_text` / XIP Execution**: **0 bytes of `dsp/engine.c` are currently in `.ram_text`** (`_ar_start == _ar_end`). All DSP runs from XIP flash (leaving **27,340 B** of `RAMTEXT` unused). Moving hot inner DSP loops to `PLAT_RAM_CODE` is a major untapped optimization lever (subject to `tools/ramcode.py` rules: no XIP calls, no indirect calls).

---

## 5. Exact RAM, Flash & Resource Headroom

Verified directly from `build/sizes.json`, `build/offworld.elf`, `fm1-base/device/app.ld`, and `fm1-base/bsp/docs/FLASH.md`:

### On-Chip SRAM (`0x01C00000..0x01C7FFFF`, 512 KiB Total — Fixed `app.ld` Layout)

| Region | Address Range | Capacity | OFFWORLD Used | Free Headroom | Utilization |
| --- | --- | ---: | ---: | ---: | ---: |
| `RAMTEXT` (`.ram_text`) | `0x01C00000..0x01C07FFF` | 32,768 B | 5,428 B | 27,340 B | 16.6% |
| `RAM` (`.data` + `.bss`) | `0x01C08000..0x01C1FFFF` | 98,304 B | 52,452 B | 45,852 B | 53.4% |
| **`POOL` (`.pool`, NOLOAD)** | **`0x01C20000..0x01C73FFF`** | **344,064 B** | **318,368 B** | **25,696 B** *(build floor: 8,192 B)* | **92.5% (CRITICAL)** |
| CPU0 Stacks + 2×256 B Guards | `0x01C74000..0x01C7BFFF` | 32,768 B | 24,320 B main + 7,936 B IRQ | Fixed | — |
| `NOINIT` + Reserved Vectors | `0x01C7C000..0x01C7FFFF` | 16,384 B | Bootguard / OTA / Vectors | Fixed | — |
| Optional `CACHE` (`.cache_ram`) | `0x01F28000..0x01F2EFFF` | up to 28,672 B | 0 B (disabled) | 28,672 B | 0% *(slows flash >16 KiB by 57× at 7 ways)* |

> **Packed RAM option**: Switching `fm1.toml` to `ram_layout = "packed"` (`fm1-base/device/app_packed.ld`) merges `RAMTEXT` + `RAM` + `POOL` into a single **475,136 B (464 KiB)** SRAM budget, immediately recovering **~73 KiB** of unused headroom currently stranded in `RAMTEXT` and `RAM` (total combined usage is 376,248 B / 475,136 B = 79.2%, leaving **~98.9 KiB** before any buffer trimming).

### Major `.pool` & `.bss` Consumers

| Section | Symbol | Owner | Bytes |
| --- | --- | --- | ---: |
| `.pool` | `rv_mem` (`int16_t[39000]`) | `dsp/engine.c:790` (8-line FDN reverb) | 78,000 |
| `.pool` | `cv_px` (`uint16_t[240*144]`) | `fm1-base` LCD strip canvas | 69,120 |
| `.pool` | `mem_buf` (`int8_t[66150]`) | `dsp/engine.c:456` (3 s MEMORY cloud) | 66,150 |
| `.pool` | `dl_r` (`int16_t[23814]`) | `dsp/engine.c:785` (0.54 s delay R) | 47,628 |
| `.pool` | `dl_l` (`int16_t[15876]`) | `dsp/engine.c:785` (0.36 s delay L) | 31,752 |
| `.pool` | `mr_seg`/`mr_wire`/`mr_msg` | `fm1-base` USB screen mirror | 9,800 |
| `.pool` | `ens_buf` (`float[2048]`) | `dsp/engine.c:782` (ensemble chorus) | 8,192 |
| `.pool` | `bu_buf` | `fm1-base` USB backup buffer | 3,840 |
| `.pool` | `ap_buf` (`float[905]`) | `dsp/engine.c:792` (reverb all-passes) | 3,620 |
| `.bss` | `uo_ring` / `ua_ring` | `fm1-base` UAC1 USB audio rings | 10,240 |
| `.bss` | `vb_l[2][512]` + `vb_r[2][512]` | `dsp/engine.c:1023` *(oversized 2× vs `APP_BLOCK=256`: 4,096 B wasted)* | 8,192 |
| `.bss` | `abuf` (I2S DMA), `st_buf` (flash), `FM1_CPU1_USTACK` | Platform / BSP | 10,752 |
| `.bss` | `Q[64]` (1,536 B), `V[8]` (1,248 B), `mem_tab` (1,024 B), `P/T/P_next` (456 B), `E` (408 B), `W` (212 B) | `dsp/engine.c` | 4,884 |

### SPI NOR Flash (1 MiB Stock: Puya P25Q80 `0x856014` or UC25HQ80 `0xB36014`)

| Partition | Address Range | Size | Usage in OFFWORLD |
| --- | --- | ---: | --- |
| Boot head / SPL | `0x00000..0x03FFF` | 16 KiB | Read-only boot head, JLFS, `uboot.boot` |
| **App Slot (`APP_SLOT`)** | `0x04000..0x92FFF` | **581,564 B** (`0x8DFBC`) | **172,868 B used (29.7%)**; **408,696 B free** |
| `PLAT_XDATA0` | `0x93000..0x96FFF` | 16 KiB | Unused (keep `0xF00..0xF07` free of OTA `"AT"`) |
| `PLAT_DATA` (Main Store) | `0x97000..0xDFFFF` | 292 KiB | `OBJ_PANEL` calibration A/B at `0xDC000`/`0xDD000`; **276 KiB free** |
| `FL_OTA` (OTA Staging) | `0xE0000..0xE4FFF` | 20 KiB | Reserved for OTA loader staging & crash log |
| `PLAT_XDATA1` | `0xE5000..0xFBFFF` | 92 KiB | Unused |
| `FL_GLOB` (`PLAT_XDATA2`) | `0xFC000..0xFEFFF` | 12 KiB | `OBJ_SETTINGS` A/B at `0xFC000`/`0xFD000` (112 B of 3,840 B max) |
| SDK `key_mac` | `0xFF000..0xFFFFF` | 4 KiB | Never written |

---

## 6. Display Rendering, Physical Controls & MIDI Mapping

- **LCD**: ST7789V-class 240×240 IPS, RGB565 big-endian over `SPI1` (~44 MHz effective DMA), **no TE pin**. Rendered via 69,120 B strip canvas (`cv_px[240*144]`) in 3 horizontal bands: Header (`y=0..23`), Film viewport (`y=24..143`, 25 fps), Lower Panel (`y=144..239`, 4 ring dials + 27-key visual keyboard or 8 cue boxes). Fonts: Terminus BDF (`X0X_FONTSET=terminus`).
- **27-Key Keyboard (`F3..G5`, `NKEYS=27`)**: Conductive carbon-pill resistive matrix (NOT capacitive), scanned at 10 kHz (`909 Hz` full scan):
  - **Keys `0..19` (`F3..C5`)**: Dedicated SARADC rows (`PA7`/`PA8`) → **both velocity and continuous polyphonic pressure**.
  - **Keys `20..26` (`C#5..G5`)**: Probed via LED line (`PA10`) → **velocity only, NO polyphonic pressure**.
- **7 Quadrature Encoders**: `K1..K4` (active page parameters), `SELECT` (global `TONE`), `ALGO` (global `VIBRATO`), `PRESET` (7 presets).
- **14 Buttons**: `PLAY` (DRONE), `SEQ` (LOW HOLD), `ARP` (EPIC), `REC` (tap = MEMORY, hold 1 s = All Notes Off), `OCT-`/`OCT+` (octave; both at power-on = calibration), `SEL` (SPLIT page / hold+key split point), `GLO` (PRESSURE), `EDIT` (GLIDE), `FX` (WORLD), `ENV` (CUES), `SAVE` (store cue / hold on CUES = clear all), `HOME` (MAIN / double-tap = Controls sheet + CPU/XR/CELL readout / hold 1 s = reset preset macros), **`LFO` (unassigned stub)**.
- **MIDI (USB-MIDI + TRS MIDI IN only; no TRS OUT)**: Omni channel receive; Note On/Off (`0x90`/`0x80`), Poly Pressure (`0xA0`), Program Change (`0xC0` → preset `d1 % 7`), CC `20..43` mapped sequentially across all 6 pages (`MAIN 20..23`, `SPLIT 24..27`, `PRESSURE 28..31`, `GLIDE 32..35`, `WORLD 36..39`, `CUES 40..43`), CC `120`/`123` All Sound/Notes Off.

---

## 7. Preset Architecture & Persistence

- **Factory presets**: 7 immutable `.rodata` `preset_t` structs (`44 B × 7 = 308 B`). Users cannot edit oscillator/filter timbre params—only the 4 macro knobs per preset (`set.m[7][4]`).
- **Persisted `settings_t`**: 112 B (`SET_MAGIC = "FOW2"`, with legacy `FOW1` auto-migration) stored in atomic A/B 4 KiB flash sectors (`OBJ_SETTINGS` at `0xFC000`/`0xFD000`, CRC-32 commit header written last, max payload `3,840 B`).
- **Quiet-moment flash save (`app.c:2174-2189`)**: Because SPI NOR erase disables XIP and masks IRQs, `app_frame()` waits 3 s after the last edit **and** requires `eng_voices() == 0 && !ui.memory && !ui.cue_cur`, ducks audio (~7.5 ms τ, 300 ms max wait), writes flash, then unducks.
- **Minor upstream edge cases observed**:
  1. `app_backup_hold()` (`app.c:2257`) is a no-op, and `app_backup_playing()` (`app.c:2251`) checks `ui.sounding` only (misses cues/releasing tails).
  2. Root `firmware.json` omits `"screen-mirror"`, whereas generated `build/firmware.json` includes it.
  3. `film.c:679,741` drives visual raindrop count from raw `KM[3]` instead of STORY-modulated `ui.rain_now`.
  4. Header animation check `(now / 150u) != (ui.batt_at / 150u)` (`app.c:2213`) redraws the header at ~60 Hz during charging/low-battery states instead of ~6.7 Hz.
  5. `notes_move()` (`app.c:543-552`) skips the `0.85×`/`0.80×` velocity scaling on EPIC legato 5th/octave voices.

---

## 8. Documented Hardware Limits vs. Measurements Requiring Physical FM-1 Hardware

### A. Documented Hardware Limits (Verified in Linker Scripts, BSP & `build.py`)

- **SoC & Clock**: Dual-core JieLi AC791N / WL82 (`pi32v2 r3`), stock **360 MHz** (`PLL1 = 540 MHz`, `HSB = 180 MHz`, `LSB = 60 MHz`), single-precision FPU only (no `double`, no FMA).
- **Silicon Errata**:
  1. 32×32→64-bit integer multiplies adjacent to 16-bit loads corrupt registers at 360 MHz (`felucca-bsp/docs/CPU.md`; checked by `build.py`).
  2. Some units exhibit CPU1 shared-RAM misreads under load (`fm1_cpu1.h:25-36`; mitigated via check-words, 8 ms timeout, and `cpu2_fallback = true`).
- **Memory**: 512 KiB on-chip SRAM (no SDRAM/PSRAM), 1 MiB SPI NOR flash (`APP_SLOT = 581,564 B`), 2,816 B CPU2 user stack, 24,320 B CPU0 main stack, 7,936 B IRQ stack.
- **Audio**: Fixed ~44,117.647 Hz I2S Q23 stereo output, `APP_BLOCK = 256` frames = **5.803 ms** deadline, 90% overload hook; **no onboard analog line-in/ADC**.
- **Keys**: 20 keys (`0..19`) support velocity + pressure; top 7 keys (`20..26`) support **velocity only**.
- **MIDI / Comms**: USB-MIDI + UAC1 stereo In/Out + TRS MIDI **IN only** (no TRS OUT; USB host mode cannot supply 5 V VBUS). BLE/Wi-Fi disabled in `fm1.toml`.
- **Static Build Gates Enforced by `build.py`**: `_start` entry check, `.ram_text` no-calls check, `.app_ram` reachability & ±2 MiB jump-range check, no chip-ROM calls, no soft-double routines, no 64-bit mul near load warning, strict MMIO/register isolation outside `felucca-bsp`, SDK SHA-256 checks, and optional static worst-case stack analysis (`stack_check = true`, currently disabled in OFFWORLD's `fm1.toml`).

### B. Estimates & Runtime Properties Requiring Physical FM-1 Measurement

| Metric / Behavior | Why Physical FM-1 Hardware Is Required |
| --- | --- |
| **Real CPU% & Xrun Margin** | Host simulator (`0.3–1.1%` host CPU) and browser Wasm (`4–7%` host CPU) do **not** reflect 360 MHz AC791N cycles, XIP flash cache misses, or dual-core SRAM bus contention. Must measure `plat_cpu_pct()`, `fm1b_dbg.max_us`, and xruns in both 2-core and 1-core fallback modes. |
| **CPU1 Stack Watermark & Reliability** | Must check `plat_cpu2_stack()` against the 2,816 B limit and soak-test CPU1 check-word stability on real silicon. |
| **Real LCD FPS, Tearing & VCOM Flicker** | ST7789V has no TE pin and `fm1_lcd_panel` init is off; actual SPI1 DMA throughput, visual tearing, and CPU0 main-loop load during heavy UI + mirror traffic can only be seen on hardware. |
| **Key Matrix Velocity & Pressure Feel** | Carbon-pill resistance variance, pad wear, LED blanking flicker (`app_key_led_ok()`), and feel of non-pressure keys `20..26` require physical playing. |
| **Flash Erase Duration & Audio Ducking** | Real `fl_erase4k()` duration on Puya P25Q80 vs UC25HQ80 and whether 300 ms ducking is completely click-free on speaker/headphones. |
| **Analog DAC Quality & Headroom** | Real noise floor, headphone/speaker pop behavior, and distortion near Q23 full scale (`±8,300,000`). |
| **Battery Curve & P33 Charger Registers** | `plat.h:76-81` explicitly notes P33 charging registers (`0xA1`, `0x1A`, `0x19`) are *"not yet measured on an FM-1"* (external charger ICs would break charging-animation detection), and the linear `raw - 515` % curve is uncalibrated. |
| **USB Audio + Screen Mirror Coexistence** | Full-speed USB0 bandwidth sharing between duplex UAC1 audio, USB-MIDI, and pixel-delta mirror must be verified against real host OS USB stacks. |

---

## 9. Constraints & Risks for Introducing Drums, Bass, Guitar & Generative Sequencing

1. **`.pool` SRAM Ceiling (92.5% Full — Only 25.7 KiB Free)**: Adding PCM drums, waveguide delay lines, or extra FX buffers will fail linking immediately under fixed `app.ld`. Reclaiming RAM requires `ram_layout = "packed"` (+73 KiB immediately) plus reducing/replacing OFFWORLD-specific buffers (`mem_buf` 66 KiB, `dl_l+dl_r` 79 KiB, `rv_mem` 78 KiB, oversized `vb_l/vb_r` 4 KiB waste).
2. **Homogeneous 8-Voice Pool**: Sharing `V[8]` between pads, bass, guitar, and percussion causes rhythmic dropouts during voice stealing and `eng_shed()`. Dedicated per-engine voice pools are required.
3. **Single Master FX Bus & Limiter Pumping**: Routing kick/snare/sub-bass through 9 ms ensemble chorus, ping-pong delay, and 30 s reverb destroys punch and mono low-end coherence. Drum transients will trigger severe **0.75 s gain pumping** on `E.lim_env` (threshold 0.55) and slam the `±0.8` clipper during its 2.3 ms attack. Multi-bus routing (dry perc/bass, guitar drive/cab, pad/FX sends) is mandatory.
4. **Chunk-Rate (`CH = 32` / 0.73 ms) & Aliasing Limits**:
   - **Drums**: Kick pitch sweeps (1–5 ms) and snappy snare/hat transients need per-sample (or 4–8 sample) envelopes, not 32-sample chunks.
   - **Guitar (Karplus-Strong / Waveguide)**: Notes above ~1.38 kHz have period `< 32` samples and require fractional-delay interpolation (Thiran all-pass or linear/Lagrange) for accurate tuning, plus compact delay lines (~2.1 KiB per E2 string in float, ~1.1 KiB in int16).
   - **Guitar Distortion / Amp Sim**: Hard/asymmetric clipping on plucked strings at 44.1 kHz causes harsh aliasing unless paired with 2× oversampling or ADAA (antiderivative antialiasing), increasing float32 FPU cost.
5. **Single-Core `cpu2_fallback` Budget & XIP Contention**: Under `cpu2_fallback = true`, the combined multi-engine synth + sequencer must either fit inside 1 core (<90% of 5.8 ms) or gracefully degrade (e.g., reduce pad polyphony or disable chorus/high-order oversampling when `!plat_cpu2_on()`). Placing inner DSP loops in `PLAT_RAM_CODE` (27.3 KiB free) avoids dual-core XIP contention.
6. **Sequencer Timing Jitter**: `app_frame()` (16–40 ms) and once-per-block `Q[64]` draining (5.8 ms quantization) are far too coarse for industrial rhythms. The master clock, swing, probability/generative rules, and parameter locks **must run inside `eng_render()`** (per-chunk or sample-accurate).
7. **Persistence & Continuous Playback Deadlock**: `ST_PAYLOAD_MAX` is 3,840 B per store object, and OFFWORLD's auto-save refuses to write while any voice is active (`app.c:2176`). A continuously running generative soundtrack instrument will never reach a "quiet moment" automatically — BLACKWIRE needs explicit save/snapshot semantics and multi-object / `APP_STORE_POOL` storage in `PLAT_DATA` (276 KiB free).
8. **Control Surface Congestion**: 6 UI pages (`CC 20..43`) and 13 of 14 buttons are already assigned (`B_LFO` is the only free button). BLACKWIRE will need a cohesive, purpose-built control and page architecture rather than bolting menus onto OFFWORLD's layout.
