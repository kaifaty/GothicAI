# Bracelet Sword: WHOOP 5.0 and other wrist sensors

 2026-11-12 study before first attempt. The rule is "new – first study".

**Goal.** Controlling a hero's sword with a hand movement. First with one hand, then with two: two bracelets at hand WHOOP 5.0. The protocol of the bracelet is open to the community, so we check if it is enough for combat.

## Outcome

- **Raw data can be removed, without packs - no.**  WHOOP 5.0 is 6-axis IMU TDK InvenSense ICM-45686: accelerometer and gyroscope, 100 Hz. Live raw countdown on a conventional bracelet works: NOOP confirmed this on the hardware ([PR #1709](https://github.com/ryanbr/noop/pull/1709), 2026-08-29, firmware 50.40.1.0). But the firmware sends him frames on 1244 byte. Each frame is one second: 100 acceleration and 100 gyroscope with one time stamp for the whole second. We can recognize gestures ourselves, but we will only know about the swing when the second is over and the frame reaches.
- **Why it seemed like there was no flow before.** whoop-vault (r52) firmware and whoop-rs send one command `TOGGLE_IMU_MODE` (106). She says "success," but the flow doesn't start. You need a pair in strict order: `START_RAW_DATA` (81), then `TOGGLE_IMU_MODE` (106) with the body `[1, 1]`.
- **The bracelet on our bracelet confirmed it** (step 0, section "Measurement"). 60  60 s, exactly once per second, in each 100 acceleration and 100 gyroscope. The countdown reaches Mac through 0,04–1,13 s, in the middle through 0,57 s The sword needs 50–100 ms from movement to start of impact on the screen. Settings that shorten the frame of 5.0, no project. Do not put your firmware: there are no open firmware, and the bracelet is easy to spoil.
- ** WHOOP: Not suitable for a sword.** It is suitable for pulse, vibration and analysis of movements after a fight, not during it.
- **What WHOOP Can Do Without Fast Flow:** pulse. This is a standard Bluetooth Heart Rate, 1 once per second; the WHOOP app includes it as "Broadcast Heart Rate" for bicycle computers. The bracelet also has a vibrator motor: it can be pulled by a command when hit or parried. And the `DOUBLE_TAP` (14) double-touch event "is a separate" button on the hand, and the delay is measured.
- **A sword needs a sensor that sends movement immediately.** The best candidates are a Joy-Con pair or your bracelet on the board with IMU (comparison below). The game layer does not depend on the device. Therefore, the work on the engine can begin in parallel with the selection of the sensor.
- **What to take** (what to "Buy section:")First a couple of originals Joy-ConThey're gonna check the fight. Then, if you like, two M5StickC Plus2 wristband.
- **Joy-Con bought and measured 2026-11-14** (section "Measuring Joy-Con"). Each sends around 185 counts per second, packets over 3, packets come every ~15 ms. The flaps fit within the sensor range, with two hands coming in the same package or in a nearby one. For 1 and 2 steps, they are suitable.

## What the sword needs: a standard with numbers

| What | Number | Wherefore |
|---|---|---|
| Wave your hand from swing to the end | 150–400 ms | kick; short-cut |
| The delay "motion → impact began on the screen" | ≤ 100 ms tolerable, ≤ 50 ms imperceptibly | motion-control (Wii MotionPlus, Joy-Con) |
| Time to detect direction | first 60–100 ms flap | direction visible from the gyroscope long before the end of the impact |
| Packages Bluetooth LE | every 7,5–30 ms | interval BLE; on Mac usually 15–30 ms |
| The limit of the gyroscope WHOOP | ±2000 °/with (scale `2000/32768`) | NOOP, PROTOCOL_SENSORS; with a sharp stroke of the hand, peaks can come to the limit |
| Course (turn around the vertical) | floating | bracelet has no magnetometer: only relative motion behind the stroke and recentration |

The position of the hand in the space IMU does not give: only rotation and acceleration. Moving the sword 1:1, as in VR, will not work. You can get two things: **blade orientation** (wrist rotation) and **gesture** (flap, direction and strength).

## How other projects solve this

- **Wii Sports Resort and Zelda: Skyward Sword** (Wii MotionPlus,  HD version — Joy-Con). The blade repeats the turn of the remote. The impact is recognized by the direction of the stroke: eight sides and an injection. The opponents close on one side, so the direction of the strike makes sense. Traps: course drift - it is treated with a recentered button. Players quickly start waving with one hand instead of a hand and get tired.
- **VR, Blade & Sorcery.** Sword 1:1, physical. The main trouble is that the strike has no resistance, the blade passes "through" the enemy; it's being quenched by physical limitations. You need the exact position of the hand that the bracelet does not have. For animated Gothic combat, this is not the first step.
- **Sign recognition by IMU** — usual problem: the threshold at angular velocity catches the beginning of the stroke, the direction gives the vector of the integral of the gyroscope for the first 60–100 ms. Neural network is not necessary; A small classifier can be taught on your own records.

##  WHOOP 5.0 protocol: What is known

The basis is open projects, reconciled with each other:

- [OpenStrap/edge](https://github.com/OpenStrap/edge) and [OpenStrap/protocol](https://github.com/OpenStrap/protocol), Dart, AGPL-3.0. The most lively project WHOOP 4, 5 and MG.
- [ryanbr/noop](https://github.com/ryanbr/noop): offline application (Mac, Android) and the most detailed protocol description in the `docs/PROTOCOL_*.md`. It's got a live launch IMU 5.0 and record of its sessions (PR #1709) decoder — `Packages/WhoopProtocol/Sources/WhoopProtocol/Whoop5RawImu.swift`.
- [eugenehp/whoop-rs](https://github.com/eugenehp/whoop-rs)  [tanarchytan/whoop-rs](https://github.com/tanarchytan/whoop-rs): Rust, CLI, and macOS  CoreBluetooth.
- [Sophonbot0/whoop-vault](https://github.com/Sophonbot0/whoop-vault): Python. His firmware "list r52 lively IMU"It's outdated: there's a team there 106 without 81.

What's important to us:

- **Services GATT:** team — `fd4b0002`; responses, Events and Data – Notifications `fd4b0003`, `fd4b0004`, `fd4b0005`; plus a standard `0x2A37` pulse and battery `0x2A19`.
- **Frame 5.0:** envelope CRC16 and CRC32. Teams need to be `CLIENT_HELLO`.
- **Turn on live IMU:**  `START_RAW_DATA` (81) and then `TOGGLE_IMU_MODE` (106, `0x6A`) with the body `[1, 1]`. One 106 responds to "success" and does not trigger anything. Turn off `STOP_RAW_DATA` and 106 s `[1, 0]`.
- **Live data:**  43 (`0x2B`, `REALTIME_RAW_DATA`) and 51 packets, 1244 byte frame. In the frame, the time stamp in seconds, the 100 of the countdowns on each of the six axes, `int16`, columns: first all `ax`, then all `ay`, and so on. Acceleration - `raw/4096` g, gyroscope - `raw·2000/32768` ° / s (±2000 ° / s). The NOOP decoder only accepts a frame if it contains exactly 100 and 100 counts. The same frame bracelet puts in history.
- **Cost:** when recording 100 Hz, the battery landed in 1,5–2,3 times faster than usual one (bracelet, measured without control of conditions, PR #1709).
- ** WHOOP 4 had a stream with short packs:** `0x33`, approximately 10 packets per second on 10 counts, that is, on 100 ms. It's still on the edge of a sword, and our bracelets are — 5.0;  5.0 does not have such a flow.
- **Pairing:** 5.0 holds one ligament at a time. As long as the bracelet is tied to the WHOOP app on the phone, Mac will be rejected `Encryption is insufficient`. You need to close the application, transfer the bracelet to pairing mode (blue lights) and connect with the Mac. Back to the phone, pairing again. The second bracelet is convenient to give the game the whole.

## What's in the engine

Coded in `main` from 2026-11-12.

- **Entering - Digitally only.** The window event ([`mainwindow.cpp`](../../../Jivat/common/mainwindow.cpp)) translates into action `KeyCodec` ([`keycodec.h`](../../../Jivat/common/utils/keycodec.h)). Then they get it `PlayerControl::onKeyPressed/onKeyReleased` ([`playercontrol.cpp`](../../../Jivat/common/game/playercontrol.cpp)). There are no analog axes or gamepads in the engine. A sample of the new input source is already in place: `TouchInput` ([`touchinput.cpp`](../../../Jivat/common/ui/touchinput.cpp)) itself calls `ctrl.onKeyPressed` and `onRotateMouse`. The sensor reader can also work.
- **Strikes.** The player has three shots - forward (`S_%sATTACK`), left and right (`T_%sATTACKL/R`) - and a block (`T_%sPARADE`). No player has a shot from above. Entrance one: `Npc::doAttack` ([`npc_attack.cpp`](../../../Jivat/common/world/objects/npc_attack.cpp)). A bundle is a click in the animation window, without an input buffer.
- **Parrying – 120 + 1,3 x talent MS** block-start ([`meleeparry.cpp`](../../../Jivat/common/game/meleeparry.cpp)). When the 100 ms sensor is delayed from the beginner’s window, almost nothing will remain. Therefore, gesture parrying requires either a delay ≤ 50 ms, or counting the window from the beginning of the gesture by the time of the sensor, rather than by the time of arrival of the packet.
- **Strike physical, choice - animation.** Blade - capsule on the bones of `ZS_RIGHTHAND` after all the passes of the pose. Jolt he leads her in steps against the world and the body ([`collisionworld_melee.cpp`](../../../Jivat/common/physics/collisionworld_melee.cpp), [`physics-melee.md`](../../../docs/physics-melee.md)). Damage depends on the speed of contact and the angle of the edge. If you turn the brush through IK, the real blade will turn with it.
- **IK I have my hands, but only for the bow.** Ready-made shoulder, elbow and hand solver — `twoBone` ([`ikmath.h`](../../../Jivat/common/graphics/mesh/ikmath.h)). It's used by the bow tension ([`bowdraw.cpp`](../../../Jivat/common/graphics/mesh/bowdraw.cpp)). Posture passes go in chain in `Pose::mkSkeleton` ([`pose.cpp`](../../../Jivat/common/graphics/mesh/pose.cpp)): walking → tilt → feet → bow → sight → look → jitter → ragdoll. There is no "hand with a sword" pass, its place is there.
- **The management decision has already been made.**  ["Physical combat and character"](../../Физическая%20боёвка%20и%20персонаж.md) Report Rejects Free Mouse Puppeting (KCD Experience and Experiencing the Mouse Bannerlord). He left three directions on the keys and allowed a short gesture with his mouse while the attack was clamped down. The bracelet is the same gesture, only with your hand. The 1:1 sword contradicts this decision; directional recognition - no.
- **Channel from the external process.** AI Bridge – WebSocket `127.0.0.1:47817`, where the game is the client of the AI server; posts are taken up once in a frame ([`aibridge.cpp`](../../../Jivat/ai_bridge/aibridge.cpp)). The command "press the hero key" is not in it, the body of the hero P30 does not give. There is no need to buck the movement of the hand through the AI server: unnecessary transition and dependence on the server. Simpler local port UDP in the engine and a class modeled `TouchInput`. A separate process reads the sensor; it can be driven without playing, and the sensor records are played to the same port.

## Sword Sensor: Options

| Design | Movement | Package delay | On Mac | Cost | Cons |
|---|---|---|---|---|---|
| WHOOP 5.0, firmware | 6 axes, 100 Hz | frame = 1 s; counting is 0,04–1,13 s, median 0,57 s (measurement) | BLE, protocol | already | undock; sword-slow |
| Joy-Con, pair | 6 axes, ~200 Hz (3 of reference in the report); measurement: 185/s | ~15 ms; measured: median 15,1 ms, p99 45 ms | Bluetooth HID, SDL gyroscope | about 6–8 thousand. per pair | hold in the hand, not on the wrist; calibration error of the accelerometer by Bluetooth on macOS was corrected in SDL 3.4.0 ([SDL #14377](https://github.com/libsdl-org/SDL/issues/14377)) |
| Your bracelet Seeed XIAO nRF52840 Sense or M5StickC Plus2 on strap | 6 axes, up to 200+Hz | 7,5–15 ms, its format | BLE or Wi-Fi UDP | order 1,5–3 thousand piecewise | solder or print the case, your firmware |
| Movesense | 6–9 axes, 13–1666 Hz | 8 counting in the packet: ~40 ms at 208 Hz | BLE, open-ended SDK | order 10–15 thousand. ₽ | costly; delay must be measured |
| iPhone hand-hold | CoreMotion 100 Hz | Wi-Fi UDP, 10–30 ms | appendix | already | sword-sword " |

WHOOP  0 step did not pass. Goal — **bracelet on the board IMU**. It's worn on the wrist like a WHOOP, sends out every countdown at once, costs a penny, and its two pieces give two hands. Joy-Con — the fastest way to check the fight itself before you sew anything. What to take and in what order - the next section.

## What to buy

Solution 2026-11-12: WHOOP for the sword do not take, switch to the sensor, which sends the movement immediately. It's the order.

**1. Now - a pair of original Joy-Con from Switch 1, with straps.** This is the shortest way to check whether you like the fight movement, to any firmware:

- movement ready: 6 axes, 200 Hz, report every ~15 ms;
- two pieces give two hands, each has its own buttons and vibration to give a blow;
-  Mac is connected by Bluetooth normally, the gyroscope and accelerometer reads SDL 3. The bridge takes SDL no older than 3.4.0: it corrects the calibration of the accelerometer by Bluetooth  macOS ([SDL #14377](https://github.com/libsdl-org/SDL/issues/14377)).  SDL ’s author also writes that macOS and SDL are competing for the controller and Joy-Con sometimes fall off 1;
- the same Nintendo sensor controls the sword in the Skyward Sword HD.

Joy-Con they are held in a fist like a handle, not worn on the wrist. It's natural for the sword. We do the 1 and 2 steps on them.

Do not take "compatible" copies: cheap copies of the gyroscope is bad or not, and SDL may not recognize them. Joy-Con 2  Switch 2 is also not taken: they have BLE and their own protocol, on Mac they are read only by young third-party projects ([JoyCon2Mac](https://github.com/OZORDI/JoyCon2Mac)).

**2. If you like the fight and need free hands, two M5StickC Plus2 strap-packed (K016-H2).** It's a ready-made watch ([setup](https://docs.m5stack.com/en/accessory/StickC-Plus2_Watch_Kit)):

- body 38 × 27 × 11 mm, 29 g, 22 mm;
-  200 mAh battery, IMU MPU6886, three buttons, screen, ESP32 s BLE and Wi-Fi.

You don’t need to solder and print anything, you just need your own firmware: it sends each count of IMU at once, on BLE or by Wi-Fi UDP. How many hours does the battery hold in this flow - measure. Seeed XIAO nRF52840 Sense live less and longer in the battery. But it needs a battery, a case and a strap, that is, it is already a craft.

**No taking:**

- WitMotion WT9011DCL and similar ready-made BLE sensors. They give up to 200 Hz, by default 10 Hz. The manufacturer does not indicate the delay, buyers complain about it, they would have to measure it themselves.
- Movesense: it's expensive, it's in packs of 8, it's ~40 ms at 208 Hz, and it's hard to buy.

## Measurement of 2026-11-12 (step 0)

The probe is Python and `bleak`, outside git (`~/.local/share/gothic-ai/whoop-probe/`): `probe.py` writes every fragment and frame with arrival time, `analyze.py` counts the results. The bracelet left only `CLIENT_HELLO`, a pair of 81 → 106 and a couple of stops 82 → 106 `[1, 0]`. History was neither taken away nor erased.

How's it going:

- **Ligament.** Bracelet untied from the WHOOP application and transferred to pairing mode. First `CLIENT_HELLO` with Mac created a bundle (MTU 247); the second launch connected immediately, without a pairing mode.
- **Bluetooth  Claude is not available in the process.** macOS kills the process without question (134, `TCC`): the Claude application does not have a description of access Bluetooth. The probe is launched in the Terminal window through `run.command`.
- **First run, bracelet not on hand.** One frame came in with an empty gyroscope (0 countdown). After a second, the bracelet sent `WRIST_OFF` (10 event), and the flow with the pulse stopped. The firmware gives movement only to the bracelet worn, and the gyroscope also includes only on the hand.
- **Second launch, bracelet on hand**, 60 s:

| What | Number |
|---|---|
| Traffic footage | 60  60 s, all 43 type, 21, 1244 byte, CRC is true |
| In-frame counts | 100 acceleration and 100 of the gyroscope (the first two frames are 100/0 and 99/99 while the gyroscope is turned on) |
| Step of the bracelet time stamp | exactly 1  |
| Staffing interval | median 1,001 s, p10 0,976, p90 1,020 |
| Transfer of the (frame first fragment → last) | median 42 ms, p90 61 ms |
| Delayed countdown to Mac, lower bound | min 42 ms, p10 168, **median 568**, p90 968, max 1134 ms |
| Six Spotted Swings: How Long Did You Wait in the Bracelet | 140–980 ms, median 370 ms, plus transmission |
| Pulse on standard service | 63 notifications per minute, working |
| `DOUBLE_TAP` | not one at three attempts |

The lower delay limit is calculated on the assumption that the fastest frame started to leave as soon as its second closed. So, in fact, the delay is no less than these numbers.

Peak angular velocity in the measurement - 266 ° / s: the flaps were calm, to the limit of the gyroscope ± 2000 ° / s far. Palm strikes on a table on the wrist gave less 0,6 g deviation and the threshold did not catch them.

## Can I get a movement more often than once per second

 2026-11-12 tested from the most complete open descriptions: NOOP (`docs/PROTOCOL_COMMANDS.md` - all 1–159 for 5.0 firmware version 50.42.1.0), settings and flags (`docs/PROTOCOL_CONFIGURATION.md`), parsing the official application in the [Asherlc/dofek](https://github.com/Asherlc/dofek) (`docs/whoop-ble-protocol.md`).

**There's no standard way.**

- Of the 5.0 movement commands, there are only five. 105 — history-making. 106 — the living stream, states only "on" and "off". 150  152: Turn on the gyroscope and read if it is on. 153  154 is the permanent preservation of R20 records and R21. No one sets the frame size or frequency of sending.
- The commands that WHOOP 4 controls packet flows and types (52–60, 63–65, including `SET_DP_TYPE` and `SEND_R10_R11_REALTIME`), does not support 5.0.  63 bracelet responds to error 3.
- In 8 device settings and 25 flags there is nothing about size or frame rate of motion.
- The R21 frame is designed exactly for 100 references per axis. All projects are seen on 5.0 frames once per second; dofek he writes the same: "100 of frame counts, frames near 1 Hz".
-  51 (`REALTIME_IMU_DATA_STREAM`) packet type is present in tables, but no one has caught it with 5.0. It's flow WHOOP 4.
- The bracelet (quaternion) in the `0x28` packet rotates about once per second, also slowly.

**Bypasses and why not:**

| Path | What will he give | Why don't we take it |
|---|---|---|
|  106 team with unknown states 2, 3… | maybe another regime | blind selection: no observation, risk of affecting the diagnostic regimen. The third round of the project does not start with the selection |
| My own bracelet firmware | frequency | no open firmware, images are checked (`VERIFY_FIRMWARE_IMAGE`, certificate commands); bracelet easily spoil |
| Open the bracelet and remove the signal from the sensor bus | frequency | bracelet dies, there is no water protection - it is cheaper to buy a board with the same sensor |
| Two bracelets on one hand with a shift of half a second | median delay of about 0,3 s |  3–6 times slower than required |
| WHOOP 4.0 instead 5.0 |  `0x33` flow: about 10 frames per second on 10 counts, delay of order 0,1 s |  OpenStrap code, not verified by us; for the slack, for the slacking of the little |

**There's still one cheap check left.** You can only read our bracelet list of settings and flags (teams 115/116 and 117/118). It's 15 minutes, doesn't change anything on the bracelet. If the firmware is newer than described and the setting of the motion frames appears in the list, there will be something to cling to. Probability low.

## Measurement Joy-Con 2026-11-14

The original Joy-Con (L, R) with Avito is connected to Mac over Bluetooth. The probe on SDL 3.4.18 (`SDL_JOYSTICK_HIDAPI_COMBINE_JOY_CONS=0`, each Joy-Con is a separate controller) includes an accelerometer and a gyroscope and writes each countdown with the arrival time. Scenario - 45 s: Joy-Con on the table, in hands motionless, three strokes right, three left, knocking each other. Voice prompts, start with the button. Probe and records - outside git, in `~/.local/share/gothic-ai/joycon-probe`.

| What | Left | Right |
|---|---|---|
| Counting per second (SDL promises 200) | 185–187 | 184–187 |
| The counts in the package | 3 | 3 |
| Between packets: median / p90 / p99 / Max, MS | 15,1 / 16,7 / 45 / 91 | 15,2 / 16,9 / 45 / 91 |
| Waiting in SDL queue before reading, median | 0,03 ms | 0,03 ms |
| Gravity at rest (wait 9,81 m/s²) | 9,90 and 10,53 in different positions | 9,82–9,84 |
| Shift of the gyroscope at rest, °/s | up to 5,5 axis | up to 0,5 |
| The noise of the gyroscope at rest | 0,11 °/with | 0,05 °/with |
| Splash peak, gyroscope/acceleration | 787 °/with / 3,5 g | 857 °/with / 3,7 g |

What does this mean:

- **The stream is good for the sword.** New countdowns come every 15 ms. The countdown is waiting in the packet no more than 10 ms: the packet collects three countdowns on 5 ms. About twice per second, each Joy-Con packet comes through 31–45 ms, meaning the 1–2 packet is lost. Once the recording pause reached 91 ms. Sign recognition should be affected. The complete delay from the movement of the hand to Mac this probe does not measure, it will take the step 2 video.
- **Two hands come together.** When Joy-Con knocks against each other, bursts came in the same packet (0 ms) or in the neighboring one (+16 ms).
- **Range's enough.** The flaps were given to 857 °/s and 3,7 g at the sensor range ±2000 °/s and ±8 g.
- **Calibration is fine.** Gravity on the right - 9,82–9,84 m / s². So SDL read the factory calibration, and Joy-Con read the original. Left axis Y shifted 0,35 m/s² and stretched 3,5%: −9,80 in the same position +10,50 reverse. It doesn't bother gestures. For precise blade tilt (3 step), the bridge calibrates the axles to 6 positions.
- **The shift of the gyroscope must be subtracted.** On the left, it is up to 5,5 ° / s: without correction, the blades will float hundreds of degrees per minute. The bridge assesses the shift when Joy-Con lies still.
- **The sensor time from SDL cannot be taken.**  Joy-Con SDL computes it itself, and for 45 it diverges from the Mac clock by hundreds of milliseconds. The bridge sets the time of arrival of the packet, and the sensor time is used only for the step between the three counts inside the packet.
- ** macOS rights do not interfere.** Joy-Con — Bluetooth HID, not BLEtherefore SDL read them from any process, including the process Claude, without the Terminal.  WHOOP didn't work that way.

## Where to start

** 0 step – measure your bracelet, one evening. Made 2026-11-12, the result is in the section "Measurement".**  WHOOP 5.0 spare to untie from the application and connect to Mac. Small script (Python and `bleak`, frames - on NOOP and OpenStrap/protocol) sends `CLIENT_HELLO`, then `START_RAW_DATA` (81) and `TOGGLE_IMU_MODE` (106, `[1, 1]`). He writes every frame of 43/51: arrival time, length, counting and data. At the same time, the time of the event `DOUBLE_TAP`. Testing - three palm strokes on the table, three strokes and three double touches.

- **Take WHOOP for the sword**, if the frames are shorter than a second and from the impact on the table to the arrival of its counts, no more than 100 ms.
- **Refuse to**, if the frames are second, like NOOP.  WHOOP then stays for pulse, vibration and maybe double touch, and the sword moves to another sensor.

Script and records - outside git: they have the serial number of the bracelet.

** 1 step – channel "hand movement" into the game**, it doesn't depend on the sensor. A separate process reads the sensor and sends to the engine on local UDP frames with the sensor frequency: sensor time, angular speed, acceleration, rotation estimate (quaternion), hand number. In the engine, they are taken by a new input source modeled on `TouchInput`: a non-blocking socket, which the game frame selects to the bottom, without its flow. While the sensor is not available, the port receives recordings or Joy-Con. The first source is the bridge on SDL 3.4 to Joy-Con: frame time - time of arrival of the packet, the shift of the gyroscope is subtracted at rest (section "Measurement Joy-Con"). Shutdown flag – according to the rules of the project, turned on by default only after acceptance. Part of the engine is made by 2026-11-14: the v1 frame format and the receiver on `127.0.0.1:47821`, enabled by default ([hand-motion.md](../../../docs/hand-motion.md)).

**Step 2 - gestures in kicks.** A swing left and right triggers `T_%sATTACKL/R`, a swing from above or a prick - a strike forward `S_%sATTACK`, the blade across in front of it - the block. Everything goes through the same `PlayerControl` as the keys, so the bundle windows, endurance, parrying and blade physics don’t change. The paring window is considered from the beginning of the gesture by the time of the sensor (section about the engine). Reception – video: camera on hand and the game screen next. Numbers: frames from the start of the stroke to the start of the impact (target ≤ 100 ms) and the proportion of correctly recognized directions on 50 strokes.

** 3 step: The blade listens to the hand without impact.** New pass in `Pose::mkSkeleton`: in the rack, the wrist twists the wrist and blade through `twoBone`. The player sees the sword alive and the physical capsule of the blade rotates with the bone. It's visual work -- it does it Claude.

**Step 4 - Second hand.** There are no weapons in the second hand in Gothic. So the second hand gets its role: parrying, pushing, spelling or a two-hander's overall grip on two bracelets.

## Open questions

- Why didn't any events come up `DOUBLE_TAP`: double touch may be included in the annex WHOOP or only eat MG.
- The bracelet firmware version was not read by the probe (service Device Information, `2A26`).
- Will the phone undock the sleep and recovery account in the WHOOP app for game time. If the second bracelet is spare, the question is removed.
- How much does recognition weigh on Mac: pennies, but check the profiler of the frame on the step 2.

## Sources

- The 5.0 — [analysis TechInsights](https://electronics360.globalspec.com/article/23159/techinsights-teardown-whoop-5-0) and NOOP `docs/PROTOCOL_WHOOP5.md`.
-  WHOOP 4 packs, about 1 packet per second on 100 counts, — NOOP `docs/PROTOCOL_SENSORS.md`.
- Alive IMU 5.0command order 81 → 106And the frame per second and the battery consumption [NOOP PR #1709](https://github.com/ryanbr/noop/pull/1709) and `Whoop5RawImu.swift`; one 106 without 81 — whoop-vault `README.md` "Known limitations".
-  5.0 pairing, one bundle - NOOP `CHANGELOG.md`, versions of 1.12 and 1.25.
- Frequency Movesense — [driver movesense-driver](https://www.pkgstats.com/pkg:movesense-driver). The number of counts in the packet is taken from the Movesense team's response to Stack Overflow, the original source is not reverted.
