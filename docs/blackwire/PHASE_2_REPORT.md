# BLACKWIRE — Phase 2: Sonic Depth and Immersion Report

**Branch:** `phase-2/sonic-depth-and-immersion` (branched off Phase 1 `251d9ba`; `main` remains unmodified OFFWORLD `1e587ef`)  
**Firmware identity:** `FM-1_61000` (`BLKW`), Settings storage magic `"BKW2"` (`0x32574B42`)  
**Build scope:** Development preview & engineering evaluation only — **not** merged to `main`, **no** public `.fwsc` firmware release, **no** physical FM-1 flashing.

---

## 1. Forensic Sonic Audit: OFFWORLD vs Phase 1 & Restored Atmospheric Depth

Product-owner listening tests after Phase 1 confirmed that synchronization, percussion, bass, macros, and the browser emulator worked reliably, but the sound lacked the lush, enveloping depth of a cinematic soundtrack instrument. Comparing upstream OFFWORLD (`main:dsp/engine.c`) against BLACKWIRE Phase 1 revealed five specific sonic losses:

| Area | Upstream OFFWORLD (`main`) | BLACKWIRE Phase 1 | BLACKWIRE Phase 2 Resolution |
| --- | --- | --- | --- |
| **FDN Reverb Pool & Modulation** | 38–39K samples (8-line Householder FDN), **linear-interpolated** LFO modulation on lines 1, 4, 6 | Downsized to 28K samples, integer-only modulation, input scaled `0.35×`, wet `1.0×` | Restored **38,000-sample** (`76,000 B`) 8-line Householder FDN with **linear-interpolated modulated lines**, full lush gain (`0.88×` in, `1.55×` wet), pre-delay + shimmer + `FREEZE` (`SPACE >= 122`) |
| **Ensemble Chorus** | 2,048-sample (`8,192 B`) stereo **3-tap dual-LFO linear-interpolated** chorus | Simplified 1,024-sample single-LFO chorus | Restored full **2,048-sample 3-tap dual-LFO linear-interpolated** ensemble chorus (`8,192 B`) |
| **Pad Voice Architecture** | Expressive slow swells, rich detune spread, slow drift & filter motion | 6 simplified pad voices, static 3-note drone chords, minimal stereo drift | Expanded to **`ENG_NV = 8` poly pad voices** across **4 archetypes** (`PAD_CINEMATIC`, `PAD_BRASS`, `PAD_ETHEREAL`, `PAD_DIGITAL`) with dual-detuned PolyBLEP oscillators, sub-octave body, slow breathing filter LFO, oscillator drift, and stereo pan movement |
| **Melodic & Guitar Layers** | Polyphonic drone/lead only | Drums + Mono Bass + static Pad bed (no guitar, no lead) | Added **3-string fractional-delay Karplus-Strong waveguide guitar** (`dsp/guitar.{c,h}`) with pick-position comb excitation, algebraic float32 **ADAA overdrive**, and **4×12 cabinet EQ**, plus a **dedicated portamento melodic lead** (`bw_lead_t`) |
| **Environmental Atmosphere** | Filtered ambient textures / rain / wind character | Absent | Added subtle **living environmental air layer** (`bw_env_t`) tailored per scene (shelter rain hush, nocturnal metropolis neon air, ducked sub-reactor dread) |

All restored and new capabilities are integrated natively into BLACKWIRE's independent multi-layer architecture (preserving `clock`, `drums`, `bass`, `guitar`, `rhythm`, dual-core `pad_voices_render`, and macro control) rather than reverting to OFFWORLD.

---

## 2. Expanded Sound Palette

### A. Four Polyphonic Pad Archetypes (`ENG_NV = 8`, `dsp/engine.c`)
- **`PAD_CINEMATIC` (Warm Cinematic Pad)**: Warm detuned saw + soft sub-octave + slow breathing low-pass filter LFO + wide stereo drift.
- **`PAD_BRASS` (Dark Analog Brass)**: Dual detuned saws + expressive slow-swelling brass filter envelope (`env_f` sweep) with subtle analog saturation.
- **`PAD_ETHEREAL` (Airy Ethereal Pad)**: Shimmering upper-harmonic fifth/octave overtone pair + airy high-passed breath noise + wide slow stereo pan modulation.
- **`PAD_DIGITAL` (Evolving Digital Texture)**: Phase-modulated bell/metallic carrier-modulator pair with evolving index drift and crisp upper shimmer.

