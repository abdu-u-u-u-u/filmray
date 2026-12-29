"""The smallest film: a ball rolls past a box. Run: python3 examples/hello.py"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from filmray import *

film = Film("out/hello", seconds=2, sky="dusk")
t = film.time

film.mesh("floor", *box((400, 400, .2)), material=film.material("clay", "#b98f78", rough=.8))
film.mesh("box", *box((1, 1, 1), round=.08), material=film.material("blue", "#3f6fb0", rough=.4))
film.mesh("ball", *ball(.5), material=film.material("copper", "#d98550", metal=1, rough=.18))

film.thing("floor", at=place((0, 0, -.1)))
film.thing("box", at=place((-.9, .8, .5), turn((0, 0, 1), 28)))
x = -2.2 + 2.2 * t
film.thing("ball", at=place(np.stack([x, 0 * x - .6, 0 * x + .5], 1), turn((0, 1, 0), np.degrees(x / .5))))

film.camera(np.stack([2.3 - .3 * t, 0 * t - 5.6, 0 * t + 1.35], 1), (-.25, 0, .95), fov=40)

if __name__ == "__main__":
    film.draw(*sys.argv[1:], time=True)
    if len(sys.argv) == 1: print(film.join())
