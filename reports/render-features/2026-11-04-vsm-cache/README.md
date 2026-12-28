#  VSM Page Cash: A Study (4.11.2026)

Stage 2 [schedule](../../../docs/graphics-plan.md). Continuation of [lamp-shade](../2026-11-03-lamp-shadows/README.md) and [step 2](../2026-11-03-lamp-shadows/step-2a.md).

**Outcome ([step 2](step-2b.md)):** lamp cache made, but not frozen. The parcel "≈5 + 5 ms" from the Purpose "section" turned out to be an artifact of measurement page passes cost ≈1,7 ms, the main price of VSM on Mac — PCSS lamps. Why the cache didn't pay off — [analysis](why-slower.md).

## Goal

Shadow pages where nothing has moved beyond the frame are not redrawn or reselected. The picture is the same as without cache. Cash removes most of VSM 's price on Mac:  M1 Pro spends ≈5 ms on the interior `VSM-rendering` and ≈5 ms on `VSM-visibility` from +21 ms total VSM ([step 2a, "Price"](../2026-11-03-lamp-shadows/step-2a.md#cost)).

Cash is the first of two levers. The second is a PCSS filter of lamps, ≈10 ms in the same interior; it is cheaper to turn the samples on the frames under TAA, this is a separate step. VSM on Mac, only turn on after both.

## Reference

Cash doesn't change the look, so the benchmark is the same frame without cache:
- **The still scene.** Cache frame matches frame without cache to noise TAA.
- **Movement.** The shadow of a man walking past a lamp, an open door, a fallen object coincides with a frame without cache. Outdated shadows ("ghosts" in the same place) are not in any frame, nor a frame later.
- **Twinkle.** The flame of the torch flickers (Gothic lamps have an animated radius), and its shadow flickers just as it does without the cache.

## How other projects handle this

| Engine | What it keeps | What caches | Pitfalls |
|---|---|---|---|
| UE5 VSM | physical 128² live between shots before they were dropped | movement, appearance or removal of the damper - pages under its frame from both positions; any movement or turn of light, all its pages; deformation in the shader (WPO, skeleton) - each frame | bloated frames in low light drop many pages;  WPO leaves reset every frame, WPO turns off in the distance; the turn of the sun throws off the whole sun |
| UE5, "static-cache" | two depths per page: static and mobile; the moving drawing is drawn again, the static remains | the same, but mobile no longer resets static | twice as much page memory; frequently moving "static" is translated into mobile |
| Unity HDRP, "Always draw dynamic" | cached map of statics in every light; over the frame it is copied into a working atlas, on top of the drawing mobile | mode of updating of light: on inclusion, on request, each frame | it is useful when the light is not moving and around mostly static; price-copy |
| Flax | intermediate map of static light; when updating the static is copied, only mobile is drawn | statics changed – redrawing of the intermediate map | — |

 UE5 has a cache map (green is from cache, red is drawn again, blue is mobile on top of statics) and counters Cached, Invalidated, Merged, Cleared. Without this card, you can't debug the cache.

Upstream Jivat  VSM has no cache (last edits to VSM there - April 2025, "rework provoking pages").

## Our engine's capabilities

Code `main` on 4.11 (`7cb0769d`):

