#!/bin/bash
# thread-cpu.sh PID [SECONDS]: CPU use per thread, as a share of one core.
P=$1; S=${2:-5}
A=$(mktemp); B=$(mktemp); trap 'rm -f "$A" "$B"' EXIT
snap() { for d in /proc/$P/task/*; do sed 's/^\([0-9]*\) (\(.*\)) /\1 \2|/' $d/stat | awk -F'|' '{split($1,h," "); split($2,f," "); n=$1; sub(/^[0-9]+ /,"",n); gsub(/ /,"_",n); print h[1], n, f[12]+f[13]}'; done; }
snap > "$A"; sleep $S; snap > "$B"
join <(sort "$A") <(sort "$B") | awk -v s=$S -v hz=$(getconf CLK_TCK) '{d=($5-$3)/hz/s*100; if (d>1) printf "%s %-18s %5.1f%%\n",$1,$2,d}'
