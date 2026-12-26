# BLACKWIRE (`v0.2.1` Development Baseline)

**BLACKWIRE** is a generative cyberpunk soundtrack instrument for the **M-VAVE FM-1**, built for tabletop RPG sessions, immersive listening, reading, and musical exploration. Forked from **[OFFWORLD](https://github.com/swtdr34mz-afk/OFFWORLD)** by `swtdr34mz` and built on **[fm1-base](https://github.com/charlesvestal/fm1-base)** and **[felucca-bsp](https://github.com/hugelton/felucca-bsp)**.

> [!WARNING]
> **Experimental Development Baseline (`v0.2.1`)**: Hardware `.fwsc` firmware builds are compiled and statically checked for development verification only. **BLACKWIRE firmware is experimental, has not been validated on physical FM-1 hardware, and is not approved for public installation.** No installable firmware release is published. Unofficial project — not made, endorsed, or supported by M-VAVE.

---

## Try It in the Browser (Standalone WebAssembly Emulator)

The exact shared C DSP engine and virtual FM-1 panel run directly in desktop browsers (Chrome, Edge, Firefox, Safari) with zero backend services or external runtime dependencies:

- **Live Browser Emulator**: https://blackwire-emulator.vercel.app/emu/
- Click **Switch on** to initialize WebAudio / AudioWorklet, then press **`PLAY`** (or keyboard `P`) to start generative playback.

### Quick Panel Controls

| Control | Function |
| --- | --- |
| **`PLAY STOP`** (`P`) | Start / stop sample-accurate generative soundtrack playback |
| **`PRESETS`** encoder | Cycle scenes: `01 SAFEHOUSE` · `02 NIGHTSTREETS` · `03 KILLZONE` |
| **`KNOB 1..4`** (`MAIN`) | Performance macros: **INTENSITY** (`INT`), **GRIT** (`GRT`), **MOTION** (`MOT`), **SPACE** (`SPC`, `>= 122` = **`FREEZE`**) |
| **`ARP`** | Toggle **Percussion Mute (`[NO DRM]`)** — harmonic/melodic layers keep evolving cleanly without drums |
| **`ENV`** | Cycle **Isolated Layer Audition**: `ALL → PAD → BAS → GTR → LED → DRM → ALL` |
| **`LFO`** | Return immediately to **`ALL` (Full Mix)** (or toggle back to last auditioned layer) |
| **`REC`** | Tap: trigger immediate drum fill · Hold 1 s: all notes off |
| **`SEQ` / `EDIT`** | `CLOCK` page (`BPM`, `SWG`, `SED` seed, `QNT` quantization) |
| **`SEL`** | `KEY` page (`ROT` root, `SCL` scale, `K>R` key-to-root, `PRS` pressure target) |
| **`FX`** | `MIX` page (`DRM`, `BAS`, `GTR`, `PAD` levels) |
| **`GLO`** | `SYS` page (`QUL` quality mode `AUTO`/`FULL`/`BAL`/`LITE`, `FX` level, `VIB`, `AMT`) |
| **`HOME`** | Return to `MAIN` macros (hold 1 s to reset current preset macros) |
| **`SAVE`** | Persist settings (`BKW2`) |
| **27-Key Keyboard / MIDI** | Play live polyphonic pad notes over generative playback via virtual keys, computer keyboard, or Web MIDI (`MIDI ports`) |

---

## What's in `v0.2.1`

- **Centralized Harmonic Director (`dsp/harmony.{c,h}`)**: Single shared musical context across Pads, Bass, Guitar, and Lead (root, scale/mode, 8-bar modal A/B progressions, minimal-distance common-tone voice leading, tension curve, upcoming chord lookahead, and live HUD chord symbols).
- **Pitch-Accurate Multi-Engine DSP (`dsp/engine.{c,h}`, `dsp/guitar.{c,h}`, `dsp/bass.c`, `dsp/drums.c`)**:
  - **8-voice polyphonic Pads** across 4 archetypes (`PAD_CINEMATIC`, `PAD_BRASS`, `PAD_ETHEREAL`, `PAD_DIGITAL`) with common-tone amplitude-crossfade chord transitions (zero unintended pitch gliding).
  - **3-string Waveguide Guitar** (`GTR_CLEAN`, `GTR_DRIVE`, `GTR_DIST`) with exact loop-filter phase-delay compensation, 1st-order Thiran allpass fractional delay, pick-position comb excitation, algebraic float32 ADAA overdrive, and 4×12 cabinet EQ.
  - **Monophonic Bass** (`BASS_SUB`, `BASS_CLEAN`, `BASS_IND`), **Dedicated Melodic Lead**, **9-voice Hybrid Percussion** with compact XIP flash transient ROMs, and **unpitched environmental atmosphere**.
  - **Spatial FX**: 2,048-sample 3-tap Ensemble Chorus, tempo-synced stereo Ping-Pong Delay, and 38,000-sample 8-line Householder FDN Reverb with `FREEZE`.
- **Motif-Based 32-Bar Arranger (`dsp/rhythm.{c,h}`, `dsp/clock.{c,h}`)**: Sample-accurate 96-PPQN clock with swing, 4 macro sections (`BREATHE`, `EMERGE`, `DRIVE`, `SPACE` breakdown), `A – A' – B – A''` motif phrasing, and call-and-response coordination.
- **Three Demonstration Presets**:
  - `01 SAFEHOUSE` (`74 BPM`, `D2 Minor`) — warm, melancholic shelter ambient (`Dm9 → Bbmaj7 → Fadd9 → Gm7`).
  - `02 NIGHTSTREETS` (`102 BPM`, `F2 Dorian`) — mysterious nocturnal cyberpunk groove (`Fm9 → Ebsus2 → Bbadd9 → Fm7`).
  - `03 KILLZONE` (`128 BPM`, `E2 Phrygian`) — aggressive, driving industrial guitar riffs (`E5 → C5 → D5 → F5`).
- **Original Animated Cyberpunk Tactical HUD (`app.c`)**: Scene-specific themes, live 64-point audio oscilloscope, active chord symbol, 3-layer 16-step matrix, and 5 live layer telemetry badges (`DRM`, `BAS`, `GTR`, `PAD`, `LED`).
- **Configurable Quality Tiers & Hardware Headroom**: `AUTO`, `FULL`, `BAL`, `LITE` modes with automatic overload shedding and single-core fallback (`161,084 B` SRAM free out of `475,136 B` packed; `413,668 B` flash free out of `581,564 B`).

---

## Known Limitations (`v0.2.1`)

- **Musical arrangements require further refinement**: Harmonic phrasing, section arcs, and multi-layer interplay are functional as a baseline but still need deeper compositional polish (planned for `v0.2.2+`).
- **Sound design and preset variety remain incomplete**: Only three demonstration presets exist (`SAFEHOUSE`, `NIGHTSTREETS`, `KILLZONE`), and instrument timbres will continue to be refined and expanded.
- **Physical FM-1 performance has not been validated**: All CPU, audio, and UI testing to date has been conducted via the host simulator, static binary/stack analyzers, and WebAssembly emulator. Browser/host CPU percentages do not represent AC791N hardware CPU utilization.
- **The hardware firmware is experimental and is not approved for public installation**: Do not flash `.fwsc` development artifacts onto physical FM-1 hardware until physical-device profiling and recovery verification are completed.

---

## Building, Testing & Running Locally

Ensure recursive submodules (`fm1-base` and `fm1-base/bsp`) and the pinned toolchain/Emscripten environment are installed (see [`docs/blackwire/DEVELOPMENT_AND_EMULATOR.md`](docs/blackwire/DEVELOPMENT_AND_EMULATOR.md)):

```bash
# Run full reproducible verification: host build, rendered-audio pitch & harmony tests,
# host integration tests, native FM-1 .fwsc build + static stack check, and Wasm emulator bundle
scripts/verify_phase2.sh --clean

# Build and serve the standalone browser emulator locally on http://127.0.0.1:8080/emu/
scripts/build_emulator.sh
scripts/serve_emulator.sh
```

---

## Documentation

- [`CHANGELOG.md`](CHANGELOG.md) — Version history for BLACKWIRE (`v0.2.1`) and upstream fork point.
- [`docs/blackwire/README.md`](docs/blackwire/README.md) — Project overview, script index, and full licensing matrix.
- [`docs/blackwire/TECHNICAL_AUDIT.md`](docs/blackwire/TECHNICAL_AUDIT.md) — Phase 0 hardware, DSP, and memory audit.
- [`docs/blackwire/DEVELOPMENT_AND_EMULATOR.md`](docs/blackwire/DEVELOPMENT_AND_EMULATOR.md) — Dependency setup, build commands, emulator guide, and hardware safety notes.
- [`docs/blackwire/ARCHITECTURE_AND_ROADMAP.md`](docs/blackwire/ARCHITECTURE_AND_ROADMAP.md) — Multi-phase architecture and roadmap.
- [`docs/blackwire/PHASE_1_REPORT.md`](docs/blackwire/PHASE_1_REPORT.md) · [`PHASE_2_REPORT.md`](docs/blackwire/PHASE_2_REPORT.md) · [`PHASE_2_1_REPORT.md`](docs/blackwire/PHASE_2_1_REPORT.md) — Detailed engineering reports, memory/stack tables, and test results.
- [`docs/OFFWORLD_README.md`](docs/OFFWORLD_README.md) · [`docs/MANUAL.md`](docs/MANUAL.md) · [`docs/HANDBUCH.md`](docs/HANDBUCH.md) — Preserved upstream OFFWORLD documentation.

---

## Licensing & Upstream Attribution

BLACKWIRE is licensed under the **Mozilla Public License 2.0** ([`LICENSE`](LICENSE)). See [`CREDITS.md`](CREDITS.md) and [`docs/blackwire/README.md`](docs/blackwire/README.md#licensing--upstream-attribution) for full component credits and obligations, including:

- **OFFWORLD** (`swtdr34mz`, MPL-2.0) — upstream fork baseline (`v0.7.0`, commit `1e587ef`)
- **`fm1-base`** (Charles Vestal, MPL-2.0) & **`felucca-bsp`** (Leo Kuroshita / Hügelton Instruments, MPL-2.0)
- **JieLi AC79 AIoT SDK** (Apache-2.0; fetched at build time, never committed)
- **Terminus** & **Barlow** fonts (SIL OFL 1.1)
- **`fm1-reader`** (MPL-2.0 / MIT) & **eSpeak NG** (GPL-3.0-or-later, browser Web Worker only; zero GPL code in device firmware)
