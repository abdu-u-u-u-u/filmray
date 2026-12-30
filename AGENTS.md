# For AI agents

You can use this repository to make 3D films for someone, whichever model or tool you are. People can read this too.

## Set up (once)

```bash
sudo apt install -y g++ libembree-dev ffmpeg && python3 -m pip install numpy      # Mac: brew install embree ffmpeg
./build.sh
python3 examples/hello.py 20                                                      # one picture, in out/hello/pictures/00020.jpg: look at it
```

If a step fails, read its message: it says what is missing. Don't replace filmray by another renderer without asking.

## Make a film

1. **Agree on the shots first**, in words: what is seen, for how many seconds. Then the look (`looks/`) and the sky (`skies/`).
2. **Write the scene.**
   - Out of shapes: a Python file like `examples/lighthouse.py` with `filmray.py` (its functions explain themselves).
   - From a .blend file: `blender -b my.blend -P blender/export.py -- out/my/scene`. Read what it prints: it names everything it couldn't bring along.
   - From a model file: the same script with `--model file.glb` puts it on a turntable.
   - From another program: write the folder in `FORMAT.md`.
3. **Draw one picture of every shot at full size and look at it yourself**, with whatever you have for seeing pictures. Fix what is wrong before you show it.
4. **Show those pictures** to the person you work for and wait for their word.
5. **Then a quick version of the whole film**: `filmray out/my/scene out/my/quick 0-899:2 --size 540x960`. Look at a dozen pictures side by side, then show it.
6. **The full film only after that.** Say how long it will take: time a few frames from different shots and multiply.
7. **Join it**: `film.join()` or `python3 -c "import filmray; filmray.join('out/my/pictures', 'film.mp4', 30, sound='voice.wav')"`.

## Rules that save time

- Never draw the full film to find out whether something works. One frame tells you.
- After a change to one shot, delete only that shot's pictures. The rest is drawn already.
- Don't promise a speed you haven't measured on this computer. `--time` shows what took how long.
- A frame that is much slower than the others usually has water, many lamps or many see-through layers. `--no-bounce` and fewer lamps help most.
- Movement: work out the speed in metres a second and ask whether it could be real. Use `ease()` for anything that starts or stops.
- `filmray` can't do everything (see "What it can't do" in the README). Say so instead of faking it.

## If you change the engine

- Read section 2 and 3 of `METHOD.md` first. Then `src/painter.h`, whose first lines say how it works.
- Run `python3 tests/run.py`. It must pass, and the pictures in `out/tests` must look right to you as well.
- To see what the quick way leaves out, draw a frame with `--full` (16 rays for every dot) and compare.
- Keep it readable: plain names, a line above everything that isn't obvious, nothing tied to one processor.

| File | What is in it |
| --- | --- |
| `src/main.cpp` | the command line, shots, what changes from frame to frame |
| `src/painter.h` | where rays go, light, paint, the light of the sky |
| `src/scene.h` | reading a scene, the trees, what a ray hits |
| `src/finish.h` | the sky behind things, glow, beams, tones, grain |
| `src/sky.h`, `src/look.h` | skies and looks |
| `src/simd.h`, `src/matrix.h`, `src/files.h`, `src/crew.h` | sixteen numbers at once, places, files, threads |
| `tools/spots.py` | works out the spots on a lamp that soft shadows need |
