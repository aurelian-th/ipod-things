import type { Backend, EventChannel } from "../lib/backend.ts";
import type { Game, GameInstallProgress } from "../lib/games.ts";
import type { IpodScan, StoreAction } from "../lib/storeLogic.ts";
import { simulateChecks, type Wait } from "./checks.ts";
import {
  mockCatalog,
  mockDevice,
  mockDriveSummary,
  mockFirmware,
  mockIpodScan,
  mockPackage,
  mockRepriseScan,
} from "./fixtures.ts";
import { simulateInstallation, simulateUpdate } from "./progress.ts";
import type { Scenario } from "./scenarios.ts";

function channel<T>(args: Record<string, unknown>, name = "onEvent"): EventChannel<T> {
  const value = args[name] as EventChannel<T> | undefined;
  if (typeof value?.onmessage !== "function") throw new Error(`Missing mock channel: ${name}`);
  return value;
}

export function createMockBackend(
  scenario: Scenario,
  wait: Wait = () => new Promise((resolve) => setTimeout(resolve, 250)),
  saveDebug?: (sessionLog: string) => Promise<string | null>,
): Backend {
  let cancelled = false;
  let gameReadonly = false;
  let checkId = 0;
  let overrideAvailable = false;
  let usbReady = !scenario.usbSetup;
  let usbAttempts = 0;
  const game = (guid: string, name: string, bytes: number): Game =>
    ({ guid, name, bytes, version: "1.0", cover: null, screenshots: [], blocked: null });
  const installed = [game("13100", "Cubis 2", 13_504_000), game("88908", "Mini Golf", 31_560_000)];
  const imports = [game("15032", "The Sims Bowling", 18_500_000), game("33353", "Texas Hold'em", 21_500_000)];
  let simScan: IpodScan = structuredClone(
    scenario.id === "migrate" ? mockRepriseScan : mockIpodScan,
  );

  async function handle(command: string, args: Record<string, unknown>) {
    switch (command) {
      case "usb_permissions_ready":
        if (scenario.usbSetup === "checking") return new Promise<never>(() => {});
        if (scenario.usbSetup === "check-error" && !usbReady)
          throw new Error("Could not check USB access setup.");
        return usbReady;
      case "enable_usb_access":
        usbAttempts += 1;
        if (scenario.usbSetup === "waiting") return new Promise<never>(() => {});
        await wait();
        if (scenario.usbSetup === "unavailable") {
          throw new Error(
            "Administrator authentication is unavailable or was denied. Make sure polkit and a desktop authentication agent are installed and running, then try again.",
          );
        }
        if (scenario.usbSetup === "denied" && usbAttempts === 1)
          throw new Error(
            "Administrator authentication was cancelled. Try again to enable iPod access.",
          );
        usbReady = true;
        return;
      case "discover_devices":
        if (scenario.discovery === "denied")
          throw new Error("USB discovery failed: access denied.");
        if (scenario.discovery === "absent") return [];
        if (scenario.discovery === "normal") return [{ ...mockDevice, dfu_candidate: false }];
        if (scenario.discovery === "multiple")
          return [mockDevice, { ...mockDevice, selector: { bus: 1, address: 2 } }];
        return [mockDevice];
      case "check_device": {
        const approved = args.allowUnknownHardware !== undefined;
        const eligible = overrideAvailable && args.allowUnknownHardware === checkId;
        overrideAvailable = false;
        checkId += 1;
        if (approved && !eligible)
          throw new Error("Device or package changed. Run device checks again.");
        const report = await simulateChecks(
          approved ? { ...scenario, checkFailure: undefined, issue: undefined } : scenario,
          channel(args),
          wait,
        );
        if (approved && report.identity) {
          report.identity.model = scenario.checkFailure?.model ?? report.identity.model;
          const model = report.checks.find((check) => check.id === "model");
          if (model) model.detail = "Experimental hardware override accepted";
        }
        overrideAvailable =
          report.issue?.kind === "unknown_hardware" && report.cleanup.state === "idle";
        return { ...report, check_id: checkId, hardware_override: approved };
      }
      case "cached_firmware":
        return null;
      case "choose_firmware":
        channel<string>(args, "onSelected").onmessage(mockFirmware.filename);
        await wait();
        if (scenario.firmwareError) throw new Error(scenario.firmwareError);
        return mockFirmware;
      case "choose_local_package":
      case "prepare_package":
        overrideAvailable = false;
        await wait();
        if (scenario.packageError) throw new Error(scenario.packageError);
        return {
          ...mockPackage,
          filename: command === "choose_local_package" ? "repriseos.zip" : null,
        };
      case "install":
        cancelled = false;
        return simulateInstallation(scenario, channel(args), wait, () => cancelled);
      case "cancel_install":
        cancelled = true;
        return;
      case "save_debug_zip":
        if (scenario.debugExport === "cancel") return null;
        if (scenario.debugExport === "error") throw new Error("Destination is not writable.");
        if (saveDebug) return saveDebug(String(args.sessionLog ?? ""));
        throw new Error("Native debug export is unavailable in this preview.");
      case "check_installer_update": {
        await wait();
        if (scenario.update === "check-error")
          throw new Error(
            "Could not check for updates. Check your internet connection and try again.",
          );
        const hasUpdate = Boolean(scenario.update && scenario.update !== "current");
        return {
          current_version: "0.3.1",
          version: hasUpdate ? "0.3.2" : null,
          mode: scenario.update === "manual" ? "manual" : "automatic",
          release_url: hasUpdate
            ? "https://github.com/aurelian-th/ipod-things/releases"
            : null,
          release_notes: hasUpdate
            ? "Desktop Store UI, custom repository support, and safe iPod eject."
            : null,
        };
      }
      case "install_installer_update":
        return simulateUpdate(scenario, channel(args), wait);
      case "plugin:opener|open_url":
      case "open_installer_download":
      case "open_backups_folder":
        return;
      case "fetch_revision_catalog": {
        await wait();
        const extraUrls = (args.extraCatalogUrls as string[] | undefined) ?? [];
        if (extraUrls.length === 0) return mockCatalog;
        const makeDemoExtension = (url: string, repoSlug: string, maintainer: string) => ({
          id: "community-demo",
          name: "Community Demo Tweak",
          type: "utility" as const,
          version: "1.1.0",
          author: maintainer,
          stability: "beta",
          api: "1.74",
          default_enabled: false,
          requires_custom_core: false,
          description: "Sample extension served from a custom repository in dev preview.",
          changelog: "Added version history support.",
          file: "Extensions/community-demo.rvx",
          bytes: 2048,
          sha256: "sha-community-demo",
          url: url.replace(/catalog\.json$/, "Extensions/community-demo.rvx"),
          versions: [
            {
              version: "1.1.0",
              date: "2026-11-25",
              changelog: "Added version history support.",
              api: "1.74",
              file: "Extensions/community-demo.rvx",
              bytes: 2048,
              sha256: "sha-community-demo",
              url: url.replace(/catalog\.json$/, "Extensions/community-demo.rvx"),
            },
            {
              version: "1.0.0",
              date: "2026-11-20",
              changelog: "Initial community build.",
              api: "1.74",
              file: "Archive/Extensions/community-demo/community-demo-1.0.0.rvx",
              bytes: 1800,
              sha256: "sha-community-demo-100",
              url: url.replace(
                /catalog\.json$/,
                "Archive/Extensions/community-demo/community-demo-1.0.0.rvx",
              ),
            },
          ],
          source_repo: repoSlug,
          source_url: url,
        });
        const extraSources = extraUrls.map((url, idx) => {
          const match = /raw\.githubusercontent\.com\/([^/]+\/[^/]+)\//.exec(url);
          const slug = match?.[1] ?? `custom/repo-${idx + 1}`;
          const maintainer = slug.split("/")[0] ?? "Community";
          const demoExt = makeDemoExtension(url, slug, maintainer);
          const mirrorAppearance = {
            ...mockCatalog.extensions[0],
            source_repo: slug,
            source_url: url,
          };
          return {
            repo: slug,
            name: idx === 0 ? "Community Tweak Archive" : `Custom Repo ${idx + 1}`,
            description: "Simulated third-party package repository in preview mode.",
            icon: null,
            maintainer,
            website: match ? `https://github.com/${slug}` : url,
            url,
            official: false,
            ok: true,
            error: null,
            added_extensions: idx === 0 ? 1 : 0,
            added_games: 0,
            added_apps: 0,
            total_extensions: idx === 0 ? 2 : 1,
            total_games: 0,
            total_apps: 0,
            skipped_duplicates: 1,
            skipped_incompatible: 0,
            extensions: idx === 0 ? [demoExt, mirrorAppearance] : [mirrorAppearance],
            games: [],
            apps: [],
          };
        });
        const firstSource = extraSources[0];
        const firstDemo = firstSource.extensions.find((e) => e.id === "community-demo")!;
        return {
          ...mockCatalog,
          extensions: [...mockCatalog.extensions, firstDemo],
          sources: [...(mockCatalog.sources ?? []), ...extraSources],
        };
      }
      case "cached_firmware_status":
        return { has_ipsw: false, has_decrypted_osos: false };
      case "cancel_store_task":
      case "cancel_games":
        cancelled = true;
        return;
      case "open_game_backups":
      case "open_game_guide":
        return;
      case "pick_game_auth_source":
        return "/Demo/classic65-IC-Info.sidb";
      case "game_authorization_status":
      case "backup_game_data":
      case "set_game_protection":
      case "import_game_auth_source":
      case "authorize_ipod_games":
        if (command === "set_game_protection") gameReadonly = Boolean(args.readonly);
        return {
          present: true,
          readonly: gameReadonly,
          supported: true,
          backup_path: command === "backup_game_data" ? "/Demo/Backups/" + args.stage : null,
          firewire_guid: "000A270012345678",
          source_ready: true,
          source_accounts: 12,
          source_keys: 199,
          last_transfer_summary:
            command === "authorize_ipod_games"
              ? "Created fresh IC-Info.sidb for 000A270012345678 (199 keys added)."
              : command === "import_game_auth_source"
                ? "Loaded source IC-Info.sidb (12 accounts, 199 keys)."
                : null,
        };
      case "pick_game_sources":
        return args.folders ? ["/Demo/All iPods"] : imports.map((g) => `/Demo/${g.name}.ipg`);
      case "scan_games":
        return {
          review_id: args.root ? "demo" : "",
          installed: args.root ? [...installed] : [],
          available: (args.paths as string[]).length ? imports.filter((g) => !installed.includes(g)) : [],
          warnings: [],
          authorization_present: Boolean(args.root),
          free_bytes: args.root ? 16_000_000_000 : null,
        };
      case "install_games": {
        cancelled = false;
        const selected = imports.filter((g) => (args.selected as string[]).includes(g.guid) && !installed.includes(g));
        const total = selected.reduce((n, g) => n + g.bytes, 0);
        let done = 0;
        for (const g of selected) {
          await wait();
          if (cancelled) throw new Error("Installation cancelled.");
          done += g.bytes;
          channel<GameInstallProgress>(args).onmessage({ name: g.name, done, total });
          installed.push(g);
        }
        return selected.map((g) => g.guid);
      }
      case "detect_ipod_drives":
        return [{
          ...mockDriveSummary,
          layout: simScan.layout,
          has_revola_bin: simScan.has_revola_bin,
          installed_firmware_version: simScan.installed_firmware_version ?? null,
          has_loader_bin: simScan.has_loader_bin,
          has_reprise_osos: simScan.has_reprise_osos,
          has_root_revola_bin: simScan.has_root_revola_bin,
          reprise_osos_matches_revola: simScan.reprise_osos_matches_revola,
          migration_recommended: simScan.migration_recommended,
          extensions_count: simScan.extensions.length,
          games_count: simScan.games.length,
          reprise_games_count: simScan.reprise_games.length,
          apple_games_count: simScan.apple_games_count,
          apps_count: simScan.apps.length,
          themes_count: simScan.themes?.length ?? 0,
        }];
      case "migrate_ipod_drive": {
        channel<{ step: string; detail: string; completed: number; total: number }>(args).onmessage({
          step: "scan",
          detail: "Scanning iPod storage and filtering Apple Click Wheel archival games",
          completed: 1,
          total: 5,
        });
        await wait();
        const prevLayout = simScan.layout;
        const copiedGames = simScan.reprise_games.map((g) => g.folder);
        for (const g of simScan.reprise_games) {
          if (!simScan.games.some((x) => x.id === g.id)) simScan.games.push(g);
        }
        simScan.layout = "reprise_bootloader_with_revision_os";
        simScan.has_revola_bin = true;
        simScan.reprise_osos_matches_revola = true;
        simScan.migration_recommended = false;
        return {
          source_layout: prevLayout,
          migrated_games: copiedGames,
          updated_extensions: [],
          installed_homebrew: copiedGames.length > 0,
          firmware_updated: false,
          cleaned_legacy_files: [],
          notes: [
            "Kept /osos-cfw.bin and /cfw-loader.bin for the RepriseOS bootloader.",
            `Kept ${simScan.apple_games_count} Apple Click Wheel archival game(s) untouched in /iPod_Control/Games_RO/.`,
          ],
        };
      }
      case "pick_ipod_drive":
        return mockDriveSummary;
      case "scan_ipod_drive":
        return simScan;
      case "apply_store_changes": {
        cancelled = false;
        const actions = (args.actions as StoreAction[] | undefined) ?? [];
        const ch = channel<{ step: string; detail: string; completed: number; total: number }>(args);
        const allCatalog = await handle("fetch_revision_catalog", {
          catalogUrl: args.catalogUrl ?? null,
          extraCatalogUrls: args.extraCatalogUrls ?? [],
        }) as typeof mockCatalog;
        for (let i = 0; i < actions.length; i += 1) {
          if (cancelled) throw new Error("Operation cancelled by user");
          const a = actions[i];
          const requestedVersion = "version" in a ? a.version : undefined;
          ch.onmessage({
            step: a.action,
            detail: `${a.action} (${a.id}${requestedVersion ? ` v${requestedVersion}` : ""})`,
            completed: i,
            total: actions.length,
          });
          await wait();
          if (a.action === "install_extension" || a.action === "update_extension") {
            const sourceUrl = a.source_url;
            const ext = sourceUrl
              ? (allCatalog.sources ?? [])
                  .find((s) => s.url === sourceUrl)
                  ?.extensions?.find((e) => e.id === a.id) ??
                allCatalog.extensions.find((e) => e.id === a.id && e.source_url === sourceUrl)
              : allCatalog.extensions.find((e) => e.id === a.id);
            if (ext) {
              const verEntry = requestedVersion
                ? ext.versions?.find((v) => v.version === requestedVersion)
                : undefined;
              simScan.extensions = simScan.extensions.filter((e) => e.id !== a.id);
              simScan.extensions.push({
                id: ext.id,
                name: ext.name,
                version: verEntry?.version ?? ext.version,
                author: ext.author,
                extension_type: ext.type,
                stability: ext.stability,
                file_name: `${ext.id}.rvx`,
                bytes: verEntry?.bytes ?? ext.bytes,
                sha256: verEntry?.sha256 ?? ext.sha256,
              });
            }
          } else if (a.action === "remove_extension") {
            simScan.extensions = simScan.extensions.filter((e) => e.id !== a.id);
          } else if (a.action === "install_game" || a.action === "update_game") {
            const sourceUrl = a.source_url;
            const game = sourceUrl
              ? (allCatalog.sources ?? [])
                  .find((s) => s.url === sourceUrl)
                  ?.games?.find((g) => g.id === a.id) ??
                allCatalog.games.find((g) => g.id === a.id && g.source_url === sourceUrl)
              : allCatalog.games.find((g) => g.id === a.id);
            if (game) {
              const verEntry = requestedVersion
                ? game.versions?.find((v) => v.version === requestedVersion)
                : undefined;
              simScan.games = simScan.games.filter((g) => g.id !== a.id);
              simScan.games.push({
                id: game.id,
                folder: game.folder,
                kind: "game",
                name: game.name,
                version: verEntry?.version ?? game.version,
                total_bytes: verEntry?.total_bytes ?? game.total_bytes,
              });
            }
          } else if (a.action === "remove_game") {
            simScan.games = simScan.games.filter((g) => g.id !== a.id);
          } else if (a.action === "install_app" || a.action === "update_app") {
            const sourceUrl = a.source_url;
            const app = sourceUrl
              ? (allCatalog.sources ?? [])
                  .find((s) => s.url === sourceUrl)
                  ?.apps?.find((x) => x.id === a.id) ??
                allCatalog.apps.find((x) => x.id === a.id && x.source_url === sourceUrl)
              : allCatalog.apps.find((x) => x.id === a.id);
            if (app) {
              const verEntry = requestedVersion
                ? app.versions?.find((v) => v.version === requestedVersion)
                : undefined;
              simScan.apps = simScan.apps.filter((x) => x.id !== a.id);
              simScan.apps.push({
                id: app.id,
                folder: app.folder,
                kind: "app",
                name: app.name,
                version: verEntry?.version ?? app.version,
                total_bytes: verEntry?.total_bytes ?? app.total_bytes,
              });
            }
          } else if (a.action === "remove_app") {
            simScan.apps = simScan.apps.filter((x) => x.id !== a.id);
          }
        }
        return {
          installed_extensions: [],
          removed_extensions: [],
          installed_games: [],
          removed_games: [],
          installed_apps: [],
          removed_apps: [],
        };
      }
      case "disk_mode_upgrade_firmware": {
        const ch = args.onEvent as { onmessage?: (ev: unknown) => void } | undefined;
        ch?.onmessage?.({ step: "catalog", detail: "Fetching RevisionOS catalog...", completed: 0, total: 5 });
        await wait();
        ch?.onmessage?.({ step: "assemble", detail: "Assembling RevisionOS revision.bin (~10 MiB)...", completed: 3, total: 5 });
        await wait();
        ch?.onmessage?.({ step: "write", detail: "Writing /Revision/Firmware/revision.bin to iPod...", completed: 4, total: 5 });
        await wait();
        ch?.onmessage?.({ step: "complete", detail: "Core firmware update complete.", completed: 5, total: 5 });
        simScan.has_revola_bin = true;
        simScan.installed_firmware_version = mockCatalog.firmware.version;
        return;
      }
      case "install_catalog_theme": {
        await wait();
        const themeArg = args.theme as { id?: string; name?: string; appearances?: string[]; bytes?: number; sha256?: string } | undefined;
        const theme = themeArg?.id
          ? mockCatalog.themes?.find((t) => t.id === themeArg.id) ?? themeArg
          : undefined;
        if (!theme?.id) throw new Error("Missing theme payload");
        const installed = {
          id: theme.id,
          name: theme.name ?? theme.id,
          appearances: theme.appearances ?? ["light", "dark"],
          file_name: `${theme.id}.rvt`,
          bytes: theme.bytes ?? 54000,
          sha256: theme.sha256 ?? `sha-${theme.id}`,
        };
        simScan.themes = [...(simScan.themes ?? []).filter((t) => t.id !== installed.id), installed];
        return installed;
      }
      case "install_local_rvt_files": {
        await wait();
        const paths = (args.paths as string[] | undefined) ?? [];
        const added = paths.map((p) => {
          const base = p.split(/[\\/]/).pop() || "custom.rvt";
          const id = base.replace(/\.rvt$/i, "");
          return {
            id,
            name: id,
            appearances: ["light", "dark"],
            file_name: base,
            bytes: 32768,
            sha256: `sha-${id}`,
          };
        });
        const existing = (simScan.themes ?? []).filter((t) => !added.some((a) => a.id === t.id));
        simScan.themes = [...existing, ...added];
        return added;
      }
      case "remove_ipod_theme": {
        await wait();
        const fileName = String(args.fileName ?? "");
        simScan.themes = (simScan.themes ?? []).filter((t) => t.file_name !== fileName);
        return;
      }
      case "compile_and_install_theme": {
        await wait();
        const spec = (args.spec as { id?: string; name?: string } | undefined) ?? {};
        const id = spec.id || "custom-theme";
        const installed = {
          id,
          name: spec.name || id,
          appearances: ["light", "dark"],
          file_name: `${id}.rvt`,
          bytes: 49152,
          sha256: `sha-${id}`,
        };
        simScan.themes = [...(simScan.themes ?? []).filter((t) => t.id !== id), installed];
        return installed;
      }
      case "export_custom_theme": {
        await wait();
        const spec = (args.spec as { id?: string } | undefined) ?? {};
        return `/tmp/${spec.id || "custom-theme"}.rvt`;
      }
      case "pick_rvt_files":
        return [];
      case "pick_font_files":
        return [];
      case "install_font_files": {
        await wait();
        const paths = (args.paths as string[] | undefined) ?? [];
        return paths.map((p) => p.split(/[\\/]/).pop() || "font.ttf");
      }
      case "read_image_as_data_url":
        return "";
      case "import_decrypted_osos":
        await wait();
        return { has_ipsw: true, has_decrypted_osos: true };
      case "disk_mode_uninstall":
        await wait();
        simScan.extensions = [];
        simScan.games = [];
        simScan.apps = [];
        simScan.has_revola_bin = false;
        return {
          removed_paths: ["/Revision/Firmware", "/Revision/Extensions", "/Revision/Games"],
          kept_user_data: Boolean(args.keepUserData),
        };
      case "eject_ipod_drive":
        await wait();
        return `Safely ejected ${String(args.root ?? "iPod")}. You can unplug your iPod now.`;
      case "list_nor_backups":
        return [
          {
            device_dir: "MC297-mock",
            sha256: "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef",
            path: "/mock/nor/0123456789abcdef/nor.bin",
            bytes: 1048576,
          },
        ];
      default:
        throw new Error(`Unimplemented simulated command: ${command}`);
    }
  }

  return {
    invoke: async <T>(command: string, args: Record<string, unknown> = {}) =>
      (await handle(command, args)) as T,
    createChannel: <T>() => ({ onmessage: (_message: T) => undefined }),
  };
}
