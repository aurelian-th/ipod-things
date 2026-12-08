import React from "react";
import { useHeadingFocus } from "../hooks/useHeadingFocus";
import { openExternalUrl } from "../lib/backend";
import { errorDetail } from "../lib/errors";
import {
  applyStoreChanges,
  cancelStoreTask,
  detectIpodDrives,
  diskModeUpgradeFirmware,
  ejectIpodDrive,
  fetchRevisionCatalog,
  getCachedFirmwareStatus,
  importDecryptedOsos,
  loadCustomRepoUrls,
  pickIpodDrive,
  saveCustomRepoUrls,
  scanIpodDrive,
} from "../lib/store";
import {
  type BundleItem,
  type CachedFirmwareStatus,
  type Catalog,
  type ExtensionType,
  type IpodDriveSummary,
  type IpodScan,
  type ProgressEvent,
  type RepoSourceStatus,
  type StoreAction,
  type StorePackageRef,
  buildUpdateAllActions,
  classifyVersionAction,
  computeUpdatesAvailable,
  describeDetectedLayout,
  filterExtensions,
  formatBytes,
  getBundleStatus,
  getBundleVersions,
  getCatalogPackagesForSource,
  getExtensionStatus,
  getExtensionVersions,
  isApiCompatible,
  normalizeRepoInput,
  searchStorePackages,
} from "../lib/storeLogic";
import { InstallerScreen } from "./ui/InstallerScreen";

interface IStoreScreenProps {
  onBack: () => void;
  onOpenMigrate: () => void;
}

type StoreTab = "changes" | "sources" | "sections" | "installed" | "search";
type SectionKind = "all" | ExtensionType | "games" | "apps";

const SECTION_CHIPS: { id: SectionKind; label: string }[] = [
  { id: "all", label: "All" },
  { id: "audio", label: "Audio" },
  { id: "customization", label: "Customization" },
  { id: "media", label: "Media" },
  { id: "utility", label: "Utility" },
  { id: "connectivity", label: "Connectivity" },
  { id: "developer", label: "Developer" },
  { id: "games", label: "Games" },
  { id: "apps", label: "Apps" },
];

const SQUIRCLE_GRADIENTS: Record<string, string> = {
  audio: "linear-gradient(180deg, #9874e8 0%, #613ec0 100%)",
  customization: "linear-gradient(180deg, #f3a154 0%, #cf651c 100%)",
  media: "linear-gradient(180deg, #ef6d97 0%, #bd2d5b 100%)",
  utility: "linear-gradient(180deg, #52b7bc 0%, #257a82 100%)",
  connectivity: "linear-gradient(180deg, #62a7fa 0%, #2468cb 100%)",
  developer: "linear-gradient(180deg, #57be7f 0%, #257c47 100%)",
  game: "linear-gradient(180deg, #eb6a5f 0%, #b52a20 100%)",
  app: "linear-gradient(180deg, #6c7fe6 0%, #3a4cb4 100%)",
  store: "linear-gradient(180deg, #9d7248 0%, #5c3c20 100%)",
};

function pkgKey(ref: StorePackageRef): string {
  return `${ref.kind}:${ref.item.id}::${ref.item.source_url ?? ""}`;
}

function resolveSources(catalog: Catalog): RepoSourceStatus[] {
  if (catalog.sources && catalog.sources.length > 0) {
    return catalog.sources;
  }
  return [
    {
      repo: catalog.repo,
      name: catalog.repo_name ?? catalog.repo,
      description: catalog.repo_description ?? null,
      icon: catalog.repo_icon ?? null,
      maintainer: catalog.maintainer ?? null,
      website: catalog.website ?? `https://github.com/${catalog.repo}`,
      url: `https://raw.githubusercontent.com/${catalog.repo}/${catalog.branch || "main"}/catalog.json`,
      official: true,
      ok: true,
      error: null,
      added_extensions: catalog.extensions.length,
      added_games: catalog.games.length,
      added_apps: catalog.apps.length,
      total_extensions: catalog.extensions.length,
      total_games: catalog.games.length,
      total_apps: catalog.apps.length,
      skipped_duplicates: 0,
      skipped_incompatible: 0,
    },
  ];
}

function findPackageByKey(
  catalog: Catalog,
  key: string | null,
  sourceRepoFilter?: string | null,
): StorePackageRef | null {
  if (!key) return null;
  const colon = key.indexOf(":");
  if (colon < 0) return null;
  const kind = key.slice(0, colon);
  const rest = key.slice(colon + 1);
  const sep = rest.indexOf("::");
  const id = sep >= 0 ? rest.slice(0, sep) : rest;
  const srcUrl = sep >= 0 ? rest.slice(sep + 2) : "";
  const pools = [
    ...(srcUrl ? [getCatalogPackagesForSource(catalog, srcUrl)] : []),
    ...(sourceRepoFilter ? [getCatalogPackagesForSource(catalog, sourceRepoFilter)] : []),
    catalog,
  ];
  for (const pool of pools) {
    if (kind === "extension") {
      const item = pool.extensions.find((e) => e.id === id);
      if (item) return { kind: "extension", item };
    } else if (kind === "game") {
      const item = pool.games.find((g) => g.id === id);
      if (item) return { kind: "game", item };
    } else if (kind === "app") {
      const item = pool.apps.find((a) => a.id === id);
      if (item) return { kind: "app", item };
    }
  }
  return null;
}

const StoreIcon: React.FC<{
  kindKey: string;
  iconUrl?: string | null;
  size?: "sm" | "lg";
}> = ({ kindKey, iconUrl, size = "sm" }) => {
  const [imgError, setImgError] = React.useState(false);

  React.useEffect(() => {
    setImgError(false);
  }, [iconUrl]);

  const bg = SQUIRCLE_GRADIENTS[kindKey] ?? SQUIRCLE_GRADIENTS.utility;
  const boxClass = size === "lg" ? "size-11" : "size-7";
  const glyphSize = size === "lg" ? 22 : 14;

  if (iconUrl && !imgError) {
    return (
      <span
        className={`store-icon-png inline-flex shrink-0 items-center justify-center ${boxClass}`}
        aria-hidden="true"
      >
        <img
          src={iconUrl}
          alt=""
          className="h-full w-full object-cover"
          onError={() => setImgError(true)}
        />
      </span>
    );
  }

  let glyph: React.ReactNode;
  if (kindKey === "audio") {
    glyph = (
      <path
        d="M9 17a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0Zm10-2a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0ZM9 17V7l10-2v10"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    );
  } else if (kindKey === "customization") {
    glyph = (
      <path
        d="M12 3a9 9 0 1 0 0 18 1.6 1.6 0 0 0 1.5-2.1c-.3-.7-.1-1.4.6-1.7.6-.3 1.4-.2 2.2-.2A4.7 4.7 0 0 0 21 12.3 9 9 0 0 0 12 3Z"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
      />
    );
  } else if (kindKey === "media") {
    glyph = (
      <path
        d="M8 6h12M8 12h12M8 18h8M4 6h.01M4 12h.01M4 18h.01"
        fill="none"
        stroke="currentColor"
        strokeWidth="2.2"
        strokeLinecap="round"
      />
    );
  } else if (kindKey === "connectivity") {
    glyph = (
      <path
        d="M12 3v14m0-14-3 3m3-3 3 3M7 11v2a5 5 0 0 0 10 0v-2M10 20h4"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    );
  } else if (kindKey === "developer") {
    glyph = (
      <path
        d="m8 8-4 4 4 4m8-8 4 4-4 4M13.5 6l-3 12"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    );
  } else if (kindKey === "game") {
    glyph = (
      <path
        d="M6.5 9.5A3.5 3.5 0 0 0 3 13l-.6 4a2.3 2.3 0 0 0 3.9 1.9L8.5 17h7l2.2 1.9A2.3 2.3 0 0 0 21.6 17L21 13a3.5 3.5 0 0 0-3.5-3.5h-11ZM8 12v2.5M6.75 13.25h2.5M15.5 12.5h.01M17.5 14h.01"
        fill="none"
        stroke="currentColor"
        strokeWidth="1.9"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    );
  } else if (kindKey === "store") {
    glyph = (
      <path
        d="M12 3 4 7.5v9L12 21l8-4.5v-9L12 3Zm-8 4.5L12 12l8-4.5M12 12v9"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinejoin="round"
      />
    );
  } else {
    glyph = (
      <path
        d="M12 3 4 7.5 12 12l8-4.5L12 3Zm-8 9 8 4.5 8-4.5M4 16.5 12 21l8-4.5"
        fill="none"
        stroke="currentColor"
        strokeWidth="2"
        strokeLinecap="round"
        strokeLinejoin="round"
      />
    );
  }

  return (
    <span
      className={`store-squircle inline-flex shrink-0 items-center justify-center text-white ${boxClass}`}
      style={{ background: bg }}
      aria-hidden="true"
    >
      <svg viewBox="0 0 24 24" width={glyphSize} height={glyphSize} className="relative z-10 drop-shadow-xs">
        {glyph}
      </svg>
    </span>
  );
};

