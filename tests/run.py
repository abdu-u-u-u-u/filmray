"""Does everything still work? python3 tests/run.py        (needs numpy and Pillow; Blender is tried if it is there)

Draws small pictures of a few scenes and compares them with those in tests/expected. --keep makes the new ones the expected ones: only after looking at them."""
import math, os, shutil, subprocess, sys, time
from pathlib import Path
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]; sys.path.insert(0, str(ROOT)); os.chdir(ROOT)
from filmray import *
OUT, WANT, KEEP = Path("out/tests"), Path("tests/expected"), "--keep" in sys.argv
shutil.rmtree(OUT, ignore_errors=True); bad = []

def check(name, good, more=""):
    print(("ok      " if good else "WRONG   ") + name + (f"   {more}" if more else "")); bad.extend([] if good else [name])
def run(*words): return subprocess.run([str(ROOT / "filmray"), *map(str, words)], capture_output=True, text=True)
def look(name, scene, frame, size, *more):
    t = time.time(); r = run(scene, OUT / name, frame, "--size", size, "--png", *more); file = OUT / name / f"{frame:05d}.png"
    if r.returncode or not file.exists(): return check(name, False, (r.stderr or r.stdout).strip()[-300:])
    if KEEP: WANT.mkdir(exist_ok=True); shutil.copy(file, WANT / f"{name}.png")
    if not (WANT / f"{name}.png").exists(): return check(name, False, "there is no expected picture yet: --keep")
    a, b = (np.asarray(Image.open(f).convert("RGB")).astype(float) for f in (file, WANT / f"{name}.png"))
    if a.shape != b.shape: return check(name, False, f"{a.shape} instead of {b.shape}")
    d = np.abs(a - b).max(2); check(name, d.mean() < 1.2 and (d > 32).mean() < .004, f"{d.mean():.2f} of 255 apart on average, {100 * (d > 32).mean():.2f}% of the dots differ; {time.time() - t:.1f} s")

# ---- the examples

for name, frame, size in (("hello", 20, "270x480"), ("room", 20, "300x300")):
    r = subprocess.run([sys.executable, f"examples/{name}.py", str(frame), "--again"], capture_output=True, text=True)
    if r.returncode: check(name, False, r.stderr[-300:]); continue
    look(name, f"out/{name}/scene", frame, size)

# ---- one of everything: a picture with holes, a flag that bends, copies, something that comes and goes, a lamp that moves, two shots with their own look

