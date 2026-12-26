# BLACKWIRE — Phase 1 Report: Generative Rhythm Foundation

Branch: `phase-1/generative-rhythm-foundation` (branched off `phase-0/technical-foundation`; `main` remains untouched OFFWORLD baseline `1e587ef`).

---

## 1. Summary of Phase 1 Implementation

BLACKWIRE Phase 1 transforms the OFFWORLD drone synth foundation into a synchronized, multi-bus generative rhythm & bass instrument while remaining strictly within FM-1 hardware constraints:

### Core Architecture & Modules
1. **Sample-Accurate Musical Clock ([`dsp/clock.h`](../../dsp/clock.h), [`dsp/clock.c`](../../dsp/clock.c))**:
   - Runs strictly inside [`eng_render()`](../../dsp/engine.c) (zero display-refresh timing dependency).
   - Pure `uint32_t` Bresenham rational accumulator at **96 PPQN** (`DENOM = 275,625 = 600 × 44,100 / 96` exact; zero floating-point drift, zero `double`, zero 64-bit multiplies).
   - Supports BPM (`50–180`), beats & bars, start/stop, 16th/32nd subdivisions, odd-16th swing (`0–100%` → `50%–66.7%` triplet feel), quantized musical events (`NOW`, `16TH`, `BEAT`, `BAR`), and deterministic 32-bit seeded hashing (`bw_hash32` / `bw_hashf`).
2. **Hybrid Percussion Engine ([`dsp/drums.h`](../../dsp/drums.h), [`dsp/drums.c`](../../dsp/drums.c), [`dsp/drum_transients.h`](../../dsp/drum_transients.h))**:
   - Combines real-time float32 per-sample synthesis with **5 compact original 8-bit transient ROM tables** stored in XIP flash (`2,432 B` total `.rodata`, generated reproducibly by [`scripts/gen_transients.py`](../../scripts/gen_transients.py), MPL-2.0, zero third-party samples).
   - 9 dedicated, non-stealing voices with sample-accurate sub-block trigger offsets:
     - `DRM_KICK_DEEP` (warm sub-heavy sweep + click transient, mono dry)
     - `DRM_KICK_IND` (dual-stage industrial stomp + punch transient + asymmetric saturation)
     - `DRM_SNARE` (tuned body + wire SVF noise + snap transient + grit drive)
     - `DRM_BRUSH` (soft-attack bandpass noise brush + woody tap for restrained ambient grooves)
     - `DRM_HAT_C` & `DRM_HAT_O` (6-osc inharmonic metallic cluster + HPF noise, automatic 3.5 ms open-hat choke)
     - `DRM_METAL` (2-op inharmonic FM pipe/anvil + clang transient + resonant bandpass)
     - `DRM_IMPACT` (hydraulic/mechanical slam + latch transient + Space send)
     - `DRM_TEX` (sweeping resonant noise riser/steam transitional texture)
3. **Dedicated Monophonic Bass Engine ([`dsp/bass.h`](../../dsp/bass.h), [`dsp/bass.c`](../../dsp/bass.c))**:
   - Isolated from poly pad stealing; supports `BASS_SUB` (pure fundamental + warm sub), `BASS_CLEAN` (polyBLEP saw/pulse + sub through 24 dB cascaded TPT SVF), and `BASS_IND` (dual detuned saw/pulse + acidic SVF + asymmetric overdrive with clean sub-fundamental preservation).
   - Sample-accurate trigger offsets, sample-accurate rhythmic gate countdown, accent boost, and smooth exponential slide/portamento.
4. **Generative Rhythm & Scale-Aware Bass Engine ([`dsp/rhythm.h`](../../dsp/rhythm.h), [`dsp/rhythm.c`](../../dsp/rhythm.c))**:
   - Uses an **8-bar phrase grammar** (core anchor bars `0–2`, turnaround bar `3`, evolved B-phrase bars `4–6`, coherent fill & transition bar `7`) with phrase-level modal root movement and seeded deterministic variation (`bw_hashf`).
   - Supports density, syncopation, accents, probability, occasional automatic + manual fills (`REC`), and 8 musical scales (`MINOR`, `DORIAN`, `PHRYGIAN`, `HARM MIN`, `MAJOR`, `LYDIAN`, `PENTA`, `ARABIC`).
