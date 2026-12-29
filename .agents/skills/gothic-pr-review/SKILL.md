---
name: gothic-pr-review
description: Review GothicAI pull requests, run a read-only Teamwork pre-flight review, verify independent review on the exact head SHA, resolve findings and merge cleanly when the task includes delivery to main.
---

# Reviewing GothicAI pull requests

**Review only.** Read the full diff, check results and discussions. Verify findings against the current SHA. Report them in chat and make no changes on GitHub, even for your own PR.

**Branch work.** Check the base, author and PR status. If asked only to update the branch, leave the PR open. For a draft or a request to wait, await the user's decision. Run commands from the GothicAI checkout.

## 1. Read-only Teamwork pre-flight review (before or alongside PR)

When working autonomously or under Teamwork, run a **separate read-only reviewer** (no file-edit or git-write tools) over the full diff before relying on external review:

1. Compare the full diff with the task, documentation and project map. Look for concrete errors, leaks, stray files, large artifacts, incomplete changes and debt without an issue. Watch for code in the wrong layer, experimental branches in production paths, duplicated formulas and format changes without a version bump. For each blocker, describe the harm and a remedy. For large diffs reviewed through Teamster, use the `design` perspective for this. Style and naming alone do not block a merge.
2. Fix every valid blocker on the branch, re-check the updated diff with the read-only reviewer, and only then push / request external verification.

## 2. Independent review verification on exact head SHA

1. After opening a PR and after each push, verify an independent review verdict on the exact current `head SHA`:
   - `python3 scripts/review_gate.py check --pr <PR-number> --wait 600 --json` (read-only, fail-closed gate verifying exact `head SHA`, zero unresolved threads, zero active `CHANGES_REQUESTED`, and a real independent reviewer verdict).
   - `python3 scripts/wait_codex_review.py <PR-number>` remains available when polling Codex Code Review directly.
   - While waiting, inspect CI and read the full `gh pr diff <PR-number>`.
2. Check findings and open discussions against the current code. Fix valid findings on the same branch. For false positives or non-blockers, reply with a link to the relevant code or check. After pushing, repeat CI and independent review verification on the new SHA.
3. Ask the user about disputed findings or compatibility breaks affecting the protocol, saves or a live service on `dev-ubuntu`.

## 3. Honest confirmation sources (no fake green)

`scripts/review_gate.py` is strictly fail-closed: it rejects `missing`, `stale` (older SHA), `pending` (timeout), `skipped`/`cancelled`, `failed`, `findings`, unresolved threads, active `CHANGES_REQUESTED`, author self-reviews, untrusted accounts, and unbacked quota notices. It accepts **only** two GitHub-authenticated independent sources on the exact `head SHA`:

1. **Codex Code Review (`chatgpt-codex-connector[bot]`)**: official summary comment on exact `head SHA` with `status == "completed"`, `has_any_findings == false`, and `has_unresolved_findings in (false, null)`.
2. **Independent Trusted GitHub PR Approval (`APPROVED` review on exact `head SHA`)**: latest decisive review (`APPROVED`/`CHANGES_REQUESTED`/`DISMISSED`) by an account strictly distinct from the PR author that is either a repository `OWNER`/`MEMBER`/`COLLABORATOR` or explicitly allowlisted via `REVIEW_GATE_TRUSTED_REVIEWERS` / `--trusted-reviewers`.

**Why local Teamwork needs an honest external identity to satisfy the gate:**

- A local Teamwork read-only subagent runs on the same machine as the coding agent and shares the PR author's local `gh` credentials. Any comment or `COMMENTED` review posted from that environment is authored by the PR author and can be forged by the coding agent itself; treating it as a green gate would be fake green.
- Therefore, a local Teamwork read-only review is an **internal quality bar**, never a merge proof.
- To let an autonomous reviewer honestly satisfy the gate (including when Codex quota is exhausted) without fake green, it must act under a **separate trusted GitHub identity** — a dedicated read-only reviewer GitHub App or collaborator bot account whose credentials are NOT accessible to the coding agent — inspecting the exact `head SHA` and posting an official GitHub `APPROVED` (or `REQUEST_CHANGES`) review on that commit.
- Note that `github-actions` check-run names are **not** accepted by default as an independent review fallback because `pull_request` workflows can be modified by a PR author. The CI prototype [`.github/workflows/review-gate.yml`](../../../.github/workflows/review-gate.yml) runs manually via default-branch `workflow_dispatch` only, with read-only permissions, and never checks out or executes PR code. Its summary reports the inspected head SHA; the workflow status itself is not a required exact-head check or an independent review verdict.
- If Codex quota is exhausted (or Codex is missing/stale/failed/skipped) and no separate trusted GitHub identity has submitted `APPROVED` on the exact `head SHA`, record the local Teamwork review notes and quota link transparently and **leave the PR open**.

## 4. Delivery to `main`

When the task includes delivery, merge your own PR or the PR of someone you assigned to the task. Other people's PRs require explicit instructions.

1. Confirm all of the following on the exact same `head SHA`:
   - `scripts/review_gate.py check --pr <PR-number> --head-sha <SHA>` passes (independent review verified, zero unresolved threads, zero active `CHANGES_REQUESTED`);
   - all applicable CI checks, including `tests`, passed on `<SHA>`;
   - there are no merge conflicts and the PR is not a draft.
2. Leave one short note in the PR summarizing what was reviewed and fixed.
3. Run an ordinary merge **without** `--admin`:
   `gh pr merge <PR-number> --merge --match-head-commit <SHA>`
4. If GitHub rejects the merge because of a new commit, repeat verification on the new SHA. If branch protection blocks the merge (for example, `REVIEW_REQUIRED` awaiting an approving review), leave the PR open and report the blocker — do not bypass protections with `--admin`.

[Review gate](../../../scripts/review_gate.py) · [Review polling script](../../../scripts/wait_codex_review.py) · [CI checks](../../../docs/map/tests.md) · [Technical debt tracking](../../../docs/tech-debt.md)
