# RSS Jivat on Ryzen: free blocks glibc

The accumulation creates **rebooting the World (`load`  `GameSession`/`World`)**: the game-free memory remains resident in the arenas glibc. The visible stage of wave preparation is on **`save`: +256,004 MiB**. When downloading simultaneously, an anonymous pile grows and RSS of NVIDIA displays drops, so total `VmRSS` hides most of the accumulation until the next save.

Reference measurements: Ryzen 3950X, RTX 3080, Linux 7.0.0-38, glibc 2.43, NVIDIA 615.71.09.  `RelWithDebInfo` engine, window 640×360; SHA-256 source `0b5309fb2cbe44a64c732847995343af5dc084fa28395cb9d544990846173e16`. `LLM=fake`, the new game is without body URL and P30. In diagnostic runs, the engine source and P30 service did not change. The implementation of repair and its acceptance are described below.

## Phase and step

Each phase is a separate game, eight cycles. Below the median of the 3–8 cycles, MMB. `VmRSS` and `RssAnon` from `status`, the remaining columns - change RSS group `smaps` round-end. Column medians are considered independent.

| Phase | ΔVmRSS | ΔRssAnon | `[heap]` | Other anonymous | `/dev/nvidia*` |
|---|---:|---:|---:|---:|---:|
| `save` | +0,004 | +0,004 | 0 | +0,002 | 0 |
| `load` | +231,293 | +231,295 | 0 | +231,297 | 0 |
| `spawn` | +0,619 | +0,525 | +0,408 | +0,117 | 0 |
| `teleport` | +0,018 | +0,018 | 0 | +0,014 | 0 |
| `wave` | +265,562 | +263,746 | +0,002 | +260,320 | −1,000 |

`/dev/dri/*` and memfd/shm doesn't accumulate RSS. Swap in all dimensions is zero. Small stature `spawn` consistent `WorldObjects::npcRemoved`: remote NPC persist until the destruction of the world; it's a different scale.

All right **42 step `wave` × 8 cycles** - [wave-steps.csv](wave-steps.csv). Brief table of the median:

| Step | ΔVmRSS, MiB |
|---|---:|
| `player_goto_refuge`, `heal`, `player_equip`, `player_draw_weapon` — each | 0 |
| `save` | **+256,004** |
| `insert_bandits` | +0,012 |
| `bandit_attributes` | 0 |
| `bandit_{1..4}_{skip_important,npc_goto_arena,start_activity,check,draw_weapon,npc_goto_spread}` — each 24 | 0 |
| `bandit_{1..4}_position` — each | 0 |
| `teleport_to_bandit` | +0,004 |
| `B_ATTACK` | 0 |
| `combat_10s` | +1,418 |
| `escape_refuge`, `remove_bandits` — each | 0 |
| `load_wait_world` | +19,682 |
| `load_settle_3s` | −19,990 |

 `save` 's stage composition: **RssAnon +0,004, RssFile +128, RssShmem +128 MiB**. Code goes through `MainWindow::saveGame` → `Renderer::screenshoot` → `Device::readPixels`.  `load_wait_world` RssAnon rises at **257,582 MiB**, while RssFile/RssShmem falls at around 117/118 MiB. This explains the masking of growth loading in soak. These are the medians of individual components, their sum does not have to coincide with the median `VmRSS`.

Additional `smaps` images under jemalloc confirmed the temporary NVIDIA:  2, `save` 178,36 MiB → `load_wait_world` 60,36 MiB;  3 — 176,36 → 58,36 MiB. At the end of the cycles, this group does not grow. Retained memory is in **other anonymous displays**, not in the accumulation of device pages.

## Who holds the memory

First, complete `wave` under jemalloc without a profile is performed  `load` with jemalloc 5.3.0 (`prof:true,prof_accum:true,lg_prof_sample:19`), dumps after 2 cycles and 8. Another `load` under glibc took `malloc_info`/`mallinfo2` and made a single `malloc_trim(0)` after measuring the eighth cycle.

