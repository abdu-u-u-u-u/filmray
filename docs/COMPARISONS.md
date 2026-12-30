# filmray next to other renderers

All of this was measured in December 2026 on rented computers with four cores (Intel Xeon, 2.1 GHz) and no graphics card.

## Blender's own renderer (Cycles)

The same Blender scene, 960 x 960:

| Renderer | Time for a picture |
| --- | --- |
| filmray | 0.34 s |
| Cycles, 16 samples and its denoiser | 12.7 s |
| Cycles, 48 samples, no denoiser | 17.5 s |

![filmray on the left, Cycles on the right](compare.jpg)

Cycles is the more exact of the two, and it can do much more. If you have a good graphics card, use it: Blender's own renderers are quick there.

## Rattle's ray tracer

[Rattle](https://github.com/anthropics/rattle) is a programming language in which a program can be proven correct. One of its examples is
[a ray tracer](https://github.com/anthropics/rattle/tree/main/rattle/examples/ray_tracer). These are two of its own scenes, from starting the program to the finished picture:

| Scene | Size | Rattle | filmray |
| --- | --- | --- | --- |
| Stairs, 27 shapes | 1280 x 720 | 3.3 s | 0.32 s |
| Town, 6,251 shapes | 1280 x 720 | 8.6 s | 0.98 s |
| Stairs | 1920 x 1080 | 8.2 s | 0.66 s |
| Town | 1920 x 1080 | 20.0 s | 1.7 s |

The two don't do the same work. Rattle's always sends 256 paths into every dot, and its pictures are cleaner. filmray sends about 7 rays into a dot of the stairs, and only where they are
needed. Colours differ too, because the two treat light from mirrors differently. Scenes with millions of small balls suit Rattle's better: it draws balls as they are, while filmray needs triangles.
It was built with its own compiler, for speed (`-O3`, AVX-512), without checking its proofs.
