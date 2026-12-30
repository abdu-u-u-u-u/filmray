# filmray: the CPU-only 3D film renderer

**Draws 3D films on an ordinary processor. No graphics card needed.**

<img src="docs/lighthouse.webp" width="330" align="right" alt="A small sailing boat passes a lighthouse at dusk">

Each picture of this film (1080 x 1920) took 0.9 seconds on four processor cores, and all 120 of them less than two minutes. There is no model file behind it:
the scene is [a page of Python](examples/lighthouse.py).

- **Any scene.** From Blender, from a model file (.glb, .fbx, .obj, .usd and others), from a few lines of Python, or from any program that can write
  [a simple folder](FORMAT.md).
- **Clean pictures.** Motion blur, soft shadows, mirrors, light that bounces off walls, see-through things, lamps, skies. There is hardly any noise, so there is no denoiser that could smear things.
- **Painted or plain.** A look is [a small text file](looks/painted.json) that you can change.
- **Small.** About 2,800 lines of C++ that are meant to be read. Intel's Embree finds what the rays hit; everything else is here.
- **The method too:** [How to make 3D films fast](METHOD.md), useful with any renderer.
- **Made for people and for AI agents**, whichever you use: [AGENTS.md](AGENTS.md) tells them how to work with it.

<br clear="right">

## Start

```bash
sudo apt install g++ libembree-dev ffmpeg python3-numpy      # Ubuntu, Debian, or Windows with WSL. On a Mac: brew install embree ffmpeg numpy
./build.sh
python3 examples/hello.py                                    # two seconds of film: out/hello/film.mp4
```

**Your Blender scene:**

```bash
blender -b my.blend -P blender/export.py -- out/my/scene     # writes down where everything is
./filmray out/my/scene out/my/pictures 45                    # one picture, to look at
./filmray out/my/scene out/my/pictures                       # all of them. Stop it when you like: it goes on where it was
python3 -c "import filmray; filmray.join('out/my/pictures', 'my.mp4', 30)"
```

**Any model file, on a turntable:** `blender -b -P blender/export.py -- out/chair/scene --model chair.glb`

**Your own scene in Python:**

```python
from filmray import *
film = Film("out/ball", seconds=2, sky="dusk")
film.mesh("floor", *box((400, 400, .2)), material=film.material("clay", "#b98f78", rough=.8))
film.mesh("ball", *ball(.5), material=film.material("copper", "#d98550", metal=1, rough=.18))
film.thing("floor", at=place((0, 0, -.1)))
film.thing("ball", at=place(np.stack([film.time - 1, 0 * film.time, 0 * film.time + .5], 1)))      # a metre a second
film.camera((2.3, -5.6, 1.35), (0, 0, .8), fov=40)
film.draw(); film.join()
```

`./filmray --help` lists what else there is: other sizes, fewer or more rays, several computers for one film.

## How fast is it?

Measured on a rented computer with four cores (Intel Xeon, 2.1 GHz) and no graphics card, in December 2026. A newer desktop with more cores is several times as fast.

| Scene | Size | Time for a picture |
| --- | --- | --- |
| A model on a turntable | 1080 x 1080 | 0.2 s |
| `examples/hello.py`: a metal ball rolls past a box | 1080 x 1920 | 0.25 s |
| `examples/room.py`: a room with one lamp | 1080 x 1080 | 0.3 s |
| `examples/forest.py`: 4,000 trees, 21 million triangles | 1080 x 1080 | 0.8 s |
| `examples/lighthouse.py`: moving water full of mirrors, the hard case | 1080 x 1920 | 0.9 s |

That is in a film, one picture after the other; the very first one takes a little longer. None of them needed more than 1 GB of memory.

The same Blender scene, 960 x 960, on those four cores: filmray (left) drew it in 0.32 s, and Cycles, Blender's own renderer (right), in 12.7 s with 16 samples and its denoiser.
With 48 samples and no denoiser Cycles took 17.5 s.

![The same scene twice](docs/compare.jpg)

Cycles is the more exact of the two, and it can do much more. If you have a good graphics card, use it: Blender's own renderers are quick there. filmray is for all the computers that
have none, and for films where a few hundred good pictures count more than one perfect one.

**Why it is fast,** in one sentence: it sends one ray into every dot, sees where neighbours differ, and spends the other rays only there. [The rest of the story](METHOD.md#2-why-this-renderer-is-quick).

| ![A metal ball rolls past a box](docs/hello.jpg) | ![A room with one lamp](docs/room.jpg) | ![A forest](docs/forest.jpg) | ![A model on a turntable](docs/turntable.jpg) |
| --- | --- | --- | --- |

## What it can't do

- Glass doesn't bend light: things are only see-through.
- No lens blur, no smoke or fog that light passes through, no hair.
- Light bounces once. After that there is an estimate, so a room lit only through a small window comes out too dark.
- From Blender's materials it takes colour (with a picture), metal, roughness, glow and see-through. Other nodes have to be baked into a picture first. The exporter says
  what it couldn't bring along.
- One sun. Every lamp costs time, because every place has to ask whether it sees it.
- A bending thing needs the same points in every frame, so no fluid simulations that change their mesh.
- No window and no buttons: it is a command.

## Does it work here?

`python3 tests/run.py` draws a few small pictures and compares them with the expected ones (it needs `pip install pillow`, and tries Blender if it finds it).
It gives the same pictures with GCC and Clang, and on processors with AVX-512, AVX2 or only SSE2. GitHub runs these tests on Linux and on a Mac (Apple's own chips) after every change. The Blender exporter was only tried on Linux.

## Licence

[MIT](LICENSE): use it for anything, also to earn money. It uses [Embree](https://www.embree.org) (Apache 2.0) and holds copies of
[stb_image and stb_image_write](https://github.com/nothings/stb) (public domain).

The method stands on the work of others: the GGX model for polished surfaces (Walter and others, 2007) with Karis's short formula for it (2013), Hanika's cure for jagged shadows
on round things (2021), Szekely's energy distance for the spots on a lamp, and Sobol's numbers (1967). Several projects on GitHub showed how to be quicker still:
[they are listed here](METHOD.md#where-the-ideas-come-from).
