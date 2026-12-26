# BLACKWIRE — Phase 2.1: Musical Coherence and Transition Refinement

**Branch:** `phase-2.1/musical-coherence` (branched off Phase 2 `e752199`; `main` remains unmodified OFFWORLD `1e587ef`)  
**Firmware identity:** `FM-1_61000` (`BLKW`), Settings magic `"BKW2"` (`0x32574B42`)  
**Scope:** Strictly focused on pitch stability, centralized harmony, motif-based phrasing, coordinated instrument roles, isolated layer audition, and rendered-audio verification — no new presets, instruments, or visual feature expansion.

---

## 1. Pitch Instability Audit & Root-Cause Fixes

Auditing the entire Phase 2 DSP and modulation path identified **six concrete sources** of awkward pitch bends, out-of-tune chords, and unintended slides:

| Root Cause Found in Phase 2 | Measured / Audible Impact | Phase 2.1 Fix |
| --- | --- | --- |
| **1. Chord-wide pad pitch gliding** (`rhythm.c:136`, `engine.c:520`) | Every 2 bars, all 4 pad voices glided simultaneously across large intervals over `0.25–0.85 s`, causing pronounced seasick pitch bends on chord changes. | **Removed pad chord gliding completely (`kg = 0.0f`).** Implemented **common-tone amplitude-crossfade voice leading** across the 8-voice pool (`pad_bed_apply`): shared notes sustain motionlessly, outgoing notes fade through their release envelope, and incoming notes swell in at exact target pitch. |
| **2. Excessive ensemble chorus Doppler & pad wow/drift** (`engine.c:343,1286,1389`) | Chorus modulation (`154 * sin(0.55 Hz) + 15 * sin(6.2 Hz)`) induced **±44 cents** of continuous Doppler pitch warble on top of `±13c` wow and `±15c` drift. | Tuned Juno-style 3-tap chorus to `38 * sin(0.32 Hz) + 5 * sin(1.45 Hz)` (**±4.2 cents** silky width), capped wow (`<= ±1.8c`), drift (`<= ±2.2c`), symmetric detune (`±1.5–4.5c`), reverb mod (`±2.0` smp @ `0.23 Hz`, `< 0.25c`), and defaulted `vib = 0`. |
| **3. Hardcoded out-of-scale fifths & out-of-key fixed-Hz hum** (`engine.c:48,583,852`) | `KILLZONE` hardcoded `o2_semi = 7.0f` (`F#` in E Phrygian), `PAD_DIGITAL` hardcoded `o2_s = 19.0f` (`A` natural in F Dorian), and `NIGHTSTREETS` environmental air ran fixed `110 Hz / 165.4 Hz` (`A2`/`E3`) sines against `F Dorian`. | Restricted oscillator 2 on all pad archetypes strictly to unison (`0.0f`) or exact octave (`+12.0f`); removed fixed-Hz sine hum from `bw_env_t` (100% unpitched atmospheric air); snapped `o2_semi` and `rv_len` cleanly on preset switches. |
| **4. Unintended lead glides & random bass slides** (`engine.c:724`, `rhythm.c:363,476`) | Because `LEAD.active` remained `1` during its `0.8 s` release tail, every consecutive lead note glided `0.14–0.22 s` across wide leaps; bass fired probabilistic slides (`glide_k = 0.0014f`) and asymmetric sharp detune (`+11.2c`). | Defaulted both **Lead** (`lead_glide = 0.0f`, `glide_k = 1.0f`) and **Bass** (`slide = 0`, `glide_k = 1.0f`) to instant, accurately tuned pitch lock with symmetric micro-detune (`0.0c` center bias). |
| **5. Waveguide guitar loop phase-delay flattening** (`guitar.c:98`) | Subtracting a fixed `0.5` sample ignored the actual 1-pole loop low-pass phase delay $\tau_{\text{lp}} = \frac{1}{\omega}\arctan\frac{a\sin\omega}{1-a\cos\omega}$ and loop DC-blocker phase lead. | Expanded `GTR_MAX_DLY` to `720` samples (clean down to `C2`), implemented exact float32 loop-filter phase-delay compensation + **1st-order Thiran allpass** fractional delay (unity magnitude at all frequencies), and moved the DC blocker outside the resonant feedback loop. |
| **6. Accidental key-root transposition** (`app.c:214`) | Defaulting `key_root = 1` caused any tap on the lower manual octave to silently shift the preset's root key mid-song. | Defaulted `key_root = 0` (`OFF`; still selectable on `KEY` page). |

