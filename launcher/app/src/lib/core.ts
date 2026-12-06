// The launcher core (Python, `gothic-launcher control`) behind the Rust bridge: requests and events.
// Method names, params and shapes are documented in launcher/core/src/gothic_launcher/control.py.
import { invoke } from "@tauri-apps/api/core";
import { listen, type UnlistenFn } from "@tauri-apps/api/event";

export type Check = { id: string; ok: boolean | null; title: string; detail: string };
export type Part = { enabled: boolean; providers: Check[] };
export type Providers = { brain: Part; voice: Part; speech: Part };

export type Settings = {
  game: { dir: string | null; profile?: string | null; dev_mode: boolean; chat_scale: number | null };
  llm: { backend: string; model: string | null; base_url: string | null; reasoning_effort: string };
  voice: {
    enabled: boolean;
    provider: string;
    fallback: string;
    voxtral_url: string | null;
    mic_device: string | null;
  };
  tts: {
    enabled: boolean;
    provider: string;
    fallback: string;
    voxcpm_url: string | null;
    loudness: number | "none" | null;
  };
  mods: { enabled: boolean; dir: string | null; disabled: string[]; catalog_url: string | null };
  paths: { repo: string | null; uv: string | null; game_bin: string | null; game_home: string | null };
};

export type ModInfo = {
  id: string;
  version: string;
  sdk_api: string;
  kind?: "mod" | "game";
  title: string;
  description: string;
  dependencies: string[];
  load_after: string[];
  conflicts: string[];
  enabled: boolean;
  load_order: number | null;
  has_content: boolean;
  path: string;
  errors: string[];
};

export type ModsInventory = {
  dir: string;
  enabled: boolean;
  mods: ModInfo[];
  games?: ModInfo[];
  load_order: string[];
  errors: string[];
};

export type ModExportResult = {
  id: string;
  version: string;
  path: string;
  sha256: string;
  size_bytes: number;
};

export type CatalogEntry = {
  id: string;
  version: string;
  sdk_api: string;
  kind?: "mod" | "game";
  title: string;
  description: string;
  dependencies: string[];
  load_after: string[];
  conflicts: string[];
  url: string;
  sha256: string;
  size_bytes: number;
  author: string;
  tags: string[];
  homepage: string;
  installed_version: string | null;
  status: "not_installed" | "installed" | "update_available";
};

export type CatalogView = {
  source: string;
  url: string;
  mods: CatalogEntry[];
};

export type Health = { ok: boolean; service?: string; game?: boolean; providers?: { name: string; ok?: boolean }[] };
export type ServiceState = { state: string; detail: string; health?: Health };

export type Session = {
  state: "waiting" | "running" | "stopped";
  mode: string;
  save: string | null;
  started: number;
  ended?: number;
  log_dir: string;
  services: Record<string, ServiceState>;
  voice_enabled?: boolean;
  tts_enabled?: boolean;
  failed: { proc: string; detail: string } | null;
  code: number | null;
};

export type JournalEntry = {
  t: number;
  kind: string;
  npc?: string;
  name?: string;
  text?: string;
  via?: string;
  asr?: string;
  latency_s?: number;
  llm?: string;
  first_token_s?: number;
  total_s?: number;
  action?: string;
  arguments?: Record<string, unknown>;
  seconds?: number;
  detail?: string;
};

export type Mic = { index: number; name: string; default: boolean };
export type FoundGame = { path: string; ok: boolean | null; checks: Check[] };
export type VoiceResult = { text: string; provider: string; audio_s: number; latency_s: number };
export type SpeechResult = { text: string; provider: string; first_chunk_s: number; audio_s: number; latency_s: number };

export type ServiceEvent = { proc: string; kind: string; detail: string; data: Health | null };

/** One commit the personal Ryzen install is missing: a merged PR or a direct commit to main. */
export type UpdateChange = { pr: number | null; title: string };

/** The personal Ryzen install against origin/main (`scripts/ryzen-play.sh __status`), null elsewhere. */
export type Update = {
  current: boolean;
  behind: number;
  built: boolean;
  latest_failed: boolean;
  head: string;
  target: string;
  changes: UpdateChange[];
  /** The last automatic update run, as ~/gothic-ai/play-update.json has it. */
  report: { time: string; result: string; error?: string } | null;
  /** The automatic update unit is installed: the window can run it. */
  auto: boolean;
  updating: {
    state: "running" | "finished";
    detail: string;
    started: number;
    result: string | null;
    error: string | null;
  } | null;
};

export type State = {
  configured: boolean;
  problems: string[];
  settings: Settings;
  secrets: Record<string, boolean>;
  signed_in: boolean;
  last_save: { slot: string; time: number } | null;
  session: Session | null;
  journal: JournalEntry[];
  paths: { config: string; logs: string; game_home: string; mods: string };
  update?: Update | null;
};

export type CoreMessage =
  | { event: "ready"; data: Record<string, never> }
  | { event: "session"; data: Session }
  | { event: "service"; data: ServiceEvent }
  | { event: "journal"; data: JournalEntry }
  | { event: "voice_test"; data: { level?: number; partial?: string } }
  | { event: "update"; data: Update | null }
  | { event: "core_exit"; data: Record<string, never> }
  | { event: "error"; data: { detail: string } };

export function call<T>(method: string, params: Record<string, unknown> = {}): Promise<T> {
  return invoke<T>("core_call", { method, params });
}

export function onCore(handler: (msg: CoreMessage) => void): Promise<UnlistenFn> {
  return listen<CoreMessage>("core", (e) => handler(e.payload));
}

/** The launcher window hides; the menu bar icon stays (while the game runs). */
export const toMenuBar = () => invoke("to_menu_bar");
export const showWindow = () => invoke("show_window");
/** Stops the game and the services and quits (after the player confirmed `quit_requested`). */
export const quitApp = () => invoke("quit_app");
/** Starts the launcher again from its (rebuilt) binary, after the core finished an update. */
export const restartApp = () => invoke("restart_app");
/** Quitting while the game runs: the window asks first. */
export const onQuitRequested = (handler: () => void) => listen("quit_requested", handler);
export const reveal = (path: string) => invoke("reveal", { path });
export const openFolder = (path: string) => invoke("open_folder", { path });
