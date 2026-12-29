# Fire of the horn and sparks of anvil

2026-11-20. First step [creature fire and animation objects](../magic-fire/creatures.md). The user chose why
to begin with, The "horn and the anvil".

## Original

Forge - four objects with their animations. The smith passes between them according to the order: Harad in Khorinis with the 10:00
horn, with 10:10 anvil, then horn again. Fire and sparks put events of animation objects
(`scripts/content/fire/creature_fire_census.py`).

| Object | Animation | The effect | Number of effect |
|---|---|---|---|
| horn `BSFIRE_OC` |  `T_S0_2_S1` input, frame 11 | `FIRE_HOT` on the bones of `PFX_FIRE`, tied | 90  `HUMANBURN` per second, 60 × 60 cm by the end of life is half as much live 0,5 s, up 2 m/s, circle radius 40 cm, addition of color |
| |  `T_S1_2_S0` output, frame 15 | `FIRE_HOT` fade | |
| |  `S_S1`, 62 frames at 25 per second | sound `FORGE_FIRE` | cycle 2,5 s |
| Anvil `BSANVIL_OC` |  `S_S1` strike, frame 30 | `ANVIL_SPARKS` on the bones of `PFX_SPARK`, not tied |  200 flash per second per 50 ms about 10 spark 2 × 2 cm `FIRETAIL`, live 2 s, 2 m / s, heaviness, fight against geometry, yellow → red |
| | cycle `S_S1` |  `FORGE_ANVIL` sound twice | cycle 1,5 s |

There is no lamp on the horn: the wall of the forge is illuminated by a lamp of world next to it. Coal horn - texture on the model.

**In our engine, the fire of the horn burns for one second.** The animation effect lives up "to its preferred time" —
scaling key lengths: `FIRE_HOT` has one key at 1 frame per second, 1 s The engine then removes it, although the effect
is looped and must burn until the stop event in `T_S1_2_S0` (`MdlVisual::updateAnimation`, `timeUntil`). On the clips
there is no fire day or night over the coals. It's an engine error, it's fixed by a separate task before the fire.

There are anvil sparks in our engine: small yellow dots splash from the anvil on every stroke.

## Reference

A real horn on charcoal or coke:
- **Coal** — layer 30–40 cross-section. Their color by temperature: 800 °C - cherry, 1000 °C - orange,
  1100–1200 °C — yellow. Under the blow, the middle of the layer lightens to yellow in a fraction of a second and darkens for 1–2 with after pitching.
- **Flames** — short 10–30 cm languages over coals, yellow-orange, coke blue at base. Grows on everyone
  they are squirming and falling between them. There is no fire, and the fire is in the fire.
- **Sparks** — coal-mint. It is thrown on pitching, soars to 0,3–1 m and extinguishes beyond 0,5–1 s
- **Smoke** — thin, fresh coal gray; hood.
- **Light** — warm, pulsating with furs. Lights the blacksmith from below and the cap from the inside.

Hot iron hit:
- When forging from iron flies the scale: dark orange and red scales 1–4 mm. Flying at 0,3–1,5 m to the sides and
  down, fall, glow 0,5–1,5 s, part bounces off the floor and anvils.
- A bright yellow-white sheaf of sparks occurs only in iron heated to welding (about 1300 °C). It's not in a conventional forging.
- For each stroke, a few scales, not a fountain.

## Our engine and tools

Everything you need is already there ([fire](../campfire/README.md), [frill](../brazier/README.md)):
- flames and tongues - from the flame atlas of the torch (`OWN_TORCH_FLAME.TGA`);
- sparks with speed and air resistance — `stretch`, `drag`;
- particle impact to the ground with its effect - `land` ([fire-rain](../magic-fire/rain.md)): scales lie on the floor
  and go out;
- its emitter light - `light` particle recording field: radius, color and brightness keys with their frequency
  (`particlecontent.cpp`). The keys are pulsating light into the beat of mecham;
