# A companion follows the hero through a door

[Issue #2419](https://github.com/kaifaty/GothicAI/issues/2419), [`follow-door.bench`](../../../scripts/bench/follow-door.bench), NEWWORLD. The rule is described in [npc-agent.md](../../../docs/npc-agent.md#the-way-after-the-hero).

The hero walks into the tavern of the merchants' street and round the bend to its back room. Cavalorn follows him from the street. The front door is 174 cm wide, the back one 145 cm, and the way between them by the street is 43 m. “Trail” is a trial that walked through the points where the companion had seen the hero.

| Passage | Before | Trail | Now |
|---|---|---|---|
| Free | caught up in 9.5 s, no stops | 10.2 s, no stops | 8.6 s, no stops |
| Free, they set off together | 5.4 s, no stops | 5.3 s, no stops | 5.4 s, no stops |
| Three men in the front door for 12 s, the back one shut | 16.5 s, 1 stop, stood 6.3 s | 15.6 s, 1 stop, stood 6.3 s | 17.7 s, 3 stops, stood 8.9 s |
| The men stay, the back door open | **never**, stood 35.4 s | **never**, stood 35.4 s | 27.6 s, 1 stop, stood 7.3 s, went round |
| Both doors shut | ran back and forth at the door, 5 stops | the same | tried both, then stayed outside, 3 stops, reason `no way: the passage is shut` |
| The doors open again | 3.6 s | 3.5 s | 3.5 s |

The time without progress is the time with less than a step made. Nobody got into a shut door in any run (0 cm), so the contact with the obstacle is not at fault. The trail brought no gain where the passage was closed, so it did not stay in the code.

The scene is repeatable to the millisecond, so running it again proves nothing about the margin. Three variants changed the companion's place by 30–80 cm, the seed and the time the men stand in the door (8, 15 and 19 s). They found two faults, now fixed: a doorpost that hid the hero for a moment sent the companion back to the road network, and turning round at an open door counted as a shut passage. After that all 24 cases passed.

| Passage | The scene and its three variants, now | One variant, before | The same variant, now |
|---|---|---|---|
| Free | 8.6–8.8 s | 9.8 s | 8.7 s |
| Free, they set off together | 0.2–5.4 s, once 12.4 s | 12.4 s | 12.4 s |
| Men in the front door for a while | 15.5–24.8 s, 46.6 s where they stood for 19 s | 12.4 s | 15.5 s |
| The men stay, the back door open | 25.5–27.6 s | never | 25.5 s |
| Both doors shut | stayed outside with the reason | ran back and forth | stayed outside with the reason |
| The doors open again | 3.4–3.5 s | 3.8 s | 3.4 s |

## Frames

The men stand in the door, he waits beside them, then goes in after they have left.

![Waiting at the taken door](taken.jpg)

The men stay: he turns away, runs round the house and comes in by the back door.

![Round the house](around.jpg)

Both doors are shut: he stops outside, and goes in as soon as the door is open.

![At the shut door](shut.jpg)

## Limits

- A closed passage is found by running into it. With both ways closed the companion tries the second one too.
- At the shut back door he slides about 3.5 m along the wall before he stops.
- Where the men leave the door soon, he comes 1–3 s later than before: he stands and waits instead of pushing.
- If they stand longer than he waits, he goes round. With the back door shut as well he has to come back, 46.6 s in all.
- Beside a doorpost he may still catch on it for 2 s, as before: 12.4 s instead of 5.4 s.
- The scenes ran offscreen on Linux with physics streaming off. They measure behavior, not frame time.
