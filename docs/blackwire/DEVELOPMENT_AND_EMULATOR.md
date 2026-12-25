# BLACKWIRE — Development Setup, Baseline Builds, Emulator & Hardware Deployment

---

## 1. Dependency Setup (Pinned Versions Preserved)

All build tools follow upstream `fm1-base/tools/toolchain.lock` and `.github/workflows/build.yml` without modifying pinned versions:

| Dependency | Pinned Version / Commit | Purpose | Location |
| --- | --- | --- | --- |
| `fm1-base` submodule | `b0c384b21b095fb4f940025ce6ce7348625b4dda` | Platform layer, build system, host sim, Wasm emulator | `fm1-base/` |
| `felucca-bsp` submodule | `7b77bfbce8e0d185461a79d164c893551492ded1` | AC791N/WL82 BSP & rescue tools | `fm1-base/bsp/` |
| JieLi pi32v2 toolchain | `20260730.1` (`clang 4.0.1`, SHA-256 verified) | Native FM-1 firmware compiler & linker | `fm1-base/.toolchain/jieli/` |
| JieLi AC79 SDK (sparse 3 files) | `AC79NN_SDK_V1.2.1_2023-12-13` (`d179b448...`) | `uboot.boot`, `cfg_tool.bin`, `cfg/eq_cfg_hw.bin` | `fm1-base/.toolchain/ac79-sdk/` |
| `fm1-reader` (incl. eSpeak NG Wasm) | `2f49d91c142b1304fc5654496b35d40607d8511e` | Browser emulator screen-reader word expansion & voice | `fm1-base/.toolchain/fm1-reader/` |
| Python + Pillow / fonttools | Python 3.11+ (`3.12`), `pillow==13.0.0`, `fonttools`, `libfribidi0` | Font rasterization (`gen_font.py`) & word list codegen | `fm1-base/.venv/` + active `python3` |
| Emscripten (`emsdk`) | `6.0.10` (`emsdk` commit `a2b92777574c2feda07994cd4f1079a3dfc151f8`) | Browser WebAssembly emulator (`--web`) | `~/.emsdk/` |
| Host C compiler | `gcc` / `cc` (C99) | Host simulator (`--host`) | System `PATH` |

### Fresh Local Setup Commands (Linux x86-64 / Ubuntu 24.04)

```bash
# 1. Initialize recursive submodules
git submodule update --init --recursive

# 2. Fetch SHA-256 / commit-pinned JieLi toolchain, AC79 SDK files, Python .venv, and fm1-reader
command -v uv >/dev/null 2>&1 || fm1-base/tools/setup_toolchain.sh --only uv
fm1-base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python,fm1-reader

# 3. Install Pillow 13.0.0 and fonttools for the default python3 interpreter
python3 -m pip install -q pillow==13.0.0 fonttools

# 4. Install Emscripten 6.0.10 at the CI-pinned emsdk commit
git clone -q https://github.com/emscripten-core/emsdk.git "$HOME/.emsdk"
git -C "$HOME/.emsdk" checkout -q a2b92777574c2feda07994cd4f1079a3dfc151f8
"$HOME/.emsdk/emsdk" install 6.0.10
"$HOME/.emsdk/emsdk" activate 6.0.10

# 5. Export required environment variables in your shell profile
export X0X_FONTSET=terminus
export EMSDK="$HOME/.emsdk"
export PATH="$HOME/.emsdk:$HOME/.emsdk/upstream/emscripten:$PATH"
```

*Note (Ubuntu 24.04)*: Unlike older Ubuntu 22.04 CI recipes that installed `libtinfo5`/`libncurses5`, the pinned `20260730.1` JieLi `clang` and `ld` binaries link solely against standard `libc`/`libstdc++`/`libm`/`libdl`/`libpthread`/`librt` and run natively on Ubuntu 24.04 with no legacy ncurses packages required. On macOS / ARM64 hosts, `fm1-base/tools/build.py` automatically runs the JieLi toolchain inside the pinned distroless container (`gcr.io/distroless/cc-debian13:debug-nonroot`) via Docker or Podman.

---

## 2. Reproducible Build & Test Commands

Run everything at once with the Phase 0 verification script:

```bash
scripts/verify_baseline.sh --clean
```

Or run each target individually (with `X0X_FONTSET=terminus` set):

```bash
# 1. Host simulator build & all 5 test suites
python3 fm1-base/tools/build.py . --host
for t in tests/basic.txt tests/split.txt tests/glide.txt tests/world.txt tests/midi.txt; do
  build/host/offworld_host "$t" build/host
done

# 2. Native FM-1 firmware (.fwsc, .bin, firmware.json)
python3 fm1-base/tools/build.py .

# 3. Browser WebAssembly emulator (upstream default parts: resample)
python3 fm1-base/tools/build.py . --web

# 4. Standalone self-contained browser emulator bundle (with Web MIDI + local fonts & words)
scripts/build_emulator.sh
```

### Verified Phase 0 Baseline Results (Unmodified OFFWORLD `1e587ef`)

| Target / Suite | Result | Timing / Artifacts / Notes |
| --- | --- | --- |
| **Host simulator (`--host`)** | **PASS** | `6.6 s` clean build → `build/host/offworld_host` (`274 KiB`). 3 benign GCC warnings in upstream `fm1-base` (`sense.c` sign-compare, `plat_host.c` array-bounds). |
| `tests/basic.txt` | **PASS** (31/31 assertions) | 46,804 ms simulated, 1,443 blits, peak `-16.9 dBFS`, `1.1%` host CPU |
| `tests/split.txt` | **PASS** (26/26 assertions) | 5,346 ms simulated, 211 blits, `0.8%` host CPU |
| `tests/glide.txt` | **PASS** (11/11 assertions) | 11,954 ms simulated, 422 blits, `0.5%` host CPU |
| `tests/world.txt` | **PASS** (13/13 assertions) | 24,724 ms simulated, 720 blits, `0.5%` host CPU |
| `tests/midi.txt` | **PASS** (8/8 assertions) | 3,564 ms simulated, 150 blits, `0.3%` host CPU |
| **FM-1 Firmware (`.fwsc`)** | **PASS** (all 5 binary checks `ok`) | `4.6 s` clean build → `build/offworld.bin` (`172,868 B`), `build/offworld.fwsc` (`616,059 B`, identity `FM-1_57500`). Checks passed: `.ram_text` no calls (1,669 insns), no 64-bit mul beside load, no soft-double, RAM/POOL/slot budgets, BSP-only register isolation. |
| **WebAssembly Emulator (`--web`)** | **PASS** | `6.0 s` clean build → `build/emu/app.wasm` (`216,087 B`). |
| **Standalone Emulator Bundle** | **PASS** | `scripts/build_emulator.sh` → `build/emulator/` (`1.6 MiB` total, includes `resample` + `midi` parts, local fonts, local words JSON, zero external asset URLs). |

---

## 3. Standalone Browser Emulator

### Architecture & Why a Bundle Wrapper Is Used

Running `fm1-base/tools/build.py . --web` directly reuses the **actual shared C application and DSP engine** compiled via Emscripten (`-DPLAT_HOST -DPLAT_WEB -sSTANDALONE_WASM`) into `app.wasm` and run inside an **`AudioWorklet`** (`worklet.js`). No JavaScript rewrite of the synth exists.

However, the Phase 0 audit identified three gaps in raw `build/emu/` for standalone static deployment:

1. **Web MIDI was not enabled by default**: `fm1-base` includes a built-in Web MIDI part (`web/emu/parts/midi.js` + `midi_worklet.js`), but OFFWORLD's `fm1.toml` does not declare `emu = ["midi"]`. Setting `FM1B_EMU="resample midi"` enables both sample-rate resampling and Web MIDI without modifying any upstream source files.
2. **Relative sibling paths (`../fonts/`, `../words/`)**: `emu/index.html` loads `../fonts/fonts.css` and `../words/8a2673bcb6.json`. If `words/` is missing next to `emu/`, `loadWords()` falls back to an outbound fetch to `https://swtdr34mz-afk.github.io/OFFWORLD/words/8a2673bcb6.json`.
3. **Leftover build artifacts**: `build/emu/` contains `o2/dsp_engine.o` (`297 KiB`) and an empty `web/` directory.

