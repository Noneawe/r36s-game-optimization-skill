# Optimization process (reusable for any game on this device)

For porting a new game from the start, see `porting-method.md`; this file is its optimization phase.

Follow the steps in order. Each ends with a number that decides the next step. Keep a log (`PERF.md`) with the
command, the scene, the number and the conclusion, and a decision log with the alternatives you rejected.

## The search loop (every idea goes through it)

1. **Name the symptom as a number**: "swap blocks 35 ms", not "rendering is slow".
2. **State a hypothesis** and what result would disprove it.
3. **Bound the gain** with the cheapest experiment: an environment switch, an existing flag, or a throw-away build
   that draws a wrong picture. No bound worth having, no work.
4. **Build the smallest change** behind a runtime switch.
5. **A/B on the same binary**, alternating runs, several scenes. Check determinism and screenshots.
6. **Log it**, including failures, with the configuration. A "no effect" holds only for that configuration:
   retest it after the pipeline changes (`glFlush` first looked useless and later gave 10 ms).

Where ideas come from, cheapest first: switches the code already has; counters (draws, GL calls, flush causes);
Mali counters; the list of GPU waits; a reference port; the platform vendor's guidance.

## Step 0. Setup (once per game)

1. A repeatable scene: same level, same camera, no input, or a recorded input replay. Save a screenshot of it.
2. A per-frame CSV (wall, game logic, renderer, swap) or at least an FPS line every few seconds.
3. Run every measurement through `scripts/perf-session.sh` (governors to `performance`, EmulationStation stopped,
   everything restored on exit).
4. Record device facts: GL version, driver revision, glibc, CPU/GPU/DDR clocks, panel refresh rate.

## Step 1. Look for a reference

Is there another port or renderer of this game, or of a game on the same engine, that runs on the same device?
If yes, run it in the same scene and compare. This is the fastest way to learn that your own "hardware limit" is a
software limit.

Without touching its code you can measure: frame rate (`scripts/fliprate.py SECONDS PID`, works on any running
game), CPU per thread, Mali counters. Ask the user to stand still at a recognisable spot and measure both builds
there with the same effect settings.

If its source or docs are available, fill this table for both renderers, marking each cell "measured", "read in
code" or "hypothesis":

| Axis | Questions |
|---|---|
| CPU threads | how many stages; who decodes commands, who calls GL; frames in flight |
| GPU sync | queries, readbacks, copies, when GPU work starts |
| Draws and geometry | draws per frame, culling, batching, instancing, cached geometry, uniform bytes per draw |
| Shaders | precision, specialisation, when programs are built, what happens when one is missing |
| Build and settings | compiler flags, PGO, resolution, effects enabled |

Before writing "we do not do X", search the whole renderer for it, not one file. Check that a ratio you explain with
X is large enough: if the other build submits only 1.2x fewer primitives, culling cannot explain 2.3x geometry cycles.

Check its licence before reading it for more than ideas: do not copy code from a GPL project into a
permissively licensed one. Treat a downloaded binary as untrusted: separate folder, user's approval.

## Step 2. Where does the frame go

Collect all of these for the same scene:

| Measurement | Tool | What it tells you |
|---|---|---|
| CPU time per thread per frame | `scripts/thread-cpu.sh PID 10` | which thread is the longest stage, and whether there are stages at all |
| GPU active cycles per frame | `scripts/mali_counters.cpp`, `scripts/counters-per-frame.py` | GPU time = cycles / GPU clock |
| GPU busy share | GPU time / frame time | below ~70% means the GPU is waiting |
| Draw calls and GL calls per frame | a counter around the GL loader | submission load |
| Time inside each GL entry point and inside the swap | the same wrapper | where the CPU blocks |

Decide:
- frame ≈ GPU time and GPU busy ≈ 100%: **GPU bound**. Go to step 6 (less GPU work).
- frame ≈ longest CPU thread: **CPU bound on that thread**. Go to step 4 or 5.
- frame ≈ CPU of the GL thread + GPU time: **serialized**. Go to step 3. This was the case for our GX shim
  (46 ms + 35 ms = 81 ms).

## Step 3. Find every place that waits for the GPU

Make an inventory before changing anything. Search the renderer for:
`SwapWindow`/`eglSwapBuffers`, `glFinish`, `glClientWaitSync`, `glReadPixels`, `glMapBufferRange` (reading),
`glGetQueryObject*`, and any "wait for the render thread" handshake in your own code.

For each: how many milliseconds per frame, which thread blocks, and what the game really needs from the answer.
Removing one wait often just moves the time to the next one, so judge the result by frame time and GPU busy share,
not by the removed call.

Typical replacements:
- Query results and readbacks: read them one or two frames later, or compute the value on the CPU. If the value
  affects gameplay, run both methods side by side and compare before switching.
- Readbacks: pixel buffer object plus fence, poll without blocking.
- Present: do not make the game thread wait for the swap. Bound the queue to one or two frames with fences.
- Streaming buffers: enough segments that the CPU never waits for the GPU to release one.

### If the swap is where you block

Align a render-thread timeline (monotonic timestamps at frame start, swap entry and swap exit) with Mali counters
sampled every 2 ms on the same clock. Then:
- GPU nearly idle until the swap: the driver is holding the work. Try `glFlush` every N draws (try 50 and 100; too
  small an interval costs more than it gains). This was worth about 10 ms for us.
- Add `glFinish` before the swap: if the swap then takes ~0, it was waiting for the GPU, not for the display.
- Fragment work of one large final pass stays in the swap; only overlapping it with the next frame's CPU work helps.

## Step 4. Test whether splitting work across threads can pay

The R36S has four cores. A cheap test of the idea: if a reference renderer has an option to run its stages on one
thread, compare both (ours: 40 ms split vs 61 ms on one thread). Without a reference, add up the CPU time of the
parts that could run in parallel (command decoding, state translation, GL submission). The gain is bounded by
`frame time - max(longest new stage, GPU time)`.

## Step 5. Split recording from submission

- One thread decodes the game's commands and records draws into segments. It makes no GL calls.
- One thread owns the GL context and replays segments. Hand over segments while the frame is still being built.
- Everything the recorder needs from GL (object names, program readiness) comes from pools or flags, not calls.
- Resource uploads and deletions travel inside the segment, in order.
- Make it a runtime switch, off by default, until the picture and the determinism check match.

## Step 6. Reduce work

Measure the upper bound with a throw-away wrong-picture build first.
- Draw calls: log what changed between consecutive draws. If many differ only in a uniform block, merge them by
  packing matrices or by transforming small draws on the CPU.
- Culling per draw (bounds of the vertices), not only per merged batch.
- Geometry that repeats stays resident on the GPU, keyed by source and write generation.
- Uniforms: upload only the rows the program reads.
- Fragment shaders specialised per state; cache program binaries and build them before play.
- EFB or render-target copies: keep them on the GPU, merge passes, avoid clears that become separate passes.

## Step 7. Validate every change

1. Determinism: same replay, identical player position or state hash after N frames.
2. Picture: screenshot of the fixed scene against the reference build.
3. Performance: same-day alternating A/B runs against a build made with the same compiler options. Never compare a
   profile-guided build with a plain one.
4. Log before and after. A change with no measured gain is reverted, and the log says so.

## Mistakes already made (do not repeat)

- Calling a target a hardware limit from one renderer's numbers.
- Using Mali job counts as a proxy for draw calls: jobs matched while draw calls differed by 2x.
- Concluding from one synthetic or replayed GL stream that overlap is impossible.
- Comparing screenshots of cutscenes or menus instead of gameplay, or runs with different effects settings, without
  saying so.
