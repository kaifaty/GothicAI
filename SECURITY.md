# Security

## Reporting a vulnerability

Use GitHub's private vulnerability reporting form. Open the **Security** tab of this repository and choose **Report a vulnerability**. Please keep the report private until the issue is fixed. This is a personal project. We respond as soon as we can, usually within a week. Fixes go through a regular PR to `main` and ship in the next Windows archive.

Include the following details in your report.

- The affected file, protocol command, port or scenario
- Steps to reproduce the problem
- What an attacker could gain

## Supported versions

- The `main` branch
- The latest Windows archive prerelease

Please update to the latest release. Older releases do not receive fixes.

## What counts as a vulnerability

The [threat model](docs/threat-model.md) describes trust boundaries and the [severity scale](docs/threat-model.md#severity-scale).

**In scope**

- Code execution on a player's computer
- Exposure of ChatGPT tokens or API keys
- Control of local services from a web page
- Reading or writing files outside game directories
- Engine memory corruption caused by a third-party save, mod or pack
- Release tampering
- Private data in the repository

**Out of scope**

- Deceiving NPCs or cheating in single-player mode. Deception is a game mechanic.
- Debug commands gated by `-devmode`
- An attacker who already has the player's user privileges on their computer

## For players

- **Keys and sign-in.** The launcher stores API keys in `~/.config/gothic-ai/secrets.toml` and ChatGPT sign-in data in `~/.config/gothic-ai/chatgpt.json`. Only your user account can access these files. Never send or publish them.
- **Logs.** The launcher's diagnostic report redacts keys, ChatGPT tokens and `Bearer …` strings. Check any logs you send separately for tokens before sharing them ([T2](docs/threat-model.md#threats-and-current-status)).
- **Voice and dialogue.** Speech recognition and model processing send voice and dialogue to Inworld and OpenAI through the ChatGPT subscription. NPC memory and turn traces stay on your computer under `~/.local/share/gothic-ai/`.
- **Services** listen only on `127.0.0.1`. Keep ports 47817–47820 off the network and do not point the game at a remote `GOTHIC_AI_URL`. The connection is unencrypted and the server controls the game world.
- **Third-party files.** Load saves, mods and packs only from trusted sources.
- **Windows archive.** Verify the archive against `SHA256SUMS` from the same release before installation.

## Security review checklist

This checklist applies to human PR reviewers and automated Codex reviews. See the [threat model](docs/threat-model.md) for details and known gaps.

1. **Ports.** Bind new listeners to `127.0.0.1` by default. Avoid `0.0.0.0`. Accept WebSocket handshakes only when `Origin` is absent or uses `ws://` with `127.0.0.1`, `localhost` or `[::1]`, as in `LOCAL_ORIGINS` in `server/src/gothic_ai/game.py`. Otherwise any web page in the player's browser could connect. Limit the size of each incoming message. Reject paths, commands and URLs that the service would open, execute or download. Existing test setups gated by flags such as `--voice-files` are the exception.
2. **Model output is untrusted.** Require a closed allowlist before using it in a shell, `subprocess`, `eval` or `exec`, file paths, SQL strings, URLs or function names. Validate every world change from a new model tool in code. Check that the NPC owns what it gives away, the quantity is bounded and the target is visible.
3. **Bridge commands stay inside the game unless `-devmode` is enabled.** New protocol commands must never write files, start processes, access the network or send file contents to the server. New external engine functions that touch files or processes are immediately available to `graph_patch`. Gate them with `-devmode` or a closed allowlist.
4. **Secrets** belong only in environment variables and files with mode 0600. Keep them out of command-line arguments, logs (including DEBUG), traces, reports, the game protocol and git. Silence any new HTTP or WebSocket logger that emits headers at DEBUG level.
5. **TLS.** Use only `https` or `wss` with certificate verification for external providers. Never use `verify=False`, `CERT_NONE`, `check_hostname=False` or `--insecure`.
6. **Downloads.** Pin versions and verify hashes before use in scripts, CI and player installations. Never use `curl | sh` or run an unchecked download. Pin new GitHub Actions by SHA. Grant minimal workflow permissions. Avoid `pull_request_target` and secrets in workflows for fork PRs.
7. **Archives and paths.** Reject absolute paths, `..`, links and devices during extraction. Check that the resulting path stays inside the destination. Resolve paths from manifests and content with `resolve` before validating them. Lexical checks alone are insufficient.
8. **Engine file parsing.** Check sizes, offsets and counts before allocating or accessing memory. Account for multiplication and addition overflow. This applies to saves, GLB files, textures, weights, archives and packs.
9. **Deserialization.** Use `torch.load` only with `weights_only=True` and `np.load` only with `allow_pickle=False`. Never use `pickle`, `yaml.load` without `SafeLoader` or `marshal` for external data.
10. **Deletion in scripts.** Resolve paths first, stay under the script's own root and never follow links. Check for empty variables in `rm -rf` paths with `${VAR:?}`. Use `shlex.quote` or `printf %q` to construct remote commands.
11. **Public repository.** Check the diff for keys, tokens, VPN and machine addresses, email addresses, contents of `AGENTS.local.md`, personal paths and Piranha Bytes files. Keep them out of git.
12. **Sensitive paths.** Review `AGENTS.md`, `.claude/`, `.github/workflows/`, Ryzen and GPU machine scripts under `scripts/`, `launcher/`, `libs/chatgpt-auth/` and `Jivat/ai_bridge/` especially carefully. Changes there affect agents, builds and the player's computer.
