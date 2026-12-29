"""A room with one lamp: light bounces off the walls, there is no sky and no sun. Run: python3 examples/room.py"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from filmray import *

film = Film("out/room", size=(1080, 1080), seconds=4, look="plain", sky={"color": [0, 0, 0]}, sun={"strength": 0})
t = film.time

film.material("white", "#e6e0d6", rough=.9); film.material("red", "#b5392c", rough=.9); film.material("green", "#4d8f4a", rough=.9)
film.material("bulb", "#ffffff", glow=[14, 12, 9]); film.material("steel", "#d9d9de", metal=1, rough=.08); film.material("glaze", "#2f62a8", rough=.15)
for name, size, at, colour in (("floor", (3, 3, .1), (0, 0, -.05), "white"), ("ceiling", (3, 3, .1), (0, 0, 2.95), "white"), ("back", (3, .1, 3), (0, 1.5, 1.45), "white"), ("left", (.1, 3, 3), (-1.5, 0, 1.45), "red"), ("right", (.1, 3, 3), (1.5, 0, 1.45), "green")):
    film.mesh(name, *box(size), material=colour); film.thing(name, at=place(at))

film.mesh("lamp", *box((.7, .7, .03)), material="bulb"); film.thing("lamp", at=place((0, 0, 2.87)), shadow=False)
film.lamp((0, 0, 2.8), "#ffe9c9", watts=62, radius=.36, aim=(0, 0, -1), flat=True)

film.mesh("tall", *box((.75, .75, 1.5), round=.02), material="white"); film.thing("tall", at=place((-.55, .5, .75), turn((0, 0, 1), 20)))
film.mesh("ball", *ball(.36), material="steel"); film.thing("ball", at=place(np.stack([.62 + 0 * t, -.25 + 0 * t, .36 + .55 * np.abs(np.sin(t * 2.4)) * np.exp(-t * .25)], 1)))
film.mesh("cup", *lathe([(0, .02), (.17, .02), (.2, .05), (.26, .42), (.235, .42), (.18, .07), (0, .06)], 96), material="glaze"); film.thing("cup", at=place((-.35, -.75, -.02)))

film.camera((0, -6.2, 1.5), (0, 0, 1.42), fov=33)

if __name__ == "__main__":
    film.draw(*sys.argv[1:], time=True)
    if len(sys.argv) == 1: print(film.join())
