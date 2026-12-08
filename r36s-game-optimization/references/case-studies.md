# Case studies on the R36S (RK3326, Cortex-A35, Mali-G31 MP2, libmali blob, ArkOS)

Four ports measured on the same device class. Provenance matters: numbers come from each project's own notes, measured on the device unless stated. The same technique helped one game and did nothing for another, so treat every item as a hypothesis to test, not a recipe.

## 1. Super Mario Sunshine (GameCube, GX to GLES shim over a decompilation port)

Result: worst scene (Delfino Plaza) ~89 ms/frame, Ricco ~61 ms, hotel ~41 ms with our GX shim. We first wrote that 30 FPS was physically unreachable. **That verdict was withdrawn:** an independent port (sms-linux-arm-port with the Starlet renderer, release v0.1.2) ran 24-26 FPS on the same device in a Delfino spawn view where our build ran ~12 FPS (81 ms median). One scene, one run per build, no camera movement; neither build reached 30 FPS there. Counter comparison and design notes: SKILL.md section 2b.

- 764 draws per frame in the worst scene; ~42 us per draw in libmali regardless of triangle count (replay of one recorded GL frame: 1 triangle per draw still cost 32 ms).
- GPU active ~56 ms per frame (Mali counters), CPU of the GL thread ~43 ms; the frame behaved like their sum.
- Almost every draw was preceded by a real state change: 280 matrix loads, 106 GEN_MODE, ~100 blend, ~97 texture per frame. Batching inside one flush merged 3 draws per frame.
- Helped: simplified fragment shaders (121 to 91 ms), static buffers (147 to 93 ms), async GL thread, PGO (-4..-5%), query reads two frames late (-3 ms).
- Did nothing: `glDrawRangeElementsBaseVertex`, reducing attributes, `early_fragment_tests`, cpuidle off, prefetch, removing one sync read (the wait moved to swap), ThinLTO (crash at start).
- Late finding: libmali held the whole frame's GPU work until the swap, which then blocked ~35 ms while it ran. `glFlush` every 50 draws moved the vertex/tiler half into submission: -10 to -12 ms in Delfino, -5 ms in Ricco, -3.5 ms in the hotel, identical picture and player positions.
- Method that paid off: GL-call replay variants, thread sampler with PC chains, Mali counters, histogram of why each batch flushed.

## 2. Call of Duty 4 (KisakCOD, D3D9 to GLES layer, killhouse low preset)

Result: ~13 FPS first render, ~65 ms after fixes; memory was the first blocker, then draw count.

- Probe first: a tiny C program dumped GL version, extension list, limits and per-call costs on the device before any design. Found: GLES 3.2, no S3TC (DXT decoded to RGBA8 or transcoded at load), no clip-control (remap z in the VS), ETC2/ASTC present.
- Bare draw call 12-16 us with identical state; texture bind +1-2 us, program switch +5-8 us. In the real scene `glDrawElements` cost ~41 us each.
- **OOM from buffer updates**: `glBufferSubData` made the Mali copy the whole buffer each time; the "unaccounted" GPU-side memory grew from ~100 MB to ~430 MB and the OOM killer ended the game. Fix: `glMapBufferRange` with `GL_MAP_UNSYNCHRONIZED_BIT`.
- `glDrawRangeElements` (min/max vertex known): glDrawElements total 25 to 14.6 ms, frame 75 to 65 ms. (Did nothing in the Sunshine shim: re-test per game.)
- VAO cache and removing texture swizzles: no gain (reverted). The cost is inside the driver's draw call.
- **Tiny-scissor trick** to split CPU from GPU: set a 1x1 scissor, frame went 75 to 51 ms, so ~24 ms was GPU fill/shading and ~51 ms CPU/driver. Per draw class (opaque, blended, off-screen) the same trick attributes GPU time.
- Viewport at 75% (56% of pixels): swap wait 28 to 4.7 ms, frame 64 to 42.7 ms. `r_mode` did not change the real device size on KMS/DRM, so a render scale must be done in the layer.
- Memory: ~640 MB free for the game; process 430-470 MB plus page cache plus GPU-side growth. ASLR had to be disabled (re-exec with `ADDR_NO_RANDOMIZE`) because the game needs low addresses; `MAP_FIXED_NOREPLACE` needs kernel 4.17, the device has 4.4.
- Packaging bugs found only by running on 32-bit/qemu: missing `_FILE_OFFSET_BITS=64` made `readdir` fail with EOVERFLOW.
- Do not start games over SSH while EmulationStation owns the display (flicker); start from a Ports menu entry.

## 3. Colin McRae Rally 2.0 (OpenCMR2, OpenGL ES 3.0 mode)

Result: race frame 116-128 ms (8.6 FPS) at first, ~39-43 ms (23-25 FPS) after fixes.

