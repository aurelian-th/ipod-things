export type ExtensionType =
  | "audio"
  | "customization"
  | "media"
  | "utility"
  | "connectivity"
  | "developer";

export interface CategoryInfo {
  id: ExtensionType;
  label: string;
  description: string;
}

export interface WhatsNewItem {
  id: string;
  title: string;
  summary: string;
  version: string;
}

export interface FirmwareFile {
  path: string;
  bytes: number;
  sha256: string;
  url: string;
}

export interface FirmwareCatalog {
  name: string;
  version: string;
  api: string;
  target: string;
  checks: number;
  output_bytes: number;
  requires_custom_build: boolean;
  files: Record<string, FirmwareFile>;
}

export interface ExtensionVersion {
  version: string;
  date?: string;
  changelog?: string;
  api: string;
  file: string;
  bytes: number;
  sha256: string;
  url: string;
}

export interface ExtensionItem {
  id: string;
  name: string;
  type: ExtensionType;
  version: string;
  author: string;
  note?: string;
  stability: string;
  api: string;
  default_enabled: boolean;
  requires_custom_core: boolean;
  description: string;
  changelog: string;
  file: string;
  bytes: number;
  sha256: string;
  url: string;
  icon?: string | null;
  versions?: ExtensionVersion[];
  source_repo?: string | null;
  source_url?: string | null;
}

export interface BundleFile {
  name: string;
  path: string;
  bytes: number;
  sha256: string;
  url: string;
}

export interface BundleVersion {
  version: string;
  date?: string;
  changelog?: string;
  total_bytes: number;
  files: BundleFile[];
}

export interface BundleItem {
  screenshots?: string[];
  id: string;
  folder: string;
  kind: "game" | "app";
  name: string;
  version: string;
  author: string;
  note?: string;
  description: string;
  changelog: string;
  icon?: string | null;
  total_bytes: number;
  files: BundleFile[];
  versions?: BundleVersion[];
  source_repo?: string | null;
  source_url?: string | null;
}

export interface RepoSourceStatus {
  repo: string;
  name?: string | null;
  description?: string | null;
  icon?: string | null;
  maintainer?: string | null;
  website?: string | null;
  url: string;
  official?: boolean;
  ok: boolean;
  error?: string | null;
  added_extensions: number;
  added_games: number;
  added_apps: number;
  total_extensions?: number;
  total_games?: number;
  total_apps?: number;
  skipped_duplicates?: number;
  skipped_incompatible?: number;
  extensions?: ExtensionItem[];
  games?: BundleItem[];
  apps?: BundleItem[];
}

export interface ThemeItem {
  id: string;
  name: string;
  author: string;
  version: string;
  appearances: string[];
  description: string;
  preview_colors?: Record<string, Record<string, string>>;
  file: string;
  bytes: number;
  sha256: string;
  url: string;
}

export interface InstalledTheme {
  id: string;
  name: string;
  appearances: string[];
  file_name: string;
  bytes: number;
  sha256: string;
}

export interface CustomIconSwap {
  owner: string;
  asset: string;
  image_base64: string;
  auto_reflect: boolean;
}

export interface CustomThemeAppearanceSpec {
  background: string;
  text: string;
  accent_fill: string;
  accent_text: string;
  on_accent: string;
  selection: string;
  cover_border: string;
  icon_tint: string;
  flat_selection: boolean;
  flat_now_playing: boolean;
  flat_icons: boolean;
  menu_covers_default: boolean;
  rounded_ui?: boolean;
  glass_ui?: boolean;
  no_split_screen?: boolean;
  font_preset?: string | null;
  status_bar_top: string | null;
  status_bar_bottom: string | null;
  status_bar_border: string | null;
  status_bar_gloss: boolean;
  background_image_base64: string | null;
  icon_swaps: CustomIconSwap[];
}

export interface CustomThemeSpec {
  id: string;
  name: string;
  light: CustomThemeAppearanceSpec | null;
  dark: CustomThemeAppearanceSpec | null;
}

