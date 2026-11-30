<script lang="ts">
  import { open, save } from "@tauri-apps/plugin-dialog";
  import Setting from "./Setting.svelte";
  import { openFolder } from "../lib/core";
  import { launcher } from "../lib/launcher.svelte";

  let notice = $state<string | null>(null);
  let actionError = $state<string | null>(null);
  let confirmingRemove = $state<string | null>(null);
  let showUrlForm = $state(false);
  let modUrl = $state("");
  let modSha256 = $state("");

  const inventory = $derived(launcher.mods);
  const modsDir = $derived(inventory?.dir ?? launcher.state?.paths.mods ?? "");
  const masterEnabled = $derived(launcher.state?.settings.mods.enabled ?? true);

  $effect(() => {
    if (!launcher.mods && !launcher.modsBusy) void launcher.refreshMods();
  });

  async function installArchive() {
    actionError = null;
    notice = null;
    try {
      const picked = await open({
        title: "Установить мод (.gmod / .zip)",
        multiple: true,
        filters: [{ name: "Gothic Mod", extensions: ["gmod", "zip"] }],
      });
      const paths = typeof picked === "string" ? [picked] : Array.isArray(picked) ? picked : [];
      if (paths.length === 0) return;
      const installed = [];
      try {
        for (const path of paths) {
          installed.push(await launcher.installMod(path));
        }
      } catch (err) {
        actionError = String(err);
      }
      if (installed.length === 1) {
        const mod = installed[0];
        notice = `Установлен мод ${mod.title} (${mod.id} v${mod.version})`;
      } else if (installed.length > 1) {
        notice = `Установлено модов: ${installed.length} (${installed.map((m) => m.id).join(", ")})`;
      }
    } catch (err) {
      actionError = String(err);
    }
  }

  async function installFromUrl(e: SubmitEvent) {
    e.preventDefault();
    actionError = null;
    notice = null;
    const url = modUrl.trim();
    if (!url) return;
    try {
      const { installed, sha256 } = await launcher.installModUrl(url, modSha256);
      notice = `Установлен по URL: ${installed.title} (${installed.id} v${installed.version}, sha256: ${sha256.slice(0, 12)}…)`;
      modUrl = "";
      modSha256 = "";
      showUrlForm = false;
    } catch (err) {
      actionError = String(err);
    }
  }

  async function exportModArchive(id: string, version: string) {
    actionError = null;
    notice = null;
    try {
      const out = await save({
        title: `Экспортировать ${id} в .gmod`,
        defaultPath: `${id}-${version}.gmod`,
        filters: [{ name: "Gothic Mod", extensions: ["gmod"] }],
      });
      if (!out) return;
      const res = await launcher.exportMod(id, out);
      notice = `Экспортирован ${res.id} v${res.version} → ${res.path.split("/").pop()} (sha256: ${res.sha256.slice(0, 16)}…)`;
    } catch (err) {
      actionError = String(err);
    }
  }

  async function openModsFolder() {
    actionError = null;
    try {
      const dir = await launcher.ensureModsDir();
      await openFolder(dir);
    } catch (err) {
      actionError = String(err);
    }
  }

  async function toggle(id: string, enabled: boolean) {
    actionError = null;
    notice = null;
    try {
      await launcher.toggleMod(id, enabled);
    } catch (err) {
      actionError = String(err);
    }
  }

  async function remove(id: string) {
    actionError = null;
    notice = null;
    try {
      await launcher.removeMod(id);
      confirmingRemove = null;
      notice = `Мод ${id} удалён`;
    } catch (err) {
      actionError = String(err);
    }
  }
</script>

<Setting key="mods.enabled" kind="toggle" />

