# XXCL session handoff

The mode menu is controllable. The next goal is to render the remaining menu transitions and indexed scenes. Prefer general, modular fixes in shared kernel and device code. Start by checking the state with `git status --short --branch` and `git log -5 --oneline`.

## Local checkpoint (25 December 2026)

Use `./xxcl` for the PyQt6 launcher, `./xxcl --version` to identify the tested build and `./xxcl --play FILE` for a quick run. The launcher's temporary HDD is removed on exit. The shell shortcut retains its temporary HDD. F1 toggles diagnostics and F2 opens the keyboard editor. All 20 local tests passed with PyQt6 and GDB, including a generated Night Watch launch and cleanup.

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
ctest --test-dir xbe-inspect/build --output-on-failure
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

## Next steps

1. **Menu rendering.** Source-alpha + ONE blending now passes the earlier Save/Load stall. Check short arrow taps on slower frames. Some small text has missing pixels. Verify pixel centers and fractional rectangle coverage.
2. **3D geometry.** For the attract-mode draws, trace `SET_TEXTURE_MATRIX_ENABLE`, lighting state, vertex arrays and the `ARRAY_ELEMENT16` chain (sample header `0x41BC1800`). Do not count drawing as done until geometry and camera transforms are applied.
3. **DSP.** Continue from `P[0x174] = 0x0CC4A0` and the surrounding instructions. Never patch audio state or CPU wait flags by hand.

## Invariants

- No behaviour keyed on a game name, title ID, file name or observed guest address.
- Keep data exports and function exports separate in the kernel export table. Preserve the Xbox calling conventions.
- Validate DMA targets before acting on them. GET only advances past a processed method.
- SDL and frame readback stay on the main thread. Never draw the diagnostics overlay into the guest image.
- Use a separate HDD for integration runs. Never commit game files, saves or memory dumps.
- [STATUS.md](STATUS.md) holds measurements and open issues. [PROJECT_ARCHITECTURE.md](PROJECT_ARCHITECTURE.md) holds module boundaries.
