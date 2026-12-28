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

### Limitations

This milestone does not define invitation delivery UI, host discovery, NAT traversal,
package digest generation or player persistence. The host must supply trusted IDs
and compatibility data. No player authority comes from the compatibility check.
For #2796 use channel 0 for reliable ordered events and channel 1 for replaceable,
unreliable unordered snapshots. Bound individual game records to 1024 bytes including
their application header. Discard stale sequences and replace queued snapshots before
sending. Larger initial state needs bounded chunks and a resynchronization policy.
Those payloads and their queues are outside the admission API.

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

## Plan and log

M5a (#2795) introduces private-session admission. M5b (#2796) integrates two
independent island clients and measures state replication and recovery.