export interface Catalog {
  apple_game_previews?: { guid: string; name: string; screenshots: string[] }[];
  schema: number;
  repo: string;
  repo_name?: string | null;
  repo_description?: string | null;
  repo_icon?: string | null;
  maintainer?: string | null;
  website?: string | null;
  branch: string;
  backbone_disclaimer: string;
  custom_build_notice: string;
  whats_new: WhatsNewItem[];
  categories: CategoryInfo[];
  firmware: FirmwareCatalog;
  extensions: ExtensionItem[];
  games: BundleItem[];
  apps: BundleItem[];
  themes?: ThemeItem[];
  sources?: RepoSourceStatus[];
}

export const CUSTOM_REPOS_STORAGE_KEY = "revisionos.custom_repos.v1";

const VALID_REPO_SEGMENT = /^[A-Za-z0-9_.-]+$/;

export function normalizeRepoInput(raw: string): string {
  const trimmed = raw.trim();
  if (!trimmed) {
    throw new Error(
      "Enter a repository (owner/repo[@branch]), GitHub URL, or HTTPS catalog.json URL.",
    );
  }
  if (trimmed.startsWith("http://")) {
    throw new Error("Only HTTPS catalog URLs are allowed.");
  }
  if (trimmed.startsWith("https://")) {
    if (trimmed.endsWith(".json")) {
      return trimmed;
    }
    if (trimmed.startsWith("https://github.com/")) {
      const ghParts = trimmed
        .slice("https://github.com/".length)
        .replace(/\/+$/, "")
        .split("/")
        .filter(Boolean);
      let owner = "";
      let repo = "";
      let branch = "main";
      if (ghParts.length === 2) {
        [owner, repo] = ghParts;
      } else if (ghParts.length === 4 && ghParts[2] === "tree") {
        owner = ghParts[0];
        repo = ghParts[1];
        branch = ghParts[3];
      } else {
        throw new Error(`Unsupported GitHub repository URL: ${trimmed}`);
      }
      repo = repo.replace(/\.git$/, "");
      if (
        !VALID_REPO_SEGMENT.test(owner) ||
        !VALID_REPO_SEGMENT.test(repo) ||
        !VALID_REPO_SEGMENT.test(branch)
      ) {
        throw new Error("Repository name or branch contains invalid characters.");
      }
      return `https://raw.githubusercontent.com/${owner}/${repo}/${branch}/catalog.json`;
    }
    throw new Error("Custom HTTPS URL must point to a .json catalog file.");
  }
  const clean = trimmed.replace(/\/+$/, "");
  const atIdx = clean.indexOf("@");
  const repoPart = atIdx >= 0 ? clean.slice(0, atIdx) : clean;
  const branch = atIdx >= 0 ? clean.slice(atIdx + 1).trim() : "main";
  if (atIdx >= 0 && !branch) {
    throw new Error("Missing branch name after @.");
  }
  const segments = repoPart.split("/");
  if (segments.length !== 2 || !segments[0] || !segments[1]) {
    throw new Error(
      "Use owner/repo, owner/repo@branch, https://github.com/owner/repo, or https://.../catalog.json.",
    );
  }
  const owner = segments[0];
  const repo = segments[1].replace(/\.git$/, "");
  if (
    !VALID_REPO_SEGMENT.test(owner) ||
    !VALID_REPO_SEGMENT.test(repo) ||
    !VALID_REPO_SEGMENT.test(branch)
  ) {
    throw new Error("Repository name or branch contains invalid characters.");
  }
  return `https://raw.githubusercontent.com/${owner}/${repo}/${branch}/catalog.json`;
}

export function isApiCompatible(itemApi: string, coreApi: string): boolean {
  const parseApi = (raw: string): [number, number] | null => {
    const parts = raw.trim().replace(/^v/i, "").split(".");
    if (parts.length < 2) return null;
    const maj = Number.parseInt(parts[0], 10);
    const min = Number.parseInt(parts[1], 10);
    if (Number.isNaN(maj) || Number.isNaN(min)) return null;
    return [maj, min];
  };
  const a = parseApi(itemApi);
  const c = parseApi(coreApi);
  if (!a || !c) return false;
  return a[0] === c[0] && a[1] <= c[1];
}

export interface InstalledExtension {
  id: string;
  name: string;
  version: string;
  author: string;
  extension_type: ExtensionType | null;
  stability: string | null;
  file_name: string;
  bytes: number;
  sha256: string;
}