const TabIcon: React.FC<{ id: StoreTab; active: boolean }> = ({ id, active }) => {
  const stroke = active ? "#62b6ff" : "#9aa1ac";
  return (
    <svg viewBox="0 0 24 24" width="20" height="20" aria-hidden="true">
      {id === "changes" && (
        <path
          d="M12 5a7 7 0 1 0 6.7 9M12 8.5V12l2.5 1.5M18 3v4h-4"
          fill="none"
          stroke={stroke}
          strokeWidth="2"
          strokeLinecap="round"
          strokeLinejoin="round"
        />
      )}
      {id === "sources" && (
        <path
          d="M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18Zm-8.5 9h17M12 3a13.5 13.5 0 0 1 0 18 13.5 13.5 0 0 1 0-18Z"
          fill="none"
          stroke={stroke}
          strokeWidth="1.8"
          strokeLinecap="round"
        />
      )}
      {id === "sections" && (
        <path
          d="M4 5.5A1.5 1.5 0 0 1 5.5 4h5A1.5 1.5 0 0 1 12 5.5v5a1.5 1.5 0 0 1-1.5 1.5h-5A1.5 1.5 0 0 1 4 10.5v-5Zm10 0A1.5 1.5 0 0 1 15.5 4h3A1.5 1.5 0 0 1 20 5.5v5a1.5 1.5 0 0 1-1.5 1.5h-3A1.5 1.5 0 0 1 14 10.5v-5Zm-10 9A1.5 1.5 0 0 1 5.5 13h13a1.5 1.5 0 0 1 1.5 1.5v4a1.5 1.5 0 0 1-1.5 1.5h-13A1.5 1.5 0 0 1 4 18.5v-4Z"
          fill="none"
          stroke={stroke}
          strokeWidth="1.8"
        />
      )}
      {id === "installed" && (
        <path
          d="M12 3 4.5 7v10L12 21l7.5-4V7L12 3Zm-7.5 4L12 11l7.5-4M12 11v10"
          fill="none"
          stroke={stroke}
          strokeWidth="1.8"
          strokeLinecap="round"
          strokeLinejoin="round"
        />
      )}
      {id === "search" && (
        <path
          d="m20 20-4.3-4.3M17 10.5a6.5 6.5 0 1 1-13 0 6.5 6.5 0 0 1 13 0Z"
          fill="none"
          stroke={stroke}
          strokeWidth="2"
          strokeLinecap="round"
        />
      )}
    </svg>
  );
};

