# Why the second run in the application is slower: heating the video card Ryzen

Date: 20 November 2026. Ryzen 3950X + RTX 3080 10 GB, driver 615.71, Vulkan, 2560×1440, `scripts/perf.sh` in window applications `gq quiet`.

## Question

 [#1652](https://github.com/kaifaty/GothicAI/pull/1652) has the same two binary options in two applications, in direct and reverse order. Both have a second launch slower than the first on all five `perf-trees.bench` types: on the frame GPU +0,26…+0,83 ms ([analysis](../../engine/2026-11-16-modern-trees/tree-optimization.md#launch-order-in-the-application)). This is more of a 0,1–0,2 ms. It was necessary to find the reason and make the comparison of options in the test environment resistant to order.

## Outcome

- **The reason is the heating of the video card, not the place in the application.**  GPU time increases with how many minutes the card is already under load: for 3–5 minutes the game goes to the plateau, and for 16–30 min downtime returns to the cold level. Almost all the passages go up by the same share. This is a sign of a reduced frequency of the entire map (GPU Boost reduces it with increasing temperature), not a change in some pass.
- **The decisive case** — two 20 November applications, 01:25 and 01:30, with a gap in 2 s The first launch of the second application is already "slow", and its last launch is 8 % slower than the cold one along the aisle TAA. If it were a question of the application, the first launch of the second application would be fast.
- **The frequency log confirmed it directly** ([section 4](#4-frequency-log-check)). In a heavy scene, the card for 80 C comes to 82 °C. Further, the driver holds about 87 °C and reduces the frequency of SM from 1832 to 1600–1700 MHz, the reason for the change is the following `0x20` — SW Thermal Slowdown.
- **The method chosen by the user:** the test bench writes `nvidia-smi` magazine at each run and before the first measurement warms up the map with a game until the temperature rises, but not longer than 5 min. Warming removes the main jump, about −6 % frequency. Sliding is about 1,4 % frequency per launch. Description — [`docs/performance.md`](../../../docs/performance.md#video-card-heating-and-warming).

## 1. Thermometer: Passes whose price depends only on the permission

Within a single 8-second view, the GPU time does not grow: half of the species diverge by less than 0,1 ms, except for the hero's passage where the camera moves. You can’t compare different types of one launch: they have different loads. Therefore, the thermometer is a passage with almost constant price on all types: `TAA` (0,152–0,178 ms) and `SSAO-blur`. Below is the `TAA` average for 1, 2 and 4 types of each launch (the 3 type in two launches gives emissions). Raw CSV: `/mnt/shared/gothic-ai/{tree-cost,tree-cost-batch3,tree-cost-step3,tree-cost-drift,tree-bough-off-cost,tree-bough-forest-cost}/runs/` on Ryzen.

| Application | In front of her, no window measurements | `TAA` in the application, MS to the (first place) |
|---|---|---|
| 19.11 10:24, five-way | 86 min | 0,1587 → 0,1676 (+5,6 %) → market → 0,1719 (+8,3 %) → 0,1718 (+8,3 %) |
| 19.11 22:24, step 3 (types 2 and 4) | 44 min | 0,1599 → 0,1665 (+4,1 %) → 0,1701 (+6,4 %) |
| 19.11 23:02, P1 → P2 → P3 | 30 min | 0,1596 → 0,1676 (+5,0 %) → 0,1702 (+6,7 %) |
| 20.11 00:04, `main` → branch | 16 min | 0,1598 → 0,1686 (+5,5 %) |
| 20.11 00:33, branch → `main` | 23 min | 0,1601 → 0,1698 (+6,1 %) |
| 20.11 01:25 and 01:30, close to | 16 min   2 s | 0,1596 → 0,1669 (+4,5 %) ‖ 0,1703 (+6,7 %) → 0,1724 (+8,0 %) |

"No window measurements" - from the end of the last `quiet` window application for the magazine `gq`. Easy applications (assemblies, island, 800×600 and e2e 640×360 benches) were running and running at 0–24 min before measurement. First launches after 16 and more minutes without window measurements yield 0,1587–0,1601 ms, i.e. 0,159 ± 0,001 ms for six applications in a row. Second - 0,167–0,170 ms. Thirds and more add more 1–2 %. In the party 22 launches 18 november (`tree-cost`after 9- the launch 15 min) `C` variant gave 0,1542 ms first and 0,1630 ms 24 minute second part. `F1024` gave 0,1677 ms in the 9 minute of the first part and 0,1713 ms in the 17 minute of the second part. That is, with the 5-th minute, the growth almost ends.

Inside the first launch, there is growth too, but less. On average, six `TAA` applications on the hero pass at the end of the first launch are more expensive than on the view with 30 m, by 7,5 %, and in the second run - on the first run 4,1 %. The map is warming during the first launch.

## 2. Share by aisle

Pair #1652, both binary together, second run to first:

| Passage | Inside | 30 m | 100 m | 300 m | The hero's passage |
|---|---:|---:|---:|---:|---:|
| `VSM-rendering` | +8,1 % | +8,4 % | +5,5 % | +3,1 % | +4,7 % |
| `AmbientLight` | +7,4 % | +8,6 % | +5,9 % | +3,3 % | +4,5 % |
| `TAA` | +6,7 % | +6,8 % | +7,1 % | +3,1 % | +3,2 % |
| `VSM-visibility` | +6,7 % | +6,9 % | +5,1 % | +3,7 % | +5,6 % |
| `SSAO-blur` | +6,8 % | +8,9 % | +5,7 % | +3,1 % | +3,5 % |
| `GI-Lighting` | +6,7 % | +9,1 % | +9,0 % | −3,7 % | +5,3 % |
| `DirectSunLight-VSM` | +5,7 % | +8,3 % | +4,8 % | +3,3 % | +2,1 % |
| `GBuffer` | −2,7 % | +7,3 % | +3,8 % | +1,1 % | 0,0 % |
| Frame GPU | +2,8 % | +7,8 % | +4,4 % | +3,5 % | +2,1 % |

Shadow rastering, GI computation, full-screen aisles – all add 5–9 % on the first three and about 3 % on the last two. The last types of the first launch are filmed on an already heated map. The sum of the contributions of the passes coincides with the growth of the frame to 0,002 ms. The exception is `GBuffer`: from the inside of the forest it is even cheaper in the second run. His contribution to the "contribution of space" is different in types: −0,23…+0,34 ms. Why `GBuffer` does not follow the frequency, according to this data, it is not possible to determine.

## 3. What's gone

- **Condition after the first game in the application** (driver shader cache, memory, composer window). The first run of the application delivered via 2 after the other was "slow", and in the 00:33 application the branch was the first with the already heated shader cache from the 00:04 application and was still fast.
- **Background tasks.** `quiet` it waits for an empty machine, and the growth repeats in each application in the same place — between the first and second run — and continues in the third run.
- **Downloading the database and cache pages.** The second launch loads faster (the first view of 2–14 from earlier), but GPU time doesn't change that.

## 4. Frequency log check

One `gq quiet` application for 10,4 min window agreed with the user.  [#1670](https://github.com/kaifaty/GothicAI/pull/1670) code on the `16340ba48`, `BENCH_HOST=ryzen PERF_REPEAT=2 scripts/perf.sh trees` commite, same forest and environment as the pair #1652: `JIVAT_HIZ_PRECISE=0 JIVAT_HIZ_HISTORY=0 JIVAT_GPU_PASSES=1 JIVAT_VSM_STATS=frames`, 2560×1440. Before the application, the card was idle in P8 when 40 °C. Raw data - `/mnt/shared/gothic-ai/perf-stand/runs/perf-20261120T132526Z-25053/` on Ryzen.

**Log**,  20 averages s (`gpu.csv`, counting once per second):

| Time | °C | SM, MHz | Watt | Fan | Reason for the frequency decrease |
|---:|---:|---:|---:|---:|---|
| 20 s | 62,9 | 1832 | 296 | 32 % | `0x004` — limit |
| 60 s | 77,2 | 1828 | 309 | 49 % | `0x004` |
| 80 s | 81,6 | 1814 | 306 | 55 % | `0x004`, `0x020` — temperature |
| 140 s | 86,1 | 1693 | 290 | 63 % | `0x020` |
| 240 s | 87,0 | 1657 | 266 | 69 % | `0x020` |
| 340 s | 87,0 | 1634 | 263 | 72 % | `0x020` |
| 500 s | 87,5 | 1606 | 259 | 72 % | `0x020` |

The first minute the map rests on the power limit of 300 W. With a 80 second, it keeps the temperature at 87 °C, reducing the frequency.  SM frequency depends on the scene: 1600–1700 MHz. At the same time, it decreased from run to run: 1685 MHz in the second run of warming up, 1662 and 1638 MHz in two measurements, about −1,4 % per 2,5-minute run. The fan accelerated from 63 to the 83 %. The temperature at the limit fluctuates at 1–2 °C, so the condition "scattering per minute is not more than 1 °C" was not met, and warming was going to the ceiling of 300 s a high temperature.

**Two hot launches of one binary**, second minus first:

| Type | Frame GPU, ms | Frequency SM | `TAA` | `SSAO-blur` | Without warming up #1652Ms |
|---|---:|---:|---:|---:|---:|
| Inside the forest | −0,512 | 0,0 % | +0,8 % | −0,1 % | +0,57 |
|  30 m | +0,144 | −1,4 % | +0,6 % | 0,0 % | +0,83 |
| With 100 m | +0,152 | −1,3 % | +2,1 % | +1,7 % | +0,43 |
|  300 m | +0,203 | −1,1 % | +1,7 % | +1,5 % | +0,26 |
| The hero's passage | +0,253 | −1,0 % | 0,0 % | −0,2 % | +0,43 |

Passes, the price of which depends only on the permit, were separated into −0,2…+2,1 %, without warming up, by 5–9 %. From inside the forest, −0,53 ms gave one `GBuffer` (−5,7 %) at the same frequency. This passage walks by itself, as well as in a couple #1652 (−0,23 ms).

**Remaining work.** Sliding around 1,4 % of the launch frequency gives 0,1–0,25 ms on 7–20 ms. This is at the edge of the 0,1–0,2 ms. `compare` warning when the frequency of the parties diverges more than 1 %. Then the second circle in reverse order extinguishes the linear slide. It can be completely removed by fixing the SM frequency below the thermal limit (`nvidia-smi -lgc`, you need to `sudo`). This is a system setting and user decision. Another way is the best blowing of the Ryzen case: under this load, the map works at its thermal limit.

## How to reproduce

[`clock.py`](clock.py) reads `frameprofile.csv` and `.gpu.csv` launches ( `JIVAT_GPU_PASSES=1` needed) and prints 4 second baskets: time, view, frame count, GPU frame and passes `TAA`, `SSAO-blur`, `Tonemapping`, `VSM-visibility`, `AmbientLight`, `GI-Alloc`, `Fog`. On Ryzen, on folders with `frameprofile.csv`, in order of application:

```bash
python3 clock.py /mnt/shared/gothic-ai/tree-cost-drift/runs/drift-20261119T230155Z/P{1,2,3}/trees/repeat-1 > clock.jsonl
```