5. **Multi-Bus Engine, Presets & Performance Controls ([`dsp/engine.c`](../../dsp/engine.c), [`app.c`](../../app.c))**:
   - **3 provisional demonstration presets**:
     - `01 SAFEHOUSE` (78 BPM, D2 Minor, `BASS_SUB`, soft atmospheric pad bed + minimal brushed/deep percussion)
     - `02 NIGHTSTREETS` (104 BPM, F2 Dorian, `BASS_CLEAN`, moody pads + hypnotic synth bass pulses + restrained syncopated groove)
     - `03 KILLZONE` (128 BPM, E2 Phrygian, `BASS_IND`, aggressive industrial stomp, metallic perc, mechanical impacts & distorted bass)
   - **4 primary macros (`MAIN` page K1–K4)**: `INTENSITY`, `GRIT`, `MOTION`, `SPACE` with sweetspot zones and smooth ~35 ms block-rate glide.
   - **`PLAY` reassigned** to Start/Stop generative playback while preserving full live manual 27-key pad performance (plus optional low-octave live root-follow).
   - **Unique BLACKWIRE identifiers**: `name = "blackwire"`, `id_prefix = "FM-1_610"` (dev `FM-1_61000`), `usb_product = "BLACKWIRE FM-1"`, `APP_BACKUP_MAGIC = "BLKW"`, `SET_MAGIC = "BKW1"`.
   - **Safety workflows**: Inherited `automerge.yml` and `auto-release.yml` automatic triggers disabled (`workflow_dispatch` only); `build.yml` release/Pages publishing disabled during active development.
   - **Minimal original Phase 1 telemetry UI**: High-contrast tactical telemetry (`BLACKWIRE`, `RUN/STP`, `BPM`, `BAR.BEAT`, 16-step drum/bass playhead, `DRM/BAS/PAD/MST` meters, degradation/core indicator, 4 macro gauges, 27-key live strip). OFFWORLD's `film.c` / `ui_gfx.h` visual identity removed from this branch.

---

## 2. Memory, Stack & Resource Budget Analysis

Switching to `ram_layout = "packed"` (`device/app_packed.ld`) and reclaiming OFFWORLD's `film.c`, `MEMORY` cloud (`66 KiB`), `WORLD`/`RAIN`, oversized `vb_l/r`, and oversized delay/reverb rings yielded a massive headroom gain:

| Metric | Phase 0 OFFWORLD (fixed `app.ld`) | Phase 1 BLACKWIRE (`ram_layout = "packed"`) | Delta / Headroom |
| --- | ---: | ---: | --- |
| **App Flash Image** (`APP_SLOT = 581,564 B`) | 172,868 B (29.7%) | **143,344 B (24.6%)** | **−29,524 B** (**438,220 B free**) |
| **Total SRAM Used** (`475,136 B` packed cap) | 376,248 B (`.pool` 92.5% full) | **269,896 B (56.8%)** | **−106,352 B** (**205,240 B free**, 8,192 B kept spare) |
| — `RAMTEXT` (`.ram_text`) | 5,428 B | **5,428 B** | 0 B DSP in RAM yet (reserved for Phase 2/4 profiling) |
| — `.data + .bss` | 52,452 B | **52,180 B** | −272 B (includes 3-bus audio buffers + clock/drums/bass/rhythm) |
| — `.pool` | 318,368 B (only 25,696 B free) | **212,276 B** | **−106,092 B** (129,252 B DSP FX + 83,024 B platform canvas/mirror/backup) |
| **Original Transient ROM** (`.rodata` in XIP) | 0 B | **2,432 B** | 5 compact 8-bit attack transients, 0 B SRAM |
| **Wasm Binary (`app.wasm`)** | 216,087 B | **135,060 B** | **−81,027 B** (`1.5 MiB` total standalone bundle incl. eSpeak + fonts) |

### Static Stack Depth Verification (`fm1-base/tools/stack_depth.py`)

| Stack | Worst-Case Static Depth | Hardware Limit | Utilization |
| --- | ---: | ---: | ---: |
| **CPU0 Main (`_start → app_frame`)** | **1,428 B** | 24,320 B | **5.9%** |
| **CPU0 Audio IRQ (`eng_render`)** | **1,032 B** | — | — |
| **CPU0 Nested Interrupts Total** (audio + TIMER5 + fault) | **2,328 B** | 7,936 B | **29.3%** |
| **CPU2 Worker (`pad_voices_render`)** | **420 B** | 2,816 B | **14.9%** |