film = Film(OUT / "pieces", size=(480, 480), frames=20, look="plain", sky="day"); t = film.time
y, x = np.mgrid[:128, :128]; hole = np.hypot(x % 32 - 16, y % 32 - 16) > 11; leaf = np.dstack([np.full((128, 128), 60), 90 + x // 2, np.full((128, 128), 50), np.where(hole, 255, 0)]).astype("u1")
Image.fromarray(leaf).save(OUT / "leaf.png")
film.mesh("ground", *box((30, 30, .2)), material=film.material("ground", "#a89a86", rough=.9)); film.thing("ground", at=place((0, 0, -.1)))
film.mesh("fence", [[-1, 0, 0], [1, 0, 0], [1, 0, 2], [-1, 0, 2]], [[0, 1, 2], [0, 2, 3]], uv=[[0, 0], [2, 0], [2, 2], [0, 2]], material=film.material("leaf", "#ffffff", picture=OUT / "leaf.png")); film.thing("fence", at=place((-1.3, .6, 0), turn((0, 0, 1), 24)))
u, v = np.meshgrid(np.linspace(0, 1.6, 30), np.linspace(0, 1, 20), indexing="ij"); wave = lambda s: np.stack([u, .16 * u * np.sin(5 * u - 9 * s), 1.3 + v - .1 * u * u], -1).reshape(-1, 3)
film.mesh("flag", wave(0), grid(30, 20), material=film.material("flag", "#c2453a", rough=.8), sharp=None); film.thing("flag", at=place((.35, .2, 0)), bends=np.array([wave(s) for s in t]))
film.mesh("pole", *tube([[0, 0, z] for z in np.linspace(0, 2.4, 6)], .035), material=film.material("steel", "#d5d8dc", metal=1, rough=.25)); film.thing("pole", at=place((.33, .2, 0)))
film.mesh("stone", *rock(.2, 2, 3), material=film.material("stone", "#7f8794", rough=.9))
for i in range(12): film.thing("stone", at=place((1.7 * math.cos(i * .53), 1.7 * math.sin(i * .53), .1), turn((0, 0, 1), i * 40)))
film.mesh("glass", *ball(.35, 4), material=film.material("pane", "#dfe8f2", rough=.1, solid=.4)); film.thing("glass", at=place((-.2, -1.1, .35)), frames=(5, 14))
film.mesh("top", *lathe([(0, 0), (.3, .32), (.05, .4), (.04, .55), (0, .56)], 40), materials=None, material=film.material("top", "#e0b040", rough=.3)); film.thing("top", at=place(np.stack([.9 + 0 * t, -1.0 + 0 * t, 0 * t], 1), turn((0, 0, 1), t * 2400) @ turn((0, 1, 0), 12)))
film.lamp(np.stack([1.6 - 3 * t, -1.6 + 0 * t, 1.2 + 0 * t], 1), "#ffb060", watts=60, radius=.08)
film.camera(np.stack([.4 + .5 * t, -5.6 + 0 * t, 1.9 + 0 * t], 1), (0, 0, .9), fov=36); film.shot(10, look="painted", sky="dusk", lamps=[]); film.save()
for f in (4, 8, 9, 10, 17): look(f"pieces {f}", film.scene, f, "480x480")
look("pieces 8 still", film.scene, 8, "480x480", "--still")

balls = Film(OUT / "moving", size=(300, 300), frames=4, look="plain", sky="studio"); t = balls.time      # nothing stands still, and nothing moves together
for i, c in enumerate(("#c03030", "#30a040", "#3050c0")): balls.mesh(c, *ball(.4, 4), material=balls.material(c, c)); balls.thing(c, at=place(np.stack([(i - 1) * 1.0 + (i + 1) * .5 * t, 0 * t, 0 * t], 1)))
balls.camera((0, -5, 0), (0, 0, 0), fov=36); balls.save(); look("only moving things", balls.scene, 1, "300x300")
a = np.asarray(Image.open(OUT / "only moving things" / "00001.png").convert("RGB")).astype(int)
check("each of them has its own colour", all(a[150, x].argmax() == c for x, c in ((60, 0), (152, 1), (246, 2))), str([a[150, x].tolist() for x in (60, 152, 246)]))

hard = Film(OUT / "hard", size=(271, 483), frames=6, look="painted", sky="dusk"); t = hard.time      # an odd size, more lamps than are remembered, glass, mirrors, one flag that bends a little and one that whips
hard.mesh("floor", *box((9, 9, .2)), material=hard.material("floor", "#8a7a66", rough=.15)); hard.thing("floor", at=place((0, 0, -.1)))
hard.mesh("steel", *ball(.5, 4), material=hard.material("steel", "#e0e0e6", metal=1, rough=.05)); hard.thing("steel", at=place(np.stack([np.sin(t * 9), 0 * t, .5 + 0 * t], 1)))
hard.mesh("pane", *box((1, .05, 1.4)), material=hard.material("pane", "#c0e0f0", rough=.05, solid=.35)); hard.thing("pane", at=place((.2, -1.1, .75), turn((0, 0, 1), 20)), frames=(1, 4))
u, v = np.meshgrid(np.linspace(0, 1.4, 24), np.linspace(0, 1, 16), indexing="ij")
for name, fast, x in (("slow", .4, -1.6), ("quick", 60, .6)):
    wave = lambda s: np.stack([u, .25 * u * np.sin(4 * u - fast * s), .9 + v], -1).reshape(-1, 3)
    hard.mesh(name, wave(0), grid(24, 16), material=hard.material(name, "#c2453a", rough=.7), sharp=None); hard.thing(name, at=place((x, .9, 0)), bends=np.array([wave(s) for s in t]))
for i in range(10): hard.lamp((2 * math.cos(i), 2 * math.sin(i), 1.5 + .1 * i), ["#ffb060", "#60a0ff", "#ffffff"][i % 3], watts=14, radius=.02 + .05 * i)
hard.camera(np.stack([.5 * t, -5 + 0 * t, 1.6 + 0 * t], 1), (0, 0, .7), fov=40); hard.save()
look("ten lamps", hard.scene, 3, "271x483")
for name, more in (("one thread draws the same", ["3", "--threads", "1"]), ("and so does a frame after others", ["1-3"])):
    run(hard.scene, OUT / name, *more, "--png"); a, b = (np.asarray(Image.open(OUT / f / "00003.png").convert("RGB")).astype(int) for f in ("ten lamps", name)); check(name, (a == b).all(), f"{(a != b).mean() * 100:.3f}% is different")

dim = Film(OUT / "dim", size=(360, 360), frames=1, look={"like": "plain", "grain": 0}, sky={"color": "#141b30"}, sun={"strength": 0})      # a dark ceiling that gets all its light from one small, very bright ball: no squares
dim.mesh("ceiling", *box((6, 6, .1)), material=dim.material("dark", "#6d7688", rough=.8)); dim.thing("ceiling", at=place((0, 0, 1.6))); dim.mesh("ball", *ball(.14, 4), material=dim.material("white", "#ffffff", rough=.8)); dim.thing("ball", at=place((0, 0, .95)))
dim.lamp((0, 0, 1.5), "#ffffff", watts=400, radius=.03, aim=(0, 0, -1), angle=50); dim.camera((0, -4.2, .1), (0, .4, 1.6), fov=36); dim.save(); run(dim.scene, OUT / "no squares", 0, "--png")
q = np.asarray(Image.open(OUT / "no squares/00000.png").convert("L")).astype(float)[:352, :352].reshape(44, 8, 44, 8).mean((1, 3)); q = np.quantile(np.abs(q[1:-1, 1:-1] - (q[1:-1, :-2] + q[1:-1, 2:] + q[:-2, 1:-1] + q[2:, 1:-1]) / 4), .9)
check("no squares near a small bright thing", q < 2, f"patches differ from those around them by {q:.1f} of 255")

wide = Film(OUT / "wide", size=(360, 360), frames=1, look={"like": "plain", "grain": 0}, sky={"color": "#141b30"}, sun={"from": (-.5, -1, .62), "color": "#ffd9b0", "strength": 3, "wide": 5})      # a very wide shadow on a wall and in a mirror: no coarse dots
wide.mesh("wall", *box((8, .1, 4)), material=wide.material("chalk", "#c9c4ba", rough=.9)); wide.thing("wall", at=place((0, 2, 2))); wide.mesh("lake", *box((8, 8, .1)), material=wide.material("mirror", "#c8d0d8", metal=1, rough=.02)); wide.thing("lake", at=place((0, 0, -.05)))
wide.mesh("roof", *box((12, .2, 2)), material=wide.material("roof", "#806050")); wide.thing("roof", at=place((0, -7, 6.6))); wide.camera((0, -5, 1.1), (0, 2, .55), fov=34); wide.save(); run(wide.scene, OUT / "no dots", 0, "--png")
a = np.asarray(Image.open(OUT / "no dots/00000.png").convert("L")).astype(float); a = np.abs(a[2:-2, 2:-2] - sum(a[i:356 + i, j:356 + j] for i in range(5) for j in range(5)) / 25)
for name, part in (("on a wall", a[60:200]), ("in a mirror", a[230:340])): check(f"no coarse dots in a wide shadow {name}", np.quantile(part, .98) < 4, f"dots differ from those around them by {np.quantile(part, .98):.1f} of 255")

# ---- running it

a = OUT / "running"; r = run(film.scene, a, "0-5", "--size", "96x96", "--part", "1/2"); r2 = run(film.scene, a, "0-5", "--size", "96x96", "--part", "2/2")
check("two computers share a film", sorted(p.name for p in a.iterdir()) == [f"{i:05d}.jpg" for i in range(6)])
r = run(film.scene, a, "0-5", "--size", "96x96"); check("a second run draws nothing again", "6 were there already" in r.stdout and "pictures," not in r.stdout)
r = run(film.scene, a, "all", "--size", "96x96", "--for", "0"); check("it stops when the time is up", "time is up" in r.stdout and r.returncode == 0)
if shutil.which("ffmpeg"): run(film.scene, a, "--size", "96x96"); check("the pictures become a film", join(a, OUT / "film.mp4").stat().st_size > 5000)

# ---- mistakes in a scene get a message that helps

def broken(name, change, says):
    s = OUT / "broken"; shutil.rmtree(s, ignore_errors=True); shutil.copytree(film.scene, s); f = json.loads((s / "film.json").read_text()); change(f, s)
    if (s / "film.json").exists(): (s / "film.json").write_text(json.dumps(f) if isinstance(f, dict) and f else "{")
    r = run(s, OUT / "never", 0, "--size", "96x96"); check(f"it explains: {name}", r.returncode == 1 and says in r.stderr, "" if says in r.stderr else (r.stderr or r.stdout).strip()[-200:])
broken("an array of the wrong length", lambda f, s: f.update(frames=21), "bytes, but the scene needs")
broken("a mesh that isn't there", lambda f, s: f["things"][0].update(mesh="nothing"), 'asks for the mesh "nothing"')
broken("a file that isn't there", lambda f, s: (s / "camera.f32").unlink(), "cannot read")
broken("a look that isn't there", lambda f, s: f.update(look="nothing"), "there is no")
broken("text that isn't JSON", lambda f, s: f.clear(), "film.json, line 1")
broken("a triangle without points", lambda f, s: np.array([0, 1, 999999], "<u4").tofile(s / "ground.triangles.u32"), "asks for number 999999")

# ---- Blender

blender = os.environ.get("BLENDER") or shutil.which("blender")
if blender:
    b = OUT / "blender"; b.mkdir(); go = lambda *w: subprocess.run([blender, "-b", *map(str, w)], capture_output=True, text=True)
    go("--factory-startup", "-P", "tests/make_blend.py", "--", b / "test.blend"); r = go(b / "test.blend", "-P", "blender/export.py", "--", b / "scene")
    if (b / "scene/film.json").exists(): look("blender 13", b / "scene", 13, "480x480"); look("blender 3", b / "scene", 3, "480x480")
    else: check("blender", False, (r.stdout + r.stderr)[-400:])
else: print("        Blender isn't here (set BLENDER to its path): the exporter wasn't tried")

print(f"\n{len(bad)} wrong: {', '.join(bad)}" if bad else "\nall fine"); sys.exit(bool(bad))
