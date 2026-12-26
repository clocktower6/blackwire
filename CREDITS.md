# Credits

**BLACKWIRE** by **clocktower6** — a generative cyberpunk soundtrack instrument for the M-VAVE FM-1, licensed under **MPL-2.0**.

BLACKWIRE is forked from **OFFWORLD** (`v0.7.0`) by **swtdr34mz** (MPL-2.0). Original OFFWORLD documentation (`docs/OFFWORLD_README.md`, `docs/MANUAL.md`, `docs/HANDBUCH.md`, PDF manuals), license (`LICENSE`), and Git history are preserved.

## Built on

| Project | Author | Licence | Used for |
| --- | --- | --- | --- |
| [OFFWORLD](https://github.com/swtdr34mz-afk/OFFWORLD) | swtdr34mz | MPL-2.0 | upstream FM-1 synthesizer architecture, DSP foundations, macro sweetspot UX, and build layout |
| [fm1-base](https://github.com/charlesvestal/fm1-base) | Charles Vestal and contributors | MPL-2.0 | platform runtime: screen, panel, audio, MIDI, storage, simulator, WebAssembly emulator, build tools, Terminus & Barlow fonts (SIL OFL 1.1) |
| [felucca-bsp](https://github.com/hugelton/felucca-bsp) | Leo Kuroshita (Hügelton Instruments) and contributors | MPL-2.0 | hardware layer, dual-core support, update loader, packaging |
| JieLi AC79 AIoT SDK | JieLi Technology | Apache-2.0 | bootloader/config assets in `.fwsc` builds (fetched at build time, never committed here) |
| `fm1-reader` & eSpeak NG | Charles Vestal / eSpeak NG contributors | MPL-2.0 / MIT & GPL-3.0-or-later | optional browser emulator screen-reader Web Worker (zero GPL code in device firmware) |

> Unofficial firmware project: neither BLACKWIRE nor OFFWORLD is made, endorsed, or supported by M-VAVE.
