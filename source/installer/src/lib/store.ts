import { backendAvailable, createChannel, invoke } from "./backend.ts";
import {
  CUSTOM_REPOS_STORAGE_KEY,
  type CachedFirmwareStatus,
  type Catalog,
  type CustomThemeSpec,
  type InstalledTheme,
  type IpodDriveSummary,
  type IpodScan,
  type MigrationOptions,
  type MigrationReport,
  type ProgressEvent,
  type StoreAction,
  type ThemeItem,
} from "./storeLogic.ts";

export function loadCustomRepoUrls(): string[] {
  if (typeof globalThis.localStorage === "undefined") return [];
  try {
    const raw = globalThis.localStorage.getItem(CUSTOM_REPOS_STORAGE_KEY);
    if (!raw) return [];
    const parsed = JSON.parse(raw);
    return Array.isArray(parsed)
      ? parsed.filter((v): v is string => typeof v === "string" && v.trim().length > 0)
      : [];
  } catch {
    return [];
  }
}

export function saveCustomRepoUrls(urls: string[]): void {
  if (typeof globalThis.localStorage === "undefined") return;
  try {
    globalThis.localStorage.setItem(CUSTOM_REPOS_STORAGE_KEY, JSON.stringify(urls));
  } catch {
    // Ignore storage quota / privacy mode failures in desktop WebView.
  }
}

export interface ApplyReport {
  installed_extensions: string[];
  removed_extensions: string[];
  installed_games: string[];
  removed_games: string[];
  installed_apps: string[];
  removed_apps: string[];
}

export interface UninstallReport {
  removed_paths: string[];
  kept_user_data: boolean;
}

export interface NorBackupEntry {
  device_dir: string;
  sha256: string;
  path: string;
  bytes: number;
}

export async function fetchRevisionCatalog(
  catalogUrl?: string,
  extraCatalogUrls?: string[],
): Promise<Catalog> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to fetch the catalog.");
  }
  return invoke<Catalog>("fetch_revision_catalog", {
    catalogUrl: catalogUrl ?? null,
    extraCatalogUrls: extraCatalogUrls ?? loadCustomRepoUrls(),
  });
}

export async function detectIpodDrives(): Promise<IpodDriveSummary[]> {
  if (!backendAvailable()) return [];
  return invoke<IpodDriveSummary[]>("detect_ipod_drives");
}

export async function pickIpodDrive(): Promise<IpodDriveSummary | null> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to select an iPod drive.");
  }
  return invoke<IpodDriveSummary | null>("pick_ipod_drive");
}

export async function scanIpodDrive(root: string): Promise<IpodScan> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to inspect your iPod.");
  }
  return invoke<IpodScan>("scan_ipod_drive", { root });
}

export async function getCachedFirmwareStatus(): Promise<CachedFirmwareStatus> {
  if (!backendAvailable()) return { has_ipsw: false, has_decrypted_osos: false };
  return invoke<CachedFirmwareStatus>("cached_firmware_status");
}

export async function cancelStoreTask(): Promise<void> {
  if (!backendAvailable()) return;
  return invoke<void>("cancel_store_task");
}

export async function applyStoreChanges(
  root: string,
  actions: StoreAction[],
  onProgress?: (event: ProgressEvent) => void,
  catalogUrl?: string,
  extraCatalogUrls?: string[],
): Promise<ApplyReport> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to modify iPod files.");
  }
  const onEvent = createChannel<ProgressEvent>();
  onEvent.onmessage = (event) => onProgress?.(event);
  return invoke<ApplyReport>("apply_store_changes", {
    root,
    actions,
    catalogUrl: catalogUrl ?? null,
    extraCatalogUrls: extraCatalogUrls ?? loadCustomRepoUrls(),
    onEvent,
  });
}

export async function diskModeUpgradeFirmware(
  root: string,
  onProgress?: (event: ProgressEvent) => void,
  catalogUrl?: string,
): Promise<void> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to upgrade core firmware.");
  }
  const onEvent = createChannel<ProgressEvent>();
  onEvent.onmessage = (event) => onProgress?.(event);
  return invoke<void>("disk_mode_upgrade_firmware", {
    root,
    catalogUrl: catalogUrl ?? null,
    onEvent,
  });
}

export async function importDecryptedOsos(catalogUrl?: string): Promise<CachedFirmwareStatus> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to import firmware.");
  }
  return invoke<CachedFirmwareStatus>("import_decrypted_osos", {
    catalogUrl: catalogUrl ?? null,
  });
}

export async function diskModeUninstall(
  root: string,
  keepUserData: boolean,
): Promise<UninstallReport> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to remove RevisionOS files.");
  }
  return invoke<UninstallReport>("disk_mode_uninstall", {
    root,
    keepUserData,
  });
}

export async function ejectIpodDrive(root: string): Promise<string> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to eject your iPod.");
  }
  return invoke<string>("eject_ipod_drive", { root });
}

export async function listNorBackups(): Promise<NorBackupEntry[]> {
  if (!backendAvailable()) return [];
  return invoke<NorBackupEntry[]>("list_nor_backups");
}

export async function openBackupsFolder(): Promise<void> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to open backups.");
  }
  return invoke<void>("open_backups_folder");
}

export async function migrateIpodDrive(
  root: string,
  options: MigrationOptions,
  onProgress?: (event: ProgressEvent) => void,
  catalogUrl?: string,
  extraCatalogUrls?: string[],
): Promise<MigrationReport> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to migrate your iPod.");
  }
  const onEvent = createChannel<ProgressEvent>();
  onEvent.onmessage = (event) => onProgress?.(event);
  return invoke<MigrationReport>("migrate_ipod_drive", {
    root,
    options,
    catalogUrl: catalogUrl ?? null,
    extraCatalogUrls: extraCatalogUrls ?? loadCustomRepoUrls(),
    onEvent,
  });
}

export async function installCatalogTheme(
  root: string,
  theme: ThemeItem,
): Promise<InstalledTheme> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to install themes on your iPod.");
  }
  return invoke<InstalledTheme>("install_catalog_theme", { root, theme });
}

export async function installLocalRvtFiles(
  root: string,
  paths: string[],
): Promise<InstalledTheme[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to install local .rvt files.");
  }
  return invoke<InstalledTheme[]>("install_local_rvt_files", { root, paths });
}

export async function removeIpodTheme(root: string, fileName: string): Promise<void> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to remove themes.");
  }
  return invoke<void>("remove_ipod_theme", { root, fileName });
}

export async function compileAndInstallTheme(
  root: string,
  spec: CustomThemeSpec,
): Promise<InstalledTheme> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to pack and install custom themes.");
  }
  return invoke<InstalledTheme>("compile_and_install_theme", { root, spec });
}

export async function exportCustomTheme(spec: CustomThemeSpec): Promise<string | null> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to export .rvt theme files.");
  }
  return invoke<string | null>("export_custom_theme", { spec });
}

export async function pickRvtFiles(): Promise<string[]> {
  if (!backendAvailable()) return [];
  return invoke<string[]>("pick_rvt_files");
}

export async function pickFontFiles(): Promise<string[]> {
  if (!backendAvailable()) return [];
  return invoke<string[]>("pick_font_files");
}

export async function installFontFiles(root: string, paths: string[]): Promise<string[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to install fonts to your iPod.");
  }
  return invoke<string[]>("install_font_files", { root, paths });
}

export async function readImageAsDataUrl(path: string): Promise<string> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to load local image files.");
  }
  return invoke<string>("read_image_as_data_url", { path });
}
