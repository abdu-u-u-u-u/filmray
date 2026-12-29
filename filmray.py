"""Writes scenes for filmray and draws them. Needs Python 3 and numpy, nothing else.

    from filmray import *
    film = Film("out/hello", seconds=3)
    film.mesh("floor", *box((8, 8, .2)), material=film.material("clay", "#c9a78a"))
    film.thing("floor", at=place((0, 0, -.1)))
    film.camera((4, -6, 2.5), (0, 0, .6), fov=35)
    film.draw()

Metres, z is up. "For every frame" means: one more dimension in front, as long as the film.
"""
import json, math, os, shutil, subprocess, sys
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent


# ---- where things are: matrices of three rows and four columns

def unit(v):
    v = np.asarray(v, float)
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-20)

def turn(axis, degrees):
    """The 3 x 3 matrix that turns things around an axis. With an array of degrees: one for every frame."""
    a = np.radians(np.asarray(degrees, float)); x, y, z = np.moveaxis(np.broadcast_to(unit(axis), a.shape + (3,)), -1, 0)
    c, s = np.cos(a), np.sin(a); k = 1 - c
    return np.stack([np.stack([c + x * x * k, x * y * k - z * s, x * z * k + y * s], -1),
                     np.stack([y * x * k + z * s, c + y * y * k, y * z * k - x * s], -1),
                     np.stack([z * x * k - y * s, z * y * k + x * s, c + z * z * k], -1)], -2)

def place(at=(0, 0, 0), turned=None, size=1):
    """A place in the world: where, how it is turned (3 x 3), how large (a number, or three). Each can be given for every frame."""
    at = np.asarray(at, float); r = np.eye(3) if turned is None else np.asarray(turned, float); size = np.asarray(size, float)
    size = size[..., None] * np.ones(3) if size.ndim == 0 or size.shape[-1] != 3 else size
    n = np.broadcast_shapes(at.shape[:-1], r.shape[:-2], size.shape[:-1])
    return np.concatenate([np.broadcast_to(r * size[..., None, :], n + (3, 3)), np.broadcast_to(at, n + (3,))[..., None]], -1)

def looking(at, to, up=(0, 0, 1)):
    """Where a camera (or a spot) stands when it looks from one place to another."""
    at, to = np.broadcast_arrays(np.asarray(at, float), np.asarray(to, float))
    back = unit(at - to); right = unit(np.cross(np.broadcast_to(np.asarray(up, float), back.shape), back))
    return np.stack([right, np.cross(back, right), back, at], -1)

def ease(x):
    """0 to 1 with a soft start and a soft end."""
    x = np.clip(x, 0, 1); return x * x * (3 - 2 * x)


# ---- shapes: each gives points and triangles

def grid(across, along):
    """The triangles of a net of points, across x along of them."""
    i = np.arange((across - 1) * along).reshape(across - 1, along)[:, :-1].ravel()
    return np.stack([i, i + along, i + along + 1, i, i + along + 1, i + 1], -1).reshape(-1, 3)

def box(size=(1, 1, 1), round=0.0):
    """A box around the middle. round: how round its edges are."""
    x, y, z = (np.asarray(size, float) / 2)
    if round <= 0:
        p = np.array([[a, b, c] for a in (-x, x) for b in (-y, y) for c in (-z, z)])
        return p, np.array([[0, 1, 3], [0, 3, 2], [4, 6, 7], [4, 7, 5], [0, 4, 5], [0, 5, 1], [2, 3, 7], [2, 7, 6], [0, 2, 6], [0, 6, 4], [1, 5, 7], [1, 7, 3]])
    p, t = ball(1, 4); inner = np.maximum(np.array([x, y, z]) - round, 0)
    s = np.sign(np.where(np.abs(p) < 1e-9, 1e-9, p)); steps = p * round + s * inner
    return steps, t

def ball(radius=1.0, fine=5):
    """A ball of nearly equal triangles. fine: 4 is 5,120 triangles, 5 is 20,480; one more is four times as many."""
    g = (1 + 5 ** .5) / 2
    p = unit(np.array([[-1, g, 0], [1, g, 0], [-1, -g, 0], [1, -g, 0], [0, -1, g], [0, 1, g], [0, -1, -g], [0, 1, -g], [g, 0, -1], [g, 0, 1], [-g, 0, -1], [-g, 0, 1]]))
    t = np.array([[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8], [3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1]])
    for _ in range(fine):
        e = np.sort(np.concatenate([t[:, [0, 1]], t[:, [1, 2]], t[:, [2, 0]]]), 1)
        u, back = np.unique(e, axis=0, return_inverse=True); m = back.reshape(3, -1) + len(p)
        p = np.concatenate([p, unit(p[u[:, 0]] + p[u[:, 1]])]); a, b, c = t.T
        t = np.concatenate([np.stack([a, m[0], m[2]], 1), np.stack([b, m[1], m[0]], 1), np.stack([c, m[2], m[1]], 1), np.stack(list(m), 1)])
    return p * radius, t

