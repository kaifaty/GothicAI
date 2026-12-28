# Converting Joy-Con input to hand motion frames with hand-motion-bridge

Bridge program for step 1 ["bracelet"](../../../reports/engine/2026-11-12-wrist-sword/README.md). She reads the gyroscope and the accelerometer of two Joy-Con via SDL3, counts the time, subtracts the shift of the gyroscope, calculates the orientation and sends the game a frame [format v1](../../../docs/hand-motion.md#how-it-works-now) for each countdown UDP. The game gets ready shots. They will be sending their bracelets to the same port later.

The bridge is a separate project CMake: the game SDL3 does not use, so its assembly and CI bridge is not included. The `common/input/handmotionframe.h` header is taken from the engine, no copy.

## Build and run

You need a SDL no older 3.4.0.  Mac SDL3 is set from Homebrew: `brew install sdl3`.

```
cmake -S Jivat/tools/hand-motion-bridge -B Jivat/build/hand-motion-bridge -DCMAKE_BUILD_TYPE=Release
cmake --build Jivat/build/hand-motion-bridge
Jivat/build/hand-motion-bridge/hand-motion-bridge
```

Assembling and self-testing by one team: `~/.codex/checks/gothic/hand-motion-bridge-check.sh .`.

| Key key | What it does |
|---|---|
| keyless | live mode: Joy-Con and other gamepads with sensors, frames on `127.0.0.1:47821` |
| `--host H`, `--port P` | send;  `127.0.0.1` and `47821` are defaults, like the game receiver |
| `--record FILE` | in the same way, write raw records in the FILE ([format](#recording)) |
| `--replay FILE` | send the record at its pace through the same processing; Ctrl+C stops and in the middle of the recording pause |
| `--loop` |  `--replay`: Recording goes in a circle without pause, time grows further |
| `--print` | print frames (line per frame) instead of sending |
| `--self-test` | [checks](#self-testing) no devices, just your own loop;  0 exit code - it's all gone |

At each launch, the bridge selects a random `session`, one on both hands. `seq` each hand starts with 0 and grows by 1 per frame. So the receiver takes shots of the relaunched bridge and playback immediately.

Once a second, except for `--print`, the bridge writes a line in hand:

```
right  Nintendo Switch Joy-Con (R)  186/s  bias set, at rest  roll 12.3 pitch -4.0 yaw 87.1
left   Nintendo Switch Joy-Con (L)  185/s  no bias yet, moving  orientation -
```

In line: device, counts per second, whether the gyroscope shift (`bias set` / `no bias yet`) is estimated, whether the hand is at rest (`at rest` / `moving`), roll, pitch and yaw in degrees. The angles count like the receiver's log. Ctrl+C bridge-break.

**How to start.** Connect Joy-Con to Mac over Bluetooth, launch the bridge and put Joy-Con on the table for a second. Until the shift is assessed, the 0 bit and 2 `flags` bit are reset, no orientation in the frame.

## Devices

- `SDL_HINT_JOYSTICK_HIDAPI_COMBINE_JOY_CONS=0`: each Joy-Con is a separate controller.
- Joy-Con (L) — left hand, Joy-Con (R) - right hand. The hand determines the type of controller in the SDL.
- Another controller with a gyroscope and accelerometer (Pro Controller, DualSense) takes the first free hand, first the right hand. The sensorless controller and the controller whose hand is occupied are skipped with a line in the log.
- Disconnection and reconnection of the bridge do not drop: the hand stops, then comes to life. If a hand is occupied by a controller with a different name, the hand processing begins again: shift and orientation are reset.

## Processing

**Time.** The countdowns with one time of SDL events (within 1 ms) came in one packet;  Joy-Con is three times counted in ~15 ms. The newest packet countdown is set to the arrival time. The time of the SDL event is translated into `std::chrono::steady_clock` through the difference "now on SDL – now on `steady_clock`", its bridge is measured before each survey. The earlier countdowns are shifted back to the difference in their sensor times. The sensor time from SDL as an absolute is not taken: for Joy-Con SDL calculates it itself, and for 45 it takes hundreds of milliseconds from Mac clocks ([measurement](../../../reports/engine/2026-11-12-wrist-sword/README.md#measurement-joy-con-2026-11-14)).

The time of each hand increases strictly, the step inside the package is always equal to the step of the sensor. If the previous packet arrived late and the new packet with such steps would have started no later than its last countdown, the new packet moves forward completely: the first countdown starts at 1 μs later than the previous one. The newest countdown of such a package is then later than the arrival time. At shutter speed, the 23 packet is shifted from 1444, no more than on 4,4 ms.

**Shift of the gyroscope.** Hand at rest, if out the window 1 c the spread of each axis of the gyroscope is less 0,5 The acceleration length outside the window is less than 0,05 m/s², each boundary 1 m/s² from 9,81. Peace is recognized by the immobility of the acceleration, not by its magnitude: uncalibrated left Joy-Con sideways 10,57 m/s² (live check 2026-11-20) and at rest the length 0,005–0,01 m/s². Scatter - average square deviation: left Joy-Con on the table has a noise range of 0,6–0,8 ° / s, and deviation of 0,06–0,15 ° / s. First Shift Estimate – Average Window. Further, while the hand is at rest, the score reaches to the average window with the constant time 10 with the s.  0 `flags` bit – shift subtracted from `gyro`, 1 bit – hand now at rest.

**Orientation.** Mahoney's filter, `Kp = 1/с`. It integrates the gyroscope with the subtracted shift and pulls the "top" to gravity only when the acceleration length is within 0,1 g of the scoring distance 1 g.  Z 's axis looks upwards against gravity. `quat` turns the sensor axes into the world: `v_мир = q·v_датчика·q*`. Orientation begins at the first shift assessment: inclination - by gravity, yaw — 0. From now on, it's a bit 2 `flags`.

The filter steps on the difference in the time of the sensor of neighboring countdowns (about 5,4 ms), and not on the frame time. Bluetooth delivers a Joy-Con packet late to 90 ms, but the gyroscope at such a gap goes smoothly, without missing counts. A step in the time of arrival would turn the delay into a turn that didn't exist. On the right stroke recording without gravity correction, the tilt after the strokes went to 75° at the step on the time of arrival and 18° at the time step of the sensor.

**Break.** If the hand is silent longer than 0,5 s, the rest window is cleared. Orientation begins again in gravity with the first calm countdown, yawing again 0. Assessment of the shift remains.

## Recording

CSV, countdown. Lines of one package go in succession with one hand and one arrival time.

```
# hand-motion-bridge record v1
hand,arrival_us,sensor_us,gx,gy,gz,ax,ay,az,buttons
# device R Nintendo Switch Joy-Con (R)
R,1010597,19653945,-0.0075,-0.0053,0.0000,0.821,9.787,-0.088,0
```

| column | Meaning |
|---|---|
| `hand` | `L` or `R` |
| `arrival_us` | packet time, μx, `steady_clock`; beginning |
| `sensor_us` | countdown time on the SDL sensor, μx; the bridge takes only footsteps from it |
| `gx`, `gy`, `gz` | gyroscope, radar/s, axles SDL; 4 slower than the Joy-Con 0,0012 rad/s step |
| `ax`, `ay`, `az` | acceleration, m/s²; 3 slower than the Joy-Con 0,0024 m/s step² |
| `buttons` | buttons, bits N — `SDL_GamepadButton` N |

 `# device <L|R> <имя>`: The controller takes up the hand; replaying drops your hand by the same rule as live mode. Other lines with `#` are skipped. The playback puts the arrival time on the current clock and runs the recording through the same processing, so the record is suitable for filter tests.

## Self-testing

`--self-test` takes [`tests/excerpt.csv`](tests/excerpt.csv) (275 KB) shutter speed and checks eight cases:

1. Bridge frame is disassembled by `HandMotion::decode` from the format header to the same fields.
2. Left Joy-Con on the table: raw |ω| - median 7,1 °/s; after the shift estimate - 0,17 °/s (limit 0,3). The same is true for the acceleration multiplied by 1,078 (10,7 m/s²): shift and for 1,5 s
3. At rest, orientation tilt matches gravity: Worst 0,35° (error limit 2°).
4. After three strokes to the right and 3,5 with in the hand without movement, the last second tilt error is no more than 1,40° on all 191 frames (limit 5°). Quaternion not of unit length is considered a mistake 180°.
5. The search at rest for 30 with no more than 0,08° (limit 2°). Peace - 3,5 from the shutter table played by 11 once in a row as `--loop`. On the full 45 record with on the table without a loop for 30 with 0,17° on the left and 0,13° on the right.
6. The time of each hand is growing. All 2888 steps within the packets coincide with the sensor time step (±0,5 ms, no exceptions). The newest countdown is on arrival time, except for 23 packets that would otherwise fit on the previous one: they start immediately after it.
7. Playback on `127.0.0.1`, free port, 20 times faster than recording: test socket gets all 4332 frame, `seq` of each hand goes in a row. Each received frame is disassembled by `decode` into the same fields as the bridge gave to the socket.
8. A record made with the same code as `--record` is read back without distinction.

**Excerpt** scripted [`tests/make_excerpt.py`](tests/make_excerpt.py) two-record Joy-Con from 2026-11-14 (outside git). The first part is 3,5 s, both Joy-Con on the table (recording `20261114-201521`, 20,0–23,5 with the first hint). Then 2 with no countdowns. Second part - 17 c, only right (record `20261114-201802`, 8,5–25,5 c): on the table, lift, in hand, three strokes to 858 ° / s, again in hand.

## Limitations

- **The thunder floats.** No magnetometer, rotation around the vertical is held only by a gyroscope. At rest, it is a fraction of a degree per minute, after rapid movements - more. The consumer must be able to re-center.
- **After a sharp swing, the tilt is wrong.** Immediately after a series of strokes, the error can reach ~20°. Gravity pulls it out from a constant time around 1 s when the hand is held calmly.
- **Shift is assessed only on the table.** In the hand, the spread of the gyroscope 0,5–1 ° / s, this is not peace. The left Joy-Con axis is shifted Y: on one side it shows 10,55 m / s². In this position, the hand is never at rest, the shift is not evaluated.
- Needed SDL ≥ 3.4.0. The assembly is only checked for macOS (Homebrew SDL 3.4.18). Socket – POSIX, Windows bridge not yet assembled.
- `--record` it only writes live devices; playback spellless.
