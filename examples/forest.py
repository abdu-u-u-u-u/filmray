"""A forest: four trees, used four thousand times, 21 million triangles in all. Run: python3 examples/forest.py"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from filmray import *

film = Film("out/forest", size=(1080, 1080), seconds=4, look="painted", sky={"like": "day", "clouds": .4})
t, r = film.time, np.random.default_rng(3)

g = np.linspace(-150, 150, 160); X, Y = np.meshgrid(g, g, indexing="ij"); hill = lambda x, y: 5 * noise(np.stack([x / 38, y / 38, 0 * x], -1)) + 1.2 * noise(np.stack([x / 9, y / 9, 0 * x + 4], -1))
film.mesh("ground", np.stack([X, Y, hill(X, Y)], -1).reshape(-1, 3), grid(160, 160), material=film.material("grass", "#7f9a4a", rough=.95), sharp=None); film.thing("ground")
film.material("bark", "#6b4a35", rough=.9); film.material("leaf", "#4f7d3a", rough=.9)
for k in range(4):
    crown = [moved(rock(1, seed=k * 9 + i, fine=3, rough=.5), at=(r.normal(0, .5), r.normal(0, .5), 3.4 + i * .8), size=1.5 - i * .3) for i in range(4)]; trunk = lathe([(.28, 0), (.2, .8), (.16, 3.4)], 14)
    p, tri = merge(trunk, *crown); film.mesh(f"tree{k}", p, tri, materials=["bark"] * len(trunk[1]) + ["leaf"] * (len(tri) - len(trunk[1])), sharp=50)

xy = r.uniform(-140, 140, (4000, 2)); z = hill(xy[:, 0], xy[:, 1])
for i, (x, y) in enumerate(xy):
    if np.hypot(x, y + 60) > 9: film.thing(f"tree{i % 4}", at=place((x, y, z[i] - .1), turn((0, 0, 1), r.uniform(0, 360)), r.uniform(.8, 1.7)))

film.camera(np.stack([0 * t, -66 + 3 * t, 0 * t + 9 + hill(np.array(0.), np.array(-60.))], 1), (0, 20, 1), fov=50)

if __name__ == "__main__":
    film.draw(*sys.argv[1:], time=True)
    if len(sys.argv) == 1: print(film.join())
