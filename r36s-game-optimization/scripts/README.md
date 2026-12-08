# Scripts

Copy to the device and run there.

- `perf-session.sh COMMAND...`: fixed clocks, EmulationStation stopped, restored on exit.
- `thread-cpu.sh PID SECONDS`: CPU use per thread.
- `fliprate.py SECONDS PID`: frame rate and per-thread CPU of any running game, without changing it. Counts changes
  of the Rockchip VOP scan-out buffer in debugfs; run as root with `python3 -I`. Used once on ArkOS and not yet
  cross-checked against an in-game counter.
- `mali_counters.cpp`: samples Mali hardware counters. Build it for aarch64 against
  [libGPUCounters](https://github.com/ARM-software/libGPUCounters) (MIT) and run as root beside the game:
  `mali_counters 50 10 > counters.csv`. Counter reference:
  <https://arm-software.github.io/libGPUCounters/mali-g31_counter_reference.html>.
- `counters-per-frame.py FPS counters.csv`: per-frame values. GPU milliseconds = `MaliGPUActiveCy` / GPU clock.
