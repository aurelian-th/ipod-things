import React from "react";
import revisionosMark from "../assets/revisionos-mark.svg";
import { type UpdateState, updateIsBusy } from "../lib/updates";
import { Button } from "./ui/Button";
import { InstallationProgress } from "./ui/InstallationProgress";

interface Props {
  state: UpdateState;
  onCheck: () => void;
  onInstall: () => void;
  onDownload: () => void;
  onLater: () => void;
  onVersionTap?: () => void;
}

export const InstallerUpdate: React.FC<Props> = ({
  state,
  onCheck,
  onInstall,
  onDownload,
  onLater,
  onVersionTap,
}) => {
  const { status, info, error, progress, dismissed } = state;
  const [manualCheck, setManualCheck] = React.useState(false);
  React.useEffect(() => {
    if (!manualCheck || status === "checking") return;
    const timeout = window.setTimeout(() => setManualCheck(false), status === "current" ? 2500 : 0);
    return () => window.clearTimeout(timeout);
  }, [manualCheck, status]);

  const busy = updateIsBusy(status);
  const available = !!info?.version && !dismissed;
  const version = info ? `Revision Manager ${info.current_version}` : "Revision Manager";
  const showCurrent = manualCheck && status === "current";

  React.useEffect(() => {
    if (!available || busy) return;
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key === "Escape") onLater();
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [available, busy, onLater]);

  if (status === "disabled") return null;

  return (
    <>
      {available && !busy && status !== "error" && (
        <div
          className="fixed inset-0 z-50 flex items-center justify-center bg-black/35 p-4 backdrop-blur-[2px]"
          role="dialog"
          aria-modal="true"
          aria-labelledby="update-dialog-title"
        >
          <div className="installer-well w-full max-w-md rounded-xl p-6 text-left shadow-xl">
            <div className="flex items-start gap-3.5">
              <img
                src={revisionosMark}
                alt="RevisionOS"
                className="size-11 shrink-0 rounded-xl shadow-xs"
              />
              <div className="min-w-0 flex-1">
                <h2 id="update-dialog-title" className="text-[16px] font-bold text-ink">
                  New version available
                </h2>
                <p className="mt-1 text-[13px] leading-5 text-body">
                  Revision Manager <strong className="text-ink">v{info?.version}</strong> is
                  ready to download (currently running v{info?.current_version}).
                </p>
              </div>
            </div>

            {info?.release_notes && (
              <pre className="mt-4 max-h-36 overflow-y-auto rounded-lg border border-[#d6d2cb] bg-white/80 p-3 font-sans text-[12px] leading-5 whitespace-pre-wrap text-body">
                {info.release_notes}
              </pre>
            )}

            <div className="mt-5 flex flex-wrap justify-end gap-2">
              <Button.Root size="compact" onClick={onLater}>
                <Button.Label>Later</Button.Label>
              </Button.Root>
              {info?.mode === "automatic" ? (
                <Button.Root size="compact" onClick={onInstall}>
                  <Button.Label>Update and restart</Button.Label>
                </Button.Root>
              ) : (
                <Button.Root size="compact" onClick={onDownload}>
                  <Button.Label>Download update</Button.Label>
                </Button.Root>
              )}
            </div>
          </div>
        </div>
      )}

      {!busy && status !== "error" ? (
        <div className="mx-auto mt-7 max-w-100 text-center text-[12px] text-muted" aria-live="polite">
          <p onClick={onVersionTap} className={onVersionTap ? "select-none" : undefined}>
            {version}
          </p>
          {info?.version && dismissed ? (
            <button
              type="button"
              onClick={onDownload}
              className="mt-1 cursor-pointer rounded-sm font-medium text-ink underline-offset-4 hover:underline focus-visible:outline-2 focus-visible:outline-focus"
            >
              Version {info.version} available &middot; Download update
            </button>
          ) : (
            <button
              type="button"
              disabled={status === "checking" || showCurrent}
              onClick={() => {
                setManualCheck(true);
                onCheck();
              }}
              className="mt-1 cursor-pointer rounded-sm underline-offset-4 hover:text-ink hover:underline focus-visible:outline-2 focus-visible:outline-focus disabled:cursor-default disabled:no-underline"
            >
              {status === "checking"
                ? "Checking for updates…"
                : showCurrent
                  ? "Up to date"
                  : "Check for updates"}
            </button>
          )}
        </div>
      ) : (
        <section
          className="installer-well mx-auto mt-7 max-w-100 rounded-lg p-5 text-left"
          aria-label="Installer update"
        >
          <div role="status" aria-live="polite">
            <p className="text-[14px] font-medium text-ink">
              {status === "downloading"
                ? "Downloading installer update…"
                : status === "installing"
                  ? "Installing update…"
                  : "Installer update failed"}
            </p>
            <p className="mt-1 text-[13px] leading-6 text-body">
              {busy
                ? "The installer will restart when the update is ready."
                : "Please try again or download the latest installer."}
            </p>
          </div>
          {busy && (
            <div className="mt-4">
              <InstallationProgress
                label="Installer update download"
                value={progress}
                complete={false}
                stage={status}
              />
            </div>
          )}
          {error && (
            <p role="alert" className="mt-2 break-words text-[12px] leading-5 text-[#aa3e36]">
              {error}
            </p>
          )}
          {!busy && (
            <div className="mt-4 flex flex-wrap gap-2">
              <Button.Root size="compact" onClick={onCheck}>
                <Button.Label>Try again</Button.Label>
              </Button.Root>
              <Button.Root size="compact" onClick={onDownload}>
                <Button.Label>Download manually</Button.Label>
              </Button.Root>
            </div>
          )}
        </section>
      )}
    </>
  );
};
