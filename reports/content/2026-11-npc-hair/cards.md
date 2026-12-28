# First hairstyle on the cards (step 2)

2026-11-10.  2 [hair-mark](README.md#steps) step: 3a hero hairstyle on cards, while with normal light. Content requirements - in the section ["What you need from the content"](README.md#what-you-need-from-the-content-for-the-first-trial); strands - with its script in Blender, the user's decision. Head - from [pipeline-pass NPC](../2026-11-npc-pipeline/README.md), eyebrows — [hair-paper](brows.md).

## Implementation

Two instruments in [`scripts/content/npc/hair/`](../../../scripts/content/npc/hair/).

**Atlas of strands** — [`strand_atlas.py`](../../../scripts/content/npc/hair/strand_atlas.py), Blender. Eight 256×2048 px bundles near, strands along `v`, root on top. Each strand is a line from the root down: where it begins, where it comes, how it worries and to which neighbors it sticks. The strands are built with thin tapes and rendered from above: the near closes the far, the edge of the strand is the fraction of the pixel.

![Atlas: coated color and hair map](cards-atlas.jpg)

| Bundles | What | Layer |
|---|---|---|
| 0–2 | wide, straight, thick | foundation |
| 3–5 |  5–7 locks | volume |
| 6 | squishy | top |
| 7 | hair-piece; bottom-size skin for lace | edge |

Maps: `hair_albedo.png` (color and coating) and `hair_map.png` (R - shading of the root and deep strands, G - number of the strand, B - depth of the strand in the bundle) for steps 4–5. Colors – three numbers from the hair of the concept: shadow 55/40/28, hair 80/59/42, glare 120/89/69; one-seventh strand lighter.

**Layout** — [`hair_cards.py`](../../../scripts/content/npc/hair/hair_cards.py). The hairstyle has already been measured on a generator model: `hair_cut.py` writes it with a grid of radii around the center of the skull and axis of the tail (`cap.npz`). Slicked hair goes along this surface to the node where the tail departs from the head. A card is a strip along such a line.

- **Basis** — stripes from the hairline to the node, side by side, like meridians: the entire surface is covered with strands that go in the right direction.
- **On top** — curls, narrow clumped curls and a series of curls that begin under the edge: a hairline is hair, not the edge of the shell. Individual hairs at the edge are off while transparency is cut by the threshold.
- **Under the cards** — coarse shell at 7 mm deeper, one dark color: the gap between the cards does not open the skull.
- **Tail** — two rings of cards around the axis and a leather lace on the node.
- **Normal** cards - normal surface hairstyle, not its plane.
- The upper layers and tail are bilateral, the lower ones are only the outer edge.

Unloading: `export_test_head.py --hair` carries normal cards and puts the hair material `MASK`.

## Findings

- **A separate hair alpha test cuts into strokes.**  0,09 mm hair in satin – less than half the pixel of the game, its coating below the threshold 0,5. The strand in the satin is now 0,3 mm - a few sticky hairs.
- **Line to node rests in ear.** The hairline has a neckline under the ear, and a direct road to the knot goes beyond the boundary of the hair: half of the strips of the base have broken off. The line now bends the cutout.
- **A short card with a part of the beam ends in a blunt cut.** Each card takes the whole beam, then it ends with the tips of strands.
- **The individual hairs at the edge of the game look like wire**: thickened under the alpha test, they stick out with dark bars against the background of light. Layer off to hashed alpha.
- **The gray shirt got in the tail**: his tip measured on the points of the shirt behind him and came out on 16 mm longer.

## Testing 1

![Concept, generator model, our head](cards-3a-likeness.jpg)

![Anfas, three-quarters, profile, back](cards-3a-views.jpg)

320 cards (132 base band, 78 and 54 lock, 37 at the hairline, 19 at the tail) 9 258 triangles with a shell (1 764), 9 349 tops of top. Previous Cap: 18 220 triangles.

What do you see in Blender:
- I read the strands, the comb back and the tail with the lace; the back and side hairstyle is similar to the concept;
- front top hairstyle lower and sloppy concept: cards above the forehead are visible from the end;
- color is smoother and redrhan concept, there is no glare – these are steps 3–5.

## In game

 [`hair-cards.bench`](../../../scripts/bench/hair-cards.bench) test bench: Khorinis Market at noon, head full in frame on five sides, then running from the back. Engine - branch of step 1 ([PR #1165](https://github.com/kaifaty/GothicAI/pull/1165), draft), runs with `JIVAT_HASHED_ALPHA=0` and `=1` on Ryzen, 1920×1080. Clips outside git: `~/.local/share/gothic-ai/remaster/npc-hair/step2/`, comparisons - `compare/run-0.5-vs-hash.mp4` and `compare/back-quarter-0.5-vs-hash.mp4`. In the game log: `loaded head for PC_HERO: 9 parts`.

![Top threshold 0,5, bottom hash: full face, three-quarters, profile, over the shoulder, back](cards-3a-ingame.jpg)

What do you see:
- hairstyle reads hair: strands, combing to the knot, tail; on the run from the back the silhouette of the head and tail is kept;
- with the threshold 0,5 strands are tougher and between them you can see dark slits, with a hash of the back of the head softer and denser;
- the place of shooting was in the shade, there is no glare on the hair - the light of the hair will be on the steps 4–5;
- the flash on the run did not measure, the clips are watched by the user.

## Outstanding work

- Triangles are larger than the note measure (4–6 thousand): the base is in step 1 cm along the entire length.
- The tail is not a separate part: the engine takes only a part of the head `hair`. You will need to step 8, with bones.
- Beard - the old shell, not cards (step 6).
- There is no maintenance of the coverage on mipas; if it is necessary, the clips will show.

## Commands

```
W=~/.local/share/gothic-ai/mpfb/work; H=reports/content/2026-11-hero-head; S=scripts/content/npc/hair; O=$W/hairc3a
blender -b -P $S/strand_atlas.py -- $O/atlas 1
python $H/skin/hair_cut.py $W/regc3a/views.json $H/fit/params-3a.json <raw.npz полной модели> $O/cap 1024 \
  --place $W/regf3a/place.json --tone $W/regf3a/tone.json
python $S/hair_cards.py $O/cap/cap.npz $O/<круг>
blender -b $W/probe.blend -P $H/mpfb/export_test_head.py -- <каталог контента> --hero ... \
  --hair $O/<круг>/hair.npz $O/atlas/hair_albedo.png --beard ...
```
