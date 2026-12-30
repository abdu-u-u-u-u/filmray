"""Where the sixteen spots on a lamp come from (SPOTS and TURN in src/painter.h). Needs numpy and scipy, and about a minute:  python3 tools/spots.py

A ray that looks for a lamp goes to one of 16 spots on it. Past a straight edge, from any side, the right share of them should be seen. The mean of (seen - right)^2 over all straight edges is, but for a
factor, the energy distance (Szekely) between the spots and an even disc, and that has a simple slope. How far out the spots lie is fixed: evenly, up to the rim, or soft shadows come out too narrow.
Only their directions are looked for, so that all sixteen are good, and also the first eight and the first four."""
import math
import numpy as np
from scipy.optimize import minimize

ORDER = np.array([0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5])      # as in src/painter.h
OUT = np.sqrt((np.array([int(f"{s:04b}"[::-1], 2) for s in range(16)]) + .5) / 16)      # evenly far out, and evenly in every group of four

# how far a point of the disc is from all its other points, in the mean: as a polynomial of its distance from the middle, squared
g = (np.arange(200) + .5) / 100 - 1; x, y = np.meshgrid(g, g); disc = np.stack([x[x * x + y * y < 1], y[x * x + y * y < 1]], 1); r = np.linspace(0, 1.05, 60)
far = np.polyfit(r ** 2, [np.hypot(disc[:, 0] - a, disc[:, 1]).mean() for a in r], 6); slope = np.polyder(far); itself = np.polyval(far, (disc ** 2).sum(1)).mean()

def energy(p):
    """The energy distance between some spots and the disc, and its slope for each spot."""
    n = len(p); r2 = (p ** 2).sum(1); d = p[:, None] - p[None]; l = np.sqrt((d ** 2).sum(2) + 1e-12); np.fill_diagonal(l, 0); one = np.where(l > 0, 1 / np.maximum(l, 1e-9), 0)
    return 2 * np.polyval(far, r2).mean() - l.sum() / n ** 2 - itself, 2 / n * np.polyval(slope, r2)[:, None] * 2 * p - 2 / n ** 2 * (d * one[:, :, None]).sum(1)

def all_groups(way):
    p = np.stack([OUT * np.cos(way), OUT * np.sin(way)], 1); e, s = energy(p); s = s * 1.0
    for size, weight in ((8, .30), (4, .12)):
        for k in range(0, 16, size): a, b = energy(p[k:k + size]); e += weight * a * size / 16; s[k:k + size] += weight * b * size / 16
    return e, OUT * (-np.sin(way) * s[:, 0] + np.cos(way) * s[:, 1])

def turned(p, a): return np.stack([p[:, 0] * np.cos(a) - p[:, 1] * np.sin(a), p[:, 0] * np.sin(a) + p[:, 1] * np.cos(a)], 1)

def error(p):
    """How wrong the share is that is seen past a straight edge: usual, and at worst."""
    a = np.linspace(0, 2 * math.pi, 64, endpoint=False); t = np.linspace(-1, 1, 81); right = (np.arccos(t) - t * np.sqrt(1 - t * t)) / math.pi
    e = ((p @ np.stack([np.cos(a), np.sin(a)]))[:, :, None] > t).mean(0) - right; return "usually %.3f wrong, at worst %.3f" % (np.sqrt((e ** 2).mean()), np.abs(e).max())

random = np.random.default_rng(2)
best = min((minimize(all_groups, random.random(16) * 2 * math.pi, jac=True, method="L-BFGS-B") for _ in range(400)), key=lambda m: m.fun).x; SPOTS = np.stack([OUT * np.cos(best), OUT * np.sin(best)], 1)

# every dot of a block turns its spots another way: which way, so that the first spots of all sixteen dots are good together, and those of four blocks as well?
def together(turn): b = [turned(SPOTS[ORDER], 2 * math.pi * (turn / 16 + k / 64)) for k in range(4)]; return energy(b[0])[0] + .5 * energy(np.concatenate(b))[0]
TURN, least = None, 1e9
for _ in range(4):
    turn = random.permutation(16); e = together(turn)
    for _ in range(3000):
        i, j = random.integers(0, 16, 2); other = turn.copy(); other[i], other[j] = other[j], other[i]; f = together(other)
        if f < e: turn, e = other, f
    if e < least: TURN, least = turn, e

print("SPOTS = {" + ", ".join("{%.4ff, %.4ff}" % tuple(p) for p in SPOTS) + "}"); print("TURN = {" + ", ".join(map(str, TURN)) + "}")
print("16 spots:", error(SPOTS)); print("the first spots of a block:", error(turned(SPOTS[ORDER], 2 * math.pi * TURN / 16)))
print("of four blocks:", error(np.concatenate([turned(SPOTS[ORDER], 2 * math.pi * (TURN / 16 + k * 11 / 128)) for k in range(4)]))); print("all spots of all dots of a block:", error(np.concatenate([turned(SPOTS, 2 * math.pi * k / 16) for k in range(16)])))
