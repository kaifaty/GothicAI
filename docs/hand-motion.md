# Receiving hand motion frames over UDP

## How it works now

**What it does.** The game takes shots of "hand movement" on the local UDP. They are sent by a separate program-bridge: first Joy-Con via SDL, then their bracelets on ESP32 on the Internet Wi-Fi. One datagram is one countdown of one hand. The receiver takes the frames apart, holds the last counts on each hand, counts the losses and translates the sender’s time into game hours. Consumer not yet: gestures and punches - a step 2 [research](../reports/engine/2026-11-12-wrist-sword/README.md#where-to-start). The behavior of the game does not change the receiver.

**Modules.**
- [`Jivat/common/input/handmotionframe.h`](../Jivat/common/input/handmotionframe.h) —  v1 frame format: structure of `HandMotion::Frame`, `encode` and `decode`, `magic` check, size and `hand`. `static_assert` fix the size of the 64 byte and field displacement. The title is not engine-dependent, but the standard library, so the bridge includes it.
- [`Jivat/common/input/handmotion.*`](../Jivat/common/input/handmotion.h) — `HandMotionReceiver`, platform-layer. Socket POSIX, under `_WIN32` — Winsock (`ws2_32`). There's no flow.
- The instance holds `MainWindow` and calls it `tick()` the first line of its `tick()`, until all early outputs. Therefore, the socket is read in the menu, and when downloading, video and pause.
- [`Jivat/tools/hand-motion-bridge/`](../Jivat/tools/hand-motion-bridge/README.md) — sender: bridge to Joy-Con on SDL3. A separate project CMake, in the build of the game and CI is not included: it needs SDL3, the game – no.

**Reception.** Socket is non-blocking and only listens `127.0.0.1`. `tick()` once in a frame selects it to the bottom, no more than 4096 datagrams per frame. Each datagram is given a time of reception for `std::chrono::steady_clock`. Receiving buffer (`SO_RCVBUF`) - not less than 256 KB, so that the pause of the game in half a second at 400 frames per second does not lose frames. Larger system buffer is not reduced: on macOS it is 768 KB. Linux shows twice as much in `getsockopt` as requested (the kernel takes into account service data), so the 256 KB issued there is visible as 512 KB (`ReceiveBufferReported`).

**What the receiver holds on each hand** (`hand(HandMotion::Left)`, `hand(HandMotion::Right)`):
- **History** — last second countings in order of `seq`, up to 512 pieces. Countdowns older than a second are thrown into `tick()` and before each new frame, so after a pause in reading, they are not considered overflowing. Overflows are just countdowns younger than a second, pushed out of the full story.
- **Last shot** and the time of his reception: `last()`, `lastReceived()`. They remain even after history has grown old.
- **Statistics** `Stats`: received frames, frames per second in the last second, `seq` gap losses, discarded frames, overflows and new streams (`restarts`). A frame that has a `seq` no greater than the last in the same stream is discarded: repeat or late. Bit datagrams (size, `magic`, `hand`) do not belong to any hand, their total score is not the same — `malformed()`.
- **The clock.** Reception "time- `t_us`"bias is the sliding minimum for the last 2 s Each countdown gets time in the hours of play `t_us + смещение` (`Sample::time`, `toGameTime`). The frame, detained on the way, does not shift at least. The start of the sender’s clock can be any: the clock of the bracelet on Wi-Fi and the clock of the bridge on the same Mac are reduced equally.
- **New stream.** The sender selects `session` at launch, a random number, one for the entire time of its operation and for both hands. If the hand already had frames, and the `session` of the new frame is different, this is a new thread, that is, the sender restart. The frame is accepted, `seq` is counted from it, losses are not counted. A minimum of a clock starts over because a new sender may have a different beginning. Hand history clears, `restarts` grows on 1.  `session` has no particular meaning: the sender that always sends 0 never "restarts". The pause and silence of the flow do not change.

**Bridge to Joy-Con.**  `hand-motion-bridge` reads the gyroscope and accelerometer of each Joy-Con separately (`SDL_HINT_JOYSTICK_HIDAPI_COMBINE_JOY_CONS=0`): (L) left hand, (R) right hand, other sensor controller – first free hand. The frame goes on each countdown, about 185 per second on the hand. All the processing of the sensor lives in the bridge:
- **time** — the newest countdown of the packet is the arrival time on `steady_clock`, earlier - back to the sensor time steps; hand time strictly grows: the package that would fit on the previous one is completely shifted forward, the steps remain the steps of the sensor;
- **shift** — is estimated at rest (window 1 s, SCBO of each axis < 0,5 ° / s spread |a| < 0,05 m/s² |a| within 1 m/s² from 9,81) and subtract, bit 0 `flags`;  1 bit - peace of mind;
- **orientation** — gravity-adjusted Mahoney filter, 2 `flags` bit from first shift estimate; yaw without a magnetometer floats.

When starting, the bridge selects a random `session`, `seq` of each hand goes with the 0. The bridge also writes raw counts in CSV (`--record`) and reproduces them through the same processing (`--replay`, `--loop`). Keys, format and numbers - in [README bridge](../Jivat/tools/hand-motion-bridge/README.md).

**How to disable.** `--no-hand-motion` in the game command line or `JIVAT_HAND_MOTION=0`. The socket receiver is not switched off.

**Port and variables.**

| Variable | Default | Meaning |
|---|---|---|
| `JIVAT_HAND_MOTION` | included | `0` or `false` - turn off |
| `JIVAT_HAND_MOTION_PORT` | `47821` | port UDP  `127.0.0.1` |
| `JIVAT_HAND_MOTION_LOG` | switched off | `1` — live-check |

If the port is busy or the socket makes a mistake, one line is left in the journal `[hand-motion] off: …`. The game runs without a receiver and attempts do not repeat.

**Log.** With `JIVAT_HAND_MOTION_LOG=1`, the receiver writes when `[hand-motion] listening on 127.0.0.1:47821` is opened, then once a second a line is in hand:

```
[hand-motion] right: 186.0 fps, lost 3, dropped 0, overflow 0, restarts 0, last 4 ms ago, roll 12.3 pitch -4.0 yaw 87.1
```

Roll, pitch and yaw – turns around the axes of X, Y and Z (Z up), in degrees, from the field `quat`. Without a `quat` flag in the line is `quat -`, hand without frames writes `no frames`. Broken datagrams - a separate line `bad datagrams: N`. Without a variable, the receiver only writes a line about the socket error.

**Format of frame v1.** 64 byte, little-endian. The fields are read and written by byte, so the format does not depend on the machine.

| Displacement | Field | Type | Meaning |
|---|---|---|---|
| 0 | `magic` | 4 byte | `GHM1` |
| 4 | `hand` | u8 | 0 — left, 1 - right; other--the frame is thrown away |
| 5 | `flags` | u8 |  0 bit – the shift of the gyroscope is already subtracted, the 1 bit is now at rest, the 2 bit is the `quat` field |
| 6 | `session` | u16 | sender session: selected at start-up (accidentally), one value for the entire time of operation and for both hands; change of value at the hand - a new flow |
| 8 | `seq` | u32 | the frame number of this hand at the sender, +1 for each sent frame |
| 12 | `buttons` | u32 | bit mask of buttons by `SDL_GamepadButton` numbers (bit N – button N) |
| 16 | `t_us` | u64 | time of the sender, μx; the sender's clock is monotonous, starting arbitrarily |
| 24 | `gyro` | 3 × f32 | angular speed, rad / s, sensor axes like SDL for a gamepad |
| 36 | `accel` | 3 × f32 | acceleration, m/s² |
| 48 | `quat` | 4 × f32 | orientation of w, x, y, z in a system where the Z axis looks upwards against gravity |

A frame is discarded and considered broken if the datagram is not 64 byte, doesn't start with `GHM1` or `hand` more 1. Unknown `flags` bits are not checked by the receiver.

**Verification.**  `gothic-hand-motion-test` ([`Jivat/tests/hand_motion_test.cpp`](../Jivat/tests/hand_motion_test.cpp)), `EXCLUDE_FROM_ALL`, only Unix. Ten cases:
- coding and parsing, broken frames;
- A real socket on a free port, two hands;
- break-up `seq`;
-  `session` change, including 0: `seq` re-start with 0 and other start of the clock;
- empty `tick` faster than 1 ms;
- history-flow;
- buffer not less than 256 KB and 400 frames between two `tick`;
- translation of clocks in a frame delayed on 80 ms;
- port-in-town;
- switch off `JIVAT_HAND_MOTION=0`.

Launching – `~/.codex/checks/gothic/engine-targets.sh . gothic-hand-motion-test` or assembling a target and running its file.

The bridge checks `hand-motion-bridge --self-test` without devices, on the excerpt from Joy-Con records: analysis, shift, tilt at rest and after swings, yawing for 30 s, time, sending to the loop. Build and run — `~/.codex/checks/gothic/hand-motion-bridge-check.sh .`.

**Limitations.**
- He only listens to the loop `127.0.0.1`. The bracelet on Wi-Fi to a separate task sends over the bridge on the same computer.
- Consumer not up to step 2: game frames accept, but not use.
- While the main stream is occupied longer than the buffer can hold, the frames are lost and considered losses. This is the case when the world is loading: on Ryzen, the end of the load took about 3,6 s and cost 720 frames a hand at 200 Hz. No losses in the game.
- The sender is not checked: any local process can send personnel.
- The test is only under Unix: the sender in it is a socket POSIX.  Winsock is collected in Windows, PR is not collected.
- Search in the frames of the bridge floats: the magnetometer Joy-Con has no. Immediately after a sharp stroke, the slope is mistaken to ~20° and converges to gravity for 1–2 s a high elevation. The shift of the gyroscope is assessed only when Joy-Con is lying: in the hand the spread of 0,5–1 ° / s.
- The bridge needs it SDL ≥ 3.4.0. It is only going to be checked and checked out macOS; Windows the bridge is not yet being built.

## Plan and log

Study and steps - ["Bracelet sword"](../reports/engine/2026-11-12-wrist-sword/README.md): step 1 - channel "hand movement", step 2 - gestures in the beats, step 3 - blade listens to the hand out of the impact, step 4 - second hand.

- **2026-11-14 — step 1, part of the engine.**  v1 frame format, receiver in `MainWindow`, test `gothic-hand-motion-test`. On by default. The Joy-Con Bridge Program is the Next Task.
- **2026-11-14 — live-test Ryzen.** Bench from one line of `wait 10000` after downloading the save, next to the sender to Python sends 200 frames per second on hand. With `JIVAT_HAND_MOTION_LOG=1` in 31 magazine, the receiver line is: 199–200 frames/s on hand 0 discarded and 0 overflows, last frame 0 ms back, yaw from `quat` grows. Loss is only 720 on hand at the end of the loading world. No variable and no sender – 0 of receiver strings.
- **2026-11-14 — after-review.** Removed reset `seq` and hours after a second of silence: he hid the loss, took replays and let the detained frame move the scale. Countdowns over a second go before adding new ones, not after, and are not considered overflowing.
- **2026-11-14 — lead review: field `session`.** The field on the displacement of 6 instead of `reserved` became `session`: sender session.  `session` change at hand – new flow: `seq` and clocks start anew, history clears, grows `restarts`. Rebooting the bridge no longer requires restarting the game.  v1 has never been used before, so the version number does not change.
- **2026-11-14 — step 1, bridge to Joy-Con.** `Jivat/tools/hand-motion-bridge/`: SDL3, project CMake. Packet arrival time, gyroscope shift at rest, Mahoney filter, recording and playback, `--self-test` at excerpt from measurement records.  Bluetooth delivers Joy-Con packet late to 90 ms without missing countdowns (the gyroscope on the break goes smoothly). Therefore, the filter is walking on the sensor time, not the arrival time. Without gravity adjustment, the tilt after the strokes went to 75° at the step on the arrival and 18° at the step on the sensor; corrected: no more than 1,4° in the last second through 3,5. Running on the table at 30 s — 0,17°. Live check with Joy-Con this was not the case: they were not connected to Mac.
- **2026-11-15 — post-review.** The packet that would fit on the previous one is no longer compressed, but moves forward completely: the step inside the packet is always equal to the sensor step, the newest countdown of such a packet is later than arrival (at 23 shutter speed of the packet from 1444, to 4,4 ms). Self-check checks steps without exceptions, tilt after swings - on the worst frame, quaternion - on a unit length, frames on a loop - on all fields. Ctrl+C interrupt.
- **2026-11-20 — live check of the bridge with two Joy-Con and rest on the scatter.**  41 run (with table, strokes, table; recording outside git — `~/.local/share/gothic-ai/joycon-probe/runs/bridge-20261120-231139/`): left 190 frames/s, right 179, loss on the 0 loop, one `session`; delay "arrival – `t_us`" above the minimum – the median 15 ms p99 22 right-hand 97 ms at left (one delay Bluetooth up to 0,5 s); flap to 975 °/s and 6,1 g; snarl-flapping floated on 22°. There's a defect: left Joy-Con sideways 10,57 m/s², window rest-permit 0,3 m/s² from 9,81 did not recognize it - the shift was put late and wrong (0,43 ° / s at rest versus 0,11 in the right). Now rest - by the spread of the acceleration length (< 0,05 m/s²) with wide tolerance 1 m/s²; on the same record left at rest 48 % of frames, shift from the first second. A New Case of Self-Accounting `bias-off-gravity`; the loop checks the button mask.