| Check, 8 cycles | Result |
|---|---|
| `wave`, glibc | median +265,562 MB/cycle; RSS  2 → 8: 1777,95 → 3052,22 MiB |
| `wave`, only `LD_PRELOAD=libjemalloc.so.2` | median −0,703 MB/cycle; 1177,43 → 1177,67 MiB |
| `load`, jemalloc + profile | median −1,943 MB/cycle; `stats.allocated` 761,770 → 762,204 MiB (**+0,434**) |
| `load`, glibc, cycle 2 → 8 |  1338,930 → 2543,367 MiB; freely 747,801 → **1919,940 MiB** |
| Same, alive `uordblks + hblkhd` | 692,270 → 692,565 MiB (**+0,294**) |
| After `malloc_trim(0)` | RSS **2859,020 → 1316,344 MiB**, return **1542,676 MiB**, 0,185 s; RssFile/RssShmem changed |

Number of arenas - 55 → 56: increasing capacity and residence of free blocks of existing arenas. After trim, address arenas remain, but free pages are no longer resident. This is the retention by an allocator, not a living object of the world the size of 258 MiB.

`jeprof --base` gives a selective estimate of the difference of the live heap +13,804 MiB;  `mallctl stats.allocated` above shows +0,434 MiB. The total discharge between the dumps is about 9,48 GB: the world every time builds geometry, physics and objects. Examples of **profile-stack**, volumes in six downloads:

```text
World::World::{lambda#2}
  → PackedMesh::PackedMesh → packMeshletsLnd → Meshlet::flush
  → std::vector<Resources::Vertex>::resize          360 МиБ

DynamicWorld::DynamicWorld → CollisionWorld::CollisionWorld
  → CollisionWorld::Impl::Impl → JPH::TempAllocatorImpl  192 МиБ
```

