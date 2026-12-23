import React from "react";
import { invoke } from "../lib/backend";
import { errorDetail } from "../lib/errors";
import "./workspace.css";

interface Authorization {
  present: boolean;
  readonly: boolean;
  supported: boolean;
  backup_path: string | null;
  firewire_guid?: string | null;
  source_ready?: boolean;
  source_accounts?: number;
  source_keys?: number;
  last_transfer_summary?: string | null;
}

interface Props {
  root: string;
  paths: string[];
  reviewId: string;
  onClose: () => void;
}

export function GameAuthorization({ root, paths, reviewId, onClose }: Props) {
  const dialog = React.useRef<HTMLDialogElement>(null);
  const [status, setStatus] = React.useState<Authorization>();
  const [busy, setBusy] = React.useState("");
  const [message, setMessage] = React.useState("");
  const [error, setError] = React.useState("");
  const [destGuid, setDestGuid] = React.useState("");
  const [sourceGuid, setSourceGuid] = React.useState("");
  const [showAdvanced, setShowAdvanced] = React.useState(false);

  React.useEffect(() => {
    const modal = dialog.current!;
    modal.showModal();
    let active = true;
    invoke<Authorization>("game_authorization_status", { root }).then(
      (result) => {
        if (active) {
          setStatus(result);
          if (result.firewire_guid) setDestGuid(result.firewire_guid);
        }
      },
      (reason) => {
        if (active) setError(errorDetail(reason));
      },
    );
    return () => {
      active = false;
      modal.close();
    };
  }, [root, reviewId]);

  async function run(command: string, label: string, extra: Record<string, unknown> = {}) {
    if (busy) return;
    setBusy(label);
    setError("");
    setMessage("");
    try {
      const result = await invoke<Authorization | null>(command, {
        root,
        paths,
        reviewId,
        ...extra,
      });
      if (result) {
        setStatus(result);
        if (result.firewire_guid && !destGuid) setDestGuid(result.firewire_guid);
        if (result.last_transfer_summary) {
          setMessage(result.last_transfer_summary);
        } else if (command === "backup_game_data") {
          setMessage("Backup verified. " + (result.backup_path ?? ""));
        } else if (command === "set_game_protection") {
          setMessage(
            result.readonly ? "Read-only protection enabled." : "Read-only protection removed.",
          );
        }
      }
    } catch (reason) {
      setError(errorDetail(reason));
    } finally {
      setBusy("");
    }
  }

  async function pickAndImportSource() {
    if (busy) return;
    setError("");
    setMessage("");
    try {
      const picked = await invoke<string | null>("pick_game_auth_source");
      if (!picked) return;
      await run("import_game_auth_source", "Validating source IC-Info.sidb...", {
        path: picked,
        guid: sourceGuid.trim() || null,
      });
    } catch (reason) {
      setError(errorDetail(reason));
    }
  }

  return (
    <dialog
      ref={dialog}
      aria-labelledby="auth-title"
      onCancel={(event) => {
        event.preventDefault();
        if (!busy) onClose();
      }}
      className="ws-dialog m-auto max-h-[88vh] w-[520px] max-w-[94vw] p-0 text-left text-[12px] leading-5 text-[#1d2430]"
    >
      <div className="flex max-h-[88vh] flex-col">
        {/* iOS 6 Navbar Header */}
        <header className="store-navbar flex shrink-0 items-center justify-between gap-3 px-4 py-2.5">
          <div className="min-w-0">
            <h2 id="auth-title" className="store-nav-title text-[15px] font-bold tracking-tight">
              Automatic game authorization
            </h2>
            <p className="truncate font-mono text-[10.5px] text-white/85">
              {root || "Connect the iPod in Disk Mode, then refresh Games."}
            </p>
          </div>
          {status && (
            <span
              className={`shrink-0 rounded px-2 py-0.5 text-[10.5px] font-semibold ${
                status.present
                  ? "bg-[#2a9533]/90 text-white"
                  : "bg-black/30 text-white/95"
              }`}
            >
              {status.present ? "IC-Info.sidb found" : "Not authorized yet"}
            </span>
          )}
        </header>

        {/* Pinstriped Body */}
        <div className="store-pinstripe ws-scroll min-h-0 flex-1 space-y-3.5 overflow-y-auto p-4">
          {status && (
            <div className="store-group px-3.5 py-2.5 text-[11.5px] leading-relaxed text-[#384457]">
              {status.present
                ? "IC-Info.sidb found on this iPod. Re-binding merges new game keys without wiping existing authorizations."
                : "No IC-Info.sidb on this iPod yet. Automatic authorization creates a fresh one bound to this iPod's FireWire GUID."}
            </div>
          )}

          {/* Step 1 */}
          <section>
            <div className="mb-1.5 flex items-center justify-between px-1">
              <h3 className="store-section-header text-[12px] font-bold">
                1. Source IC-Info.sidb
              </h3>
              <span
                className={`rounded px-1.5 py-0.5 text-[10px] font-semibold ${
                  status?.source_ready
                    ? "bg-[#e6f5ea] text-[#1e6a2a]"
                    : "bg-[#e4e9f2] text-[#465266]"
                }`}
              >
                {status?.source_ready ? "Ready" : "One-time setup"}
              </span>
            </div>
            <div className="store-group space-y-2.5 p-3.5">
              <p className="text-[11.5px] leading-relaxed text-[#455164]">
                {status?.source_ready
                  ? `Cached source IC-Info.sidb (${status.source_accounts ?? 0} accounts, ${status.source_keys ?? 0} keys). Future game installs authorize automatically.`
                  : "Pick a preserved Classic IC-Info.sidb once (or include it in your games ZIP/folder). Revision Manager caches it privately and re-binds it for any Classic iPod."}
              </p>
              <div className="flex flex-wrap items-center gap-2">
                <button
                  type="button"
                  className="store-btn-silver px-3 py-1 text-[11.5px] font-semibold"
                  disabled={!!busy}
                  onClick={() => void pickAndImportSource()}
                >
                  {status?.source_ready
                    ? "Replace source IC-Info.sidb..."
                    : "Choose source IC-Info.sidb..."}
                </button>
                <button
                  type="button"
                  className="cursor-pointer px-1.5 py-1 text-[11px] font-semibold text-[#22518a] hover:underline"
                  onClick={() => setShowAdvanced((v) => !v)}
                >
                  {showAdvanced ? "Hide donor GUID" : "Custom donor GUID"}
                </button>
              </div>
              {showAdvanced && (
                <label className="block border-t border-[#e2e6ec] pt-2.5">
                  <span className="text-[11px] font-semibold text-[#475366]">
                    Optional donor FireWire GUID (leave blank for standard Classic 6.5 preservation file)
                  </span>
                  <input
                    type="text"
                    value={sourceGuid}
                    onChange={(e) => setSourceGuid(e.target.value)}
                    placeholder="000A2700138A422D"
                    className="mt-1 w-full rounded-md border border-[#96a0ae] bg-white px-2.5 py-1 font-mono text-[11.5px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                  />
                </label>
              )}
            </div>
          </section>

          {/* Step 2 */}
          <section>
            <h3 className="store-section-header mb-1.5 px-1 text-[12px] font-bold">
              2. Authorize this iPod
            </h3>
            <div className="store-group space-y-2.5 p-3.5">
              <p className="text-[11.5px] leading-relaxed text-[#455164]">
                Re-binds the game keys to this iPod's FireWire GUID, backs up existing files first, and
                writes a verified{" "}
                <code className="rounded bg-[#eef2f7] px-1 py-0.5 font-mono text-[11px] text-[#1d2430]">
                  IC-Info.sidb
                </code>
                . Also runs automatically when you click Install games.
              </p>
              <label className="block">
                <span className="text-[11px] font-semibold text-[#475366]">
                  This iPod's FireWire GUID{" "}
                  <span className="font-normal text-[#6b7688]">
                    {status?.firewire_guid ? "(auto-detected)" : "(enter 16-hex GUID if missing)"}
                  </span>
                </span>
                <input
                  type="text"
                  value={destGuid}
                  onChange={(e) => setDestGuid(e.target.value)}
                  placeholder="000A2700XXXXXXXX"
                  className="mt-1 w-full rounded-md border border-[#96a0ae] bg-white px-2.5 py-1 font-mono text-[11.5px] text-[#1d2430] shadow-inner outline-none focus:border-[#2467da]"
                />
              </label>
              <div className="flex flex-wrap gap-2 pt-0.5">
                <button
                  type="button"
                  className="store-btn-blue px-3 py-1.5 text-[11.5px] font-bold"
                  disabled={!root || !reviewId || !status?.source_ready || !!busy}
                  onClick={() =>
                    void run("authorize_ipod_games", "Authorizing iPod...", {
                      destinationGuid: destGuid.trim() || null,
                    })
                  }
                >
                  Authorize this iPod now
                </button>
                <button
                  type="button"
                  className="store-btn-silver px-3 py-1.5 text-[11.5px] font-semibold"
                  disabled={!root || !reviewId || !!busy}
                  onClick={() => void run("backup_game_data", "Backing up...", { stage: "manual" })}
                >
                  Back up saves and auth
                </button>
                {status?.present && status.supported && (
                  <button
                    type="button"
                    className="store-btn-silver px-3 py-1.5 text-[11.5px] font-semibold"
                    disabled={!!busy}
                    onClick={() =>
                      void run("set_game_protection", "Updating protection...", {
                        readonly: !status.readonly,
                      })
                    }
                  >
                    {status.readonly ? "Remove read-only lock" : "Lock IC-Info read-only"}
                  </button>
                )}
              </div>
            </div>
          </section>

          {/* Status & Error feedback */}
          {(busy || message) && (
            <div
              role="status"
              className="rounded-md border border-[#6ca875] bg-[#eaf7ec] px-3 py-2 text-[11.5px] break-all text-[#1b5424] shadow-xs"
            >
              {busy || message}
            </div>
          )}
          {error && (
            <div
              role="alert"
              className="rounded-md border border-[#cf7b75] bg-[#fceceb] px-3 py-2 text-[11.5px] break-words text-[#941f18] shadow-xs"
            >
              {error}
            </div>
          )}
        </div>

        {/* Footer */}
        <footer className="ws-footerbar flex shrink-0 flex-wrap items-center justify-between gap-2 px-4 py-2.5">
          <div className="flex items-center gap-2">
            <button
              type="button"
              disabled={!!busy}
              className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
              onClick={() => void run("open_game_backups", "Opening backups...")}
            >
              Open backups
            </button>
            <button
              type="button"
              disabled={!!busy}
              className="store-btn-silver px-2.5 py-1 text-[11px] font-semibold"
              onClick={() => void run("open_game_guide", "Opening guide...")}
            >
              Olsro guide
            </button>
          </div>
          <button
            type="button"
            className="store-btn-blue px-4 py-1 text-[12px] font-bold"
            disabled={!!busy}
            onClick={onClose}
          >
            Done
          </button>
        </footer>
      </div>
    </dialog>
  );
}
