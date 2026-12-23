import { backendAvailable, createChannel, invoke } from "./backend.ts";

export interface Game {
  guid: string;
  name: string;
  version: string;
  bytes: number;
  allocated_bytes?: number | null;
  cover: string | null;
  screenshots: string[];
  blocked: string | null;
}

export interface GameLibrary {
  review_id: string;
  installed: Game[];
  available: Game[];
  warnings: string[];
  authorization_present: boolean;
  free_bytes: number | null;
  space_margin?: number;
}

export interface GameInstallProgress {
  name: string;
  done: number;
  total: number;
}

export type GameTab = "apple" | "homebrew";

export interface SelectionSummary {
  games: Game[];
  count: number;
  totalBytes: number;
  exceedsFreeSpace: boolean;
  remainingBytes: number | null;
}

export const EMPTY_GAME_LIBRARY: GameLibrary = {
  review_id: "",
  installed: [],
  available: [],
  warnings: [],
  authorization_present: false,
  free_bytes: null,
};

export async function pickGameSources(folders: boolean): Promise<string[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to choose game files or folders.");
  }
  return invoke<string[]>("pick_game_sources", { folders });
}

export async function scanGames(root: string, paths: string[]): Promise<GameLibrary> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to scan iPod games.");
  }
  return invoke<GameLibrary>("scan_games", { root, paths });
}

export async function installGames(
  root: string,
  paths: string[],
  selected: string[],
  reviewId: string,
  onProgress?: (event: GameInstallProgress) => void,
): Promise<string[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to install iPod games.");
  }
  const onEvent = createChannel<GameInstallProgress>();
  onEvent.onmessage = (event) => onProgress?.(event);
  return invoke<string[]>("install_games", {
    root,
    paths,
    selected,
    reviewId,
    onEvent,
  });
}

export async function cancelGames(): Promise<void> {
  if (!backendAvailable()) return;
  return invoke<void>("cancel_games");
}

export function mergeSourcePaths(existing: string[], incoming: string[]): string[] {
  const seen = new Set<string>();
  const merged: string[] = [];
  for (const raw of [...existing, ...incoming]) {
    const trimmed = raw.trim();
    if (!trimmed || seen.has(trimmed)) continue;
    seen.add(trimmed);
    merged.push(trimmed);
  }
  return merged;
}

export function mergeGameScreenshots(
  primary: readonly string[] | null | undefined,
  bundled: readonly string[] | null | undefined,
): string[] {
  const seen = new Set<string>();
  const out: string[] = [];
  for (const src of [...(primary ?? []), ...(bundled ?? [])]) {
    const trimmed = src.trim();
    if (!trimmed || seen.has(trimmed)) continue;
    seen.add(trimmed);
    out.push(trimmed);
  }
  return out;
}

export function filterGames(games: readonly Game[], query: string): Game[] {
  const needle = query.trim().toLowerCase();
  if (!needle) return [...games];
  return games.filter(
    (g) =>
      g.name.toLowerCase().includes(needle) ||
      g.guid.toLowerCase().includes(needle) ||
      g.version.toLowerCase().includes(needle),
  );
}

export function installedGuidSet(library: GameLibrary): Set<string> {
  return new Set(library.installed.map((g) => g.guid));
}

export function isGameSelectable(game: Game, installedGuids: ReadonlySet<string>): boolean {
  return !game.blocked && !installedGuids.has(game.guid);
}

export function selectableGameGuids(library: GameLibrary): string[] {
  const installed = installedGuidSet(library);
  return library.available.filter((g) => isGameSelectable(g, installed)).map((g) => g.guid);
}

export function reconcileSelectedGuids(
  selected: ReadonlySet<string>,
  library: GameLibrary,
): Set<string> {
  const allowed = new Set(selectableGameGuids(library));
  const next = new Set<string>();
  for (const guid of selected) {
    if (allowed.has(guid)) next.add(guid);
  }
  return next;
}

export function summarizeSelection(
  library: GameLibrary,
  selected: ReadonlySet<string>,
): SelectionSummary {
  const installed = installedGuidSet(library);
  const games = library.available.filter(
    (g) => selected.has(g.guid) && isGameSelectable(g, installed),
  );
  const totalBytes = games.reduce((sum, g) => sum + Math.max(0, g.bytes), 0);
  const free = library.free_bytes;
  const allocated = games.reduce((sum, g) => sum + (g.allocated_bytes ?? g.bytes), 0);
  const remainingBytes = free === null ? null : free - allocated;
  const exceedsFreeSpace =
    games.length > 0 && remainingBytes !== null && remainingBytes < (library.space_margin ?? 0);
  return {
    games,
    count: games.length,
    totalBytes,
    exceedsFreeSpace,
    remainingBytes,
  };
}

export function basenameOfPath(path: string): string {
  const normalized = path.replace(/[\\/]+$/, "");
  const idx = Math.max(normalized.lastIndexOf("/"), normalized.lastIndexOf("\\"));
  return idx >= 0 ? normalized.slice(idx + 1) : normalized;
}
