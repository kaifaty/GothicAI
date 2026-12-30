# Getting up in a tight place

[Issue #2401](https://github.com/kaifaty/GothicAI/issues/2401), [`getup-room.bench`](../../../scripts/bench/getup-room.bench), NEWWORLD. The rule is described in [physics-ragdoll.md](../../../docs/physics-ragdoll.md).

A sell-sword is knocked out and thrown on the face or on the back, then gets up after the ordinary unconsciousness. The hero does the open floor, the wall and the canopy. The pose is restored by the usual way: the place under the pelvis or beside it, then a blend from the shown lying pose into `T_WOUNDED(B)_2_STAND`. The return point of quest NPCs was not used in any case.

| Place | Before | Now |
|---|---|---|
| Canopy at 130 cm | stood up where they lay, the head 4 cm in the plate | 105 cm aside, the hero 120 cm, clear of the plate |
| Beside a wall, on the face | the pushing foot 9–10 cm in the wall 1.2–1.3 s into the rise | 14–18 cm aside, the foot stays out |
| Beside a wall, on the back | clear | 1 cm aside, clear |
| Over the edge of a step | clear after the blend | the same, 13 cm aside on the back |
| Box 100 cm high, opened after 2 s | lay still, then 105 cm aside | the same |
| Box opened after 5 s | after 3.4 s got up inside as they could | the same, then walked off through the opening |
| Saved and loaded while lying: open, wall, canopy | as without loading | as without loading |

Nobody lost health, fainted again or ended up on a roof. Everybody walked at least 157 cm in the first second under control.

## The rise, frame by frame

The hero beside the wall, a frame every 200 ms: the weight goes from the forearms to the hand and the knee, then to the front foot. The feet stay out of the wall.

![The hero gets up beside a wall](hero-wall.jpg)

Thrown over the edge of a step on the back, 100 ms apart in the first eight frames: the shins lie on the step and slide off it in the blend.

![Getting up at the edge of a step](step-back.jpg)

Under the canopy the body is carried from under it first and rises beside it.

![Getting up beside a canopy](canopy-front.jpg)

## Limitations

- The way aside takes about 0.3 s whatever its length, so the metre from under a canopy looks like a quick slide.
- During the blend, while the body slides off a step, a foot passes up to 12.5 cm through its edge.
- Only the head and the feet are looked at. A hand or a weapon may still touch a wall.
- The runs had physics streaming off (`JIVAT_PHYSICS_STREAMING=0`), as the other scenes with fixtures do.
