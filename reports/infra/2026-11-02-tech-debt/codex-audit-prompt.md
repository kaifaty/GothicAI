#  Codex: Auditing of the debt

Template for `codex-worker scout`. Before sending, substitute `{SLICE}`, `{PATHS}`, `{BASE}`, `{HEAD}` and `{KNOWN}`. The plan is in [note](codex-audit.md).

---

Find the tech debt that was added or aggravated in a week in the {SLICE} repository slice. You just read: do not rule, do not commute, do not create anything on GitHub.

**A week:**  `main` commutations from `{BASE}` to `{HEAD}`. List PR weekdays — `git log --first-parent --merges --format='%h %s' {BASE}..{HEAD}`. Start with the cut-off files that have been changed most often in a week:

```
git log --format= --name-only {BASE}..{HEAD} -- {PATHS} | sort | uniq -c | sort -rn | head -40
```

Then PR, which added the most strings. Read the code in `{HEAD}`.

**Slice {SLICE}:** {PATHS}

**Don't look** the visual part is the work of another artist:
- `Jivat/shader`, `Jivat/common/graphics`, `Jivat/common/ui`;
- `scripts/content`, `scripts/meshes`, `scripts/hd`;
- `shorts/`, `site/`, `launcher/app`;
- in the rest of the code, everything that serves the view: render, materials, textures, animations, cameras and shooting to evaluate the view, layout.

**What counts as a duty.** Only the species (`kind`):
- `duplicate-logic` — one rule or calculation in two places that are already diverging or going apart;
- `workaround` — bypass instead of fixing the cause, a special case under one scenario, NPC or machine;
- `stale-flag` — A flag, mode, or experiment that no one else turns on, but the code holds it;
- `dead-code` — code that nothing causes;
- `layer-breach` — border crossing: server in guts of the engine, work with the world not from the main stream, bypassing the protocol;
- `untested-logic` — new logic with branching without a test, while the neighboring code is covered with tests;
- `fragile-test` — a timed test or `sleep`, depending on order, on the machine, or missed;
- `doc-drift` — the "How it works now" section doesn’t say what code does.

**Not a debt:** names, style, "could have been better". The frame of the feature, written in the "Limits" of her document, is also not a duty. A conscious decision written in a document or report along with a price the ("user took the risk, measured"is not)a debt, either, until the price has risen. If you grow, show the numbers. Don’t make a mistake: put it in the `bugs`.

**A known debt** — already established issues: {KNOWN}

If the find is one of them, put it `"match": "#N"`. Do not raise closed with the cause of `not_planned`, unless it has become noticeably worse - then write in the `interest`.

**Requirements for finding:**
-  `evidence` from 1 to 4 citations: file, strings in `{HEAD}`, what they see. Don't give me a quote;
- `interest` — interest, that is, that the debt is still hanging: what work slows down, what breaks, how often it comes across. Rely on the facts: how many PR weeks touched this place, how many copies, what failures;
- `fix` — how to Repay and When to Consider Ready;
- `severity` —  `high` or `medium`, don't give a change;
- no more 8 finds, the most expensive first.  3 is better than 8 is more accurate.

**Answer** — single block ```json next-chart:

```json
{
  "slice": "{SLICE}",
  "base": "{BASE}",
  "head": "{HEAD}",
  "findings": [
    {
      "match": "new",
      "kind": "workaround",
      "path": "server/src/gothic_ai/example.py",
      "symbol": "handle_request",
      "severity": "high",
      "title": "Короткий заголовок по-русски, до 80 символов",
      "what": "Что и где, 1–3 предложения.",
      "evidence": [
        {"path": "server/src/gothic_ai/example.py", "start": 120, "end": 140, "note": "что видно в этих строках"}
      ],
      "interest": "Процент с фактами.",
      "fix": "Как погасить; готово, когда …",
      "size": "M",
      "prs": [791]
    }
  ],
  "annotations": [],
  "notes": ["что проверено и как, что не запускалось"],
  "bugs": [
    {"path": "…", "start": 1, "end": 2, "what": "…"}
  ]
}
```

Fields:
- `path` — main site of the find, the way from the root;
- `symbol` — one function, class or method (main if there are several places); for `doc-drift` - section title;
- `size`: `S` —  `M` to the day, `L` to the hour, more;
- `prs` —  PR numbers of the week that added or touched this place (number is in the merger message);
- `annotations` the audit week is always empty: it is only for analysis below;
- `notes` — free-letter; `ingest` they don't read.

---

## Disassembly of automatics issues

The answer is the same, but `findings` is empty, and `annotations` is an entry for every issue from the list {KNOWN}:

```json
{"issue": 793, "interest": "…", "fix": "…", "size": "L"}
```

Read the code or document that is pointed to issue. Then:
- in `interest`, write why this place is expensive: what lies in it, who rules it and what because of its appearance breaks or slows down;
-  `fix`: Specific plan: what parts to divide or carry, in what order, how to check that behavior has not changed, and when to consider ready.

Don't rule anything.