[`scripts/build_emulator.sh`](../../scripts/build_emulator.sh) resolves all three cleanly by assembling `build/emulator/`:

```text
build/emulator/                (1.6 MiB total, zero external network dependencies)
├── index.html                 (redirects to emu/)
├── emu/
│   ├── index.html             (virtual FM-1 panel, 240×240 canvas, keyboard & ARIA)
│   ├── app.wasm               (216 KiB shared C synth + UI + platform sim)
│   ├── worklet.js             (AudioWorklet processor)
│   ├── app.js / app_worklet.js
│   ├── parts/
│   │   ├── parts.js / parts_worklet.js
│   │   ├── resample_worklet.js (4-point cubic Hermite resampler for 48/96 kHz hosts)
│   │   ├── midi.js / midi_worklet.js (Web MIDI input/output + port selector)
│   └── reader/                (offline screen-reader words.js + eSpeak NG Wasm worker)
├── fonts/                     (local Barlow WOFF2 fonts + fonts.css + OFL.txt)
└── words/
    └── 8a2673bcb6.json        (local screen-reader word table — prevents external fetch)
```

### Running Locally & Static Deployment

- **Local desktop run** (Linux/macOS/Windows with Python 3):
  ```bash
  scripts/serve_emulator.sh        # builds if needed, serves on http://127.0.0.1:8080
  ```
  Then open `http://localhost:8080/emu/` in **Chrome** or **Edge** desktop and click **Switch on**.
- **Static hosting deployment**: Upload `build/emulator/` as-is to GitHub Pages, Netlify, Cloudflare Pages, S3/CloudFront, or any static HTTPS host.
  - **No server-side code, backend, database, account, API key, or physical FM-1 is required.**
  - **No `COOP`/`COEP` headers or `SharedArrayBuffer` are required** (verified zero references across all JS and Wasm files).
  - **Do not open via `file://`**: Browsers block `fetch("app.wasm")`, ES module imports, Web Workers, and `AudioWorklet` on `file://` origins. Always serve over `http://localhost` / `http://127.0.0.1` or `https://`.

### Controls in the Browser Emulator

- **Virtual FM-1 Panel**: Click/drag knobs, hold or Shift-click/right-click buttons and keys to latch, slide across keys for glissando.
- **Computer Keyboard** (when panel is focused and **Keyboard shortcuts** is checked):
  - White keys `0..7`: `Q W E R T Y U I`
  - White keys `8..15`: `A S D F G H J K`
  - Black keys `0..10`: `1 2 3 4 5 6 7 8 9 0 -`
  - Buttons: `P` = PLAY (DRONE), `O` = REC (MEMORY), `Esc` = HOME, `Z` = OCT-, `X` = OCT+
  - Encoder: `ArrowUp` / `ArrowDown` = SELECT (`TONE`)
  - Focused control: `Space`/`Enter` hold, `Shift+Enter` latch, `Arrow`/`PageUp`/`PageDown` turn knobs.
- **Web MIDI**: Click **MIDI ports** in the toolbar to grant Web MIDI access and choose MIDI Input/Output devices (supported in desktop Chrome and Edge; browsers without Web MIDI display a non-fatal status message).
- **Persistence**: Emulator flash state (`OBJ_SETTINGS`) persists locally in browser `localStorage` (`offworld-emu-store`) and can be cleared with **Factory reset**.

### Browser Verification Status

- **Verified in headless Chromium (Blink/V8/WebAudio/Wasm/WebMIDI engine shared by Chrome and Edge desktop)**:
  - Root `/` redirect to `/emu/` (HTTP 200)
  - All local runtime assets (`fonts/fonts.css`, 4× `Barlow*.woff2`, `words/8a2673bcb6.json`, `app.wasm`, `worklet.js`, `parts/resample_worklet.js`, `parts/midi.js`, `parts/midi_worklet.js`, `reader/words.js`) loaded from localhost with HTTP 200 and **zero outbound/external network requests**
  - Zero console errors on boot and interaction
  - AudioWorklet booted cleanly (`status: "On."`, live CPU telemetry `4–7%`)
  - 240×240 display rendered boot sequence and live OFFWORLD UI
  - Virtual panel key/button clicks (`White key 5`, `PLAY STOP`) updated display, note sign, and LED state
  - Computer keyboard shortcuts (`KeyP`, `KeyQ`) toggled DRONE and lit virtual keys
  - **MIDI ports** button opened Web MIDI selector dropdowns cleanly with zero errors
