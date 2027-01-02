# Gothic I coverage audit, 30 December 2026

[Reproduce the audit](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
for [#2916](https://github.com/kaifaty/GothicAI/issues/2916). The [final comparison](#stock-installation-comparison-2-january-2027)
covers the Russian Steam Classic inspection catalog. The base remains diagnostic.
This report contains aggregate counts only.

## Linux archive and script pass

The standalone build had no engine sources. The input included 16 archives and the compiled
script tree, without loose music and video. Two imports produced the same graph over 114,024
keys. No emitted link pointed outside that graph. Unresolved source requests were recorded
separately before edge insertion.

Each number below is the count found, written and read back for that type. Counts describe
selected logical records, not every copy in overlapping archives. The native pass uses SDK
readers and comparisons. The offline pass reads the catalog, checks payload paths and hashes
the entire output tree. Several keys may share a file.

| Area | Equal counts across the three stages |
| --- | --- |
| Source | 16 archives, 8 programs, 1 dialogue library |
| Levels | 5 worlds, 8 auxiliary scenes or presets, 504 terrain chunks, 20,746 placements |
| Components | 6,258 collisions, 1,646 interactions, 272 triggers, 3,643 waypoints, 5,046 edges |
| Geometry | 779 meshes, 7 static meshes, 2,043 materials, 1,800 textures |
| Models | 110 combined models, 130 skins, 92 skeletons, 52 morph meshes, 206 morph animations |
| Motion | 92 scripts, 2,859 clips, 2,167 events, 3,912 transitions |
| Actors and rules | 706 NPC definitions, 887 routines, 526 items, 31 spells, 549 effects, 5,487 rules |
| Story | 42 quest states, 2 mission instances, 1,533 dialogues, 48 guild symbols, 2 chapter symbols |
| Other symbols | 1,460 constants, 165 variables, 34,450 other symbols |
| Presentation | 243 interface definitions, 8 fonts, 7,360 output blocks, 7,344 speech files, 779 sounds |
| Missing inputs | 0 music tracks and 0 videos in this pass |

### Offline queries

- One item returned one mesh, two materials and two textures. One clip returned one hierarchy.
- One quest returned two actors, two items, five dialogue entries, 16 rules, one variable,
  eight constants, 19 output blocks and their 19 voices. All 16 direct lines from the independent
  sample matched by block, text and audio. The larger projection includes three more lines from
  another writer of the same state.
- The sample checker also verified the opening gate, three choices and 12 combinations of
  elapsed days, state and item availability. These checks cover one task, not all script paths.

### Limitations

This pass recorded 273 missing script resources (including music), 171 unresolved locations,
55 missing material textures, ten requested voices without a match, nine unresolved world
targets and two missing destination levels. Five other selected names had no reader. Music and
video were absent as families. Each diagnostic in the private audit carries its source and reason.
A failed lookup alone cannot distinguish absent stock data from an unsupported alias.

Counts of script symbols describe definitions. The importer retains programs and indexes guarded
calls, writes and returns. It does not execute the VM or reconstruct every dynamic inventory,
camp, journal, reward and overlay decision. Static quest detection uses named status assignments.
The catalog is for inspection only. Keep the issue open until missing coverage and dependencies
are resolved and the full result is verified.

## Full Windows installation

The same standalone sources built with MSVC and read the complete Russian Steam Classic
installation, including loose files. The offline check reproduced all three projections above.
The catalog contains 114,055 records. The following counts replace the corresponding rows
of the Linux pass. Other successful record counts were unchanged.

| Input | Found | Written | Read back |
| --- | ---: | ---: | ---: |
| Playable worlds | 5 | 5 | 5 |
| Auxiliary scenes and presets | 11 | 9 | 9 |
| Music | 23 | 23 | 23 |
| Video | 7 | 7 | 7 |

The raw audit groups two failed auxiliary reads under `world` because decoding stopped before
classification. One camera preset archive carried the save-game flag and one flare archive
used version zero. All five playable worlds passed. The music reader verified 22 distinct
payloads for 23 tracks. The video reader compared every decoded plane and PCM sample.

The full pass logged 415 unresolved requests or input failures. This includes the two archive
failures, 332 script bindings, 55 material textures, ten voice requests, nine world targets,
two destination levels and five unclassified names. These are occurrences, not necessarily
distinct missing files. The script count dropped by 112 with the additional inputs.
The result remains diagnostic and did not update a ready base.

## Classic source locations and presets, 31 December 2026

The first location reader recognized 661 of 5,605 calls. It expected the opening
parenthesis immediately after the function name. Allowing spaces and tabs recovered
the other 4,944 calls. On Linux an independent comparison matched all 5,605 tuples
of script path, line number, byte offset and dialogue block, including multiplicity.
Every target was an output block. A separate six-row scan accepted three literal
calls and rejected a different function, a variable followed by a quoted comment
and a string in the wrong argument. It recovered the valid row after the errors.

The partial Linux input lacks the flare archive. The importer now reports all 382
unbound placement requests in that case, even when the entire archive is absent.

The full Windows scan and offline check reproduced all three sample queries. The
catalog grew from 114,055 records in the original audit to 114,722 in the first
location pass and 119,666 after the parser fix. All emitted links resolved.

| Full installation | Found | Written | Read back |
| --- | ---: | ---: | ---: |
| Playable worlds | 5 | 5 | 5 |
| Auxiliary scenes and presets | 11 | 11 | 11 |
| Dialogue source locations | 5,605 | 5,605 | 5,605 |
| Splash screen | 1 | 1 | 1 |
| Ancillary metadata only | 3 | 3 | 3 |
| Music | 23 | 23 | 23 |
| Video | 7 | 7 | 7 |

The two recovered archives supplied eight cameras with 16 keys and seven flare
presets with 13 components. All 382 placement references matched. The scan indexed
16 routine destinations and five global effect operations. It retained 55 missing
texture requests alongside verified defaults.

The original 415 diagnostics became 5,353 in the first location pass and 409 after
the fix. The last count includes 155 missing script resources, 155 unresolved
waypoints, 23 missing particle effects, 55 textures, ten voice requests, nine world
targets and two destination levels. These are source occurrences. The catalog
remains diagnostic (`ready=false`). Next, trace the two largest groups against
the selected resource names and per-world point tables before adding any aliases.

## Resource and waypoint requests, 31 December 2026

The 155 script resource requests in the full scan refer to 142 distinct normalized
names. An independent directory scan read the file tables of all 16 stock VDFs
and checked loose filenames without relying on the mounted index. None of the
142 names was present. The launcher also contains an example mod outside the
stock data directory. It is excluded from the conversion.

| Requested resource | Occurrences | Distinct names |
| --- | ---: | ---: |
| WAV sound | 133 | 128 |
| MRM mesh | 10 | 7 |
| TGA texture | 10 | 5 |
| MDS animation script | 1 | 1 |
| SGT music segment | 1 | 1 |

The comparison also found no matching OGG, 3DS or MSH, compiled texture or MSB
alternative for the corresponding requests. Similar spelling alone does not
establish an alias. These counts describe the selected installation. They do
not establish which requests are used at runtime.

The original 155 waypoint requests included a spawn with an exact destination
in every entry of its daily routine. The assignment preceded inventory setup.
The importer now checks the item constructors and possible equipment callbacks
before following that assignment. The partial Linux scan gained one dependency
and retained all previous links. The original spawn argument is still visible.

| Remaining waypoint group | Occurrences | Distinct names within group |
| --- | ---: | ---: |
| Daily routines | 100 | 37 |
| Direct call graph from the five world startup functions | 2 | 1 |
| Outside that graph | 52 | 25 |

Of the 52 outside the graph, 51 belong to a test-level startup helper. Static
analysis cannot rule out indirect invocation. All unresolved occurrences remain
in the audit. The two requests in the world startup graph share one absent name.

A negative check on a private copy substituted an item with a script handler
in the armor argument. The scan kept the spawn unresolved and retained the
other 16 routine bindings. On the unmodified Windows installation all 17
bindings passed offline verification. All 119,666 records and the three sample
queries passed again, with no dangling emitted links. The 415 diagnostics in the
original full scan fell to 409 in the previous pass and 408 in this one. The
result remains diagnostic. Trace the repeated startup request against the
level's point definitions and the spawning NPC's initialization next.

## Missing resource consumers, 31 December 2026

[Reproduce the private usage report](../../../docs/asset-migration-converter.md#missing-resource-consumers).
The Windows audit still has 155 file requests for 142 distinct names. Count each
name once, giving an executed request precedence over a reference.

| Strongest evidence in this pass | Distinct files |
| --- | ---: |
| Sound requested by an executed game script | 2 |
| Reference or conditional lookup only | 11 |
| No matching consumer in this sample | 129 |

The standalone SDK VM ran the original Classic game and sound programs on Linux and
Windows. One missing WAV was requested on the final successful lock step. Failure,
a broken pick and partial success requested other sounds. A second missing WAV was
requested on first use of a quest document. Invoking its item callback again in the
same VM produced no sound. Repeating the Linux probe in a fresh process reproduced
the trace. An altered program hash stopped the probe before execution.

The eleven other candidates comprise four meshes and two textures linked from
definitions, two sounds named by six animation events, one conditional sound
variant, one sound used by eight effect fields and one music segment matching
four zones under a specific time and threat combination.

These are isolated script executions with a synthetic actor and intercepted host
calls. They do not prove that the player reaches the item, that the game client
opens a file or that audio plays. Unobserved files remain unresolved. The probe
does not change the catalog or the 408 diagnostics. Next, check the candidate
animation events and spell phases in a game session with resource logging.

## Speech table comparison, 31 December 2026

The [usage command](../../../docs/asset-migration-converter.md#missing-resource-consumers)
found 64 numbered speech WAV definitions among the 129 names without a confirmed
consumer in the previous pass. All 64 belong to one voice. The catalog contains
62 NPC definitions with an explicit assignment of that voice. All 129 entries
in its speech table lead through output units to available audio.

None of the 64 missing names has a corresponding speech field, table value or
output unit. Seven suffixes occur in 28 dollar-prefixed literal arguments to
speech helpers. One more occurs once as a bare literal. These sites establish
neither the speaker's voice nor a request for the missing WAV. Direct sound
requests and dynamic names remain possible outside this speech route.

The six VM cases and all 142 per-file records match the earlier pass. The 64
remain unresolved, along with 65 other names without a hit. Readiness stays
false with 408 diagnostics. A client trace is still needed for actual loading.

## Original client startup, 31 December 2026

The Classic mod executable started the base game with the original scripts in
a private copy. During world loading it reported two failed spawns for the
same NPC type and waypoint. The [client comparison](../../../docs/asset-migration-converter.md#classic-client-warnings)
found two candidate insertion sites in one startup helper. The log also showed
three failed attempts to load one particle shape mesh under different spellings.
The earlier audit had no missing file diagnostic for this shape.

Including shape meshes in the importer accounted for 17 nonempty assignments.
On identical partial Linux inputs, 14 links to five existing meshes were added
and three definitions referenced the missing mesh. The 119,633 records, earlier
links and three sample queries were preserved. The new comparison associates
the three load failures with three candidate definitions. It cannot attribute
a warning to a specific instruction or establish that a spell was cast.

The client crashed in the virtual file system after these warnings. The trace
does not establish the crash cause, playable world entry, swimming, attacks,
spell phases or audio playback. A separate launch of the standard executable
produced no trace. The next check needs a stable gameplay session.

The full Windows reimport passed offline verification, including five worlds,
23 music tracks and seven videos. Missing file requests increased from 155 to
158 because the audit now includes the three shape assignments. The two spawn
failures were already represented in the 154 unresolved waypoint occurrences.
There are 411 diagnostics in total, up from 408. Readiness remains false.

## Original client resource checks, 31 December 2026

### Getting past the startup crash

On this Classic installation, two window sizes failed in the virtual file
system just after world initialization. The next startup script call plays
the introduction. A private copy with an empty video search directory got
past that point. With the original video directory restored, changing only
`FixBink` from 1 to 0 in the copy's SystemPack configuration also got past
that point. The ordinary startup reached dialogue camera loading. Subsequent
developer runs reached the starting conversation with sound and music enabled.

This isolates the crash to the video playback path on the tested setup.
It does not establish a defect in the DLL itself. The converter changes no
installation settings. The test copy's SystemPack configuration was restored.

### What the client actually requested

The [offline comparison](../../../docs/asset-migration-converter.md#classic-client-warnings)
matched all 143 distinct missing script resource names across ten private
logs. The comparison used the catalog verified against the Windows audit.
Counts below give precedence to observations outside direct sound commands.

| How the lookup was triggered | Distinct files | Result |
| --- | ---: | --- |
| World loading | 1 | Three failed attempts to load a particle shape mesh |
| Triggered swimming animation | 3 | The wave loader tried all three consecutive variants |
| Nighttime encounter in a music zone | 1 | The music system selected its default segment |
| Explicitly started particle effects | 5 | The texture loader substituted the default texture |
| Inserted items and an NPC | 8 | Seven missing meshes and one missing animation script |
| Direct sound commands without a matching event in this sample | 125 | Failed WAV lookups |

Direct requests establish loader behavior only. They do not prove that all
these sounds occur during a playthrough. The isolated lock and document
callbacks remain separate evidence. An ice creature attacked in a separate
session without a matching attack WAV warning. The spell sound was tested
directly, without establishing that its charge phase requested it.

The camera loader also reported missing visuals for eight cameras and sixteen
keys. These warnings are outside the 143 script filenames. One item test
ended in a separate collision-related crash. Its earlier warnings were
retained and the remaining items were tested in shorter sessions. Neither
the new log evidence nor the additional variant reference removes a loss.
The audit remains unready with 411 diagnostics and 119,666 records.

## Default resources in Classic and the converted catalog (1 January 2027)

Compare the same installation's [client warnings](../../../docs/asset-migration-converter.md#classic-client-warnings)
with the catalog. Count distinct requested names across logs and deduplicate
assignments by script and bytecode offset. The warnings show that Classic
itself failed these lookups. Losing the requested files during conversion
alone cannot explain them.

| Classic substitution | Names | Literal assignments | Missing bindings reported |
| --- | ---: | ---: | ---: |
| Particle visual | 5 | 10 | 10 |
| Particle trail | 1 | 1 | 0 |
| Music segment | 1 | 1 | 1 |

The trail warning came from the same session as a missing particle visual.
The previous count of 143 covered names with missing bindings. The trail is
additional. Its assignment survived conversion, but the importer does not
track that field as a resource dependency. The audit still has 411 diagnostics
and 119,666 records. Both default candidates are present. None of these
assignments' scripts links directly to the corresponding candidate.

### Runtime comparison

- [Particle materials](../../../Jivat/common/graphics/material.cpp) request
  the sprite's albedo. A null result can prevent [emitter creation](../../../Jivat/common/world/objects/pfxemitter.cpp).
  [Trail and mark lookups](../../../Jivat/common/graphics/pfx/particlefx.cpp)
  use black on failure.
- [Zone selection](../../../Jivat/common/world/worldsound.cpp) tries other
  themes when a definition is absent. [Theme submission](../../../Jivat/common/gothichost.cpp)
  succeeds before the file loads. A missing asset can then cancel the current
  [music request](../../../Jivat/common/gamemusic.cpp).

This comparison uses source inspection for Jivat. The Classic warnings give
no replacement filename. Verify the selected bytes before adding fallback
links or claiming equivalent visuals or sound. Keep the audit unready.

## Trail and mark texture dependencies (1 January 2027)

A fresh Windows import and offline check preserved all 119,666 keys,
all previous links and all 411 previous diagnostics. The importer added
37 distinct script-to-texture links and five missing bindings for two
distinct filenames. The audit now reports 416 diagnostics and remains
unready. These are newly tracked references in the same installation.

To reproduce the comparison, group literal trail and mark assignments
by script. Check each filename against the compiled texture first, then
the source texture. Compare the resulting direct links as sets and the
missing bindings with their multiplicities. Empty values and the
extensionless strings `=` and `0` remain in the events. They are outside
the filename count. Their behavior in Classic was not established.

The [client comparison](../../../docs/asset-migration-converter.md#classic-client-warnings)
now matches all six previously observed texture substitutions to missing
bindings. One of the five new requests is the trail seen in the log.
The other four name a seventh texture without a matching warning in
the 16 logs. Static assignments alone do not establish use during play.

Both copies of the Classic executable contained the standard texture
and segment names as literal strings. Only one distinct printable
segment filename occurred in this check. This supports the two catalog
candidates but does not trace an actual file read. No fallback link
was inferred from a string match.

## Classic default resource probes (1 January 2027)

Three isolated Windows copies used the same client and startup settings.
Only the two controls changed resource availability. The original
installation and the imported catalog were left intact.

- **Reference.** Two of four requested particle effects reported that
  they started. The first request produced a default texture warning for
  the seventh missing texture. The second produced no additional warning.
  The other two commands did not confirm a start. The positive control
  reproduced the two splash warnings. The nighttime encounter reproduced
  the missing segment warning.
- **Without the default segment.** The client did not acquire game focus
  during the input window. No encounter was triggered. The log cannot
  establish whether Classic opened the candidate segment.
- **Without the compiled default texture.** Hiding one directory entry
  in the copied texture archive caused a fatal lookup naming the logical
  default texture during world loading. The client exited before any
  particle command. This confirms the global dependency. It does not trace
  which bytes were displayed by an individual effect.

The [offline log check](../../../docs/asset-migration-converter.md#classic-client-warnings)
keeps the fatal lookup separate from substitution warnings. Across the
reference and previous logs, all seven missing particle texture names
now have client evidence. These probes do not establish normal gameplay
reachability or equivalent rendering. No audit diagnostic was removed.

## Particle texture candidates and outstanding requests (1 January 2027)

The importer now preserves a verified default candidate on each missing
particle texture assignment. The original filename and diagnostic remain.
An older catalog may contain a script-level link for another reason.
Only the event annotation identifies a candidate for that assignment.

On the Windows Classic installation the offline check retained all 119,666
keys, all earlier links and the same 416 diagnostics. Fifteen assignments
(ten sprites and five trails) across seven missing names gained candidate
annotations. This added 14 distinct script-to-texture links. All fifteen
sites matched the archived client warnings by filename. The check covers
the direct, unindexed fields and ASCII asset names in this installation.
It does not establish that each assignment executed.

Repeat the full Windows import in a separate directory. Compare every key,
the previous link sets and the full list of diagnostics. Check that each
new edge targets the verified default texture. Replay the reference, zone
and particle logs with the [offline reader](../../../docs/asset-migration-converter.md#classic-client-warnings)
and compare the candidate on each site with the default available in the
catalog.

| Outstanding requests | Occurrences |
| --- | ---: |
| Waypoints | 154 |
| Script sounds | 133 |
| Material textures | 55 |
| Particle effect definitions | 23 |
| Particle textures | 15 |
| Meshes | 13 |
| Voices | 10 |
| World targets | 9 |
| Destination levels | 2 |
| Animation script | 1 |
| Music segment | 1 |
| **Total** | **416** |

These counts include repeated lookups and original client failures.
There are 145 distinct missing script filenames across the sound, particle
texture, mesh, animation script and music rows. The music default remains
unconfirmed. Direct sound probes do not establish normal gameplay use.
The quest sample also needs an exact check of the three additional output
blocks from another handler of the same state. Keep readiness false.

### Music segment candidate

In a separate Classic copy, the first observed access conflict on the
default segment coincided with the client's missing segment warning during
a nighttime encounter. A nighttime reference segment had already triggered
the observer. A daytime comparison segment did not. The file notification
does not identify the reader or confirm playback. A second copy without
the default did not reach the same encounter because console input went
to the game interface. This provides no evidence about omission.

The importer now links a verified default segment on a missing direct
theme file assignment. It keeps both the request and its diagnostic.

### Quest repayment and unresolved routines (1 January 2027)

Run the [offline check](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
on the existing Classic import. Compare the selected quest with the 16 lines
from the independent sample. For the other three, read the converted library
at the original block positions in call order. The first call is unconditional.
The other two split at 100 units of ore. Only the branch with enough ore marks
the state obsolete. Check all 19 voice targets against the message filenames.
This verifies stored dependencies and guards without executing the quest.

For the 100 unresolved routine calls, match a literal daily routine assignment
to a linked function index in the same program. Cross-check each owner against
literal NPC insertions in the world startup graph. Count a shared routine once
per failed request. The graph includes guarded calls and excludes indirect ones.

Three NPCs with startup insertions account for five requests at three absent
names. Two names differ from existing world points by a letter or separator.
The guard post has multiple plausible neighbours. Similar spelling cannot
establish a destination. Preserve all requests and avoid redirecting movement.
The two startup failures observed in Classic concern a separate spawn.

### Classic route observations (1 January 2027)

On a private Classic copy, move the player near the previous activity
before the schedule boundary. Set the clock before the transition and
let game time advance through it. Keep the observer still. Do not insert
or reposition the NPC. Capture the window, zSpy log and separate menu
saves. Verify a fresh world save for each sample. Match the packed world
transform by NPC instance and compare the saved script waypoint with
the schedule. Read game time from the save metadata. Exclude zero
transforms from positional comparisons.

| Transition | Evidence from the original client |
| --- | --- |
| Afternoon seating | The actor moved about 5.4 m between 16:53 and 17:05. At 17:01 and 17:05 the saved request still named the missing point. Even the closer sample was 5.6 m from the similarly named bench. |
| Evening campfire | Between 17:56 and 18:04 the saved request changed to the missing name while the actor remained within 3 cm of the earlier position. The player was near the doorway, which may affect movement. |

Both actors produced explicit route failures. These samples do not
establish a continuous path or an automatic spelling correction. The
[client comparison](../../../docs/asset-migration-converter.md#classic-client-warnings)
keeps the original line numbers and all candidate intervals. It does
not infer execution counts from repeated warnings.

The five matching warnings project to three candidate entries across
two actors. A conversation interrupted the morning comparison and the
guard observation. Later copies repeated the last world save. The guard
had the missing script waypoint but only zero transforms in the fresh
samples. Neither a nearby character on screen nor the absence of a log
warning identifies the guard's position.

### Guard and morning follow-up (1 January 2027)

Start a fresh Classic game with the guard check first. Use the same
procedure above and reset the clock between comparisons. Check ten
distinct world saves in five pairs. Distinguish objects in the saved
world tree from records in the subsequent NPC list.

| Observer location | Game time | Saved evidence |
| --- | --- | --- |
| Candidate posts | 22:54 to 23:05 | A different guard had a position within 6 m of a candidate post in both saves. |
| Dam near the startup location | 06:54 to 07:04 | The target guard still had no usable position. |
| Near the world origin | 22:55 to 23:05 | The zero transform persisted even with the player nearby. |

In all ten saves the target guard appeared in the NPC list with the
missing request and a zero transform. No matching route warning appeared.
This leaves both movement and post selection unknown. Check whether the
guard enters the active world before trying to reconstruct a route.

For the morning activity, the actor appeared in the world tree and
switched to the missing request in both pairs. Combat disturbed the
indoor observation (06:57 to 07:05). Repeat outside (06:56 to 07:06).
From the same starting position, the two displacements were 7.4 m and
7.2 m. The endpoints were 2.8 m and 3.0 m from the similarly named
point. The session logged three route warnings for this request.
Neither the endpoint agreement nor the warnings establish arrival or
which path the actor took. Keep all 154 waypoint diagnostics open.

### Reviewed routine corrections (1 January 2027)

Compare the [routine projection](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
with the unmodified index. Two Classic catalogs (119,633 and 119,666 records)
gave the same three edits at two absent names. The original graph, counts
and losses matched the earlier reports. The target points have two and
three incident edges respectively. A legacy query returned both corrected
calls for the shared target. Offline check rejected a changed destination.

The full index has no playable Jivat consumer. For a behavioral check,
mirror the projected arguments into the three corresponding string
constants in a separate Classic copy. Leave the installed game untouched.
Start a new game, set the clock before each transition and let it advance.
Match fresh saves by actor instance, script waypoint, current state and
3D distance to the corrected point. Exclude stale and incomplete copies.
The earlier unmodified sessions above provide the controls.

| Activity | Observations with the corrected requests |
| --- | --- |
| Afternoon seating | Distance fell from 10.70 m at 16:51 to 2.39 m at 17:04. A repeat near the bench went from 10.69 m at 16:54 to 2.40 m at 17:09. The seating state was active in both final saves. |
| Morning standing | Distance fell from 10.06 m at 06:53 to 1.40 m at 07:05. The actor changed from sitting to the scheduled standing state. |
| Evening campfire | With the player at the doorway the actor waited 6.92 m away. With the doorway clear the distance fell from 9.57 m at 17:50 to 1.41 m at 18:07 and 1.39 m at 18:13. Both final saves reported a generic standing state. The nearest seated figure cannot establish the target actor's activity. |

All three saved requests changed to the reviewed destinations. The
session logged no NPC route failures. An unsuccessful console jump by
the observer generated a separate missing-point warning. Sampling times
and player positions varied. These checks establish destination selection
and approach, not the exact path or a completed campfire interaction.
Keep the 154 original waypoint diagnostics, including the ambiguous guard
post, and leave the full audit unready.

### Paired posts and startup insertions

The two guards share a startup location, passage assignment and shift
boundaries. Both shifts of the second guard refer to the numbered second
post. The unnumbered post has no other routine claim. Both posts connect
directly to the same junction. In ten unmodified Classic saves the first
guard had zero coordinates, no active state and no entry in the world
tree or spawn queue. A pending guard state alone did not establish presence.

Mirror only the four new literal edits in a private Classic copy. At
22:53, 23:05, 06:54 and 07:05 both guards were in the world tree with
active passage routines at distinct posts. Horizontal error was under
1 cm for each guard. The second guard kept the original post. The clock
was advanced for sampling around each shift boundary. These snapshots
verify placement and activity, without measuring continuous travel.

A separate startup sequence inserts four creatures at one point and two
at a missing name. The reviewed spelling identifies a directly connected
second point also used by a quest condition. Keep all 154 original waypoint
diagnostics and `ready=false`. The projection now corrects five routine
calls and two insertions. The original graph and payloads stay unchanged.

### Routine changes after startup (1 January 2027)

Compare the [offline binding summary](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
with the private catalog. Follow linked calls from imported world startup
functions and from 1,533 dialogue information handlers, including explicit
choices in the latter graph. The scan resolved 119 literal routine changes,
102 of them from the dialogue graph, including a chapter transition.

Of 100 original routine waypoint requests, five already have reviewed
corrections. Another 26 come from 13 alternate schedules with two entries
each. A single helper switches all 13 actors to inactive schedules that
request the same absent name. Neither that helper nor the corresponding
group insertion helper occurred in either graph. No direct dialogue path
to a failed waypoint call was found. Keep the 26 requests visible and
avoid assigning a physical location on this evidence.

The remaining 69 routine requests have no matched literal exchange or
reviewed correction. Of 54 non-routine requests, two have reviewed fixes,
51 occur in one test-level helper and one in another function outside
the startup graph. These are static counts. Indirect invocations, including
changes addressed to the current speaker, remain unverified in the client.

### Current speaker and original saves (1 January 2027)

On the 119,666-record Classic catalog, 113 direct routine changes name the
current actor. The [offline check](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
matched 95 calls in response handlers and 16 in explicit choices to 34
speakers and 81 distinct routines. Two calls in a shared helper lack a
direct dialogue owner. None of the matched routines accounts for a missing
waypoint request. Keep all seven reviewed corrections unchanged.

Read ten distinct world saves from one unmodified Classic session. Match
the actor by instance symbol, then compare the saved current routine with
both the initial assignment and the dialogue targets. For each match, check
the saved script waypoint against the target routine's activity arguments.

| Per save | Actors |
| --- | ---: |
| Unique instance in the saved world | 25 |
| No unique match in this world | 9 |
| Current routine matches a dialogue target and contains the saved waypoint | 11 |
| Of those, also matches the initial assignment | 10 |
| Of those, differs from the initial assignment | 1 |

The same actor held the noninitial routine throughout the ten snapshots.
These observations confirm saved assignments. They cannot establish which
call ran or when the change occurred. No new game session was required.

### Stage-specific speakers in a shared helper

The last two current-speaker exchanges occur in the same function. Five
dialogue callbacks assign a stage before calling it. Three choices enter
the first stage with one speaker. The middle stage changes no routine.
A different speaker enters the final stage. Counting each exchange site
once gives 113 resolved calls, 35 speakers and 83 target routines in the
[offline check](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit).

The first stage assigns five distinct routines. The final stage makes
five assignments to four actors. The current speaker receives the same
routine again through a literal reference. The first speaker receives
no reset from that branch. All nine distinct routines have resolved
waypoint references. This is a script observation, insufficient evidence
for changing the original assignments. The seven reviewed waypoint
corrections and original diagnostics are unchanged.

### Classic check after the ritual (2 January 2027)

Compare the [ordered assignments](../../../docs/asset-migration-converter.md#gothic-i-coverage-audit)
with the saved current routines and script waypoints of five actors.
All ten original control saves preceded the ritual. In an isolated copy
of one save, set the five ritual routines and destinations, the stage
immediately before the final conversation and the prerequisite dialogue
flags. Keep the final conversation untold. Use the original Classic client
and unchanged script program. Save after loading to verify the setup.

Move the player to the second speaker and let the original dialogue run.
The player was attacked in the chapel. The first attempt reloaded the
setup save, so exclude that duplicate. On the repeat, verify a fresh
world save, the final dialogue flag and the transition from stage 5 to 6.
Revive the player and leave the chapel using the console. Set the clock
for two further samples, reloading the midday save before the last one.

| Save | First speaker | Second speaker | Other three actors |
| --- | --- | --- | --- |
| 22:58 before the conversation | Ritual | Ritual | Ritual |
| 23:21 after the conversation | Ritual | Normal | Normal |
| 12:03 away from the chapel | Ritual | Normal, different waypoint | Normal |
| 21:02 after reload | Ritual | Normal, evening waypoint | Normal |

The last assignment per actor predicted the saved routine in each case.
The first speaker kept the upper chapel waypoint. This verifies the final
transition under prepared conditions. It does not establish physical travel,
the result of a full playthrough or whether a later quest resets the routine.
Keep the source behavior intact.

### Restore the ritual leader's routine (2 January 2027)

The original final conversation restores the current speaker through
`SELF`, then restores the same actor again by explicit lookup. Redirect
only that lookup to the first speaker in the offline projection. Keep
the original catalogue and program for comparison. An exact match on
the helper events and resolved actors and routines is required.

Compared with the preceding reader, one of 119,633 rows changed. Its
lookup, local store and exchange now agree. The five distinct actors
entering the ritual each receive one normal routine on exit. The other
rows, including the later chapter transition, are identical. The older
audit still verifies, with seven waypoint corrections and one exchange
correction applied on read. The diagnostic catalogue remains non-playable.

### Matching loader warnings to consumers (2 January 2027)

The full private catalogue still contains 119,666 rows and 416 diagnostics.
The reader reproduced the stored audit. It found 12 literal audio call sites
for 11 missing filenames, including two possible callers of the same
meditation recording. A single warning cannot identify which caller ran.
Keep the computed lock interaction in the separate VM evidence.

In one isolated Classic session with sound enabled and music disabled,
no direct sound commands were used. Compare the loader line numbers with
the action markers and frames from the same run.

- Entering the temple grounds near meditating actors produced a missing
  wave at line 124. It recurred at lines 8652 and 8653.
- Picking up a spawned book and opening inventory produced no matching
  warning. First reading opened the page and produced one at line 126.
  A second reading produced no further warning. Caching remains possible.
- With the dialogue prerequisite prepared in a copied save, choosing
  silence in the first conversation produced a missing voice lookup at
  line 2442. The option disappeared. Silence may be intentional.
- Forcing a spawned creature's attack animation under player control
  raised its arms and produced the predicted wave warning at line 2405.
  The earlier AI attack did not confirm that request.

The lock interaction showed a broken pick. Successful unlocking remains
unverified. Five test-character lines and three preaching lines have
literal callers without matching playback evidence in this run.

The audit separates 23 unresolved particle requests for seven names.
Four names look like filenames. Matching stems in the compiled texture
and mesh collections cannot establish particle behavior. The 55 material
texture diagnostics refer to 28 names. No matching default texture
warning established their substitution in the reviewed logs. Trace the
actual effect and material consumers before accepting any replacement.
All diagnostics remain in place and the catalogue stays non-playable.

### Successful opening and spell charge (2 January 2027)

Two isolated Classic sessions used sound with music disabled. The first
produced a save before the attempt, then lost focus during reload. Start
a fresh client from that save. No direct sound commands were used.

- The box was locked in the first save. After a successful turn sequence
  the lid opened and the contents appeared. A new save recorded the
  same box at the same coordinates with its locked flag cleared. The
  loader log stayed at 128 lines throughout the successful interaction.
  The VM case exercises a sound request for supplied arguments. This
  opening produced no matching missing-wave warning. Keep the discrepancy
  open because a log alone cannot rule out caching or different arguments.
- Pick up a spawned charged spell scroll, equip it and draw it. None of
  these actions produced the charge warning. The first attempt was
  interrupted. On the next attempt with a target in focus, the log had
  176 lines before holding the cast input. Line 177 reported the missing
  wave before the first held-input sample. Frames show energy gathering
  in the player's hands and the projectile travelling away. This confirms
  a gameplay request previously observed only by direct sound command.

The same filename maps to four sound definitions and eight literal
assignments in the visual effects program. Preserve all candidates.
The warning cannot establish a specific assignment or audible playback.
The full catalogue still reproduces 119,666 records and 416 diagnostics.

### Forced material and voice lookups (2 January 2027)

The full audit reproduced 119,666 records and 416 diagnostics. The
`usage` report traces 28 missing texture names through 55 materials to
37 owners (12 models, 11 skins, seven morphs and seven meshes). Each
material links to a default texture with an available payload. Five skins
have incoming links from an animation script. The other 32 owners have
no recorded incoming links. No resolved item selection included these
materials. Dynamic selection by name remains possible.

A baseline of 36 earlier Classic logs had no matching material substitutions
or missing-wave warnings for the eight remaining voices. For a controlled
probe, use an isolated copy with sound on and music off. Change only the
copied game script program. Keep the output library, effect programs,
models, textures and client executable intact. Restore and compare the
program and settings after exit.

- Redirect the entry and loop of a populated daytime activity to the
  original test dialogue handler and preaching loop. Keep the random
  branches intact. The client requested all five test lines in sequence
  (lines 125–129) and all three preaching variants (131–133). The script
  scan found no direct call to the preaching schedule helper or direct
  spawn of the test speaker. Ordinary story activation remains unverified.
- Assign 17 representative visuals to items and five skins to test
  characters with their armor override cleared. Load the world and insert
  the test instances. The client reported default texture substitution
  for 27 distinct names, matching 54 candidate materials. One warning can
  match multiple materials. The remaining skin texture had no matching
  warning. The log does not identify the replacement file.
- Request all seven unresolved effect names through the particle console.
  Both a known definition and an invented absent name received the same
  start acknowledgement. A positive control produced two known texture
  warnings (178–179), excluded from the material count. Testing two spell
  scrolls did not establish which particle definitions loaded. Keep all
  23 unresolved requests until the visual paths can be distinguished.


## Stock installation comparison, 2 January 2027

Repeat the full import in a new directory. Run `sources` on the unmodified installation,
then run `check` without an installation argument on both directories. Compare the raw
graph, file hashes, counts, examples and diagnostics in the two private audits. Compare
corrections with the same reader since older audits predate the corrected projection.

Both Windows imports produced 119,666 records and 144,487 ordered links. The graph
digests and all 18,445 file hashes matched. All recorded categories with payloads
or inline records had equal found, written and reread counts. No category failed,
no payload was missing and no emitted link lacked its endpoint. The three
[offline queries](#offline-queries) matched, including all 19 dialogue blocks and
their recordings for the quest. The original graph retains the source arguments.
The current reader applies five routine edits, two spawn edits and one exchange edit.

The separate file table walk verified all 16 archive hashes and matched 14,111
logical filenames to records in both directions. Counts below are equal for input
names, written records and readback. The comparison groups speech with sound and
worlds with auxiliary scenes. It counts compiled variants once and treats music
styles and banks as segment inputs. Loose files were compared by name.

| Selected family | Count |
| --- | ---: |
| Audio | 8,123 |
| Clips, motion scripts | 2,859 + 92 |
| Textures, meshes, static meshes | 1,800 + 779 + 7 |
| Skins, combined models, skeletons, morphs | 130 + 110 + 92 + 52 |
| Worlds and auxiliary scenes | 5 + 11 |
| Programs, dialogue library | 8 + 1 |
| Tracks, videos, fonts, splash | 23 + 7 + 8 + 1 |
| Ancillary records | 3 |

The separate index check matched 46,131 program symbol indices, 20,746 placements,
3,643 points, both endpoints of 5,046 routes, 7,360 dialogue blocks with their
voice bindings and 5,605 source offsets. The first offset check mistook the blank
separator after each four-line entry for another record. The corrected check
preserves byte offsets across separators. Synthetic cases reject a missing file,
a false absence with a compiled counterpart, missing output locations and reversed
endpoints between identically named points.

Both imports retained 416 requests without exact source matches. File lookup
accounted for 163 script requests, 55 material textures, ten voices and two level
destinations. Index lookup accounted for 154 waypoint requests, 23 particle
definitions and nine scene targets. These counts describe requests before fallback
or correction. Each has a source and reason in the private audit. No missing
request was discarded or filled with an invented dependency.

This comparison covers the selected stock installation, the indexed namespaces
and the recorded requests. It cannot establish every dynamic lookup, normal story
reachability or fallback behavior. The diagnostic import still exits with code 2
and `ready=false`. It never replaces a playable base.
