# r36s-game-optimization

A [Claude Code](https://claude.com/claude-code) skill for porting and optimizing 3D games on the **R36S / RK3326** handheld (4x Cortex-A35, Mali-G31 MP2, libmali GLES, ArkOS).

It distills about 40 on-device experiments from a native port of a GameCube game (GX to GLES, no emulation) into:

- a **feasibility check** (draw-call and GPU budgets, when to propose 20 FPS instead of chasing 30),
- a **measurement method** for a device with no `perf` and a stripped GPU driver (sampling profiler, PMU and Mali counters, GL-frame replay variants),
- a ranked list of **what worked** and **what did not**, with numbers,
- a diagnostic checklist and decision rules.

## Install

Copy the skill folder into your Claude Code skills directory:

```sh
git clone https://github.com/<your-user>/r36s-game-optimization-skill
cp -r r36s-game-optimization-skill/r36s-game-optimization ~/.claude/skills/
```

Claude Code loads it in the next session and uses it when you ask about profiling, frame budgets or GLES tuning on the R36S.

## Scope and caveats

Numbers were measured on one device: RK3326 at 1296 MHz, GPU 520 MHz, DDR 666 MHz, libmali r13p0, ArkOS. Other firmware or clocks will shift them. The skill describes methods and measured facts; it contains no game data or code from any game.

## License

MIT, see `LICENSE`.
