# Read-only frame counter: polls the VOP plane buffer address and counts changes (page flips).
import os, re, sys, time, glob
secs = int(sys.argv[1]); pid = sys.argv[2]
def threads():
    r = {}
    for p in glob.glob('/proc/%s/task/*/stat' % pid):
        s = open(p).read(); n = s[s.index('(')+1:s.rindex(')')]; f = s[s.rindex(')')+2:].split()
        r[p] = (n, int(f[11]) + int(f[12]))
    return r
def temp(): return int(open('/sys/class/thermal/thermal_zone0/temp').read()) / 1000
rx = re.compile(r'buf\[0\]: addr: (0x[0-9a-f]+)')
last = None; flips = []; n = 0; samples = 0
t0 = start = time.monotonic(); a = threads()
while time.monotonic() - start < secs:
    m = rx.search(open('/sys/kernel/debug/dri/0/summary').read()); samples += 1
    if m and m.group(1) != last:
        if last is not None: n += 1
        last = m.group(1)
    now = time.monotonic()
    if now - t0 >= 5:
        flips.append(n / (now - t0)); n = 0; t0 = now
    time.sleep(0.003)
el = time.monotonic() - start; b = threads()
print('fps per 5 s window:', ' '.join('%.1f' % f for f in flips))
print('sample interval ms %.1f, temp C %.1f' % (1000 * el / samples, temp()))
hz = os.sysconf('SC_CLK_TCK')
use = sorted(((b[k][1] - a[k][1]) / hz / el * 100, b[k][0]) for k in b if k in a)[::-1]
print('thread CPU %:', ', '.join('%s %.0f' % (nm, u) for u, nm in use[:6]))
