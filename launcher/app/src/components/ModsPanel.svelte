<script lang="ts">
  import { open, save } from "@tauri-apps/plugin-dialog";
  import Setting from "./Setting.svelte";
  import { openFolder } from "../lib/core";
  import { launcher } from "../lib/launcher.svelte";

  let view = $state<"installed" | "catalog">("installed");
  let notice = $state<string | null>(null);
  let actionError = $state<string | null>(null);
  let confirmingRemove = $state<string | null>(null);
  let showUrlForm = $state(false);
  let modUrl = $state("");
  let modSha256 = $state("");
  let catalogQuery = $state("");
  let catalogKind = $state<"all" | "game" | "mod">("all");
  let catalogError = $state<string | null>(null);
  let installingId = $state<string | null>(null);

  const inventory = $derived(launcher.mods);
  const installedGames = $derived(inventory?.games ?? []);
  const activeGameProfile = $derived(launcher.state?.settings.game.profile ?? null);
  const catalog = $derived(launcher.catalog);
  const modsDir = $derived(inventory?.dir ?? launcher.state?.paths.mods ?? "");
  const masterEnabled = $derived(launcher.state?.settings.mods.enabled ?? true);

  const filteredCatalog = $derived.by(() => {
    const items = catalog?.mods ?? [];
    const byKind =
      catalogKind === "all"
        ? items
        : items.filter((m) => (m.kind ?? "mod") === catalogKind);
    const q = catalogQuery.trim().toLowerCase();
    if (!q) return byKind;
    return byKind.filter(
      (m) =>
        m.title.toLowerCase().includes(q) ||
        m.id.toLowerCase().includes(q) ||
        m.description.toLowerCase().includes(q) ||
        m.author.toLowerCase().includes(q) ||
        m.tags.some((t) => t.toLowerCase().includes(q)),
    );
  });

  async function selectGameProfile(id: string | null) {
    actionError = null;
    notice = null;
    try {
      await launcher.set("game.profile", id);
      notice = id
        ? `Выбрана автономная игра «${id}» — нажмите «Играть» для запуска без Gothic II`
        : "Возвращён профиль по умолчанию: Gothic II";
    } catch (err) {
      actionError = String(err);
    }
  }

  $effect(() => {
    if (!launcher.mods && !launcher.modsBusy) void launcher.refreshMods();
  });

  function formatSize(bytes: number): string {
    if (bytes <= 0) return "";
    if (bytes < 1024) return `${bytes} Б`;
    if (bytes < 1024 * 1024) return `${Math.max(1, Math.round(bytes / 1024))} КиБ`;
    return `${(bytes / (1024 * 1024)).toFixed(1)} МиБ`;
  }

  async function loadCatalog() {
    catalogError = null;
    try {
      await launcher.refreshCatalog();
    } catch (err) {
      catalogError = String(err);
    }
  }

  function openCatalogTab() {
    view = "catalog";
    actionError = null;
    if (!launcher.catalog && !launcher.catalogBusy) {
      void loadCatalog();
    }
  }

  async function installCatalogMod(id: string) {
    actionError = null;
    catalogError = null;
    notice = null;
    installingId = id;
    try {
      const installed = await launcher.installFromCatalog(id);
      if (installed.length === 1) {
        const mod = installed[0];
        notice = `Установлен из каталога: ${mod.title} (${mod.id} v${mod.version})`;
      } else if (installed.length > 1) {
        const names = installed.map((m) => `${m.id} v${m.version}`).join(", ");
        notice = `Установлено с зависимостями (${installed.length}): ${names}`;
      }
    } catch (err) {
      actionError = String(err);
    } finally {
      installingId = null;
    }
  }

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

