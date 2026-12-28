# Fire Creatures and Object Animations

2026-11-20.  6 [fire-fire](README.md#method-and-order) step: what fire do animations of creatures and objects put, where they are
the player meets him and what to do with it.

## How did you think

`scripts/content/fire/creature_fire_census.py <папка игры>`:
- **animation** —  `*eventPFX` events of each animation of all model scripts (`Anims*.vdf`). Fire is recognized by the picture
  particle Effect (list of fire pictures – `magic_fire_census.py`) or by word in name;
- **creature-effect** —  `C_NPC.effect` field of monster specimens ( `MST_*` prototypes), model - on call
  `Mdl_SetVisual`;
- **how many** —  `Wld_InsertNpc` calls in world starts and chapter inputs. Other external functions of the script
  it is the default, so it is a census, not the exact composition of the game;
- **objects** — objects of the world with these models.

Our content has not yet replaced any of these effects: only spells, bows and arrows have `replaces`. Our engine
it shows both animation events and the creature effect: it's code Jivat (`Animation`, `MdlVisual::setNpcEffect`). V
they haven't been seen yet.

## Creatures

| Creature | What burns, the effect | When | Where and how much |
|---|---|---|---|
| Fire-boaring | stream from the mouth, `FLAMETHROWER` on the bones of the tongue | slam, kick on the move | Khorinis: 2 in the troll lands. Mine Valley: 11, with chapter 4 still 8. Yarkendar 4from the chapter 4 still 6. The player in the form of a dragon (scroll of transformation) |
| Golem fire | whole body, `FIREGOLEM_FIRE` on 8 bones, 15 particles per second per bone | battle-to-death; smoke `FIREGOLEM_DEADSMOKE` | Mine Valley: 3 |
| Fire-crushed darkoris (addon) | the whole body, its effect of being `SPELLFX_FIREARMOR` → the `FIRE_MODEL_KAIRO` particles on the grid | always | Yarkendar 4from the chapter 4 still 2 |
| demon |  `DEMON_FLAMETHROWER` mouth jet on threat, fire in `DEMON_ATTACK` right hand on impact, flash of appearance `SPAWN_DEMON`;  `BFX_DEMON_DEAD` Death Cloud is Not Fire | threat, strike, appearance | Khorinis: 6 in Xardas Tower in chapter 5. Mine Valley: 2. Yarkendar: 1 from chapter 4. Demon caused by player rune |
| Dragons: Fire, Ice, Stone, Swamp |  `DRAGON_FIREATTACK` breathing from the head: 100 particles per second, 1 with life, 10 m/s — jet about 10 m. Smoke from the nostrils on the `DRAGON_BREATH_SMOKE` run is not fire | punch | Mine valley: one at a time. All four have the same breath of fire, and the icy one has the same breath. The undead dragon is its `SPELLFX_UNDEAD_DRAGON` effect, not fire |

## Objects and people

Census found fire in animations of objects. Their player sees the creatures above most often: blacksmiths and cooks work for them
day-to-day.

| Object or animation | What burns, the effect | When | Khorinis | valley | jorkendar |
|---|---|---|---:|---:|---:|
| Blacksmith's horn `BSFIRE_OC` | fire of `FIRE_HOT`, 90 particles per second | blacksmith | 5 | 1 | 3 |
| Anvil `BSANVIL_OC` |  `ANVIL_SPARKS`, 200 sparks per second | forging | 5 | 1 | 3 |
| Pan `PAN_OC` |  `TORCH` fire and smoke `TORCH_SMOKE` | cooking | 6 | 0 | 7 |
| pot-hole `SMOKE_WATERPIPE` | smoke `FIRE_SMOKE` | smoking | 11 | 1 | 2 |
| Man: An Exercise in Magic `T_PRACTICEMAGIC` 1–5 | fire on the hand `FIRE`, `FIRE_MEDIUM`, `PRACTICEMAGIC_04`, `TORCH`, smoke;  `T_PRACTICEMAGIC4` - a fire arrow in the palm of our hand, already | scripts call all five | | | |
| Human: fire spit `T_FIRESPIT` |  `FLAMETHROWER` jet from the head, subject `ITLSTORCHFIRESPIT` | who's calling, no one found | | | |

## Proposal

The order of recoil, like all fire: what the player sees more often, then before.

1. **Horn, anvil, pan.** Khorinis, every day, in town and on farms. The fire is already on fire and
   fried ([fire](../campfire/README.md)), sparks - like them.
2. **Fire-boaring.** The first fire creature a player encounters in Khorinis. There are many more in the Valley of the Mines.
   The new technique is a stream of flame from the mouth: the head of the jet is like the flight of a fire arrow, a body of tongues that fly and
   quench.
3. **Fire Golem and Fire Darkness.** Burning all over. It's our body fire
   ([body-fire.md](body-fire.md)): tongue-in-cheek net creature. The engine produces particles on the animated grid, it is already
   work.
4. **Demon and dragons.** Same jet as the dragon, only larger, and a flash of demonic appearance.
5. **Exercise in magic and fire spit** — last.

The user decides:
- **Procedure.** Resolved 2026-11-20: When asked "Where to start the fire of creatures?" the user replied The "horn and the anvil".
  Circle 1 accepted ([horn](../smithy-fire/README.md)); the squirrel is the next of the same kind.
- **The Ice Dragon Breath.** It is a fireball like all dragons. Leave the fire (the spirit of the original) or
  make ice the (logic of the creature).

## Not checked

- What these effects look like in our engine. "The | game is" ours pairs are filmed at the beginning of each step.
- The fire of the horn in our engine burns 1 s, not all the time in furs: the looped effect of animation lives to its own
  "preferable" (`MdlVisual::updateAnimation`). Also, by code, other looped effects are terminated
  animation. Change — PR 1666 ([horn](../smithy-fire/README.md)).
- Who causes `T_FIRESPIT` and where do they practice magic.
- The census does not see the creatures inserted by dialogues and quests: it only looks at the beginnings of worlds and entrances to chapters.
