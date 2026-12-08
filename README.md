# r36s-game-optimization

A [Claude Code](https://claude.com/claude-code) skill for porting and optimizing 3D games on the **R36S / RK3326** handheld (4x Cortex-A35, Mali-G31 MP2, libmali GLES, ArkOS).

It distills on-device experiments from four native ports (a GameCube game via GX to GLES, a D3D9 shooter via a GLES layer, and two rally games) into:

- a **feasibility check** (GPU busy share, CPU stage budgets, and why not to call a target impossible from one renderer),
- a **measurement method** for a device with no `perf` and a stripped GPU driver (sampling profiler, PMU and Mali counters, GL-frame replay variants),
- a ranked list of **what worked** and **what did not**, with numbers,
- a diagnostic checklist and decision rules.

## Install

With npx (needs Node 16.7+; no npm publish required, it runs straight from GitHub):

```sh
npx github:Noneawe/r36s-game-optimization-skill            # into ~/.claude/skills
npx github:Noneawe/r36s-game-optimization-skill --project  # into ./.claude/skills
npx github:Noneawe/r36s-game-optimization-skill --force    # overwrite an existing copy
npx github:Noneawe/r36s-game-optimization-skill --uninstall
```

Or manually:

```sh
git clone https://github.com/Noneawe/r36s-game-optimization-skill
cp -r r36s-game-optimization-skill/r36s-game-optimization ~/.claude/skills/
```

Claude Code loads it in the next session and uses it when you ask about profiling, bottlenecks, frame budgets or GLES tuning on the R36S.

## What is inside

- `r36s-game-optimization/SKILL.md`: feasibility check, measurement method, debugging and bottleneck playbook (with a symptom-to-cause table), what worked and what did not.
- `r36s-game-optimization/references/optimization-process.md`: the step-by-step process for a new game, with decision points;
- `r36s-game-optimization/scripts/`: fixed-clock session wrapper, per-thread CPU, Mali counter sampler and per-frame summary;
- `r36s-game-optimization/references/case-studies.md`: measured evidence from four ports on the device: Super Mario Sunshine, Call of Duty 4, Colin McRae Rally 2 and Rally Championship, with the techniques that flipped between games.

## Scope and caveats

Numbers were measured on one device class: RK3326 at 1296 MHz, GPU 520 MHz, DDR 666 MHz, libmali r13p0, ArkOS. Other firmware or clocks will shift them. The skill describes methods and measured facts; it contains no game data or code from any game.

## License

MIT, see `LICENSE`.