### B. 3-String Waveguide Guitar Engine (`dsp/guitar.{c,h}`)
- **Physical string model**: 3 independent fractional-delay Karplus-Strong waveguides (`GTR_MAX_DLY = 560` samples each, covering D2–D6 with linear interpolation and loop-filter phase-delay compensation).
- **Pick-position comb excitation**: Low-pass shaped noise + fundamental warmth + pick-position comb notch for authentic plucked-string body.
- **Three tonal modes**:
  - `GTR_CLEAN`: Crystal-clear ambient arpeggio plucks routed generously into tempo-synced ping-pong delay and FDN reverb (`SAFEHOUSE`).
  - `GTR_DRIVE`: Warm nocturnal tube-pushed arpeggio & muted answering tones (`NIGHTSTREETS`).
  - `GTR_DIST`: Tight pre-drive high-pass (`~95 Hz`) → **algebraic float32 first-order ADAA soft-clipper** ($F(x) = \sqrt{1+x^2} - 1$, zero overflow, no `double` routines) → **4×12 cabinet EQ** (resonant `~1.7 kHz` mid-bite + `~4.2 kHz` speaker roll-off), supporting both tight palm-muted chugs and sustained harmonic-feedback power chords (`KILLZONE`).

### C. Atmospheric Melodic Lead & Living Environmental Layer (`dsp/engine.c`)
- **`bw_lead_t`**: Dedicated expressive portamento synth lead (vibrato + expressive filter envelope + stereo delay/reverb send) used by the arranger for sparse haunting call-and-response motifs.
- **`bw_env_t`**: Lightweight scene-specific environmental bed (filtered pink-ish rain/shelter hush in `SAFEHOUSE`, subtle wet-asphalt city hum in `NIGHTSTREETS`, sub-reactor dread ducked against percussion in `KILLZONE`), keeping scenes alive even during quiet breakdowns.

---

## 3. Generative Arrangement & Musical Interaction (`dsp/rhythm.{c,h}`)

Phase 2 replaces the short loop-like rhythm engine with a **32-bar macro arranger** (`4 sections × 8 bars`, cycling with long-form variation):

1. **`BREATHE` (Bars 1–8)**: Spacious opening — sustained harmonic bed + environmental air; clean guitar enters gently on Bar 2; drums enter with restraint (`SAFEHOUSE` holds drums silent for Bars 1–2 so the harmonic bed establishes first).
2. **`EMERGE` (Bars 9–16)**: Groove, bass counterpoint, and call-and-response guitar/lead interplay develop.
3. **`DRIVE` (Bars 17–24)**: Full multi-layer lift with accents, syncopated motion, and phrase-end fills.
4. **`SPACE` (Bars 25–32)**: Tasteful **4-bar breakdown** where percussion drops out cleanly (leaving sustained chords, drifting guitar/lead echoes, and atmosphere), followed by a 4-bar rebuild and transition fill.

- **Evolving 4-Voice Chord Voicings**: Each bar selects modal voicings (root, 5th, 3rd/sus2, 7th/9th) aligned to an 8-bar scene progression, crossfading smoothly across the 8-voice pad pool.
- **Call-and-Response Phrasing**: 2-bar `CALL` phrases (guitar plucks/riffs) alternate with 2-bar `RESP` phrases (sparse atmospheric melodic lead motifs), deliberately leaving open rhythmic pockets so layers never collapse into a wall of noise.
- **Percussion-Free Musicality**: Pressing **`ARP`** instantly toggles **Percussion Mute (`[NO DRM]`)**. With percussion completely disabled, the harmonic pad bed, bass movement, waveguide guitar, melodic lead, and environmental air continue evolving musically across all 32-bar sections.

---

## 4. Rebuilt Demonstration Presets