---

## 2. Centralized Harmonic Director (`dsp/harmony.h`, `dsp/harmony.c`)

All pitched instruments (**Pads, Bass, Guitar, and Lead**) now query a single shared `bw_harmony_t` context updated cleanly on bar boundaries:

- **Shared Context**: Active root MIDI, scale/mode, 32-bar section, 8-bar phrase position, harmonic tension curve (`0..1`), current chord tones/root/symbol, and upcoming chord lookahead (`next_degree`, `next_bass_midi`, `is_pre_change`, `is_cadence`).
- **Deliberate Modal Progressions (A & B cycles)** with clear tonic gravity and cadential resolution:
  - **`SAFEHOUSE` (`D2 Minor`, `74 BPM`)**: Bank A `Dm9 → Bbmaj7 → Fadd9 → Gm7`; Bank B `Dm9 → Cadd9 → Bbmaj7 → Am7`.
  - **`NIGHTSTREETS` (`F2 Dorian`, `102 BPM`)**: Bank A `Fm9 → Ebsus2 → Bbadd9 → Fm7`; Bank B `Fm9 → Abmaj7 → Bb → Cm7`.
  - **`KILLZONE` (`E2 Phrygian`, `128 BPM`)**: Bank A `E5 → C5 → D5 → F5` (`bII → i` slam); Bank B `E5 → F5 → G5 → D5`.
- **Minimal-Distance Voice Leading**: Common tones remain at their exact MIDI pitch across chord changes, while moving upper voices step smoothly (verified max average upper-voice movement **`2.00` semitones** across all 3 presets).
- **Live Chord Symbol Telemetry**: Displayed in real time inside the HUD oscilloscope (`Dm9`, `Bbmaj7`, `Fm9`, `E5`, `D5`, `F5`).

---

## 3. Motif-Based Phrasing & Coordinated Instrument Roles (`dsp/rhythm.{h,c}`)

Random per-step note rolls were replaced with curated, repeatable musical motifs structured in **`A – A' – B – A''`** 8-bar phrases:

- **Pads (`C3–D5`)**: Sustained voice-led harmonic foundation changing cleanly every 2 bars via amplitude crossfade.
- **Bass (`G1–D3`)**: Anchors the active chord root (`100%` downbeat chord-root lock), adds deliberate diatonic approach notes on pre-change bars, and in `KILLZONE` locks tightly to the guitar riff's exact rhythmic pillars.
- **Guitar (`D2–B4`)**:
  - `SAFEHOUSE`: Repeating 4-note clean chord-tone arpeggios during `CALL` bars, resting cleanly during `RESP` bars.
  - `NIGHTSTREETS`: Cohesive off-beat driven chord-tone arpeggios sitting in the pockets between kick and bass, thinning during `RESP` bars.
  - `KILLZONE`: Recognizable repeating Phrygian power-chord riffs & tight palm-muted chugs with deliberate open pockets on snare beats (`st = 4, 5, 12, 13`).
- **Lead (`D4–G5`)**: Enters strictly during `RESP` windows and `SPACE` breakdowns, playing recognizable 3–5 note motifs emphasizing chord tones on strong beats, diatonic passing tones on weak beats, clear tonic/chord resolution on Bar 8, and generous rests.
- **Percussion**: Anchors pacing and groove without competing against melodic phrasing, dropping out cleanly during `SAFEHOUSE` intro bars 1–2 and `SPACE` breakdown bars 1–4.

---

## 4. Isolated Layer Audition Controls

To simplify critical listening and layer-by-layer inspection in the browser emulator (and on FM-1 hardware):

- **`ENV` button** (panel top row): Cycles isolated layer audition: **`ALL` → `SOLO:PAD` → `SOLO:BAS` → `SOLO:GTR` → `SOLO:LED` → `SOLO:DRM` → `ALL`**.
- **`LFO` button** (panel top row): Instantly returns to **`ALL` (Full Mix)** or toggles back to the last auditioned layer.
- **`ARP` button**: Continues toggling **Percussion Mute (`[NO DRM]`)** instantaneously.
- **Independent Lead Bus**: `LEAD` now renders onto its own stereo dry/send bus (`lead_l/r`, `send_led_l/r`) with real per-layer metering (`lvl_lead`), so `GTR` and `LED` isolate completely independently with zero bleed into spatial FX.
- **MIDI CC 31**: Selects isolated layer audition externally.

