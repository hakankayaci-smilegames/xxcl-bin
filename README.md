# XXCL — Xbox XBE Compatibility Layer

[![CI](https://github.com/smiledev-git/xxcl-bin/actions/workflows/ci.yml/badge.svg)](https://github.com/smiledev-git/xxcl-bin/actions/workflows/ci.yml)

**English** · [Türkçe](docs/README.tr.md)

XXCL is an experimental compatibility layer that runs original Xbox executables (XBE) on Linux. Instead of emulating the CPU, it runs the 32-bit x86 guest code natively, implements Xbox kernel exports on top of Linux services, and models the memory-mapped hardware (NV2A GPU, APU and its DSP) in software.

> **Only run XBE files you trust.** Guest code runs inside the XXCL process with your user permissions. A separate virtual HDD keeps saves apart but is **not** a sandbox.

## Status

As of December 2026, *Sega GT 2002* (PAL) boots from an extracted DVD directory through its logos, Sofdec/ADX splash and intro video. It accepts Start at the 640 × 480 title screen. Confirming **NEW GAME** reaches the mode menu, where you can navigate between options. Entering a mode can still fail. The cause of the latest report is unresolved. Indexed 3D rendering remains incomplete and racing is unverified.

| Area | State |
| --- | --- |
| XBE loading, kernel imports, threads, events, timers | Working for the tested paths |
| File system (HDD, DVD, devices) | Working |
| NV2A: PFIFO, RAMHT, DMA, clears, 2D/pretransformed draws, DXT textures | Working |
| NV2A: general 3D (vertex programs, indexed geometry, lighting) | Not yet |
| APU / GP DSP | PCM16 and Xbox ADPCM voice buffers, default stereo monitor, partial DSP execution and scratch DMA. |
| USB controller input | One virtual XID pad via USB0, keyboard or SDL controller |

See the [status log](STATUS.md) (Turkish) for measurements and the [audio handoff](SESSION_HANDOFF.md#first-audible-menu-sound) for playback checks and limitations.

## Requirements

- Linux on x86-64 with 32-bit program support
- A multilib C++20 compiler (GCC or Clang)
- CMake 3.13 or newer
- 32-bit SDL2 and OpenSSL development files (Debian/Ubuntu packages `libsdl2-dev:i386` and `libssl-dev:i386`)
- Python 3 for the optional end-to-end tests
- Python 3.9+ and PyQt6 for the optional desktop launcher and its test (`sudo apt install python3-pyqt6` on Debian/Ubuntu). The native CLI works without Qt.

## Build and test

Open the repository root in VS Code with CMake Tools to use the shared source and build paths. See the [agent guide](AGENTS.md) and [bundled skills](.agents/README.md) for development workflows.

```bash
cmake -S xbe-inspect -B xbe-inspect/build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build xbe-inspect/build -j"$(nproc)"
SDL_VIDEODRIVER=dummy ctest --test-dir xbe-inspect/build --output-on-failure
```

## Usage

Run **`./xxcl`** or `./xxcl --launcher` to open the Turkish desktop launcher. Choose **Oyun ekle** (Ctrl+O) or drop one or more trusted XBE files onto the window. Select a game and press **Başlat**. **İçe aktarmaları denetle** lists missing kernel imports without running the game. **Klavye** opens the key editor.

**Gelişmiş ayarlar** saves volume, buffering, diagnostic traces, keymap, input replay and frame capture settings per game. Saved values override matching environment settings. **Başlat** switches the launcher to the session page with guest FPS, draw calls per second, buffered audio and output peak graphs. Freeze, filter, copy or save the visible log. The launcher retains up to 2,500 recent lines and reports skipped bursts. Close the game to review the final log and return to the library.

The launcher defaults to the XBE directory for DVD data and a separate persistent HDD per XBE path under `$XDG_DATA_HOME/xxcl/hdd` (default `~/.local/share/xxcl/hdd`). Override either directory per game. **Geçici HDD kullan** uses a fresh disk and removes it after that session. Removing a list entry keeps the XBE and saves. The library lives at `$XDG_CONFIG_HOME/xxcl/library.json` (default `~/.config/xxcl/library.json`).

Run `./xxcl --version` to identify a build. The launcher and game window show the CMake release number and, when available, a Git revision. Local source edits append a short `.dev.` fingerprint. `./xxcl --title FILE` prints the game name from the XBE certificate, falling back to the file stem or the parent directory for `default.xbe`. Passing an XBE alone still inspects its header.

### Try it without game files

```bash
python3 xbe-inspect/tests/first_frame.py --write xbe-inspect/build/night-watch.xbe
./xxcl xbe-inspect/build/night-watch.xbe --run --hdd-root "$(mktemp -d)"
```

*Night Watch* is a self-made test XBE. Its own x86 code sets up RAMHT, DMA and FIFO registers and draws coloured rectangles with NV2A clear commands. `ctest -R first_frame` runs it headless and checks all 640 × 480 pixels read back from SDL.

### Run a game you own

Quick launch selects the DVD directory and prints the path of a fresh temporary HDD that remains after exit.

```bash
./xxcl --play "/path/to/game/default.xbe"
```

For explicit paths or persistent saves, use the original command below.

```bash
XBE="/path/to/game/default.xbe"
./xxcl "$XBE" --run --dvd-root "$(dirname "$XBE")" --hdd-root "$(mktemp -d)"
```

| Option | Meaning |
| --- | --- |
| `--check-imports` | List missing ordinals without executing guest code. Exit 0 means all resolve, 2 means missing imports, 1 means an error. |
| `--run` | Execute the XBE (otherwise only inspect it) |
| `--renderer MODE` | Select SDL presentation using `auto` (default), `accelerated` or `software` |
| `--dvd-root DIR` | Read-only root of the `D:` drive. Defaults to `D` inside the HDD root |
| `--hdd-root DIR` | Root for saves and settings. Defaults to `./hdd`. Use a fresh directory for tests |

Press **F1** to toggle the diagnostics overlay (host FPS and guest `flips`). Unsupported GPU methods stop at their GET position and unimplemented kernel calls are reported by name and ordinal.

### Choosing a renderer

The launcher saves **SDL çizicisi** per game. **Otomatik** tries acceleration first and falls back to software. **Donanım hızlandırmalı** and **Yazılım** require the selected mode. If it is unavailable, startup stops before guest execution. Use software for a headless run or to investigate display problems.

```bash
./xxcl --play "/path/to/game/default.xbe" --renderer software
```

The terminal line `[VIDEO] SDL presentation=...` identifies the actual renderer and video driver. This setting controls how SDL displays completed frames. The CPU still processes the game's NV2A commands in all three modes.

### Experimental audio

The launcher and CLI open the default SDL audio device when a game starts. Start with low volume. This diagnostic mix uses the first two volume sends and skips DSP effects. Missing sounds and level differences are expected. In **Gelişmiş ayarlar → Ses**, uncheck **Oyun sesini aç** to mute playback. For CLI launches set `XXCL_VP_AUDIO=0`. A larger buffer tolerates longer stalls and adds input-to-sound latency. If the device fails to open, the game continues silently. Use `SDL_AUDIODRIVER=dummy` for silent tests.

### Keyboard and controller

Run `./xxcl --controls` or press **F2** in game. Use the arrows to select an action, press **Enter** and then the desired key. A key already in use swaps assignments. **Esc** cancels capture or closes the panel. **F3** restores the defaults. Changes save immediately to `$XDG_CONFIG_HOME/xxcl/keyboard.ini` or `~/.config/xxcl/keyboard.ini`. The panel sends neutral input while the game continues running.

| Xbox control | Default physical keys |
| --- | --- |
| Start / Back | Enter / Backspace |
| D-pad | Arrow keys |
| A / B / X / Y | Z / X / C / V |
| Left / right trigger | Q / E |
| Black / White | 1 / 2 |
| Left stick (LS) / right stick (RS) | WASD / IJKL |
| Left / right stick click | Left Shift / Right Shift |

Keyboard stick directions and triggers use full travel. The first SDL game controller shares port 1 with the keyboard and supplies analog stick and trigger values. Right and left shoulder buttons map to Black and White. No rumble output yet.

### Compatibility checks

See the [fork review](docs/FORK_REVIEW.md) for the XODK port and its limits. The loader test runs a generated 105-import XBE. To inspect threads, use `gdb -x xbe-inspect/xxcl.gdb --args xbe-inspect/build/xbe-inspect ...` with your normal launch arguments. The commands `xxcl-threads` and `xxcl-pc` show thread stacks and the selected instruction. The script passes SIGSEGV to XXCL for MMIO. GDB can also stop on the single-step SIGTRAP used by MMIO.

### Environment variables

| Variable | Effect |
| --- | --- |
| `XXCL_KEYBOARD_ONLY=1` | Skip SDL physical controller discovery. Keyboard and replay input remain available. |
| `XXCL_TRACE_KERNEL=1` | Log routine memory and file operations |
| `XXCL_KEYMAP=path` | Override the keyboard settings file |
| `XXCL_PAD_REPLAY=path` | Replay rows of elapsed decimal milliseconds and a hexadecimal button mask, e.g. `1000 10` presses Start and `1300 0` releases it. Bits 0–7 are Up, Down, Left, Right, Start, Back, LS, RS. Bits 8–15 are A, B, X, Y, Black, White, LT, RT. |
| `XXCL_TRACE_USB=1` | Trace enumeration, failures and changing input reports |
| `XXCL_TRACE_MEMORY=1` | Log guest memory statistics when queried |
| `XXCL_TRACE_DRAW=1` | Show state and at most 64 inline words at the first failed begin/end per channel |
| `XXCL_TRACE_GPU=1` | Detailed PFIFO/method trace |
| `XXCL_VP_AUDIO=0` | Disable the experimental 48 kHz stereo monitor (enabled by default) |
| `XXCL_AUDIO_VOLUME=80` | Output level in percent (0–100, default 80) |
| `XXCL_AUDIO_BUFFER_MS=96` | Target queued audio duration (32–120 ms, default 96) |
| `XXCL_STATS=1` | Emit guest FPS, draws/s, buffered ms, output peak, cumulative underruns and dropped blocks, and stereo frames supplied per second twice per second |
| `XXCL_TRACE_APU=1` | Log APU MMIO, DSP stops, voice starts/stops, first source peaks and first nonzero device output |
| `XXCL_CAPTURE_FRAME=file.bmp` | Save one presented frame as BMP |
| `XXCL_CAPTURE_INTERVAL=N` | With a capture path, save another BMP every N flips as `path.flip.bmp` until exit. Limit run time to bound disk use. |
| `XXCL_CAPTURE_FLIP=N` | Capture no earlier than guest flip N |
| `XXCL_CAPTURE_DRAW=N` | Capture no earlier than N completed draws |
| `XXCL_CAPTURE_NONBLACK=1` | Skip all-black frames |
| `SDL_VIDEODRIVER=dummy` | Run headless |

Capturing happens before the overlay is drawn and does not stop execution.

## Repository layout

| Path | Contents |
| --- | --- |
| `xxcl` | Launcher script |
| `xbe-inspect/src` | XBE parser, loader, kernel exports and device models |
| `xbe-inspect/tests` | Contract tests and generated-XBE end-to-end tests |
| `docs/` | Turkish README, design specs and implementation plans |
| [PROJECT_ARCHITECTURE.md](PROJECT_ARCHITECTURE.md) | Module boundaries and execution model |
| [SESSION_HANDOFF.md](SESSION_HANDOFF.md) | Reproduction steps, next tasks and invariants |
| [STATUS.md](STATUS.md) | Progress log and open issues |

## Contributing

Pull requests and forks are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) first. In short: no game files, no per-game hacks, and every behaviour change comes with a test.

## License

Copyright (c) 2026 Hakan Kayacı (Smile Games).

XXCL is free software, licensed under the [GNU General Public License v3.0](LICENSE). You may use, study, modify and redistribute it, as long as any distributed version, modified or not, is also released under GPL-3.0 with its source code.

No game files, BIOS or kernel images are included. XXCL is not affiliated with or endorsed by Microsoft, Sega or any game publisher. Xbox is a trademark of Microsoft.
