# XXCL architecture

XXCL runs trusted i386 XBE machine code in the host process. Kernel exports implement selected Xbox services. Devices consume the guest's own MMIO writes and memory structures. There is no sandbox. The VFS root only controls paths resolved through the file services.

## Build and ownership

`xxcl_core` is a C++20 static library shared by the executable and the contract tests. It owns the loader, kernel and devices. The executable adds the main loop and SDL2 renderer. CMake lists sources explicitly and applies the i386 ABI, four-byte caller stack realignment, frame pointers and large-file support consistently to all consumers.

| Module under `xbe-inspect/src` | Responsibility |
| --- | --- |
| `xbe.cpp`, `loader.cpp` | Check file ranges, map the image, install fault handlers, enter guest code |
| `kernel.cpp`, `kernel/exports.cpp` | Bind data and callable imports, collect diagnostics, stop on unimplemented calls |
| `kernel/xodk.cpp`, `xodk_system.cpp` | Interlocked operations, timing, metadata, offline devices and OpenSSL-backed SHA-1/HMAC |
| `kernel/ohci.cpp`, `video/gamepad.cpp`, `video/keyboard.cpp` | USB0, one XID controller, host SDL events and persistent keyboard bindings |
| `kernel/kpcr.cpp`, `ps.cpp`, `handles.cpp` | Thread identity, TLS, lifetime and shared kernel handles |
| `kernel/dispatcher.cpp`, `nt_time.cpp`, `critical_section.cpp`, `unwind.cpp` | Events, timers, interrupts, deferred callbacks, clocks, synchronization and limited x86 termination handling |
| `kernel/vfs.cpp`, `io.cpp`, `device_io.cpp` | Path resolution, files, directories, volumes and device requests |
| `kernel/mm.cpp`, `virtual_memory.cpp`, `physical_memory.cpp`, `guest_dma_memory.cpp` | Allocations, virtual memory, physical translation and shared CPU/GPU mappings |
| `kernel/hal.cpp`, `mmio.cpp` | Device apertures, register side effects and interrupt status |
| `kernel/apu*.cpp` | Audio register queues, voice mixing, scatter/gather DMA and DSP execution |
| `kernel/nv2a.cpp`, `nv2a_pfifo.hpp`, `nv2a_graphics.cpp` | Per-channel submission, RAMHT, DMA objects, graphics state and frame ownership |
| `kernel/nv2a_raster.cpp`, `nv2a_texture.cpp`, `nv2a_blit.cpp` | Software drawing, texture sampling and rectangular transfers |
| `audio/playback.cpp` | Main-thread SDL device management and callback playback |
| `main.cpp`, `video/window.cpp` | Device and display scheduling, SDL events, presentation, diagnostics and readback |

## Launcher and builds

CMake copies `launcher.py` and `runtime_panel.py` beside the executable. With no arguments or `--launcher`, the native binary starts the host Python/PyQt6 interface. The launcher uses `--title`, `--version` and `--check-imports` for inspection. Each game runs in a separate native process with explicit DVD and HDD arguments. The launcher owns the XDG library and temporary disk lifetime. Only the native parser decodes the XBE certificate.

The launcher validates per-game runtime settings against a fixed list of environment variables. It runs the game directly via QProcess. The session page consumes the merged output, samples guest flips and draw calls from `[STATS]` lines and keeps 60 measurements per chart. It batches display updates every 80 ms, reports bursts over 500 lines per batch and retains up to 2,500 lines. Filtering, copying and saving operate on local text. No shell accepts input.

The version 1 library stores an optional `renderer` per game. Older entries default to `auto`. The launcher passes `--renderer MODE` to the native process. The shell's `--play` shortcut forwards arguments after the XBE path. The standalone keyboard editor always uses automatic presentation.

`cmake/version.cmake` generates the version header on build from the CMake project version, optional Git revision and a fingerprint of edited build inputs. The same code appears in the launcher, SDL caption and CLI.

## Native execution

