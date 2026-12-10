---
name: r36s-game-optimization
description: Method, debugging playbook and measured facts for porting or optimizing 3D games on the R36S / RK3326 (4x Cortex-A35, Mali-G31 MP2, libmali GLES, ArkOS), from four on-device ports (Super Mario Sunshine, Call of Duty 4, Colin McRae Rally 2, Rally Championship). Use when profiling, finding bottlenecks, debugging slow frames, crashes or OOM on the device, setting a frame budget, deciding whether 30 FPS is reachable, tuning a GLES renderer or a native game port for this handheld, or when asked "can game X run on R36S".
---

# R36S game optimization

Distilled from four ports measured on the device: Super Mario Sunshine (GX to GLES, ~40 experiments), Call of Duty 4 (D3D9 to GLES layer), Colin McRae Rally 2 (OpenGL ES mode) and Rally Championship (own GLES2 engine). Per-game evidence is in `references/case-studies.md`; read it when you need numbers or want to know which trick helped which game. Numbers are for RK3326 at 1296 MHz, GPU 520 MHz, DDR 666 MHz, libmali r13p0.

**Start here for a new port:** follow the phases in `references/porting-method.md`. **For an existing port that is too slow:** follow `references/optimization-process.md`. Measurement scripts are in `scripts/`.

## 0. Feasibility first (do this before any optimizing)

Estimate from the original hardware workload, but **never call a target physically impossible from one renderer's numbers**. An earlier version of this skill did that and was wrong: a second renderer ran the same game scene on the same device at twice the frame rate.

- CPU cost of a real draw call in libmali was 30-42 us in three ports (a synthetic bare draw only 12-16 us). Use it to estimate the load of the thread that submits GL. It is not a frame-time ceiling: that thread can run in parallel with the game, the command decoder and the GPU.
- A35 is in-order: pointer-chasing game logic runs at IPC ~0.4. Game logic that took 5 ms on the original console can take 40 ms.
- The goal is frame time near **max(each CPU stage, GPU)**. If it is near CPU(GL thread) + GPU instead, the renderer serializes them; treat that as a bug to fix, not as a property of the device.
- Read GPU utilisation from Mali counters first: `MaliGPUActiveCy / (fps * GPU clock)` per frame. Well below ~70% in a slow scene means the GPU is waiting.
- Before reporting "not reachable", compare with an independent renderer or port of the same or a similar game on the same device, if one exists.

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

## 2b. Pipeline design that doubled the frame rate