export interface InstalledBundle {
  id: string;
  folder: string;
  kind: string;
  name: string;
  version: string;
  total_bytes: number;
}

export type FirmwareLayout =
  | "revola_backbone"
  | "reprise_bootloader_with_revision_os"
  | "revola_root_legacy"
  | "reprise_os"
  | "mixed"
  | "fresh";

export interface IpodDriveSummary {
  root: string;
  label: string;
  layout: FirmwareLayout;
  has_revola_bin: boolean;
  installed_firmware_version?: string | null;
  has_loader_bin: boolean;
  has_reprise_osos: boolean;
  has_root_revola_bin: boolean;
  reprise_osos_matches_revola: boolean;
  migration_recommended: boolean;
  extensions_count: number;
  games_count: number;
  reprise_games_count: number;
  apple_games_count: number;
  apps_count: number;
  themes_count?: number;
}

export interface IpodScan {
  root: string;
  layout: FirmwareLayout;
  has_revola_bin: boolean;
  revola_bin_sha256: string | null;
  installed_firmware_version?: string | null;
  has_loader_bin: boolean;
  has_reprise_osos: boolean;
  has_reprise_loader: boolean;
  has_root_revola_bin: boolean;
  has_root_loader_bin: boolean;
  reprise_osos_matches_revola: boolean;
  migration_recommended: boolean;
  has_ipod_control: boolean;
  extensions: InstalledExtension[];
  games: InstalledBundle[];
  reprise_games: InstalledBundle[];
  apple_games_count: number;
  apps: InstalledBundle[];
  themes?: InstalledTheme[];
}

export interface ProgressEvent {
  step: string;
  detail: string;
  completed: number;
  total: number;
}

export interface CachedFirmwareStatus {
  has_ipsw: boolean;
  has_decrypted_osos: boolean;
}

export interface MigrationOptions {
  migrate_games_ro: boolean;
  cleanup_legacy_bins: boolean;
  upgrade_firmware: boolean;
  update_extensions: boolean;
}

export interface MigrationReport {
  source_layout: FirmwareLayout;
  migrated_games: string[];
  updated_extensions: string[];
  installed_homebrew: boolean;
  firmware_updated: boolean;
  cleaned_legacy_files: string[];
  notes: string[];
}

export type StoreAction =
  | { action: "install_extension"; id: string; version?: string; source_url?: string }
  | { action: "update_extension"; id: string; version?: string; source_url?: string }
  | { action: "remove_extension"; id: string }
  | { action: "install_game"; id: string; version?: string; source_url?: string }
  | { action: "update_game"; id: string; version?: string; source_url?: string }
  | { action: "remove_game"; id: string }
  | { action: "install_app"; id: string; version?: string; source_url?: string }
  | { action: "update_app"; id: string; version?: string; source_url?: string }
  | { action: "remove_app"; id: string };

export type ItemStatus =
  | { status: "up_to_date"; installed: string }
  | { status: "update_available"; installed: string; latest: string }
  | { status: "not_installed" };

export type VersionActionKind =
  | "installed"
  | "update"
  | "downgrade"
  | "reinstall"
  | "install";

export type StorePackageRef =
  | { kind: "extension"; item: ExtensionItem }
  | { kind: "game"; item: BundleItem }
  | { kind: "app"; item: BundleItem };

export interface UpdateCandidate {
  kind: "extension" | "game" | "app";
  id: string;
  name: string;
  installedVersion: string;
  latestVersion: string;
  changelog: string;
  sourceUrl?: string | null;
}

export interface ContentSelection {
  extensions: string[];
  games: string[];
  apps: string[];
}

export function getExtensionVersions(item: ExtensionItem): ExtensionVersion[] {
  if (item.versions && item.versions.length > 0) {
    return item.versions;
  }
  return [
    {
      version: item.version,
      date: "",
      changelog: item.changelog,
      api: item.api,
      file: item.file,
      bytes: item.bytes,
      sha256: item.sha256,
      url: item.url,
    },
  ];
}