The parser uses the [XBE header layout](https://xbdev.net/fileformats/xbe/NonOfficialXBEFileFormat.pdf). It checks the section and import ranges before binding addresses. Only the file-backed part of each section supplies code or imports. The loader reserves the declared image address without replacing existing mappings. Unimplemented imports have per-ordinal diagnostic stubs made executable after construction. The image itself still uses writable executable pages for native compatibility.

The [Xbox kernel declarations](https://github.com/XboxDev/nxdk/blob/master/lib/xboxkrnl/xboxkrnl.h) define guest layouts and calling conventions. An export may designate a variable, a stdcall function or a fastcall function. Keep argument widths, stack cleanup and register usage explicit. Each guest pthread installs an FS descriptor for its KPCR. The host keeps GS. The guest's stack metadata and TLS have separate backing from the actual pthread stack. A bootstrap thread and a system thread use the same setup. The creating thread attempts to pin guest execution to one CPU after launching the two device workers.

Handle closure releases one reference. Running threads and object references may outlive a handle. Suspension uses a signal and futex and is best-effort during host calls. The dispatcher models notification and synchronization events, one-shot and periodic timers, a bounded DPC queue drain and callbacks at the relevant thread-local IRQL. A monotonic counter drives elapsed time. Calendar conversions use 100 ns intervals since 1601 UTC. SEH support covers a validated stack chain for [termination handlers](https://learn.microsoft.com/en-us/windows/win32/api/winnt/nf-winnt-rtlunwind). Nonlocal continuations and collided unwinds are unsupported.

## Files and memory

The VFS resolves drive letters, symbolic links and device paths. The default HDD root is `./hdd`. The DVD can have an independent read-only root. File services own directory cursors, create dispositions, offsets and completion events. Volume queries model 16 KiB HDD allocation units. Device-specific requests belong in the relevant backend. Use a temporary HDD for integration runs.

A shared memory file backs the low 64 MiB cached and uncached mirrors. The upper DMA range reserves available 1 MiB chunks across all required aliases before SDL and guest thread startup. A host library may occupy a candidate chunk under ASLR. Such chunks remain unavailable. Allocators activate only requested pages. Device code resolves guest ranges through the registration service. Device workers share a read lock on the registration table while borrowing independent ranges. Changing registrations or freeing pages requires an exclusive lock. The lock protects mapping lifetimes. Device data inside each range remains the responsibility of its owner. GPU DMA borrows mappings for one packet. It never retains raw pointers to guest allocations across submissions. Virtual reservations, commits, decommits and releases are tracked separately.

The 64 MiB guest budget is serialized by the virtual memory mutex. It counts image pages, virtual commits, pool bytes, contiguous allocations and worker stack/TLS storage. Aliases and uncommitted reservations do not consume additional pages.

## Controller path

The main loop samples SDL on the main thread. A monotonic clock advances USB in millisecond slots with a 32-slot catch-up limit. Keyboard edges survive until a complete controller report reaches the guest. The editor suppresses pad input while open. USB0 exposes a protected register page with a writable device alias. Write completion handles register semantics. The main loop borrows registered physical memory for bounded control and periodic descriptor walks, writes the HCCA done list and releases the mapping lock before IRQ1 dispatch. Only one full-speed pad and small, contiguous general transfers are modeled.

## Video path

1. The guest writes a pushbuffer, RAMIN and USER DMA registers. The worker synchronizes the selected channel and decodes a bounded number of packets per pass.
2. RAMHT resolves handles within the active channel. DMA object permissions, alignment, ranges and packet completeness are checked. Method words are copied before any operation that might alias the pushbuffer. A rejected operation leaves GET at its header.
3. Each channel owns its graphics registers, inline vertices, flip indices and pending surface. A clear validates both targets before writing either. Supported linear surfaces include R5G6B5, X8/A8R8G8B8, Z16 and Z24S8. Drawing is a limited pretransformed path for rectangles and split four-vertex primitives with texture sampling, modulation, component masks, tests and selected blending.
4. Sampling covers base-level swizzled or pitched 32-bit color, swizzled alpha, [DXT1](https://learn.microsoft.com/en-us/windows/win32/direct3d9/opaque-and-1-bit-alpha-textures), [DXT3 and DXT5](https://learn.microsoft.com/en-us/windows/win32/direct3d9/textures-with-alpha-channels). Pitched textures use texel coordinates. The other formats use normalized coordinates. Arbitrary vertex programs, combiners, lighting, mip selection and indexed 3D geometry are outside this path.
5. A flip copies the pending surface to an owned ARGB snapshot. Single-buffer clients can publish on completion of a submission. Vblank releases flip stalls. The worker exchanges only the latest completed image with the main thread. SDL performs upload, presentation and optional readback before the diagnostic overlay. Host FPS and guest flips measure different work.

The CPU rasterizer batches eligible rows with SSE2, decodes four-row DXT bands and retains scalar paths for tails and unsupported states. Reusable frame buffers and idle redraw suppression reduce copying. Renderer selection applies only to SDL presentation. In `auto`, SDL tries acceleration and falls back to software. Explicit `accelerated` and `software` requests require matching SDL renderer flags. The main thread checks the flags and logs the backend and video driver before starting the guest.

On `SDL_QUIT`, `video_poll_events()` stops both workers, prints DSP and FIFO statistics, then logs the window closure before SDL teardown. Equal GET and PUT mean the sampled FIFO has no outstanding words at that instant. `Nv2aFifoObserver` increments `PENDING` whenever it observes a changed GET/PUT pair with unequal values. `LAST` records the last such pair. Neither field measures the current queue depth.

The [NV2A method definitions](https://github.com/XboxDev/nxdk/blob/master/lib/pbkit/nv_regs.h) are a reference for register values. Several state setters only retain their values. A successful register write alone does not establish that a draw mode is supported.

## Audio and MMIO

The loader traps writes to selected protected pages and single-steps the original instruction. Keep signal handlers free of locks, allocation and device callbacks into guest code. `mmio_complete_write()` queues APU writes. The worker drains them in `apu.cpp`, updates voice processor (VP) scatter/gather entries and bootstraps the global processor (GP) DSP from guest scratch memory. It signals a frame per block of 32 stereo frames at 48 kHz and runs up to 27,000 instructions per block. Timing is not cycle accurate.

`apu_dsp_dma.cpp` parses descriptors. The transfer callback in `apu_dsp.cpp` accepts scratch buffers `0xE` and `0xF` only. FIFO IDs 0–3 reach the callback but are rejected. Scratch transfers validate the descriptor window and mapped pages before copying. Live changes to the scatter/gather limit allow a pending DMA to retry.

`apu_voice.cpp` applies [VP methods](https://github.com/xemu-project/xemu/blob/master/hw/xbox/mcpx/apu/apu_regs.h) to 128-byte guest descriptors. Selection controls parameter writes. Start, pause and stop carry their own voice IDs. The worker skips locked and paused voices. It borrows registered memory for each voice, reads packed mono/stereo signed PCM16 or [Xbox ADPCM](https://xboxdevwiki.net/Xbox_ADPCM) through the VP page table, then commits the cursor and mix together. Missing pages leave the current block silent for that voice. The [IMA decoder](https://wiki.multimedia.cx/index.php/IMA_ADPCM) follows the [xemu VP](https://github.com/xemu-project/xemu/blob/master/hw/xbox/mcpx/apu/vp/vp.c) convention of 64 positions per block including the predictor. Fractional pitch uses linear interpolation, including the transition back to the loop point. The end offset is inclusive. Stop and natural completion clear the active flag and update the first buffer notifier when mapped.

Game startup opens the default SDL audio device unless `XXCL_VP_AUDIO=0`. The main thread owns SDL calls. Its 48 kHz device callback reads completed blocks without accessing guest memory, allocating or waiting for video. The APU worker fills a bounded ring to a configurable target (default 96 ms, capacity 192 blocks). At the target it still polls MMIO. When the device stops reading for 200 ms the worker reverts to a wall clock. With no device it retains 64 recent blocks and advances voice state.

The callback waits for prefill at startup and after starvation. Gain ramps over 5 ms when starting or approaching an empty ring. The mixer limits peaks with a common stereo gain and recovers over up to 100 ms. The main thread samples output levels and frame counts every half second when tracing. Underruns count rebuffering events. Drops count discarded blocks. The first two volume sends provide an approximate diagnostic mix. Voice lists, stream descriptors, envelope processing, completion interrupts, GP mix-bin routing, the encode processor and AC’97 remain incomplete. See the [Xbox APU overview](https://xboxdevwiki.net/APU) and [DSP56300 manual](https://www.nxp.com/docs/en/reference-manual/DSP56300FM.pdf).

## Verification

See [README](README.md) for build and launch commands and [STATUS](STATUS.md) for the current integration boundary. Tests use constructed memory, original guest instructions and temporary files. Keep game data, extracted buffers and generated XBE images out of Git.

| Test (`xbe-inspect/tests`) | Covers |
| --- | --- |
| `gamepad_tests`, `ohci_contract_tests` | Keyboard editing, virtual SDL controller, USB enumeration and transfer validation |
| `xodk_tests`, `debugger_commands` | Kernel exports, memory limits, known digest vectors and optional GDB command loading |
| `kernel_runtime_tests` | Threads, handles, dispatcher objects, time and unwinding |
| `memory_contract_tests`, `physical_memory_contract_tests` | Virtual and physical memory services, DMA mappings |
| `io_contract_tests`, `vfs_contract_tests` | Path resolution, file and device requests |
| `mmio_contract_tests` | Trapped register writes and interrupt status |
| `apu_voice_tests`, `audio_playback_tests` | VP commands, PCM and ADPCM, loops, invalid DMA, queue bounds, dummy and unavailable SDL drivers |
| `apu_contract_tests`, `apu_dsp_contract_tests`, `apu_dsp_dma_contract_tests` | APU queues, DSP opcodes and SGE DMA |
| `nv2a_contract_tests`, `nv2a_graphics_tests` | PFIFO, RAMHT, DMA objects, clears, drawing and textures |
| `nv2a_dxt_tests`, `nv2a_scanline_tests` | DXT decoding, scalar pixel comparisons, masks, depth and clipped blits |
| `launcher_contract.py` | Optional offscreen PyQt6 library, per-game renderer persistence, child arguments, launch and temporary disk cleanup |
| `first_frame.py` | Generated XBE end to end: native CPU, DMA, PFIFO, graphics, SDL presentation and pixel readback |
| `loader_contract.py` | Retail and debug headers, large import tables, malformed sections, dummy-driver renderer selection, rejection before guest entry, default audio, explicit mute and unavailable audio fallback |

C++ tests link `xxcl_core` directly. The Python tests run only when CMake finds Python 3. Add new contract tests to the test list in `xbe-inspect/CMakeLists.txt`.

## Repository hygiene

Only source, tests and documentation are tracked. Local debugging scratch, build trees, virtual HDD contents and captures are ignored. The project is licensed under GPL-3.0 ([LICENSE](LICENSE)). Contribution rules are in [CONTRIBUTING.md](CONTRIBUTING.md).