| # | Scene | BPM / Key | Musical Identity | Visual HUD Theme |
| --- | --- | --- | --- | --- |
| `01` | **`SAFEHOUSE`** | `74 BPM` · `D2 Minor` | Warm, spacious, contemplative shelter soundtrack. `PAD_CINEMATIC` + `PAD_ETHEREAL`, deep sub-bass (`BASS_SUB`), clean ambient waveguide guitar (`GTR_CLEAN`) blooming into ping-pong delay & FDN reverb, soft brushed percussion, and subtle shelter rain hush. | Warm Amber + Shelter Teal (`BREATHE` horizon bars & soft scanline) |
| `02` | **`NIGHTSTREETS`** | `102 BPM` · `F2 Dorian` | Mysterious nocturnal cyberpunk metropolis. Dark analog brass (`PAD_BRASS`) + evolving digital textures (`PAD_DIGITAL`), clean hypnotic synth bass (`BASS_CLEAN`), driven nocturnal guitar (`GTR_DRIVE`), haunting portamento noir lead, swinging electro-industrial groove, wet neon city air. | Electric Cyan + Neon Violet (rising telemetry pillars & vertical phase sweep) |
| `03` | **`KILLZONE`** | `128 BPM` · `E2 Phrygian` | Aggressive, industrial, guitar-driven combat cue without becoming a wall of noise. Distorted ADAA waveguide power riffs & tight palm-muted chugs (`GTR_DIST`) carved with open pockets for industrial kick/snare/metallic hits, distorted bass (`BASS_IND`), tight dark Phrygian drone pad, and ducked sub-reactor dread. | Crimson + Hazard Amber (reactive threat brackets & peak-hold bars) |

---

## 5. Original Animated Cyberpunk Tactical HUD (`app.c`)

BLACKWIRE Phase 2 introduces a completely original, lightweight, music-reactive `240×240` display architecture built purely on integer `gfx.c` primitives (`~22 fps`, zero OFFWORLD visual assets or city/blimp graphics):

- **Top Telemetry Strip (`y = 0..23`)**: Scene-tinted `BLACKWIRE` wordmark, transport pill (`RUN`/`HOLD`), BPM, `Bar.Beat`, and live audio CPU `%`.
- **Scene Header & Section Badge**: Preset number badge (`01`/`02`/`03`), scene name, and live 32-bar section badge (`BREATHE` / `EMERGE` / `DRIVE` / `SPACE`).
- **Tactical Signal Oscilloscope (`y = 46..98`)**: Corner tactical brackets framing a live **64-point audio waveform oscilloscope** (`eng_get_scope()`), overlaid with active key/scale, `CALL` / `RESP` / `FILL` indicator, and scene-specific music-reactive animations (breathing shelter horizon / cyberdeck pillars & phase beam / crimson threat brackets & peak-hold meters).
- **3-Layer 16-Step Matrix**: Simultaneous live step activity for Drums (top), Guitar (middle), and Bass (bottom).
- **5 Live Layer Telemetry Badges**: `DRM` (or red `D-X` when muted), `BAS`, `GTR`, `PAD`, and `LED`, each with a live per-layer meter bar.
- **Macro & Page Deck**: 4 macro tiles (`INT`, `GRT`, `MOT`, `SPC`, showing semantic zones + `FREEZE` when `SPACE >= 122`), plus pages `CLOCK`, `KEY`, `MIX` (`DRM`/`BAS`/`GTR`/`PAD`), and `SYS` (`QUALITY`, `FX`, `VIB`, `AMT`), above the 27-key live piano strip.

---

## 6. Hardware Feasibility, Memory, Stack & Quality Tiers

### Measured Static Memory & Build Footprint (Phase 0 vs Phase 1 vs Phase 2)

All native measurements come directly from `fm1-base/tools/build.py .` (`build/sizes.json`) and `fm1-base/tools/stack_depth.py` using the pinned JieLi `pi32v2` toolchain (`ram_layout = "packed"`):