### Explicit Resource Budgets & Multi-Tier Graceful Degradation Policy

- **Core split**: CPU2 renders the 6 polyphonic pad voices (1-block pipeline); CPU1 runs sample-accurate clock, generative rhythm, hybrid percussion, monophonic bass, and multi-bus FX synchronously (zero pipeline latency on drums/bass).
- **Multi-tier overload degradation (`app_overload()` → `eng_shed()`)**:
  - **Tier 0 (Full, 2-core)**: 6 pad voices, 3-tap ensemble chorus, 6-osc metallic hats, modulated 8-line FDN reverb.
  - **Tier 1 (Mild / Automatic 1-core `cpu2_fallback` floor)**: Pad voices capped at 4, lightweight 1-tap chorus.
  - **Tier 2 (Heavy)**: Pad voices capped at 3, chorus bypassed, 3-osc hats, reverb delay modulation disabled.
  - **Tier 3 (Emergency)**: Pad voices capped at 2, quietest pad voice shed immediately, generative pad bed paused — **kick, snare, bass, and clock stay intact**.
  - **Hysteresis recovery**: Steps down 1 tier after 64 consecutive overload-free blocks (~370 ms), never dropping below Tier 1 while `!plat_cpu2_on()`.

---

## 3. Automated Test Results

Run the entire Phase 1 verification suite with `scripts/verify_phase1.sh --clean`:

| Test Suite / Target | Result | Details |
| --- | --- | --- |
| **C DSP Unit & 60s Soak (`tests/dsp_unit_test.c`)** | **PASS (1,369 / 1,369 assertions)** | Exact 96-PPQN timing (±1 sample over 8 bars @ 120 BPM), exact swing (`66.7%` triplet at 100%), quantized bar command alignment, all 9 percussion voices + open-hat choke, all 3 bass modes + rhythmic gating, bit-exact seeded determinism, 8-bar evolution (non-monotonous), 8-scale compliance, preset contrast (`14 < 66 < 202` hits), 60 s multi-preset soak (`peak = -0.88 dBFS`, `DC = 0.00638`, zero NaN/Inf/overflow), overload escalation/recovery (`0 → 3 → 0`) & 1-core fallback floor. |
| **Host Sim: `tests/bw_presets.txt`** | **PASS (18 / 18 assertions)** | `SAFEHOUSE` (`-14.1 dBFS`), `NIGHTSTREETS` (`-14.1 dBFS`), `KILLZONE` (`-13.3 dBFS`), PLAY start/stop, quantized preset switches, live manual keyboard chords over playback (`1.4%` host CPU). |
| **Host Sim: `tests/bw_controls.txt`** | **PASS (12 / 12 assertions)** | K1–K4 macro sweeps, `CLOCK` / `KEY` / `MIX` pages, `OCT+`, explicit `SAVE` + `reboot` flash persistence. |
| **Host Sim: `tests/bw_midi.txt`** | **PASS (9 / 9 assertions)** | MIDI Program Change (`0..2`), CC `20..23` macro mapping, MIDI Note On/Off. |
| **Native FM-1 Firmware (`build/blackwire.fwsc`)** | **PASS (all 5 checks `ok`)** | Identity `FM-1_61000`, `.ram_text` no calls, no 64-bit mul near load, no soft-double, packed SRAM headroom, BSP-only MMIO isolation. |
| **Browser Emulator (Headless Chromium)** | **PASS** | `build/emulator/` (`1.5 MiB`) verified at `http://127.0.0.1:8092/emu/`: `AudioWorklet` boot, local `27bed5e02a.json` words + local Barlow fonts (HTTP 200, zero external requests), `PLAY` toggle & live step/meter animation, manual key press during playback, `PRESETS` cycling (`SAFEHOUSE` → `NIGHTSTREETS` → `KILLZONE`), and Web MIDI `MIDI ports` selector. |

---

## 4. Outstanding Risks & Notes

