---
name: r36s-game-optimization
description: Method, debugging playbook and measured facts for porting or optimizing 3D games on the R36S / RK3326 (4x Cortex-A35, Mali-G31 MP2, libmali GLES, ArkOS), from four on-device ports (Super Mario Sunshine, Call of Duty 4, Colin McRae Rally 2, Rally Championship). Use when profiling, finding bottlenecks, debugging slow frames, crashes or OOM on the device, setting a frame budget, deciding whether 30 FPS is reachable, tuning a GLES renderer or a native game port for this handheld, or when asked "can game X run on R36S".
---

# R36S game optimization

Distilled from four ports measured on the device: Super Mario Sunshine (GX to GLES, ~40 experiments), Call of Duty 4 (D3D9 to GLES layer), Colin McRae Rally 2 (OpenGL ES mode) and Rally Championship (own GLES2 engine). Per-game evidence is in `references/case-studies.md`; read it when you need numbers or want to know which trick helped which game. Numbers are for RK3326 at 1296 MHz, GPU 520 MHz, DDR 666 MHz, libmali r13p0.

## 0. Feasibility first (do this before any optimizing)

Estimate from the original hardware workload, not from hope:
- Draw calls per frame at the heaviest scene. Budget on this device: **30-42 us CPU per real draw call in libmali** (Sunshine 42, CoD4 41, Colin McRae 30; a synthetic bare draw is only 12-16 us, so do not plan with that). 30 FPS leaves ~15 ms for the driver, so **about 350-400 draw calls per frame is the ceiling**. GameCube/PS2-era scenes with 700+ draws will not fit.
- GPU time scales with geometry plus fragments; Mali-G31 MP2 managed ~25 ms for ~15k triangles of vertex/tiler work and ~31 ms of fragments at 640x480 with blending-heavy content in the worst scene.
- A35 is in-order: pointer-chasing game logic runs at IPC ~0.4. Game logic that took 5 ms on the original console can take 40 ms.
- Frame time is closer to **CPU(GL thread) + GPU than to max of them** with libmali. Do not count on overlap.

If the heaviest scene exceeds these by more than 2x, stop and report to the user (target 20 FPS or reduced scope) instead of grinding.

## 1. Measure before changing

1. Build a deterministic replay (recorded input, fixed clock) and a per-frame CSV (wall, logic, gx, swap, GPU-wait). Run 3x; spread must be under 3%.
2. Set governors to `performance` for CPU, GPU (`/sys/class/devfreq/ff400000.gpu`) and DMC; stop EmulationStation; restore afterwards (use a trap). Without this results are noise.
3. No `perf` on ArkOS and libmali is stripped. Use: a SIGPROF-style sampler per thread (500 Hz, PC plus frame-pointer chain, resolve with `nm`), per-thread CPU time from `/proc/<pid>/task/*/stat`, PMU counters via `perf_event_open` (IPC, L2 miss), and Mali counters via libGPUCounters (GPU active %, fragment jobs, tiles).
4. Split the frame: game thread vs GL thread vs GPU. A GL thread blocked in libpthread under `libmali` is waiting on the GPU, not working.
5. A/B with a replay of one recorded GL frame (record the call stream, replay variants: draws only, every 2nd draw, index count /2 and /4, 1 triangle per draw). This separates per-draw cost from per-triangle cost in minutes.
6. Write each result with before/after in a PERF log. A claim without a device measurement is a hypothesis; several earlier "wins" were reversed this way.

## 2. What worked (ranked by value)

