#!/usr/bin/env python3
# usage: bar-holes.py <output> ; needs grim, wlr-randr, pillow. prints config.h rows
import re, subprocess, sys, tempfile
from PIL import Image

out = sys.argv[1]
info = subprocess.run(['wlr-randr'], capture_output=True, text=True, check=True).stdout
blk = re.search(rf'^{re.escape(out)} .*?(?=^\S|\Z)', info, re.M | re.S).group(0)
pw, ph = map(int, re.search(r'(\d+)x(\d+) px, [\d.]+ Hz \([^)]*current', blk).groups())
ox, oy = map(int, re.search(r'Position: (-?\d+),(-?\d+)', blk).groups())
sc = round(float(re.search(r'Scale: ([\d.]+)', blk).group(1)))
W, H = pw // sc, 60

with tempfile.NamedTemporaryFile(suffix='.png') as f:
    subprocess.run(['grim', '-s', str(sc), '-g', f'{ox},{oy} {W}x{H}', f.name], check=True)
    im = Image.open(f.name).convert('RGB')
px, (IW, IH) = im.load(), im.size

# a pill is a rectangle whose four edges are one solid colour; wallpaper never closes one
runs = {}
for y in range(IH):
    x = 0
    while x < IW:
        c, s = px[x, y], x
        while x < IW and px[x, y] == c: x += 1
        if x - s >= 20 * sc: runs.setdefault((s, x, c), []).append(y)
pills = []
for (s, e, c), ys in runs.items():
    y0 = ys[0]
    for y1 in reversed(ys):
        if y1 - y0 >= 20 * sc and all(px[s, y] == c and px[e - 1, y] == c for y in range(y0, y1)):
            pills.append((s // sc, -(-e // sc), y0 // sc, -(-y1 // sc)))
            break
pills.sort()
merged = []
for s, e, t, b in pills:
    if merged and s <= merged[-1][1]:
        m = merged[-1]; merged[-1] = (m[0], max(m[1], e), min(m[2], t), max(m[3], b))
    else: merged.append((s, e, t, b))

bar_h = max(b for *_, b in merged) + 1
holes, p = [], 0
for s, e, *_ in merged:
    if s > p: holes.append((p, s))
    p = e
if W > p: holes.append((p, W))
print(f'// {out}: pills {[(s, e) for s, e, *_ in merged]}')
print(f'{{ "{out}", {bar_h}, {{ ' + ', '.join(f'{{{a}, {b}}}' for a, b in holes) + ' } },')
