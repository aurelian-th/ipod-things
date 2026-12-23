import { AnimatePresence, motion, useReducedMotion } from "framer-motion";
import React from "react";
import { ContentSelectionScreen } from "./components/ContentSelectionScreen";
import { DeviceChecksScreen } from "./components/DeviceChecksScreen";
import { DfuScreen } from "./components/DfuScreen";
import { DisclaimerScreen } from "./components/DisclaimerScreen";
import { FirmwareScreen } from "./components/FirmwareScreen";
import { GamesScreen } from "./components/GamesScreen";
import { FirmwareUpdateModal } from "./components/FirmwareUpdateModal";
import { InstallationScreen } from "./components/InstallationScreen";
import { InstallerUpdates } from "./components/InstallerUpdates";
import { MainScreen } from "./components/MainScreen";
import { MigrateScreen } from "./components/MigrateScreen";
import { MusicSyncScreen } from "./components/MusicSyncScreen";
import { StoreScreen } from "./components/StoreScreen";
import { SuccessScreen } from "./components/SuccessScreen";
import { ThemesScreen } from "./components/ThemesScreen";
import { UninstallScreen } from "./components/UninstallScreen";
import { UsbPermissionsScreen } from "./components/UsbPermissionsScreen";
import { DebugLog } from "./components/ui/DebugLog";
import { backendAvailable, openExternalUrl } from "./lib/backend";
import { startDeviceChecks } from "./lib/deviceChecks";
import { type FirmwareInfo, startInstallation } from "./lib/installation";
import type { PackageInfo } from "./lib/package";
import { appendSessionLog, getSessionLog, subscribeToSessionLog } from "./lib/sessionLog";
import {
  detectIpodDrives,
  fetchRevisionCatalog,
  getCachedFirmwareStatus,
  scanIpodDrive,
} from "./lib/store";
import {
  type CachedFirmwareStatus,
  type Catalog,
  type ContentSelection,
  type IpodScan,
  isFirmwareUpdateAvailable,
} from "./lib/storeLogic";
import { getUpdateState, subscribeToUpdates, updateIsBusy } from "./lib/updates";
import "./App.css";

export type Screen =
  | "main"
  | "disclaimer"
  | "firmware"
  | "content"
  | "permissions"
  | "dfu"
  | "checks"
  | "installation"
  | "success"
  | "migrate"
  | "store"
  | "games"
  | "homebrew"
  | "themes"
  | "music"
  | "uninstall";

interface AppProps {
  initial?: {
    screen: Screen;
    firmware: FirmwareInfo | null;
    packageDigest: string;
    localPackage?: PackageInfo;
  };
}