export function getBundleVersions(item: BundleItem): BundleVersion[] {
  if (item.versions && item.versions.length > 0) {
    return item.versions;
  }
  return [
    {
      version: item.version,
      date: "",
      changelog: item.changelog,
      total_bytes: item.total_bytes,
      files: item.files,
    },
  ];
}

export function classifyVersionAction(
  installedVersion: string | null,
  installedSha256: string | null,
  targetVersion: string,
  targetSha256?: string | null,
): VersionActionKind {
  if (!installedVersion) return "install";
  const cmp = compareVersions(installedVersion, targetVersion);
  if (cmp < 0) return "update";
  if (cmp > 0) return "downgrade";
  if (targetSha256 && installedSha256 && installedSha256 !== targetSha256) {
    return "reinstall";
  }
  return "installed";
}

export function getCatalogPackagesForSource(
  catalog: Catalog,
  sourceRepoFilter?: string | null,
): { extensions: ExtensionItem[]; games: BundleItem[]; apps: BundleItem[] } {
  if (!sourceRepoFilter) {
    return {
      extensions: catalog.extensions,
      games: catalog.games,
      apps: catalog.apps,
    };
  }
  const src = catalog.sources?.find(
    (s) => s.repo === sourceRepoFilter || s.url === sourceRepoFilter,
  );
  if (src && !src.official) {
    const srcExts = src.extensions ?? [];
    const srcGames = src.games ?? [];
    const srcApps = src.apps ?? [];
    const hasEmbedded = srcExts.length > 0 || srcGames.length > 0 || srcApps.length > 0;
    const isEmptySource =
      (src.total_extensions ?? 0) === 0 &&
      (src.total_games ?? 0) === 0 &&
      (src.total_apps ?? 0) === 0 &&
      src.added_extensions === 0 &&
      src.added_games === 0 &&
      src.added_apps === 0;
    if (hasEmbedded || isEmptySource) {
      return {
        extensions: srcExts,
        games: srcGames,
        apps: srcApps,
      };
    }
  }
  const targetRepo = src?.repo ?? sourceRepoFilter;
  return {
    extensions: catalog.extensions.filter(
      (item) => (item.source_repo ?? catalog.repo) === targetRepo,
    ),
    games: catalog.games.filter(
      (item) => (item.source_repo ?? catalog.repo) === targetRepo,
    ),
    apps: catalog.apps.filter(
      (item) => (item.source_repo ?? catalog.repo) === targetRepo,
    ),
  };
}

export function searchStorePackages(
  catalog: Catalog,
  query: string,
  sourceRepoFilter?: string | null,
): StorePackageRef[] {
  const q = query.trim().toLowerCase();
  const scoped = getCatalogPackagesForSource(catalog, sourceRepoFilter);
  const matchesText = (fields: (string | undefined | null)[]) =>
    !q || fields.some((f) => (f ?? "").toLowerCase().includes(q));

  const out: StorePackageRef[] = [];
  for (const item of scoped.extensions) {
    if (
      matchesText([item.name, item.id, item.author, item.description, item.note, item.type, item.source_repo])
    ) {
      out.push({ kind: "extension", item });
    }
  }
  for (const item of scoped.games) {
    if (
      matchesText([item.name, item.id, item.author, item.description, item.note, "games", item.source_repo])
    ) {
      out.push({ kind: "game", item });
    }
  }
  for (const item of scoped.apps) {
    if (
      matchesText([item.name, item.id, item.author, item.description, item.note, "apps", item.source_repo])
    ) {
      out.push({ kind: "app", item });
    }
  }
  return out;
}

export function compareVersions(a: string, b: string): number {
  const parse = (raw: string) =>
    raw
      .trim()
      .replace(/^v/i, "")
      .split("-")[0]
      .split(".")
      .map((part) => Number.parseInt(part, 10) || 0);
  const pa = parse(a);
  const pb = parse(b);
  const len = Math.max(pa.length, pb.length);
  for (let i = 0; i < len; i += 1) {
    const da = pa[i] ?? 0;
    const db = pb[i] ?? 0;
    if (da < db) return -1;
    if (da > db) return 1;
  }
  return 0;
}

