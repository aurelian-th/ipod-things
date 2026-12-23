import React from "react";
import { useHeadingFocus } from "../hooks/useHeadingFocus";
import { subscribeFileDrop } from "../lib/backend";
import {
  cancelMusicSync,
  inspectMusicPaths,
  pickMusicFiles,
  pickMusicFolders,
  saveIpodFirewireGuid,
  scanIpodMusic,
  syncIpodMusic,
} from "../lib/musicSync";
import {
  filterLibraryTracks,
  formatAudioBytes,
  formatDurationMs,
  type HostAudioPreview,
  mergeQueuedPreviews,
  type MusicLibraryScan,
  type MusicSyncReport,
  summarizeSyncQueue,
  validateFirewireGuid,
} from "../lib/musicSyncLogic";
import { detectIpodDrives, ejectIpodDrive, pickIpodDrive } from "../lib/store";
import type { IpodDriveSummary, ProgressEvent } from "../lib/storeLogic";
import { InstallerScreen } from "./ui/InstallerScreen";

interface IMusicSyncScreenProps {
  onBack: () => void;
  onOpenStore: () => void;
}

const MusicSyncScreen: React.FC<IMusicSyncScreenProps> = ({ onBack, onOpenStore }) => {
  const { headingRef } = useHeadingFocus();

  const [drives, setDrives] = React.useState<IpodDriveSummary[]>([]);
  const [selectedRoot, setSelectedRoot] = React.useState("");
  const [scan, setScan] = React.useState<MusicLibraryScan | null>(null);
  const [loading, setLoading] = React.useState(true);
  const [busy, setBusy] = React.useState(false);
  const [ejecting, setEjecting] = React.useState(false);
  const [error, setError] = React.useState("");
  const [statusMessage, setStatusMessage] = React.useState("");

  React.useEffect(() => {
    if (!statusMessage) return;
    const timer = window.setTimeout(() => setStatusMessage(""), 3200);
    return () => window.clearTimeout(timer);
  }, [statusMessage]);
  const [progress, setProgress] = React.useState<ProgressEvent | null>(null);
  const [lastReport, setLastReport] = React.useState<MusicSyncReport | null>(null);

  const [queue, setQueue] = React.useState<HostAudioPreview[]>([]);
  const [removeIds, setRemoveIds] = React.useState<Set<number>>(() => new Set());
  const [query, setQuery] = React.useState("");
  const [isDragging, setIsDragging] = React.useState(false);
  const [guidInput, setGuidInput] = React.useState("");
  const [saveGuidChecked, setSaveGuidChecked] = React.useState(true);

  const loadDrive = React.useCallback(async (preferredRoot?: string) => {
    setLoading(true);
    setError("");
    try {
      const detected = await detectIpodDrives();
      setDrives(detected);
      const nextRoot = preferredRoot || detected[0]?.root || "";
      setSelectedRoot(nextRoot);
      if (nextRoot) {
        const scanned = await scanIpodMusic(nextRoot);
        setScan(scanned);
        setGuidInput(scanned.firewire_guid ?? "");
      } else {
        setScan(null);
        setGuidInput("");
      }
    } catch (err) {
      setError(String(err));
    } finally {
      setLoading(false);
    }
  }, []);

  React.useEffect(() => {
    void loadDrive();
  }, [loadDrive]);

  const enqueuePaths = React.useCallback(async (paths: string[]) => {
    if (paths.length === 0) return;
    setError("");
    try {
      const previews = await inspectMusicPaths(paths);
      if (previews.length === 0) {
        setStatusMessage("No supported audio files (.flac, .opus, .ogg, .wv, .m4a, .mp3, .wav, .aiff) found.");
        return;
      }
      setQueue((prev) => mergeQueuedPreviews(prev, previews));
      setStatusMessage(`Added ${previews.length} audio file(s) to sync queue.`);
    } catch (err) {
      setError(String(err));
    }
  }, []);

  React.useEffect(() => {
    let active = true;
    let unlisten: (() => void) | undefined;
    void subscribeFileDrop((event) => {
      if (!active) return;
      if (event.type === "enter" || event.type === "over") {
        setIsDragging(true);
      } else if (event.type === "leave") {
        setIsDragging(false);
      } else if (event.type === "drop") {
        setIsDragging(false);
        void enqueuePaths(event.paths);
      }
    }).then((fn) => {
      if (active) {
        unlisten = fn;
      } else {
        fn();
      }
    });

    return () => {
      active = false;
      unlisten?.();
    };
  }, [enqueuePaths]);

  const handlePickDrive = async () => {
    try {
      const picked = await pickIpodDrive();
      if (!picked) return;
      setDrives((prev) => (prev.some((d) => d.root === picked.root) ? prev : [...prev, picked]));
      await loadDrive(picked.root);
    } catch (err) {
      setError(String(err));
    }
  };

  const handleEject = async () => {
    if (!selectedRoot) return;
    setEjecting(true);
    setError("");
    try {
      const msg = await ejectIpodDrive(selectedRoot);
      setStatusMessage(msg);
      setScan(null);
      setSelectedRoot("");
    } catch (err) {
      setError(String(err));
    } finally {
      setEjecting(false);
    }
  };

  const handleAddFiles = async () => {
    try {
      const paths = await pickMusicFiles();
      await enqueuePaths(paths);
    } catch (err) {
      setError(String(err));
    }
  };

  const handleAddFolders = async () => {
    try {
      const paths = await pickMusicFolders();
      await enqueuePaths(paths);
    } catch (err) {
      setError(String(err));
    }
  };

  const handleSaveGuid = async () => {
    if (!selectedRoot) return;
    const check = validateFirewireGuid(guidInput);
    if (!check.valid) {
      setError(check.error ?? "Invalid FireWire GUID.");
      return;
    }
    setError("");
    try {
      const saved = await saveIpodFirewireGuid(selectedRoot, check.normalized);
      setGuidInput(saved);
      setStatusMessage(`Saved FireWire GUID ${saved} to /iPod_Control/Device/SysInfo.`);
      await loadDrive(selectedRoot);
    } catch (err) {
      setError(String(err));
    }
  };

  const toggleRemoveTrack = (trackId: number) => {
    setRemoveIds((prev) => {
      const next = new Set(prev);
      if (next.has(trackId)) {
        next.delete(trackId);
      } else {
        next.add(trackId);
      }
      return next;
    });
  };

  const summary = React.useMemo(
    () => summarizeSyncQueue(queue, removeIds, scan),
    [queue, removeIds, scan],
  );

  const visibleTracks = React.useMemo(
    () => filterLibraryTracks(scan?.tracks ?? [], query),
    [scan, query],
  );

  const effectiveGuid = guidInput.trim() || scan?.firewire_guid || "";
  const guidCheck = React.useMemo(() => validateFirewireGuid(effectiveGuid), [effectiveGuid]);

  const handleSync = async () => {
    if (!selectedRoot) return;
    if (!guidCheck.valid) {
      setError(guidCheck.error ?? "FireWire GUID is required to sign iTunesDB.");
      return;
    }

    const addPaths = queue.filter((item) => !item.error).map((item) => item.path);
    const removeList = Array.from(removeIds);
    if (addPaths.length === 0 && removeList.length === 0) return;

    setBusy(true);
    setError("");
    setStatusMessage("");
    setLastReport(null);
    setProgress({ step: "scan", detail: "Starting music sync...", completed: 0, total: 1 });

    try {
      const report = await syncIpodMusic(
        selectedRoot,
        addPaths,
        removeList,
        guidCheck.normalized,
        saveGuidChecked && !scan?.firewire_guid,
        (ev) => setProgress(ev),
      );
      setLastReport(report);
      setQueue([]);
      setRemoveIds(new Set());
      setStatusMessage(
        `Sync complete: ${report.added_tracks} added, ${report.artwork_added} artwork embedded, ${report.removed_tracks} removed (${report.total_tracks} total tracks).`,
      );
      await loadDrive(selectedRoot);
    } catch (err) {
      setError(String(err));
    } finally {
      setBusy(false);
      setProgress(null);
    }
  };

  const canSync =
    Boolean(selectedRoot) &&
    !busy &&
    !loading &&
    (summary.validAddCount > 0 || summary.removeCount > 0);

  return (
    <InstallerScreen.Root
      aria-labelledby="music-sync-title"
      className="relative flex h-full min-h-0 flex-1 flex-col text-left"
    >
      <div className="store-shell relative flex min-h-0 flex-1 flex-col">
        <header className="store-navbar flex shrink-0 flex-wrap items-center justify-between gap-3 px-3.5 py-2.5">
          <div className="flex min-w-0 items-center gap-2.5">
            <button
              type="button"
              onClick={onBack}
              className="store-nav-btn px-3 py-1 text-[12px] font-semibold"
            >
              &lsaquo; Back
            </button>
            <div className="min-w-0">
              <div className="flex flex-wrap items-center gap-2">
                <h1
                  id="music-sync-title"
                  ref={headingRef}
                  tabIndex={-1}
                  className="store-nav-title text-[16px] font-bold tracking-tight outline-none"
                >
                  Music sync
                </h1>
                <span className="rounded bg-black/25 px-2 py-0.5 text-[11px] font-medium text-white/95">
                  {scan
                    ? `${scan.root} · ${scan.track_count} tracks (${scan.flac_count} FLAC)`
                    : "No iPod in Disk Mode"}
                </span>
              </div>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-1.5">
            {drives.length > 1 && (
              <select
                aria-label="Select connected iPod drive"
                value={selectedRoot}
                onChange={(e) => void loadDrive(e.target.value)}
                className="rounded-md border border-[#3c4c63] bg-white/95 px-2 py-1 text-[11px] text-[#1d2430] outline-none"
              >
                {drives.map((d) => (
                  <option key={d.root} value={d.root}>
                    {d.label} ({d.root})
                  </option>
                ))}
              </select>
            )}
            <button
              type="button"
              disabled={busy || loading || ejecting}
              onClick={() => void handlePickDrive()}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Choose folder...
            </button>
            {selectedRoot && (
              <button
                type="button"
                disabled={busy || loading || ejecting}
                onClick={() => void handleEject()}
                className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
              >
                {ejecting ? "Ejecting..." : "Eject"}
              </button>
            )}
            <button
              type="button"
              disabled={busy || loading || ejecting}
              onClick={() => void loadDrive(selectedRoot || undefined)}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Refresh
            </button>
          </div>
        </header>

        <div className="store-pinstripe relative min-h-0 flex-1 overflow-hidden">
          {(summary.needsFlacExtension || statusMessage || error || lastReport?.warnings.length) && (
            <div className="pointer-events-none absolute top-2.5 right-3 left-3 z-20 flex flex-col items-end gap-1.5 text-[12px]">
              {summary.needsFlacExtension && (
                <div className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#caa45e] bg-[#fdf5e4] px-3 py-1.5 text-[#5b3d0d] shadow-md">
                  <span className="min-w-0 flex-1">
                    FLAC tracks require the Native FLAC Playback extension (<code>flac.rvx</code>) on your iPod.
                  </span>
                  <button
                    type="button"
                    onClick={onOpenStore}
                    className="store-btn-silver shrink-0 px-2.5 py-0.5 text-[11px] font-semibold"
                  >
                    Open Store
                  </button>
                </div>
              )}
              {statusMessage && (
                <div
                  role="status"
                  className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#6ca875] bg-[#eaf7ec] px-3 py-1.5 text-[#1b5424] shadow-md"
                >
                  <span className="min-w-0 flex-1">{statusMessage}</span>
                  <button
                    type="button"
                    aria-label="Dismiss status"
                    onClick={() => setStatusMessage("")}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
                  </button>
                </div>
              )}
              {error && (
                <div
                  role="alert"
                  className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#cf7b75] bg-[#fceceb] px-3 py-1.5 text-[#941f18] shadow-md"
                >
                  <span className="min-w-0 flex-1">{error}</span>
                  <button
                    type="button"
                    aria-label="Dismiss error"
                    onClick={() => setError("")}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
                  </button>
                </div>
              )}
            </div>
          )}

          <div className="grid h-full min-h-0 lg:grid-cols-[minmax(340px,43%)_1fr]">
            {/* Left column: Drag-and-drop staging + FireWire GUID + Sync controls */}
            <div className="flex min-h-0 flex-col border-b border-[#8e99aa] bg-[#e9edf3]/85 lg:border-r lg:border-b-0">
              <div className="p-3.5">
                <div
                  onDragOver={(e) => e.preventDefault()}
                  className={`rounded-lg border-2 border-dashed p-5 text-center transition-colors ${
                    isDragging
                      ? "border-[#2467da] bg-[#e8f0fe]"
                      : "border-[#99a5b6] bg-white/90"
                  }`}
                >
                  <p className="text-[13px] font-bold text-[#1d2430]">
                    Drop audio files or album folders here
                  </p>
                  <p className="mt-1 text-[11px] leading-4 text-[#526074]">
                    Supports FLAC, M4A/ALAC, MP3, WAV, and AIFF with embedded or folder cover art
                    (cover.jpg / cover.png).
                  </p>
                  <div className="mt-3 flex flex-wrap justify-center gap-2">
                    <button
                      type="button"
                      disabled={busy}
                      onClick={() => void handleAddFiles()}
                      className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                    >
                      Add files...
                    </button>
                    <button
                      type="button"
                      disabled={busy}
                      onClick={() => void handleAddFolders()}
                      className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                    >
                      Add folders...
                    </button>
                    {queue.length > 0 && (
                      <button
                        type="button"
                        disabled={busy}
                        onClick={() => setQueue([])}
                        className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                      >
                        Clear queue
                      </button>
                    )}
                  </div>
                </div>
              </div>

              <div className="border-y border-[#b3bcc9] bg-[#dce2eb] px-3.5 py-2.5 text-[12px]">
                <div className="flex items-center justify-between gap-2">
                  <span className="font-bold text-[#1d2430]">iPod FireWire GUID</span>
                  {scan?.firewire_guid ? (
                    <span className="rounded bg-[#dff0e3] px-2 py-0.5 font-mono text-[11px] font-semibold text-[#1b5424]">
                      {scan.firewire_guid} ({scan.guid_source})
                    </span>
                  ) : (
                    <span className="rounded bg-[#fdf0d5] px-2 py-0.5 text-[11px] font-semibold text-[#7a4f01]">
                      Manual entry needed
                    </span>
                  )}
                </div>
                {!scan?.firewire_guid && selectedRoot && (
                  <div className="mt-2 space-y-1.5">
                    <div className="flex gap-2">
                      <input
                        type="text"
                        value={guidInput}
                        onChange={(e) => setGuidInput(e.target.value)}
                        placeholder="000A270012345678"
                        aria-label="iPod FireWire GUID"
                        className="min-w-0 flex-1 rounded-md border border-[#8e98a6] bg-white px-2.5 py-1 font-mono text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                      />
                      <button
                        type="button"
                        disabled={busy || !guidCheck.valid}
                        onClick={() => void handleSaveGuid()}
                        className="store-btn-silver shrink-0 px-2.5 py-1 text-[11px] font-semibold"
                      >
                        Save to SysInfo
                      </button>
                    </div>
                    <label className="flex items-center gap-1.5 text-[11px] text-[#526074]">
                      <input
                        type="checkbox"
                        checked={saveGuidChecked}
                        onChange={(e) => setSaveGuidChecked(e.target.checked)}
                      />
                      Save GUID to <code>/iPod_Control/Device/SysInfo</code> during sync
                    </label>
                  </div>
                )}
              </div>

              <div className="min-h-0 flex-1 overflow-y-auto px-3.5 py-2.5">
                <div className="mb-1.5 flex items-center justify-between">
                  <h2 className="store-section-header text-[12px] font-bold">
                    Queued to add ({summary.validAddCount})
                  </h2>
                  {summary.addBytes > 0 && (
                    <span className="text-[11px] text-[#526074]">
                      {formatAudioBytes(summary.addBytes)}
                    </span>
                  )}
                </div>
                {queue.length === 0 ? (
                  <div className="store-group px-3.5 py-4 text-center text-[12px] text-[#526074]">
                    No files queued yet. Drop music files or folders above to prepare a sync.
                  </div>
                ) : (
                  <div className="store-group divide-y divide-[#e2e6ec]">
                    {queue.map((item) => (
                      <div
                        key={item.path}
                        className="flex items-center justify-between gap-2 bg-white px-3 py-2 text-[12px]"
                      >
                        <div className="min-w-0 flex-1">
                          <div className="flex items-center gap-1.5">
                            <span className="truncate font-semibold text-[#1d2430]">
                              {item.title}
                            </span>
                            <span className="rounded bg-[#eef2f7] px-1.5 py-0.5 font-mono text-[10px] font-semibold uppercase text-[#3b4758]">
                              {item.ext || "audio"}
                            </span>
                            {item.has_cover_art && (
                              <span className="rounded bg-[#e6f4ea] px-1.5 py-0.5 text-[10px] font-semibold text-[#1b5424]">
                                Art
                              </span>
                            )}
                          </div>
                          <p className="truncate text-[11px] text-[#526074]">
                            {item.error
                              ? item.error
                              : `${item.artist} · ${item.album} · ${formatDurationMs(item.duration_ms)}`}
                          </p>
                        </div>
                        <button
                          type="button"
                          disabled={busy}
                          aria-label={`Remove ${item.title} from queue`}
                          onClick={() =>
                            setQueue((prev) => prev.filter((q) => q.path !== item.path))
                          }
                          className="shrink-0 cursor-pointer px-1.5 text-[14px] font-bold text-[#6c788b] hover:text-[#941f18]"
                        >
                          &times;
                        </button>
                      </div>
                    ))}
                  </div>
                )}
              </div>

              <div className="border-t border-[#b3bcc9] bg-[#dce2eb] p-3.5">
                {progress && (
                  <div className="mb-2.5 space-y-1">
                    <div className="flex justify-between text-[11px] font-semibold text-[#1d2430]">
                      <span className="truncate">{progress.detail}</span>
                      <span>
                        {progress.completed}/{progress.total}
                      </span>
                    </div>
                    <div className="h-2 w-full overflow-hidden rounded-full bg-[#c4cdd9]">
                      <div
                        className="h-full bg-[#2467da] transition-all"
                        style={{
                          width: `${
                            progress.total > 0
                              ? Math.min(100, Math.round((progress.completed / progress.total) * 100))
                              : 100
                          }%`,
                        }}
                      />
                    </div>
                  </div>
                )}

                <div className="flex items-center justify-between gap-2">
                  <span className="text-[11px] text-[#475366]">
                    {summary.removeCount > 0
                      ? `${summary.validAddCount} add, ${summary.removeCount} remove`
                      : `${summary.validAddCount} ready (${summary.artworkAddCount} cover art)`}
                  </span>
                  <div className="flex gap-2">
                    {busy && (
                      <button
                        type="button"
                        onClick={() => void cancelMusicSync()}
                        className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                      >
                        Cancel
                      </button>
                    )}
                    <button
                      type="button"
                      disabled={!canSync}
                      onClick={() => void handleSync()}
                      className="store-btn-blue px-4 py-1.5 text-[12px] font-bold"
                    >
                      {busy ? "Syncing..." : "Sync to iPod"}
                    </button>
                  </div>
                </div>
              </div>
            </div>

            {/* Right column: Existing iPod Music Library */}
            <div className="flex min-h-0 flex-col bg-[#f7f9fc]/90">
              <div className="flex flex-wrap items-center justify-between gap-2 border-b border-[#c7d0dc] bg-[#edf1f7] px-3.5 py-2.5">
                <div>
                  <h2 className="store-section-header text-[12px] font-bold">
                    iPod library ({visibleTracks.length}
                    {scan && visibleTracks.length !== scan.track_count
                      ? ` of ${scan.track_count}`
                      : ""}
                    )
                  </h2>
                  {scan && (
                    <p className="text-[11px] text-[#526074]">
                      {scan.has_itunesdb ? "iTunesDB present" : "New iTunesDB will be created"} ·{" "}
                      {scan.has_artworkdb ? "ArtworkDB present" : "No ArtworkDB yet"} ·{" "}
                      {formatAudioBytes(scan.total_audio_bytes)}
                    </p>
                  )}
                </div>
                <input
                  type="search"
                  value={query}
                  onChange={(e) => setQuery(e.target.value)}
                  placeholder="Filter title, artist, album, format..."
                  aria-label="Filter iPod library tracks"
                  className="w-60 rounded-md border border-[#96a2b4] bg-white px-2.5 py-1 text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                />
              </div>

              <div className="min-h-0 flex-1 overflow-y-auto p-3.5">
                {loading ? (
                  <div className="store-group p-6 text-center text-[12px] text-[#526074]">
                    Scanning connected iPod music library...
                  </div>
                ) : !scan ? (
                  <div className="store-group p-6 text-center text-[12px] text-[#526074]">
                    Connect your iPod Classic in Disk Mode or click <strong>Choose folder...</strong>{" "}
                    to inspect its music library.
                  </div>
                ) : visibleTracks.length === 0 ? (
                  <div className="store-group p-6 text-center text-[12px] text-[#526074]">
                    {scan.track_count === 0
                      ? "This iPod has no tracks in iTunesDB yet."
                      : "No tracks match your search filter."}
                  </div>
                ) : (
                  <div className="store-group overflow-hidden">
                    <table className="w-full border-collapse text-left text-[12px]">
                      <thead className="border-b border-[#dbe2eb] bg-[#f1f4f9] text-[11px] text-[#475366]">
                        <tr>
                          <th className="px-3 py-2 font-semibold">Track</th>
                          <th className="px-3 py-2 font-semibold">Album</th>
                          <th className="px-3 py-2 font-semibold">Format</th>
                          <th className="px-3 py-2 font-semibold">Time</th>
                          <th className="px-3 py-2 text-right font-semibold">Action</th>
                        </tr>
                      </thead>
                      <tbody className="divide-y divide-[#e6ebf2] bg-white">
                        {visibleTracks.map((track) => {
                          const markedRemove = removeIds.has(track.track_id);
                          return (
                            <tr
                              key={track.track_id}
                              className={markedRemove ? "bg-[#fceceb]/60" : "hover:bg-[#f6f8fc]"}
                            >
                              <td className="px-3 py-2">
                                <div className="flex items-center gap-1.5">
                                  <span
                                    className={`font-semibold ${
                                      markedRemove
                                        ? "text-[#941f18] line-through"
                                        : "text-[#1d2430]"
                                    }`}
                                  >
                                    {track.title}
                                  </span>
                                  {track.has_artwork && (
                                    <span className="rounded bg-[#e6f4ea] px-1.5 py-0.5 text-[10px] font-semibold text-[#1b5424]">
                                      Art
                                    </span>
                                  )}
                                </div>
                                <div className="text-[11px] text-[#526074]">
                                  {track.artist || "Unknown Artist"}
                                </div>
                              </td>
                              <td className="px-3 py-2 text-[#475366]">
                                {track.album || "Unknown Album"}
                              </td>
                              <td className="px-3 py-2">
                                <span
                                  className={`rounded px-1.5 py-0.5 font-mono text-[10px] font-semibold ${
                                    track.is_flac
                                      ? "bg-[#e8f0fe] text-[#1a4db3]"
                                      : "bg-[#eef2f7] text-[#3b4758]"
                                  }`}
                                >
                                  {track.is_flac ? "FLAC" : track.filetype || "Audio"}
                                </span>
                              </td>
                              <td className="px-3 py-2 font-mono text-[11px] text-[#475366]">
                                {formatDurationMs(track.duration_ms)}
                              </td>
                              <td className="px-3 py-2 text-right">
                                <button
                                  type="button"
                                  disabled={busy}
                                  onClick={() => toggleRemoveTrack(track.track_id)}
                                  className={`rounded px-2 py-0.5 text-[11px] font-semibold ${
                                    markedRemove
                                      ? "store-btn-silver"
                                      : "text-[#941f18] hover:bg-[#fceceb]"
                                  }`}
                                >
                                  {markedRemove ? "Keep" : "Remove"}
                                </button>
                              </td>
                            </tr>
                          );
                        })}
                      </tbody>
                    </table>
                  </div>
                )}
              </div>
            </div>
          </div>
        </div>
      </div>
    </InstallerScreen.Root>
  );
};

export { MusicSyncScreen };
