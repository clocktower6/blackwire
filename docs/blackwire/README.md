# BLACKWIRE — Project Overview & Phase 0 Foundation

## Project Vision & Scope

**BLACKWIRE** is a generative cyberpunk soundtrack instrument for the **M-VAVE FM-1**, designed for tabletop RPG sessions, immersive listening, reading, and musical exploration. It aims to combine:

- Atmospheric polyphonic synthesis and evolving textures
- Industrial rhythmic percussion
- Dedicated bass synthesis
- Guitar-like plucked/driven textures
- Real-time generative musical arrangements spanning soft ambient moods to aggressive action cues

BLACKWIRE is forked from **[OFFWORLD](https://github.com/swtdr34mz-afk/OFFWORLD)** by `swtdr34mz`, built on **[fm1-base](https://github.com/charlesvestal/fm1-base)** and **[felucca-bsp](https://github.com/hugelton/felucca-bsp)**.

- **Repository**: `https://github.com/clocktower6/blackwire`
- **Upstream**: `https://github.com/swtdr34mz-afk/OFFWORLD` (baseline commit `1e587ef`, OFFWORLD `v0.7.0`)

---

## Phase 0 Scope & Development Safeguards

Phase 0 establishes a verified technical foundation before any BLACKWIRE musical, DSP, or UI feature work begins:

1. **Upstream Git history preserved**: `main` remains an unmodified OFFWORLD baseline; all Phase 0 work lives on a dedicated branch (`phase-0/technical-foundation`).
2. **No new musical features yet**: No new synthesis engines, presets, sequencers, or generative algorithms are introduced in Phase 0.
3. **No hardware flashing or firmware publication**: Physical FM-1 hardware is not flashed or accessed, and no installable BLACKWIRE `.fwsc` release is published in Phase 0.
4. **Distinct future UI identity**: OFFWORLD's visual identity (cyberpunk night-city film, neon branding, artwork) is preserved only as the unmodified Phase 0 baseline and will **not** be reproduced as BLACKWIRE's final interface.
5. **Browser ≠ FM-1 performance**: The WebAssembly browser emulator runs on host desktop CPUs with 32 MiB linear Wasm memory and 1 MiB stack; it validates logic, audio algorithms, and UX flow, **not** AC791N real-time CPU load, SRAM limits, or hardware audio/key behavior.
6. **Original OFFWORLD documentation preserved**: Root `README.md`, `LICENSE`, `CREDITS.md`, `docs/MANUAL.md`, `docs/HANDBUCH.md`, and PDF manuals remain untouched.

---

## Documentation Index

| Document | Contents |
| --- | --- |
| [Technical Audit](TECHNICAL_AUDIT.md) | Source-verified audit of OFFWORLD's architecture, DSP signal flow, voice allocation, CPU1/CPU2 pipeline, exact SRAM/flash budgets, display/control/MIDI mapping, platform hardware limits vs hardware-only measurements, and constraints for drums/bass/guitar/sequencing. |
| [Development, Builds & Emulator](DEVELOPMENT_AND_EMULATOR.md) | Pinned dependencies, setup instructions, reproducible build & test commands, verified Phase 0 baseline results, standalone browser emulator usage & static deployment, and FM-1 flashing/recovery safeguards. |
| [Architecture & Roadmap](ARCHITECTURE_AND_ROADMAP.md) | Recommended BLACKWIRE DSP/memory/sequencer/UI architecture, phased implementation roadmap (Phases 1–5), known technical risks, and open decisions requiring product-owner approval. |
| [Phase 1 Report & Listening Guide](PHASE_1_REPORT.md) | Phase 1 implementation summary (clock, hybrid drums, mono bass, generative rhythm, 3 presets, 4 macros), updated packed-SRAM & static stack measurements, automated test results, and desktop listening test instructions. |
| [Phase 2 Report: Sonic Depth & HUD](PHASE_2_REPORT.md) | Phase 2 sonic gap analysis vs OFFWORLD, restored lush FDN reverb & 3-tap chorus, 4 pad archetypes, waveguide ADAA guitar, 32-bar call-and-response arranger, original cyberpunk tactical HUD, quality tiers, updated memory/stack report, and listening guide. |
| [Phase 2.1 Report: Musical Coherence](PHASE_2_1_REPORT.md) | Phase 2.1 pitch stability audit & fixes, centralized Harmonic Director, motif-based phrasing, non-competing layer roles, isolated layer audition (`ENV`/`LFO`), Goertzel rendered-audio pitch & harmony tests, and updated memory/stack measurements. |

### Helper Scripts

- [`scripts/verify_phase2.sh`](../../scripts/verify_phase2.sh) — Builds all three Phase 2 targets (host simulator, native FM-1 `.fwsc`, standalone browser emulator) and runs all 1,147 deterministic C DSP unit/soak assertions, host integration tests, and static stack checks.
- [`scripts/verify_phase1.sh`](../../scripts/verify_phase1.sh) — Phase 1 build and test verification script.
- [`scripts/verify_baseline.sh`](../../scripts/verify_baseline.sh) — Phase 0 baseline verification script (for unmodified OFFWORLD `main`).
- [`scripts/gen_transients.py`](../../scripts/gen_transients.py) — Deterministic generator for BLACKWIRE's original compact 8-bit XIP flash percussion transient tables (`dsp/drum_transients.h`).
- [`scripts/build_emulator.sh`](../../scripts/build_emulator.sh) — Builds and packages a self-contained, statically deployable browser emulator bundle (`build/emulator/`) with Web MIDI and zero external runtime asset dependencies.
- [`scripts/serve_emulator.sh`](../../scripts/serve_emulator.sh) — Serves `build/emulator/` locally over `127.0.0.1` for Chrome/Edge desktop testing.

---

## Licensing & Upstream Attribution

BLACKWIRE inherits multiple open-source components with distinct license obligations that must be preserved across both source distributions and future firmware/web releases:

| Component | License | Key Obligations & Attribution |
| --- | --- | --- |
| **OFFWORLD** (`app.c`, `app.h`, `film.c`, `ui_gfx.h`, `dsp/engine.{c,h}`, `words.tsv`) | **MPL-2.0** (file-level copyleft) | Preserve root `LICENSE`, `CREDITS.md`, and SPDX headers. Any modified MPL-2.0 source files must remain available under MPL-2.0. Attribute `swtdr34mz`. |
| **`fm1-base`** (`fm1-base/` submodule) | **MPL-2.0** | Preserve `fm1-base/LICENSE`, `fm1-base/LICENSING.md`, and `fm1-base/CREDITS.md`. Attribute Charles Vestal, Leo Kuroshita (Hügelton Instruments), keremimo / Kerem Kilic (Ellic Studio), Henri David, Chris Farrell, Julius Vitkauskas, and Laurens. |
| **`felucca-bsp`** (`fm1-base/bsp/` submodule) | **MPL-2.0** (RF calibration headers `ble_rf_tables_v15.h` and `fm1_rf_cal.h` are Apache-2.0; unused when `ble = false`) | Preserve `fm1-base/bsp/LICENSE`, `fm1-base/bsp/NOTICE`, and `fm1-base/bsp/LICENSING.md`. |
| **JieLi AC79 AIoT SDK** (`uboot.boot`, `cfg_tool.bin`, `cfg/eq_cfg_hw.bin`) | **Apache-2.0** | Never committed to Git; fetched at build time and embedded in every `.fwsc` package. **Every distributed `.fwsc` release must include `Apache-2.0.txt` and attribution notices.** |
| **Terminus (`ter-u*.bdf`) & Barlow web fonts** | **SIL OFL 1.1** | Preserve `Terminus-LICENSE.txt` (Dimitar Toshkov Zhekov) and `fm1-base/web/fonts/OFL.txt` (The Barlow Project Authors). Fonts may not be sold standalone. |
| **`fm1-reader` & eSpeak NG** (browser emulator speech) | `announce.c`/`gen_words.py`: **MPL-2.0** (upstream `fm1-reader`: **MIT**); **eSpeak NG**: **GPL-3.0-or-later** | Device firmware contains **zero GPL code**. In the browser emulator, eSpeak NG (`reader/espeak/espeak.wasm`) runs as a separate Web Worker program; published web bundles including it must preserve `reader/espeak/LICENSE` and `README.md` and satisfy GPL-3.0-or-later obligations for eSpeak NG. |
| **`m-bootloader` 2.4** (optional web installer step) | **MIT** | Attribute Julius Vitkauskas and include its MIT license if bundled in any future web installer. |
| **Unused optional `fm1-base` modules** (FatFs, micro-ecc, AOSP SBC, lwIP) | BSD / Apache-2.0 | Not linked under current `fm1.toml` (`ble = false`, no `sd`/`wifi`/`bt_audio`). Obligations apply only if enabled in future phases. |

> **Unofficial firmware notice**: Neither OFFWORLD nor BLACKWIRE is made, endorsed, or supported by M-VAVE.
