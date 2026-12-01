import assert from "node:assert/strict";
import test from "node:test";
import {
  filterLibraryTracks,
  formatAudioBytes,
  formatDurationMs,
  isSupportedAudioPath,
  mergeQueuedPreviews,
  normalizeFirewireGuidInput,
  summarizeSyncQueue,
  validateFirewireGuid,
} from "../src/lib/musicSyncLogic.ts";

test("isSupportedAudioPath matches lossless and Apple audio formats case-insensitively", () => {
  assert.equal(isSupportedAudioPath("/music/01 Track.FLAC"), true);
  assert.equal(isSupportedAudioPath("C:\\Music\\track.m4a"), true);
  assert.equal(isSupportedAudioPath("track.mp3"), true);
  assert.equal(isSupportedAudioPath("track.aiff"), true);
  assert.equal(isSupportedAudioPath("cover.jpg"), false);
  assert.equal(isSupportedAudioPath("noext"), false);
});

test("validateFirewireGuid normalizes prefixes and separators", () => {
  assert.equal(normalizeFirewireGuidInput("0x000a-2700 1234:5678"), "000A270012345678");
  const ok = validateFirewireGuid("0x000a-2700-1234-5678");
  assert.equal(ok.valid, true);
  assert.equal(ok.normalized, "000A270012345678");
  assert.equal(ok.error, null);

  assert.equal(validateFirewireGuid("").valid, false);
  assert.equal(validateFirewireGuid("000A2700").valid, false);
  assert.equal(validateFirewireGuid("000A27001234567G").valid, false);
});

test("mergeQueuedPreviews deduplicates by host path while preserving order", () => {
  const first = {
    path: "/music/a.flac",
    file_name: "a.flac",
    title: "Song A",
    artist: "Artist",
    album: "Album",
    ext: "flac",
    duration_ms: 120000,
    bitrate_kbps: 900,
    sample_rate_hz: 44100,
    file_size: 1024,
    has_cover_art: true,
    error: null,
  };
  const second = { ...first, path: "/music/b.m4a", file_name: "b.m4a", ext: "m4a" };
  const merged = mergeQueuedPreviews([first], [first, second]);
  assert.deepEqual(
    merged.map((m) => m.path),
    ["/music/a.flac", "/music/b.m4a"],
  );
});

test("filterLibraryTracks searches title, artist, album, genre, and location", () => {
  const tracks = [
    {
      track_id: 1,
      db_track_id: "0001",
      title: "Yellow",
      artist: "Coldplay",
      album: "Parachutes",
      genre: "Alternative",
      filetype: "FLAC audio file",
      location: ":iPod_Control:Music:F00:RM111111.flac",
      duration_ms: 266000,
      bitrate_kbps: 850,
      sample_rate_hz: 44100,
      file_size: 28_000_000,
      has_artwork: true,
      is_flac: true,
    },
    {
      track_id: 2,
      db_track_id: "0002",
      title: "Fix You",
      artist: "Coldplay",
      album: "X&Y",
      genre: "Rock",
      filetype: "AAC audio file",
      location: ":iPod_Control:Music:F01:fixyou.m4a",
      duration_ms: 295000,
      bitrate_kbps: 256,
      sample_rate_hz: 44100,
      file_size: 9_000_000,
      has_artwork: false,
      is_flac: false,
    },
  ];
  assert.equal(filterLibraryTracks(tracks, "").length, 2);
  assert.deepEqual(
    filterLibraryTracks(tracks, "flac").map((t) => t.track_id),
    [1],
  );
  assert.deepEqual(
    filterLibraryTracks(tracks, "x&y").map((t) => t.track_id),
    [2],
  );
});

test("summarizeSyncQueue detects missing flac.rvx when FLAC tracks are present or queued", () => {
  const queue = [
    {
      path: "/music/a.flac",
      file_name: "a.flac",
      title: "A",
      artist: "B",
      album: "C",
      ext: "flac",
      duration_ms: 1000,
      bitrate_kbps: 700,
      sample_rate_hz: 44100,
      file_size: 2048,
      has_cover_art: true,
      error: null,
    },
    {
      path: "/music/bad.flac",
      file_name: "bad.flac",
      title: "bad",
      artist: "Unknown Artist",
      album: "Unknown Album",
      ext: "flac",
      duration_ms: 0,
      bitrate_kbps: 0,
      sample_rate_hz: 0,
      file_size: 10,
      has_cover_art: false,
      error: "Invalid file",
    },
  ];
  const scan = {
    root: "/media/IPOD",
    has_itunesdb: true,
    has_artworkdb: false,
    has_flac_extension: false,
    firewire_guid: "000A270012345678",
    guid_source: "SysInfo",
    track_count: 0,
    flac_count: 0,
    total_audio_bytes: 0,
    tracks: [],
  };
  const summary = summarizeSyncQueue(queue, new Set([5]), scan);
  assert.equal(summary.validAddCount, 1);
  assert.equal(summary.invalidAddCount, 1);
  assert.equal(summary.flacAddCount, 1);
  assert.equal(summary.artworkAddCount, 1);
  assert.equal(summary.addBytes, 2048);
  assert.equal(summary.removeCount, 1);
  assert.equal(summary.needsFlacExtension, true);

  assert.equal(formatDurationMs(65_000), "1:05");
  assert.equal(formatDurationMs(3_661_000), "1:01:01");
  assert.equal(formatAudioBytes(512), "512 B");
  assert.equal(formatAudioBytes(1536), "1.5 KB");
});
