# Instructions for agents

Start with the relevant section of the [project map](docs/README.md). Before working in [server/](server/AGENTS.md), [Jivat/ai_bridge/](Jivat/ai_bridge/AGENTS.md) or [mods/](mods/AGENTS.md), read its local rules. Codex and Claude Code share [skills](.agents/skills/). Read the applicable `SKILL.md`.

## Engine, Mod Kit and games

Follow the [architecture](docs/architecture.md). The engine supplies reusable subsystems independent of any game. The Mod Kit exposes them. Games and mods own their mechanics and content. Apply the same rules to `base_gothic` and external projects, regardless of genre.

1. Implement gameplay in the package using existing SDK data, components and Luau.
2. If blocked, identify the missing capability and first consider a reusable Mod Kit extension over existing engine functionality.
3. Only if that cannot work, explain why in an [engine issue and linked PR](CONTRIBUTING.md#propose-an-sdk-or-engine-change). Expose the new mechanism through the SDK. Keep game-specific decisions in the package.

## Build on previous work

- Before starting or resuming, check the related issues, PRs, reports and Git history. Reuse the best verified implementation. Before replacing it, document the specific limitation and the evidence for changing direction.
- Compare each iteration with the original baseline and the best previous result under matched conditions. Preserve confirmed gains while isolating regressions. Keep release criteria separate from research progress. If a candidate misses a release criterion, continue improving it within scope or record the evidence for stopping.
- Before stopping or cleaning up, verify that another session can recover the implementation. Keep unfinished work separate from production and link the exact commit or reproducible patch in the existing issue or tracked project log. Record how to resume, the gain to preserve, remaining blockers and the next check. A chat message, unlinked local branch or report without the implementation is insufficient.

## Tests

For Society Lab behavior and economy changes, use [society-reflection](.agents/skills/society-reflection/SKILL.md) before editing and after each experiment, including passing runs. Record the evidence and decision in the [village log](docs/society-village.md) before the next village change.

- After editing, run `python3 scripts/check.py plan` then `python3 scripts/check.py run` from the root. Selection includes working changes since `origin/main`. CI runs the full tier. Trigger `tests.yml` or the e2e regression suite manually only on request.
- For changes to game behavior run one relevant [scenario](docs/e2e.md) on an available test machine. For `platform` also run the [standalone island](docs/e2e.md#standalone-island).
- Plan the run count and any queue time. Get approval before exceeding the budget.
- Verify the requested result. If blocked, run independent checks and report what remains unverified and why. Agree on any change to the goal first.

## Issue status

Keep the status of every issue you work on current with `gh issue edit`. The [roadmap](https://kaifaty.github.io/GothicAI/roadmap/) reads it.

- **Start.** Check that nobody has the issue: no `in progress` label, assignee or open PR, and no open issue blocks it. Then run `gh issue edit <number> --add-label "in progress" --add-assignee @me` before the first change. If it is taken and you are not continuing that work, choose another issue or ask the user. For an epic, label the sub-issue you are on and leave the epic itself alone.
- **Review.** Put `Closes #N` in the PR when it meets every acceptance criterion, otherwise `Refs #N`. Keep `in progress` until the merge.
- **Waiting for the user.** Replace `in progress` with `needs decision` and comment with the question and the evidence. Switch back when you resume.
- **Stop without finishing.** Remove the label and assignee, and comment with what is done, where the branch is and what remains.
- **Done.** After the merge confirm that the issue is closed and remove its status label. Never close an issue with unmet criteria.

## Pull requests and `main`

- Start new worktrees at the latest `origin/main` with `scripts/new-worktree.sh <path> <branch>` or verify with `scripts/check-worktree-freshness.sh --sync` before work.
- Check `git status`, stage by name and commit as `Kaifat <11953142+kaifaty@users.noreply.github.com>`. All changes to `main` require a PR.
- Follow [gothic-pr-review](.agents/skills/gothic-pr-review/SKILL.md). For review-only requests, report in chat and stop. For autonomous or Teamwork PRs, get a separate read-only review of the full diff. Fix blockers before external review.
- On opening and after each push run `python3 scripts/review_gate.py check --pr <number> --wait 600`. Require clean Codex review or independent trusted approval on the exact head. Local review never counts. If verification fails, leave the PR open and link any quota notice.
- Merge your PR only for requested delivery to `main`. Others’ PRs require explicit instructions. Ask before proceeding on drafts, disputed findings, compatibility breaks or requests to wait.
- Confirm all threads are resolved, there are no conflicts and all applicable checks including `tests` passed on the reviewed SHA. Merge with `gh pr merge <number> --merge --match-head-commit <SHA>`. Repeat verification on head changes. If protection blocks merging, report it and leave the PR open. Never use `--admin`.

This repository is public. Keep service addresses, service settings and original or converted game assets out of Git. Limit files to 3 MB. Documentation may use compressed JPEG/PNG and a short essential clip.

Keep full frames, videos, montages, GLB, DDS, `.blend`, weights, datasets and recordings in `.bench-out/` or `~/.local/share/gothic-ai/<task>/`. Use bulk storage for large data and record paths in your notes.

## Shared test machines

On the shared test setup, before using the GPU or `dev-ubuntu`, read `~/.config/gothic-ai/AGENTS.local.md` if present. Leave other sessions and directories alone. The user manages settings, drivers, sudo, apt and reboots.

- Review external PRs as source before executing anything. Never run untrusted code on shared machines. Use a trusted launcher and verify local changes, scenarios and inputs before dispatch.
- On Mac check `scripts/gq status` for both machines. Use `scripts/bench.sh SCENARIO OUT` without pinning a host for functional game checks. The [shared queue](docs/compute.md#shared-client-queue) routes headless and offscreen jobs to dev-ubuntu or Linux Ryzen. Use separate worktrees and output directories for parallel runs. Check `OUT/host.txt` and the game log.
- Use `scripts/gq run` for portable foreground commands. Pin host-specific paths, builds and commands with `--host HOST`. On Windows use the local queue. A busy queue returns 75 and an unavailable runner returns 76. Check the original job before retrying a disconnected launch.
- Reserve Ryzen for the entire performance comparison with one `quiet` job or the existing `BENCH_HOST=ryzen scripts/perf.sh` workflow. Keep builds outside the measurement. Never compare timings from shared functional runs.
- On Ryzen queue Linux builds, game sessions, game-data tests, simulations and training through [scripts/gq](docs/compute.md#queue-gq) in `~/gothic-ai/<task>/`. Cancel only your jobs with `scripts/gq cancel <id>`.
- Use [shared build pools](docs/ryzen-storage.md#builds-from-older-worktrees) on both systems. For older worktrees refresh `origin/main` and use its launcher with the selected checkout’s sources. Keep binaries and results per run. Never replace live slots or change another checkout.
- Linux builds use `ryzen_cmake` from `scripts/ryzen-build.sh` inside the queued job. Never run CMake directly in a task directory.
- Windows game and contract builds use `scripts/ryzen-run windows-build TARGET`. Use [scoped temporary storage](docs/ryzen-storage.md#windows-temporary-files) on the work drive. Preserve user TEMP and the compiler cache.

## Where models run

[Model services](docs/compute.md) run on `dev-ubuntu`. The MacBook may run the game, AI server, lightweight clients and small engine networks. Never run large models there, even for benchmarks. Only when Audio2Face is unavailable may [LAM Audio2Expression](reports/content/2026-11-hero-head/engine-plan.md#10-face-in-full-sound-after-step-7) run on the AI server CPU. Train small networks (P30 and navigation) on Ryzen, run on the engine CPU and update weights separately.

## Development and content

- Target one million individual NPCs at 120 FPS (8.33 ms per frame). Preserve visual and animation quality. Report subsystem budgets separately from benchmark thresholds.
- For new items, effects, materials, systems, tools or techniques without a recipe in `docs/`, investigate measurable references, existing solutions, pitfalls and engine support in code. Document goal, method and acceptance criteria alongside the work. Include goal and link in the brief. After two rejected iterations explain the cause before retrying.
- Check movement with paired frames or a clip, including character support and weight transfer. Use [movement architecture](docs/movement-architecture.md) for skeletons and layers, [move-principles](.agents/skills/move-principles/SKILL.md) for evaluation and [own-animations](.agents/skills/own-animations/SKILL.md) for Kimodo clips on BIP01.
- Preserve Gothic’s spirit, concept and palette with modern graphics. Use [remaster](.agents/skills/remaster/SKILL.md) for buildings and sets, [object-design](.agents/skills/object-design/SKILL.md) for items and [blender-3d](.agents/skills/blender-3d/SKILL.md) for modeling. The video tool is in private `kaifaty/gothic-shorts`.
- 3D generators are allowed only for [city furniture](reports/content/remaster/city-furniture/decisions.md), [head shape references for ICT-FaceKit](reports/content/2026-11-hero-head/README.md), [shape and 4K PBR references for SOMA-X bodies and clothing](reports/content/2026-12-07-body-pipeline-research/README.md) and [botanical source models for baking close-up meadow ground cover](reports/engine/2026-12-07-grass-carpet/README.md#pipeline-and-models-tripo-h35).
- For original soundtrack composition and arrangement, use [compose-music](.agents/skills/compose-music/SKILL.md) and the [music workspace](scripts/content/music/README.md).
- For the non-voice sound atlas, creature calls, ambience and game effects, use [sound-design](.agents/skills/sound-design/SKILL.md) and the [effects workspace](scripts/content/sound-design/README.md).
- When delivering, replacing, removing or accepting an asset, use [asset-manifest](.agents/skills/asset-manifest/SKILL.md). Record changes to the working installation and the user's decision on the installed version in the manifest as part of the same task.

## Rendering

- Choose one production implementation per rendering task. Scale quality within it. Keep another path only for a named capability gap, content contract or measured quality or frame-time need. Document the selection rule and the check that exercises each retained path.
- Resolve each choice once in its owning module. Select hardware paths automatically. Keep player controls focused on visible outcomes, performance and comfort. Keep diagnostics in existing developer or bench tools. Avoid parallel CLI, environment and INI controls for the same decision.
- Give each experiment a baseline, success criteria and an exit condition. When deciding, remove superseded branches, switches and unused shader variants together with their callers. Follow the technical debt rules below for temporary exceptions.
- Before removing a path, check supported devices, settings, content and bench consumers. Compare affected views in motion and frame timings under matched conditions. Preserve required fallbacks and update the registry and map. See the [render audit and removal plan](reports/render-features/2026-12-24-render-audit/README.md).

## Documentation

- When system behavior changes, update “How it works now” with the purpose, modules, disable switch, checks and limitations. Append the history to “Plan and log”.
- When adding or removing a module, service, flag, e2e scenario or document, update the relevant row in the [map](docs/map/). Register new features and flags in the [feature registry](docs/features.md) by area.
- [Reserve each new protocol number](docs/protocol.md#reserving-a-number) in a separate small PR to `main` before using it.

## Technical debt

For a deliberate workaround, temporary mode or skipped check, file an issue with the `долг` label and link it in the same PR description. Include the location, reason, cost of the debt (what it disrupts and how often), remedy and completion criteria. Document feature scope under “Limitations”. Close manually filed debt with `Closes #N`. Keep new code out of frequently changed files and move details from oversized “How it works now” sections into a dedicated document or log. See [technical debt tracking](docs/tech-debt.md) for growth thresholds, duplicates and automatic issue closure.