- Breakdown on the device: game logic ~1-6 ms, command submission ~27 ms (draw calls ~30 us each), then waiting for the GPU. Mali renders at the swap, so submission and GPU run one after the other. Frames come in multiples of 16.7 ms even with vsync off.
- **Fragment shader was the real GPU cost**: a trivial shader gave 52 ms; fill was ~65 ms of the frame. Fix: one fragment program per state combination (stage setup, alpha test, fog, fade) with the values compiled in as constants: 52-65 ms, and then halving or quartering the pixels no longer changed the time.
- Compile cost: ~250 ms per variant on Mali (visible hitches, ALSA underruns). Fix: save `glGetProgramBinary` blobs in a cache keyed by hash of source + GL_VERSION + GL_RENDERER; prewarm known variants during the first frames with a per-frame time budget. Warm start 33 ms vs ~3.9 s for 16 variants.
- No effect: vertex lighting off, skipping the backdrop copy, depth without stencil, `glInvalidateFramebuffer`, skipping readback, triangle instead of `BlitFramebuffer`, rebasing indices to 32 bit.
- **`glFlush` every 100 draws**: mean 57.7 to 47.7 ms (it lets the driver start work early). In Sunshine it first seemed to do nothing, judged by frame time in another configuration; every 50 draws later gave -10 ms.
- Draw merging done properly: group opaque draws by state content + buffer + format into one call (32-bit indices with the base vertex added): 47.7 to 42.7 ms. Foliage that blends and writes depth: join runs into one draw by baking world-space vertices and putting textures into an atlas (1024x1024, 1 px border): upper bound measured first with a throw-away "wrong picture" build (~10 ms), then built: executor CPU 41-45 to 32-35 ms. Measure the upper bound before building.
- Skipping draws of <= 6 indices: 59 to 47 ms. Many tiny draws cost as much as big ones.
- Profiling without `perf`: SIGPROF sampler with PC and link register plus `/proc/self/maps`, resolved offline with `nm`. Showed the load time was dominated by font distance-field generation (43%), not rendering; turning outline fonts and vector icons off cut load from 140 to 67 s. Always profile load time separately from frame time.
- The device drifted: the same binary measured 42 ms on one day and 56 ms another (governor `interactive` vs `performance`: 50.7 ms). Only same-day alternating A/B pairs are comparable.
- `EXT_disjoint_timer_query` existed but measured 0.4 ms for 39 ms frames: not usable as a GPU timer.

## 4. Rally Championship Remaster (own engine, OpenGL ES 2 via SDL2, performance fork)

Result: stage LEVEL33 at 640x480 from ~23 to ~60 FPS (approximate interleaved averages); 48 FPS at 800x600 on a different handheld (RG40XX-H).

- **Generic fragment shader was the GPU bottleneck**: uniform-driven branches (texture on/off, fog, env map, alpha test). Fix: 64 specialised programs built on first use with state baked in as constants; generic program kept as fallback.
- **Mali is tile-based: fragment work runs inside `eglSwapBuffers`** (blocked ~10 ms with the CPU idle). Async swap thread, then a dedicated GL thread fed by a 16 MB single-producer ring buffer; calls that return data stay synchronous.
- Client-side vertex arrays were faster than VBOs on this driver for this game's data, so the vertex path stayed unchanged. (Sunshine got the opposite: static buffers for repeated display lists helped a lot. Test both.)
- CPU frequency: ArkOS caps at 1248 MHz; the launcher raised `scaling_max_freq` to the top OPP (1296 MHz) and restored it on exit.
- `-O3` was bit-identical to `-O2` for the simulation (no FMA emitted) and faster; LTO was optional and worked here (it crashed in the Sunshine port): make it a switch.
- Verification that kept it safe: fixed-step runs with physics records and frame dumps compared by md5 with each feature on and off.
- End state: GL thread ~16.5 ms (swap ~10 + GL calls ~6.7), game thread ~15.7 ms (sim 5 + draw 10.7): both near saturation, so more threads would not help; further gains need less GPU work.

## Cross-cutting rules these four support

1. Probe the device first (GL version, extensions, limits, per-call costs). Do not design from desktop assumptions (no S3TC, no clip control, no anisotropy, 4.4 kernel, 1 GB shared RAM).
2. Real draw calls cost 30-42 us of CPU; a synthetic bare draw 12-16 us. Use the real figure for the submitting thread's load, not as a hardware frame-time ceiling.
3. Fragment shader specialisation (state as compile-time constants) was the biggest single win in three of four ports. Do it before anything exotic. Cache program binaries and prewarm.
4. Mali defers fragment work to the swap: submission and GPU serialize unless the renderer is built to overlap them (a GL thread alone is not enough if anything waits for the GPU mid-frame). Measure the split (tiny scissor, swap wait, counters) before choosing.
5. Merge draws only after a throw-away upper-bound experiment, and only when state is really equal (count why each batch flushes).
6. Dynamic buffers: `glMapBufferRange` unsynchronized (or persistent mapping), never `glBufferSubData` in a hot path.
7. Check each trick per game: `glFlush` cadence, `glDrawRangeElements`, VAO caching, VBO vs client arrays all had opposite results across these ports.
8. Keep determinism: md5 of simulation state after a fixed replay with each optimization on and off.
