# Site

## How it works now

The [project site](https://kaifaty.github.io/GothicAI/) links development stages, open issues,
gameplay footage and the devlog. The English (`/`) and Russian (`/ru/`) editions each have a feed.
Nuxt 4 generates static pages. The [Pages workflow](../.github/workflows/pages.yml) publishes
from `main` after site changes, issue events, scheduled refreshes and manual runs. Pull requests
only build and check the site.

```bash
cd site
bun install
bun run dev                                    # http://localhost:47860/ (the preview "site" in .claude/launch.json)
bun run new first-quest --title "The first quest" --title-ru "Первый квест"
bun run frame /path/to/takes/xardas-lie/take-02/main.mp4 content/posts/<post>/cover.jpg --at 41 --width 540
bun run clip /path/to/takes/xardas-wrath/take-09/short-ru.mp4 static/hero/wrath-ru.mp4 --start 33.6 --length 20
bun run generate                               # .output/public/ for /GothicAI/ (what the workflow publishes)
bun run preview                                # serves .output/public under its base path, compressed, at :47861
bun run test                                   # generates the site, then checks the files (vitest)
```

`bun run dev` serves the site at `/`; `generate` builds it for `base` in `home.toml` (`/GothicAI/`), and
`NUXT_APP_BASE_URL=/ bun run generate` builds it for `/`. `frame` and `clip` need ffmpeg.

## How it is built

- **No client Vue.** `features.noScripts` sends every page as plain HTML and CSS: no Nuxt scripts, no
  payload. The one script is ours, `app/assets/site.js` (the short, reveals, journal filters and backgrounds
  below the first screen), which imports the Helios module only on the roadmap. The shared script is minified and
  inlined at the end of each page, plus a line in `<head>` that
  shows everything if it does not run within 2.5 s. `server/plugins/page.ts` drops Nuxt's speculation
  rules, so a page holds no `<script>` but these two (`tests/site.test.ts` checks it).
- **Content at build time.** `lib/content.ts` reads `content/` (smol-toml, markdown-it with typographic
  quotes and tables) with the same checks as before: required fields, a date with a time zone, the slug
  from the folder's name, no repeated slug, the cover exists. `modules/site.ts` hands it to the pages as
  `#site-content`, publishes `static/` at `/static/` and each post's pictures at `/media/<slug>/`, lists
  every page to prerender and serves the feeds (`server/feeds/`). A change under `content/` restarts `dev`.
- **Pages.** `app/pages/` are thin: `HomeView`, `RoadmapView`, `DevlogView`, `PostView`, `StandingView` and `error.vue`
  (the one `404.html`) in `app/components/`, around `SitePage` (head, `SiteBar`, `SiteFoot`), with
  `ShortPlayer`, `PostCards`, `DialogueScene`, `ColonyPeople`, `DiaryFlow` and `SitePicture`. They print the
  two languages from shared templates.

## Content

- `content/home.toml`: the settings (`[site]`: base path, address, repository, Telegram), the short on the
  home page (`[hero]`), and the home page's text per language (`[en]`, `[ru]`): the campaign goal,
  three gameplay demonstrations linked by post slug, a conversation and its explanation.
- `content/posts/<date>-<slug>/en.md` and `ru.md` (Russian optional, English required), with TOML front
  matter between `+++` lines: `title`, `summary` (one sentence: the list and the feed), `date` with a time
  zone, optionally `cover` (a picture in the post's folder) and `youtube` (a video id). Pictures next to
  the post are linked by their name: `![Frames of the short](sheet-en.jpg)`.
- `content/pages/<slug>/en.md` and `ru.md`: pages outside the devlog at `/<slug>/`, linked from every
  footer, with `title` and `summary` only. `privacy` is the privacy policy that the Google Cloud project of
  the YouTube uploader points to (the private `kaifaty/gothic-shorts` repository): change it when the uploader asks for more.

## Campaign roadmap

The [JSON plan](content/roadmap.json) supplies one graph for `/roadmap/` and `/ru/roadmap/`.
The goal is one continuous Gothic I–III playthrough. Distant regions advance before the hero
visits them. The fall of the Barrier changes the same valley and the voyage to the mainland continues
the current save. Check the [two possible histories of Thorus](../reports/engine/2026-11-24-native-game-runtime/video-script.md)
and verify that a reload restores all regions to the same point in time. Gothic I and III remain planned.

### Editing and exploring the graph

- Add a record to `stages` with a stable `id`, `parent` (null for a root), `needs` (prerequisite IDs),
  `status` (`planned`, `active`, `prototype` or `done`) and repository paths `source` and `start`.
  Both `ru` and `en` contain `label`, `task` and `check`. Add `title`, `now` and `goal` for longer descriptions.
  The [validator](lib/roadmap.ts) checks references, duplicate assignments and cycles in both graphs.
- A status describes the functionality in `now`. Mark a working baseline `done` even if the integration
  with other regions is still missing. Use `prototype` for an isolated or opt-in experiment, `active`
  for work underway and `planned` for missing functionality. A planned task becomes available when
  all direct prerequisites are done. Maintainers update these assessments from code and reports.
  Opening or closing an issue changes the task list and leaves the assessment to the maintainer.
- A dashed line indicates membership. For example, `models → vegetation → plants → herbs`
  places collectible plants four levels down. Use `#plants` for work on all plants or `#herbs`
  for a narrower task. A parent collects issue counts from its entire branch.
- An arrow runs from a prerequisite to the work it enables. Membership alone never blocks a task.
  Artists can prepare models independently of the renderer. Detailed buildings need both models
  and streamed geometry. Hierarchy and dependency edges remain separate even for the same pair of nodes.
  The layer buttons show either kind of edge in isolation.
  The inspector lists all direct prerequisites and dependants regardless of zoom.
  If a top-level branch hides planned campaign work below its immediate children, **Needed for the
  full campaign** lists the branch’s planned stages reachable by walking `needs` backwards from `final`.
  Prototype and active stages keep their own markers. Optional experiments stay in their categories.
- **Game content** (`trilogy`) groups three independent branches. The original links
  `#colony`, `#notr`, `#mainland` and their issue labels still select the same games.
  In each branch the inventory feeds the converter and a first scene. Rules and quests can
  be mapped from that inventory in parallel. Each game requires world coverage with residents,
  rules and story. Asset replacements can start on the first imported scene. The panel marks
  dependencies within the list of subsections and lists external dependencies separately.
- [Layout](lib/layout.ts) positions the branches, places one node per open issue, and resolves
  collisions at build time. Add a centre, colour and elevation to `roots` for a new top-level area.
  [The site builder](modules/site.ts) publishes `atlas/graph.json` for both languages. The
  [graph loader](app/assets/roadmap-data.js) combines this snapshot with the translated stage
  articles and constructs a directed Helios network in the browser.
- [Helios](app/assets/roadmap-camera.js) uses WebGPU or WebGL2. Use the wheel or pinch to reveal
  categories, switch between 2D and 3D, or isolate the dependencies of a selected stage.
  [Markers](app/assets/terrain.js) project icons, labels and issue badges onto the graph.
  [Search and the inspector](app/assets/roadmap.js) support stage names, issue numbers,
  branch filters, task drafts, and linking on GitHub. The panel sits below the graph on phones.
  If scripts or the renderer are unavailable, ordinary HTML articles retain the links, issue lists
  and prefilled GitHub forms.
- [Landmarks, icons and post topics](app/utils/atlas.ts) connect the panorama and the journal to
  the same stage IDs. Direct links include `#visual`, `#issue-2154`, `#tasks` and `#help`.

### From a working region to a continuous campaign

- **[Modkit](../docs/modding.md)** — `#modkit` maps SDK v4 authoring tools, data and patches,
  Luau scripts, game packages, UI, distribution and cross-game mods. Game imports depend on
  the [shared package loader](../Jivat/common/game/gamesession.cpp). Rules, story and
  asset overrides use their respective SDK features. The reload preview (`mod-preflight`)
  and upgrade checks (`mod-upgrades`) are proposed contributor tasks. The optional
  `mod-campaign` example depends on scoped references, world crossings and save rewinds.
  The trilogy can ship independently of these mod authoring proposals.
- **Game imports** — the [Gothic II importer](../converters/gothic2/) uses the
  [ZenGin adapters](../converters/zengin/) and [shared codecs](../sdk/content/native/)
  to produce a [portable package](../sdk/content/README.md). Use its four scenes as the reference. For [Gothic I](../docs/gothic1-differences.md) start by checking the Old
  Camp against the existing converter. Trelis is a proposed pilot for Gothic III so the
  Thorus story can be checked in all three games. Both imports still need verification.
- **Transitions** (`regions`) — distinguish the [pass and portal](../reports/engine/2026-10-seamless-world/README.md),
  the transformation of one valley when the Barrier falls, and two sea journeys. Irdorath
  remains a separate scene. The crew must survive the transition to the mainland.
- **Engine and physics** — [GameSession](../Jivat/common/game/gamesession.cpp) saves the
  departing scene and creates the next one. `region-stream` needs cell loading, textures and local
  teleportation. `physics-seams` then combines adjacent regions, the [collision window](../reports/engine/2026-12-18-physics-streaming/stage-9.md)
  and movement control. Check support under the hero on both sides of the pass.
- **Simulation and AI** — [background districts](../Jivat/common/world/residentdistrict.cpp)
  can move residents. `district-sync` needs stable identities, journeys that survive a reload and
  consistent handoffs to the active scene. `event-sync` joins this timeline to recorded facts.
  `shared-memory` must preserve what an individual could learn from witnesses or rumours.
  Check whether Diego remembers a meeting after crossing regions and remains unaware of private events.
- **Mechanics** — `hero-transfer` maps equipment, skills and combat rules between games.
  `quest-transfer` follows the target and their history. `escort` depends on cross-region routes,
  identity and physical transitions. Exercise each path before checking `continuity`.
- **Acceptance** — `living-worlds` checks a mainland event before the hero first arrives.
  Reload `campaign-save` and verify the same world tick and memory branch. Check shared
  presentation and gameplay at `final` across all three games.
  `campaign-load` repeats the [population benchmark](../reports/engine/2026-12-04-society-1m-windowed/README.md)
  with physics streaming and region transitions enabled. A standalone benchmark does not establish
  performance for the combined campaign.

### Issues and contributor tasks

[The collector](scripts/issues.ts) uses `gh api graphql` to page through open GitHub issues and
pull requests. [The snapshot](lib/issues.ts) contains numbers, titles, short plain text excerpts,
assignees, stage IDs, status flags and linked PR numbers. The browser never calls the GitHub API.
The build token is scoped to the collection step.

- Set one GitHub label such as `stage:physics`. The issue picker provides the label for the selected
  stage and opens the issue in GitHub. Applying a label requires repository permission.
- Each stage offers a task draft with checks, source links and a first-line Markdown link to the stage.
  Keep that line when submitting the draft on GitHub. It supplies the assignment when there is no
  stage label. An explicit label overrides the link. For existing issues with neither, list their
  numbers in one stage's optional `issues` array in the JSON plan. These local assignments never
  change GitHub labels. Unknown, ambiguous and missing assignments join the Unassigned group.
  Unsaved draft edits last until reload.
- `in progress`, an open PR with a closing reference, or a reference such as `Refs #2154` in an open
  PR body marks the task as active. The help filter includes `help wanted` and `good first issue`.
  Closing an issue removes it from the graph on the next build. Stage completion is an editorial decision.
- Without `ROADMAP_ISSUES_FILE` the site uses the clearly marked bilingual preview in `content/roadmap.ts`.
  For a read-only local build with the repository's current assignments, run from `site/`

```bash
mkdir -p .cache
bun scripts/issues.ts > .cache/issues.json && ROADMAP_ISSUES_FILE="$PWD/.cache/issues.json" bun run generate
```

### Limitations and checks

Issue edits, labels, assignments and open/close events trigger a Pages rebuild. A six-hour refresh
also picks up changes to PRs. Visible tabs revalidate the published graph every minute and on return
to the tab. Helios replaces the network on changes, keeping the camera and selection when possible.
A failed fetch leaves the last snapshot on screen. Updates depend on Pages deployment and caching.
Reload to pick up edits to stage text or new stages, which are part of the static HTML.
Each item includes up to 100 labels, assignees or closing references. GitHub text keeps its original
language. Run `bun run test` to verify the graph, issue classification, links and static pages.
Check zoom, fullscreen, focus, search, draft editing and plain HTML in a browser.

## Media

The repository keeps every file forever, so media stay small: pictures as JPEG, 540 px wide for a 9:16
frame and 1200 px for wide ones (under ~250 KB); a muted loop under 3 MB (`clip` warns). The build makes
the smaller copies the pages show (below); the files themselves are published as they are. Whole shorts go
to YouTube: set `youtube` in the post, or `[hero] youtube` for the home page, and the page shows a still
that loads the video from youtube-nocookie.com only when it is clicked.

`static/brand/` is the channel's mark: the wax seal with the G as favicon (`.ico`, `.svg`), app icons and the
manifest, and `lockup.svg` (the seal and the lettering) in the bar. They are exported from the brand kit
outside the repository (`~/.local/share/gothic-ai/brand/logo/letter/kit/`): change them there and copy.

## Design

The panorama in `static/art/panorama.webp` is an original illustration for the project.
Eight landmarks link directly to the graph. Gameplay examples use recorded frames.
The home page distinguishes the current Gothic II build from the trilogy goal.
The conversation transcript and technical notes expand on demand.

- **Colour and space.** Use the shared tokens in `app/assets/style.css`. The page uses a blue-black
  background, warm parchment text and gold actions. The graph adds sage and pale blue with distinct
  status symbols. Reading columns stay narrow while the panorama and graph span the screen.
- **Illustrations.** The inner valley, portraits and diary paper come from the earlier
  [site artwork](../reports/site/2026-11-gothic-look/). Keep full-size sources outside the repository.
- **Type.** Cormorant Garamond (headings and the conversation, from 20 px up), Spectral (text), JetBrains
  Mono (labels, dates, step numbers: the machine's voice). Sizes are steps of the scale in `--t12`…`--t72`;
  weights 400 to 600, no italics outside a post's own emphasis. Headings `text-wrap: balance`, text `pretty`.
  The fonts are the site's own: `@nuxt/fonts` downloads Cormorant Garamond 500/600, Spectral 400/500/600
  and 400 italic, JetBrains Mono 400/500 from Google Fonts when the site is built (latin, latin-ext and
  cyrillic, woff2, `font-display: swap`) and serves them from `/_nuxt/fonts/`; the reader's browser asks no
  font host. A face loads only when its letters are on the page (`unicode-range`). The headline's and the
  running text's faces in the page's language are preloaded (`server/plugins/page.ts`); while a face loads,
  a local one with matched metrics stands in, so the text does not jump.
- **Pictures.** `@nuxt/image` makes AVIF copies with a WebP fallback while the pages are prerendered
  (`app/components/SitePicture.vue`), each with `width` and `height`: the first screen's valley no wider
  than 800 px on a phone, preloaded with high priority; portraits and the cards' covers in
  the widths the layout needs, loading lazily. The video's still is one WebP (540 px), the glow behind it a
  120 px copy (it is blurred by 56 px). The valley behind the inner pages and the footer is `--valley-2`,
  640 px on a phone and the whole picture from 48 rem. A lazy image displays the still without JavaScript.
  The player reuses that image as its poster and defers the video until it is near
  the screen (`preload="none"`, its address set by `site.js`); the diary's paper and the footer's valley
  are asked for one screen before they show. Pictures in a post's Markdown load lazily.
- **Motion.** Honour reduced motion for reveals, the home page video and camera travel. The contour
  background redraws on resize. The HTML roadmap remains available without GPU acceleration.
- **Checks.** A page is looked at 390 px and 1440 px wide, in both languages: no sideways scroll, the
  primary action on the first screen, every link with hover, press and focus states. Its weight is measured
  on a cold load (`~/.codex/checks/gothic/site-weight.py` against `bun run preview`): a phone on slow 4G gets
  the first screen's LCP within 2 s and under 250 KB before scrolling; a desktop under 500 KB, the loop not
  loaded; nothing from another host.

## Publishing

Use GitHub Actions as the Pages source. Production builds collect issues before generating static files.
The page shows real takes: no edited answers, and say when pauses were cut (the private `kaifaty/gothic-shorts` repository).

## Plan and log

The redesign connects the home panorama, journal and task picker to one dependency graph.
The graph replaces separate systems and trilogy views. Open issues participate in the layout and
GitHub assignments are shared across both languages. The JSON plan separates categories from
prerequisites, with distinct import stages for each game and contributor tasks at every level.
The systems branches now separate the current game, prototypes and missing integration steps.
Compact labels expose the next layer sooner, and selecting a leaf keeps nearby dependencies visible.