Super Mario Sunshine, same R36S, same spawn view in Delfino Plaza: an independent renderer ([Starlet](https://github.com/Producdevity/starlet), used by [sms-linux-arm-port](https://github.com/Producdevity/sms-linux-arm-port)) ran 24-26 FPS where our GX shim ran ~12 FPS. Measured per frame:

| | Starlet | our shim |
|---|---|---|
| GPU active | ~32 ms | ~35 ms |
| GPU busy share of the frame | 83% | 44% |
| GL draw calls | ~411 | ~790 |
| non-fragment jobs | 1145 | 1245 |
| vertex/tiler queue cycles | 3.8 M | 8.9 M |
| CPU, all threads | ~85 ms | ~73 ms |
| largest CPU thread | ~28 ms | ~46 ms |

It did not win by doing less GPU work or using less total CPU. Measured sources:
- **Overlap.** Three CPU stages (game, command decode and record, GL submission) each under the frame time. Forcing decode and GL onto one thread (`SMS_INLINE_GL=1`) dropped it from ~25 to ~16 FPS (40 to 61 ms).
- **Less waiting.** Even single-threaded it took 61 ms against our 81 ms, with similar CPU on that thread (45 vs 46 ms).
- **Half the draw calls.** Of ~1089 guest draws per frame it culled ~509 and submitted ~411 GL draws (batching and instancing), against our ~790. The time share of this part was not isolated.

Job counts are a poor proxy for draw calls: they were similar while draw calls differed by 2x.

Design points seen in its source and docs (not measured one by one, so test each):
- Recording makes no GL calls; recorded segments (every 256 KiB) go to a submission thread while the frame is still being built.
- No GL queries at all: the one pixel counter the game needs is computed on the CPU.
- Every readback is asynchronous (PBO plus fence); the console's synchronization points read CPU-side snapshots instead of waiting for the live framebuffer.
- Indexed geometry stays resident on the GPU, keyed by source and write generation.
- Per draw it packs only the matrix rows the program reads (at most 480 bytes instead of 3376).
- EFB copies stay on the GPU; compatible copies share a pass; clears are deferred to open the pass that uses them.
- Shipped shader list, built before play; missing programs build in the background.

## 3. What did not work (skip these)

- ThinLTO: segfault at startup for a port that relies on symbol/section layout. Do not retry unless the port has no layout tricks.
- Software prefetch and name-lookup caches in game logic: zero gain, the stalls are not where guessed.
- Merging draw calls inside one flush: no effect when every draw is preceded by a state change (count flush causes per register first). Merging only matrix-differing draws needs per-vertex matrix selection (UBO of snapshots plus an index attribute) for an estimated ceiling of 25% of draws.
- Removing individual GPU sync points (e.g. query reads) one at a time: the wait just moves to eglSwapBuffers. Design the pipeline with none (section 2b), then measure GPU busy share.
- `glFlush` once per present (just before the swap), swap-interval tricks, SWAP_EVERY: no change. Flushing during the frame is different, see below.
- Reducing logic frequency of far objects: gain under 5 ms and breaks determinism.
- Culling our merged batches on CPU against the frustum: zero batches rejected. This does not show that culling is useless: a renderer culling per draw and cluster bounds rejected ~47% of guest draws in the same game.
- Per-batch frustum culling in a shim (Sunshine, vertex test on the clip coordinates the shader writes): 16-32% of triangle batches rejected, picture and game state identical, frame time unchanged within noise (spawn 64.5/68.9 vs 66.5/68.2 ms). With the swap wait and the game thread dominating, fewer draws on the GL thread bought nothing. Measure the share of GL-thread time that is swap wait before building a culler.
- Deferred present (swap n flushes into the next frame): gain only in one view (74 to 67 ms), none elsewhere; keep it behind a flag.
- Splitting the GL thread further after a decode thread exists: nothing to split. Its samples were 49% waiting, 40% libmali, ~1% own code, and one GL context cannot be shared by two threads.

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
| 20-100x slower draws than on the PC | 12-42 us per draw in libmali | draw count, and whether submission overlaps the GPU |
| fragment time independent of pixel count after specialising shaders | now CPU/driver bound | tiny scissor, counters |
| game crashes at start only on device | 32-bit offsets (`_FILE_OFFSET_BITS=64`), ASLR vs low-address allocators (re-exec with `ADDR_NO_RANDOMIZE`), kernel 4.4 lacks `MAP_FIXED_NOREPLACE` | run under qemu-user for the crash, device for the rest |
| frames fine, then stutter after minutes | thermal or governor change; checks temperature in `/sys/class/thermal/thermal_zone0/temp` | log temp and `scaling_cur_freq` with the CSV |
| screen flickers when launched over SSH | EmulationStation owns the display | start from a Ports entry, or stop ES in the test harness |

### Techniques worth testing early (they flip between games, so test each)

Specialise fragment programs per state (won in 3 of 4 ports); `glDrawRangeElements` (CoD4: -10 ms; Sunshine: 0); `glFlush` every N draws (Colin McRae, N=100: -10 ms; Sunshine, N=50: -10 to -12 ms in its heaviest views, N=10: no gain; an earlier "no effect" result in another configuration did not hold); client arrays vs VBOs (Rally Championship: client arrays faster; Sunshine: static VBOs far faster); async swap or GL thread (Rally Championship +big); a decode thread in front of the GL thread (Sunshine: parse, state and batching on their own thread, GL calls proxied to the GL thread through a second queue; -8 to -16 ms in every scene, hotel 43 to 33 ms; core placement of the new thread changed the result, so test it; run-to-run spread grew); raise `scaling_max_freq` from 1248 to 1296 MHz in the launcher and restore on exit; `-O3` when the simulation stays bit-identical; PGO; LTO (works in one port, crashed another, so keep it a switch).

## 5. Diagnostic checklist when a scene is slow

1. Draw calls per frame and GL calls per frame (stats counter by entry point).
2. Why each flush happened (histogram of the changed state register at flush time). If nearly every draw follows a state change, batching is capped.
3. Samples of the GL thread: libmali self time = driver CPU per draw; libpthread under swap = waiting for the GPU; under a query read = a sync read.
4. Mali counters: GPU busy well below ~70% means CPU or serialization bound, not GPU bound. Compare per-frame job, primitive and load/store cycle counts between two builds of the same scene.
5. Trivial-shader test (constant fragment and vertex shader): the floor that shaders cannot go below.
6. DDR bandwidth was only ~0.3 GB/s: memory-clock tests measure latency, not bandwidth.

## 6. Decision rules

- Stop and ask the user before changing the code base, the graphics API or the renderer architecture, and when the target looks unreachable after the cheap wins above.
- Keep every hack behind a flag (env or config) and log it in a decisions file with alternatives and the measured result.
- Determinism check after every change: replay must give identical player position after N frames.
- Offer a lower-FPS mode (20 or 15) early when the worst scene needs more than ~2x of the budget, and say that the figure holds for the current renderer only.
- Never commit game data (ISO, DOL, assets, extracted files); ship the binary, runtime and an extraction script that verifies the user's own image by SHA-1.

## 7. Device plumbing that cost time

- Cross-compile against a sysroot copied from the device (glibc, SDL2, libmali); match its glibc.
- ArkOS: EmulationStation must be stopped for clean timing; start from the Ports menu with a launcher script; restore governors on exit.
- SSH to the device with a key and `IdentitiesOnly`; avoid chaining `sleep` before ssh in tooling (use until-loops).
- libmali exposes ~1000 exported symbols only; GL extension availability (buffer_storage, ETC2, program binary) must be probed on the device.
