---
name: r36s-game-optimization
description: Method and measured facts for porting or optimizing 3D games on the R36S / RK3326 (4x Cortex-A35, Mali-G31 MP2, libmali GLES, ArkOS). Use when profiling, setting a frame budget, deciding whether 30 FPS is reachable, tuning a GLES renderer or a native game port for this handheld, or when asked "can game X run on R36S".
---

# R36S game optimization

Distilled from the Super Mario Sunshine native port (GX to GLES, ~40 measured experiments). Numbers are for RK3326 at 1296 MHz, GPU 520 MHz, DDR 666 MHz, libmali r13p0.

## 0. Feasibility first (do this before any optimizing)

Estimate from the original hardware workload, not from hope:
- Draw calls per frame at the heaviest scene. Budget on this device: **~40 us CPU per draw call in libmali** (measured 42 us, independent of triangle count). 30 FPS leaves ~15 ms for the driver, so **about 350 draw calls per frame is the ceiling**. GameCube/PS2-era scenes with 700+ draws will not fit.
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

## 4. Diagnostic checklist when a scene is slow

1. Draw calls per frame and GL calls per frame (stats counter by entry point).
2. Why each flush happened (histogram of the changed state register at flush time). If nearly every draw follows a state change, batching is capped.
3. Samples of the GL thread: libmali self time = driver CPU per draw; libpthread under swap = waiting for the GPU; under a query read = a sync read.
4. Mali counters: GPU active % below ~60% means CPU or serialization bound, not GPU bound.
5. Trivial-shader test (constant fragment and vertex shader): the floor that shaders cannot go below.
6. DDR bandwidth was only ~0.3 GB/s: memory-clock tests measure latency, not bandwidth.

## 5. Decision rules

- Stop and ask the user before changing the code base, the graphics API or the renderer architecture, and when the target looks unreachable after the cheap wins above.
- Keep every hack behind a flag (env or config) and log it in a decisions file with alternatives and the measured result.
- Determinism check after every change: replay must give identical player position after N frames.
- Offer a lower-FPS mode (20 or 15) early when the worst scene needs more than ~2x of the budget; do not spend weeks chasing 30.
- Never commit game data (ISO, DOL, assets, extracted files); ship the binary, runtime and an extraction script that verifies the user's own image by SHA-1.

## 6. Device plumbing that cost time

- Cross-compile against a sysroot copied from the device (glibc, SDL2, libmali); match its glibc.
- ArkOS: EmulationStation must be stopped for clean timing; start from the Ports menu with a launcher script; restore governors on exit.
- SSH to the device with a key and `IdentitiesOnly`; avoid chaining `sleep` before ssh in tooling (use until-loops).
- libmali exposes ~1000 exported symbols only; GL extension availability (buffer_storage, ETC2, program binary) must be probed on the device.