<div class="toolbar">
  <button class="btn btn-primary" onclick={installArchive} disabled={launcher.modsBusy}>Установить .gmod…</button>
  <button
    class="btn btn-ghost"
    onclick={() => {
      showUrlForm = !showUrlForm;
      actionError = null;
    }}
    disabled={launcher.modsBusy}
  >
    По URL…
  </button>
  <button class="btn btn-ghost" onclick={() => void launcher.refreshMods()} disabled={launcher.modsBusy}>Обновить</button>
  {#if modsDir}
    <button class="link folder" onclick={() => void openModsFolder()} disabled={launcher.modsBusy}>Открыть папку модов</button>
  {/if}
</div>

{#if showUrlForm}
  <form class="url-form panel" onsubmit={installFromUrl}>
    <label class="field">
      <span class="faint">HTTPS-ссылка на архив <span class="mono">.gmod</span> или <span class="mono">.zip</span></span>
      <input
        class="input mono"
        type="url"
        required
        placeholder="https://github.com/.../releases/download/v1.0.0/my_mod-1.0.0.gmod"
        bind:value={modUrl}
        disabled={launcher.modsBusy}
      />
    </label>
    <label class="field">
      <span class="faint">Ожидаемый SHA-256 (необязательно)</span>
      <input
        class="input mono"
        type="text"
        placeholder="64 hex-символа для проверки целостности"
        bind:value={modSha256}
        disabled={launcher.modsBusy}
      />
    </label>
    <div class="url-actions">
      <button class="btn btn-primary small" type="submit" disabled={launcher.modsBusy || !modUrl.trim()}>
        {launcher.modsBusy ? "Скачиваю…" : "Скачать и установить"}
      </button>
      <button
        class="btn btn-ghost small"
        type="button"
        onclick={() => {
          showUrlForm = false;
          actionError = null;
        }}
        disabled={launcher.modsBusy}
      >
        Отмена
      </button>
    </div>
  </form>
{/if}

{#if notice}
  <div class="banner ok" role="status">{notice}</div>
{/if}
{#if actionError}
  <div class="banner bad" role="alert">{actionError}</div>
{/if}
{#if inventory && inventory.errors.length > 0}
  <div class="banner bad" role="alert">
    <strong>Проблемы с модами:</strong>
    <ul>
      {#each inventory.errors as err (err)}
        <li>{err}</li>
      {/each}
    </ul>
  </div>
{/if}

{#if !inventory}
  <p class="empty muted">Загрузка списка модов…</p>
{:else if inventory.mods.length === 0}
  <div class="empty panel">
    <p>Установленных модов пока нет.</p>
    <p class="faint">
      Нажмите «Установить .gmod…» или распакуйте папки модов с <span class="mono">mod.json</span> в
      <span class="mono selectable">{modsDir.replace(/^\/Users\/[^/]+/, "~")}</span>.
    </p>
  </div>
{:else}
  <div class="summary faint">
    {#if masterEnabled}
      Активно: {inventory.load_order.length} из {inventory.mods.length} (порядок загрузки; в игре <span class="mono">F11</span> / <span class="mono">Alt+M</span> открывает Mod Hub)
    {:else}
      Моды выключены: игра и сервер запустятся в чистом режиме (<span class="mono">--no-mods</span>)
    {/if}
  </div>
  <ul class="list" class:dimmed={!masterEnabled}>
    {#each inventory.mods as m (m.id)}
      <li class="card panel" class:off={!m.enabled} class:broken={m.errors.length > 0}>
        <div class="top">
          <label class="toggle">
            <input
              type="checkbox"
              checked={m.enabled}
              disabled={launcher.modsBusy}
              onchange={(e) => void toggle(m.id, e.currentTarget.checked)}
            />
            <span class="title">{m.title}</span>
          </label>
          <div class="badges">
            {#if m.enabled && m.load_order !== null}
              <span class="chip">#{m.load_order + 1}</span>
            {:else if !m.enabled}
              <span class="chip idle">выкл</span>
            {:else}
              <span class="chip bad">ошибка</span>
            {/if}
            {#if m.has_content}
              <span class="chip warn">content</span>
            {/if}
          </div>
        </div>
        <div class="meta faint">
          <span class="mono selectable">{m.id}</span>
          <span class="mono">v{m.version}</span>
          <span class="mono">SDK {m.sdk_api}</span>
          {#if m.dependencies.length > 0}
            <span>зависит от: <span class="mono">{m.dependencies.join(", ")}</span></span>
          {/if}
          {#if m.conflicts.length > 0}
            <span>конфликт: <span class="mono">{m.conflicts.join(", ")}</span></span>
          {/if}
        </div>
        {#if m.description}
          <p class="desc muted">{m.description}</p>
        {/if}
        {#if m.errors.length > 0}
          <ul class="errors" role="alert">
            {#each m.errors as err (err)}
              <li>{err}</li>
            {/each}
          </ul>
        {/if}
        <div class="actions">
          {#if confirmingRemove === m.id}
            <span class="faint">Удалить папку мода?</span>
            <button class="btn btn-stop small" onclick={() => void remove(m.id)} disabled={launcher.modsBusy}>Да, удалить</button>
            <button class="btn btn-ghost small" onclick={() => (confirmingRemove = null)} disabled={launcher.modsBusy}>Отмена</button>
          {:else}
            <button class="link" onclick={() => void exportModArchive(m.id, m.version)} disabled={launcher.modsBusy}>Экспорт .gmod</button>
            <button class="link danger" onclick={() => (confirmingRemove = m.id)} disabled={launcher.modsBusy}>Удалить</button>
          {/if}
        </div>
      </li>
    {/each}
  </ul>
{/if}

<div class="mods-dir">
  <Setting key="mods.dir" kind="folder" clearable placeholder="~/.local/share/gothic-ai/mods" />
</div>

<style>
  .toolbar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 10px 14px;
    padding: 16px 0 12px;
  }
  .folder {
    margin-left: auto;
  }
  .url-form {
    margin-bottom: 12px;
    padding: 12px 14px;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .field {
    display: flex;
    flex-direction: column;
    gap: 4px;
    font-size: 14px;
  }
  .input {
    width: 100%;
    padding: 8px 10px;
    border-radius: 4px;
    border: 1px solid var(--line);
    background: var(--bg);
    color: var(--text);
    font-size: 13px;
  }
  .url-actions {
    display: flex;
    gap: 10px;
    align-items: center;
  }
  .banner {
    margin-bottom: 12px;
    padding: 10px 14px;
    border-radius: 6px;
    font-size: 14px;
    overflow-wrap: anywhere;
  }
  .mods-dir {
    margin-top: 16px;
    border-top: 1px solid var(--line);
  }
  .banner.ok {
    border: 1px solid var(--ok-line);
    color: var(--ok);
    background: var(--panel);
  }
  .banner.bad {
    border: 1px solid var(--bad-line);
    color: var(--bad-text);
    background: var(--panel);
  }
  .banner ul {
    margin: 6px 0 0 18px;
    padding: 0;
  }
  .summary {
    margin-bottom: 10px;
  }
  .empty {
    padding: 18px 20px;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .list {
    list-style: none;
    margin: 0;
    padding: 0;
    display: flex;
    flex-direction: column;
    gap: 10px;
  }
  .list.dimmed {
    opacity: 0.6;
  }
  .card {
    padding: 12px 14px;
    display: flex;
    flex-direction: column;
    gap: 6px;
  }
  .card.off {
    opacity: 0.75;
  }
  .card.broken {
    border-color: var(--bad-line);
  }
  .top {
    display: flex;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
  }
  .toggle {
    display: inline-flex;
    align-items: center;
    gap: 10px;
    cursor: pointer;
  }
  .title {
    font-weight: 700;
  }
  .badges {
    display: inline-flex;
    align-items: center;
    gap: 6px;
  }
  .meta {
    display: flex;
    flex-wrap: wrap;
    gap: 6px 14px;
  }
  .desc {
    font-size: 14px;
  }
  .errors {
    margin: 2px 0 0 18px;
    padding: 0;
    color: var(--bad-text);
    font-size: 14px;
  }
  .actions {
    display: flex;
    align-items: center;
    justify-content: flex-end;
    gap: 10px;
    margin-top: 2px;
  }
  .small {
    min-height: 32px;
    padding: 0 12px;
    font-size: 14px;
  }
  .danger {
    min-height: 32px;
    font-size: 14px;
    color: var(--bad-text);
  }
</style>
