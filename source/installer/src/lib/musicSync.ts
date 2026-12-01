import { backendAvailable, createChannel, invoke } from "./backend.ts";
import type {
  HostAudioPreview,
  MusicLibraryScan,
  MusicSyncReport,
} from "./musicSyncLogic.ts";
import type { ProgressEvent } from "./storeLogic.ts";

export async function scanIpodMusic(root: string): Promise<MusicLibraryScan> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to inspect your iPod music library.");
  }
  return invoke<MusicLibraryScan>("scan_ipod_music", { root });
}

export async function pickMusicFiles(): Promise<string[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to choose audio files.");
  }
  return invoke<string[]>("pick_music_files");
}

export async function pickMusicFolders(): Promise<string[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to choose music folders.");
  }
  return invoke<string[]>("pick_music_folders");
}

export async function inspectMusicPaths(paths: string[]): Promise<HostAudioPreview[]> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to inspect dropped audio files.");
  }
  return invoke<HostAudioPreview[]>("inspect_music_paths", { paths });
}

export async function saveIpodFirewireGuid(root: string, guid: string): Promise<string> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to save the FireWire GUID.");
  }
  return invoke<string>("save_ipod_firewire_guid", { root, guid });
}

export async function syncIpodMusic(
  root: string,
  addPaths: string[],
  removeTrackIds: number[],
  firewireGuid: string | null,
  saveGuidToSysinfo: boolean,
  onProgress?: (event: ProgressEvent) => void,
): Promise<MusicSyncReport> {
  if (!backendAvailable()) {
    throw new Error("Open Revision Manager to sync music to your iPod.");
  }
  const onEvent = createChannel<ProgressEvent>();
  onEvent.onmessage = (event) => onProgress?.(event);
  return invoke<MusicSyncReport>("sync_ipod_music", {
    root,
    addPaths,
    removeTrackIds,
    firewireGuid: firewireGuid?.trim() ? firewireGuid.trim() : null,
    saveGuidToSysinfo,
    onEvent,
  });
}

export async function cancelMusicSync(): Promise<void> {
  if (!backendAvailable()) return;
  return invoke<void>("cancel_music_sync");
}
