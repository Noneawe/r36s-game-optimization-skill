# Scripts

Copy to the device and run there.

- `perf-session.sh COMMAND...`: fixed clocks, EmulationStation stopped, restored on exit.
- `thread-cpu.sh PID SECONDS`: CPU use per thread.
- `mali_counters.cpp`: samples Mali hardware counters. Build it for aarch64 against
  [libGPUCounters](https://github.com/ARM-software/libGPUCounters) (MIT) and run as root beside the game:
  `mali_counters 50 10 > counters.csv`. Counter reference:
  <https://arm-software.github.io/libGPUCounters/mali-g31_counter_reference.html>.
- `counters-per-frame.py FPS counters.csv`: per-frame values. GPU milliseconds = `MaliGPUActiveCy` / GPU clock.
