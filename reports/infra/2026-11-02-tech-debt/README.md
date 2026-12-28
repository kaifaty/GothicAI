# Tech debt accounting: measurements in CI and issues without duplicates

**Goal.** Debt is visible and not lost at ~170 commits per day. Weekly job GitHub Actions measures code and documents, each find leads one issue and does not produce duplicates. Debt taken consciously, the agent writes in the same PR (rule in `AGENTS.md`). User decision 2026-11-02.

## How we're piling up debt

 2026-11-02 measurements by `main` `45936fb`.

- **There's almost no code markings.** TODO/FIXME/HACK off-engine — 1. No 2026-10-10 engine has been added to the system; ~125 in `Jivat/` - from the original Jivat. Review bans "TODO instead of code," so looking for debt by note is useless.
- **Hot files** (× Commitments in 30 days):

  | File | Stroke | Commites | Work |
  |---|---:|---:|---:|
  | `Jivat/common/testbench.cpp` | 22 000 | 271 | 5 962 000 |
  | `Jivat/common/world/objects/npc.cpp` | 10 823 | 201 | 2 175 423 |
  | `server/src/gothic_ai/cli.py` | 3 821 | 198 | 756 558 |
  | `Jivat/tests/physics_contract.cpp` | 5 727 | 92 | 526 884 |
  | `Jivat/common/physics/collisionworld.cpp` | 3 956 | 94 | 371 864 |
  | `server/src/gothic_ai/dialogue.py` | 3 420 | 108 | 369 360 |
  | `Jivat/common/physics/dynamicworld.cpp` | 3 780 | 89 | 336 420 |
  | `Jivat/ai_bridge/aibridge.cpp` | 2 967 | 105 | 311 535 |

   `test_bodypilot.py` (266 819) is the next step `resources.cpp` (225 424).
- **Section "How it works now"**, KB: `world-streaming` 102, `physics` 102, `own-content` 100, `navigation` 94, `npc-agent` 83, `asset-migration` 69, `ryzen` 59, `npc-wave3` 49. The section that should be read in a minute costs the ~25 agent thousands of tokens for each session.
- **Map and registry:** `docs/README.md`  `docs/features.md` is ~200 KB, read by each session.
- **ruff 0.17.0** ( `server/uv.lock`) version is configured in 9 projects, CI does not run it. Violations: `shorts` 96, `launcher/core` 2, `site` 1, the rest pure.
- **Scripts without references:** 10  249 top-level files of `scripts/` are not mentioned in any other repository file.

## How other projects do it

- **Hot spots = size × frequency edits** (A. Tornhill, "Your Code as a Crime Scene"; CodeScene). A large, cold file costs almost nothing: only those who manage it pay interest. Cold debt is not quenched.
- **Remark on each violation** (SonarQube, Code Climate) it makes noise and the tracker stops reading. Their method of "Clean as You Code" – strictness to new code with the same old – is our future ratchet in the future PR.
- **Duplicate by title** (todo-to-issue and similar actions:)editing the title gives rise to a take. Bots like Renovate hold a hidden tag in their issue body and find it by it.
- **GitHub API:** closed-door issue there is a reason for closing (`stateReason` in `gh --json`).  issue Body Editing Notices, Comment Sending. Issue from `GITHUB_TOKEN` maker `github-actions[bot]`and others workflow he won't start.

## Current implementation

- CI runner GitHub `ubuntu-24.04`. The action is fixed on SHA, `astral-sh/setup-uv` is already in the `tests.yml`. The whole story is 3 945 commits with 2026-10-10, so `fetch-depth: 0` is worth a second. Minutes free for public repository.
- `scripts/check.py` —  CLI with its own tests in `scripts/tests/`.
- Issues Nearly used (1 open).  `долг` and `долг-авто` tags are not in conflict with another process.

## Approach

`scripts/debt.py scan` prints the findings in JSON, `scripts/debt.py sync` compares them with issues. Thresholds and exceptions lie in config next to the script. Each species has its own opening threshold and lower closing threshold: hysteresis to keep issue from blinking. Thresholds calibrated on measurements above.