| I need cache | What's there | Gap |
|---|---|---|
| Pages live between frames | `Renderer::drawVsm` each frame cleans tables (`vsm_clear`, `vsm_clear_omni`) and re-sets all records (`vsm_list_pages`, `vsm_alloc_pages`, `vsm_merge_pages`). atlas 8192² D16 already `Preserve` | There is no stable place of a page in the atlas: a record that was in the N frame should get the same place in the atlas N+1 |
| The depth of the lamp face does not depend on the time | `main.vert`: `(wpos - lx.pos)/lx.range` → `vsmApplyProjective`. `lx.range` — current-radius (`LightGroup`, `ssbo.range = currentRange()`) | **A flickering lamp changes the depth of each frame.** For shade you need a constant radius (maximum animation), the lighting to leave the current |
| The Sun in the World Grid | `Camera::mkViewShadowVsm` centering the view of the sun on the camera targets without binding to the grid of pages | **Any step of the camera shifts all the pages of the sun.** You need to link the center to the grid of pages of each mip and shift the addresses of the table; the depth is also centered on the camera |
| Direction of the sun | `wview.mainLight().dir()` every time of day, every frame | The turn of the sun throws off the whole sun. Need a turn threshold, and the price of a full re-drawing will remain the peak |
| Knowing what's moved | All the matrix changes are going through `VisualObjects::updateInstance(id, …)`; type `DrawCommands::Type`: `Landscape`, `Static`, `Movable`, `Animated`, `Morph` | There is no "before and after" list for GPU. Wind (`preFrameUpdateWind`) and morphs update the matrixes of each frame: trees in the wind would shed their pages always |
| The size of the lamp face is stable | The edges of the lamps -- from 4×4 up to 1×1 pages by importance and distance (step 2) | Size change - redrawing the edge. Without hysteresis, the size will be "squabbled" at the border |
| Debugging | `JIVAT_VSM_STATS=1` writes pool, records, smulets | No "cache/re-cache" counters and a cache card |

## Approach

Three parts for price and risk:
1. **Cash facets of lamps.** The most expensive part is on Mac (interiors, night) and the lamps are mostly stationary. Permanent radius of shadow; boundary-place; hysteresis; reset of faces crossed by a shifted valve (frames before and after) or a movable type within the radius of the lamp (`Animated`, `Morph`, wind). The lamp that moves itself (the torch in the hand) draws each frame as it is now. First, the whole line is dropped. The scheme "statics + movable on top" (HDRP, Flax, a separate UE5 cache) – only if the measurement shows that people at the lamps eat the winnings.
2. **Cash of the sunshine.** Linking view to the grid of pages, table with shifted addresses, threshold of rotation of the sun. Separate step after lamps: by step measurement 2and the sun in the interior is worth it2 in the daytime market, more.
3. **Selection for re-drawing only.** `VSM-visibility` selects clusters only for pages that are drawn in this frame.

The switch – `[INTERNAL] vsmCache` and `JIVAT_VSM_CACHE=0`: for comparison and in case of error. By default, it is turned on wherever it is turned on VSM.

## Acceptance

- **Clips `-vsm 1` without cache and with cache**, Mac 1920×1080 (VSM  Mac is switched on by the flag):
  - still camera in `interior-3` and night harbor - frames match (the average difference of the pair is not higher than the noise TAA of two runs without cache);
  - A man passes by a brazier and past a candle - the shadow follows him, there are no ghosts;
  - the door opens at the lamp, the object falls;
  - flickering torch - shadow flickers just as it does without cache.

  Clips judge the user with his eyes; number-fence.
- **Counters** `JIVAT_VSM_STATS=1`: the share of pages from the cache on the still camera ≥ 90 %, when walking - in the journal.
- **Price for Mac:** `VSM-rendering`  `VSM-visibility` by `JIVAT_GPU_PASSES` / `JIVAT_GPU_SKIP`, `perf.sh` `harbour-night`, `interior`, `market`, 2560×1440, cache and no cache. Purpose - the sum of two passes in the interior below 3 ms (now ≈10).
- **Ryzen:** build under Linux and `perf.sh -vsm 1` with cache - the frame is no worse than without it.

## Sources

- [Virtual Shadow Maps in Unreal Engine](https://dev.epicgames.com/documentation/en-us/unreal-engine/virtual-shadow-maps-in-unreal-engine) — cache of pages, reset, separate static cache, cache map.
- [Shadows in HDRP](https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.1/manual/Shadows-in-HDRP) — cached cards, update modes, "Always draw dynamic".
- [Flax: shadows caching for static geometry](https://git.flaxengine.com/Flax/FlaxEngine/commit/890b2da1089df6cbf11bf28a10d840b81bfd0f79) — static-plate.
- [Try/OpenGothic, `shader/virtual_shadow`](https://github.com/Try/OpenGothic/tree/master/shader/virtual_shadow) — editing-book VSM upstream.
