import type { Catalog } from "./storeLogic.ts";
import type { Game, GameTab } from "./games.ts";

// A preview never becomes an install source. The Store owns homebrew downloads.
export function catalogPreviews(catalog: Catalog | null, tab: GameTab): Game[] {
  if (!catalog) return [];
  const previews = new Map<string, Game>();
  function add(id: string, name: string, urls: string[] = []) {
    const key = id.trim().toLowerCase();
    if (!key || !name.trim()) return;
    const entry = previews.get(key) ?? {
      guid: id,
      name,
      version: "",
      bytes: 0,
      screenshots: [] as string[],
      cover: null,
      blocked: null,
    };
    for (const value of urls) {
      if (entry.screenshots.length >= 6) break;
      try {
        const url = new URL(value);
        if (url.protocol !== "https:" || url.username || url.password) continue;
        if (!entry.screenshots.includes(url.href)) entry.screenshots.push(url.href);
      } catch {
        continue;
      }
    }
    if (entry.screenshots.length) previews.set(key, entry);
  }
  if (tab === "apple") {
    for (const game of catalog.apple_game_previews ?? [])
      add(game.guid, game.name, game.screenshots);
  } else {
    for (const game of catalog.games) add(game.id, game.name, game.screenshots);
    for (const source of catalog.sources ?? []) {
      if (source.ok)
        for (const game of source.games ?? []) add(game.id, game.name, game.screenshots);
    }
  }
  return [...previews.values()];
}
