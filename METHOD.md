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

1. **One ray for every dot first.** That is the first picture. Then every block of 4 x 4 dots compares itself with its neighbours. Where all is alike, that ray was
   enough. Where something changes, every dot gets 4. Only the dots whose four rays disagree get 8, or 16 if they disagree a lot. In our test scenes one ray is enough for
   66 to 92% of the dots, and 2 to 9% need more than four. (In a room full of books and bricks it is the other way round: one for 20%, and more than four for 41%.)
2. **Judge as the eye does.** A step in the dark counts as much as a larger one in the light, and two colours of the same brightness are still two colours.
   Compare the roots of the brightness, and the tint.
3. **Remember the light.** Nearly every further ray hits a place that is in the first picture already. So look it up there. If the paint is even, take it. If there is a
   pattern, look at the surface again, but not at its light: whether the sun and the lamps are seen from there is the same a hair's breadth away. Only at the edge of a
   shadow that is strong enough to be seen does every ray ask for itself. Light that bounces, and things in a mirror, look into the first picture as well.
4. **Blur only where something can smear.** The first rays all go at the middle moment of the time the shutter is open. Only blocks that an outline or a pattern
   passes over get rays at other moments.
5. **Leave trees alone.** To find what a ray hits, a tree is built over all triangles. What stands still shares one tree for the whole film. Stiff things keep
   theirs, and the ray is turned into the thing's own frame of reference instead. Things that move together share one. What bends needs its tree changed in every
   frame, but mostly it can be adjusted instead of built anew, which is more than ten times quicker.
6. **No motion inside a tree.** Going through moving water took a ray 14 times as long as going through the same water frozen, because Embree has no quick way for rays that
   go side by side through a tree with motion in it. So something that bends by less than ten dots while the shutter is open is frozen at four moments, and the rays that go
   together all go in the same quarter of the time.
7. **Soft things at half size.** The light of the sky, the sky itself and the glow have no sharp edges. A quarter of the dots, spread out again with an eye on
   where surfaces end, looks the same. On flat ground and walls the light of the sky is worked out for every fourth patch only, and for the ones between them where those disagree.
8. **Spread, don't roll dice.** Where a ray goes in its dot and at which moment comes from Sobol's numbers, which fill a space evenly however many you take. For the light of
   the sky every dot of a block looks in 8 directions of its own; the mean over any 4 x 4 dots then holds 128, and the pattern cancels itself out completely. So there is
   nothing to denoise.
9. **Is a shadow soft or sharp?** Every dot of a block looks at another of 16 spots on a lamp, and every second block looks at the same 16. If two such blocks get the same
   answers, the spot decides and not the place: the shadow is wide and soft, and its mean over the blocks around is all that is needed. If they differ, it is an edge.
   At such an edge every ray asks for itself, and in the end every dot has two sums: the light that would come if nothing were in the way, and the light that did. Only
   the second divided by the first is evened out over 4 x 4 dots, never the colours. So paint, patterns and outlines stay as sharp as they were, it works for what a
   mirror shows too, and where a shadow is wide, four rays for a dot are enough.
10. **Sixteen at a time.** Everything is written for sixteen dots at once, and the compiler turns that into whatever the processor has. When only a few dots of a block need more
    rays, those of several blocks go together, so that no place stays empty.

### Where the ideas come from

Most of them are older than this renderer. These projects showed how to do them, and are worth reading:

| Project | What we took from it |
| --- | --- |
| [Embree](https://github.com/RenderKit/embree) | the search itself; packets of 16 with the coherent flag for rays from the eye; when a tree can be adjusted |
| [NVIDIA NRD](https://github.com/NVIDIA-RTX/NRD) | to keep a surface's colour apart from the light on it |
| [kajiya](https://github.com/EmbarkStudios/kajiya/blob/main/docs/gi-overview.md), [cinnabar](https://github.com/aszecsei/cinnabar/issues/739) | that light which bounces can use what is already in the picture |
| [umbra](https://github.com/sergioffpc/umbra/issues/1208) | why trees with motion in them are slow |
| [Rattle's ray tracer](https://github.com/anthropics/rattle/tree/main/rattle/examples/ray_tracer) | to send the rays of many paths together, always sixteen or none. And its scenes, with their very wide shadows, showed us a fault of ours |
| [AMD's hybrid shadows](https://github.com/GPUOpen-Effects/Hybrid-Shadows) and [shadow denoiser](https://github.com/GPUOpen-Effects/FidelityFX-Denoiser) | to sort places into lit, dark and "ask", and to smooth only the last |

### What we tried and dropped

| Idea | What came of it |
| --- | --- |
| The coherent flag for shadows and mirrors too | up to a quarter slower |
| Packets of 8 or 4, or single rays, for rays that spread | 1 to 34% slower |
| Other kinds of trees in Embree | the default was the quickest |
| Another compiler, or one that learns from a test run | 1 to 4%: not worth the trouble |
| To ask for only one light where light bounces, drawn by lot | 7 to 14% quicker in the two heaviest scenes, but dark corners got blotchy |
| Half the rays for the light of the sky where there is much detail | 3 to 4% quicker, and grainy |

## 3. What went wrong on the way

If you build something like this, these cost us the most time. None of them looks like its cause.

| What you see | What it was |
| --- | --- |
| Teeth on the edges of moving things | where in the dot a ray went and when it went came from the same numbers. They must have nothing to do with each other |
| Soft shadows like newsprint | every dot looked at its own spots of the lamp. The mean over 4 x 4 dots, taken only at such edges and only of dots that are nearly alike, is smooth |
| The same newsprint again, in the darkest part of very wide shadows, and in every mirror | we evened out the colour, and only between dots that were nearly alike. But in the dark one ray more or less is a large step, so just the worst dots were left out, and mirrors had been forgotten. Even out the share of the light that arrives instead, and let two dots differ by as much as chance can bring with that many rays. Racing filmray against Rattle's ray tracer showed us this one |
| Soft shadows a little too narrow | the 16 spots crowded towards the middle of the lamp (`tools/spots.py` finds better ones). Compare with a picture of 64 rays for every dot, eight times as strong: then it shows as two rings |
| The dark part of a soft shadow ends in little steps | next to its edge, none of the first rays had seen the lamp, so the further ones took "dark" for known. On the dark side of a soft edge every ray must look for itself in the next block too. We found this one only by enlarging a shadow three times and raising the contrast |
| The same, but only in the dark | contrast was compared as amounts of light and not as the eye sees it, so dark shadows never got enough rays |
| Squares in the dark parts, but only near something small and very bright | light that bounces is worked out from 128 rays for each patch. If only three of them hit the bright thing, it is luck whether the next patch gets one or five. Estimate how much of a patch's light is luck, and let it differ from its neighbours by that much when they are averaged. A film about a cow under a very strong lamp showed us this one |
| Speckles on water and at shadows' edges | paint was used again in places where it differed. When in doubt, paint anew |
| Blocky seams in mirrors | dots with one ray and dots with more got the light in the mirror from two different sources. Whatever is quicker must be used for all rays, also the first |
| Steps along the outline between two things, though both are smooth | the light of the sky was looked up once for a dot, but the dot held a bit of both. Every ray needs its own |
| A light fringe beside moving things | light that was worked out at half size had no value where only the blur reaches: take it over from the neighbours |
| Dancing dots of light on water | one mirrored lamp was so bright that a single ray more or less showed. A mirrored light needn't be brighter than white |
| A tree that Embree builds anew although it should only adjust it | it does that only if the whole scene has "low" quality (each thing in it can still have a good tree), and if you don't hand it the same points again as if they were new |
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