export function getExtensionStatus(item: ExtensionItem, scan: IpodScan | null): ItemStatus {
  if (!scan) return { status: "not_installed" };
  const installed = scan.extensions.find((ext) => ext.id === item.id);
  if (!installed) return { status: "not_installed" };
  if (
    compareVersions(installed.version, item.version) < 0 ||
    (installed.version === item.version && installed.sha256 !== item.sha256)
  ) {
    return { status: "update_available", installed: installed.version, latest: item.version };
  }
  return { status: "up_to_date", installed: installed.version };
}

export function getBundleStatus(
  item: BundleItem,
  scan: IpodScan | null,
  kind: "game" | "app",
): ItemStatus {
  if (!scan) return { status: "not_installed" };
  const list = kind === "game" ? scan.games : scan.apps;
  const installed = list.find((entry) => entry.id === item.id);
  if (!installed) return { status: "not_installed" };
  if (compareVersions(installed.version, item.version) < 0) {
    return { status: "update_available", installed: installed.version, latest: item.version };
  }
  return { status: "up_to_date", installed: installed.version };
}

export function computeUpdatesAvailable(catalog: Catalog, scan: IpodScan | null): UpdateCandidate[] {
  if (!scan) return [];
  const updates: UpdateCandidate[] = [];
  for (const ext of catalog.extensions) {
    const st = getExtensionStatus(ext, scan);
    if (st.status === "update_available") {
      updates.push({
        kind: "extension",
        id: ext.id,
        name: ext.name,
        installedVersion: st.installed,
        latestVersion: st.latest,
        changelog: ext.changelog,
        ...(ext.source_url ? { sourceUrl: ext.source_url } : {}),
      });
    }
  }
  for (const game of catalog.games) {
    const st = getBundleStatus(game, scan, "game");
    if (st.status === "update_available") {
      updates.push({
        kind: "game",
        id: game.id,
        name: game.name,
        installedVersion: st.installed,
        latestVersion: st.latest,
        changelog: game.changelog,
        ...(game.source_url ? { sourceUrl: game.source_url } : {}),
      });
    }
  }
  for (const app of catalog.apps) {
    const st = getBundleStatus(app, scan, "app");
    if (st.status === "update_available") {
      updates.push({
        kind: "app",
        id: app.id,
        name: app.name,
        installedVersion: st.installed,
        latestVersion: st.latest,
        changelog: app.changelog,
        ...(app.source_url ? { sourceUrl: app.source_url } : {}),
      });
    }
  }
  return updates;
}

export function buildUpdateAllActions(catalog: Catalog, scan: IpodScan): StoreAction[] {
  return computeUpdatesAvailable(catalog, scan).map((u) => {
    const src = u.sourceUrl ? { source_url: u.sourceUrl } : {};
    if (u.kind === "extension") return { action: "update_extension", id: u.id, ...src };
    if (u.kind === "game") return { action: "update_game", id: u.id, ...src };
    return { action: "update_app", id: u.id, ...src };
  });
}

export function ensureHomebrewRequirement(selection: ContentSelection): {
  selection: ContentSelection;
  autoAddedHomebrew: boolean;
} {
  const needsHomebrew = selection.games.length > 0 || selection.apps.length > 0;
  if (!needsHomebrew || selection.extensions.includes("homebrew")) {
    return { selection, autoAddedHomebrew: false };
  }
  return {
    selection: {
      ...selection,
      extensions: [...selection.extensions, "homebrew"],
    },
    autoAddedHomebrew: true,
  };
}

export function computePresetSelection(
  catalog: Catalog,
  preset: "recommended" | "minimal" | "everything",
): ContentSelection {
  if (preset === "minimal") {
    return { extensions: [], games: [], apps: [] };
  }
  if (preset === "everything") {
    return {
      extensions: catalog.extensions.map((e) => e.id),
      games: catalog.games.map((g) => g.id),
      apps: catalog.apps.map((a) => a.id),
    };
  }
  const extensions = catalog.extensions.filter((e) => e.default_enabled).map((e) => e.id);
  const games = catalog.games.map((g) => g.id);
  const apps = catalog.apps.map((a) => a.id);
  return ensureHomebrewRequirement({ extensions, games, apps }).selection;
}