1. **Physical FM-1 Hardware CPU% & Xrun Load (Unmeasured)**: Host (`0.4–1.4%`) and browser Wasm (`1–3%`) CPU numbers do not represent 360 MHz AC791N hardware execution. Running drums + bass + tempo delay + 8-line reverb on CPU1 simultaneously with CPU2 pads must be profiled on physical hardware (and hot loops moved into `PLAT_RAM_CODE` if needed, where 27.3 KiB is currently free).
2. **Manual Desktop Audio & Web MIDI Listening Required**: Headless Chromium verifies Wasm/AudioWorklet execution and UI/Web MIDI wiring, but human listening tests on desktop Chrome and Edge are required to evaluate musical balance, drum punch, bass/kick separation, macro curves, and live hardware MIDI controller feel.
3. **Upstream `fm1-base` `stack_check = true` Quirk**: Upstream `fm1-base/tools/build.py:1090` only emits `.opt.ll` IR files when `ir_pass` is configured, so `stack_check = true` in `fm1.toml` fails unless `ir_pass` is used. Static stack depth is verified directly via `fm1-base/tools/stack_depth.py build/blackwire.dis build/blackwire.elf` in `scripts/verify_phase1.sh`.
4. **Release Metadata Intentionally Incomplete**: `fm1.toml` omits `install` and `screenshot` (causing a benign non-release warning) so accidental `--release` builds are blocked until Phase 5.

---

## 5. Desktop Listening Test Instructions (Chrome & Edge)

On your local desktop machine (with the repo checked out on branch `phase-1/generative-rhythm-foundation`):

```bash
# Build and launch the self-contained Phase 1 browser emulator locally
scripts/serve_emulator.sh --rebuild
```

Then open **`http://localhost:8080/emu/`** (or `http://127.0.0.1:8080/emu/`) in **Chrome** or **Edge** desktop and click **Switch on**.

### Recommended Listening Checklist

1. **Preset 01 — `SAFEHOUSE` (78 BPM, D2 Minor)**:
   - Press **`PLAY STOP`** (or keyboard **`P`**).
   - Listen for soft atmospheric pad chords, minimal deep kick & soft brushed percussion, subtle metallic accents, and sparse low sub-bass anchors.
   - Play notes on the virtual keyboard (or computer keys `Q..I` / `A..K` / `1..0`) over the backing groove; notice low-octave keys update the generative root cleanly.
2. **Preset 02 — `NIGHTSTREETS` (104 BPM, F2 Dorian)**:
   - Turn **`PRESETS`** clockwise 1 click (change quantizes cleanly to the next bar boundary!).
   - Listen for the hypnotic pulsing clean synth bass, restrained syncopated kick/snare/hat groove, and moody pad bed.
   - Sweep **`KNOB1` (INTENSITY)** from `STILL` → `ASSAULT`, **`KNOB2` (GRIT)** from `CLEAN` → `CRUSH`, **`KNOB3` (MOTION)** from `DRIFT` → `FRENZY`, and **`KNOB4` (SPACE)** from `DRY` → `VOID`. Confirm transitions are smooth and click-free.
3. **Preset 03 — `KILLZONE` (128 BPM, E2 Phrygian)**:
   - Turn **`PRESETS`** clockwise 1 click.
   - Listen for stomping industrial kicks, crushed snare, driving 16th hats, metallic clangs, mechanical impacts, and aggressive distorted bass.
   - Let it run across 8 bars to hear the phrase evolution and bar-8 fill + noise transition riser, or tap **`REC`** (`O`) anytime to queue a manual fill.
4. **Sub-Pages & Web MIDI**:
   - Press **`SEQ`** to test `CLOCK` (`BPM`, `SWING`, `SEED`, `QUANT`), **`SEL`** for `KEY` (`ROOT`, `SCALE`, `K>R`, `PRESSURE`), **`FX`** for `MIX` (`DRM`, `BAS`, `PAD`, `FX`), and **`HOME`** to return to `MAIN`.
   - Click **MIDI ports** in the toolbar to test external USB-MIDI controller playback, Program Change (`0–2`), and CC `20–23` macro control.
5. **Feedback to Capture Before Phase 2**:
   - Overall mix balance between Drums, Bass, and Pad across all 3 presets.
   - Character of each percussion sound (kick weight, industrial grit, brush softness, hat brightness, metallic/impact presence).
   - Bass tone across `SUB` / `CLEAN` / `IND` and rhythmic pulse tightness.
   - Macro feel and sweetspot placement for `INTENSITY`, `GRIT`, `MOTION`, and `SPACE`.
