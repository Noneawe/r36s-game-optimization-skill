#!/usr/bin/env python3
"""counters-per-frame.py FPS CSV [CSV2 FPS2]: Mali counters per frame from mali_counters output."""
import csv
import sys


def per_frame(path, fps):
    rows = list(csv.DictReader(open(path)))
    seconds = (float(rows[-1]["t_ms"]) - float(rows[0]["t_ms"])) / 1000
    return {k: sum(float(r[k]) for r in rows[1:] if r[k] != "NA") / seconds / fps
            for k in rows[0] if k != "t_ms"}


if len(sys.argv) not in (3, 5):
    sys.exit(__doc__)
a = per_frame(sys.argv[2], float(sys.argv[1]))
b = per_frame(sys.argv[3], float(sys.argv[4])) if len(sys.argv) == 5 else None
for name, value in a.items():
    print(f"{name:32}{value:16.1f}" + (f"{b[name]:16.1f}" if b else ""))
