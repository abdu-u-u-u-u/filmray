"""A small boat comes home at dusk. Everything in it is made here, out of numbers: no model files, no pictures.

    python3 examples/lighthouse.py               the whole film (4 seconds, 120 pictures) and an MP4
    python3 examples/lighthouse.py 60            one picture
    python3 examples/lighthouse.py --quick       a quick look: a quarter of the dots, every second frame
"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from filmray import *

film = Film("out/lighthouse", seconds=4, look="painted", sky="dusk", sun={"from": [-0.82, -0.30, 0.20], "color": "#ffb878", "strength": 4.6, "wide": 1.6})
t = film.time
r = np.random.default_rng(4)

# ---- the sea: many waves on top of each other, each with its own length, height and way

WAVES = 48
length = np.geomspace(.42, 30, WAVES); k = 2 * np.pi / length; speed = np.sqrt(9.81 * k)
height = .0082 * length ** .95 * r.uniform(.6, 1.2, WAVES); way = np.radians(200 + r.normal(0, 42, WAVES)); start = r.uniform(0, 6.28, WAVES)

def sea(x, y, time, spacing=0.0):
    """Height of the water and its slope at places x, y. Waves shorter than the net is wide are left out."""
    h = sx = sy = 0
    for i in range(WAVES):
        a = height[i] * np.clip(length[i] / np.maximum(spacing * 2.5, 1e-6) - 1, 0, 1); p = k[i] * (np.cos(way[i]) * x + np.sin(way[i]) * y) - speed[i] * time + start[i]
        h = h + a * np.sin(p); c = a * k[i] * np.cos(p); sx = sx + c * np.cos(way[i]); sy = sy + c * np.sin(way[i])
    return h, sx, sy

eye = np.array([0, -30.0]); far = np.concatenate([np.geomspace(2.2, 60, 300), np.geomspace(62, 3000, 60)]); wide = np.linspace(-.40, .40, 200)      # a fan: fine near the camera, coarse far away
X = eye[0] + far[:, None] * np.sin(wide); Y = eye[1] + far[:, None] * np.cos(wide); gap = np.maximum(far * (wide[1] - wide[0]), np.gradient(far))[:, None]
points, facing = [], []
for s in t:
    h, sx, sy = sea(X, Y, s, gap); points.append(np.stack([X, Y, h], -1).reshape(-1, 3)); facing.append(unit(np.stack([-sx, -sy, np.ones_like(h)], -1)).reshape(-1, 3))
film.material("water", "#1f5566", rough=.10)
film.mesh("sea", points[0], grid(len(far), len(wide)), material="water", sharp=None)
film.thing("sea", bends=np.array(points), bend_normals=np.array(facing))

# ---- rocks: five of them, used many times

film.material("rock", "#ffffff", rough=.9)
for i in range(5):
    p, tri = rock(1, seed=i + 3, fine=5, rough=.42); up = np.clip(p[:, 2] * .8 + noise(p * 3, i) * .5 + .3, 0, 1)[:, None]
    film.mesh(f"rock{i}", p, tri, colors=light("#4a3b45") + (np.array(light("#c08a68")) - light("#4a3b45")) * up, material="rock", sharp=28)
def stone(i, at, size, spin): film.thing(f"rock{i}", at=place(at, turn((0, 0, 1), spin), size))
for i, (x, y, z, size) in enumerate([(9, 34, -1, (9, 8, 5.2)), (3.5, 31, -1.6, (5.5, 5, 4)), (15, 31, -1.5, (6.5, 6, 4.6)), (20, 38, -1, (8, 7, 4.8)), (9, 40, -.5, (12, 7, 5.4)), (-1.5, 33, -1.4, (3.2, 3, 2.6)), (12, 26.5, -1.4, (3.4, 3, 2.6)),
                                         (6.5, 26, -1.2, (2.4, 2.1, 1.9)), (24, 32, -1.2, (4, 3.5, 3)), (-4.6, -22.6, -.8, (1.9, 1.7, 1.5)), (-3.2, -21.4, -.9, (1.2, 1.1, 1.3)), (-6.4, -20.5, -.9, (2.4, 1.8, 2.0)), (-16, 52, -2, (6, 5, 4)), (-27, 70, -2, (9, 7, 5))]):
    stone(i % 5, (x, y, z), size, i * 77)

# ---- the lighthouse

film.material("white", "#efe4d6", rough=.7); film.material("red", "#b8402f", rough=.6); film.material("iron", "#2b2a35", metal=.6, rough=.45); film.material("lit", "#ffdf9a", glow="#ffcf73")
film.film["materials"][-1]["glow"] = [v * 5 for v in light("#ffc25e")]
LH = np.array([10.5, 35.5, 3.6])
heights = np.linspace(0, 15, 61); p, tri = lathe([(2.9 - 1.15 * (h / 15) ** .8, h) for h in heights], 72)
middle = p[tri].mean(1)[:, 2]; film.mesh("tower", p, tri, materials=["red" if int(h // 3) % 2 else "white" for h in middle]); film.thing("tower", at=place(LH))
film.mesh("gallery", *lathe([(0, 15), (2.7, 15), (2.7, 15.35), (0, 15.35)], 72), material="iron"); film.thing("gallery", at=place(LH))
a = np.linspace(0, 2 * np.pi, 49); ring = [tube(np.stack([2.55 * np.cos(a), 2.55 * np.sin(a), 0 * a + h], 1), .045, 8) for h in (15.8, 16.3)]
posts = [tube([[2.55 * math.cos(b), 2.55 * math.sin(b), h] for h in (15.3, 15.8, 16.3)], .04, 6) for b in a[:-1:3]]
film.mesh("rail", *merge(*ring, *posts), material="iron"); film.thing("rail", at=place(LH))
film.mesh("light", *lathe([(0, 15.4), (1.05, 15.4), (1.05, 17.5), (0, 17.5)], 48), material="lit"); film.thing("light", at=place(LH), shadow=False)
film.mesh("bars", *merge(*[tube([[1.15 * math.cos(b), 1.15 * math.sin(b), h] for h in (15.3, 16.5, 17.6)], .06, 6) for b in a[:-1:6]]), material="iron"); film.thing("bars", at=place(LH), shadow=False)
film.mesh("roof", *lathe([(1.55, 17.5), (1.5, 17.75), (.95, 18.5), (.25, 19.0), (.12, 19.3), (.2, 19.5), (.12, 19.7), (0, 19.75)], 48), material="red"); film.thing("roof", at=place(LH))
film.lamp(LH + [0, 0, 16.5], "#ffbe66", watts=5200, radius=.6)
for i, (h, b) in enumerate([(3.4, -1.9), (8.2, -1.5), (12.4, -1.8)]):
    d = np.array([math.cos(b), math.sin(b), 0]); film.mesh(f"window{i}", *box((.5, .22, .95), .05), material="lit" if i == 0 else "iron"); film.thing(f"window{i}", at=place(LH + d * (2.9 - 1.15 * (h / 15) ** .8) + [0, 0, h], turn((0, 0, 1), math.degrees(b) + 90)))

# ---- the keeper's house

HOUSE = place((17.4, 34.4, 3.9), turn((0, 0, 1), -14))
film.mesh("house", *box((5.4, 3.6, 2.7)), material="white"); film.thing("house", at=HOUSE)
gable = np.array([[-3, -2.1, 0], [3, -2.1, 0], [3, 2.1, 0], [-3, 2.1, 0], [-3, 0, 1.75], [3, 0, 1.75]]); film.mesh("gable", gable, [[0, 1, 5], [0, 5, 4], [2, 3, 4], [2, 4, 5], [1, 2, 5], [3, 0, 4], [0, 2, 1], [0, 3, 2]], material="red")
film.thing("gable", at=HOUSE @ np.vstack([place((0, 0, 1.35)), [0, 0, 0, 1]]))
for i, x in enumerate((-1.5, 1.4)): film.mesh(f"pane{i}", *box((.9, .1, .95)), material="lit"); film.thing(f"pane{i}", at=HOUSE @ np.vstack([place((x, -1.82, .15)), [0, 0, 0, 1]]))

# ---- the boat

film.material("hull", "#2f6f86", rough=.45); film.material("wood", "#a4683c", rough=.6); film.material("sail", "#f6dfbd", rough=.9)
s = np.linspace(0, 1, 26); half = 1.02 * (1 - np.clip((s - .5) / .5, 0, 1) ** 2.3) * (.72 + .28 * np.clip(s / .35, 0, 1)); half[-1] = .015; keel = -.62 * (1 - .75 * s ** 4); rail = .52 + .42 * s ** 2.2; q = np.linspace(-1, 1, 21)
shape = np.stack([np.broadcast_to((-3 + 6 * s)[:, None] + .35 * s[:, None] ** 3 * np.abs(q) ** 2, (26, 21)), half[:, None] * np.sign(q) * np.abs(q) ** .62, keel[:, None] + (rail - keel)[:, None] * np.abs(q) ** 2.4], -1).reshape(-1, 3)
deck = np.stack([np.stack([-3 + 6 * s, y * half * .93, rail - .16], -1) for y in (-1, 1)], 1).reshape(-1, 3)
stern = shape[:21]; back = np.stack([np.zeros(19, int), np.arange(1, 20), np.arange(2, 21)], -1)
film.mesh("hull", *merge((shape, grid(26, 21)), (stern, back)), material="hull", sharp=50); film.mesh("deck", deck, grid(26, 2), material="wood")
film.mesh("mast", *merge(tube([[.5, 0, z] for z in np.linspace(.2, 6.6, 12)], np.linspace(.075, .04, 12)), tube([[.5 - x, .1 * x / 2.9, 1.25 + .05 * x] for x in np.linspace(0, 3.1, 8)], .05), *[tube(shape.reshape(26, 21, 3)[:, e] + [0, 0, .03], .055, 8) for e in (0, 20)]), material="wood")
u, v = np.meshgrid(np.linspace(0, 1, 24), np.linspace(0, 1, 24), indexing="ij"); belly = .55 * np.sin(np.pi * v) * np.sin(np.pi * np.clip(u * .9 + .08, 0, 1)) * (1 - u) ** .4
main = np.stack([.42 - 2.85 * v * (1 - u) ** .92, belly + .1 * v, 1.4 + 5.0 * u + .1 * v], -1).reshape(-1, 3); jib = np.stack([.72 + 2.35 * (1 - u) * (1 - v) + .05, belly * .7 + .05, 1.05 + 4.5 * u + .1 * v], -1).reshape(-1, 3)
film.mesh("sails", *merge((main, grid(24, 24)), (jib, grid(24, 24))), material="sail", sharp=60)
film.mesh("lantern", *ball(.13, 3), material="lit")
bx = 7.6 - 1.55 * t; by = 3.5 + .22 * t; course = 172 + 3 * np.sin(t * .5); d = np.radians(course); front = np.stack([np.cos(d), np.sin(d)], 1); left = np.stack([-np.sin(d), np.cos(d)], 1)
at = lambda along, across: sea(bx + front[:, 0] * along + left[:, 0] * across, by + front[:, 1] * along + left[:, 1] * across, t, .8)[0]
bow, tail, port, star = at(2.2, 0), at(-2.2, 0), at(0, .8), at(0, -.8)
lift = (bow + tail + port + star) / 4; tilt = np.degrees(np.arctan2(tail - bow, 4.4)); roll = np.degrees(np.arctan2(port - star, 1.6)) * .7 + 9
boat = place(np.stack([bx, by, lift + .12], 1), turn((0, 0, 1), course) @ turn((0, 1, 0), tilt) @ turn((1, 0, 0), roll))
for part in ("hull", "deck", "mast", "sails"): film.thing(part, at=boat)
hung = np.array([-2.75, .0, 1.55, 1.0]); lamp = boat @ hung; film.thing("lantern", at=place(lamp), shadow=False); film.lamp(lamp, "#ffb057", watts=95, radius=.12)
film.mesh("pole", *tube([[-2.75, 0, z] for z in (.3, .9, 1.5)], .03), material="wood"); film.thing("pole", at=boat)

# ---- gulls: wings that beat, the outer half a little later than the inner one

film.material("gull", "#f7f1ea", rough=.8)
s = np.linspace(-1, 1, 25); out_ = np.abs(s); chord = .30 * (1 - out_ ** 2.4) + .025; front_ = .13 - .20 * np.clip(out_ - .4, 0, 1) ** 1.3
flat = np.stack([np.stack([front_ - chord * q, .78 * s, .035 * np.sin(np.pi * q) * (1 - out_)], -1) for q in np.linspace(0, 1, 7)], 1).reshape(-1, 3)
body = moved(lathe([(0, -.30), (.03, -.27), (.075, -.10), (.085, .05), (.06, .18), (.05, .25), (.028, .31), (0, .34)], 20), turned=turn((0, 1, 0), 90)); body = (body[0] * [1, 1, .9] - [0, 0, .02], body[1])
bird = merge((flat, grid(25, 7)), body); film.mesh("gull", *bird, material="gull", sharp=None)
for i in range(7):
    phase = t * (6.2 + .35 * i) + i * 1.9; inner = .16 + .50 * np.sin(phase); outer = -.20 + .62 * np.sin(phase - .9); o = np.repeat(out_, 7)
    shape_ = np.broadcast_to(bird[0], (film.frames,) + bird[0].shape).copy(); shape_[:, :len(o), 2] += .78 * (inner[:, None] * np.minimum(o, .45) + outer[:, None] * np.maximum(o - .45, 0))
    go = np.array([-2.6 - .15 * i, -1.1 + .12 * i, .10 * math.sin(i)]); begin = np.array([[5.0, 9, 9.3], [7.6, 12, 11.2], [1.6, 13, 12.0], [10.2, 17, 12.6], [4.2, 19, 14.6], [-.8, 21, 11.3], [13.0, 22, 15.5]][i])
    film.thing("gull", at=place(begin + go * t[:, None] - np.stack([0 * t, 0 * t, .05 * np.sin(phase)], 1), turn((0, 0, 1), math.degrees(math.atan2(go[1], go[0]))) @ turn((1, 0, 0), 16 * math.sin(i * 1.3) - 8)), bends=shape_)

# ---- the camera: low over the water, slowly forward

go = ease(t / 4) * .6 + t / 4 * .4
film.camera(np.stack([1.2 - 1.6 * go, -30 + 3.0 * go, 2.6 + .35 * np.sin(t * .8) * .3 + .3 * go], 1), np.stack([3.6 - .6 * go, 0 * t + 20, 7.0 + .3 * go], 1), fov=46)

if __name__ == "__main__":
    words = sys.argv[1:]
    if "--quick" in words: film.draw(f"0-{film.frames - 1}:2", pictures=film.folder / "quick", size="540x960", time=True)
    else:
        film.draw(*words, time=True)
        if not words: print(film.join())
