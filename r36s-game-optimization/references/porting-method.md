# Porting method for a new game

Each phase has an exit gate. Do not start the next phase until the gate is met; if it cannot be met, tell the user
what was measured and let them decide. Optimization work (phase 5) is detailed in `optimization-process.md`.

## Phase 0. Reconnaissance (no code)

- Sources: decompilation, existing PC port or engine reimplementation, renderer API, licence, completeness, how
  missing parts are filled. Record URL, commit and licence.
- Other ports of this game or engine on similar handhelds. They are your later performance reference.
- Data: which files the user must supply, how to verify them (checksum), what must never be committed.
- **Gate:** a recommended code base, approved by the user.

## Phase 1. Probe the device

- GL version, extensions, limits, driver revision, glibc, SDL2 and video backend, clocks, free space.
- Micro-costs: bare draw, program switch, texture bind, uniform upload.
- **Gate:** the renderer's required features exist, or each missing one has a named fallback.

## Phase 2. Reference build on the PC

- Build and play with the user's data.
- Add a benchmark mode: recorded input, fixed clock, per-frame CSV (wall, logic, renderer, swap), screenshots at
  fixed frames, player position or state hash per frame.
- Pick three scenes: the heaviest, a typical one, an indoor one.
- **Gate:** playable, and repeated runs differ by less than 3%.

## Phase 3. CPU alone on the device

- Cross-compile against the device sysroot. Do not use `-ffast-math` while determinism matters.
- Run with a null renderer: all game logic, no GL.
- **Gate:** median logic time at most ~55% of the frame budget (18 ms of 33 ms) in the heaviest scene. If not,
  optimize the CPU before any graphics work.

## Phase 4. First picture

- Make it correct first. Count draw calls and GL calls per frame from the first day.
- Plan three CPU stages early (game, command translation, GL submission): splitting them later is an architecture
  change.
- No shader compilation during play: record the variants, build them before play, cache program binaries.
- **Gate:** the three scenes look right on the device, and the determinism check passes.

## Phase 5. Optimize

Follow `optimization-process.md`.

## Phase 6. Ship

- Launcher in the Ports menu: governors to `performance`, restored on exit.
- Extraction script that checks the user's image before using it.
- Test from the menu, not only over SSH: boot, memory card or save creation, controls, exit. A test that warps
  straight into a level never exercises the menus or the save path.
- **Gate:** start from the menu, play, save, reload, exit without hanging the system.

## Rules for every phase

- A number without a device measurement is a hypothesis.
- Every performance hack sits behind a runtime switch and has a decision-log entry.
- Ask the user before changing the code base, graphics API or architecture, or deleting anything on the device.