<div class="subtabs" role="tablist" aria-label="Разделы менеджера модов">
  <button
    class="subtab"
    class:active={view === "installed"}
    role="tab"
    aria-selected={view === "installed"}
    onclick={() => (view = "installed")}
  >
    Установленные {#if inventory}({inventory.mods.length}){/if}
  </button>
  <button
    class="subtab"
    class:active={view === "catalog"}
    role="tab"
    aria-selected={view === "catalog"}
    onclick={openCatalogTab}
  >
    Каталог (GitHub) {#if catalog}({catalog.mods.length}){/if}
  </button>
</div>

{#if notice}
  <div class="banner ok" role="status">{notice}</div>
{/if}
{#if actionError}
  <div class="banner bad" role="alert">{actionError}</div>
{/if}

{#if view === "installed"}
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

  {#if inventory && installedGames.length > 0}
    <div class="section-head">
      <strong>Автономные игры ({installedGames.length})</strong>
      {#if activeGameProfile}
        <button class="link" onclick={() => void selectGameProfile(null)} disabled={launcher.modsBusy}>
          Вернуться к Gothic II
        </button>
      {/if}
    </div>
    <ul class="list games-list">
      {#each installedGames as g (g.id)}
        {@const isActive = activeGameProfile === g.id}
        <li class="card panel" class:active-game={isActive}>
          <div class="top">
            <span class="title">{g.title}</span>
            <div class="badges">
              <span class="chip accent">Игра</span>
              {#if isActive}
                <span class="chip ok">активна</span>
              {/if}
            </div>
          </div>
          <div class="meta faint">
            <span class="mono selectable">{g.id}</span>
            <span class="mono">v{g.version}</span>
            <span class="mono">SDK {g.sdk_api}</span>
          </div>
          {#if g.description}
            <p class="desc muted">{g.description}</p>
          {/if}
          <div class="actions">
            {#if isActive}
              <button class="btn btn-ghost small" onclick={() => void selectGameProfile(null)} disabled={launcher.modsBusy}>
                Вернуться к Gothic II
              </button>
            {:else}
              <button class="btn btn-primary small" onclick={() => void selectGameProfile(g.id)} disabled={launcher.modsBusy}>
                Выбрать игрой
              </button>
            {/if}
            {#if confirmingRemove === g.id}
              <span class="faint">Удалить игру?</span>
              <button class="btn btn-stop small" onclick={() => void remove(g.id)} disabled={launcher.modsBusy}>Да, удалить</button>
              <button class="btn btn-ghost small" onclick={() => (confirmingRemove = null)} disabled={launcher.modsBusy}>Отмена</button>
            {:else}
              <button class="link" onclick={() => void exportModArchive(g.id, g.version)} disabled={launcher.modsBusy}>Экспорт .gmod</button>
              <button class="link danger" onclick={() => (confirmingRemove = g.id)} disabled={launcher.modsBusy}>Удалить</button>
            {/if}
          </div>
        </li>
      {/each}
    </ul>
  {:else if activeGameProfile}
    <div class="banner ok" role="status">
      Активный игровой профиль: <span class="mono">{activeGameProfile}</span>
      <button class="link" onclick={() => void selectGameProfile(null)}>Вернуться к Gothic II</button>
    </div>
  {/if}

  {#if !inventory}
    <p class="empty muted">Загрузка списка модов…</p>
  {:else if inventory.mods.length === 0 && installedGames.length === 0}
    <div class="empty panel">
      <p>Установленных модов пока нет.</p>
      <p class="faint">
        Откройте вкладку «Каталог (GitHub)», нажмите «Установить .gmod…» или распакуйте папки модов с
        <span class="mono">mod.json</span> в
        <span class="mono selectable">{modsDir.replace(/^\/Users\/[^/]+/, "~")}</span>.
      </p>
    </div>
  {:else if inventory.mods.length > 0}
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
{:else}
  <div class="toolbar">
    <input
      class="input search"
      type="search"
      placeholder="Поиск игр и модов по названию, id, автору…"
      bind:value={catalogQuery}
    />
    <div class="kind-filter" role="group" aria-label="Фильтр типа пакетов">
      <button
        class="pill"
        class:active={catalogKind === "all"}
        type="button"
        onclick={() => (catalogKind = "all")}
      >
        Все
      </button>
      <button
        class="pill"
        class:active={catalogKind === "game"}
        type="button"
        onclick={() => (catalogKind = "game")}
      >
        Игры
      </button>
      <button
        class="pill"
        class:active={catalogKind === "mod"}
        type="button"
        onclick={() => (catalogKind = "mod")}
      >
        Моды
      </button>
    </div>
    <button class="btn btn-ghost" onclick={() => void loadCatalog()} disabled={launcher.catalogBusy}>
      {launcher.catalogBusy ? "Загрузка…" : "Обновить каталог"}
    </button>
  </div>

  {#if catalogError}
    <div class="banner bad" role="alert">{catalogError}</div>
  {/if}

  {#if launcher.catalogBusy && !catalog}
    <p class="empty muted">Загружаю каталог модов с GitHub…</p>
  {:else if catalog && filteredCatalog.length === 0}
    <div class="empty panel">
      <p>{catalog.mods.length === 0 ? "В этом каталоге пока нет модов." : "Ничего не найдено по запросу."}</p>
      <p class="faint">Источник: <span class="mono selectable">{catalog.source}</span></p>
    </div>
  {:else if catalog}
    <div class="summary faint">
      Источник: <span class="mono selectable">{catalog.source}</span> · проверка SHA-256 и автоустановка зависимостей
    </div>
    <ul class="list">
      {#each filteredCatalog as item (item.id)}
        <li class="card panel">
          <div class="top">
            <span class="title">{item.title}</span>
            <div class="badges">
              {#if item.kind === "game"}
                <span class="chip accent">Игра</span>
              {/if}
              {#if item.status === "installed"}
                <span class="chip ok">установлен</span>
              {:else if item.status === "update_available"}
                <span class="chip warn">обновление {item.installed_version} → {item.version}</span>
              {/if}
              {#if item.size_bytes > 0}
                <span class="chip idle">{formatSize(item.size_bytes)}</span>
              {/if}
            </div>
          </div>
          <div class="meta faint">
            <span class="mono selectable">{item.id}</span>
            <span class="mono">v{item.version}</span>
            <span class="mono">SDK {item.sdk_api}</span>
            {#if item.author}
              <span>от {item.author}</span>
            {/if}
            {#if item.dependencies.length > 0}
              <span>зависит от: <span class="mono">{item.dependencies.join(", ")}</span></span>
            {/if}
          </div>
          {#if item.description}
            <p class="desc muted">{item.description}</p>
          {/if}
          <div class="actions">
            {#if item.status === "not_installed"}
              <button
                class="btn btn-primary small"
                onclick={() => void installCatalogMod(item.id)}
                disabled={launcher.modsBusy || launcher.catalogBusy}
              >
                {installingId === item.id ? "Устанавливаю…" : "Установить"}
              </button>
            {:else if item.status === "update_available"}
              <button
                class="btn btn-primary small"
                onclick={() => void installCatalogMod(item.id)}
                disabled={launcher.modsBusy || launcher.catalogBusy}
              >
                {installingId === item.id ? "Обновляю…" : `Обновить до v${item.version}`}
              </button>
            {:else}
              {#if item.kind === "game"}
                <button
                  class="btn btn-primary small"
                  onclick={() => void selectGameProfile(item.id)}
                  disabled={launcher.modsBusy || activeGameProfile === item.id}
                >
                  {activeGameProfile === item.id ? "Активная игра" : "Выбрать игрой"}
                </button>
              {/if}
              <button
                class="link"
                onclick={() => void installCatalogMod(item.id)}
                disabled={launcher.modsBusy || launcher.catalogBusy}
              >
                {installingId === item.id ? "Переустанавливаю…" : "Переустановить"}
              </button>
            {/if}
          </div>
        </li>
      {/each}
    </ul>
  {/if}

  <div class="mods-dir">
    <Setting key="mods.catalog_url" placeholder="github:kaifaty/GothicAI" mono />
  </div>
{/if}

<style>
  .subtabs {
    display: flex;
    gap: 8px;
    padding-top: 14px;
    border-bottom: 1px solid var(--line);
  }
  .subtab {
    padding: 8px 14px;
    background: none;
    border: 0;
    border-bottom: 2px solid transparent;
    color: var(--text-2);
    font: inherit;
    font-size: 14px;
    cursor: pointer;
    margin-bottom: -1px;
  }
  .subtab:hover {
    color: var(--text);
  }
  .subtab.active {
    color: var(--text);
    font-weight: 700;
    border-bottom-color: var(--ember);
  }
  .toolbar {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 10px 14px;
    padding: 14px 0 12px;
  }
  .search {
    flex: 1 1 220px;
  }
  .kind-filter {
    display: inline-flex;
    gap: 4px;
    padding: 2px;
    border: 1px solid var(--line);
    border-radius: 6px;
    background: var(--bg);
  }
  .pill {
    padding: 4px 10px;
    border: 0;
    border-radius: 4px;
    background: none;
    color: var(--text-2);
    font: inherit;
    font-size: 13px;
    cursor: pointer;
  }
  .pill:hover {
    color: var(--text);
  }
  .pill.active {
    background: var(--ember);
    color: #fff;
    font-weight: 600;
  }
  .section-head {
    display: flex;
    align-items: center;
    justify-content: space-between;
    margin: 6px 0 8px;
    font-size: 14px;
  }
  .games-list {
    margin-bottom: 14px;
  }
  .active-game {
    border-color: var(--ember);
  }
  .chip.accent {
    background: rgba(212, 108, 44, 0.18);
    color: var(--ember);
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
    margin: 12px 0;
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
