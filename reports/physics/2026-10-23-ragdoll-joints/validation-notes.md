# Anatomy of a corpse — 2026-10-23

User complaint: dead body "like a bag without bones", legs fold in joints as would not have developed and dead.

## Previous state

The knee and elbow were already 0–150° hinges and did not bend backwards. The rest of the joints were symmetrical cones of Jolt around the binding posture:
- hip, foot, sock, hand 50°/40d in either direction and ±40° rotation;
- shoulder: 80°/75°;
- vertebrae and neck: 25°/20°.

Friction in the joint - 0,15 N·m, almost zero. The collarbone was physically hanging around the neck, so the shoulders were walking behind the head. When he died, his body immediately became completely sluggish.

## Work completed

- Limits of bipeds in anatomy, with different boundaries in different directions: the cone Jolt is centered within the range of the shifted coordinate system of the parent. Table - `humanJoint` in [ragdoll.cpp](../../../Jivat/common/physics/ragdoll.cpp).
- The collarbone is attached to the chest, not the neck; elbow 0–145°.
- Joint friction is proportional to the mass of the part: 0,2 N·m / kg in the legs, 0,3 in the neck and head, 0,4 in the hands, 0,6 in the spine.
- Muscle extinction: motors hold the corners of the joints of the last live frame and release them - legs for 0,15 s, arms for 0,5 s, spine for 0,7 s, neck and head for 0,85 s

The first version kept the legs stronger: rear flexion of the foot 20°, leg friction 0,6 N·m / kg, legs were released for 0,3 s a scalp. In the video, the body stood for about a second and fell back like a pole: the lower leg could not bend over the foot, and the knee did not budge. After editing, the knees bend over ~0,3 s, the body settles through the knees.

## Measurement

[`ragdoll-joints.bench`](../../../scripts/bench/ragdoll-joints.bench), onara field, the same scene on the old and new binary, Mac M1 Pro. 8 death of one bandit: on the spot, 140 strikes on four sides, slope, staircase, cliff. [`ragdoll_joints.py`](../../../scripts/ragdoll_joints.py) he spreads the pose on anatomical angles from the pose at the time of death and counts outwards of the passive range of an adult.

| | up to | after |
|---|---|---|
| lesions | 68 | 5 |
| breach fall | 119 | 26 |

Reclining body, all scenes and sides, minimum ... maximum (degrees):

| measure | man | up to | after |
|---|---|---|---|
| foot-tip | −20…35 | −39…40 | −28…22 |
| side-foot | −25…25 | −48…48 | −16…21 |
| collarbone | 0…40 | 51…109 | 3…31 |
| pelvis | −30…45 | −38…52 | −22…35 |
| back-forward | −20…125 | −38…60 | −15…101 |
| side-case | −35…35 | −57…14 | −31…20 |
| hull | −45…45 | −60…56 | −36…35 |
| shoulder-turn | −90…90 | −143…147 | −76…87 |
| side-toe | −20…20 | −36…35 | −10…7 |

Remainder after: the foot turns outwards on 21–28° at a rate of 20° and on the slope is upwards on the 44°. The angles are considered from the posture at the time of death, and on the slope and in the foot stand the foot is already turned, so part of the residue is a shift of the reference point, not the limit of the joint.

Checks: `gothic-ragdoll-contract` (with new `testAnatomicalHipAndAnkle`: hip after back-hitting 15,6° at 15° limit, foot side-to-side 11,9° at 15°), `--water`, `gothic-ragdoll-save-contract`, `gothic-physics-contract` — PASS.
