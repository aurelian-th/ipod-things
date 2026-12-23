import React from "react";
import revisionosMark from "../assets/revisionos-mark.svg";
import { errorDetail } from "../lib/errors";
import { diskModeUpgradeFirmware, getCachedFirmwareStatus, importDecryptedOsos } from "../lib/store";
import {
  type CachedFirmwareStatus,
  type Catalog,
  type IpodScan,
  type ProgressEvent,
  isFirmwareUpdateAvailable,
} from "../lib/storeLogic";
import { Button } from "./ui/Button";
import { InstallationProgress } from "./ui/InstallationProgress";

interface FirmwareUpdateModalProps {
  open: boolean;
  scan: IpodScan;
  catalog: Catalog;
  fwCache: CachedFirmwareStatus;
  onFwCacheChange: (next: CachedFirmwareStatus) => void;
  onUpdated: () => Promise<void> | void;
  onClose: () => void;
}

export const FirmwareUpdateModal: React.FC<FirmwareUpdateModalProps> = ({
  open,
  scan,
  catalog,
  fwCache,
  onFwCacheChange,
  onUpdated,
  onClose,
}) => {
  const [busy, setBusy] = React.useState(false);
  const [progress, setProgress] = React.useState<ProgressEvent | null>(null);
  const [error, setError] = React.useState("");
  const [doneMessage, setDoneMessage] = React.useState("");

  React.useEffect(() => {
    if (open) {
      setError("");
      setDoneMessage("");
      setProgress(null);
    }
  }, [open]);

  React.useEffect(() => {
    if (!open || busy) return;
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key === "Escape") onClose();
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [open, busy, onClose]);

  if (!open) return null;

  const canRebuild = Boolean(
    fwCache.has_decrypted_osos || scan.has_revola_bin || scan.has_reprise_osos,
  );
  const installedVerLabel = scan.installed_firmware_version
    ? `v${scan.installed_firmware_version}`
    : "Unknown";
  const latestVer = catalog.firmware.version;
  const updateAvailable = isFirmwareUpdateAvailable(
    scan.installed_firmware_version,
    latestVer,
  );
  const pct =
    progress && progress.total > 0
      ? Math.min(100, Math.round((progress.completed / progress.total) * 100))
      : 0;

  const handleUpdate = async () => {
    setBusy(true);
    setError("");
    setDoneMessage("");
    setProgress({
      step: "start",
      detail: fwCache.has_decrypted_osos
        ? "Assembling RevisionOS core from cached Apple 2.0.5 firmware..."
        : "Recovering Apple 2.0.5 base from your iPod and assembling RevisionOS core...",
      completed: 0,
      total: 5,
    });
    try {
      await diskModeUpgradeFirmware(scan.root, (ev) => setProgress(ev));
      const nextCache = await getCachedFirmwareStatus();
      onFwCacheChange(nextCache);
      setProgress({
        step: "done",
        detail: `RevisionOS v${latestVer} installed cleanly.`,
        completed: 5,
        total: 5,
      });
      setDoneMessage(
        `Updated your iPod to RevisionOS v${latestVer} (API ${catalog.firmware.api}). Safely eject and reboot your iPod to apply.`,
      );
      await onUpdated();
    } catch (err) {
      setError(errorDetail(err));
    } finally {
      setBusy(false);
    }
  };

  const handleImportOsos = async () => {
    setError("");
    try {
      const next = await importDecryptedOsos();
      onFwCacheChange(next);
    } catch (err) {
      setError(errorDetail(err));
    }
  };

  return (
    <div
      className="fixed inset-0 z-50 flex items-center justify-center bg-black/40 p-4 backdrop-blur-[2px]"
      role="dialog"
      aria-modal="true"
      aria-labelledby="fw-update-dialog-title"
    >
      <div className="installer-well w-full max-w-md rounded-xl p-6 text-left shadow-xl">
        <div className="flex items-start gap-3.5">
          <img
            src={revisionosMark}
            alt="RevisionOS"
            className="size-12 shrink-0 rounded-xl shadow-xs"
          />
          <div className="min-w-0 flex-1">
            <h2 id="fw-update-dialog-title" className="text-[16px] font-bold text-ink">
              RevisionOS software update
            </h2>
            <p className="mt-1 text-[13px] leading-5 text-body">
              {updateAvailable ? (
                <>
                  <strong className="text-ink">RevisionOS v{latestVer}</strong> (API{" "}
                  {catalog.firmware.api}) is ready for your connected iPod.
                </>
              ) : (
                <>
                  Your iPod is running <strong className="text-ink">RevisionOS {installedVerLabel}</strong>.
                  You can reinstall <strong className="text-ink">v{latestVer}</strong> (API{" "}
                  {catalog.firmware.api}) anytime without DFU.
                </>
              )}
            </p>
          </div>
        </div>

        <div className="mt-4 space-y-1.5 rounded-lg border border-[#d6d2cb] bg-white/80 p-3 text-[12px] text-body">
          <div className="flex justify-between gap-2">
            <span className="font-semibold text-ink">Connected iPod</span>
            <span className="truncate font-mono text-[11px]">{scan.root}</span>
          </div>
          <div className="flex justify-between gap-2">
            <span className="font-semibold text-ink">Installed version</span>
            <span className="font-mono text-[11px]">{installedVerLabel}</span>
          </div>
          <div className="flex justify-between gap-2">
            <span className="font-semibold text-ink">Latest version</span>
            <span className="font-mono text-[11px] font-semibold text-[#1e6a2a]">
              v{latestVer} (API {catalog.firmware.api})
            </span>
          </div>
          <p className="pt-1 text-[11px] leading-4 text-muted">
            Updates <code className="text-ink">/Revision/Firmware/revision.bin</code> directly in
            Disk Mode with no DFU required. Your music, settings, and extensions stay untouched.
          </p>
        </div>

        {busy && progress && (
          <div className="mt-4">
            <InstallationProgress
              label={progress.detail}
              value={pct}
              complete={false}
              stage={progress.step}
            />
          </div>
        )}

        {doneMessage && (
          <div
            role="status"
            className="mt-4 rounded-lg border border-[#6ca875] bg-[#eaf7ec] px-3 py-2 text-[12px] text-[#1b5424]"
          >
            {doneMessage}
          </div>
        )}

        {error && (
          <div
            role="alert"
            className="mt-4 rounded-lg border border-[#cf7b75] bg-[#fceceb] px-3 py-2 text-[12px] text-[#941f18]"
          >
            {error}
          </div>
        )}

        <div className="mt-5 flex flex-wrap items-center justify-end gap-2">
          {!busy && !canRebuild && (
            <Button.Root size="compact" onClick={() => void handleImportOsos()}>
              <Button.Label>Import Apple 2.0.5 firmware...</Button.Label>
            </Button.Root>
          )}
          <Button.Root size="compact" disabled={busy} onClick={onClose}>
            <Button.Label>{doneMessage ? "Done" : "Later"}</Button.Label>
          </Button.Root>
          {!doneMessage && (
            <button
              type="button"
              disabled={busy || !canRebuild}
              onClick={() => void handleUpdate()}
              className="store-btn-blue px-4 py-1.5 text-[12px] font-bold"
            >
              {busy
                ? "Updating..."
                : updateAvailable
                  ? `Update to v${latestVer}`
                  : `Reinstall v${latestVer}`}
            </button>
          )}
        </div>
      </div>
    </div>
  );
};