export const StoreScreen: React.FC<IStoreScreenProps> = ({ onBack, onOpenMigrate }) => {
  const { headingRef } = useHeadingFocus();
  const [catalog, setCatalog] = React.useState<Catalog | null>(null);
  const [drives, setDrives] = React.useState<IpodDriveSummary[]>([]);
  const [selectedRoot, setSelectedRoot] = React.useState("");
  const [scan, setScan] = React.useState<IpodScan | null>(null);
  const [fwCache, setFwCache] = React.useState<CachedFirmwareStatus>({
    has_ipsw: false,
    has_decrypted_osos: false,
  });
  const [tab, setTab] = React.useState<StoreTab>("sections");
  const [section, setSection] = React.useState<SectionKind>("all");
  const [statusFilter, setStatusFilter] = React.useState<"all" | "installed" | "available">("all");
  const [sourceFilter, setSourceFilter] = React.useState<string>("");
  const [query, setQuery] = React.useState("");
  const [loading, setLoading] = React.useState(true);
  const [busy, setBusy] = React.useState(false);
  const [ejecting, setEjecting] = React.useState(false);
  const [progress, setProgress] = React.useState<ProgressEvent | null>(null);
  const [logLines, setLogLines] = React.useState<string[]>([]);
  const [showConsole, setShowConsole] = React.useState(false);
  const [statusMessage, setStatusMessage] = React.useState("");

  React.useEffect(() => {
    if (!statusMessage) return;
    const timer = window.setTimeout(() => setStatusMessage(""), 3200);
    return () => window.clearTimeout(timer);
  }, [statusMessage]);
  const [error, setError] = React.useState("");
  const [migrationDismissed, setMigrationDismissed] = React.useState(false);
  const [customRepos, setCustomRepos] = React.useState<string[]>(() => loadCustomRepoUrls());
  const [repoInput, setRepoInput] = React.useState("");
  const [pendingRemoveSource, setPendingRemoveSource] = React.useState<RepoSourceStatus | null>(null);
  const [selectedPackageKey, setSelectedPackageKey] = React.useState<string | null>(null);
  const [selectedSourceUrl, setSelectedSourceUrl] = React.useState<string | null>(null);
  const consolePreRef = React.useRef<HTMLPreElement | null>(null);

  React.useEffect(() => {
    if ((busy || showConsole) && consolePreRef.current) {
      consolePreRef.current.scrollTop = consolePreRef.current.scrollHeight;
    }
  }, [busy, logLines, showConsole]);

  const appendLog = React.useCallback((line: string) => {
    const time = new Date().toLocaleTimeString();
    setLogLines((prev) => [...prev.slice(-80), `[${time}] ${line}`]);
  }, []);

  const refreshAll = React.useCallback(
    async (preferredRoot?: string, reposOverride?: string[]) => {
      setLoading(true);
      setError("");
      try {
        const activeRepos = reposOverride ?? customRepos;
        const [cat, foundDrives, cache] = await Promise.all([
          fetchRevisionCatalog(undefined, activeRepos),
          detectIpodDrives(),
          getCachedFirmwareStatus(),
        ]);
        setCatalog(cat);
        setDrives(foundDrives);
        setFwCache(cache);
        const nextSources = resolveSources(cat);
        setSelectedSourceUrl((prev) =>
          prev && nextSources.some((s) => s.url === prev)
            ? prev
            : nextSources[0]?.url ?? null,
        );
        const nextRoot = preferredRoot || selectedRoot || foundDrives[0]?.root || "";
        if (nextRoot !== selectedRoot) {
          setMigrationDismissed(false);
        }
        setSelectedRoot(nextRoot);
        if (nextRoot) {
          const scanned = await scanIpodDrive(nextRoot);
          setScan(scanned);
        } else {
          setScan(null);
        }
      } catch (err) {
        setError(errorDetail(err));
      } finally {
        setLoading(false);
      }
    },
    [customRepos, selectedRoot],
  );

  React.useEffect(() => {
    void refreshAll();
  }, [refreshAll]);

  const handleAddRepo = async () => {
    setError("");
    try {
      const normalized = normalizeRepoInput(repoInput);
      if (customRepos.includes(normalized)) {
        setError("Repository is already added.");
        return;
      }
      const next = [...customRepos, normalized];
      saveCustomRepoUrls(next);
      setCustomRepos(next);
      setRepoInput("");
      setSelectedSourceUrl(normalized);
      await refreshAll(undefined, next);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const handleRemoveRepo = async (src: RepoSourceStatus) => {
    setPendingRemoveSource(null);
    const next = customRepos.filter((entry) => entry !== src.url);
    saveCustomRepoUrls(next);
    setCustomRepos(next);
    if (sourceFilter && sourceFilter === src.repo) {
      setSourceFilter("");
      setSelectedPackageKey(null);
    }
    await refreshAll(undefined, next);
  };

  const handlePickDrive = async () => {
    try {
      const picked = await pickIpodDrive();
      if (!picked) return;
      await refreshAll(picked.root);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const handleEject = async () => {
    if (!selectedRoot) return;
    setEjecting(true);
    setError("");
    setStatusMessage("");
    try {
      const msg = await ejectIpodDrive(selectedRoot);
      setStatusMessage(msg);
      setSelectedRoot("");
      setScan(null);
      setDrives((prev) => prev.filter((d) => d.root !== selectedRoot));
      setMigrationDismissed(false);
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setEjecting(false);
    }
  };

  const runActions = async (actions: StoreAction[], label: string) => {
    if (!selectedRoot) {
      setError("Connect your iPod in Disk Mode or choose its drive folder first.");
      return;
    }
    setBusy(true);
    setShowConsole(true);
    setError("");
    setStatusMessage("");
    setLogLines([]);
    setProgress({ step: "start", detail: label, completed: 0, total: actions.length });
    appendLog(`${label} (${actions.length} step(s))`);
    try {
      await applyStoreChanges(
        selectedRoot,
        actions,
        (ev) => {
          setProgress(ev);
          appendLog(ev.detail);
        },
        undefined,
        customRepos,
      );
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setStatusMessage(`${label} finished cleanly. Safely eject your iPod when done.`);
      appendLog("Completed.");
    } catch (err) {
      const msg = errorDetail(err);
      setError(msg);
      appendLog(`Error: ${msg}`);
    } finally {
      setBusy(false);
    }
  };

  const upgradeFirmware = async () => {
    if (!selectedRoot) return;
    setBusy(true);
    setShowConsole(true);
    setError("");
    setStatusMessage("");
    setLogLines([]);
    const startDetail = fwCache.has_decrypted_osos
      ? "Preparing revision.bin rebuild from cached Apple 2.0.5 firmware..."
      : "Preparing revision.bin rebuild from existing iPod firmware...";
    setProgress({ step: "start", detail: startDetail, completed: 0, total: 5 });
    appendLog(startDetail);
    try {
      await diskModeUpgradeFirmware(selectedRoot, (ev) => {
        setProgress(ev);
        appendLog(ev.detail);
      });
      setProgress({
        step: "scan",
        detail: "Rescanning iPod drive...",
        completed: 5,
        total: 5,
      });
      appendLog("Rescanning iPod drive...");
      const updated = await scanIpodDrive(selectedRoot);
      setScan(updated);
      setFwCache(await getCachedFirmwareStatus());
      setStatusMessage(
        updated.reprise_osos_matches_revola
          ? "Updated /Revision/Firmware/revision.bin and synced /osos-cfw.bin."
          : "Updated /Revision/Firmware/revision.bin on your iPod.",
      );
      appendLog("Core firmware update complete.");
    } catch (err) {
      const msg = errorDetail(err);
      setError(msg);
      appendLog(`Error: ${msg}`);
    } finally {
      setBusy(false);
    }
  };

  const handleImportOsos = async () => {
    setError("");
    setStatusMessage("");
    try {
      const next = await importDecryptedOsos();
      setFwCache(next);
      if (next.has_decrypted_osos) {
        setStatusMessage(
          "Cached verified Apple 2.0.5 firmware. You can now update revision.bin without DFU.",
        );
      }
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  const canRebuildWithoutDfu = Boolean(
    scan && (fwCache.has_decrypted_osos || scan.has_revola_bin || scan.has_reprise_osos),
  );

  const sources = React.useMemo(() => (catalog ? resolveSources(catalog) : []), [catalog]);
  const updates = React.useMemo(
    () => (catalog && scan ? computeUpdatesAvailable(catalog, scan) : []),
    [catalog, scan],
  );

  const visiblePackages = React.useMemo<StorePackageRef[]>(() => {
    if (!catalog) return [];
    const scoped = getCatalogPackagesForSource(catalog, sourceFilter || null);

    if (tab === "search") {
      return searchStorePackages(catalog, query, sourceFilter || null);
    }

    if (tab === "installed") {
      if (!scan) return [];
      const installedExtIds = new Set(scan.extensions.map((e) => e.id));
      const installedGameIds = new Set(scan.games.map((g) => g.id));
      const installedAppIds = new Set(scan.apps.map((a) => a.id));
      return [
        ...scoped.extensions
          .filter((item) => installedExtIds.has(item.id))
          .map((item): StorePackageRef => ({ kind: "extension", item })),
        ...scoped.games
          .filter((item) => installedGameIds.has(item.id))
          .map((item): StorePackageRef => ({ kind: "game", item })),
        ...scoped.apps
          .filter((item) => installedAppIds.has(item.id))
          .map((item): StorePackageRef => ({ kind: "app", item })),
      ];
    }

    const filterBundle = (items: BundleItem[], kind: "game" | "app") =>
      items
        .filter((item) => {
          if (statusFilter === "all") return true;
          const st = getBundleStatus(item, scan, kind);
          return statusFilter === "installed"
            ? st.status !== "not_installed"
            : st.status === "not_installed";
        })
        .map((item): StorePackageRef => ({ kind, item }));

    if (section === "games") {
      return filterBundle(scoped.games, "game");
    }
    if (section === "apps") {
      return filterBundle(scoped.apps, "app");
    }

    const extCategory = section === "all" ? "all" : section;
    const exts = filterExtensions(scoped.extensions, extCategory, "")
      .filter((ext) => {
        if (statusFilter === "all") return true;
        const st = getExtensionStatus(ext, scan);
        return statusFilter === "installed" ? st.status !== "not_installed" : st.status === "not_installed";
      })
      .map((item): StorePackageRef => ({ kind: "extension", item }));

    if (section !== "all") {
      return exts;
    }

    return [
      ...exts,
      ...filterBundle(scoped.games, "game"),
      ...filterBundle(scoped.apps, "app"),
    ];
  }, [catalog, query, scan, section, sourceFilter, statusFilter, tab]);

  const activePackage = React.useMemo<StorePackageRef | null>(() => {
    if (!catalog) return null;
    if (tab !== "changes" && tab !== "sources") {
      if (selectedPackageKey) {
        const inVisible = visiblePackages.find((ref) => pkgKey(ref) === selectedPackageKey);
        if (inVisible) return inVisible;
      }
      if (visiblePackages.length > 0) return visiblePackages[0];
    }
    const explicit = findPackageByKey(catalog, selectedPackageKey, sourceFilter || null);
    if (explicit) return explicit;
    if (tab === "changes" && updates.length > 0) {
      return findPackageByKey(catalog, `${updates[0].kind}:${updates[0].id}`, sourceFilter || null);
    }
    if (visiblePackages.length > 0) return visiblePackages[0];
    if (catalog.extensions.length > 0) {
      return { kind: "extension", item: catalog.extensions[0] };
    }
    if (catalog.games.length > 0) {
      return { kind: "game", item: catalog.games[0] };
    }
    if (catalog.apps.length > 0) {
      return { kind: "app", item: catalog.apps[0] };
    }
    return null;
  }, [catalog, selectedPackageKey, sourceFilter, tab, updates, visiblePackages]);

  const selectedSource = React.useMemo(
    () => sources.find((s) => s.url === selectedSourceUrl) ?? sources[0] ?? null,
    [selectedSourceUrl, sources],
  );

  const layoutMeta = scan ? describeDetectedLayout(scan.layout) : null;
  const pct =
    progress && progress.total > 0
      ? Math.min(100, Math.round((progress.completed * 100) / progress.total))
      : 0;

  const openWebsite = (url: string) => {
    void openExternalUrl(url).catch((err: unknown) => {
      setError(`Could not open ${url}: ${errorDetail(err)}`);
    });
  };

  const renderPackageRow = (ref: StorePackageRef, isLast: boolean) => {
    const key = pkgKey(ref);
    const isSelected = activePackage ? pkgKey(activePackage) === key : false;
    const isExt = ref.kind === "extension";
    const status = isExt
      ? getExtensionStatus(ref.item, scan)
      : getBundleStatus(ref.item, scan, ref.kind);
    const versionCount = isExt
      ? getExtensionVersions(ref.item).length
      : getBundleVersions(ref.item).length;
    const compat = !isExt || !catalog || isApiCompatible(ref.item.api, catalog.firmware.api);
    const squircleKey = isExt ? ref.item.type : ref.kind;

    return (
      <button
        key={key}
        type="button"
        onClick={() => setSelectedPackageKey(key)}
        className={`flex w-full cursor-pointer items-center gap-2.5 px-3 py-2 text-left transition-colors ${
          !isLast ? "border-b border-[#e2e6ec]" : ""
        } ${isSelected ? "store-row-selected" : "bg-white hover:bg-[#f5f7fb]"}`}
      >
        <StoreIcon kindKey={squircleKey} iconUrl={ref.item.icon} />
        <div className="min-w-0 flex-1">
          <div className="flex items-center gap-1.5">
            <span className={`truncate text-[13px] font-bold ${isSelected ? "text-white" : "text-[#1d2430]"}`}>
              {ref.item.name}
            </span>
            {ref.item.source_repo && (
              <span
                className={`shrink-0 rounded px-1.5 py-0.2 text-[10px] font-medium ${
                  isSelected
                    ? "bg-white/20 text-white"
                    : "bg-[#e7f0fb] text-[#22518a]"
                }`}
              >
                {ref.item.source_repo}
              </span>
            )}
          </div>
          <p className={`truncate text-[11px] ${isSelected ? "text-white/85" : "text-[#5f6b7d]"}`}>
            v{ref.item.version}
            {ref.item.author ? ` · ${ref.item.author}` : ""}
            {versionCount > 1 ? ` · ${versionCount} versions` : ""}
          </p>
        </div>
        <div className="flex shrink-0 items-center gap-1.5">
          {!compat ? (
            <span
              className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                isSelected ? "bg-white/20 text-white" : "bg-[#fbe9e7] text-[#a3261d]"
              }`}
            >
              API {ref.item.api}
            </span>
          ) : status.status === "update_available" ? (
            <span
              className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                isSelected ? "bg-white/25 text-white" : "bg-[#fff1d6] text-[#8b4f06]"
              }`}
            >
              Update
            </span>
          ) : status.status === "up_to_date" ? (
            <span
              className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                isSelected ? "bg-white/25 text-white" : "bg-[#e6f5ea] text-[#1e6a2a]"
              }`}
            >
              Installed
            </span>
          ) : null}
          <span
            aria-hidden="true"
            className={`text-[15px] leading-none font-bold ${
              isSelected ? "text-white" : "text-[#9ca5b4]"
            }`}
          >
            &rsaquo;
          </span>
        </div>
      </button>
    );
  };

  const renderDepictionPane = () => {
    if (!catalog || !activePackage) {
      return (
        <div className="flex h-full items-center justify-center p-6 text-center text-[13px] text-[#556173]">
          Select a package from the list to view its depiction and version history.
        </div>
      );
    }

    const { kind, item } = activePackage;
    const isExt = kind === "extension";
    const status = isExt
      ? getExtensionStatus(item, scan)
      : getBundleStatus(item, scan, kind);
    const compat = !isExt || isApiCompatible(item.api, catalog.firmware.api);
    const installedExt = isExt ? scan?.extensions.find((e) => e.id === item.id) ?? null : null;
    const installedBundle =
      !isExt && scan
        ? (kind === "game" ? scan.games : scan.apps).find((b) => b.id === item.id) ?? null
        : null;
    const installedVer = installedExt?.version ?? installedBundle?.version ?? null;
    const installedSha = installedExt?.sha256 ?? null;

    const versions = isExt ? getExtensionVersions(item) : getBundleVersions(item);
    const latestDate = versions[0]?.date ?? "";
    const pkgSize = isExt ? item.bytes : item.total_bytes;
    const sectionLabel = isExt
      ? catalog.categories.find((c) => c.id === item.type)?.label ?? item.type
      : kind === "game"
        ? "Games"
        : "Apps";

    const sourceField = item.source_url ? { source_url: item.source_url } : {};

    const installLatestAction: StoreAction =
      kind === "extension"
        ? { action: status.status === "update_available" ? "update_extension" : "install_extension", id: item.id, version: item.version, ...sourceField }
        : kind === "game"
          ? { action: status.status === "update_available" ? "update_game" : "install_game", id: item.id, version: item.version, ...sourceField }
          : { action: status.status === "update_available" ? "update_app" : "install_app", id: item.id, version: item.version, ...sourceField };

    const removeAction: StoreAction =
      kind === "extension"
        ? { action: "remove_extension", id: item.id }
        : kind === "game"
          ? { action: "remove_game", id: item.id }
          : { action: "remove_app", id: item.id };

    const makeVersionAction = (ver: string, actionKind: "install" | "update" | "downgrade" | "reinstall"): StoreAction => {
      if (kind === "extension") {
        return {
          action: actionKind === "update" ? "update_extension" : "install_extension",
          id: item.id,
          version: ver,
          ...sourceField,
        };
      }
      if (kind === "game") {
        return {
          action: actionKind === "update" ? "update_game" : "install_game",
          id: item.id,
          version: ver,
          ...sourceField,
        };
      }
      return {
        action: actionKind === "update" ? "update_app" : "install_app",
        id: item.id,
        version: ver,
        ...sourceField,
      };
    };

    return (
      <div className="space-y-4 p-4">
        <div className="store-group p-4">
          <div className="flex flex-wrap items-start justify-between gap-3">
            <div className="flex min-w-0 flex-1 items-center gap-3">
              <StoreIcon kindKey={isExt ? item.type : kind} iconUrl={item.icon} size="lg" />
              <div className="min-w-0 flex-1">
                <div className="flex flex-wrap items-center gap-2">
                  <h2 className="truncate text-[17px] font-bold text-[#18202c]">{item.name}</h2>
                  <span
                    className={`rounded px-2 py-0.5 text-[10px] font-semibold ${
                      item.source_repo
                        ? "bg-[#e7f0fb] text-[#22518a]"
                        : "bg-[#f4ebdc] text-[#704915]"
                    }`}
                  >
                    {item.source_repo ?? "Official"}
                  </span>
                  {isExt && (
                    <span
                      className={`rounded px-2 py-0.5 text-[10px] font-semibold ${
                        compat ? "bg-[#eef2f7] text-[#465266]" : "bg-[#fbe9e7] text-[#a3261d]"
                      }`}
                    >
                      API {item.api}
                    </span>
                  )}
                </div>
                <p className="mt-0.5 text-[12px] text-[#586578]">
                  Latest v{item.version}
                  {item.author ? ` · ${item.author}` : ""}
                  {` · ${sectionLabel} · ${formatBytes(pkgSize)}`}
                </p>
                {status.status === "up_to_date" ? (
                  <p className="mt-1 text-[11px] font-semibold text-[#1e6a2a]">
                    Installed on iPod: v{status.installed}
                  </p>
                ) : status.status === "update_available" ? (
                  <p className="mt-1 text-[11px] font-semibold text-[#8b4f06]">
                    Installed: v{status.installed} &rarr; Update available: v{status.latest}
                  </p>
                ) : (
                  <p className="mt-1 text-[11px] text-[#707c8f]">
                    {scan ? "Not installed on connected iPod" : "Connect an iPod in Disk Mode to install"}
                  </p>
                )}
              </div>
            </div>

            <div className="flex shrink-0 items-center gap-2">
              {!compat ? (
                <button type="button" disabled className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold">
                  Requires API {isExt ? item.api : ""}
                </button>
              ) : status.status === "update_available" ? (
                <>
                  <button
                    type="button"
                    disabled={busy || !scan}
                    onClick={() => void runActions([installLatestAction], `Updating ${item.name}`)}
                    className="store-btn-green px-3.5 py-1.5 text-[12px] font-bold"
                  >
                    Update
                  </button>
                  <button
                    type="button"
                    disabled={busy || !scan}
                    onClick={() => void runActions([removeAction], `Removing ${item.name}`)}
                    className="store-btn-red px-3 py-1.5 text-[12px] font-semibold"
                  >
                    Remove
                  </button>
                </>
              ) : status.status === "up_to_date" ? (
                <button
                  type="button"
                  disabled={busy || !scan}
                  onClick={() => void runActions([removeAction], `Removing ${item.name}`)}
                  className="store-btn-red px-3.5 py-1.5 text-[12px] font-bold"
                >
                  Remove
                </button>
              ) : (
                <button
                  type="button"
                  disabled={busy || !scan}
                  onClick={() => void runActions([installLatestAction], `Installing ${item.name}`)}
                  className="store-btn-blue px-4 py-1.5 text-[12px] font-bold"
                >
                  Install
                </button>
              )}
            </div>
          </div>

          {isExt && item.requires_custom_core && (
            <div className="mt-3 rounded-md border border-[#d7c096] bg-[#fcf6e8] px-3 py-1.5 text-[11px] text-[#6d4915]">
              Requires RevisionOS <code className="font-mono font-semibold">revision.bin</code> core firmware hooks.
            </div>
          )}
        </div>

        <section>
          <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">Description</h3>
          <div className="store-group divide-y divide-[#e4e8ee] text-[12px] leading-5 text-[#252e3b]">
            <p className="p-3.5">{item.description}</p>
            {item.note && (
              <p className="bg-[#f8f9fb] px-3.5 py-2.5 text-[11px] text-[#556173]">
                <span className="font-semibold text-[#2d3746]">Attribution:</span> {item.note}
              </p>
            )}
          </div>
        </section>

        <section>
          <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
            Latest changes (v{item.version})
          </h3>
          <div className="store-group p-3.5 text-[12px] leading-5 text-[#252e3b]">
            <p>{item.changelog}</p>
            {latestDate && (
              <p className="mt-1 text-[11px] text-[#6c7789]">Released {latestDate}</p>
            )}
          </div>
        </section>

        <section>
          <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
            Version history ({versions.length})
          </h3>
          <div className="store-group divide-y divide-[#e4e8ee]">
            {versions.map((ver, idx) => {
              const verApi = "api" in ver ? ver.api : null;
              const verBytes = "bytes" in ver ? ver.bytes : ver.total_bytes;
              const verSha = "sha256" in ver ? ver.sha256 : null;
              const verCompat = !verApi || isApiCompatible(verApi, catalog.firmware.api);
              const actionKind = classifyVersionAction(
                installedVer,
                installedSha,
                ver.version,
                verSha,
              );

              return (
                <div
                  key={ver.version}
                  className="flex flex-wrap items-center justify-between gap-3 px-3.5 py-2.5"
                >
                  <div className="min-w-0 flex-1">
                    <div className="flex flex-wrap items-center gap-1.5 text-[12px]">
                      <span className="font-bold text-[#1b2330]">v{ver.version}</span>
                      {idx === 0 && (
                        <span className="rounded bg-[#e7f0fb] px-1.5 py-0.5 text-[10px] font-semibold text-[#1f5596]">
                          Latest
                        </span>
                      )}
                      {ver.date && (
                        <span className="text-[11px] text-[#6a7587]">{ver.date}</span>
                      )}
                      {verApi && (
                        <span className="text-[11px] text-[#6a7587]">· API {verApi}</span>
                      )}
                      <span className="text-[11px] text-[#6a7587]">· {formatBytes(verBytes)}</span>
                    </div>
                    {ver.changelog && (
                      <p className="mt-0.5 text-[11px] leading-4 text-[#4c586b]">{ver.changelog}</p>
                    )}
                  </div>

                  <div className="flex shrink-0 items-center gap-2">
                    {!verCompat ? (
                      <span className="rounded bg-[#fbe9e7] px-2 py-0.5 text-[10px] font-semibold text-[#a3261d]">
                        API mismatch
                      </span>
                    ) : actionKind === "installed" ? (
                      <>
                        <span className="rounded bg-[#e6f5ea] px-2 py-0.5 text-[10px] font-semibold text-[#1e6a2a]">
                          Installed
                        </span>
                        <button
                          type="button"
                          disabled={busy || !scan}
                          onClick={() =>
                            void runActions(
                              [makeVersionAction(ver.version, "reinstall")],
                              `Reinstalling ${item.name} v${ver.version}`,
                            )
                          }
                          className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                        >
                          Reinstall
                        </button>
                      </>
                    ) : actionKind === "reinstall" ? (
                      <button
                        type="button"
                        disabled={busy || !scan}
                        onClick={() =>
                          void runActions(
                            [makeVersionAction(ver.version, "reinstall")],
                            `Reinstalling ${item.name} v${ver.version}`,
                          )
                        }
                        className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
                      >
                        Reinstall (hash changed)
                      </button>
                    ) : actionKind === "update" ? (
                      <button
                        type="button"
                        disabled={busy || !scan}
                        onClick={() =>
                          void runActions(
                            [makeVersionAction(ver.version, "update")],
                            `Updating ${item.name} to v${ver.version}`,
                          )
                        }
                        className="store-btn-green px-3 py-1 text-[11px] font-bold"
                      >
                        Update to v{ver.version}
                      </button>
                    ) : actionKind === "downgrade" ? (
                      <button
                        type="button"
                        disabled={busy || !scan}
                        onClick={() =>
                          void runActions(
                            [makeVersionAction(ver.version, "downgrade")],
                            `Downgrading ${item.name} to v${ver.version}`,
                          )
                        }
                        className="store-btn-silver px-3 py-1 text-[11px] font-semibold"
                      >
                        Downgrade
                      </button>
                    ) : (
                      <button
                        type="button"
                        disabled={busy || !scan}
                        onClick={() =>
                          void runActions(
                            [makeVersionAction(ver.version, "install")],
                            `Installing ${item.name} v${ver.version}`,
                          )
                        }
                        className="store-btn-blue px-3 py-1 text-[11px] font-semibold"
                      >
                        Install v{ver.version}
                      </button>
                    )}
                  </div>
                </div>
              );
            })}
          </div>
        </section>

        <section>
          <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">Package details</h3>
          <div className="store-group divide-y divide-[#e4e8ee] text-[12px]">
            <div className="flex justify-between gap-4 px-3.5 py-2">
              <span className="font-semibold text-[#475366]">Identifier</span>
              <span className="font-mono text-[11px] text-[#1d2430]">{item.id}</span>
            </div>
            <div className="flex justify-between gap-4 px-3.5 py-2">
              <span className="font-semibold text-[#475366]">Section</span>
              <span className="text-[#1d2430]">{sectionLabel}</span>
            </div>
            <div className="flex justify-between gap-4 px-3.5 py-2">
              <span className="font-semibold text-[#475366]">Source</span>
              <span className="text-[#1d2430]">{item.source_repo ?? catalog.repo}</span>
            </div>
            <div className="flex justify-between gap-4 px-3.5 py-2">
              <span className="font-semibold text-[#475366]">iPod path</span>
              <span className="font-mono text-[11px] text-[#1d2430]">
                {isExt
                  ? `/Revision/Extensions/${item.id}.rvx`
                  : `/Revision/${kind === "game" ? "Games" : "Apps"}/${item.folder}/`}
              </span>
            </div>
            {isExt && (
              <div className="flex justify-between gap-4 px-3.5 py-2">
                <span className="font-semibold text-[#475366]">SHA-256</span>
                <span className="font-mono text-[11px] text-[#1d2430]" title={item.sha256}>
                  {item.sha256.slice(0, 16)}...
                </span>
              </div>
            )}
          </div>
        </section>
      </div>
    );
  };

  const renderSourcesTab = () => {
    if (!catalog) return null;
    return (
      <div className="grid h-full min-h-0 lg:grid-cols-[minmax(330px,42%)_1fr]">
        <div className="flex min-h-0 flex-col border-b border-[#8e99aa] lg:border-r lg:border-b-0">
          <div className="border-b border-[#b3bcc9] bg-[#dce2eb] p-3">
            <h2 className="store-section-header mb-1.5 text-[12px] font-bold">Add source</h2>
            <div className="flex gap-2">
              <input
                type="text"
                value={repoInput}
                onChange={(e) => setRepoInput(e.target.value)}
                onKeyDown={(e) => {
                  if (e.key === "Enter") {
                    e.preventDefault();
                    void handleAddRepo();
                  }
                }}
                placeholder="owner/repo or https://github.com/..."
                aria-label="Custom repository URL"
                className="min-w-0 flex-1 rounded-md border border-[#8e98a6] bg-white px-2.5 py-1.5 text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
              />
              <button
                type="button"
                disabled={busy || loading || !repoInput.trim()}
                onClick={() => void handleAddRepo()}
                className="store-btn-blue shrink-0 px-3.5 py-1.5 text-[12px] font-bold"
              >
                Add
              </button>
            </div>
            <p className="mt-1.5 text-[11px] leading-4 text-[#526074]">
              Enter <code className="font-mono text-[#1d2430]">owner/repo</code>,{" "}
              <code className="font-mono text-[#1d2430]">owner/repo@branch</code>, a GitHub repo link, or an HTTPS{" "}
              <code className="font-mono text-[#1d2430]">catalog.json</code> URL.
            </p>
          </div>

          <div className="min-h-0 flex-1 space-y-2 overflow-y-auto p-3">
            <h2 className="store-section-header px-1 text-[12px] font-bold">
              Installed sources ({sources.length})
            </h2>
            <div className="store-group divide-y divide-[#e2e6ec]">
              {sources.map((src, idx) => {
                const isSelected = selectedSource?.url === src.url;
                const isOfficial = src.official ?? idx === 0;
                const displayName = src.name || src.repo;
                const totalPackages =
                  (src.total_extensions ?? src.added_extensions) +
                  (src.total_games ?? src.added_games) +
                  (src.total_apps ?? src.added_apps);
                return (
                  <div
                    key={src.url}
                    role="button"
                    tabIndex={0}
                    onClick={() => setSelectedSourceUrl(src.url)}
                    onKeyDown={(e) => {
                      if (e.key === "Enter" || e.key === " ") {
                        e.preventDefault();
                        setSelectedSourceUrl(src.url);
                      }
                    }}
                    className={`flex cursor-pointer items-center gap-2.5 px-3 py-2.5 transition-colors ${
                      isSelected ? "store-row-selected" : "bg-white hover:bg-[#f5f7fb]"
                    }`}
                  >
                    <StoreIcon
                      kindKey={!src.ok ? "game" : isOfficial ? "customization" : "connectivity"}
                      iconUrl={src.icon}
                    />
                    <div className="min-w-0 flex-1">
                      <div className="flex flex-wrap items-center gap-1.5">
                        <span
                          className={`truncate text-[13px] font-bold ${
                            isSelected ? "text-white" : "text-[#1d2430]"
                          }`}
                        >
                          {displayName}
                        </span>
                        {isOfficial ? (
                          <span
                            className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                              isSelected ? "bg-white/25 text-white" : "bg-[#f4ebdc] text-[#704915]"
                            }`}
                          >
                            Bundled
                          </span>
                        ) : !src.ok ? (
                          <span
                            className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                              isSelected ? "bg-white/25 text-white" : "bg-[#fbe9e7] text-[#a3261d]"
                            }`}
                          >
                            Failed
                          </span>
                        ) : null}
                      </div>
                      <p
                        className={`truncate text-[11px] ${
                          isSelected ? "text-white/85" : "text-[#5f6b7d]"
                        }`}
                      >
                        {src.ok
                          ? `${src.repo} · ${totalPackages} package(s)`
                          : src.error || src.url}
                      </p>
                    </div>
                    {!isOfficial && (
                      <button
                        type="button"
                        disabled={busy || loading}
                        onClick={(e) => {
                          e.stopPropagation();
                          setPendingRemoveSource(src);
                        }}
                        className="store-btn-red shrink-0 px-2 py-1 text-[10px] font-bold"
                      >
                        Remove
                      </button>
                    )}
                  </div>
                );
              })}
            </div>
          </div>
        </div>

        <div className="min-h-0 overflow-y-auto p-4">
          {selectedSource ? (
            <div className="space-y-4">
              <div className="store-group p-4">
                <div className="flex flex-wrap items-start justify-between gap-3">
                  <div className="flex min-w-0 flex-1 items-center gap-3">
                    <StoreIcon
                      kindKey={
                        !selectedSource.ok
                          ? "game"
                          : (selectedSource.official ?? false)
                            ? "customization"
                            : "connectivity"
                      }
                      iconUrl={selectedSource.icon}
                      size="lg"
                    />
                    <div className="min-w-0 flex-1">
                      <div className="flex flex-wrap items-center gap-2">
                        <h2 className="truncate text-[17px] font-bold text-[#18202c]">
                          {selectedSource.name || selectedSource.repo}
                        </h2>
                        <span
                          className={`rounded px-2 py-0.5 text-[10px] font-semibold ${
                            selectedSource.official
                              ? "bg-[#f4ebdc] text-[#704915]"
                              : selectedSource.ok
                                ? "bg-[#e7f0fb] text-[#22518a]"
                                : "bg-[#fbe9e7] text-[#a3261d]"
                          }`}
                        >
                          {selectedSource.official
                            ? "Bundled official"
                            : selectedSource.ok
                              ? "Custom source"
                              : "Sync failed"}
                        </span>
                      </div>
                      <p className="mt-0.5 text-[12px] text-[#586578]">
                        {selectedSource.repo}
                        {selectedSource.maintainer ? ` · Maintainer: ${selectedSource.maintainer}` : ""}
                      </p>
                    </div>
                  </div>
                  <div className="flex flex-wrap gap-2">
                    {selectedSource.ok && (
                      <button
                        type="button"
                        onClick={() => {
                          setSourceFilter(selectedSource.repo);
                          setSection("all");
                          setSelectedPackageKey(null);
                          setTab("sections");
                        }}
                        className="store-btn-blue px-3.5 py-1.5 text-[12px] font-bold"
                      >
                        Browse packages
                      </button>
                    )}
                    {selectedSource.website && (
                      <button
                        type="button"
                        onClick={() => openWebsite(selectedSource.website!)}
                        className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                      >
                        Open repository
                      </button>
                    )}
                  </div>
                </div>
                {selectedSource.description && (
                  <p className="mt-3 text-[12px] leading-5 text-[#2c3645]">
                    {selectedSource.description}
                  </p>
                )}
                {selectedSource.error && (
                  <p className="mt-3 rounded-md border border-[#d68c87] bg-[#fdf0ef] px-3 py-2 text-[12px] text-[#9b1c16]">
                    {selectedSource.error}
                  </p>
                )}
              </div>

              <section>
                <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">Source status</h3>
                <div className="store-group divide-y divide-[#e4e8ee] text-[12px]">
                  <div className="flex justify-between gap-4 px-3.5 py-2">
                    <span className="font-semibold text-[#475366]">Catalog URL</span>
                    <span className="truncate font-mono text-[11px] text-[#1d2430]">
                      {selectedSource.url}
                    </span>
                  </div>
                  <div className="flex justify-between gap-4 px-3.5 py-2">
                    <span className="font-semibold text-[#475366]">Packages indexed</span>
                    <span className="text-[#1d2430]">
                      {selectedSource.total_extensions ?? selectedSource.added_extensions} extensions,{" "}
                      {selectedSource.total_games ?? selectedSource.added_games} games,{" "}
                      {selectedSource.total_apps ?? selectedSource.added_apps} apps
                    </span>
                  </div>
                  {((selectedSource.skipped_duplicates ?? 0) > 0 ||
                    (selectedSource.skipped_incompatible ?? 0) > 0) && (
                    <div className="flex justify-between gap-4 px-3.5 py-2">
                      <span className="font-semibold text-[#475366]">Hidden in All sources</span>
                      <span className="text-[#6a7587]">
                        {selectedSource.skipped_duplicates ?? 0} official override(s),{" "}
                        {selectedSource.skipped_incompatible ?? 0} incompatible API
                      </span>
                    </div>
                  )}
                </div>
              </section>

              <section>
                <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                  Host your own package repository
                </h3>
                <div className="store-group space-y-2 p-3.5 text-[12px] leading-5 text-[#2c3645]">
                  <p>
                    Publish any public GitHub repository containing <code className="font-mono">repo.toml</code>,{" "}
                    <code className="font-mono">catalog.json</code>, <code className="font-mono">Extensions/</code>,{" "}
                    <code className="font-mono">Games/</code>, <code className="font-mono">Apps/</code>, and{" "}
                    <code className="font-mono">Archive/</code> for previous versions.
                  </p>
                  <p className="text-[11px] text-[#586578]">
                    Scaffold a ready-to-push repo with{" "}
                    <code className="font-mono text-[#1d2430]">python3 tools/revision/init_package_repo.py</code>. All
                    downloads require HTTPS and verified SHA-256 checksums, and official defaults remain prioritized in All sources.
                  </p>
                </div>
              </section>
            </div>
          ) : null}
        </div>
      </div>
    );
  };

  return (
    <InstallerScreen.Root
      aria-labelledby="store-title"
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
            <StoreIcon kindKey="store" iconUrl={catalog?.repo_icon} />
            <div className="min-w-0">
              <div className="flex flex-wrap items-center gap-2">
                <h1
                  id="store-title"
                  ref={headingRef}
                  tabIndex={-1}
                  className="store-nav-title text-[16px] font-bold tracking-tight outline-none"
                >
                  RevisionOS Store
                </h1>
                <span className="rounded bg-black/25 px-2 py-0.5 text-[11px] font-medium text-white/95">
                  {scan ? `${selectedRoot} · ${layoutMeta?.title ?? "iPod"}` : "No iPod in Disk Mode"}
                </span>
              </div>
            </div>
          </div>

          <div className="flex flex-wrap items-center gap-1.5">
            {drives.length > 1 && (
              <select
                aria-label="Select connected iPod drive"
                value={selectedRoot}
                onChange={(event) => void refreshAll(event.target.value)}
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
            {scan && (
              <button
                type="button"
                disabled={busy || loading || ejecting || !canRebuildWithoutDfu}
                title={
                  fwCache.has_decrypted_osos
                    ? "Rebuild and update revision.bin on your iPod without DFU"
                    : canRebuildWithoutDfu
                      ? "Recover Apple 2.0.5 base from your iPod's existing firmware and rebuild without DFU"
                      : "Import a decrypted osos.bin or revision.bin, or run DFU install once first"
                }
                onClick={() => void upgradeFirmware()}
                className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
              >
                {canRebuildWithoutDfu ? "Update revision.bin" : "Update revision.bin (no cache)"}
              </button>
            )}
            {!fwCache.has_decrypted_osos && (
              <button
                type="button"
                disabled={busy || loading || ejecting}
                title="Import a local decrypted Apple 2.0.5 osos.bin or existing revision.bin to rebuild firmware without DFU"
                onClick={() => void handleImportOsos()}
                className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
              >
                Import osos.bin...
              </button>
            )}
            {logLines.length > 0 && !busy && (
              <button
                type="button"
                onClick={() => setShowConsole(true)}
                className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
              >
                Log
              </button>
            )}
            <button
              type="button"
              disabled={busy || loading || ejecting}
              onClick={() => void refreshAll()}
              className="store-nav-btn px-2.5 py-1 text-[11px] font-semibold"
            >
              Refresh
            </button>
          </div>
        </header>

        <div className="store-pinstripe relative min-h-0 flex-1 overflow-hidden">
          {((scan?.migration_recommended && !migrationDismissed) || statusMessage || error) && (
            <div className="pointer-events-none absolute top-2.5 right-3 left-3 z-20 flex flex-col items-end gap-1.5 text-[12px]">
              {scan?.migration_recommended && !migrationDismissed && (
                <div className="pointer-events-auto flex w-full max-w-2xl items-center justify-between gap-2 rounded-md border border-[#caa45e] bg-[#fdf5e4] px-3 py-1.5 text-[#5b3d0d] shadow-md">
                  <span className="min-w-0 flex-1">
                    Older root firmware or unmigrated homebrew files were detected on this drive.
                  </span>
                  <button
                    type="button"
                    onClick={onOpenMigrate}
                    className="store-btn-silver shrink-0 px-2.5 py-0.5 text-[11px] font-semibold"
                  >
                    Open Migrate
                  </button>
                  <button
                    type="button"
                    aria-label="Dismiss migration notice"
                    onClick={() => setMigrationDismissed(true)}
                    className="shrink-0 cursor-pointer px-1 text-[14px] leading-none font-bold opacity-70 hover:opacity-100"
                  >
                    &times;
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
                    aria-label="Dismiss status message"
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

          {loading && !catalog ? (
            <div className="flex h-full items-center justify-center p-8 text-[13px] font-semibold text-[#455164]">
              Reloading sources and catalog data...
            </div>
          ) : !catalog ? (
            <div className="flex h-full flex-col items-center justify-center gap-3 p-8 text-center">
              <p className="text-[13px] text-[#455164]">Could not load the package catalog.</p>
              <button
                type="button"
                onClick={() => void refreshAll()}
                className="store-btn-blue px-4 py-1.5 text-[12px] font-bold"
              >
                Retry reload
              </button>
            </div>
          ) : tab === "sources" ? (
            renderSourcesTab()
          ) : (
            <div className="grid h-full min-h-0 lg:grid-cols-[minmax(330px,42%)_1fr]">
              <div className="flex min-h-0 flex-col border-b border-[#8e99aa] lg:border-r lg:border-b-0">
                {tab === "search" && (
                  <div className="store-searchbar flex items-center gap-2 p-2.5">
                    <input
                      type="search"
                      value={query}
                      onChange={(e) => setQuery(e.target.value)}
                      placeholder="Search extensions, games, apps, or authors..."
                      aria-label="Search store packages"
                      className="min-w-0 flex-1 rounded-full border border-[#8e98a6] bg-white px-3.5 py-1 text-[12px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                    />
                    {sources.length > 1 && (
                      <select
                        aria-label="Filter search by source"
                        value={sourceFilter}
                        onChange={(e) => {
                          setSourceFilter(e.target.value);
                          setSelectedPackageKey(null);
                        }}
                        className="rounded-md border border-[#8e98a6] bg-white px-2 py-1 text-[11px] text-[#1d2430]"
                      >
                        <option value="">All sources</option>
                        {sources.map((s) => (
                          <option key={s.url} value={s.repo}>
                            {s.name || s.repo}
                          </option>
                        ))}
                      </select>
                    )}
                  </div>
                )}

                {tab === "sections" && (
                  <div className="space-y-2 border-b border-[#aeb7c4] bg-[#dce2eb] p-2.5">
                    <div className="flex flex-wrap gap-1">
                      {SECTION_CHIPS.map((c) => {
                        const active = section === c.id;
                        return (
                          <button
                            key={c.id}
                            type="button"
                            onClick={() => setSection(c.id)}
                            className={`cursor-pointer rounded-md px-2.5 py-0.5 text-[11px] font-semibold transition ${
                              active
                                ? "store-btn-blue"
                                : "border border-[#a8b2c0] bg-white/85 text-[#384355] hover:bg-white"
                            }`}
                          >
                            {c.label}
                          </button>
                        );
                      })}
                    </div>
                    <div className="flex flex-wrap items-center justify-between gap-2">
                      <select
                        aria-label="Filter by install status"
                        value={statusFilter}
                        onChange={(e) =>
                          setStatusFilter(e.target.value as "all" | "installed" | "available")
                        }
                        className="rounded-md border border-[#96a0ae] bg-white px-2 py-1 text-[11px] text-[#1d2430]"
                      >
                        <option value="all">All statuses</option>
                        <option value="installed">Installed only</option>
                        <option value="available">Not installed</option>
                      </select>
                      {sources.length > 1 && (
                        <select
                          aria-label="Filter by repository source"
                          value={sourceFilter}
                          onChange={(e) => {
                            setSourceFilter(e.target.value);
                            setSelectedPackageKey(null);
                          }}
                          className="min-w-0 flex-1 rounded-md border border-[#96a0ae] bg-white px-2 py-1 text-[11px] text-[#1d2430]"
                        >
                          <option value="">All sources ({sources.length})</option>
                          {sources.map((s) => (
                            <option key={s.url} value={s.repo}>
                              {s.name || s.repo}
                            </option>
                          ))}
                        </select>
                      )}
                    </div>
                  </div>
                )}

                <div className="min-h-0 flex-1 space-y-3 overflow-y-auto p-3">
                  {tab === "changes" ? (
                    <>
                      <section>
                        <div className="mb-1.5 flex items-center justify-between px-1">
                          <h2 className="store-section-header text-[12px] font-bold">
                            Pending updates ({updates.length})
                          </h2>
                          {scan && updates.length > 0 && (
                            <button
                              type="button"
                              disabled={busy}
                              onClick={() =>
                                void runActions(
                                  buildUpdateAllActions(catalog, scan),
                                  `Upgrading ${updates.length} package(s)`,
                                )
                              }
                              className="store-btn-green px-2.5 py-0.5 text-[11px] font-bold"
                            >
                              Upgrade all ({updates.length})
                            </button>
                          )}
                        </div>
                        {scan && updates.length > 0 ? (
                          <div className="store-group">
                            {updates.map((u, idx) => {
                              const found = findPackageByKey(catalog, `${u.kind}:${u.id}`);
                              if (found) {
                                return renderPackageRow(found, idx === updates.length - 1);
                              }
                              return null;
                            })}
                          </div>
                        ) : (
                          <div className="store-group p-3 text-[12px] text-[#556173]">
                            {scan
                              ? "All installed packages match the latest catalog."
                              : "Connect an iPod in Disk Mode to check for updates."}
                          </div>
                        )}
                      </section>

                      <section>
                        <h2 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
                          Recent changes
                        </h2>
                        <div className="store-group divide-y divide-[#e2e6ec]">
                          {catalog.whats_new.map((entry) => {
                            const matchingExt = catalog.extensions.find((e) => e.id === entry.id);
                            const rowKey = matchingExt ? pkgKey({ kind: "extension", item: matchingExt }) : null;
                            const isSelected = rowKey !== null && activePackage && pkgKey(activePackage) === rowKey;
                            return (
                              <button
                                key={entry.id}
                                type="button"
                                disabled={!rowKey}
                                onClick={() => rowKey && setSelectedPackageKey(rowKey)}
                                className={`flex w-full items-start justify-between gap-2 px-3 py-2.5 text-left ${
                                  rowKey ? "cursor-pointer" : "cursor-default"
                                } ${
                                  isSelected
                                    ? "store-row-selected"
                                    : rowKey
                                      ? "bg-white hover:bg-[#f5f7fb]"
                                      : "bg-white"
                                }`}
                              >
                                <div className="min-w-0 flex-1">
                                  <div className="flex items-center justify-between gap-2">
                                    <span
                                      className={`text-[12px] font-bold ${
                                        isSelected ? "text-white" : "text-[#1d2430]"
                                      }`}
                                    >
                                      {entry.title}
                                    </span>
                                    <span
                                      className={`shrink-0 text-[10px] ${
                                        isSelected ? "text-white/80" : "text-[#6c7789]"
                                      }`}
                                    >
                                      v{entry.version}
                                    </span>
                                  </div>
                                  <p
                                    className={`mt-0.5 text-[11px] leading-4 ${
                                      isSelected ? "text-white/90" : "text-[#586578]"
                                    }`}
                                  >
                                    {entry.summary}
                                  </p>
                                </div>
                              </button>
                            );
                          })}
                        </div>
                      </section>
                    </>
                  ) : (
                    <>
                      {tab === "installed" && !scan && (
                        <div className="store-group p-3.5 text-[12px] leading-5 text-[#526074]">
                          No iPod detected. Connect your iPod in Disk Mode or click{" "}
                          <strong className="text-[#1d2430]">Choose folder...</strong> to inspect installed
                          extensions, games, and apps.
                        </div>
                      )}
                      {tab === "installed" && scan && scan.apple_games_count > 0 && (
                        <div className="store-group px-3 py-2 text-[11px] text-[#526074]">
                          {scan.apple_games_count} Apple Click Wheel game(s) in{" "}
                          <code className="font-mono text-[#1d2430]">/iPod_Control/Games_RO/</code> stay untouched.
                        </div>
                      )}
                      {visiblePackages.length === 0 ? (
                        <div className="store-group p-5 text-center text-[12px] text-[#586578]">
                          {tab === "installed"
                            ? "No catalog packages are installed on this iPod yet."
                            : "No packages match your current filter."}
                        </div>
                      ) : (
                        <div className="store-group">
                          {visiblePackages.map((ref, idx) =>
                            renderPackageRow(ref, idx === visiblePackages.length - 1),
                          )}
                        </div>
                      )}
                    </>
                  )}
                </div>
              </div>

              <div className="min-h-0 overflow-y-auto">{renderDepictionPane()}</div>
            </div>
          )}
        </div>

        {(busy || showConsole) && (
          <div
            role="dialog"
            aria-modal="true"
            aria-label="Store operation log"
            className="absolute inset-0 z-30 flex items-center justify-center bg-black/45 p-6"
          >
            <div className="store-terminal w-full max-w-xl space-y-2.5 rounded-xl border border-[#454d59] px-4 py-3 text-[11px] shadow-2xl">
              <div className="flex flex-wrap items-center justify-between gap-2">
                <span className="flex items-center gap-2 font-semibold text-[#e6edf7]">
                  {busy && (
                    <span
                      aria-hidden="true"
                      className="inline-block h-2 w-2 animate-pulse rounded-full bg-[#4c96ff]"
                    />
                  )}
                  <span>{progress ? progress.detail : "Console log"}</span>
                </span>
                <div className="flex items-center gap-2">
                  {progress && <span className="tabular-nums text-[#9eb0c7]">{pct}%</span>}
                  {busy ? (
                    <button
                      type="button"
                      onClick={() => void cancelStoreTask()}
                      className="store-btn-red px-2.5 py-0.5 text-[11px] font-bold"
                    >
                      Cancel
                    </button>
                  ) : (
                    <button
                      type="button"
                      onClick={() => setShowConsole(false)}
                      className="store-nav-btn px-2.5 py-0.5 text-[11px] font-semibold"
                    >
                      Close
                    </button>
                  )}
                </div>
              </div>
              {progress && (
                <div className="h-1.5 overflow-hidden rounded-full bg-[#2a303b]">
                  <div
                    className={`h-full transition-all duration-200 ${
                      busy ? "animate-pulse bg-[#5ca2ff]" : "bg-[#4c96ff]"
                    }`}
                    style={{ width: `${Math.max(busy ? 8 : 0, pct)}%` }}
                  />
                </div>
              )}
              <pre ref={consolePreRef} className="max-h-64 overflow-y-auto leading-4 text-[#a9d0ff]">
                {logLines.join("\n")}
              </pre>
            </div>
          </div>
        )}

        {pendingRemoveSource && (
          <div
            role="dialog"
            aria-modal="true"
            aria-labelledby="remove-source-title"
            className="absolute inset-0 z-30 flex items-center justify-center bg-black/45 p-6"
          >
            <div className="store-group w-full max-w-md space-y-3 p-4 shadow-2xl">
              <h2 id="remove-source-title" className="text-[15px] font-bold text-[#18202c]">
                Remove repository?
              </h2>
              <p className="text-[12px] leading-5 text-[#455164]">
                Remove <strong className="text-[#18202c]">{pendingRemoveSource.name || pendingRemoveSource.repo}</strong>{" "}
                from your saved Store sources? Packages already installed on your iPod stay untouched.
              </p>
              <p className="truncate rounded bg-[#f1f4f8] px-2.5 py-1.5 font-mono text-[11px] text-[#526074]">
                {pendingRemoveSource.url}
              </p>
              <div className="flex justify-end gap-2 pt-1">
                <button
                  type="button"
                  onClick={() => setPendingRemoveSource(null)}
                  className="store-btn-silver px-3 py-1.5 text-[12px] font-semibold"
                >
                  Cancel
                </button>
                <button
                  type="button"
                  onClick={() => void handleRemoveRepo(pendingRemoveSource)}
                  className="store-btn-red px-3.5 py-1.5 text-[12px] font-bold"
                >
                  Remove
                </button>
              </div>
            </div>
          </div>
        )}

        <nav
          aria-label="Store sections"
          className="store-tabbar grid shrink-0 grid-cols-5 gap-1 px-2 py-1.5"
        >
          {(
            [
              { id: "changes", label: "Changes" },
              { id: "sources", label: "Sources" },
              { id: "sections", label: "Sections" },
              { id: "installed", label: "Installed" },
              { id: "search", label: "Search" },
            ] as const
          ).map((item) => {
            const active = tab === item.id;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setTab(item.id)}
                className={`relative flex cursor-pointer flex-col items-center justify-center gap-0.5 py-1 transition ${
                  active ? "store-tab-active" : "hover:bg-white/5"
                }`}
              >
                <div className="relative">
                  <TabIcon id={item.id} active={active} />
                  {item.id === "changes" && updates.length > 0 && (
                    <span className="store-badge absolute -top-1.5 -right-3 flex min-w-4 items-center justify-center rounded-full px-1 text-[9px] leading-3.5 font-bold text-white">
                      {updates.length}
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
};
