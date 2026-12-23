export const SUPPORTED_AUDIO_EXTENSIONS = [
  "flac",
  "opus",
  "ogg",
  "oga",
  "wv",
  "m4a",
  "m4b",
  "mp4",
  "mp3",
  "wav",
  "aif",
  "aiff",
  "aifc",
  "afc",
] as const;

export interface MusicTrackSummary {
  track_id: number;
  db_track_id: string;
  title: string;
  artist: string;
  album: string;
  genre: string;
  filetype: string;
  location: string;
  duration_ms: number;
  bitrate_kbps: number;
  sample_rate_hz: number;
  file_size: number;
  has_artwork: boolean;
  is_flac: boolean;
}

export interface MusicLibraryScan {
  root: string;
  has_itunesdb: boolean;
  has_artworkdb: boolean;
  has_flac_extension: boolean;
  firewire_guid: string | null;
  guid_source: string | null;
  track_count: number;
  flac_count: number;
  total_audio_bytes: number;
  tracks: MusicTrackSummary[];
}

export interface HostAudioPreview {
  path: string;
  file_name: string;
  title: string;
  artist: string;
  album: string;
  ext: string;
  duration_ms: number;
  bitrate_kbps: number;
  sample_rate_hz: number;
  file_size: number;
  has_cover_art: boolean;
  error: string | null;
}

export interface MusicSyncReport {
  added_tracks: number;
  skipped_duplicates: number;
  removed_tracks: number;
  artwork_added: number;
  copied_bytes: number;
  total_tracks: number;
  warnings: string[];
}

export interface MusicQueueSummary {
  addCount: number;
  validAddCount: number;
  invalidAddCount: number;
  flacAddCount: number;
  artworkAddCount: number;
  addBytes: number;
  removeCount: number;
  needsFlacExtension: boolean;
}

export function isSupportedAudioPath(filePath: string): boolean {
  const dot = filePath.lastIndexOf(".");
  if (dot < 0 || dot + 1 >= filePath.length) return false;
  const ext = filePath.slice(dot + 1).toLowerCase();
  return (SUPPORTED_AUDIO_EXTENSIONS as readonly string[]).includes(ext);
}

export function normalizeFirewireGuidInput(raw: string): string {
  const trimmed = raw.trim().replace(/^0x/i, "");
  return trimmed.replace(/[-\s:]/g, "").toUpperCase();
}

export function validateFirewireGuid(raw: string): { valid: boolean; normalized: string; error: string | null } {
  const normalized = normalizeFirewireGuidInput(raw);
  if (!normalized) {
    return {
      valid: false,
      normalized,
      error: "Enter your iPod's 16-character FireWire GUID (for example 000A270012345678).",
    };
  }
  if (!/^[0-9A-F]{16}$/.test(normalized)) {
    return {
      valid: false,
      normalized,
      error: "FireWire GUID must be exactly 16 hexadecimal characters (8 bytes).",
    };
  }
  return { valid: true, normalized, error: null };
}

export function mergeQueuedPreviews(
  existing: HostAudioPreview[],
  incoming: HostAudioPreview[],
): HostAudioPreview[] {
  const seen = new Set(existing.map((item) => item.path));
  const merged = [...existing];
  for (const item of incoming) {
    if (!seen.has(item.path)) {
      seen.add(item.path);
      merged.push(item);
    }
  }
  return merged;
}

export function filterLibraryTracks(tracks: MusicTrackSummary[], query: string): MusicTrackSummary[] {
  const q = query.trim().toLowerCase();
  if (!q) return tracks;
  return tracks.filter(
    (track) =>
      track.title.toLowerCase().includes(q) ||
      track.artist.toLowerCase().includes(q) ||
      track.album.toLowerCase().includes(q) ||
      track.genre.toLowerCase().includes(q) ||
      track.filetype.toLowerCase().includes(q) ||
      track.location.toLowerCase().includes(q),
  );
}

export function summarizeSyncQueue(
  queue: HostAudioPreview[],
  removeIds: ReadonlySet<number>,
  scan: MusicLibraryScan | null,
): MusicQueueSummary {
  const validItems = queue.filter((item) => !item.error);
  const invalidAddCount = queue.length - validItems.length;
  const flacAddCount = validItems.filter((item) => item.ext.toLowerCase() === "flac").length;
  const artworkAddCount = validItems.filter((item) => item.has_cover_art).length;
  const addBytes = validItems.reduce((sum, item) => sum + (item.file_size || 0), 0);
  const existingFlacCount = scan?.flac_count ?? 0;
  const hasFlacExt = scan?.has_flac_extension ?? true;
  return {
    addCount: queue.length,
    validAddCount: validItems.length,
    invalidAddCount,
    flacAddCount,
    artworkAddCount,
    addBytes,
    removeCount: removeIds.size,
    needsFlacExtension: !hasFlacExt && (flacAddCount > 0 || existingFlacCount > 0),
  };
}

export function formatDurationMs(durationMs: number): string {
  if (!Number.isFinite(durationMs) || durationMs <= 0) return "0:00";
  const totalSeconds = Math.floor(durationMs / 1000);
  const hours = Math.floor(totalSeconds / 3600);
  const minutes = Math.floor((totalSeconds % 3600) / 60);
  const seconds = totalSeconds % 60;
  if (hours > 0) {
    return `${hours}:${String(minutes).padStart(2, "0")}:${String(seconds).padStart(2, "0")}`;
  }
  return `${minutes}:${String(seconds).padStart(2, "0")}`;
}

export function formatAudioBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return "0 B";
  const units = ["B", "KB", "MB", "GB"];
  let value = bytes;
  let idx = 0;
  while (value >= 1024 && idx + 1 < units.length) {
    value /= 1024;
    idx += 1;
  }
  return idx === 0 ? `${value} B` : `${value.toFixed(1)} ${units[idx]}`;
}