| Metric | Phase 0 (OFFWORLD `main`) | Phase 1 (Rhythm Foundation) | Phase 2 (Sonic Depth & HUD) | Hardware Limit / Headroom |
| --- | ---: | ---: | ---: | --- |
| **Flash image (`blackwire.bin`)** | `171,696 B` | `143,344 B` | **`161,896 B`** (`27.8%`) | `581,564 B` slot (**`419,668 B` free**) |
| **Total SRAM used** | `369,856 B` (`77.8%`) | `269,896 B` (`56.8%`) | **`304,788 B`** (`64.1%`) | `475,136 B` packed (**`170,348 B` free**, `8,192 B` spare) |
| — RAM code (`.ram_text`) | `5,428 B` | `5,428 B` | **`5,428 B`** (`1,669 insns, no calls`) | Passes `ram_text` check |
| — `.data + .bss` | `78,732 B` | `59,664 B` | **`62,976 B`** | Static DSP structs & UI state |
| — Audio/UI pool (`pool`) | `285,688 B` | `204,792 B` | **`236,372 B`** | Includes 38K FDN (`76 KB`), 2K Chorus (`8 KB`), Delay (`48 KB`), 3-string Guitar (`~7 KB`) |
| **Native `.fwsc` package** | `625,882 B` | `597,507 B` | **`616,059 B`** | Identity `FM-1_61000` (not published) |
| **WebAssembly (`app.wasm`)** | `164,893 B` | `135,127 B` | **`158,695 B`** (`155 KiB`) | Self-contained bundle `1.5 MB` |
| **Main stack (static max)** | — | `1,364 B` | **`1,364 B`** | `_start > ... > ann_send` |
| **Audio ISR stack (`ssp audio`)** | — | `1,108 B` | **`1,164 B`** | `isr_alnk0 > eng_render > pad_voices_render` |
| **CPU1 worker (`pad_voices_render`)** | — | `464 B` | **`464 B`** | Well within CPU1 core stack |
| **Nested interrupt stack (worst case)** | — | `2,448 B` | **`2,504 B`** | Clean margin |

### Native Binary Safety Checks (All 5 Passed)
- `ok .ram_text: 1669 insns, no calls`
- `ok no 64-bit multiply inlined beside a load`
- `ok no soft-double routines (single-precision FPU only)`
- `ok image 161896 B; SRAM 304788 B of 475136 ... free 170348 B`
- `ok register access: felucca-bsp only (device/, include/ and the app clean)`

### Configurable Quality Tiers (`GLO` → `SYS` → Knob 1 `QUA`)
To preserve full sonic depth while guaranteeing safe real-time profiling on physical FM-1 hardware later, Phase 2 provides 4 runtime quality modes persisted in settings:
- **`AUTO`** (default): Runs full DSP quality and engages graceful overload shedding (`degrade` levels 1 → 2) only if real-time block rendering approaches CPU headroom.
- **`FULL`**: Forces full quality (all 8 pad voices, 3 guitar strings with algebraic ADAA, 3-tap dual-LFO chorus, 8-line interpolated FDN reverb).
- **`BAL` (Balanced)**: Caps active voices slightly earlier (`degrade = 1`) for extra CPU headroom on hardware while keeping stereo chorus, delay, and 8-line reverb intact.
- **`LITE`**: Lowest-CPU profile (`degrade = 2`: `tanh` guitar drive fallback, 2 guitar strings, 5 pad voices, streamlined reverb modulation) for worst-case hardware profiling or battery/headroom testing.

---

## 7. Automated Test Results

Run reproducibly via `scripts/verify_phase2.sh --clean`:

