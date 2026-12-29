# How to make 3D films fast

This is the way of working behind filmray. The first half works with any renderer. The second half says why this one is quick, for people who want to
build on it or build their own.

## 1. Make few pictures twice, and none three times

Most of the time in a film goes into drawing pictures that nobody keeps. So decide things in the cheapest form in which you can judge them:

| Step | What you make | What you decide | With filmray |
| --- | --- | --- | --- |
| 1 | the words and the timing of every shot, in seconds | the story, the pace | nothing yet |
| 2 | one full-size picture of every shot | the look, the light, where the camera stands | `filmray scene pictures 45` |
| 3 | the whole film, a quarter of the dots, every second or third frame | the movement, the cuts | `filmray scene quick 0-899:2 --size 540x960` |
| 4 | the whole film | nothing: it only has to be drawn | `filmray scene pictures` |

- **Show step 2 and step 3 to whoever has to like it.** A note on a quick version costs seconds, the same note on the finished film costs a night.
- **Every frame is a file of its own.** Then a stopped run goes on where it was, one changed shot is drawn again and the rest stays, and ten computers can
  share the work.
- **Draw for the screen it will be seen on.** 1080 x 1920 at 30 pictures a second is what a phone shows. Four times the dots cost four times the time.
- **Let the 3D program say only where things are.** Building a scene in Blender is quick, and so is asking it for every place in every frame. Its own renderer
  is made for perfect pictures, not for thousands of good ones.
- **Look at the pictures.** Lay a dozen of them side by side, from start to end, before you call anything finished. Then look at one at full size.

## 2. Why this renderer is quick

A picture of 1080 x 1920 has two million dots. The usual way sends 50 to 500 rays into each and adds up what they find. But in most of a picture
neighbouring dots look alike. The whole trick is to find out cheaply where they don't.

1. **One ray for every dot first.** Then every block of 4 x 4 dots compares itself with its neighbours. Where all is alike, that ray was enough. Where the paint
   changes a little, a dot gets 4; at outlines, shadows' edges and strong patterns 16. In our test scenes, from a forest to a ball on a plain, that is enough for 66 to 91% of the blocks.
2. **Judge as the eye does.** A step in the dark counts as much as a larger one in the light, and two colours of the same brightness are still two colours.
   Compare the roots of the brightness, and the tint.
3. **Paint once.** Working out a surface's colour costs more than finding it. A ray that hits what its dot has painted already takes that paint, and only
   asks again whether the sun is seen. Where the paint itself changes, it is painted anew each time.
4. **Blur only where something can smear.** The first rays all go at the middle moment of the time the shutter is open. Only blocks that an outline or a pattern
   passes over get rays at other moments.
5. **Leave trees alone.** To find what a ray hits, a tree is built over all triangles. What stands still shares one tree for the whole film. Stiff things keep
   theirs, and the ray is turned into the thing's own frame of reference instead. Things that move together share one. Only what bends needs a new tree in every
   frame, and as a tree with motion in it is several times slower to search, only rays from the eye use that one: rays of light get a frozen copy.
6. **Soft things at half size.** The light of the sky, the sky itself and the glow have no sharp edges. A quarter of the dots, spread out again with an eye on
   where surfaces end, looks the same.
7. **Spread, don't roll dice.** Where a ray goes in its dot, at which moment and to which spot on a lamp all come from Sobol's numbers, which fill a space evenly
   however many you take. For the light of the sky every dot of a block looks in 8 directions of its own; the mean over any 4 x 4 dots then holds 128, and
   the pattern cancels itself out completely. So there is nothing to denoise.
8. **Sixteen at a time.** Everything is written for sixteen dots at once, and the compiler turns that into whatever the processor has. A whole block is painted
   in the time of one dot, so if one of them needs more paint, all of them get it.

## 3. What went wrong on the way

If you build something like this, these cost us the most time. None of them looks like its cause.

| What you see | What it was |
| --- | --- |
| Teeth on the edges of moving things | where in the dot a ray went and when it went came from the same numbers. They must have nothing to do with each other |
| Soft shadows like newsprint | the spots on the lamp lay on one curve, because distance and angle both came from the golden ratio |
| The same, but only in the dark | contrast was compared as amounts of light and not as the eye sees it, so dark shadows never got enough rays |
| Speckles on water and at shadows' edges | paint was used again in places where it differed. When in doubt, paint anew |
| Steps along the outline between two things, though both are smooth | the light of the sky was looked up once for a dot, but the dot held a bit of both. Every ray needs its own |
| A light fringe beside moving things | light that was worked out at half size had no value where only the blur reaches: take it over from the neighbours |
| Dancing dots of light on water | one mirrored lamp was so bright that a single ray more or less showed. A mirrored light needn't be brighter than white |
| A thing in another thing's colour, but only in scenes where everything moves | two lists of numbers met by one. Test the empty and the full case, not only the usual one |
| A rare crash, only at the waterline | two things at exactly the same distance in two trees: never tell which was hit by comparing distances |

## 4. More than one computer

`filmray scene pictures --part 3/8` draws every eighth frame, starting with the third. Copy the scene folder to eight computers, give each its own number, and
collect the pictures. It doesn't matter whose computers they are.

What that can mean: with the engine this one grew out of, we drew a film of 96 seconds (2,880 pictures of 1080 x 1920) on 72 small rented machines in two and a half
minutes, for 9 US cents (December 2026). On our own four processor cores the same film took 19 minutes. So first ask whether you need to rent at all.

## 5. Before you call it done

- Every picture is there (`join()` says which are missing).
- No picture jumps: compare each with the next one, small and in grey. A cut is a jump you know about; every other one is a mistake.
- Things that stand still don't flicker: look at ten pictures in a row, enlarged.
- Someone has watched it from start to end at the size it will be seen.
