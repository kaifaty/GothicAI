# Private game sessions

## How it works now

[Jivat/network](../Jivat/network) provides direct IPv4 UDP admission. It has no dependency
on the RPG, a world, the AI Bridge or a renderer. The game and island do not start a
listener. Leave `JIVAT_ENABLE_NETWORK` off to omit both the library and dependency download.

### Transport decision

| Candidate | Desktop build and delivery | Decision |
|---|---|---|
| [Yojimbo](https://github.com/mas-bandwidth/yojimbo/blob/15dd2488d17ff21d0b6d5c1579485ae80aa63b07/BUILDING.md) | Windows, Linux, macOS. CMake, BSD-3-Clause, static with bundled netcode, reliable, serialize, TLSF and sodium. | Selected. Includes expiring invitations and two delivery modes without a matchmaking service or code generator. |
| [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets/blob/v1.6.1/BUILDING.md) | Windows, Linux, macOS. BSD-3-Clause. Direct IP without Steam, Protobuf runtime and matching compiler, crypto library, optional ICE. | Good diagnostics and packet simulation. Adds a host toolchain and a separate admission mechanism. |
| [ENet](https://github.com/lsalzman/enet/blob/master/docs/mainpage.dox) | Windows and Unix including macOS. MIT, small C library. | Reliable UDP channels, would require a separate protected invitation layer. |

CMake pins a source revision. Distributors must retain the upstream licence and
notices for bundled dependencies with the binary. The contract is a development target.
No third-party binaries or game data are checked in.

### Admission

Use one Runtime on the network thread. Bind Host to a concrete IPv4 interface. Wait
for `Host::ready()` before issuing invitations. Netcode rejects tokens issued in the
server startup second, so the first invitation may take up to a second. Give
the guest an Invitation over a private channel. The host generates a fresh key per
session and issues a 2048-byte netcode token for a nonzero participant ID and a public
address with port. The token can be presented for 60 seconds. Keep it out of logs.
A guest gets no host key. Reserve local identities at the caller when allocating IDs.

Call tick with monotonic time in seconds. The host supports one to four transport
slots. A slot yields zero until compatibility passes. The host reads identity from
the validated connection. A slot index can change on reconnect. Use the same
participant ID and a new invitation after disconnect. A silent connection expires
after five seconds. An incomplete handshake also has a five-second deadline.

Compatibility consists of a caller-supplied 32-bit game protocol revision and
32 bytes identifying the ordered package set. Both must match exactly. A fixture
revision has no release meaning. The AI Bridge version is independent. Channel 0
delivers one ordered reliable hello (36 bytes of fields) and one decision (two bits).
Refusals distinguish protocol, package set and capacity before world access.
Transport failure is separate. No game messages are allowed during admission.

### Launcher menu

Build `jivat-coop` with `JIVAT_ENABLE_NETWORK=ON` on both machines.
The target prepares the standalone Meadow package in `coop-game` next
to the executable. Keep those together beside the configured game
binary. Use the launcher from a checkout with `assets/engine-core`.
Complete the launcher setup wizard before opening the main menu.
A network-disabled build omits the helper. Normal single-player launch
does not open a port.

1. Choose **Совместная игра** in the launcher's main menu. On **Открыть
   мир**, select a character and type the computer's LAN IPv4 address
   and a free UDP port. For a routed connection expand **Прямой вход
   через интернет** and enter the public endpoint separately. Choose
   **Создать игру**.
2. Select **Пригласить** for another character. Send the displayed
   address and private code directly to that player. The code grants
   control of that character. Treat a replacement code as a new
   invitation, not revocation of a previously issued code.
3. On the other machine choose **Войти по адресу**, enter both fields
   and press **Войти**. Confirm that the same two characters appear
   online on both computers. There are four places including the host.
4. Disconnect the guest. After the slot goes offline use **Новый код**
   for that character. Paste the new code on the guest and choose
   **Вернуться**. The host keeps advancing one world and binds the
   original actor to a new input source. No level change is involved.
5. On the host choose **Сохранить и выйти**. Verify the displayed
   save under the configured game home's `coop` directory and the
   guest's disconnect notice. A failed manual save keeps the host
   running for a retry. Preserve the save's companion region directory.

The [menu](../launcher/app/src/screens/Coop.svelte) calls the launcher's
[control methods](../launcher/core/src/gothic_launcher/coop.py).
Each launcher owns one [helper](../Jivat/network/coopmain.cpp) via
private pipes. The host runs [one server GameSession](../Jivat/network/coopworld.cpp)
without a renderer. Guests receive periodic roster snapshots over UDP.
The package fingerprint covers the relative paths and contents of
the prepared game. The AI Bridge protocol is independent.

**Scope.** This is session management for the standalone Meadow game.
The lobby displays presence and connection state. It has no 3D client,
movement input, campaign selection, or saved-world browser. Re-entry
works during the host's session. There is no live host handover.
Closing the transport alone does not certify that a save was committed.

### Dedicated server

Enable `JIVAT_ENABLE_NETWORK=ON` and build only `jivat-server`. The
[server entry point](../Jivat/network/servermain.cpp) has no dependency
on the example game builder. Supply a prepared standalone package with
`mod.json` and world chunks separately. Run from a checkout with the
engine resources. Keep saves and logs outside the package. Its relative
file names and contents must match the clients' package fingerprint.

```text
jivat-server PACKAGE NEW_SAVE IPv4:PORT [--resume OLD_SAVE]
```

Choose a reachable LAN address and a free UDP port. The same endpoint
is used for listening and invitations. Use a supervisor with private
stdin and stdout pipes. Keep stdin open and continuously drain stdout.
The [shared runtime](../Jivat/network/coopruntime.cpp) runs the same
simulation and transport as the launcher host with four remote places
and no local player. The clock keeps advancing after the last departure.
Omit the executable to disable this entry point.

#### Access and diagnostics

- Parse lines starting with `COOP ` as JSON on stdout. Wait for
  `state=hosting` and send `INVITE 1 1` followed by a newline for
  character 1 and request 1. Use a new positive request number each
  time. Match the reply by `request`. Send its one-minute invitation
  and address privately to the intended player. Whoever holds the
  invitation can claim the character. A fresh code does not revoke
  an outstanding one. Invite character 2 with `INVITE 2 2`.
- Players join through the launcher. Each server roster reports
  `seconds`, participant `id`, stable `body` as a decimal string and
  `online`. Reconnecting during regional transit waits for the same
  body. If the guest times out, retry after arrival with a new code.
- Record stderr for startup errors, simulation time, roster changes
  and save outcomes. The roster and online masks use bit zero for
  character 1 through bit three for character 4. Never log stdout
  because it contains invitations. A startup failure exits nonzero.
  Check the package manifest, save compatibility and the UDP endpoint
  before restarting.

#### Stop and recovery

1. Choose an unused output path in a writable directory. Send `LEAVE`
   and wait for `closed` with reason `saved` and a successful exit.
   After `save_failed`, keep the pipes open, correct the filesystem
   problem or wait for a pending region transfer, then retry. EOF
   requests a final save without a retry opportunity.
2. Keep the last successfully published save together with its companion
   regional data. Pass that save as `--resume OLD_SAVE` and select a
   different, unused `NEW_SAVE`. The server validates the save header,
   package requirements and participant bodies. It restores ownership
   and world time with every player offline. Issue fresh invitations
   after the restart. Existing output files are rejected.
3. After an abrupt termination, recover from the last successful save.
   Changes since that save can be lost. There is no live host migration.

To check continuity, connect two guests, disconnect both, observe
increasing world time and invite them again. Compare body IDs before
and after. Stop and resume in a new process and reconnect in reverse
order. Repeat with the launcher host, excluding its own character
from the guest list. Check the original save stays unchanged and an
incompatible package is rejected.

### Joining a private game

On a LAN, use the host's reachable IPv4 address and UDP port. The host
must allow incoming traffic on that port. The invitation must advertise
the address the guest will actually use. The address alone grants no
access. Request a fresh invitation for the same participant to reconnect.

For direct Internet play the host needs a reachable public IPv4 endpoint.
Behind a router, forward the advertised UDP port to the listening computer.
Double NAT can require forwarding on both routers. Behind carrier-grade NAT
the player may have no control over the outer mapping. There is no built-in
relay, hole punching, automatic port forwarding or host migration.

The guest constructor rejects an invalid invitation with `std::invalid_argument`.
A local client startup failure raises `std::runtime_error`. After startup,
`Guest::tick` retains its terminal result so the menu can explain the outcome.

| Result | Meaning |
|---|---|
| `InvalidInvitation` | The transport reported an invalid or expired invitation. Request a new one. |
| `WrongProtocol`, `WrongPackages` | Match the game protocol and ordered package set before retrying. |
| `Full` | The host has no free connection slot. |
| `DisconnectedByHost` | The host closed this connection. The transport cannot confirm a world save or distinguish removal from shutdown. |
| `TimedOut` | No response arrived in time. A missed shutdown packet can also cause this result. |
| `Disconnected` | Another transport failure ended the connection. |

### Entity snapshots

Use a fresh [Publisher and Replica](../Jivat/network/replication.h) for each admitted
connection. Supply public poses with stable, nonzero `modkit::EntityId` values from
the authoritative world. The caller filters permissions before submission. A pose
has no inventory, dialogue, account, input or connection fields. Never reuse an ID
after destroying an entity. Returning to the area keeps the original ID.

For each viewer the publisher selects the nearest 24 poses within the supplied 3D
radius. Distance ties resolve by ID. The wire order is canonical by ID, independent
of distance. Three little-endian 32-bit words give the new sequence, the last
acknowledged base sequence and a bit mask of retained rows from that base. A zero
base means full replacement. Each new or changed row adds a 64-bit ID and four
signed 32-bit fields for x, y, z and yaw. Island uses centimetres and whole degrees.
Omitted rows disappear on commit. Each snapshot occupies 12 to 588 bytes.

Only acknowledge a snapshot after applying it. Repeat the acknowledgement with
each input. Both endpoints retain 16 frames. Losing the required baseline reports
acknowledgement zero until a full replacement arrives. An expired server baseline
also forces a full snapshot. The receiver rejects old and duplicate sequences
before applying any rows, including after a reset. Start a new connection before
the 32-bit sequence is exhausted.

Reliable channel 0 handles admission. Channel 1 carries replaceable packets of
1 to 1024 bytes in either direction. A second send before tick replaces the first.
`queuedBytes` measures pending application payload only. Drain receive after each
tick. The transport receive queue holds up to 16 messages. No offline game needs
a transport object.

### Movement histories

Each admitted guest receives a private [48-byte trailer](../Jivat/tests/island_owner_snapshot.h)
after the public snapshot. Twelve little-endian words carry the epoch, server tick,
last processed input (zero before the first), feet XYZ, yaw, vertical speed, water
depth, ground and jump flags, jump count and landing count. Only the owner gets
this state. Apply the public snapshot before committing a correction. The guest
returns its separate replication acknowledgement with the movement direction,
fixture tick, epoch, input number and redundant jump edge in ten bytes. Input
numbers restart at one after teleport. The host ignores old epochs and consumes
the repeated jump request once per player in this single-jump fixture.

[Prediction](../Jivat/network/prediction.h) keeps 64 contiguous commands with
their original step durations, just over one second at 60 Hz. Start a new epoch
from a trusted state after a teleport, body change or missing history. Stop
predicting if recording fails. Restore the owner's state from each newer
server tick and replay only steps after the confirmed input. A newer tick can
carry the same input number while the server keeps moving. Keep external effects
out of the movement step. Island restores vertical velocity, ground contact,
water depth and jump state as well as the transform. No dynamic world rollback
is performed.

[Interpolation](../Jivat/network/interpolation.h) retains 16 accepted poses per
remote body, matching the replication history length. Sample in server ticks.
It blends positions and the shortest yaw arc, holds endpoints and clears on
an epoch change. The UDP guests render six ticks (100 ms)
behind the fixture clock for remote bodies. This covers the usual two-tick relay
delay, transport scheduling and a missed update without waiting for the twelve-tick
outlier. On baseline recovery they start a new timeline. The 16 slots span more
than twice this delay at 60 Hz. The local owner responds immediately.

### Shared inventory

The [Phase 4 contract](../Jivat/tests/modkit_phase4_contract.cpp) maps an
admitted participant to a server actor. The [test package](../Jivat/tests/inventory/pickup/scripts/main.luau)
uses `world.transaction` for pickup and a fixed-price trade. Commands select
an action and a sequence. Only the server supplies actor handles, distance,
access, item identity, price and target state. Both actors must be active,
within 200 cm of the target and in the same access group. Opening the shared
chest grants access for that connection. Each player receives only their own
counts and gold through an addressed reply. The observer receives a denial.

The save-wide `tx:once` key includes the participant and sequence. A committed
receipt stores the action and its result, including refusals. Reusing the key
for another action fails. A replay returns the original result without reopening
the chest or recreating an offer. The offer binds both actors, the seller's
sequence and the sword's custom serial. Leaving cancels it. Only acceptance
moves the sword and both gold balances together. The stack UID can change.

Enable `JIVAT_ENABLE_NETWORK` and build `check-modkit-phase4` to include
[three UDP guests](../Jivat/tests/inventory_network.h). With networking off,
only the direct pickup and restored receipt checks run for this scenario.
The loopback fixture drains a simultaneous batch in participant order. Player
one takes the only sword. Disconnecting before acceptance preserves balances
of 10 and 50. A new sale for 20 leaves 30 each. Suppress the receipt after
commit, reconnect the buyer and repeat the command. The expected owner is
player two, with no second payment. The nine `M8` log rows show chest count,
player counts, player gold and reservation holder from the server.

This is a headless test package with one stock-holding actor as the chest,
one sword, two players and an observer. The single-digit sequences and fixed
targets are fixture-specific. It reloads the package ledgers against the same
world. It does not exercise a live save reload, interactive RPG menus or
crash recovery inside the adapter commit.

### Limitations

The transport does not provide host discovery, NAT traversal,
package digest generation or player persistence. The host supplies trusted IDs
and compatibility data. No player authority comes from the compatibility check.
The bounded view is for small scenes. Selection scans the supplied candidates.
Larger worlds need spatial preselection by the caller. The test command format
is private to the fixture. The fixture uses static scenery, synchronized clocks and
a single jump per guest. Its short input numbers are specific to this scenario.
At 120 FPS the 60 Hz owner repeats every other pose. Release protocol versioning
and 3D multiplayer windows remain outside this contract.

### Check

Configure Jivat with `-DJIVAT_ENABLE_NETWORK=ON`. For an offline build also set
`-DFETCHCONTENT_SOURCE_DIR_YOJIMBO=/absolute/path/to/the/pinned/checkout`.
Build target `check-network`. The [contract](../Jivat/tests/network_contract.cpp)
uses real loopback UDP sockets in one process with a 60 Hz simulation clock.
It checks missing invitations, mismatched revisions and packages, two simultaneous
guests, a full host, timeout and re-entry. The [relay](../Jivat/tests/network_impairment.h)
counts each direction independently. In each ten datagrams it holds the fourth
for twelve ticks, drops the seventh and duplicates the ninth. Other deliveries wait
two ticks. The check requires an observed reordering.

Build `check-replication` for lifecycle, lost baselines, visibility, stale packets
and priority. On Unix build `check-island-network` for the
[Island scenario](../Jivat/tests/island_network_test.cpp). The server
steps two Island capsules and a shared physics world at 60 Hz. Two child processes
join at ticks 0 and 60, send inputs, observe each other's movement, drop their
baselines at tick 210 and stop issuing forward input at tick 300. At tick 360 their last
remote poses must match the server exactly. Private socket pairs carry only
invitations, clock barriers and the final test result. Gameplay crosses UDP.

The relay counts UDP payload bytes observed at its input during the 360 ticks,
before simulated loss or duplication, including connection traffic. The host must
see a nonzero acknowledgement, a request for a full snapshot and a new nonzero
acknowledgement from each guest. Join time runs from the first scheduled
guest tick to the first applied snapshot. Recovery runs from reset to the first
restored remote pose. Durations use simulation ticks, independent of machine speed.
The test opens no window and measures no render performance.

### Visual demonstration

[Watch both Island clients](../reports/engine/2026-12-28-island-prediction/island-2797.mp4) (4.5 s, silent).

By default the clients run without graphics. To capture both views, set
`ISLAND_SHOTS_DIR` to an absolute, empty output directory when running
`check-island-network` on a graphics-capable Unix host. Use the shared queue
and its offscreen limits on shared machines. Leave the variable unset for CI.
Each [guest view](../Jivat/tests/island_network_view.h) uses its own device,
camera and Island scene. Each camera shows its locally predicted capsule
and the other guest sampled from the remote buffer. The red capsule belongs to
guest 0 looking uphill, the blue to guest 1 looking toward the sea. They start
1.9 m apart. They jump on ticks 108 and 165 respectively, reverse on ticks
150–188 and discard replication baselines at 210. The host teleports both on
tick 255. Both stop issuing movement on tick 300.
The first guest initially sees one entity and the late guest must receive both
IDs in its first valid snapshot.

Each output directory (`0` and `1`) contains 90 PNGs at 640×480 named by
simulation tick, from `90.png` to `357.png` in steps of three. Pair equal ticks
and play at 20 frames per second for 4.5 seconds of simulated time. Neither
camera follows a player. The renderer warms up before saving the first pair.

### Observed result

Linux Release, 360 ticks at 60 Hz with the impairment profile above. Both guests
matched the final authoritative public poses for themselves and each other.
The two-pose snapshot queue peaked at 108 bytes per guest.

| Guest | Join ticks | Recovery ticks | Position updates including first | Server to guest bytes | Guest to server bytes | Dropped / reordered / duplicated |
|---|---:|---:|---:|---:|---:|---:|
| First | 20 | 9 | 166 | 43,815 | 14,780 | 71 / 69 / 69 |
| Late | 19 | 8 | 171 | 37,143 | 12,450 | 59 / 57 / 57 |

The Linux Vulkan capture and the run without graphics returned identical counts.
Both players were visible in all 90 frame pairs. Median red and blue pixel
coordinates changed by at most one pixel from tick 318 to 357 in either view.

These values describe the loopback fixture. The acceptance checks use convergence
and actual delivery faults, without requiring identical packet counts.

### Prediction comparison

The same target runs the [motion matrix](../Jivat/tests/island_prediction_scenario.h)
on a static Island collision platform. A 60 Hz reference run drops forward input at
step 35, reverses at 61, jumps at 111, stops against an 8 m distant wall and
teleports at 240. Both modes use the same 20 Hz snapshots delayed by four or
ten input steps to model total RTT. This spans a short and a longer input
round trip with room for several outstanding commands. FPS is presentation
sampling frequency. These are simulation times, independent of GPU speed.
The matrix and UDP capture are separate checks.

| FPS | RTT ms | Start and reverse ms | p95 cm | Max cm | Held frames | RMS jitter cm |
|---:|---:|---:|---:|---:|---:|---:|
| 30 | 66.67 | 133.33 → 33.33 | 19.319 → 0.002 | 21.968 → 5.865 | 17 → 0 / 50 | 8.132 → 0.861 |
| 60 | 66.67 | 116.67 → 16.67 | 19.319 → 0.002 | 21.968 → 5.865 | 66 → 0 / 99 | 8.070 → 0.567 |
| 120 | 66.67 | 116.67 → 16.67 | 19.319 → 0.002 | 21.968 → 5.865 | 165 → 99 / 198 | 6.376 → 2.877 |
| 30 | 166.67 | 233.33 → 33.33 | 19.319 → 0.001 | 21.968 → 5.866 | 17 → 0 / 50 | 8.132 → 0.861 |
| 60 | 166.67 | 216.67 → 16.67 | 19.319 → 0.001 | 21.968 → 5.866 | 66 → 0 / 99 | 8.070 → 0.567 |
| 120 | 166.67 | 216.67 → 16.67 | 19.319 → 0.001 | 21.968 → 5.866 | 165 → 99 / 198 | 6.376 → 2.877 |

Each arrow goes from snapshot-only to prediction. Reaction ends at the first
frame moving more than 0.1 cm in the requested direction. Start and reversal
gave equal times. Correction is the 3D displacement on applying an update,
excluding teleport. For snapshot-only this includes normal movement between
updates. For prediction it measures the residual after replay. The 95th
percentile uses nearest rank. Held frames move less than 0.1 cm horizontally.
Jitter is RMS deviation of absolute horizontal travel from run speed divided
by FPS. Both use straight segments at steps 16–57, 76–87 and 106–150.
Every trace showed one jump event and converged after teleport.

## Plan and log

M5a (#2795) introduces private-session admission. M5b (#2796) adds
acknowledged pose replication and synchronized capture from two Island client processes.
M6 (#2797) adds owner reconciliation, buffered remote poses, a motion matrix and two-client capture.

M8 (#2799) checks shared pickup, private replies and trade retries over UDP.

M13a (#2806) distinguishes terminal guest outcomes locally. The two-bit admission decision stays unchanged.

M13a (#2806) connects the launcher to a private Meadow session, rebinds players and publishes the host save before shutdown.

M13b (#2807) separates the dedicated entry point and permits a world with no local participant.

M13b (#2807) restores the saved participant registry and world clock, reports stable body IDs and waits for returning actors during regional transfers.