- **Still requires manual desktop verification**:
  - Audible Web Audio playback quality and sample-rate resampling on physical speakers/headphones in **Chrome desktop** and **Edge desktop** (Windows/macOS)
  - Live external MIDI controller input over Web MIDI in **Chrome desktop** and **Edge desktop**

> **Performance disclaimer**: The `4–7%` CPU figure measured in the browser reflects desktop host execution inside WebAssembly (32 MiB memory, 1 MiB stack), **not** M-VAVE FM-1 hardware CPU utilization.

---

## 4. Hardware Deployment & Recovery Considerations (Future Phases Only)

> **Phase 0 Safeguard**: Do **not** flash physical FM-1 hardware or publish installable BLACKWIRE `.fwsc` packages during Phase 0. The mechanisms below are documented now to guide safe future hardware testing.

### `.fwsc` Packaging & Two-Step USB-MIDI Update
- `.fwsc` wraps a JieLi UFW image with 20 interleaved identity-marker bytes (`FM-1_57500` dev, `FM-1_575XXYYZZ` release), containing:
  1. `flash.bin` (SFC-encrypted app slot `[0x4000, 0x93000)` + `cfg_tool.bin` + `eq_cfg_hw.bin`)
  2. `ota.bin` (LZ4-compressed RAM update loader loaded at `0x01C0A800`)
- Flashing runs over **USB-MIDI SysEx** (M-UPGRADE compatible) via `fm1-base/tools/fm1_install.py` or a Web MIDI installer:
  - **Step 1**: Running firmware verifies the package, stages `ota.bin` in `0xE0000..0xE4FFF`, writes `UPDATA_PARM`, and reboots into RAM loader.
  - **Step 2**: RAM loader verifies chip key `0x980F`, writes only changed 4 KiB sectors inside `[0x4000, 0x93000)` (never touching boot head `[0, 0x4000)` or user store `[0x97000, 0xE0000)`), clears `UPDATA_PARM`, and reboots.

### Four-Layer Brick Protection & Recovery
1. **Boot-head preservation & resumable OTA**: `[0, 0x4000)` is never erased by normal updates; power loss mid-flash leaves `UPDATA_PARM` set so the unit boots back into the RAM update loader.
2. **Watchdog & Boot-Loop Guard (`main_fm1.c:1208-1277`)**: Hardware WDT + `.noinit` failure counter enters **Safe Mode** (USB-MIDI + OTA + crash PC readout, audio disabled) after **2 failed boots**, and automatically enters mask-ROM **UBOOT** after **4 failed boots**. Manual UBOOT entry: hold `REC` at power-on.
3. **Optional `m-bootloader` (`FM-1_099`)**: MIT-licensed persistent bootloader adding hardware power-on recovery keys (`PLAY` = recovery menu, `REC` = update mode).
4. **Mask-ROM UBOOT Rescue (`fm1-base/bsp/tools/fm1_rescue.py`)**: Unbricks a unit over USB (`4C4A:8057` `"WL80UBOOT1.00"`, `sudo` required on macOS/Linux) by dumping a full 1 MiB backup, validating exact SHA-256-pinned stock M-VAVE V15/V16 images, and writing differing sectors high-to-low with full read-back verification.
   - **Important caveat**: `fm1_rescue.py` intentionally refuses to write if `[0, 0x4000)` does not match stock V15 or V16 (for example, if `m-bootloader` is installed — on those units, use `m-bootloader`'s built-in `PLAY`/`REC` recovery menu).
- **User settings backup**: `fm1-base/tools/fm1_backup.py` backs up and restores `OBJ_SETTINGS` over USB-MIDI SysEx with CRC-32 verification and on-device confirmation. Before flashing any future BLACKWIRE alpha firmware, always back up stock/existing settings and maintain a known-good stock M-VAVE `.fwsc` image on hand.
