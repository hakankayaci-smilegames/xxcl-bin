# Review of Zach Leahan’s XODK fork

[ZacharyLeahan/xxcl-bin at df257c2](https://github.com/ZacharyLeahan/xxcl-bin/tree/df257c2d347834ec13e9c6fccfd706ee79b38fe5) adds 28 commits after the common base `376801f`. The local branch also has one independent commit, `b01b4e4`. The comparison covers 60 files, 3,724 additions and 58 deletions. The fork targets a Kodi Omega build on a Linux guest with a Windows front end.

## What carries over

This tree adapts GPL-3.0 code and tests by Zach Leahan from the above revision. The following groups describe the scope of the port.

| Fork work | Local use |
| --- | --- |
| Kernel and generated XBE, starting at `f43a7e2`, `ddb15f4`, `80b009e` | 37 bindings, import inspection, worker startup, memory queries, file operations, virtual SMC, offline PHY, SHA-1 and HMAC |
| Thread identity, TLS, PRCB, clock probes, FATX and file disposition | General services and contract tests. CLI/STI leave host interrupt flags unchanged. They do not serialize guest threads. |
| Graphics including `c67b011`, `d9f5bdb`, `1953da7` | Float RGBA quads, alpha textures, diffuse overlays, selected combiner state, bilinear sampling, split quads and draw diagnostics. Local extensions cover collapsed and split four-vertex strips. |
| Debugger | GDB thread and instruction commands. The Windows VM, private ZIP staging, symbol maps and display transport stay separate. |

## Findings before a full merge

1. **The controller path changes guest code.** In [omega_live.cpp, lines 82–109](https://github.com/ZacharyLeahan/xxcl-bin/blob/df257c2/xbe-inspect/src/omega_live.cpp#L82-L109) the live path locates a specific input pump and replaces a call displacement. Another XBE has different code and cannot use that interface. Local input uses the guest’s OHCI lists and XID reports.
2. **The launch path selects device behavior.** In [main.cpp, lines 68–75 and 161–178](https://github.com/ZacharyLeahan/xxcl-bin/blob/df257c2/xbe-inspect/src/main.cpp#L68-L178) a fixed HDD location selects direct DMA, display width and graphics notifications. The same program launched from DVD can see different devices. Leave those changes out until device state can select them independently.
3. **The memory limit depends on allocation order.** [Virtual commits](https://github.com/ZacharyLeahan/xxcl-bin/blob/df257c2/xbe-inspect/src/kernel/virtual_memory.cpp#L55-L66) check a 64 MiB budget, but [pool allocations](https://github.com/ZacharyLeahan/xxcl-bin/blob/df257c2/xbe-inspect/src/kernel/ex.cpp#L34-L42) can still succeed after the last page is committed. The local accounting lock covers both orders, including contiguous allocations and worker stack storage.
4. **A collapsed strip stalls the FIFO.** The fork’s [rasterizer](https://github.com/ZacharyLeahan/xxcl-bin/blob/df257c2/xbe-inspect/src/kernel/nv2a_raster.cpp#L125-L131) rejects nonrectangular strips. A transition can send four vertices with a common Y. The local renderer validates both triangles, applies the shared-edge rule and produces no fragments for zero area.

**Verdict** — port the shared services selectively. Keep the VM and title-specific hooks out of the native runtime.

## Verification boundary

The comparison is source-based. Local tests run the adapted code, a generated 105-import XBE and standalone device fixtures. Neither the commenter’s private executable nor the fork’s Windows/Kodi workflow was used. Import resolution alone does not establish runtime compatibility. The PHY reports link down, settings last for the process, SMBus covers a small set of registers and file information classes are limited.
