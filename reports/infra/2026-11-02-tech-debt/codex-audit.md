# Codex techdebt-seeking

**Goal.** Codex reads the code and finds a semantic debt that the joba measurements do not see `debt.yml`. The second task is to add to automatic issues "Percent" and "How to repay". Finds fall into issues by the same reconciliation without duplicates.  2026-11-02"user decision: I wanted the code to be involved in determining that debt". First part of accounting — [measurement-note](README.md).

## What only reads the code can see

Measurements know file size and edit frequency. The sense debt is visible only to the one who has read the code:

- one-rule;
- bypass instead of repairing the cause or a special case under one scenario;
- A flag or experiment that no one else includes;
- code crossing the boundary of layers: the server climbs into the guts of the engine, the world is not working from the main stream;
- new logic without a test;
- time-test;
- section "How it works now" separated from the code.

The rule "cut the corner – start issue" is based on the honesty of the author. Audit - second pair of eyes.

## How other projects do it

- **Bots revue PR** (CodeRabbit, Copilot; the user they are in the repositories MyWallet) find real errors, but give a lot of noise: style, "could be", guesses without checking. Helps mandatory code quote, severity threshold and feedback, what findings accepted.
- **Static analyzers** finding through runs on a print from fields, not from text: `partialFingerprints` in SARIF, from which GitHub code scanning recognizes the old warning.  LLM text changes from run to run, so the key is built from fields: view from a closed list, file, function.
- **Semantic doubles** key does not catch: same problem tied to another function. Therefore, the model receives a list of known issues and she says, This is new or this is new "#N".

## Current implementation

- **A week for `main`** — 2026-10-26 `7d18eb5dc` … 2026-11-02 `b2f951d2a`: 298 PR. Without `reports/`, `docs/` and `Jivat/lib` — 1 130 files are +168 thousand lines. The largest parts: `scripts/` +70 thousand (of which `scripts/content` +24 thousand) `Jivat/common` +36 thousand `server` +28 thousand, `Jivat/tests` +12 thousand. One run does not read so much, so the audit is divided into sections, and Codex he chooses where to dig `git log` and `git diff`.
- **`codex-worker scout`** — Codex only reads an existing folder, without worktree and branch. It is based on a ChatGPT subscription Mac.  GitHub CI Codex works only on the API-key with payment for tokens, and the subscription token is not put in the secrets of GitHub.
- **Bridging `debt.py sync`** already leads issues on the hidden key. The new `ingest` team is reusing it.

## Border

 Codex doesn’t get visual work, even on a review. Excluded from audit:
- `Jivat/shader`, `Jivat/common/graphics`, `Jivat/common/ui`;
- `scripts/content`, `scripts/meshes`, `scripts/hd`;
- `shorts/`, `site/`, `launcher/app`.

In the rest of the code, Codex misses everything that serves the view: render, materials, textures, animations, cameras and shooting, by which they judge the view, layout.

## Approach

- **Audit slices of the week.** Each slice is a separate slice scout. His answer is JSON according to the [task](codex-audit-prompt.md) scheme, no more than 8 finds, the most expensive first-class finds.
  - A: `server`, `*-service`, `evals`, `libs`.
  - B: `Jivat/common` excluded, `Jivat/ai_bridge`, `Jivat/tests`.
  - C: `scripts` excluded, `launcher/core`, `.github`.
- **Discussion.** Separate scout on issues `долг-авто`, in which "Percent" and "How to repay" more plugs.
- **`debt.py ingest <файл>`.** Checks JSON on the scheme and every quote: the file is in HEAD, the lines within it. Finding without correct quotes throws away with a reason in terms of. Key key — `codex:<вид>:<путь>#<символ>`. The find that Codex compared "#N"or the key that you already have issuedoes not create.
  - New issues tagged `долг` and `долг-codex`. Without `--apply`, the team only prints the plan.
  - The analysis fits only in the sections where there is still a stub `_Заполняет еженедельный разбор._`. People's text doesn't get erased.
- **Sizing.** The first two or three weeks of finding go through the lead. It compares quotes and shows the user a list. The user puts each "yes" or "no", the share of "yes" is recorded here in the journal. Starts audit of scheduled task on Mondays, after joba. After calibration, it will not start more 3 issues `долг-codex` per week.

## Acceptance

1. In the first run, all `ingest` quotes are in HEAD (checks team).
2. The user considers the real debt not less than 80% finds two runs in a row.  issues `долг-codex` is only run on a list it has approved.
3. The same week's audit does not give duplicates. The findings are either compared with those already established "#N" or removed by key.
4. The analysis fills in the "Percent" and "How to pay off" in #793–#797 specifically: what parts, in what order, when ready. Users agree with at least four of the five.

## Log

- **2026-11-02.** Note, task, first run of the week 10-26…11-02.
- **2026-11-03. First audit, week `7d18eb5dc`…`b2f951d2a`** ([answers](audit-2026-10-26/)).
  - Three slices, about 6 minutes each, 9 finds, all quotes are correct. Codex I have found a 3 cut at the permitted 8.
  - The user recognized a real duty 7: A1, A3, B2, B3, C1, C2, C3. Not a debt — 2:
    - A2: 30 seconds of Silence After Taking a Change – A Conscious Decision, Described in `docs/npc-agent.md`;
    - B1: collision-breaking 4 m-solution #599, price measured and accepted.
  - **precision 7/9 = 78%.** The 80% threshold of two consecutive runs has not yet been reached.
  - Built #799–#805 (`долг-codex`), the analysis is inscribed in #793–#797.  `ingest` 's second recorder didn't record anything.
  - There are no errors in issues:
    - `server/src/gothic_ai/mercy.py:838–873` — redemption is transferred and surrender is denied;
    - `scripts/nav_lean_data.py:82` — `.tmp` stays SIGKILL;
    - `scripts/body_sim_bench.py:305` — after rotating the journal, the metrics are lost seed.
  - Lessons for the assignment:
    -  Codex check notes are now available in `annotations`  `notes`;
    - symbol.  B2 's lead before recording cut it to `Npc::takeDamage`;
    - both of these erroneous findings are deliberate decisions with a recorded price, and these decisions are now outright excluded.
- **2026-11-03. Scheduled audit.** User solution: runs run by a planned Claude Desktop `debt-codex-audit` task on Mac, on Mondays in 10:00 MSK, an hour after the joba.
  - Week – from `head` of the last `audit-*/` folder to `main`. The task is collected by the assistant next to the task from this template; parsing receives only open `долг-авто` with a stub.
  - The lead cross-checks the quotes and searches `docs/` and `reports/` for informed solutions, then shows the list to the user. Only approved ones are started.
  - Answers, log entry and task edits go one PR to run.