- replace the effect of the game with your name — `replaces` ([format](../../../../docs/asset-migration.md#world-data)).

The space is the very effect of animation on the bones: it fades through 1 s (above). The emitter light on the bones of the object in the frame is not
checked.

## Design intent

- **horn.** Coal burns layer: low flames 15–30 cm above coals, rare sparks up, thin smoke under the hood,
  warm light with a radius of about 3 m. On each pitch of furs (2,5 s) flames and light grow and fall. The fire burns while
  the smith is at the furs, and goes out when it departs.
- **Anvil.** On the 5–12 strike scales: orange-red, 1–3 cm on screen close, with short tails.
  Fly to the sides and down, fall to the floor and go out there. No yellow and white sheaf.

## Acceptance

Clips " | game is ours" night and day, with 3–4 m: blacksmith at the horn two rolls of furs, anvil three strokes. Accepts
clipper. Fences: flames no higher than 30 cm above coals, light no brighter than forge lamps, price - one common
run-through.

## Circle 1 (2026-11-20)

`scripts/content/fire/smithy_set.py`,  `zz-smithy.json` particle file, `fb-view-46` (shooting kit working content with fire
magic and that part). Work content is not included.

**horn** —  `FIRE_HOT` recording at the site of the game effect:
- languages of flame atlas of torch 15 × 25 cm, 55 per second, on circle 44 cm;
- one flat flame 16 × 25 cm;
- smouldering coals - fixed orange dots on the bowl;
- sparks, thin smoke under the hood, haze.

The birth of tongues, coalescences and sparks is key to the beat of the mecha: 31 key to the 2,48 cycle with, rise beyond 0,25 with after pitching,
drop-over- 1,1. The fire is in the middle of a stone bowl, in the axes of the `PFX_FIRE` bone, so it is true on any horn.

How did you find a place:
1. At first, the fire stood on the bone - inside the box, in 10 cm above the floor, and in the frame it was not.
2. The rise of 82 cm left tongues hanging clumps over coals.
3. Shifting to the blacksmith on the eye didn't help.
4. The middle of the bowl was found on the horn grid: (−8, 77, 1) cm in the axes of the bone.

**Anvil** —  `ANVIL_SPARKS` recording: 50 spike MS, like the game, near 8 scales scald. Scales orange, with
short-tail. Fly to and from the side at a speed of 1,5–3,5 m/s under weight, fall to the floor (`land`) and
go out.

**The horn has no light of its own.** The light effect (`light`) engine puts the emitter point, and it is inside the box. Keys to light
he loses once (`setRangeOnce`). Pulse of light with furs requires engine editing: shifting light and repeating keys.

**Shooting.** " | Ours" pairs are filmed on Mac at night and noon, with edits to the life-cycle effects of animations in the work
copy (objective `anim-pfx-loop`, PR 1666). With her and the fire of the game burns, while the blacksmith is at the furs: high tongues for the whole
cap. Video - `.bench/smithy-fire/smithy-pairs.mp4` (outside git).

**Verdict.** When asked "Do you take fire from the horn and sparks from the anvil?" the user replied: "Yes" – accepted
(2026-11-20). Light horn, inclusion in working content and price ahead.

## Light of the horn: a study (2026-11-20)

The user chose the next step light horn.

**Like life.** The lights are also shining between the squirrels: dim orange, near 1000 °C. On pitching the middle layer behind 0,2–0,4 s
it flares up to yellow, 1100–1200 °C, and beyond 1–2 it cools back. The brightness changes markedly, but does not go into darkness.
Light comes from the bowl: illuminates from below the blacksmith at the furs, the cap from inside, the anvil and the floor at the horn, in a radius of about 3 m.
The color on the pitch turns yellow. The shadows from the horn are soft: the bowl is wide.

**How others do and where are the traps.** In particle engines, the light of fire and the birth of particles are driven by one curve or one
parameter: Niagara in Unreal puts light as a renderer of the emitter, in Unity light and ejection read one curve. Pitfalls:
- light and particles at different clocks: over time, the pulse of light and flame diverges;
- A point of light inside geometry: light locks in a box or shines through walls;
- sharp-keys give a stroboscope;
- spotlight.

**Our engine's capabilities** (coded):
- `LightSource` can repeat the keys of range and color in a circle and mix them smoothly. That's how the lamps of the world burn
  (`color_ani`, `range_ani`).
- Its particle recording light (`light`) only puts the spell effect (`Effect::setupLight`, branch `ownPfx`). The effect
  animation events (`Effect(PfxEmitter&&, node)`, created by `World::animationPfx`) are not lighted at all.
- Light stands at the point of the node of effect, without displacement. The horn has a knot - a `PFX_FIRE` bone inside the box, in 10 cm above the floor.
- The keys of light are played once (`setRangeOnce(true)`), the color keys of the light does not have a single key.
- The keys of the particles are considered from the birth of the block of particles, not the effect (`PfxBucket::allocBlock`, `timeTotal = 0`). Far from
  the player's block is released and when the player is fit, the block is allocated again. The pulse of the flame then starts from zero to zero
  chunk-time. In the 1 circle, this was not visible: the camera was standing by the horn from the beginning.

**Approach.**
1. The effect of the animation event puts its light recording particles as a spell effect.
2.  `light` is getting fields:
   - `at` — lightpoint;
   - `loop` — keys go round;
   - `colors` — key-stone.
3. The keys of the looped emitter and its light are considered from the birth of the effect by the clock of the world, including after the
   the particle block left and came back. Then the flame, light and animation of furs, which also goes along the clock of the world, remain in one
   tactile.

The engine is edited by the performer Claude. The light of the set - range, color and keys - I adjust.

**Acceptance.**
- Video " | game is ours" at night with 3–4 m: two pitches of furs. Light grows immediately after pitching with the flame and falls between
  shaking, but not extinguishing. It comes from the bowl: the blacksmith is illuminated from below, the cap from the inside. Light no brighter than a forge lamp.
- Clip with an approach to an already working blacksmith: the pulse of flame and light coincides with the swings.
- Price – one total run after inclusion.

## Light of the horn, circle 1 (2026-11-21)

**The fire jumped with the bone.** A user noticed on the frame of the 1"circle: It seems too high fire.". Reason is not
shiftingly. The `BIP01 PFX_FIRE` bone that the event puts `FIRE_HOT` on, in the fur cycle `S_S1` goes up and down on the
12–57 cm above the floor (`BSFIRE_OC-S_S1.MAN`), in the input `T_S0_2_S1` - on 10–39 cm. So the game tossed its high
flame-in-the-rock. Our fire stood in the axes of this bone and jumped on 45 cm: at the bottom of the tongues came out of the coals, on pitching
hung over them. This is visible in the line: colored dots at known heights in the axes of the bone stretched in the frame in stripes.

**Engine editing** (PR 1688):
- the effect of the animation event puts its light recording particles;
-  `light` has a `at` point in the node axes, a repeat of the `loop` keys and color keys `colors`;
- the keys of looped ejection and light are counted from the birth of the effect by the clock of the world, so the pulse does not go off when the player
  horn-walker;
-  `node` field has an effect on another node of the object.

The fire of the horn now stands on the root of `BIP01 FPLACE`: it is not moved by any animation of the horn, the horn grid is set in its
oxide.

**The height of the coals.** Plenty of stones in a bowl across the grid - about 99 cm above the floor in the middle and 94 cm at the edge of the burning part.
Line in the root axes: points below 96 cm coals are closed from both cameras. Languages are born in 95 cm, their bottom is hidden in the
coal-fire. The flat flame is on 106 cm, the charcoal points on 97 cm, the light on 107 cm.

**Light.** Point, from the bowl. Between the swings - 225 105 35 at a range ×0,8, on rolling - 255 165 70 with ×1,08.
Ascent beyond 0,3 s, decline beyond 1,2 s, same 31 key to 2,48 s cycle as languages. On the footage of the night clip peak brightness
the walls and cap are repeated through 2,4 s Between the swings remains about 70 % peak.

Range options:
- **320 cm.** Brightly glowing cap, blacksmith and the whole wall behind the mountain. Light without shadows passes through the box, and at the base
  horn stain.
- **240 cm.** The hood and blacksmith are lit in the same way, and the far wall and stain on the floor are weaker.

It's in the script 240.

**Shooting.** On Mac, `fb-view-45` sets (game) `fb-view-47` (320 cm), `fb-view-48` (240 cm). The rollers are off git:
- `.bench/smithy-fire/forge-light-pair.mp4` — night, " | game our 320 | our 240," three pitches;
- `.bench/smithy-fire/forge-light-approach.mp4` — a camera with a 50 m flies up to the horn, which the blacksmith has already inflated, and
  hold on.

**Verdict.** When asked "What light do we take: 240 cm or 320 cm?" the user replied: "240 cm". Range 240 cm
it's accepted, it's worth it in the script. The height of the fire after editing the user did not separately assess: he saw it on the same
no comments or comments were made.

## Incorporation into working content (2026-11-21)

When asked, Do "we include the fire of the horn, its light and its sparks of anvils in the working content? the" user replied: Yes, turn on the "fire of the horn.".

- Part `smithy-3` - one file `particles.d/zz-smithy.json` (`smithy_set.py pack --set smithy-3`). Working content —
  `working-39`: `compose working-39 working-35 smithy-3`. Number taken above `working-38`: the set is collected by another
  squatting, and he does not carry a squash.
- `content-convert check-particles`, the `main` system adopted all 41 type effect.
- The game in the main copy was collected before editing the engine (PR 1688): without it, the `node` and `light.at` fields do not work, and the game is not a game
  the fire would jump with the bone again. Reassembled from `main`, the previous file is next to `Gothic2Notr.before-forge-light`.
- Check: at night at the Horn Harad game of the main copy without `JIVAT_CONTENT`. Fire is in the coals, light from the bowl
  pulsating on the cap and wall. Outsider git: `.bench/smithy-fire/forge-working-39.mp4`.
- Not checked: other forges of the world and downloading with working content on Ryzen.