First resize — [packedmesh.cpp:117](../../../Jivat/common/graphics/mesh/submesh/packedmesh.cpp#L117), Jolt 32 MiB World Reserve — [collisionworld.cpp:346](../../../Jivat/common/physics/collisionworld.cpp#L346). These are sources of large re-discharges; the released blocks are held glibc. [Excerpts jeprof](heap-profile.txt), [ten largest stacks](allocation-stacks.txt), [allocator](allocator-stats.csv).

## Phase rerun

```bash
for phase in wave save load spawn teleport; do
  SCENARIO=memprobe LLM=fake MEMPROBE_PHASES="$phase" MEMPROBE_CYCLES=8 \
    E2E_MAX_FPS=0 TIMEOUT=1200 RYZEN_LOCK_WAIT=14400 RYZEN_DISPLAY_EXCLUSIVE=1 \
    LOG_DIR="$PWD/.ryzen/memprobe-$phase" scripts/ryzen.sh e2e || break
done
```

Status removed after team confirmation and 0,5 for personnel; additional pauses correspond to phases. `GAME_EXTRA_ENV` takes a separate `NAME=value` per line and acts only on the game. For simple control: `GAME_EXTRA_ENV='LD_PRELOAD=/usr/lib/x86_64-linux-gnu/libjemalloc.so.2'`. For dumps, a temporary preload stream with `mallctl("prof.dump")` is used, for glibc - with `malloc_info`/`malloc_trim`; `MEMPROBE_CYCLE_PAUSE=5` leaves time for the picture. Assistants don't change the engine. When symbolizing PIE, the path of the binary should coincide with the `MAPPED_LIBRARIES` dump – here it is a binary of the common cache Ryzen.

On the version with the repair, page return is enabled by default. `GAME_EXTRA_ENV='JIVAT_MALLOC_TRIM=0'` turns it off for comparison; the initial measurements without repairing above were not restarted.

Checks: **8  64 cycle, 8 results `done`, 0 script errors**;  import and `bash -n` are required.  pytest and e2e regression failed to start. The original JSONL and dumps remain locally in the `.ryzen/memprobe-*`; transferable data of all cycles – [cycles.csv](cycles.csv), all groups – [smaps.csv](smaps.csv), medians — [summary.csv](summary.csv).

## Fixing: Returning Pages After Downloading the World

 `Gothic::finishLoading()` adds `malloc_trim(0)` after `game = std::move(pendingGame)`, releases boot textures and `onWorldLoaded()`. By this time, the download stream has been completed and the old session has been destroyed. The type of operation is remembered in `implStartLoadSave`: trim is performed only after a successful download, including a new game and a change of world. Save and download errors do not cause it. `JIVAT_MALLOC_TRIM=0` switch off; each call writes duration in MS. The new code, field and `<malloc.h>` are closed to `#if defined(__GLIBC__)`, so on Apple clang they are excluded from compilation.

After the merger of `origin/main` and (`34b89009`) repair, two separate games were played on the same Ryzen  `load` and `wave`, eight cycles each, `LLM=fake`, no preload and body URL. `RelWithDebInfo`,  640×360, `E2E_MAX_FPS=0` window retains the conditions of the initial measurement after the FPS limit appears in the main. SHA-256 source-engine: `d2e4674c73faa391655678fa3a7f2e1be03746e30c5202c780e92719ba7a64da`.

| Phase | ΔVmRSS to, MiB/cycle | ΔVmRSS after, MiB/cycle | RSS after the 2 cycle, MMB | RSS after the 8 cycle, MMB | Trim: median, ms | Trim: maximum, ms |
|---|---:|---:|---:|---:|---:|---:|
| `load` | +231,293 | **+14,338** | 1224,242 | 1300,445 | 34,592 | 43,902 |
| `wave` | +265,562 | **+13,859** | 1213,945 | 1334,176 | 35,486 | 40,553 |

ΔVmRSS is the median of cycles **3–8**.  trim time – eight reboots of each phase; the first challenge in a new game is excluded from this statistic (5,387 sm `load`, 4,897 sm `wave`). Each game has exactly nine lines of trim: a new game and eight downloads.  `load` 's early save and eight `wave` saves didn't give extra calls.

| Phase | Median ΔRSS `[heap]`, MiB | Other anonymous | `/dev/nvidia*` | The other groups, each |
|---|---:|---:|---:|---:|
| `load` | +0,057 | +26,467 | −2,000 | 0 |
| `wave` | +0,080 | +11,494 | 0 | 0 |

Media groups of `smaps` are considered independent; the sum of the data is not required to match the median `VmRSS` from the individual image `status`. Residual growth is seen in the tables; **both phases passed the threshold ≤20 MB/cycle from the first correct run**. Full values: [16 cycle](fix-cycles.csv), [112 lineage smaps](fix-smaps.csv), [18 challenge trim](fix-trim.csv), where `load_index=0` is a new game.

```bash
for phase in load wave; do
  SCENARIO=memprobe LLM=fake MEMPROBE_PHASES="$phase" MEMPROBE_CYCLES=8 \
    E2E_MAX_FPS=0 TIMEOUT=1200 RYZEN_LOCK_WAIT=14400 RYZEN_DISPLAY_EXCLUSIVE=1 \
    RYZEN_CLEAN_IDLE_HOURS=0 LOG_DIR="$PWD/.ryzen/memprobe-$phase-trim" \
    scripts/ryzen.sh e2e || break
done
```

Acceptance of repairs: **2/2  `done`, 16/16 cycles, 0 script errors**; Linux-build 130 s, 0 warnings, 0 errors. After the merger, the 11/11 spot tests of the e2e, import memprobe and `bash -n` settings of the two runners also passed. Full Mac build, full pytest, e2e regression, and 30 minute soak not launched.

### Remains out onto plateau: 24 download

To see if the remainder is growing +14 MB/cycle further after merger PR #280 on Ryzen executed one game `memprobe`, phase `load`, **24 cycle**, engine with repair, FPS limit from main, without preload. Trim caused after each of the 24 downloads.

| Segment | VmRSS, MiB | RssAnon, MiB |
|---|---|---|
| Cycle 2 → 10 | 1197,4 → 1353,5 (+156) | 724,5 → 880,5 (+156) |
| Cycle 10 → 24 | 1353,5 → **1350,4 (−3)** | 880,5 → **877,3 (−3)** |
| Cycle size 10–24 | 1306,3…1444,9 | 824,9…915,8 |

The first ~10 downloads RSS still gaining about 20 MMB for download, then stands: for 14 downloads the result of −3 MiB. Oscillations ±70 MiB give anonymous memory and temporary display of NVIDIA (RssFile/RssShmem +24…+28 MiB in individual cycles). For soak, this means that after the first ~10 downloads, the threshold for RSS growth rests on noise, not leakage. All 24 cycles — [fix-load24-cycles.csv](fix-load24-cycles.csv).

## macOS: no memory storage, no repair is needed

To see if the memory is growing Maclike Linux up to PR #280, the same `load` and `save` phases are running over 12 cycles MacBook M1 Pro, 32 GB, macOS 27.0.1, Apple clang 21.  `RelWithDebInfo` engine from main `26c2a1c4`; Linux-trim  `#if defined(__GLIBC__)` is closed, Mac is not compiled. `LLM=fake`, new game, e2e 30 FPS limit by default.

 macOS `memprobe` takes two values from `proc_pid_rusage`  `ri_resident_size` ( `VmRSS` field, the same as `ps -o rss`) and `ri_phys_footprint` (`PhysFootprint`). At the end of the cycle, instead of `smaps` groups, categories are written `footprint`. Footprint — that's what Activity Monitor it shows how "Memory". Unlike RSS, it takes into account compressed pages and Metal memory: about 842 MiB "graphics" in all cycles. Mac general, the compressor is running and RSS falls on the 50–230 MB as the system compresses the game pages. So the main metric is here — footprint.

| Run | ΔRSS, median of cycles 3–12, MMB | Δfootprint, median of cycles 3–12, MMB | Footprint after the 2 → 12, MMB |
|---|---:|---:|---|
| `load`, first | +6,7 | +4,4 | 1559 → 1857 |
| `load`, second | −2,2 | +16,4 | 1632 → 1869 |
| `save` | +0,1 | +0,7 | 1590 → 1605 |

For comparison: on Linux before repair, `load` gave +231 MMB per cycle.

**plateau.** Malloc-zones stop growing after fifth load. Malloc Small  141 region, dirty + reclaimable ≈ 507 MiB; Malloc Large — 45 regions, 344 MiB.  footprint is only growing because libmalloc is writing back to Malloc Small,  reusable previously marked (such pages are not included in footprint). In the second run over cycles, 8–12 reclaimable fell from 205 to 0 MB  footprint has risen to 190 MiB. Ceiling – the sum of zones, about 1,87 GB:

- first run is held at 1833–1857 MB from the sixth cycle;
- the second reached 1869 MB by the twelfth, when reclaimable ended.

There is no unlimited growth, like in glibc arenas: the address space of the heap after the fifth load is constant, and on Linux it grew by ~230 MiB per load.

The task threshold – more than ~20 MB per cycle without plateau output – is not exceeded, so `malloc_zone_pressure_relief` has not been tried. It could keep ~200 Mb of Malloc Small free pages outside footprint, but footprint without it is limited.

```bash
for phase in load save; do
  SCENARIO=memprobe LLM=fake MEMPROBE_PHASES="$phase" MEMPROBE_CYCLES=12 PORT=47861 scripts/e2e.sh || break
done
```

Checks: **3 games, 36 cycles, 3 results `done`**; `test_memprobe.py` — 8/8. All cycles with categories footprint — [mac-cycles.csv](mac-cycles.csv). In the first run of `load` categories are not: their entry is added during this run.
