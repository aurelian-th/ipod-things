import React from "react";
import { GameAuthorization } from "./GameAuthorization";
import { useHeadingFocus } from "../hooks/useHeadingFocus";
import { subscribeFileDrop } from "../lib/backend";
import { errorDetail } from "../lib/errors";
import {
  basenameOfPath,
  cancelGames,
  EMPTY_GAME_LIBRARY,
  filterGames,
  type Game,
  type GameInstallProgress,
  type GameLibrary,
  type GameTab,
  installGames,
  installedGuidSet,
  isGameSelectable,
  mergeGameScreenshots,
  mergeSourcePaths,
  pickGameSources,
  reconcileSelectedGuids,
  scanGames,
  summarizeSelection,
} from "../lib/games";
import { catalogPreviews } from "../lib/gameScreenshots";
import { fetchRevisionCatalog, detectIpodDrives, pickIpodDrive, scanIpodDrive } from "../lib/store";
import {
  type Catalog,
  formatBytes,
  type InstalledBundle,
  type IpodDriveSummary,
} from "../lib/storeLogic";
import { InstallerScreen } from "./ui/InstallerScreen";
import "./workspace.css";

export interface GamesScreenProps {
  onBack: () => void;
  onHomebrew: () => void;
}

const GAME_SQUIRCLE_GRADIENTS = [
  "linear-gradient(180deg, #eb6a5f 0%, #b52a20 100%)",
  "linear-gradient(180deg, #62a7fa 0%, #2468cb 100%)",
  "linear-gradient(180deg, #9874e8 0%, #613ec0 100%)",
  "linear-gradient(180deg, #57be7f 0%, #257c47 100%)",
  "linear-gradient(180deg, #f3a154 0%, #cf651c 100%)",
  "linear-gradient(180deg, #ef6d97 0%, #bd2d5b 100%)",
  "linear-gradient(180deg, #52b7bc 0%, #257a82 100%)",
  "linear-gradient(180deg, #6c7fe6 0%, #3a4cb4 100%)",
];

function gameInitials(name: string): string {
  const words = name.trim().split(/\s+/).filter(Boolean);
  if (words.length === 0) return "?";
  if (words.length === 1) return words[0].slice(0, 2).toUpperCase();
  return (words[0][0] + words[1][0]).toUpperCase();
}

function squircleGradientFor(seed: string): string {
  let hash = 0;
  for (let i = 0; i < seed.length; i += 1) {
    hash = (hash * 31 + seed.charCodeAt(i)) >>> 0;
  }
  return GAME_SQUIRCLE_GRADIENTS[hash % GAME_SQUIRCLE_GRADIENTS.length];
}

function formatDriveSpace(bytes: number): string {
  const gib = 1024 * 1024 * 1024;
  if (bytes >= gib) {
    return `${(bytes / gib).toFixed(bytes >= 10 * gib ? 1 : 2)} GiB`;
  }
  return formatBytes(bytes);
}

const GameRowIcon: React.FC<{
  name: string;
  guid: string;
  art?: string | null;
  size?: "sm" | "lg";
}> = ({ name, guid, art, size = "sm" }) => {
  const [imgError, setImgError] = React.useState(false);

  React.useEffect(() => {
    setImgError(false);
  }, [art]);

  const boxClass = size === "lg" ? "size-11" : "size-8";
  const textClass = size === "lg" ? "text-[14px]" : "text-[11px]";

  if (art && !imgError) {
    return (
      <span
        className={`store-icon-png inline-flex shrink-0 items-center justify-center bg-[#181c24] ${boxClass}`}
        aria-hidden="true"
      >
        <img
          referrerPolicy="no-referrer"
          loading="lazy"
          src={art}
          alt=""
          className="h-full w-full object-cover"
          onError={() => setImgError(true)}
        />
      </span>
    );
  }

  return (
    <span
      className={`store-squircle inline-flex shrink-0 items-center justify-center font-bold tracking-tight text-white ${boxClass} ${textClass}`}
      style={{ background: squircleGradientFor(guid || name) }}
      aria-hidden="true"
    >
      <span className="relative z-10 drop-shadow-xs">{gameInitials(name)}</span>
    </span>
  );
};

const GameTabIcon: React.FC<{ id: GameTab; active: boolean }> = ({ id, active }) => {
  const stroke = active ? "#62b6ff" : "#9aa1ac";
  return (
    <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true">
      {id === "apple" ? (
        <>
          <circle cx="12" cy="12" r="8.5" fill="none" stroke={stroke} strokeWidth="1.9" />
          <circle cx="12" cy="12" r="3" fill="none" stroke={stroke} strokeWidth="1.9" />
          <path
            d="M12 5.6v1.4M12 17v1.4M5.6 12H7M17 12h1.4"
            stroke={stroke}
            strokeWidth="1.8"
            strokeLinecap="round"
          />
        </>
      ) : (
        <path
          d="M6.5 9.5A3.5 3.5 0 0 0 3 13l-.6 4a2.3 2.3 0 0 0 3.9 1.9L8.5 17h7l2.2 1.9A2.3 2.3 0 0 0 21.6 17L21 13a3.5 3.5 0 0 0-3.5-3.5h-11ZM8 12v2.5M6.75 13.25h2.5M15.5 12.5h.01M17.5 14h.01"
          fill="none"
          stroke={stroke}
          strokeWidth="1.9"
          strokeLinecap="round"
          strokeLinejoin="round"
        />
      )}
    </svg>
  );
};