export function filterExtensions(
  extensions: ExtensionItem[],
  category: "all" | ExtensionType,
  query: string,
): ExtensionItem[] {
  const q = query.trim().toLowerCase();
  return extensions.filter((ext) => {
    if (category !== "all" && ext.type !== category) return false;
    if (!q) return true;
    return (
      ext.name.toLowerCase().includes(q) ||
      ext.id.toLowerCase().includes(q) ||
      ext.description.toLowerCase().includes(q) ||
      ext.author.toLowerCase().includes(q)
    );
  });
}

export function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / (1024 * 1024)).toFixed(2)} MiB`;
}

export function describeDetectedLayout(layout: FirmwareLayout): {
  title: string;
  summary: string;
} {
  switch (layout) {
    case "reprise_bootloader_with_revision_os":
      return {
        title: "RevisionOS (booted via RepriseOS bootloader)",
        summary:
          "Your NOR uses the RepriseOS bootloader to boot /osos-cfw.bin, which already matches /Revision/Firmware/revision.bin. Keep /osos-cfw.bin and /cfw-loader.bin intact; core updates automatically update both.",
      };
    case "reprise_os":
      return {
        title: "RepriseOS installation detected",
        summary:
          "Found /osos-cfw.bin or /iPod_Control/Games_RO/ homebrew. Apple Click Wheel archival games stay untouched while unsigned homebrew and extensions migrate into /Revision/.",
      };
    case "revola_root_legacy":
      return {
        title: "Legacy root RevolaOS installation detected",
        summary:
          "Found root /revola.bin or /loader.bin. Migration moves them into /Revision/Firmware/, updates extensions, and cleans up the old root files.",
      };
    case "mixed":
      return {
        title: "Mixed RepriseOS and RevolaOS files detected",
        summary:
          "Found both /Revision/ and legacy root or RepriseOS files. Migration consolidates firmware, extensions, and games cleanly into /Revision/.",
      };
    case "revola_backbone":
      return {
        title: "RevisionOS / RevolaOS layout detected",
        summary: "Your iPod already uses the /Revision/ directory structure.",
      };
    default:
      return {
        title: "Stock or fresh iPod storage",
        summary: "No RepriseOS or RevolaOS firmware files were found on this drive yet.",
      };
  }
}

export function importSelectionFromScan(catalog: Catalog, scan: IpodScan): ContentSelection {
  const catalogExtIds = new Set(catalog.extensions.map((e) => e.id));
  const catalogGameIds = new Set(catalog.games.map((g) => g.id));
  const catalogAppIds = new Set(catalog.apps.map((a) => a.id));

  const extensions = scan.extensions
    .map((e) => e.id)
    .filter((id, idx, arr) => catalogExtIds.has(id) && arr.indexOf(id) === idx);
  const games = [...scan.games, ...scan.reprise_games]
    .map((g) => g.id)
    .filter((id, idx, arr) => catalogGameIds.has(id) && arr.indexOf(id) === idx);
  const apps = scan.apps
    .map((a) => a.id)
    .filter((id, idx, arr) => catalogAppIds.has(id) && arr.indexOf(id) === idx);

  return ensureHomebrewRequirement({ extensions, games, apps }).selection;
}

export function compareFirmwareVersions(a: string, b: string): number {
  const parse = (raw: string): number[] =>
    raw
      .trim()
      .replace(/^v/i, "")
      .split("-")[0]
      .split(".")
      .map((part) => {
        const n = Number.parseInt(part, 10);
        return Number.isNaN(n) ? 0 : n;
      });
  const pa = parse(a);
  const pb = parse(b);
  const len = Math.max(pa.length, pb.length, 3);
  for (let i = 0; i < len; i += 1) {
    const va = pa[i] ?? 0;
    const vb = pb[i] ?? 0;
    if (va !== vb) return va < vb ? -1 : 1;
  }
  return 0;
}

export function isFirmwareUpdateAvailable(
  installedVersion: string | null | undefined,
  catalogVersion: string | null | undefined,
): boolean {
  if (!catalogVersion || !catalogVersion.trim()) return false;
  if (!installedVersion || !installedVersion.trim()) return false;
  const cleanInstalled = installedVersion.trim();
  if (cleanInstalled.startsWith("0.0.0")) return true;
  return compareFirmwareVersions(cleanInstalled, catalogVersion) < 0;
}