const App: React.FC<AppProps> = ({ initial }) => {
  const updater = React.useSyncExternalStore(subscribeToUpdates, getUpdateState);
  const [screen, setScreen] = React.useState<Screen>(initial?.screen ?? "main");
  const [firmware, setFirmware] = React.useState<FirmwareInfo | null>(initial?.firmware ?? null);
  const [localPackage, setLocalPackage] = React.useState<PackageInfo | null>(
    initial?.localPackage ?? null,
  );
  const [packageDigest, setPackageDigest] = React.useState(initial?.packageDigest ?? "");
  const [catalog, setCatalog] = React.useState<Catalog | null>(null);
  const [selection, setSelection] = React.useState<ContentSelection>({
    extensions: [],
    games: [],
    apps: [],
  });
  const logs = React.useSyncExternalStore(subscribeToSessionLog, getSessionLog);
  const reducedMotion = useReducedMotion();
  const scrollRef = React.useRef<HTMLElement>(null);
  const [autoFwScan, setAutoFwScan] = React.useState<IpodScan | null>(null);
  const [experimentalTaps, setExperimentalTaps] = React.useState(0);
  const [autoFwCache, setAutoFwCache] = React.useState<CachedFirmwareStatus>({
    has_ipsw: false,
    has_decrypted_osos: false,
  });
  const [autoFwModalOpen, setAutoFwModalOpen] = React.useState(false);
  const promptedDriveRef = React.useRef<string | null>(null);

  // Check connected iPod RevisionOS firmware version on launch (Main screen)
  React.useEffect(() => {
    if (screen !== "main" || !backendAvailable() || initial) return;
    let cancelled = false;
    (async () => {
      try {
        const drives = await detectIpodDrives();
        if (cancelled || drives.length === 0) return;
        const drive = drives[0];
        if (promptedDriveRef.current === drive.root) return;
        const [cat, scan, cache] = await Promise.all([
          catalog ? Promise.resolve(catalog) : fetchRevisionCatalog(),
          scanIpodDrive(drive.root),
          getCachedFirmwareStatus(),
        ]);
        if (cancelled) return;
        setCatalog(cat);
        setAutoFwScan(scan);
        setAutoFwCache(cache);
        if (
          scan.has_revola_bin &&
          isFirmwareUpdateAvailable(scan.installed_firmware_version, cat.firmware.version)
        ) {
          promptedDriveRef.current = drive.root;
          setAutoFwModalOpen(true);
        }
      } catch {
        // Non-blocking background check
      }
    })();
    return () => {
      cancelled = true;
    };
  }, [screen, catalog, initial]);

  const isWorkspaceScreen = ["store", "games", "homebrew", "music", "themes"].includes(screen);

  const beginInstall = () => {
    if (!firmware || !packageDigest) return;
    startInstallation(firmware, packageDigest, selection);
    setScreen("installation");
  };

  return (
    <main
      ref={scrollRef}
      className={`app-surface h-full overflow-x-hidden overscroll-none ${
        isWorkspaceScreen ? "overflow-hidden" : "overflow-y-auto"
      }`}
    >
      <div
        className={`flex flex-col items-center px-6 sm:px-10 ${
          isWorkspaceScreen
            ? "h-full overflow-hidden pt-14 pb-5"
            : screen === "dfu"
              ? "min-h-full pt-13 pb-10"
              : "min-h-full py-12"
        }`}
      >
        <AnimatePresence mode="wait" onExitComplete={() => scrollRef.current?.scrollTo({ top: 0 })}>
          <motion.div
            key={screen}
            className={`w-full shrink-0 ${
              isWorkspaceScreen
                ? "my-auto flex h-full min-h-0 max-w-6xl flex-col"
                : screen === "migrate" || screen === "content"
                  ? "my-auto max-w-4xl"
                  : screen === "main"
                    ? "my-auto max-w-176"
                    : "my-auto max-w-165"
            }`}
            initial={{ opacity: 0, y: reducedMotion || screen === "dfu" ? 0 : 10 }}
            animate={{ opacity: 1, y: 0 }}
            exit={{ opacity: 0, y: reducedMotion ? 0 : -8 }}
            transition={{ duration: 0.25 }}
          >
            {screen === "main" ? (
              <MainScreen
                updates={
                  <InstallerUpdates
                    onVersionTap={() => setExperimentalTaps((n) => (n >= 5 ? n : n + 1))}
                  />
                }
                showExperimental={experimentalTaps >= 5}
                installDisabled={updateIsBusy(updater.status)}
                onInstall={() => {
                  appendSessionLog("New RevisionOS setup started.");
                  setFirmware(null);
                  setLocalPackage(null);
                  setPackageDigest("");
                  setScreen("disclaimer");
                }}
                onMigrate={() => {
                  appendSessionLog("Opened Migrate from RepriseOS or RevolaOS.");
                  setScreen("migrate");
                }}
                onStore={() => {
                  appendSessionLog("Opened Store and updates.");
                  setScreen("store");
                }}
                onThemes={() => {
                  appendSessionLog("Opened Themes and Theme Maker.");
                  setScreen("themes");
                }}
                onMusicSync={() => {
                  appendSessionLog("Opened Music sync.");
                  setScreen("music");
                }}
                onGames={() => setScreen("games")}
                onUninstall={() => {
                  appendSessionLog("Opened Uninstall or restore.");
                  setScreen("uninstall");
                }}
              />
            ) : screen === "disclaimer" ? (
              <DisclaimerScreen
                onContinue={() => {
                  appendSessionLog("Installation disclaimer acknowledged.");
                  setScreen("firmware");
                }}
                onQuit={() => setScreen("main")}
              />
            ) : screen === "firmware" ? (
              <FirmwareScreen
                file={firmware}
                localPackage={localPackage}
                onSelectPackage={setLocalPackage}
                onSelect={(file) => {
                  setFirmware(file);
                  if (file) {
                    appendSessionLog(`Firmware validated: ${file.filename} (${file.version}).`);
                  }
                }}
                onContinue={(digest) => {
                  setPackageDigest(digest);
                  setScreen("content");
                }}
                onBack={() => setScreen("disclaimer")}
              />
            ) : screen === "content" ? (
              <ContentSelectionScreen
                catalog={catalog}
                onCatalogLoaded={setCatalog}
                selection={selection}
                onChange={setSelection}
                onContinue={() => {
                  appendSessionLog(
                    `Selected ${selection.extensions.length} extensions, ${selection.games.length} games, ${selection.apps.length} apps.`,
                  );
                  setScreen("permissions");
                }}
                onBack={() => setScreen("firmware")}
              />
            ) : screen === "permissions" ? (
              <UsbPermissionsScreen
                onContinue={() => {
                  appendSessionLog("Waiting for DFU connection.");
                  setScreen("dfu");
                }}
                onBack={() => setScreen("content")}
              />
            ) : screen === "dfu" ? (
              <DfuScreen
                onContinue={(device) => {
                  startDeviceChecks(device);
                  setScreen("checks");
                }}
              />
            ) : screen === "checks" ? (
              <DeviceChecksScreen
                onContinue={beginInstall}
                onBack={() => setScreen("dfu")}
                onChangeFirmware={() => {
                  setPackageDigest("");
                  setScreen("firmware");
                }}
              />
            ) : screen === "installation" ? (
              <InstallationScreen
                onComplete={() => setScreen("success")}
                onRecover={() => setScreen("dfu")}
              />
            ) : screen === "migrate" ? (
              <MigrateScreen
                onBack={() => setScreen("main")}
                onContinueToInstall={(imported, loadedCatalog) => {
                  if (loadedCatalog) setCatalog(loadedCatalog);
                  setSelection(imported);
                  setFirmware(null);
                  setLocalPackage(null);
                  setPackageDigest("");
                  appendSessionLog(
                    `Imported ${imported.extensions.length} extensions, ${imported.games.length} games, ${imported.apps.length} apps for DFU install.`,
                  );
                  setScreen("disclaimer");
                }}
              />
            ) : screen === "games" ? (
              <GamesScreen onBack={() => setScreen("main")} onHomebrew={() => setScreen("homebrew")} />
            ) : screen === "store" || screen === "homebrew" ? (
              <StoreScreen
                initialSection={screen === "homebrew" ? "games" : "all"}
                onBack={() => setScreen(screen === "homebrew" ? "games" : "main")}
                onOpenMigrate={() => setScreen("migrate")}
              />
            ) : screen === "themes" ? (
              <ThemesScreen onBack={() => setScreen("main")} />
            ) : screen === "music" ? (
              <MusicSyncScreen
                onBack={() => setScreen("main")}
                onOpenStore={() => setScreen("store")}
              />
            ) : screen === "uninstall" ? (
              <UninstallScreen onBack={() => setScreen("main")} />
            ) : (
              <SuccessScreen onDone={() => setScreen("main")} />
            )}
          </motion.div>
        </AnimatePresence>
      </div>
      {!isWorkspaceScreen && (
        <a
          href="https://github.com/aurelian-th/ipod-things"
          target="_blank"
          rel="noopener noreferrer"
          className="absolute bottom-4 left-4 rounded text-xs text-muted underline-offset-4 hover:text-ink hover:underline focus-visible:outline-2 focus-visible:outline-offset-4 focus-visible:outline-focus"
          onClick={(event) => {
            if (!backendAvailable()) return;
            event.preventDefault();
            void openExternalUrl(event.currentTarget.href).catch((error: unknown) => {
              appendSessionLog(`Could not open catalog repo: ${String(error)}`);
            });
          }}
        >
          aurelian-th/ipod-things
        </a>
      )}
      {autoFwScan && catalog && (
        <FirmwareUpdateModal
          open={autoFwModalOpen}
          scan={autoFwScan}
          catalog={catalog}
          fwCache={autoFwCache}
          onFwCacheChange={setAutoFwCache}
          onUpdated={async () => {
            try {
              const refreshed = await scanIpodDrive(autoFwScan.root);
              setAutoFwScan(refreshed);
            } catch {
              // ignore refresh error
            }
          }}
          onClose={() => setAutoFwModalOpen(false)}
        />
      )}
      <DebugLog entries={logs} />
      {import.meta.env.DEV && !initial && screen === "main" && !updateIsBusy(updater.status) && (
        <a
          href="?dev-panel"
          className="fixed right-3 bottom-3 rounded border border-black/20 bg-white px-3 py-2 text-xs text-black"
        >
          Dev panel
        </a>
      )}
    </main>
  );
};

export default App;