export function GamesScreen({ onBack, onHomebrew }: GamesScreenProps) {
  const { headingRef } = useHeadingFocus();

  const [catalog, setCatalog] = React.useState<Catalog | null>(null);
  const [offline, setOffline] = React.useState(false);
  const [refresh, setRefresh] = React.useState(0);
  React.useEffect(() => {
    let active = true;
    fetchRevisionCatalog().then(
      (value) => {
        if (active) {
          setCatalog(value);
          setOffline(false);
        }
      },
      () => {
        if (active) setOffline(true);
      },
    );
    return () => {
      active = false;
    };
  }, [refresh]);

  const [tab, setTab] = React.useState<GameTab>("apple");
  const [drives, setDrives] = React.useState<IpodDriveSummary[]>([]);
  const [selectedRoot, setSelectedRoot] = React.useState("");
  const [sourcePaths, setSourcePaths] = React.useState<string[]>([]);
  const [library, setLibrary] = React.useState<GameLibrary>(EMPTY_GAME_LIBRARY);
  const [homebrewGames, setHomebrewGames] = React.useState<InstalledBundle[]>([]);

  const [selectedGuids, setSelectedGuids] = React.useState<Set<string>>(() => new Set());
  const [focus, setFocus] = React.useState("");
  const [activeShotIndex, setActiveShotIndex] = React.useState(0);
  const [query, setQuery] = React.useState("");

  const [loading, setLoading] = React.useState(true);
  const [installing, setInstalling] = React.useState(false);
  const [cancelling, setCancelling] = React.useState(false);
  const [authOpen, setAuthOpen] = React.useState(false);
  const [reviewOpen, setReviewOpen] = React.useState(false);
  const [isDragging, setIsDragging] = React.useState(false);

  const [progress, setProgress] = React.useState<GameInstallProgress | null>(null);
  const [error, setError] = React.useState("");
  const [statusMessage, setStatusMessage] = React.useState("");

  const mountedRef = React.useRef(true);
  const driveSeqRef = React.useRef(0);
  const scanSeqRef = React.useRef(0);

  React.useEffect(() => {
    mountedRef.current = true;
    return () => {
      mountedRef.current = false;
    };
  }, []);

  React.useEffect(() => {
    if (!statusMessage) return;
    const timer = window.setTimeout(() => setStatusMessage(""), 4000);
    return () => window.clearTimeout(timer);
  }, [statusMessage]);

  const runAppleScan = React.useCallback(async (root: string, paths: string[]) => {
    const seq = ++scanSeqRef.current;
    setLoading(true);
    setError("");
    try {
      const result = await scanGames(root, paths);
      if (!mountedRef.current || seq !== scanSeqRef.current) return;
      setLibrary(result);
      setSelectedGuids((prev) => reconcileSelectedGuids(prev, result));
    } catch (err) {
      if (!mountedRef.current || seq !== scanSeqRef.current) return;
      setLibrary(EMPTY_GAME_LIBRARY);
      setSelectedGuids(new Set());
      setError(errorDetail(err));
    } finally {
      if (mountedRef.current && seq === scanSeqRef.current) {
        setLoading(false);
      }
    }
  }, []);

  const loadDriveInventory = React.useCallback(
    async (preferredRoot: string | undefined, paths: string[]) => {
      const seq = ++driveSeqRef.current;
      ++scanSeqRef.current;
      setLoading(true);
      setError("");
      try {
        const detected = await detectIpodDrives();
        if (!mountedRef.current || seq !== driveSeqRef.current) return;
        setDrives(detected);
        const nextRoot = preferredRoot ?? (detected.length === 1 ? detected[0].root : "");
        setSelectedRoot(nextRoot);

        const applePromise = runAppleScan(nextRoot, paths);

        if (nextRoot) {
          try {
            const driveScan = await scanIpodDrive(nextRoot);
            if (mountedRef.current && seq === driveSeqRef.current) {
              setHomebrewGames(driveScan.games ?? []);
            }
          } catch {
            if (mountedRef.current && seq === driveSeqRef.current) {
              setHomebrewGames([]);
            }
          }
        } else {
          setHomebrewGames([]);
        }

        await applePromise;
      } catch (err) {
        if (!mountedRef.current || seq !== driveSeqRef.current) return;
        setLibrary(EMPTY_GAME_LIBRARY);
        setSelectedGuids(new Set());
        setHomebrewGames([]);
        setError(errorDetail(err));
        setLoading(false);
      }
    },
    [runAppleScan],
  );

  React.useEffect(() => {
    void loadDriveInventory(undefined, []);
  }, [loadDriveInventory]);

  const updateSources = React.useCallback(
    (paths: string[]) => {
      setSourcePaths(paths);
      void runAppleScan(selectedRoot, paths);
    },
    [runAppleScan, selectedRoot],
  );

  const addSourcePaths = React.useCallback(
    (incoming: string[]) => {
      const merged = mergeSourcePaths(sourcePaths, incoming);
      if (merged.length !== sourcePaths.length) updateSources(merged);
    },
    [sourcePaths, updateSources],
  );

  React.useEffect(() => {
    if (authOpen || reviewOpen || installing || loading) return;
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
        if (event.paths.length > 0) {
          setTab("apple");
          addSourcePaths(event.paths);
        }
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
  }, [addSourcePaths, authOpen, reviewOpen, installing, loading]);

  const handlePickDrive = async () => {
    if (installing) return;
    setError("");
    try {
      const picked = await pickIpodDrive();
      if (!picked) return;
      if (picked.root !== selectedRoot) setSelectedGuids(new Set());
      await loadDriveInventory(picked.root, sourcePaths);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const handlePickSources = async (folders: boolean) => {
    if (installing) return;
    setError("");
    try {
      const picked = await pickGameSources(folders);
      if (picked.length > 0) {
        setTab("apple");
        addSourcePaths(picked);
      }
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const installedSet = React.useMemo(() => installedGuidSet(library), [library]);
  const available = library.available.filter((g) => !installedSet.has(g.guid));
  const homebrew = homebrewGames.map((g): Game => ({
    guid: g.id,
    name: g.name,
    version: g.version,
    bytes: g.total_bytes,
    screenshots: [],
    cover: null,
    blocked: null,
  }));
  const apple = tab === "apple";
  const imports = apple ? filterGames(available, query) : [];
  const installed = filterGames(apple ? library.installed : homebrew, query);
  const compatibleGuids = imports
    .filter((g) => isGameSelectable(g, installedSet))
    .map((g) => g.guid);
  const allChecked =
    compatibleGuids.length > 0 && compatibleGuids.every((guid) => selectedGuids.has(guid));
  const selection = summarizeSelection(library, selectedGuids);
  const previews = React.useMemo(() => catalogPreviews(catalog, tab), [catalog, tab]);
  const gameScreenshots = (id: string) =>
    previews.find((g) => g.guid.toLowerCase() === id.toLowerCase())?.screenshots ?? [];
  const sampleGames = loading
    ? []
    : filterGames(previews, query).filter(
        (p) =>
          !installed.some((g) => g.guid.toLowerCase() === p.guid.toLowerCase()) &&
          !imports.some((g) => g.guid.toLowerCase() === p.guid.toLowerCase()),
      );
  const groups = [
    { label: "Available to install", items: imports, source: true },
    { label: "Installed on iPod", items: installed, source: false },
    { label: "Game previews", items: sampleGames, source: false },
  ];
  const visible = groups.flatMap((group) => group.items);
  const focused = visible.find((game) => game.guid === focus) ?? visible[0];
  const canSelect = focused && imports.includes(focused) && isGameSelectable(focused, installedSet);
  const activeShots = focused
    ? mergeGameScreenshots(focused.screenshots, gameScreenshots(focused.guid))
    : [];

  React.useEffect(() => setActiveShotIndex(0), [focused?.guid, tab]);

  const toggleSelectGuid = (guid: string) => {
    setSelectedGuids((prev) => {
      const next = new Set(prev);
      if (next.has(guid)) next.delete(guid);
      else next.add(guid);
      return next;
    });
  };

  const toggleAll = () => {
    const next = new Set(selectedGuids);
    for (const guid of compatibleGuids) {
      if (allChecked) next.delete(guid);
      else next.add(guid);
    }
    setSelectedGuids(next);
  };

  const handleConfirmInstall = async () => {
    if (!canReviewInstall) return;
    setReviewOpen(false);
    setInstalling(true);
    setCancelling(false);
    setError("");
    setStatusMessage("");
    setProgress({
      name: selection.games[0]?.name ?? "Preparing...",
      done: 0,
      total: selection.totalBytes,
    });
    try {
      const installedGuids = await installGames(
        selectedRoot,
        sourcePaths,
        selection.games.map((g) => g.guid),
        library.review_id,
        (ev) => {
          if (mountedRef.current) setProgress(ev);
        },
      );
      if (!mountedRef.current) return;
      setSelectedGuids(new Set());
      setStatusMessage(
        `Installed ${installedGuids.length} game${installedGuids.length === 1 ? "" : "s"} to ${selectedRoot}.`,
      );
      await loadDriveInventory(selectedRoot, sourcePaths);
    } catch (err) {
      await loadDriveInventory(selectedRoot, sourcePaths);
      if (mountedRef.current)
        setError(
          errorDetail(err) +
            " Games already copied stay installed. Review the remaining selection before trying again.",
        );
    } finally {
      if (mountedRef.current) {
        setInstalling(false);
        setCancelling(false);
        setProgress(null);
      }
    }
  };

  const handleCancelInstall = async () => {
    if (!installing || cancelling) return;
    setCancelling(true);
    try {
      await cancelGames();
    } catch (err) {
      setCancelling(false);
      if (mountedRef.current) setError(errorDetail(err));
    }
  };

  const canReviewInstall =
    Boolean(selectedRoot && library.review_id) &&
    !installing &&
    !loading &&
    selection.count > 0 &&
    !selection.exceedsFreeSpace;

  const currentShot = activeShots[activeShotIndex] ?? activeShots[0] ?? null;

  const focusedBadge = focused
    ? installed.includes(focused)
      ? { label: "Installed", cls: "bg-[#e6f5ea] text-[#1e6a2a]" }
      : focused.blocked
        ? { label: "Unavailable", cls: "bg-[#fbe9e7] text-[#a3261d]" }
        : imports.includes(focused)
          ? { label: "Ready to install", cls: "bg-[#e7f0fb] text-[#22518a]" }
          : { label: "Preview only", cls: "bg-[#eef2f7] text-[#465266]" }
    : null;

  return (
    <InstallerScreen.Root
      aria-labelledby="games-screen-title"
      className="relative flex h-full min-h-0 flex-1 flex-col text-left"
    >
      <div className="store-shell relative flex min-h-0 flex-1 flex-col">
        {/* iOS 6 Store Navbar */}
        <header
          inert={reviewOpen || installing}
          className="store-navbar flex shrink-0 flex-wrap items-center justify-between gap-2 px-3.5 py-2"
        >
          <div className="flex min-w-0 items-center gap-2.5">
            <button
              type="button"
              onClick={onBack}
              disabled={installing}
              className="store-nav-btn px-3 py-1 text-[12px] font-semibold"
            >
              &lsaquo; Back
            </button>
            <span
              className="store-squircle inline-flex size-7 shrink-0 items-center justify-center text-white"
              style={{ background: "linear-gradient(180deg, #eb6a5f 0%, #b52a20 100%)" }}
              aria-hidden="true"
            >
              <svg viewBox="0 0 24 24" width="14" height="14" className="relative z-10">
                <path
                  d="M6.5 9.5A3.5 3.5 0 0 0 3 13l-.6 4a2.3 2.3 0 0 0 3.9 1.9L8.5 17h7l2.2 1.9A2.3 2.3 0 0 0 21.6 17L21 13a3.5 3.5 0 0 0-3.5-3.5h-11ZM8 12v2.5M6.75 13.25h2.5M15.5 12.5h.01M17.5 14h.01"
                  fill="none"
                  stroke="currentColor"
                  strokeWidth="1.9"
                  strokeLinecap="round"
                  strokeLinejoin="round"
                />
              </svg>
            </span>
            <div className="flex min-w-0 flex-wrap items-center gap-2">
              <h1
                id="games-screen-title"
                ref={headingRef}
                tabIndex={-1}
                className="store-nav-title text-[15px] font-bold tracking-tight outline-none"
              >
                Games
              </h1>
              <span
                className="max-w-[190px] truncate rounded bg-black/25 px-2 py-0.5 text-[11px] font-medium text-white/95"
                title={selectedRoot || "No iPod in Disk Mode"}
              >
                {selectedRoot
                  ? library.free_bytes !== null
                    ? `${selectedRoot} · ${formatDriveSpace(library.free_bytes)} free`
                    : selectedRoot
                  : "Preview mode"}
              </span>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-1.5">
            {(drives.length > 1 || drives.some((d) => d.root !== selectedRoot)) && (
              <select
                aria-label="Select connected iPod drive"
                value={selectedRoot}
                disabled={installing || loading}
                onChange={(e) => {
                  setSelectedGuids(new Set());
                  void loadDriveInventory(e.target.value, sourcePaths);
                }}
                className="max-w-[165px] rounded-md border border-[#3c4c63] bg-white/95 px-2 py-1 text-[11px] text-[#1d2430] outline-none"
              >
                {!drives.some((d) => d.root === selectedRoot) && (
                  <option value={selectedRoot}>{selectedRoot || "Choose a drive"}</option>
                )}
                {drives.map((d) => (
                  <option key={d.root} value={d.root}>
                    {d.label} ({d.root})
                  </option>
                ))}
              </select>
            )}

            <button
              type="button"
              disabled={installing || loading}
              onClick={() => void handlePickDrive()}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Choose iPod...
            </button>
            <button
              type="button"
              disabled={installing || loading}
              onClick={() => {
                setRefresh((n) => n + 1);
                void loadDriveInventory(selectedRoot || undefined, sourcePaths);
              }}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Refresh
            </button>
          </div>
        </header>

        {/* Sub-toolbar: Search, Import Actions & Authorization */}
        <div
          inert={reviewOpen || installing}
          className="store-searchbar flex shrink-0 flex-wrap items-center justify-between gap-2 px-3 py-2"
        >
          <div className="flex min-w-[180px] flex-1 items-center gap-2">
            <input
              type="search"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              aria-label="Search games"
              placeholder="Search games..."
              className="min-w-[130px] max-w-[230px] flex-1 rounded-full border border-[#8e98a6] bg-white px-3 py-1 text-[11.5px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
            />
            {apple ? (
              <div className="flex items-center gap-1.5">
                <button
                  type="button"
                  disabled={loading}
                  className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                  onClick={() => void handlePickSources(false)}
                >
                  Add .ipg files
                </button>
                <button
                  type="button"
                  disabled={loading}
                  className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                  onClick={() => void handlePickSources(true)}
                >
                  Add folder
                </button>
              </div>
            ) : (
              <button
                type="button"
                className="store-btn-blue px-3 py-1 text-[11px] font-bold"
                onClick={onHomebrew}
              >
                Browse homebrew in Store
              </button>
            )}
          </div>

          <div className="flex flex-wrap items-center gap-1.5">
            {apple && (
              <button
                type="button"
                disabled={loading}
                onClick={() => setAuthOpen(true)}
                className={
                  selectedRoot && !loading && !library.authorization_present
                    ? "store-btn-blue px-2.5 py-1 text-[11px] font-bold"
                    : "store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                }
              >
                Authorization &amp; backups
                {selectedRoot &&
                  !loading &&
                  (library.authorization_present ? " · Found" : " · Missing")}
              </button>
            )}
            {authOpen && (
              <GameAuthorization
                root={selectedRoot}
                paths={sourcePaths}
                reviewId={library.review_id}
                onClose={() => {
                  setAuthOpen(false);
                  void loadDriveInventory(selectedRoot || undefined, sourcePaths);
                }}
              />
            )}
          </div>
        </div>

        {/* Main Pinstripe Body */}
        <div className="store-pinstripe relative flex min-h-0 flex-1 flex-col overflow-hidden">
          {/* Floating status / error banners */}
          {(statusMessage || error) && (
            <div className="pointer-events-none absolute top-2.5 right-3 left-3 z-20 flex flex-col items-end gap-1.5 text-[12px]">
              {error && (
                <div
                  role="alert"
                  className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#cf7b75] bg-[#fceceb] px-3 py-1.5 text-[#941f18] shadow-md"
                >
                  <span className="min-w-0 flex-1 break-words">{error}</span>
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
              {statusMessage && (
                <div
                  role="status"
                  className="pointer-events-auto flex w-full max-w-xl items-center justify-between gap-2 rounded-md border border-[#6ca875] bg-[#eaf7ec] px-3 py-1.5 text-[#1b5424] shadow-md"
                >
                  <span className="min-w-0 flex-1 break-words">{statusMessage}</span>
                  <button
                    type="button"
                    aria-label="Dismiss status message"
                    onClick={() => setStatusMessage("")}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
                  </button>
                </div>
              )}
            </div>
          )}

          {/* Drag-and-drop overlay */}
          {isDragging && (
            <div className="pointer-events-none absolute inset-3 z-30 flex items-center justify-center rounded-xl border-2 border-dashed border-[#2467da] bg-[#eef5ff]/95 text-center shadow-lg">
              <div className="px-6 py-4">
                <p className="text-[14px] font-bold text-[#1a4e9b]">
                  Drop .ipg files or extracted Olsro folders
                </p>
                <p className="mt-1 text-[12px] text-[#455164]">
                  Multiple files and folders are supported.
                </p>
              </div>
            </div>
          )}

          <div
            inert={reviewOpen || installing}
            className="grid min-h-0 flex-1 grid-cols-1 min-[740px]:grid-cols-[minmax(300px,45%)_1fr]"
          >
            {/* Left Compact Store-like List */}
            <div className="ws-scroll flex min-h-0 flex-col space-y-3 overflow-y-auto border-b border-[#8e99aa] p-3 min-[740px]:border-r min-[740px]:border-b-0">
              {apple && sourcePaths.length > 0 && (
                <details className="store-group text-[11.5px]">
                  <summary className="cursor-pointer px-3 py-2 font-semibold text-[#1d2430]">
                    {sourcePaths.length} import source{sourcePaths.length === 1 ? "" : "s"}
                  </summary>
                  <div className="flex flex-wrap items-center gap-1.5 border-t border-[#e2e6ec] bg-[#f8f9fc] px-3 py-2">
                    {sourcePaths.map((path) => (
                      <button
                        key={path}
                        type="button"
                        title={path}
                        disabled={loading}
                        aria-label={`Remove ${basenameOfPath(path)}`}
                        onClick={() => updateSources(sourcePaths.filter((p) => p !== path))}
                        className="max-w-full cursor-pointer truncate rounded border border-[#b8c1ce] bg-white px-2 py-0.5 text-[11px] text-[#1d2430] hover:bg-[#eef2f7]"
                      >
                        {basenameOfPath(path)} &times;
                      </button>
                    ))}
                    <button
                      type="button"
                      disabled={loading}
                      className="cursor-pointer px-1.5 py-0.5 text-[11px] font-semibold text-[#22518a] hover:underline"
                      onClick={() => updateSources([])}
                    >
                      Clear all
                    </button>
                  </div>
                </details>
              )}

              {apple && library.warnings.length > 0 && (
                <details className="rounded-lg border border-[#caa45e] bg-[#fdf5e4] px-3 py-2 text-[11.5px] break-words text-[#5b3d0d] shadow-xs">
                  <summary className="cursor-pointer font-semibold">
                    Import warnings ({library.warnings.length})
                  </summary>
                  <div className="mt-1.5 space-y-1 text-[11px]">
                    {library.warnings.map((warning, i) => (
                      <p key={i}>{warning}</p>
                    ))}
                  </div>
                </details>
              )}

              {offline && (
                <p className="px-1 text-[11px] text-[#556173]">
                  Catalog unavailable. Local games still work.
                </p>
              )}

              {loading && (
                <div className="store-group p-3 text-[12px] text-[#455164]" role="status">
                  Scanning games...
                </div>
              )}

              {!loading && !visible.length && query.trim() && (
                <div className="store-group p-5 text-center">
                  <p className="text-[13px] font-bold text-[#1d2430]">
                    No games match "{query.trim()}"
                  </p>
                  <p className="mt-1 text-[11.5px] text-[#556173]">
                    Try a different title or clear the search filter.
                  </p>
                  <button
                    type="button"
                    onClick={() => setQuery("")}
                    className="store-btn-silver mt-3 px-3 py-1 text-[11.5px] font-semibold"
                  >
                    Clear search
                  </button>
                </div>
              )}

              {!loading && !imports.length && !installed.length && !query.trim() && (
                <div className="ws-dropzone p-3.5">
                  <h2 className="text-[12.5px] font-bold text-[#1d2430]">
                    {apple ? "Drop Click Wheel games here" : "No homebrew games installed"}
                  </h2>
                  <p className="mt-1 text-[11.5px] leading-relaxed text-[#526074]">
                    {apple
                      ? "Drop .ipg files or an extracted folder here, or use Add .ipg files / Add folder above. For Olsro's collection, choose the All iPods folder."
                      : "Select a game below to preview it, or use Browse homebrew in Store above to install."}
                    {!selectedRoot && " Connect your iPod in Disk Mode to see installed games."}
                  </p>
                </div>
              )}

              {groups.map(
                ({ label, items, source }) =>
                  items.length > 0 && (
                    <section key={label}>
                      <h2 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                        {label} ({items.length})
                      </h2>
                      <div className="store-group">
                        {items.map((g, i) => {
                          const checked = selectedGuids.has(g.guid);
                          const art = g.cover || g.screenshots[0] || gameScreenshots(g.guid)[0];
                          const isFocused = focused === g;
                          const isLast = i === items.length - 1;
                          const isInstalledRow = !source && installed.includes(g);
                          return (
                            <div
                              key={`${g.guid}-${i}`}
                              className={`flex items-center gap-2 px-2.5 py-2 transition-colors ${
                                !isLast ? "border-b border-[#e2e6ec]" : ""
                              } ${isFocused ? "store-row-selected" : "bg-white hover:bg-[#f5f7fb]"}`}
                            >
                              {source && !g.blocked && (
                                <input
                                  type="checkbox"
                                  aria-label={`Select ${g.name}`}
                                  checked={checked}
                                  disabled={loading}
                                  onChange={() => {
                                    setFocus(g.guid);
                                    toggleSelectGuid(g.guid);
                                  }}
                                  className="size-3.5 shrink-0 cursor-pointer accent-[#2467da]"
                                />
                              )}
                              <button
                                type="button"
                                aria-pressed={isFocused}
                                onClick={() => setFocus(g.guid)}
                                className="flex min-w-0 flex-1 cursor-pointer items-center gap-2.5 text-left focus:outline-none"
                              >
                                <GameRowIcon name={g.name} guid={g.guid} art={art} />
                                <div className="min-w-0 flex-1">
                                  <div
                                    className={`truncate text-[12.5px] font-bold ${
                                      isFocused ? "text-white" : "text-[#1d2430]"
                                    }`}
                                    title={g.name}
                                  >
                                    {g.name}
                                  </div>
                                  <p
                                    className={`truncate text-[11px] tabular-nums ${
                                      isFocused ? "text-white/85" : "text-[#5f6b7d]"
                                    }`}
                                  >
                                    {g.version
                                      ? `v${g.version} · ${formatBytes(g.bytes)}`
                                      : "Catalog preview"}
                                  </p>
                                </div>
                                <div className="flex shrink-0 items-center gap-1.5">
                                  {source && g.blocked ? (
                                    <span
                                      className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                                        isFocused
                                          ? "bg-white/20 text-white"
                                          : "bg-[#fbe9e7] text-[#a3261d]"
                                      }`}
                                    >
                                      Unavailable
                                    </span>
                                  ) : isInstalledRow ? (
                                    <span
                                      className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                                        isFocused
                                          ? "bg-white/25 text-white"
                                          : "bg-[#e6f5ea] text-[#1e6a2a]"
                                      }`}
                                    >
                                      Installed
                                    </span>
                                  ) : source && checked ? (
                                    <span
                                      className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                                        isFocused
                                          ? "bg-white/25 text-white"
                                          : "bg-[#e7f0fb] text-[#22518a]"
                                      }`}
                                    >
                                      Selected
                                    </span>
                                  ) : null}
                                  <span
                                    aria-hidden="true"
                                    className={`text-[15px] leading-none font-bold ${
                                      isFocused ? "text-white" : "text-[#9ca5b4]"
                                    }`}
                                  >
                                    &rsaquo;
                                  </span>
                                </div>
                              </button>
                            </div>
                          );
                        })}
                      </div>
                    </section>
                  ),
              )}
            </div>

            {/* Right Pinstriped Inspector */}
            <aside className="ws-scroll min-h-0 overflow-y-auto p-3.5 text-[12px] text-[#455164]">
              {focused ? (
                <div className="space-y-3.5">
                  <div className="store-group p-3.5">
                    <div className="flex items-start gap-3">
                      <GameRowIcon
                        name={focused.name}
                        guid={focused.guid}
                        art={focused.cover || currentShot}
                        size="lg"
                      />
                      <div className="min-w-0 flex-1">
                        <h2 className="text-[15px] font-bold leading-snug break-words text-[#18202c]">
                          {focused.name}
                        </h2>
                        <div className="mt-1 flex flex-wrap items-center gap-1.5">
                          {focusedBadge && (
                            <span
                              className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${focusedBadge.cls}`}
                            >
                              {focusedBadge.label}
                            </span>
                          )}
                          {focused.version && (
                            <span className="text-[11px] text-[#5f6b7d] tabular-nums">
                              v{focused.version} · {formatBytes(focused.bytes)}
                            </span>
                          )}
                        </div>
                      </div>
                    </div>

                    {canSelect && (
                      <div className="mt-3 border-t border-[#e2e6ec] pt-3">
                        <button
                          type="button"
                          className={`w-full py-1.5 text-[12px] font-bold ${
                            selectedGuids.has(focused.guid) ? "store-btn-silver" : "store-btn-blue"
                          }`}
                          disabled={loading}
                          onClick={() => toggleSelectGuid(focused.guid)}
                        >
                          {selectedGuids.has(focused.guid)
                            ? "Remove from selection"
                            : "Select for install"}
                        </button>
                      </div>
                    )}
                  </div>

                  {(currentShot || focused.cover) && (
                    <section>
                      <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                        {currentShot ? "Gameplay screenshots" : "Cover art"}
                      </h3>
                      <div className="store-group p-3">
                        {currentShot ? (
                          <div className="space-y-2">
                            <div className="overflow-hidden rounded-md border border-[#aeb7c4] bg-[#111318]">
                              <img
                                referrerPolicy="no-referrer"
                                className="aspect-[4/3] w-full object-contain"
                                src={currentShot}
                                alt={`${focused.name} gameplay`}
                              />
                            </div>
                            {activeShots.length > 1 && (
                              <div className="flex flex-wrap gap-1.5">
                                {activeShots.map((src, i) => (
                                  <button
                                    key={i}
                                    type="button"
                                    aria-pressed={currentShot === src}
                                    aria-label={`Screenshot ${i + 1}`}
                                    onClick={() => setActiveShotIndex(i)}
                                    className={`w-13 cursor-pointer overflow-hidden rounded border bg-[#111318] transition ${
                                      currentShot === src
                                        ? "border-[#2467da] ring-2 ring-[#2467da]/35"
                                        : "border-[#aeb7c4] opacity-75 hover:opacity-100"
                                    }`}
                                  >
                                    <img
                                      referrerPolicy="no-referrer"
                                      src={src}
                                      alt=""
                                      className="aspect-[4/3] w-full object-contain"
                                    />
                                  </button>
                                ))}
                              </div>
                            )}
                          </div>
                        ) : (
                          <img
                            referrerPolicy="no-referrer"
                            src={focused.cover ?? undefined}
                            alt={`${focused.name} cover`}
                            className="mx-auto max-h-56 rounded-md border border-[#c7cfd9]"
                          />
                        )}
                      </div>
                    </section>
                  )}

                  {sampleGames.includes(focused) && (
                    <div className="store-group px-3.5 py-2.5 text-[11.5px] text-[#455164]">
                      Preview only. Game files are not included.
                    </div>
                  )}

                  {focused.blocked && (
                    <div className="rounded-md border border-[#cf7b75] bg-[#fceceb] px-3 py-2 text-[11.5px] break-words text-[#941f18]">
                      {focused.blocked}
                    </div>
                  )}

                  {apple && (
                    <div className="store-group px-3.5 py-2.5 text-[11px] leading-relaxed text-[#586578]">
                      {!selectedRoot
                        ? "Connect an iPod in Disk Mode to check game authorization."
                        : library.authorization_present
                          ? "This iPod has an authorization file. Each game needs a matching key to launch."
                          : "Open Authorization & backups to set up game keys for this iPod."}
                    </div>
                  )}
                </div>
              ) : (
                <div className="flex h-full items-center justify-center p-6 text-center text-[12.5px] text-[#556173]">
                  Select a game from the list to view details and screenshots.
                </div>
              )}
            </aside>
          </div>

          {/* Selection / Review Bar */}
          {apple && (compatibleGuids.length > 0 || selection.count > 0) && (
            <div
              inert={reviewOpen || installing}
              className="ws-footerbar flex shrink-0 flex-wrap items-center gap-2 px-3.5 py-2 text-[12px]"
            >
              {compatibleGuids.length > 0 && (
                <button
                  type="button"
                  className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                  disabled={loading}
                  onClick={toggleAll}
                >
                  {allChecked ? "Deselect" : "Select"}{" "}
                  {query.trim() ? "matching" : "all compatible"} ({compatibleGuids.length})
                </button>
              )}
              <span
                className={`ml-auto text-[11.5px] tabular-nums ${
                  selection.exceedsFreeSpace ? "font-bold text-[#a3261d]" : "text-[#384457]"
                }`}
              >
                {!selectedRoot || !library.review_id
                  ? "Choose an iPod to install"
                  : selection.exceedsFreeSpace
                    ? "Not enough space (4 MiB reserve)"
                    : `${formatBytes(selection.totalBytes)} selected`}
              </span>
              <button
                type="button"
                className="store-btn-green px-3.5 py-1 text-[11.5px] font-bold"
                disabled={!canReviewInstall}
                onClick={() => setReviewOpen(true)}
              >
                Review &amp; install ({selection.count})
              </button>
            </div>
          )}
        </div>

        {/* Review confirmation modal */}
        {reviewOpen && (
          <div
            onKeyDown={(event) => {
              if (event.key === "Escape") setReviewOpen(false);
            }}
            role="dialog"
            aria-modal="true"
            aria-labelledby="games-review-title"
            className="absolute inset-0 z-40 flex items-center justify-center bg-black/45 p-4"
          >
            <div className="ws-dialog flex max-h-[88%] w-full max-w-md flex-col overflow-hidden">
              <header className="store-navbar shrink-0 px-4 py-2.5">
                <h2 id="games-review-title" className="store-nav-title text-[14.5px] font-bold">
                  Review game installation
                </h2>
                <p className="truncate font-mono text-[10.5px] text-white/85">
                  Install on {selectedRoot}
                </p>
              </header>
              <div className="store-pinstripe ws-scroll min-h-0 flex-1 space-y-3 overflow-y-auto p-4 text-[12px]">
                <ul className="store-group divide-y divide-[#e2e6ec]">
                  {selection.games.map((g) => (
                    <li
                      key={g.guid}
                      className="flex items-center justify-between gap-2 px-3 py-2"
                    >
                      <span className="truncate font-semibold text-[#1d2430]">
                        {g.name}{" "}
                        <span className="text-[11px] font-normal text-[#6b7688]">
                          v{g.version}
                        </span>
                      </span>
                      <span className="shrink-0 text-[11px] text-[#455164] tabular-nums">
                        {formatBytes(g.bytes)}
                      </span>
                    </li>
                  ))}
                </ul>

                <div className="store-group space-y-1.5 px-3 py-2.5 text-[11.5px]">
                  <div className="flex items-center justify-between text-[#1d2430]">
                    <span>Total size</span>
                    <span className="font-bold tabular-nums">
                      {formatBytes(selection.totalBytes)}
                    </span>
                  </div>
                  {selection.remainingBytes !== null && (
                    <div className="flex items-center justify-between text-[#455164]">
                      <span>Estimated free space after install</span>
                      <span className="tabular-nums">
                        {formatDriveSpace(Math.max(0, selection.remainingBytes))}
                      </span>
                    </div>
                  )}
                </div>

                <div className="rounded-md border border-[#caa45e] bg-[#fdf5e4] px-3 py-2.5 text-[11.5px] leading-relaxed text-[#5b3d0d]">
                  {library.authorization_present
                    ? "This iPod has an authorization file, but individual games may still need authorization."
                    : "No authorization file was found. These games may appear in the menu but fail to launch."}{" "}
                  Revision Manager backs up authorization, saves and scores before installing.
                  If the backup fails, installation stops. With a saved or imported key source
                  and a known iPod ID, it also merges game keys into the authorization file.
                </div>
              </div>
              <footer className="ws-footerbar flex shrink-0 items-center justify-end gap-2 px-4 py-2.5">
                <button
                  type="button"
                  autoFocus
                  onClick={() => setReviewOpen(false)}
                  className="store-btn-silver px-3 py-1 text-[12px] font-semibold"
                >
                  Cancel
                </button>
                <button
                  type="button"
                  onClick={() => void handleConfirmInstall()}
                  className="store-btn-green px-3.5 py-1 text-[12px] font-bold"
                >
                  Install {selection.count} game{selection.count === 1 ? "" : "s"}
                </button>
              </footer>
            </div>
          </div>
        )}

        {/* Busy installation progress overlay */}
        {installing && (
          <div
            role="status"
            aria-live="polite"
            className="absolute inset-0 z-50 flex items-center justify-center bg-black/45 p-4"
          >
            <div className="store-terminal w-full max-w-sm space-y-2.5 rounded-xl border border-[#454d59] px-4 py-3.5 shadow-2xl">
              <h2 className="text-[14px] font-bold text-[#e6edf7]">Installing games...</h2>
              <p className="truncate text-[11.5px] text-[#a9d0ff]">
                {progress?.name ?? "Preparing..."}
              </p>
              <div className="h-2 w-full overflow-hidden rounded-full bg-[#2a303b]">
                <div
                  className="h-full rounded-full bg-[#5ca2ff] transition-all duration-150"
                  style={{
                    width: `${
                      progress && progress.total > 0
                        ? Math.min(100, Math.round((progress.done / progress.total) * 100))
                        : 10
                    }%`,
                  }}
                />
              </div>
              <div className="flex items-center justify-between text-[11px] text-[#9eb0c7]">
                <span className="tabular-nums">
                  {progress
                    ? `${formatBytes(progress.done)} of ${formatBytes(progress.total)}`
                    : "Starting..."}
                </span>
                <button
                  type="button"
                  disabled={cancelling}
                  onClick={() => void handleCancelInstall()}
                  className="store-btn-red px-2.5 py-0.5 text-[11px] font-bold"
                >
                  {cancelling ? "Cancelling..." : "Cancel"}
                </button>
              </div>
            </div>
          </div>
        )}

        {/* Bottom iOS 6 Store Tab Bar */}
        <nav
          inert={reviewOpen || installing}
          aria-label="Game libraries"
          role="tablist"
          className="store-tabbar grid shrink-0 grid-cols-2 gap-1 px-2 py-1.5"
        >
          {(
            [
              {
                id: "apple" as const,
                label: "Apple games",
                count: library.installed.length + available.length,
              },
              {
                id: "homebrew" as const,
                label: "Homebrew",
                count: homebrewGames.length,
              },
            ] as const
          ).map((item) => {
            const active = tab === item.id;
            return (
              <button
                key={item.id}
                type="button"
                role="tab"
                aria-selected={active}
                onClick={() => {
                  setTab(item.id);
                  setQuery("");
                }}
                className={`relative flex cursor-pointer flex-col items-center justify-center gap-0.5 py-1 transition ${
                  active ? "store-tab-active" : "hover:bg-white/5"
                }`}
              >
                <div className="relative">
                  <GameTabIcon id={item.id} active={active} />
                  {item.count > 0 && (
                    <span className="store-badge absolute -top-1.5 -right-3.5 flex min-w-4 items-center justify-center rounded-full px-1 text-[9px] leading-3.5 font-bold text-white tabular-nums">
                      {item.count}
                    </span>
                  )}
                </div>
                <span
                  className={`text-[10px] font-semibold tracking-tight ${
                    active ? "text-[#78c1ff]" : "text-[#b6bcc6]"
                  }`}
                >
                  {item.label}
                </span>
              </button>
            );
          })}
        </nav>
      </div>
    </InstallerScreen.Root>
  );
}
