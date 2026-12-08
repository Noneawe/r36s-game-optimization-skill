#!/bin/bash
# perf-session.sh COMMAND...: run COMMAND on the device (ArkOS, RK3326) with CPU, GPU and memory governors set to
# performance and EmulationStation stopped; restore both on exit.
G=/sys/class/devfreq/ff400000.gpu/governor
D=/sys/class/devfreq/dmc/governor
CPU='/sys/devices/system/cpu/cpu[0-9]*/cpufreq/scaling_governor'
cpu=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor); gpu=$(cat $G); dmc=$(cat $D)
restore() {
  for p in $CPU; do echo "$cpu" | sudo tee $p >/dev/null; done
  echo "$gpu" | sudo tee $G >/dev/null
  echo "$dmc" | sudo tee $D >/dev/null
  sudo systemctl start emulationstation
}
trap restore EXIT
sudo systemctl stop emulationstation
for p in $CPU; do echo performance | sudo tee $p >/dev/null; done
echo performance | sudo tee $G >/dev/null
echo performance | sudo tee $D >/dev/null
sleep 2
"$@"