- **Fragment work reduction**: simplified TEV/fragment shaders, constant-colour test shaders to bound the gain, EFB copy quality off/half. Largest single gain (121 to 91 ms on the worst scene).
- **Static vertex/index buffers** for content that repeats (display lists / model data in one persistent buffer, `GL_EXT_buffer_storage` persistent mapping): 147 to 93 ms. Check it is not already done before building it.
- **Async GL thread** with the game thread running one frame ahead.
- **Query/readback latency**: never read occlusion or pixel-count queries in the frame they were issued; read them 2 frames later (3-deep ring). Gain is small (~3 ms) but removes stalls.
- **PGO with clang** (-4..-5% on game logic, consistent). aarch64 glibc has no profile runtime in the clang driver: build `compiler-rt` profile lib from source, instrument with `-Xclang -fprofile-instrument=clang`, link whole-archive, train on-device with real scenarios, rebuild with `-fprofile-use`. Verify determinism after.
- Internal render scale 0.5: about -16 ms on a fragment-heavy scene; draw-distance culling: about -14 ms but with a floor from draw-call count.

## 3. What did not work (skip these)

- ThinLTO: segfault at startup for a port that relies on symbol/section layout. Do not retry unless the port has no layout tricks.
- Software prefetch and name-lookup caches in game logic: zero gain, the stalls are not where guessed.
- Merging draw calls inside one flush: no effect when every draw is preceded by a state change (count flush causes per register first). Merging only matrix-differing draws needs per-vertex matrix selection (UBO of snapshots plus an index attribute) for an estimated ceiling of 25% of draws.
- Removing individual GPU sync points (e.g. query reads): the wait just moves to eglSwapBuffers.
- `glFlush` per present, swap-interval tricks, SWAP_EVERY: no change.
- Reducing logic frequency of far objects: gain under 5 ms and breaks determinism.
- Culling batches on CPU against the frustum when the game already culls: zero batches rejected.

## 4. Debugging and bottleneck hunting playbook

Work in this order; each step either names the bottleneck or removes a suspect cheaply.

1. **Probe the device before designing** (a 100-line C program over SSH, started from KMS/GBM): GL_VERSION, extensions, limits, and timed micro-costs (bare draw, texture bind, program switch, uniform upload). Known facts: GLES 3.2, no S3TC (decode DXT on load, or transcode to ETC2/ASTC), no clip control, no anisotropic filtering, EXT_disjoint_timer_query is useless (0.4 ms for a 39 ms frame).
2. **Split the frame into three owners**: game thread, GL/driver CPU, GPU. Sources: per-thread CPU time from `/proc/<pid>/task/*/stat`, sampler with PC chains for each thread, wait time inside swap and in query reads.
3. **Tiny-scissor test** (1x1 scissor, everything else unchanged): if the frame drops by X ms, X ms was GPU fill/shading; the rest is CPU/driver. Repeat per draw class (opaque / blended / off-screen) to attribute GPU time.
4. **Trivial-shader test** (constant colour FS and VS): the floor shaders cannot go below. If the frame barely moves, stop touching shaders.
5. **Resolution/viewport test** (75% viewport or half scale): confirms fill-bound versus not. Note: on KMS/DRM `r_mode`-style options may not change the real device size, so scale inside the renderer.
6. **Replay one recorded GL frame** with variants (draws only, every 2nd draw, index count /2 and /4, 1 triangle per draw, skip draws of <= 6 indices): separates per-draw from per-triangle cost in minutes.
7. **Count why each batch flushed** (histogram of the changed state register at flush time) before building any batching. If almost every draw follows a state change, batching is capped; if runs share state except texture or matrix, an atlas or per-draw matrix index can pay (measure the upper bound with a throw-away "wrong picture" build first).
8. **Profile load time separately from frame time.** Colin McRae spent 43% of a run in font distance-field generation, not rendering.
9. **Look at the swap**: Mali does fragment work in `eglSwapBuffers`. A long blocked swap with idle CPU means serialization; overlap with an async swap or GL thread (Rally Championship) and check the sum-vs-max behaviour afterwards. Removing a single sync point only moves the wait to the swap.
10. **Compare only same-day alternating A/B pairs** and fix governors first. The same binary measured 42 ms one day and 56 ms another (`interactive` vs `performance` governor).

