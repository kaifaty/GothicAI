<script lang="ts">
  import { onMount } from "svelte";
  import Header from "../components/Header.svelte";
  import { call } from "../lib/core";

  let { onBack }: { onBack: () => void } = $props();

  type Session = {
    state: string;
    reason?: string;
    address?: string;
    invitation?: string;
    players?: { id: number; online: boolean }[];
    self?: number;
    seconds?: number;
    save?: string;
  };
  const reasons: Record<string, string> = {
    invalid: "Приглашение недействительно. Проверьте адрес и попросите новый код.",
    full: "Группа заполнена. Подождите, пока освободится место.",
    protocol: "Версии игры различаются. Установите ту же версию, что у хозяина.",
    packages: "Пакеты игры различаются. Сверьте версии и порядок модов с хозяином.",
    timeout: "Нет ответа. Проверьте адрес и подключение к сети.",
    host_closed: "Хозяин закрыл соединение.",
    saved: "Мир сохранён. Совместная игра завершена.",
    disconnected: "Связь прервалась. Для возврата попросите новый код своего персонажа.",
    unavailable: "Совместная игра недоступна в этой сборке.",
    failed: "Не удалось выполнить действие. Проверьте адрес и повторите попытку.",
    save_failed: "Не удалось сохранить мир. Проверьте свободное место и права на запись.",
    left: "Вы отключились. Чтобы вернуться, запросите новый код своего персонажа.",
  };
  const slots = [1, 2, 3, 4];
  let session = $state<Session>({ state: "idle" });
  let joining = $state(false);
  let address = $state("");
  let advertised = $state("");
  let character = $state(1);
  let invitation = $state("");
  let invited = $state(0);
  let busy = $state(false);
  let failed = $state(false);
  let polling = false;
  let revision = 0;
  let expires: ReturnType<typeof setTimeout>;
  const hosting = $derived(session.state === "hosting");
  const waiting = $derived(session.state === "joining" || session.state === "starting");
  const active = $derived(hosting || waiting || session.state === "connected");
  const roster = $derived(session.players ?? []);
  const message = $derived(failed ? reasons.failed : session.reason && (reasons[session.reason] ?? reasons.failed));
  const offered = $derived(invitation.split("-")[1]);

  function clearCode() {
    clearTimeout(expires);
    invited = 0;
    invitation = "";
  }

  async function request(action: string, params: Record<string, unknown> = {}) {
    const poll = action === "status";
    if (busy || (poll && polling)) return;
    if (poll) polling = true;
    else {
      busy = true;
      clearCode();
    }
    const current = ++revision;
    try {
      const { invitation: code, ...next } = await call<Session>("coop." + action, params);
      if (current !== revision) return;
      if (poll && next.state === "hosting" && !next.reason && session.reason === "save_failed") next.reason = "save_failed";
      session = next;
      if (!poll) failed = false;
      if (action === "invite" && code) {
        invitation = code;
        invited = Number(params.character);
        expires = setTimeout(clearCode, 60000);
      }
      if (invited && (!hosting || roster.some(p => p.id === invited && p.online))) clearCode();
    } catch {
      if (current === revision) failed = true;
    } finally {
      if (poll) polling = false;
      else busy = false;
    }
  }

  onMount(() => {
    void request("status");
    const timer = setInterval(() => void request("status"), 500);
    return () => {
      revision++;
      clearInterval(timer);
      clearCode();
    };
  });

  function submit(e: SubmitEvent) {
    e.preventDefault();
    if (joining) void request("join", { address: address.trim(), invitation: invitation.trim() });
    else void request("host", { address: address.trim(), character, public: advertised.trim() });
  }
</script>

