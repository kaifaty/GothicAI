# The direction of the road and the teacher's turns — 2026-10-18

The route begins at the nearest known node ([knownroads.cpp:195](../../../Jivat/common/game/knownroads.cpp#L195)); `readPath` selects its first node further than 1 m from NPC, otherwise the last (empty path - goal), including behind the NPC ([knownroadsbench.cpp:397](../../../Jivat/common/game/knownroadsbench.cpp#L397)). `navdemos` records normalized direction in the body system and direct 3D distance ([navdemos.cpp:248](../../../Jivat/common/navdemos.cpp#L248)).

Ryzen, `nav_demos.iter_chunks`,  split `nav-bc/cache/index.json`: All successful episodes of training pairs; DAgger — all trips including unsuccessful (30 train / 31 validation / 1 control). Angle: between `roads.next_direction` and `teacher_hint.next_corner_cm − position_cm`, translated through `body_yaw_deg` into the body system.

| Metric | Teacher, train | DAgger 1, trip |
|---|---:|---:|
| Episodes/solutions | 125 / 80 372 | 62 / 132 929 |
| Median 3D angle | 79,12° | 105,03° |
| Corner >45° / >90° | 65,86% / 45,62% | 79,65% / 57,67% |
| Horse racing 3D >90° / neighbouring solutions | 1 111 / 80 247 (1,384%) | 265 / 132 867 (0,199%) |
| Of these, the last 5 m | 96 (8,64%) | 10 (3,77%) |
| Proportion of neighbouring solutions in the last 5 m | 11,44% | 5,54% |
|  turn match: road/grid angle | 28,31% / 50,93% | 40,24% / 87,28% |
| Average completeness of three classes: road / grid | 38,02% / 52,92% | 32,28% / 76,83% |
| Match on ±1 tags: road/grid | 44,24% / 54,21% | 41,57% / 89,01% |

Rule: `α=atan2(x,z)`, turn=−1 with α>10°, +1 with α<−10°otherwise 0; standard `keys.turn`. No zero vectors. Neighbours - inside the episode, step 100 ms; last 5 m – `roads.goal_distance_cm ≤ 500` in late decision.  yaw Compensation Does Not Change Horizontal Jumps: 1 137→1 134 / 273→271.

Reservations deadband teacher 4,5°/9°, climbing forbidding turn ([navkeyteacher.cpp:45](../../../Jivat/common/navkeyteacher.cpp#L45));  `waynet_fallback` is recorded hint of another mesh query, keys remains from the backup path ([navdemos.cpp:253](../../../Jivat/common/navdemos.cpp#L253)). The written position is physical, the teacher uses the `n.position()` ([navdemos.cpp:221](../../../Jivat/common/navdemos.cpp#L221)).

Repeat: [script](../../../scripts/nav_guidance.py), lock packs, read 32 solution; RSS **77,3 MiB**, [test](../../../scripts/tests/test_nav_guidance.py) **13 passed**. Numbers/matrixes: `/home/kaifaty/gothic-ai/nav-guidance/metrics.json`.

```sh
P=/home/kaifaty/gothic-ai
"$P/nav-bc/.venv/bin/python" -I "$P/nav-guidance/source/scripts/nav_guidance.py" \
  --teacher-source "$P/nav-demos" --dagger-source "$P/nav-dagger/round-1/dagger" \
  --split-index "$P/nav-bc/cache/index.json" --output "$P/nav-guidance/metrics.json" --batch-size 32
```

The inconsistency of the directions is confirmed DAgger angle >90° on 57,67% the rules of the grid are much more accurate. Races are not focused on the goal: their share in the last 5 m is lower than the share of decisions in this zone. The cause of the spin and the inability to learn from the other inputs and the history of GRU these measurements do not prove.