### Symptom to cause

| symptom | usual cause on this device | check |
|---|---|---|
| frame time in multiples of 16.7 ms | display locked to 60 Hz even with swap interval 0 | histogram of frame times |
| OOM kill early in 3D rendering, process RSS looks fine | `glBufferSubData` on big buffers: Mali copies the whole buffer, GPU-side memory balloons (`MemAvailable` drops, "unaccounted") | use `glMapBufferRange` + `GL_MAP_UNSYNCHRONIZED_BIT` |
| hitches in the first minutes, audio underruns | shader compilation on the Mali, 250-500 ms per variant | cache `glGetProgramBinary`, prewarm with a per-frame budget |
| 20-100x slower draws than on the PC | 12-42 us per draw in libmali | draw count first |
| fragment time independent of pixel count after specialising shaders | now CPU/driver bound | tiny scissor, counters |
| game crashes at start only on device | 32-bit offsets (`_FILE_OFFSET_BITS=64`), ASLR vs low-address allocators (re-exec with `ADDR_NO_RANDOMIZE`), kernel 4.4 lacks `MAP_FIXED_NOREPLACE` | run under qemu-user for the crash, device for the rest |
| frames fine, then stutter after minutes | thermal or governor change; checks temperature in `/sys/class/thermal/thermal_zone0/temp` | log temp and `scaling_cur_freq` with the CSV |
| screen flickers when launched over SSH | EmulationStation owns the display | start from a Ports entry, or stop ES in the test harness |

### Techniques worth testing early (they flip between games, so test each)

Specialise fragment programs per state (won in 3 of 4 ports); `glDrawRangeElements` (CoD4: -10 ms; Sunshine: 0); `glFlush` every ~100 draws (Colin McRae: -10 ms; Sunshine: 0); client arrays vs VBOs (Rally Championship: client arrays faster; Sunshine: static VBOs far faster); async swap or GL thread (Rally Championship +big); raise `scaling_max_freq` from 1248 to 1296 MHz in the launcher and restore on exit; `-O3` when the simulation stays bit-identical; PGO; LTO (works in one port, crashed another, so keep it a switch).

## 5. Diagnostic checklist when a scene is slow

1. Draw calls per frame and GL calls per frame (stats counter by entry point).
2. Why each flush happened (histogram of the changed state register at flush time). If nearly every draw follows a state change, batching is capped.
3. Samples of the GL thread: libmali self time = driver CPU per draw; libpthread under swap = waiting for the GPU; under a query read = a sync read.
4. Mali counters: GPU active % below ~60% means CPU or serialization bound, not GPU bound.
5. Trivial-shader test (constant fragment and vertex shader): the floor that shaders cannot go below.
6. DDR bandwidth was only ~0.3 GB/s: memory-clock tests measure latency, not bandwidth.

## 6. Decision rules

- Stop and ask the user before changing the code base, the graphics API or the renderer architecture, and when the target looks unreachable after the cheap wins above.
- Keep every hack behind a flag (env or config) and log it in a decisions file with alternatives and the measured result.
- Determinism check after every change: replay must give identical player position after N frames.
- Offer a lower-FPS mode (20 or 15) early when the worst scene needs more than ~2x of the budget; do not spend weeks chasing 30.
- Never commit game data (ISO, DOL, assets, extracted files); ship the binary, runtime and an extraction script that verifies the user's own image by SHA-1.

## 7. Device plumbing that cost time

- Cross-compile against a sysroot copied from the device (glibc, SDL2, libmali); match its glibc.
- ArkOS: EmulationStation must be stopped for clean timing; start from the Ports menu with a launcher script; restore governors on exit.
- SSH to the device with a key and `IdentitiesOnly`; avoid chaining `sleep` before ssh in tooling (use until-loops).
- libmali exposes ~1000 exported symbols only; GL extension availability (buffer_storage, ETC2, program binary) must be probed on the device.