def lathe(profile, sides=64):
    """Turns a line of (radius, height) around the z axis: a cup, a tower, a wheel."""
    r, h = np.asarray(profile, float).T; a = np.arange(sides) * 2 * math.pi / sides
    p = np.stack([np.outer(np.cos(a), r), np.outer(np.sin(a), r), np.broadcast_to(h, (sides, len(h)))], -1).reshape(-1, 3)
    n = len(h); i = np.arange(sides)[:, None] * n + np.arange(n - 1); j = (np.arange(sides)[:, None] + 1) % sides * n + np.arange(n - 1)
    t = np.concatenate([np.stack([i, j, j + 1], -1).reshape(-1, 3), np.stack([i, j + 1, i + 1], -1).reshape(-1, 3)])
    a, b, c = p[t].transpose(1, 0, 2)
    return p, t[np.linalg.norm(np.cross(b - a, c - a), axis=1) > 1e-12]

def tube(path, radius=.05, sides=12):
    """A pipe or a rope along a line of points. radius: a number, or one for every point."""
    path = np.asarray(path, float); d = unit(np.gradient(path, axis=0)); side = unit(np.cross(d, np.where(np.abs(d[:, 2:]) < .9, [[0, 0, 1.]], [[1., 0, 0]])))
    for i in range(1, len(path)): side[i] = unit(side[i - 1] - d[i] * (side[i - 1] @ d[i]))      # the sides follow the line without twisting
    up = np.cross(d, side); a = np.arange(sides) * 2 * math.pi / sides; r = np.broadcast_to(np.asarray(radius, float), len(path))[:, None, None]
    p = (path[:, None] + r * (side[:, None] * np.cos(a)[:, None] + up[:, None] * np.sin(a)[:, None])).reshape(-1, 3)
    i = np.arange(len(path) - 1)[:, None] * sides + np.arange(sides); j = np.arange(len(path) - 1)[:, None] * sides + (np.arange(sides) + 1) % sides
    return p, np.concatenate([np.stack([i, i + sides, j + sides], -1).reshape(-1, 3), np.stack([i, j + sides, j], -1).reshape(-1, 3)])

def noise(p, seed=0):
    """Smooth noise from -1 to 1 at every point."""
    p = np.asarray(p, float); i = np.floor(p).astype(np.int64); f = p - i; f = f * f * f * (f * (f * 6 - 15) + 10); sum_ = 0
    for c in range(8):
        o = np.array([c & 1, c >> 1 & 1, c >> 2]); q = i + o
        h = (q[..., 0] * 374761393 + q[..., 1] * 668265263 + q[..., 2] * 1440662683 + seed * 2246822519) & 0xffffffff
        h = ((h ^ h >> 13) * 1274126177) & 0xffffffff; h = (h ^ h >> 16) & 0xffff
        sum_ = sum_ + h / 65535 * np.prod(np.where(o, f, 1 - f), -1)
    return sum_ * 2 - 1

def rock(radius=1.0, seed=0, fine=5, rough=.35):
    """A rock: a ball pushed in and out by noise, with a few flat faces."""
    p, t = ball(1, fine); r = np.random.default_rng(seed); d = np.ones(len(p))
    for _ in range(14): n = unit(r.normal(size=3)); d = np.minimum(d, r.uniform(.72, 1.0) / np.maximum(p @ n, 1e-3))
    for k in range(6): d = d + noise(p * (1.7 * 2 ** k) + 31, seed + k) * rough * .5 ** (k + 1) * .8
    return p * d[:, None] * radius, t

def merge(*shapes):
    """Several shapes as one."""
    p, t, n = [], [], 0
    for a, b in shapes: p.append(a); t.append(b + n); n += len(a)
    return np.concatenate(p), np.concatenate(t)

def moved(shape, at=(0, 0, 0), turned=None, size=1):
    m = place(at, turned, size); return shape[0] @ m[:, :3].T + m[:, 3], shape[1]

