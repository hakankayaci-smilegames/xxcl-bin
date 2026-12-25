# XXCL session handoff

The experimental VP monitor now feeds the SDL device independently of video. The maintainer heard delayed music and severe distortion at the title. Check residual underruns, source data and the intermittent DSOUND fault. Keep automated runs silent. Start with `git status --short --branch` and `git log -5 --oneline`.

## Local checkpoint (25 December 2026)

Use `./xxcl` for the PyQt6 launcher, `./xxcl --version` to identify the tested build and `./xxcl --play FILE` for a quick run. The launcher's temporary HDD is removed on exit. The shell shortcut retains its temporary HDD. F1 toggles diagnostics and F2 opens the keyboard editor. All 22 local tests passed with PyQt6 and GDB, including a generated Night Watch launch and cleanup.

**Gelişmiş ayarlar** stores runtime overrides per game. The built-in log and charts remain available after exit. Copy or save the relevant lines before leaving the session. Use `XXCL_STATS=1` on the CLI to get the underlying 500 ms samples. FPS measures guest flips. The audio rate counts stereo frames actually supplied per second, including silent guest samples. Both failure counters are cumulative.

Both OpenGL and software displayed frames on Wayland. Select **SDL çizicisi** per game or use [`--renderer`](README.md#choosing-a-renderer). Keep `auto` as the default. Neither the CPU nor the GPU was established as the cause of the reported menu failure.

### Latest menu report

The maintainer confirmed main-menu navigation in *Sega GT 2002* and reported a crash on entering a mode. The supplied excerpt reaches 27,146 draws and 2,510 flips. At shutdown, GET and PUT both read `0486D188`. The debug block and `[VIDEO] Pencere kapatildi.` come from the `SDL_QUIT` path in [window.cpp](xbe-inspect/src/video/window.cpp). There is no crash marker or blocked GET in the excerpt. The preceding `RtlInitAnsiString` lines show path initialization only. The [FIFO counter definitions](PROJECT_ARCHITECTURE.md#video-path) explain `PENDING` and `LAST`.

Earlier runs with replayed Start input hit a separate `DSOUND` fault in the launcher with OpenGL, direct software and headless runs. A single delayed Start also reproduced that fault. See [STATUS.md](STATUS.md) for the signature. Keep this separate from the latest report and the earlier indexed geometry stall. For the next reproduction, record the exact mode and input sequence, build ID, SDL backend, both output streams and process exit status. If the window freezes, record F1 counters before closing it.

## First audible menu sound

**Current path.** The worker applies voice methods, advances supported buffers and generates stereo blocks even if the monitor is off. Game startup opens the default SDL output automatically. Set `XXCL_VP_AUDIO=0` on CLI launches or uncheck audio in the launcher to mute it. The defaults are 96 ms prefill and 80% volume. Use low volume for the first listening test. Playback includes pitch interpolation, stereo peak limiting and 5 ms ramps around starvation. The diagnostic mix approximates the first two volume sends and omits DSP effects. See [Audio and MMIO](PROJECT_ARCHITECTURE.md#audio-and-mmio). Physical speaker output is unverified.

```bash
XBE="/path/to/game/default.xbe"
RUN="$(mktemp -d /tmp/xxcl-audio.XXXXXX)"
./xxcl --version >"$RUN/version.txt"
SDL_AUDIODRIVER=dummy XXCL_STATS=1 XXCL_TRACE_APU=1 XXCL_TRACE_USB=1 ./xxcl "$XBE" --run \
  --dvd-root "$(dirname "$XBE")" --hdd-root "$RUN/hdd" \
  --renderer auto >"$RUN/session.log" 2>&1
echo "$?" >"$RUN/exit-status.txt"
grep -E 'STATS|APU VP|AUDIO|APU DSP GP.*stopped|interrupt IN|blocked GET|CRASH|UNIMPLEMENTED' "$RUN/session.log" | tail -60
```

**Headless replay.** Set `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy` and use `XXCL_PAD_REPLAY` with 500 ms Start presses every 8 s from 10 s through 58 s. Compare an idle menu with one 300 ms Down press at 70 s. Use fresh disks. Timing varies. Check that both sessions reach the menu before attributing differences to input. A source peak is measured before attenuation. The SDL message confirms nonzero callback output and may refer to the intro. Neither measurement proves speaker output.

In two runs of `1.0.0+gd1f9dad2bf.dev.db60b890`, Down triggered ADPCM voice 72 (first source peak 1481, final cursor 23679). The second run confirmed the change to Quick Battle by SDL readback. The idle control stayed on the initial mode and did not start that voice. See [STATUS.md](STATUS.md).

### Next checks

1. **Playback.** On `1.0.0+gd1f9dad2bf.dev.12873eb4` the 96 s silent replay recorded 2 underruns and no drops. An idle launcher run without replay showed 2 underruns and no drops at 62 s before interruption. Repeat it with a fresh temporary disk for at least 96 s and save the session log. Check whether the reported distortion coincides with a rising underrun counter, a peak spike or corrupted guest buffer data. Reproduce at low volume only after inspecting silent measurements. Startup silence before the first PCM signal remains unexplained.
2. **Voice processor.** Investigate completion interrupts, lists, envelopes and streams. The original replay could hit `DSOUND` during voice shutdown. Preserve the input and full logs on any recurrence. Never force guest state.
3. **GP DSP.** The latest shutdown sample was `PC=0x174`, words `0CC4A0/00000B/0AC460`. In [apu_dsp.cpp](xbe-inspect/src/kernel/apu_dsp.cpp) the register forms of `BRSET #0,X0,+11` and `BSET #0,X0` are missing. Inspect `git show a3a1b59` and `git show 88ed790` for prior implementations and tests. Both were reverted by `0cf709d`. Recheck operand widths, flags and branch targets before reuse. Confirm the next actual stop with `XXCL_TRACE_APU=1`. Never force DSP state or guest wait flags.
4. **Full output path.** Connect VP mix bins to GP processing. Follow the observed DMA destinations through scratch or FIFO, then investigate the encode processor and AC’97 path. Check buffer wrap, underruns and synchronization. The [architecture guide](PROJECT_ARCHITECTURE.md#audio-and-mmio) describes current limits.

### Suggested skills

Use `superpowers:systematic-debugging` to isolate the next missing voice operation. For implementation, use `superpowers:test-driven-development` and `superpowers:verification-before-completion`. Register new sources and tests in `xbe-inspect/CMakeLists.txt`.

## Local checkpoint (22 December 2026)

The [fork review](docs/FORK_REVIEW.md) covers the selective XODK port. Build with i386 SDL2 and libcrypto. Run `./xxcl --controls` or use F2 in game. Enter sends Start, Z confirms, X cancels and arrows move the selection. Repeated Enter presses through the intro and title, then Down in the mode menu, reached Save/Load. Timings vary. In a headless run use `XXCL_TRACE_USB=1 XXCL_TRACE_DRAW=1` with a fresh HDD. All 17 local tests passed with Python and GDB installed.

## Earlier repository state (18 December 2026)

- `main` contains the NV2A/SDL rendering path, the title-screen checkpoint and the public-release cleanup (license, contributing guide, docs).
- Branches `dsp-movec-modifier` and `feat/dsp-movec-modifier-copy` hold commit `f2db393` (DSP `MOVEC` between modifier registers). It is superseded: `main` already implements the more general `MOVEC S1,D2 / S2,D1` form with tests, so these branches can be deleted.
- GitHub Actions (`.github/workflows/ci.yml`) builds and runs `ctest` on every push to `main` and every pull request.
- Local debugging scratch (gdb scripts, patch scripts, logs, dumps) is intentionally untracked. Keep it out of Git.

## Reproduce

Build and run the tests as described in the [README](README.md):

```bash
SDL_VIDEODRIVER=dummy ctest --test-dir xbe-inspect/build --output-on-failure
```

For integration runs, use only a trusted local XBE and a fresh HDD:

```bash
XBE="/path/to/game/default.xbe"
HDD="$(mktemp -d /tmp/xxcl-guest.XXXXXX)"
SDL_VIDEODRIVER=dummy XXCL_CAPTURE_NONBLACK=1 \
  XXCL_CAPTURE_DRAW=19600 XXCL_CAPTURE_FRAME="$HDD/title.bmp" \
  timeout -k 3s 270s ./xxcl "$XBE" --run \
  --dvd-root "$(dirname "$XBE")" --hdd-root "$HDD" >"$HDD/session.log" 2>&1
grep -E 'Captured|blocked|draws=|CRASH|UNIMPLEMENTED' "$HDD/session.log" | tail -12
```

The draw count in this example targets the frame after the *Sega GT 2002* (PAL) intro. It does not guarantee exact timing. Capturing does not stop execution, so a `timeout` exit code of 124 is expected: inspect the log and image separately. For a shorter boot check, drop the draw limit and use `XXCL_CAPTURE_FLIP=55`.

## Separate graphics follow-up

1. **Menu rendering.** Source-alpha + ONE blending now passes the earlier Save/Load stall. Check short arrow taps on slower frames. Some small text has missing pixels. Verify pixel centers and fractional rectangle coverage.
2. **3D geometry.** For the attract-mode draws, trace `SET_TEXTURE_MATRIX_ENABLE`, lighting state, vertex arrays and the `ARRAY_ELEMENT16` chain (sample header `0x41BC1800`). Do not count drawing as done until geometry and camera transforms are applied.

## Invariants

- No behaviour keyed on a game name, title ID, file name or observed guest address.
- Keep data exports and function exports separate in the kernel export table. Preserve the Xbox calling conventions.
- Validate DMA targets before acting on them. GET only advances past a processed method.
- SDL and frame readback stay on the main thread. Never draw the diagnostics overlay into the guest image.
- Use a separate HDD for integration runs. Never commit game files, saves or memory dumps.
- [STATUS.md](STATUS.md) holds measurements and open issues. [PROJECT_ARCHITECTURE.md](PROJECT_ARCHITECTURE.md) holds module boundaries.