<Header subtitle="совместная игра">
  {#if !active}<button class="btn btn-ghost" disabled={busy} onclick={onBack}>Назад</button>{/if}
</Header>
<main>
  <div class="title">
    <h1 class="display">Луг</h1>
    <span class="chip" class:idle={!active} class:warn={waiting}>
      {hosting ? "Вы хозяин" : session.state === "connected" ? "В игре" : waiting ? "Подключение…" : "Закрытая игра"}
      {#if active && !waiting && session.seconds != null} · {Math.floor(session.seconds / 60)}:{String(session.seconds % 60).padStart(2, "0")}{/if}
    </span>
  </div>
  {#if message}
    <p role="status" class="notice" class:error={failed || session.state === "error" || session.reason === "save_failed"}>{message}</p>
  {/if}
  {#if session.save}<p class="mono selectable">{session.save}</p>{/if}
  <div class="columns">
    {#if !active}
      <form onsubmit={submit}>
        <div class="modes">
          <button type="button" class="link" aria-pressed={!joining} disabled={busy} onclick={() => { joining = false; clearCode(); }}>Открыть мир</button>
          <button type="button" class="link" aria-pressed={joining} disabled={busy} onclick={() => { joining = true; clearCode(); }}>Войти по адресу</button>
        </div>
        <label>{joining ? "Адрес хозяина" : "Ваш адрес и порт"}
          <input name="address" type="text" required placeholder="IPv4:порт" bind:value={address} disabled={busy} spellcheck="false" />
        </label>
        {#if joining}
          <label>Код приглашения
            <input name="invitation" type="password" required autocomplete="off" disabled={busy} bind:value={invitation} />
          </label>
          <p class="muted">{offered && /^[1-4]$/.test(offered) ? `Приглашение для персонажа ${offered}.` : "Для возвращения нужен новый код того же персонажа."}</p>
        {:else}
          <p class="muted">В локальной сети передайте другу этот адрес и личный код.</p>
          <details>
            <summary>Прямой вход через интернет</summary>
            <label>Внешний IPv4 и порт UDP
              <input name="public" type="text" placeholder="IPv4:порт" bind:value={advertised} disabled={busy} />
            </label>
            <p class="muted">Направьте внешний порт UDP на ваш локальный адрес. При NAT провайдера прямой вход может быть недоступен.</p>
          </details>
        {/if}
        <button class="btn btn-primary" disabled={busy || !address.trim() || (joining && !invitation.trim())}>
          {joining ? (session.state === "closed" && session.reason !== "host_closed" ? "Вернуться" : "Войти") : "Создать игру"}
        </button>
      </form>
    {:else}
      <section>
        <h2 class="display">{waiting ? "Подключение…" : hosting ? "Приглашения" : "Вы в группе"}</h2>
        <p class="mono selectable">{hosting ? advertised.trim() || address : address}</p>
        {#if hosting}
          {#if invited}
            <label>Код для персонажа {invited}
              <input type="text" name="invitation" readonly value={invitation} onfocus={e => e.currentTarget.select()} onclick={e => e.currentTarget.select()} />
            </label>
            <p class="muted">Скопируйте код и передайте его лично другу. Код действует минуту.</p>
          {:else}
            <p class="muted">Выберите персонажа для друга. Передайте ему адрес и личный код. После разрыва выдайте новый код для того же места.</p>
          {/if}
        {:else if !waiting}
          <p class="muted">Ваш персонаж остаётся в мире при разрыве связи. Когда хозяин выйдет, игра завершится для всех.</p>
        {/if}
        <button class="btn btn-stop" disabled={busy} onclick={() => request("leave")}>
          {hosting ? "Сохранить и выйти" : "Отключиться"}
        </button>
      </section>
    {/if}
    <aside class="panel">
      <h2 class="display">{active ? "Группа" : joining ? "Приглашение" : "Выберите персонажа"}</h2>
      {#if !active && joining}
        <p class="muted">Хозяин закрепляет за вами одного из четырёх персонажей. Вставьте полученный от него код в течение минуты.</p>
      {:else}
        {#each slots as id}
          {@const player = roster.find(p => p.id === id)}
          {@const me = id === session.self}
          {#if !active}
            <label class="row" class:selected={character === id}>
              <input type="radio" name="character" value={id} bind:group={character} disabled={busy} />
              Персонаж {id}
            </label>
          {:else}
            <div class="row" data-character={id}>
              <span>Персонаж {id}{me ? " · вы" : ""}</span>
              {#if me || player?.online}
                <span class="chip">В сети</span>
              {:else if hosting}
                <button class="link" disabled={busy} onclick={() => request("invite", { character: id })}>
                  {player ? "Новый код" : "Пригласить"}
                </button>
              {:else}
                <span class="faint">{player ? "Нет связи" : "Свободно"}</span>
              {/if}
            </div>
          {/if}
        {/each}
      {/if}
    </aside>
  </div>
</main>

<style>
  main { max-width: 990px; margin: auto; padding: 18px 32px 32px; }
  .title, .modes, .row { display: flex; align-items: center; gap: 16px; }
  h1 { font-size: 50px; }
  h2 { font-size: 25px; }
  .columns { display: grid; grid-template-columns: 1fr 1fr; gap: 36px; margin-top: 16px; align-items: start; }
  section, form, label, aside { display: grid; gap: 14px; min-width: 0; }
  label { gap: 5px; }
  input { min-width: 0; width: 100%; }
  input[type="radio"] { width: 18px; }
  .modes { border-bottom: 1px solid var(--border); }
  .modes button { color: var(--text-2); border-bottom: 2px solid transparent; font-size: 18px; }
  .modes [aria-pressed="true"] { border-color: var(--ember); color: var(--ember); }
  aside { padding: 18px 22px; gap: 8px; }
  .row { min-height: 47px; justify-content: space-between; border-top: 1px solid var(--line); }
  label.row { justify-content: flex-start; cursor: pointer; padding: 0 12px; }
  .selected { color: var(--ember); background: var(--selected); }
  .notice { color: var(--ok); }
  .error { color: var(--bad-text); }
  .selectable { overflow-wrap: anywhere; }
  @media (max-width: 730px) {
    .columns { grid-template-columns: 1fr; gap: 18px; }
  }
</style>