def edges(points, triangles, degrees=35):
    """Which way every point faces, with sharp edges where triangles meet at more than so many degrees. Points on such an edge are doubled.
    Gives points, triangles, normals, and the old number of every new point."""
    p, t = np.asarray(points, float), np.asarray(triangles); f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); u = unit(f)
    v = t.ravel(); face = np.repeat(np.arange(len(t)), 3); order = np.argsort(v, kind="stable"); v_, face_ = v[order], face[order]
    many = np.bincount(v, minlength=len(p)); start = np.concatenate([[0], np.cumsum(many)[:-1]]); n = many[v_]
    i = np.repeat(np.arange(len(v_)), n); j = start[v_[i]] + np.arange(len(i)) - np.repeat(np.cumsum(n) - n, n)
    near = np.einsum("ij,ij->i", u[face_[i]], u[face_[j]]) > math.cos(math.radians(degrees))
    sum_ = np.stack([np.bincount(i[near], f[face_[j[near]], k], len(v_)) for k in range(3)], 1); sum_ = unit(sum_)
    key = np.concatenate([v_[:, None], np.round(sum_ * 512).astype(np.int64)], 1); _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
    new = np.empty(len(v_), np.int64); new[order] = back.ravel()
    return p[v_[first]], new.reshape(-1, 3), sum_[first], v_[first]


# ---- the film

class Film:
    """A folder with film.json and raw arrays. FORMAT.md says what is in it."""

    def __init__(self, folder, size=(1080, 1920), fps=30, seconds=None, frames=None, look="painted", sky="day", sun=None, shutter=.5):
        self.folder = Path(folder); self.scene = self.folder / "scene"; self.frames = frames or max(1, round((seconds or 1 / fps) * fps)); self.fps = fps
        self.film = dict(filmray=1, size=list(size), fps=fps, frames=self.frames, shutter=shutter, look=look, sky=sky, lamps=[], shots=[], materials=[], meshes=[], things=[])
        if sun: self.film["sun"] = sun
        shutil.rmtree(self.scene, ignore_errors=True); self.scene.mkdir(parents=True)
        self.time = np.arange(self.frames) / fps      # the seconds at which the frames are

    def _array(self, name, values, kind="f32"):
        a = np.ascontiguousarray(values, dict(f32="<f4", u32="<u4", u16="<u2", i16="<i2")[kind])
        if kind == "f32" and not np.isfinite(a).all(): raise ValueError(f"{name} has values that are not numbers")
        a.tofile(self.scene / f"{name}.{kind}"); return f"{name}.{kind}"

    def material(self, name, color="#cccccc", metal=0, rough=.5, glow=None, picture=None, solid=1):
        """color: "#rrggbb" or three amounts of light. glow: light it gives off itself. picture: a file that lies on it. Gives its name."""
        m = dict(name=name, color=light(color), metal=metal, rough=rough, solid=solid)
        if glow is not None: m["glow"] = light(glow)
        if picture: shutil.copy(picture, self.scene / Path(picture).name); m["picture"] = Path(picture).name
        self.film["materials"].append(m); return name

    def _number(self, material):
        for i, m in enumerate(self.film["materials"]):
            if m["name"] == material: return i
        raise ValueError(f"there is no material {material!r}")

    def mesh(self, name, points, triangles, normals=None, uv=None, colors=None, material=None, materials=None, sharp=35):
        """A shape. sharp: edges of more than so many degrees stay sharp (None: everything is round). material: one for all; materials: one for every triangle."""
        points, triangles = np.asarray(points, float), np.asarray(triangles)
        if normals is None and sharp is not None:
            points, triangles, normals, old = edges(points, triangles, sharp); uv = None if uv is None else np.asarray(uv)[old]; colors = None if colors is None else np.asarray(colors)[old]
        m = dict(name=name, points=self._array(name + ".points", points), triangles=self._array(name + ".triangles", triangles, "u32"))
        for key, v in (("normals", normals), ("uv", uv), ("colors", colors)):
            if v is not None: m[key] = self._array(f"{name}.{key}", v)
        if materials is not None: m["materials"] = self._array(name + ".materials", [self._number(k) for k in materials], "u16")
        else: m["material"] = self._number(material) if material else 0
        self.film["meshes"].append(m); return name

    def thing(self, mesh, name=None, at=None, bends=None, bend_normals=None, shadow=True, camera=True, mirror=True, frames=None):
        """Something in the scene. at: place(...), once or for every frame. bends: all its points for every frame (then its mesh needs sharp=None)."""
        t = dict(name=name or f"{mesh} {len(self.film['things'])}", mesh=mesh); file = f"thing{len(self.film['things'])}"
        if at is not None:
            at = np.asarray(at, float)
            if at.ndim == 3 and len(at) == self.frames: t["moves"] = self._array(file + ".moves", at)
            elif at.shape == (3, 4): t["at"] = at.ravel().tolist()
            else: raise ValueError(f"{t['name']}: a place is 3 x 4 numbers, or {self.frames} times that")
        if bends is not None: t["bends"] = self._array(file + ".bends", bends)
        if bend_normals is not None: t["bend_normals"] = self._array(file + ".bend_normals", np.clip(np.round(np.asarray(bend_normals) * 32767), -32767, 32767), "i16")
        for key, v in (("shadow", shadow), ("camera", camera), ("mirror", mirror)):
            if not v: t[key] = False
        if frames: t["frames"] = list(frames)
        self.film["things"].append(t); return t["name"]

    def camera(self, at, to=None, fov=40, up=(0, 0, 1)):
        """Where it stands and what it looks at (or place matrices, without to), once or for every frame. fov: degrees from the bottom of the picture to its top."""
        m = looking(at, to, up) if to is not None else np.asarray(at, float)
        m = np.broadcast_to(m, (self.frames, 3, 4)).reshape(self.frames, 12); f = np.broadcast_to(np.asarray(fov, float), self.frames)
        self.film["camera"] = self._array("camera", np.concatenate([m, f[:, None]], 1))

    def lamp(self, at, color="#ffffff", watts=100, radius=.05, aim=None, angle=45, flat=False):
        """A lamp. at: once or for every frame. aim: which way a spotlight shines, angle: how wide. flat: a panel or a window that shines to one side."""
        at = np.asarray(at, float); l = dict(color=light(color), watts=watts, radius=radius, at=(at if at.ndim == 1 else at[0]).tolist())
        if aim is not None: l["aim"] = [float(v) for v in aim]; l["angle"] = 180 if flat else angle
        if flat: l["flat"] = True
        if at.ndim == 2 or np.ndim(watts):
            w = np.broadcast_to(np.asarray(watts, float), self.frames)[:, None] * np.array(light(color)); l["watts"] = float(np.max(watts))
            l["moves"] = self._array(f"lamp{len(self.film['lamps'])}", np.concatenate([np.broadcast_to(at, (self.frames, 3)), w], 1))
        self.film["lamps"].append(l)

    def shot(self, start, **own):
        """A new shot begins at this frame: nothing is blurred across the cut. own: look, sky, sun or lamps, if they are different from here on."""
        self.film["shots"].append({"from": int(start), **own})

    def save(self):
        (self.scene / "film.json").write_text(json.dumps(self.film, indent=1)); return self.folder

    def draw(self, *frames, pictures=None, **options):
        """Draws it: draw(), draw(12), draw("0-89:10", size="540x960"). Then join() makes the film."""
        self.save(); return draw(self.scene, pictures or self.folder / "pictures", *frames, **options)

    def join(self, file=None, sound=None): return join(self.folder / "pictures", file or self.folder / "film.mp4", self.fps, sound)


