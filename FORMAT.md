# The scene folder

filmray reads a folder. Any program can write one: it is a text file, `film.json`, and raw arrays of numbers beside it.
`filmray.py` writes it from Python, `blender/export.py` from Blender.

- **Units:** metres and seconds. **z is up**, the camera looks along its own −z, as in Blender.
- **Arrays:** just the numbers, one after the other, little-endian, without a header (numpy: `a.astype("<f4").tofile("x.f32")`).
  `.f32` holds 32-bit floats, `.u32` and `.u16` whole numbers, `.i16` numbers from −32767 to 32767 that mean −1 to 1.
- **A place** is 12 numbers: three rows of four. A point (x, y, z, 1) times it gives the point in the world. The first three columns say where the
  thing's own x, y and z axes go, the fourth where it stands.
- **Colours** are `"#e8902f"`, as a screen shows them, or `[r, g, b]` as amounts of light, which is what 3D programs use.

A film with one ball:

```json
{
  "size": [1080, 1920], "fps": 30, "frames": 90,
  "look": "painted", "sky": "dusk",
  "camera": "camera.f32",
  "materials": [{"name": "copper", "color": "#d98550", "metal": 1, "rough": 0.2}],
  "meshes": [{"name": "ball", "points": "ball.points.f32", "triangles": "ball.triangles.u32"}],
  "things": [{"mesh": "ball", "moves": "ball.moves.f32"}]
}
```

## film.json

| Name | What it is | If it's missing |
| --- | --- | --- |
| `size` | width and height in dots | 1080 x 1920 |
| `fps`, `frames` | pictures a second, and how many in all | 30, 1 |
| `shutter` | how long the shutter is open, as a part of a frame: it makes the motion blur | 0.5 |
| `camera` | an array with 13 numbers for every frame: its place (12), then degrees from the bottom of the picture to its top | needed |
| `look` | a name (`looks/<name>.json`), or an object. `{"like": "painted", "grain": 0}` changes one thing | `painted` |
| `sky` | a name (`skies/<name>.json`), or an object, as with `look` | `day` |
| `sun` | see below. `{"strength": 0}` switches it off | the sky's own |
| `lamps` | a list, see below | none |
| `materials`, `meshes`, `things` | lists, see below | `things` is needed |
| `shots` | a list of `{"from": 45, ...}`: a new shot begins at that frame, and nothing is blurred across the cut. It can have its own `look`, `sky`, `sun` and `lamps` | one shot |

**A mesh** is a shape:

| Name | What it is |
| --- | --- |
| `name` | things ask for it by this name |
| `points` | `.f32`, 3 numbers a point |
| `triangles` | `.u32`, 3 points a triangle, counted from 0 |
| `normals` | `.f32`, 3 numbers a point: which way it faces. Without them everything is round; for a sharp edge, double its points |
| `uv` | `.f32`, 2 numbers a point: where on the picture it lies, from the bottom left |
| `colors` | `.f32`, 3 amounts of light a point; they multiply the material's colour |
| `material` or `materials` | one number for the whole mesh, or a `.u16` with one for each triangle: its place in the list, from 0 |

**A material** has a `name` and any of: `color`; `metal` (0 or 1); `rough` (0 a mirror, 1 chalk; 0.5 if missing); `glow` (light it gives off, which can be
more than 1); `solid` (1; less lets things shine through); `picture` (a PNG or JPEG for the colour; what is see-through in it is see-through on the thing).

**A thing** is a mesh somewhere in the scene:

| Name | What it is |
| --- | --- |
| `mesh` | which one. Many things can share a mesh |
| `at` | its place, if it stands still |
| `moves` | `.f32`, a place for every frame |
| `bends` | `.f32`, all its points for every frame, for cloth, water or a character. In its own frame of reference: `at` or `moves` come on top |
| `bend_normals` | `.i16`, 3 numbers a point for every frame. Without them everything is round |
| `frames` | `[first, last]`: it only exists in these |
| `camera`, `shadow`, `mirror` | `false`: not seen by the camera, throws no shadow, not in mirrors |

**The sun:** `from` (the way to it, `[x, y, z]`), `color`, `strength` (as Blender's: 3 to 5 is daylight), `wide` (degrees, 0.53 for the real one; more makes
shadows softer), `shows` (`false`: not in the picture itself), `moves` (`.f32`, 6 numbers a frame: the way to it, then its light).

**A lamp:** `at`, `color`, `watts` (as Blender's), `radius` (larger makes shadows softer), `aim` and `angle` and `soft` (a spotlight: which way, how wide in degrees,
how much of its edge is soft), `flat` (`true`: a panel or a window that shines to the side it aims at), `moves` (`.f32`, 6 numbers a frame: where, then watts for red,
green and blue). A lamp can't be seen: add a thing that glows, with `"shadow": false`.

**A sky:** `bands` (a list of `[degrees above the horizon, colour]`, from −90 to 90), or `color`, or `picture` (a picture all the way round, `.hdr`, `.jpg` or
`.png`, turned by `turn` degrees); `strength`; `halo` (glow around the sun); `clouds` (0 to 1), `cloud_size`, `cloud_light`, `cloud_shade`; `stars` (0 to 1); `sun`
(the sun that goes with it).

**A look** is explained by its numbers in `looks/painted.json`:

| Name | What it does |
| --- | --- |
| `exposure` | brighter or darker, in stops |
| `broad` | 0: light falls as in nature; 1: broad and flat, as a painter would put it down |
| `saturation` | stronger colours |
| `white`, `white_amount`, `black` | light surfaces lean towards one tone, and nothing is darker than the other |
| `brush` | how much the colour changes from stroke to stroke; the strokes lie on the things and move with them |
| `shade`, `shade_amount` | the colour of the shadows |
| `corners` | how dark it gets where things meet |
| `rim` | light along the edges of things |
| `haze`, `haze_from`, `haze_to` | how much of the air's colour lies over far things, and from where to where (metres) |
| `highlights` | how much of the range bright light is pressed into instead of being cut off: 0.2 is a little, 0.42 as on film |
| `glow`, `beams`, `contrast`, `vignette`, `grain` | the finish: light that spreads, beams from the sun, stronger tones, darker corners of the picture, film grain |
