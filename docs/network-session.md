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

The opt-in Island fixture appends two little-endian 16-bit integers to each
snapshot, the server tick and the owner's last processed input frame plus one
(zero before any input). These fields cover the 360-tick scenario. Only an
accepted snapshot advances the input confirmation. This is separate from the
guest's acknowledgement of a replication baseline.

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
an epoch change. The UDP check probes six ticks behind the fixture clock and
starts a new epoch on baseline recovery. These are initial test settings.

### Limitations

This milestone does not define invitation delivery UI, host discovery, NAT traversal,
package digest generation or player persistence. The host supplies trusted IDs
and compatibility data. No player authority comes from the compatibility check.
The bounded view is for small scenes. Selection scans the supplied candidates.
Larger worlds need spatial preselection by the caller. The test command format
is private to the fixture. The correction check uses a local Island trace with
16 steps of delay, a reversal and one jump. UDP does not yet carry full owner
physics state. Capture still shows raw snapshots. Release protocol versioning
and interactive multiplayer windows remain outside this contract.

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

By default the clients run without graphics. To capture both views, set
`ISLAND_SHOTS_DIR` to an absolute, empty output directory when running
`check-island-network` on a graphics-capable Unix host. Use the shared queue
and its offscreen limits on shared machines. Leave the variable unset for CI.
Each [guest view](../Jivat/tests/island_network_view.h) uses its own device,
camera and Island scene. The only source of player transforms is the UDP
replica. The client holds the last drawn pose while recovering its baseline.

The red capsule belongs to guest 0, looking uphill. The blue capsule belongs to
guest 1, looking toward the sea. They start 1.9 m apart across the path. Guest 0
pauses input on ticks 120–173 and guest 1 on ticks 195–248. Both stop at tick
300. Delivery delay and simulation affect when motion stops on screen.
The first guest initially sees one entity and the late guest must receive both
IDs in its first valid snapshot.

Each output directory (`0` and `1`) contains 90 PNGs at 640×480 named by
simulation tick, from `90.png` to `357.png` in steps of three. Pair equal ticks
and play at 20 frames per second for 4.5 seconds of simulated time. Neither
camera follows a player. The renderer warms up before saving the first pair.

### Observed result

Linux Release, 360 ticks at 60 Hz with the impairment profile above. Both guests
matched the final authoritative remote pose exactly after stopping. Each guest
sent seven bytes of application input per admitted tick. The two-pose snapshot
queue peaked at 60 bytes per guest.

| Guest | Join ticks | Recovery ticks | Position updates including first | Server to guest bytes | Guest to server bytes | Dropped / reordered / duplicated |
|---|---:|---:|---:|---:|---:|---:|
| First | 20 | 9 | 136 | 25,431 | 13,775 | 71 / 69 / 69 |
| Late | 19 | 8 | 136 | 21,591 | 11,622 | 59 / 57 / 57 |

The first guest ran for six simulated seconds and the late guest for five.
The Linux Vulkan capture and the run without graphics returned identical counts.
Both players were visible in all 90 frame pairs. From ticks 132 to 174 the red
capsule moved at most one pixel on either camera while the blue one moved at
least nine. From ticks 207 to 249 the blue one moved at most one pixel while
the red one moved at least thirteen. Positions here are median pixel coordinates
of the red and blue regions. Both ended stationary and both remote poses matched
the authoritative world after the impaired link recovered.

These values describe the loopback fixture. The acceptance checks use convergence
and actual delivery faults, without requiring identical packet counts.

## Plan and log

M5a (#2795) introduces private-session admission. M5b (#2796) adds
acknowledged pose replication and synchronized capture from two Island client processes.
M6 (#2797) starts with input confirmations, Island movement replay and remote pose history.