def light(color):
    if not isinstance(color, str): return [float(v) for v in color]
    c = np.array([int(color[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return [round(float(v), 5) for v in np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)]

def draw(scene, pictures, *frames, **options):
    program = HERE / ("filmray.exe" if os.name == "nt" else "filmray")
    if not program.exists(): sys.exit(f"{program} isn't there yet: run build.sh first")
    words = [str(program), str(scene), str(pictures), *map(str, frames)]
    for k, v in options.items():
        if v is True: words.append("--" + k.replace("_", "-"))
        elif v not in (None, False): words += ["--" + k.replace("_", "-"), str(v)]
    subprocess.run(words, check=True); return Path(pictures)

def join(pictures, file, fps=30, sound=None):
    """Makes an MP4 out of the pictures. Needs ffmpeg."""
    files = sorted(Path(pictures).glob("[0-9]*.jpg")) or sorted(Path(pictures).glob("[0-9]*.png")); numbers = [int(f.stem) for f in files]
    gaps = sorted(set(range(numbers[0], numbers[-1] + 1)) - set(numbers)) if files else []
    if not files or gaps: sys.exit(f"pictures are missing in {pictures}: " + (", ".join(map(str, gaps[:10])) or "all of them"))
    more = ["-i", str(sound), "-c:a", "aac", "-b:a", "192k", "-shortest"] if sound else []
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-framerate", str(fps), "-start_number", str(numbers[0]), "-i", str(Path(pictures) / ("%05d" + files[0].suffix)), *more,
                    "-c:v", "libx264", "-crf", "17", "-preset", "medium", "-pix_fmt", "yuv420p", "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-movflags", "+faststart", str(file)], check=True)
    return Path(file)