---

## 5. Rendered-Audio Analysis, Automated Tests & Hardware Resource Budget

Verified reproducibly via `scripts/verify_phase2.sh --clean`:

### Rendered Audio Pitch & Harmonic Verification (`tests/dsp_unit_test.c` — 590 Assertions Passed)
- **Bass Pitch Accuracy (Goertzel DFT, 3 modes × 4 pitches D2/F2/E2/A2)**: max error **`1.0` cent**, early-to-late sustain drift `<= 3.0` cents.
- **Waveguide Guitar Pitch Accuracy (Goertzel DFT, 3 modes × 6 strings E2–E4)**: max error **`1.0` cent**.
- **Pad Pitch Accuracy (Goertzel DFT, all 3 presets isolated dry `SOLO_PAD`)**: max error **`3.0` cents**, zero wobble/sweep.
- **Chord Voice Leading**: max average upper-voice movement **`2.00` semitones** across 32 bars; smooth crossfade verified.
- **32-Bar Harmonic Synchronization (96 total bars across all 3 presets)**: **`0` accidental out-of-scale notes**, **`100%` downbeat bass chord-root lock**, high chord-tone emphasis across Guitar & Lead, zero `SAFEHOUSE` call/response clashes, density contrast `76 < 342 < 538`.
- **Deterministic Motif Repetition & Variation**: Identical seed yields bit-identical note/rhythm sequences; distinct seeds select distinct motifs.
- **Isolated Layer Audition**: All 5 solo layers audible & bounded; `SOLO_DRM` + `drums_muted = 1` verified pure silence (`< 0.0005` peak, zero bus bleed).
- **60-Second Continuous Soak & Fallbacks**: peak `-0.03 dBFS`, DC `0.01258`, reverb `FREEZE`, oscilloscope, and 1-core fallback all pass.

### Host Simulator Integration Tests (53 Assertions Passed)
- `tests/bw_presets.txt`: **25 / 25 passed** (includes `ENV`/`LFO` solo audition checks, `ARP` drum mute, manual keyboard chord, all 3 presets).
- `tests/bw_controls.txt`: **19 / 19 passed** (macros, `FREEZE`, all 5 pages, `ENV`/`LFO` solo, `SAVE` + reboot persistence).
- `tests/bw_midi.txt`: **9 / 9 passed**.

### Native FM-1 Firmware & Resource Headroom (`build/sizes.json`, `stack_depth.py`)

| Metric | Phase 2 | **Phase 2.1** | Headroom / Status |
| --- | ---: | ---: | --- |
| **Flash (`blackwire.bin`)** | `161,896 B` | **`167,896 B`** (`28.9%`) | **`413,668 B` free** (`581,564 B` slot) |
| **Total SRAM (`packed`)** | `304,788 B` | **`314,052 B`** (`66.1%`) | **`161,084 B` free** (`475,136 B` total, `8,192 B` spare) |
| — RAM code (`.ram_text`) | `5,428 B` | **`5,428 B`** | `1,669 insns, no calls` (`ok`) |
| — `.data + .bss` | `62,976 B` | **`72,240 B`** | Adds `bw_harmony_t`, independent Lead/Send buses, `720`-smp guitar delay |
| — Audio/UI `.pool` | `236,372 B` | **`236,372 B`** | Full 38K FDN reverb, 2K 3-tap chorus, 16K stereo ping-pong delay |
| **WebAssembly (`app.wasm`)** | `158,695 B` | **`165,164 B`** (`162 KiB`) | Self-contained `1.6 MB` bundle (`words/3416fa6d13.json`) |
| **Static Stack (`stack_depth.py`)** | `1,364 B` main / `1,164 B` audio / `464 B` CPU1 | **`1,364 B` main / `1,204 B` audio / `468 B` CPU1** | All 5 native safety checks `ok` (zero soft-`double`, `felucca-bsp`-only MMIO) |