| Suite | Result | Details |
| --- | --- | --- |
| **C DSP Unit & 60s Soak (`tests/dsp_unit_test.c`)** | **ALL PASSED (1,147 assertions)** | Clock/swing/subdivisions; all 9 drum voices + open-hat choke; 3 bass modes; 3 waveguide guitar modes (`CLEAN`/`DRIVE`/`DIST` ADAA); 32-bar 4-section arranger + scene density contrast (`11 < 96 < 289`); drum-muted musicality (`peak = -0.3 dBFS`); 60s continuous soak (`peak = -0.11 dBFS`, `dc = 0.01362`); reverb `FREEZE`; non-zero live oscilloscope; all 4 quality modes; 1-core fallback (`eng_cpu2_ok = 0`). |
| **Host Integration: `tests/bw_presets.txt`** | **22 / 22 PASSED** | Verified `SAFEHOUSE` (74 BPM, `bass_notes > 0`, `gtr_plucks > 0`, manual chord `voices == 6`, `ARP` drum mute toggle, peak `-12.3 dBFS`), `NIGHTSTREETS` (102 BPM, `lead_notes > 0`, peak `-12.2 dBFS`), `KILLZONE` (128 BPM, `drum_hits == 209`, peak `-12.2 dBFS`); host CPU `1.7%` real time. |
| **Host Integration: `tests/bw_controls.txt`** | **16 / 16 PASSED** | Verified macro sweep into `FREEZE` (`rv_freeze == 1`), all 5 UI pages (`MAIN`/`CLOCK`/`KEY`/`MIX`/`SYS`), seed selection, quality mode change (`QUAL_BALANCED`), and settings persistence across simulated reboot (`BKW2`). |
| **Host Integration: `tests/bw_midi.txt`** | **9 / 9 PASSED** | Verified MIDI Program Change `0..2`, Macro CC `74/71/73/91`, and live MIDI Note On/Off. |
| **Native FM-1 Build + Stack Check** | **PASSED** | `build/blackwire.fwsc` (`616,059 B`), all 5 safety checks green, `170,348 B` SRAM free. |
| **Browser Emulator Build (`scripts/build_emulator.sh`)** | **PASSED** | `build/emulator/emu/app.wasm` (`158,695 B`), self-contained `1.5 MB` static bundle with `words/ffe6c1a507.json`, zero external runtime assets. |

### Outstanding Hardware-Only Measurements (Deferred Until Physical FM-1 Testing)
- Real-time AC791N dual-core CPU % under `QUAL_FULL` vs `QUAL_BALANCED` vs `QUAL_LITE` (especially `KILLZONE` peak polyphony + ADAA guitar + 8-line modulated FDN). Browser/host CPU percentages (`~1–2%`) do **not** reflect AC791N hardware load.
- Physical DAC analog output headroom, noise floor, and headphone impedance load.
- Physical capacitive key velocity/pressure feel while playing live over generative arrangements.
- Real SPI LCD refresh latency at ~22 fps HUD animation rate under concurrent audio IRQ load.

---

## 8. Desktop Listening & Visual Evaluation Guide

1. Open the Vercel Phase 2 development preview URL (or run `scripts/serve_emulator.sh` locally in Chrome/Edge) and click **Switch on** to initialize WebAudio / AudioWorklet.
2. **Press `PLAY`** (or keyboard `P`) to start `01 SAFEHOUSE` (`74 BPM`, `D2 Minor`):
   - Listen to the warm cinematic pad, shelter rain air, Bar 2 clean ambient guitar plucks, and Bars 3–4 melodic lead response.
   - Watch the warm amber/teal HUD, live oscilloscope trace, and 3-layer step matrix.
   - **Press `ARP`** to mute percussion (`[NO DRM]`) and confirm the scene remains lush and complete with zero drums; press `ARP` again to restore.
   - Sweep **`SPACE` (Knob 4)** all the way up (`>= 122`) to hear and see **`FREEZE`** infinite atmospheric hold.
3. **Turn `PRESETS` clockwise** to `02 NIGHTSTREETS` (`102 BPM`, `F2 Dorian`):
   - Listen for dark analog brass swells, digital texture shimmer, driven nocturnal guitar plucks, noir portamento lead, and cyan/violet HUD telemetry pillars.
4. **Turn `PRESETS` clockwise** to `03 KILLZONE` (`128 BPM`, `E2 Phrygian`):
   - Listen for tight ADAA distorted waveguide power riffs and palm-muted chugs sitting cleanly around industrial kick/snare/metal hits (not a muddy wall of noise), plus crimson/hazard-amber threat brackets and peak-hold bars.
   - Press **`REC`** to trigger an immediate industrial drum fill.
5. **Explore sound shaping & quality tiers**:
   - Play live chords over any scene using the virtual FM-1 keys, computer keyboard (`Q`–`]` / `Z`–`/`), or Web MIDI (`MIDI ports`).
   - Tap **`FX`** (`MIX`) to balance `DRM`, `BAS`, `GTR`, and `PAD` independently.
   - Tap **`GLO`** (`SYS`) and turn Knob 1 (`QUA`) to compare `AUTO`, `FULL`, `BAL`, and `LITE`.