| View, key | Open up | Severe level | Close it | Today |
|---|---|---|---|---:|
| `hotspot:<путь>` | ≥ 2 500 lineage ≥ 300 000 | workmanship ≥ 1 200 000 |  < 150 000  < 2 000 strings | 8 |
| `doc-now:<путь>` | "How it works now" ≥ 60 KB | ≥ 120 KB | < 20 KB | 7 |
| `doc-file:<путь>` | `docs/README.md` and `docs/features.md` ≥ 150 KB | ≥ 300 KB | < 60 KB | 2 |
| `ruff:<проект>` | ≥ 10 breach | ≥ 100 | 0 | 1 |
| `orphan-scripts` | ≥ 1 linkless | — | 0 | 1 |

Total 19 finds today. In the rough measurement, it was 18:line `#` the code block has been broken, and the `docs/ryzen.md` counted 56 CB instead 66. Exceptions: `Jivat/lib`, `reports/`, `research_notes/`.

**Bridging (sync).** Findings are searched for by a hidden tag in the body of issue, not by the title. Reading all issues tagged `долг`open and closed.

| State | Action |
|---|---|
| The key is nowhere | Create a issue with `долг` tags and `долг-авто`. No more 5 per run, the rest are waiting for the next run. Order: heavy;  `priority` (hot files and documents → ruff → scripts without links); then the relation to the opening threshold |
| There's an open one issue | Update the body block measurements "was → became". Commentary - only when going to a difficult level |
| Closed as `completed`, finding above the opening threshold | Reopen with comment |
| Closed for another reason (`not_planned`, `duplicate`) | Do not touch until the number has grown by 1,5 times from the number recorded at closing |
| Open issue Finding Below the Closing Threshold | Comment and Closing as `completed` |
| Issue without `долг-авто`, but with a key | The find is considered recorded. Do not create or change anything, even if the same key is in the automatic |
|  issue is closed as `duplicate`, the key is in the other | The owner of the key is another issue |

**Failures.** If the issues reading fails or comes incomplete, the run does not write anything: incomplete reading is the main source of duplicates. Creation in one run is not repeated. If you make a mistake, the run falls, and the next one reads the list again and finishes it. Repeated run without changes in the code does not write anything.

**Body issue.** Findings, frequency of edits as a percentage measure, opening and closing thresholds. The fields "interest" and "how to repay" are empty – they are filled with a weekly analysis. Hidden `<!-- debt-key: … -->` and `<!-- debt-data: {json} -->`: the latter is taken and "the" number at the time of closing.

**Running.** Cron mondays in 06:00 UTC and `workflow_dispatch`;  issues entry - only on `main`. On PR, which changes the `debt.py` itself, its config or workflow, the joba goes in `--dry-run` mode and puts the plan in the summary of the joba: the consequences of editing the thresholds are visible before the drip.

## Acceptance

1. Tests on a fake GitHub API cover every row of the reconciliation table, the 5 limit of creations, incomplete (reading) zero records and rerun (zero records).
2. `scan`  `main` gives findings from the Today "table" with accuracy to commits that were injected after measurement.
3. The `sync --dry-run` plan against the live repository is seen by the user before the job begins to write.
4. The first live run creates no more 5 issues. Immediately behind him, the manual run does not create duplicates and does not write comments. He creates the next five of the deferred ones, and when there are no deferred ones, he doesn't write anything.

## Next steps

-  PR ratchet: Hot files don’t grow, "‘How it works now’" doesn’t grow above threshold. First the warning, then the check. A separate PR after that.
- Long functions (`lizard`, C++ and Python) and code duplicates – after seeing the noise of the first five types.

## Verification 2026-11-02

Branch `codex/debt-ci`, Commit `0080fae5b`, PR #792.

- `python3 scripts/check.py run`: 21 test-passed. CI `tests`  `debt` (Qualification of PR) is green.
- `scan`: 19  `open` (8 `hotspot`, 7 `doc-now`, 2 `doc-file`, 1 `ruff:shorts`, 1 `orphan-scripts`) and 14 `hold`.
- `sync`  `--apply` vs. `kaifaty/GothicAI`: Create 5, Delay 14, skip 14. Top five: `testbench.cpp`, `npc.cpp` (both heavy), `cli.py`, `physics_contract.cpp`, `docs/world-streaming.md`. `ruff:shorts` and `orphan-scripts` comes last.
