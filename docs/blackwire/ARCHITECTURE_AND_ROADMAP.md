# BLACKWIRE — Recommended Architecture, Phased Roadmap & Open Decisions

This document synthesizes the Phase 0 technical audit into a concrete engineering architecture and phased roadmap for building **BLACKWIRE** on the M-VAVE FM-1 without exceeding its documented hardware limits.

---

## 1. Recommended BLACKWIRE Architecture

### 1.1 Memory & Platform Foundation
Because OFFWORLD's fixed `app.ld` `.pool` section is **92.5% full (only 25.7 KiB free)**, BLACKWIRE should restructure memory before adding new sound engines:

1. **Adopt `ram_layout = "packed"`** in `fm1.toml`: Unifies `RAMTEXT` + `RAM` + `POOL` into a single 464 KiB SRAM pool, immediately reclaiming **~73 KiB** of stranded headroom (while keeping `build.py`'s 8 KiB spare guard).
2. **Fix `vb_l`/`vb_r` oversizing**: Size voice bus buffers to `APP_BLOCK` (256 frames) instead of `NBLK = 512`, saving **4 KiB** of `.bss`.
3. **Re-budget large OFFWORLD FX buffers**:
   - OFFWORLD spends **223.5 KiB** of SRAM on just three buffers: `rv_mem` (78 KiB), `mem_buf` (66 KiB), and `dl_l + dl_r` (79 KiB).
   - Replacing or downsizing `mem_buf` (e.g., removing the 3 s MEMORY cloud or reducing it) and tuning delay/reverb line lengths frees **70–130+ KiB** of SRAM for guitar waveguides, drum resonators/transients, sequencer pattern memory, and multi-bus buffers.
4. **Promote hot DSP loops into `PLAT_RAM_CODE`**: OFFWORLD currently uses **0 B** of `.ram_text` for DSP. Placing inner oscillator/filter/waveguide/drum loops in `PLAT_RAM_CODE` eliminates dual-core XIP flash cache contention (must obey `tools/ramcode.py` — no XIP calls or indirect calls).
5. **Enable `stack_check = true` in `fm1.toml`**: Turns on `fm1-base`'s static worst-case call-stack analyzer for both CPU0 (`main` + nested IRQs) and catches stack regressions before hardware testing.
6. **Clean firmware identity separation** (starting in Phase 1): Assign a dedicated `id_prefix`, `name = "blackwire"`, `title = "BLACKWIRE"`, `usb_product = "BLACKWIRE FM-1"`, `APP_BACKUP_MAGIC`, and `SET_MAGIC` so BLACKWIRE settings and backups never collide with OFFWORLD on a shared FM-1.

### 1.2 Multi-Bus Audio Engine & Dedicated Voice Pools

Replace OFFWORLD's single homogeneous 8-voice pool + single master FX chain with **4 specialized voice engines** routed through **3 independent mix buses**:

```text
┌───────────────────────────┐  ┌────────────────────────────┐
│  CPU2 (Hardware CPU1)     │  │  CPU1 (Hardware CPU0)      │
│  Block N Synthesis:       │  │  Block N-1 Mixing & FX:    │
│                           │  │                            │
│  1. Poly Pad / Brass      │  │  • Rhythm/Bass Bus (dry,   │
│     (4–6 voices, 24dB SVF)│  │    mono-tight punch, soft  │
│  2. Mono Sub/Acid Bass    │  │    bus saturator, optional │
│     (1–2 voices, tight    │  │    sidechain duck of pads) │
│     per-sample env)       │─▶│  • Guitar Bus (ADAA/2×     │
│  3. Plucked/Guitar Engine │  │    asymmetric drive +      │
│     (2–3 waveguide/KS     │  │    2-pole cabinet EQ)      │
│     strings, frac delay)  │  │  • Atmos Send Bus (compact │
│  4. Industrial Drum Synth │  │    chorus -> tempo-synced  │
│     (4–5 voices: kick,    │  │    delay -> FDN reverb)    │
│     snare/clap, hat,      │  │  • Master Glue/Limiter     │
│     metallic/FM perc)     │  │    (transient-aware, no    │
└───────────────────────────┘  │    0.75s kick pumping!)    │
                               └────────────────────────────┘
```

Key architectural rules derived from the audit:
- **Zero shared stealing across roles**: Drums, bass, guitar, and pads have isolated voice allocators and shedding priorities (`eng_shed()` sheds pad voices or FX depth before ever dropping the kick/bass groove).
- **Per-sample transient envelopes for drums & bass**: Drum pitch sweeps (1–5 ms) and snappy attacks step per-sample (or every 4 samples), not on 32-sample chunks.
- **Waveguide / Karplus-Strong guitar**: Fractional-delay loop (linear or Thiran all-pass) with pick-position comb excitation and damping LP (~2.1 KiB per low-E2 string in float, or ~1.1 KiB in `int16_t`). Distortion uses **ADAA** (antiderivative antialiasing) or lightweight 2× oversampling + 2-pole cabinet filter to prevent 44.1 kHz foldback aliasing while staying within float32 FPU limits.
- **Single-core `cpu2_fallback` graceful degradation**: If `!plat_cpu2_on()`, automatically step down pad polyphony (e.g., 6 → 3 voices) and switch guitar drive/reverb to low-CPU mode so single-core units stay below the 90% overload threshold without xruns.
- **All math strictly float32 (`fastmath.h`)**: Zero `double`, zero `libm`, zero 64-bit integer multiplies near 16-bit loads.

### 1.3 Sample-Accurate Generative Sequencer & Arrangement Engine

The clock and generative sequencer **must execute inside `eng_render()`** (per-chunk 0.73 ms or sample-accurate phase accumulator) rather than `app_frame()` (16–40 ms jitter):

- **Master Clock**: Internal BPM (`50–180 BPM`), 16th-note / 24-PPQN accumulator, swing offset, optional external MIDI Clock (`0xF8`/`0xFA`/`0xFC`) sync.
- **Macro Arrangement Axis (Tabletop RPG Workflow)**:
  - **INTENSITY / TENSION (`0..127`)**: Continuous transition across musical regimes — *0–25% Deep Ambient / Drone* → *25–50% Tension / Pulse (muted bass + sparse metallic perc)* → *50–75% Infiltration / Driving Groove (full bassline + industrial beat + arps)* → *75–100% Combat / Action (heavy distorted guitar riffs + double-time hats + aggressive fills)*.
  - **SCENE / MOOD**: Curated cyberpunk harmonic/timbral palettes (scale, root progression rules, drum kit voicing, guitar/synth character) that evolve without requiring manual menu diving during an RPG session.
  - **EVOLUTION / MUTATION**: Controlled Euclidean/probabilistic rhythm generation, bar-aligned fills (every 4/8/16 bars), bass/riff motif mutation constrained to active scale/chord, and lock-free parameter/scene switching quantized to bar boundaries.
- **Lock-Free Control Plane**: `app_frame()` writes desired scene/intensity/pattern changes into a seqlock-protected command struct read atomically at block boundaries in `eng_render()`.

### 1.4 Original BLACKWIRE UI & Control Surface (Non-OFFWORLD Identity)

Per Phase 0 safeguards, BLACKWIRE will establish its **own original visual identity** (removing OFFWORLD's `film.c` night-city scenes, blimp, kanji, and neon-city branding in Phase 1/2):

- **Visual direction**: Clean, high-contrast tactical/cyberdeck telemetry UI tailored to RPG & live performance — showing current **Mood/Scene**, **Intensity meter**, **BPM & bar/beat phase**, **active track activity** (PAD / BASS / GTR / DRM), **key/scale**, and **4 macro parameter readouts** within the 240×240 strip canvas.
- **Performance-first controls**: Keep `K1–K4` as immediate session macros (e.g., **INTENSITY**, **DRIVE/GRIT**, **SPACE**, **MUTATE/FLUX**), repurpose `PLAY` as transport Start/Stop, use `B_LFO` + page buttons for dedicated `DRUMS`, `BASS`, `GUITAR`, `SEQ/GEN`, `FX`, and `SCENES` pages, and maintain clean MIDI CC mapping + host simulator test scripts for every page.
- **Explicit flash save semantics**: Avoid OFFWORLD's quiet-moment deadlock by supporting explicit `SAVE` (brief fade/duck + write) and only auto-saving when transport is stopped, using multi-object storage or `APP_STORE_POOL` in the 276 KiB `PLAT_DATA` partition (fixing `app_backup_hold` and `app_backup_playing`).

---

## 2. Phased Roadmap

| Phase | Goal | Key Deliverables | Exit Gate / Verification |
| --- | --- | --- | --- |
| **Phase 0** *(Complete)* | Technical foundation & unmodified baseline | Technical audit, verified baseline builds (`.fwsc`, `--host`, `--web`), standalone browser emulator with Web MIDI, Phase 0 docs | Clean baseline builds + 5/5 host tests + verified standalone browser emulator; **product-owner review before Phase 1** |
| **Phase 1** | BLACKWIRE skeleton, memory layout & identity split | New `fm1.toml` identity, `ram_layout = "packed"`, `stack_check = true`, `vb_l/vb_r` sizing fix, multi-bus mixer stub, sample-accurate master clock in `eng_render()`, minimal original BLACKWIRE telemetry UI shell (replacing OFFWORLD branding) | Clean `.fwsc` + `--host` + `--web` builds; passing host clock/mixer tests; zero OFFWORLD brand assets remaining |
| **Phase 2** | Core sound engines (Drums, Bass, Guitar, Pad) | Dedicated drum synth (4–5 voices), mono bass engine, Karplus-Strong/waveguide guitar + ADAA drive/cab, streamlined poly pad, per-bus saturation & transient-safe limiter, `PLAT_RAM_CODE` inner loops | Automated host audio WAV & spectral/clipping tests; browser emulator auditioning; SRAM & static stack budgets verified |
| **Phase 3** | Generative soundtrack & RPG arrangement engine | Intensity-driven arrangement state machine (Ambient → Tension → Groove → Action), Euclidean/probabilistic industrial rhythms, harmonic progression & riff generator, quantized scene transitions, MIDI Clock sync | Long-soak host simulator tests (multi-minute renders across intensity sweeps, zero NaN/denormal/clipping); interactive browser RPG session testing |
| **Phase 4** | Hardware profiling, UI polish & persistence | Physical FM-1 hardware bring-up (explicitly gated on PO approval), real 360 MHz CPU%/xrun profiling (2-core + 1-core fallback), P25Q80/UC25HQ80 flash save timing, multi-slot scene persistence + USB backup/restore, final BLACKWIRE UI & LED feedback | `< 75%` sustained 2-core CPU and zero xruns on physical FM-1; graceful 1-core fallback verified; crash-free soak test |
| **Phase 5** | Release readiness & documentation | User manual, MIDI CC reference, browser emulator static deployment, Apache-2.0/MPL-2.0/OFL/GPL compliance package, first tagged BLACKWIRE release | Full regression suite + hardware sign-off + license bundle audit |

---

## 3. Known Limitations & Technical Risks

| Risk | Severity | Mitigation |
| --- | --- | --- |
| **SRAM exhaustion** (`.pool` at 92.5% in baseline) | **High** | Adopt `ram_layout = "packed"` + reclaim `mem_buf` / delay / reverb memory in Phase 1; enforce strict per-engine byte budgets. |
| **Single-core `cpu2_fallback` overload** | **High** | Design explicit low-CPU fallback mode (reduced pad voices + simpler drive/reverb) whenever `!plat_cpu2_on()`; move hot loops into `PLAT_RAM_CODE`. |
| **Guitar distortion aliasing at 44.1 kHz** | **Medium** | Prototype ADAA vs 2× oversampling in Phase 2 host tests and inspect spectra before choosing final algorithm. |
| **CPU2 stack overflow (2,816 B hard limit)** | **Medium** | Keep CPU2 voice-render stack frames minimal (no large stack arrays) and verify `plat_cpu2_stack()` on hardware. |
| **Flash save audio dropout during live RPG play** | **Medium** | Never auto-save while sequencer transport is running; make `SAVE` explicit with short fade or defer to transport stop. |
| **27-key pressure asymmetry (top 7 keys have no pressure)** | **Low–Med** | Do not bind essential BLACKWIRE performance controls exclusively to aftertouch on keys `20..26`. |
| **Untested P33 battery charging registers** | **Low** | Treat battery percentage and charging indicator as provisional until measured on physical FM-1 hardware. |
| **Browser emulator ≠ hardware timing** | **Medium** | Never treat browser CPU% (`4–7%`) as proof of FM-1 headroom; maintain Phase 4 hardware profiling gate before shipping. |

---

## 4. Decisions Requiring Product-Owner Approval Before Phase 1

1. **Buffer trade-off (OFFWORLD features to retire vs retain)**: To reclaim 70–130+ KiB of SRAM for drums, bass, guitar waveguides, and multi-bus FX, which OFFWORLD features may be removed or shrunk? Specifically:
   - Retire **MEMORY** 3 s granular cloud (`66 KiB`)?
   - Retire **WORLD** city ambience/SFX and **RAIN** engine (or replace with a lighter cyberpunk atmosphere/noise bed)?
   - Trim **Ping-Pong Delay** (`79 KiB`) and **Reverb** (`78 KiB`) line lengths to tempo-synced/compact sizes?
2. **Drum engine approach**: Pure real-time synthesis (VA/FM/noise — minimal RAM, high tweakability, industrial character) vs hybrid synthesis + compact compressed transients stored in XIP flash (`408 KiB` free, subject to XIP cache testing)?
3. **Guitar engine scope**: Monophonic riff/lead waveguide (1–2 voices, richer ADAA amp/cab sim) vs 3–4 voice polyphonic power-chord/arpeggio waveguide (simpler per-voice drive)?
4. **Target single-core (`cpu2_fallback`) behavior**: Should degraded 1-core hardware units reduce pad polyphony & FX quality automatically while keeping drums/bass/guitar intact, or require dual-core operation?
5. **Control surface & UI identity direction**: Confirm the BLACKWIRE visual aesthetic (minimalist tactical telemetry / waveform / cyberdeck HUD) and whether `PLAY` becomes Sequencer Start/Stop (replacing OFFWORLD's `DRONE` latch on `PLAY`).
6. **Firmware identity & release safety**: Confirm BLACKWIRE's `id_prefix` (must not collide with `FM-1_575` OFFWORLD or other published FM-1 firmwares), USB manufacturer/product strings, and whether `automerge.yml` / `auto-release.yml` (inherited from OFFWORLD) should be disabled or restricted during BLACKWIRE development so PRs do not auto-merge or auto-publish releases prematurely.
7. **Desktop Chrome/Edge & physical FM-1 hardware checkpoints**: Confirm when manual desktop Chrome/Edge audio + Web MIDI testing will be run on the Phase 0 standalone emulator, and when physical FM-1 hardware will be available for Phase 4 profiling.
