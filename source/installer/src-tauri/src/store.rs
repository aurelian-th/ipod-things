use revisionos_core::{
    catalog::{fetch_merged_catalog, Catalog, DEFAULT_CATALOG_URL},
    ipod_drive::{
        detect_ipod_drives as core_detect_drives, eject_ipod_root as core_eject_drive,
        resolve_ci_dir, scan_ipod_root, sha256_hex, IpodDriveSummary, IpodScan,
    },
    recipe::{assemble_recipe, validate_or_reconstruct_osos},
    sync::{
        apply_store_actions_with_progress, disk_mode_uninstall as core_uninstall,
        disk_mode_upgrade_firmware as core_upgrade_firmware, migrate_to_revisionos_with_progress,
        ApplyReport, MigrationOptions, MigrationReport, ProgressEvent, StoreAction, SyncError,
        UninstallReport,
    },
};
use serde::Serialize;
use std::{
    collections::BTreeMap,
    fs,
    io::Write,
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
    time::Duration,
};
use tauri::{ipc::Channel, AppHandle, Manager, State};
use tauri_plugin_dialog::DialogExt;
use tauri_plugin_opener::OpenerExt;

#[derive(Default)]
pub struct StoreTaskState {
    pub cancel: Arc<AtomicBool>,
}

#[derive(Serialize)]
pub struct CachedFirmwareStatus {
    pub has_ipsw: bool,
    pub has_decrypted_osos: bool,
}

#[derive(Serialize)]
pub struct NorBackupEntry {
    pub device_dir: String,
    pub sha256: String,
    pub path: String,
    pub bytes: u64,
}

#[derive(Clone)]
pub struct DownloadItem {
    pub destination: String,
    pub bytes: Vec<u8>,
}

pub fn http_download_verified(
    client: &reqwest::blocking::Client,
    url: &str,
    expected_sha256: Option<&str>,
    name: &str,
) -> Result<Vec<u8>, SyncError> {
    let bytes = client
        .get(url)
        .send()
        .and_then(reqwest::blocking::Response::error_for_status)
        .map_err(|e| SyncError::Download(e.to_string()))?
        .bytes()
        .map_err(|e| SyncError::Download(e.to_string()))?
        .to_vec();
    if let Some(expected) = expected_sha256 {
        let actual = sha256_hex(&bytes);
        if actual != expected {
            return Err(SyncError::ChecksumMismatch {
                name: name.into(),
                expected: expected.into(),
                actual,
            });
        }
    }
    Ok(bytes)
}

pub fn build_http_client() -> Result<reqwest::blocking::Client, String> {
    reqwest::blocking::Client::builder()
        .user_agent(concat!("revisionos-installer/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(45))
        .build()
        .map_err(|e| e.to_string())
}

pub fn collect_selected_downloads(
    catalog: &Catalog,
    extensions: &[String],
    games: &[String],
    apps: &[String],
) -> Result<Vec<DownloadItem>, String> {
    let client = build_http_client()?;
    let mut items = Vec::new();

    for id in extensions {
        let Some(ext) = catalog.extensions.iter().find(|e| &e.id == id) else {
            return Err(format!("Extension '{id}' not found in catalog."));
        };
        let bytes = http_download_verified(&client, &ext.url, Some(&ext.sha256), &ext.id)
            .map_err(|e| e.to_string())?;
        items.push(DownloadItem {
            destination: format!("/Revision/Extensions/{}.rvx", ext.id),
            bytes,
        });
    }

    for id in games {
        let Some(game) = catalog.games.iter().find(|g| &g.id == id) else {
            return Err(format!("Game '{id}' not found in catalog."));
        };
        for file in &game.files {
            let bytes = http_download_verified(&client, &file.url, Some(&file.sha256), &file.path)
                .map_err(|e| e.to_string())?;
            items.push(DownloadItem {
                destination: format!("/Revision/Games/{}/{}", game.folder, file.name),
                bytes,
            });
        }
    }

    for id in apps {
        let Some(app_item) = catalog.apps.iter().find(|a| &a.id == id) else {
            return Err(format!("App '{id}' not found in catalog."));
        };
        for file in &app_item.files {
            let bytes = http_download_verified(&client, &file.url, Some(&file.sha256), &file.path)
                .map_err(|e| e.to_string())?;
            items.push(DownloadItem {
                destination: format!("/Revision/Apps/{}/{}", app_item.folder, file.name),
                bytes,
            });
        }
    }

    Ok(items)
}

pub fn fetch_firmware_recipe(catalog: &Catalog) -> Result<(Vec<u8>, Vec<u8>), String> {
    let fw_json_meta = catalog
        .firmware
        .files
        .get("firmware.json")
        .ok_or("Catalog missing firmware.json")?;
    let fw_data_meta = catalog
        .firmware
        .files
        .get("firmware.data")
        .ok_or("Catalog missing firmware.data")?;
    let client = build_http_client()?;
    let fw_json = http_download_verified(
        &client,
        &fw_json_meta.url,
        Some(&fw_json_meta.sha256),
        "firmware.json",
    )
    .map_err(|e| e.to_string())?;
    let fw_data = http_download_verified(
        &client,
        &fw_data_meta.url,
        Some(&fw_data_meta.sha256),
        "firmware.data",
    )
    .map_err(|e| e.to_string())?;
    Ok((fw_json, fw_data))
}

pub fn assemble_revisionos_firmware_from_recipe(
    fw_json: &[u8],
    fw_data: &[u8],
    osos_bytes: &[u8],
) -> Result<Vec<u8>, String> {
    let mut inputs = BTreeMap::new();
    inputs.insert("osos".to_string(), osos_bytes);
    assemble_recipe(fw_json, fw_data, &inputs).map_err(|e| e.to_string())
}

pub fn assemble_revisionos_firmware(
    catalog: &Catalog,
    osos_bytes: &[u8],
) -> Result<Vec<u8>, String> {
    let (fw_json, fw_data) = fetch_firmware_recipe(catalog)?;
    assemble_revisionos_firmware_from_recipe(&fw_json, &fw_data, osos_bytes)
}

fn cache_osos_bytes(app: &AppHandle, osos_bytes: &[u8]) -> Result<(), String> {
    let fw_dir = app
        .path()
        .app_data_dir()
        .map_err(|e| e.to_string())?
        .join("firmware");
    fs::create_dir_all(&fw_dir).map_err(|e| e.to_string())?;
    let tmp_path = fw_dir.join("osos-2.0.5.bin.tmp");
    let final_path = fw_dir.join("osos-2.0.5.bin");
    let mut file = fs::File::create(&tmp_path).map_err(|e| e.to_string())?;
    file.write_all(osos_bytes).map_err(|e| e.to_string())?;
    file.sync_all().map_err(|e| e.to_string())?;
    fs::rename(&tmp_path, &final_path).map_err(|e| e.to_string())?;
    Ok(())
}

fn load_or_reconstruct_osos(
    app: &AppHandle,
    ipod_root: Option<&Path>,
    fw_json: &[u8],
) -> Result<Vec<u8>, String> {
    let osos_path = app
        .path()
        .app_data_dir()
        .map_err(|e| e.to_string())?
        .join("firmware/osos-2.0.5.bin");
    if osos_path.is_file() {
        if let Ok(bytes) = fs::read(&osos_path) {
            if let Ok(osos) = validate_or_reconstruct_osos(fw_json, &bytes) {
                return Ok(osos);
            }
        }
    }

    if let Some(root) = ipod_root {
        let revision_dir = resolve_ci_dir(root, "Revision");
        let revola_dir = resolve_ci_dir(root, "Revola");
        let candidates = [
            resolve_ci_dir(&revision_dir, "Firmware").join("revision.bin"),
            resolve_ci_dir(&revola_dir, "Firmware").join("revola.bin"),
            root.join("osos-cfw.bin"),
            root.join("revola.bin"),
        ];
        for candidate in candidates {
            if !candidate.is_file() {
                continue;
            }
            if let Ok(bytes) = fs::read(&candidate) {
                if let Ok(osos) = validate_or_reconstruct_osos(fw_json, &bytes) {
                    let _ = cache_osos_bytes(app, &osos);
                    return Ok(osos);
                }
            }
        }
    }

    Err(
        "Decrypted Apple 2.0.5 firmware is not cached and could not be recovered from this iPod. Click 'Import osos.bin...' to choose a decrypted osos.bin (or existing revision.bin), or run DFU install once."
            .into(),
    )
}

#[tauri::command]
pub async fn fetch_revision_catalog(
    catalog_url: Option<String>,
    extra_catalog_urls: Option<Vec<String>>,
) -> Result<Catalog, String> {
    let url = catalog_url.unwrap_or_else(|| DEFAULT_CATALOG_URL.to_string());
    let extras = extra_catalog_urls.unwrap_or_default();
    tauri::async_runtime::spawn_blocking(move || {
        fetch_merged_catalog(&url, &extras).map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn detect_ipod_drives() -> Result<Vec<IpodDriveSummary>, String> {
    tauri::async_runtime::spawn_blocking(core_detect_drives)
        .await
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn pick_ipod_drive(app: AppHandle) -> Result<Option<IpodDriveSummary>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(folder) = app
            .dialog()
            .file()
            .set_title("Choose your connected iPod drive folder")
            .blocking_pick_folder()
        else {
            return Ok(None);
        };
        let path = folder.into_path().map_err(|e| e.to_string())?;
        let scan = scan_ipod_root(&path).map_err(|e| e.to_string())?;
        Ok(Some(scan.summary()))
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn scan_ipod_drive(root: String) -> Result<IpodScan, String> {
    tauri::async_runtime::spawn_blocking(move || {
        scan_ipod_root(Path::new(&root)).map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn eject_ipod_drive(root: String) -> Result<String, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        core_eject_drive(Path::new(&root)).map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub fn cancel_store_task(state: State<'_, StoreTaskState>) {
    state.cancel.store(true, Ordering::Release);
}

#[tauri::command]
pub fn cached_firmware_status(app: AppHandle) -> Result<CachedFirmwareStatus, String> {
    let fw_dir = app
        .path()
        .app_data_dir()
        .map_err(|e| e.to_string())?
        .join("firmware");
    Ok(CachedFirmwareStatus {
        has_ipsw: fw_dir.join("iPod_38.2.0.5.ipsw").is_file(),
        has_decrypted_osos: fw_dir.join("osos-2.0.5.bin").is_file(),
    })
}

#[tauri::command]
pub async fn apply_store_changes(
    state: State<'_, StoreTaskState>,
    root: String,
    actions: Vec<StoreAction>,
    on_event: Channel<ProgressEvent>,
    catalog_url: Option<String>,
    extra_catalog_urls: Option<Vec<String>>,
) -> Result<ApplyReport, String> {
    let cancel = state.cancel.clone();
    cancel.store(false, Ordering::Release);
    let url = catalog_url.unwrap_or_else(|| DEFAULT_CATALOG_URL.to_string());
    let extras = extra_catalog_urls.unwrap_or_default();
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let _ = on_event.send(ProgressEvent {
            step: "catalog".into(),
            detail: "Fetching catalog from GitHub".into(),
            completed: 0,
            total: actions.len() as u64,
        });
        let catalog = fetch_merged_catalog(&url, &extras).map_err(|e| e.to_string())?;
        let client = build_http_client()?;
        apply_store_actions_with_progress(
            Path::new(&root),
            &catalog,
            &actions,
            |asset_url| http_download_verified(&client, asset_url, None, asset_url),
            |ev| {
                let _ = on_event.send(ev);
            },
            || cancel.load(Ordering::Acquire),
        )
        .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

fn fetch_companion_recipe(catalog: &Catalog) -> Result<(Vec<u8>, Vec<u8>), String> {
    let comp_json_meta = catalog
        .firmware
        .files
        .get("companion.json")
        .ok_or("Catalog missing companion.json")?;
    let comp_data_meta = catalog
        .firmware
        .files
        .get("companion.data")
        .ok_or("Catalog missing companion.data")?;
    let client = build_http_client()?;
    let comp_json = http_download_verified(
        &client,
        &comp_json_meta.url,
        Some(&comp_json_meta.sha256),
        "companion.json",
    )
    .map_err(|e| e.to_string())?;
    let comp_data = http_download_verified(
        &client,
        &comp_data_meta.url,
        Some(&comp_data_meta.sha256),
        "companion.data",
    )
    .map_err(|e| e.to_string())?;
    Ok((comp_json, comp_data))
}

fn try_assemble_companion_from_cache(
    app: &AppHandle,
    catalog: &Catalog,
    osos_bytes: &[u8],
) -> Option<Vec<u8>> {
    let data_dir = app.path().app_data_dir().ok()?;
    let fw_dir = data_dir.join("firmware");
    let ipsw_path = fw_dir.join("iPod_38.2.0.5.ipsw");
    let aupd_path = fw_dir.join("aupd-2.0.5.bin");
    if !ipsw_path.is_file() || !aupd_path.is_file() {
        return None;
    }
    let backups = collect_nor_backups(&data_dir);
    if backups.len() != 1 {
        return None;
    }
    let nor_bytes = fs::read(&backups[0].path).ok()?;
    let aupd_bytes = fs::read(&aupd_path).ok()?;
    let ipsw = reprise_bundle::preparation::Ipsw::load(&ipsw_path).ok()?;
    let prepared =
        reprise_bundle::preparation::PreparedInputs::from_plaintext(&ipsw, osos_bytes, &aupd_bytes)
            .ok()?;
    let (comp_json, comp_data) = fetch_companion_recipe(catalog).ok()?;
    let tmp = std::env::temp_dir().join(format!(
        "revisionos-companion-{}",
        std::process::id()
    ));
    let _ = fs::remove_dir_all(&tmp);
    prepared.write(&tmp).ok()?;
    let assembled = reprise_bundle::assembly::assemble_local_companion(
        &comp_json,
        &comp_data,
        &tmp,
        &nor_bytes,
    )
    .ok();
    let _ = fs::remove_dir_all(&tmp);
    assembled
}

#[tauri::command]
pub async fn disk_mode_upgrade_firmware(
    app: AppHandle,
    state: State<'_, StoreTaskState>,
    root: String,
    on_event: Channel<ProgressEvent>,
    catalog_url: Option<String>,
) -> Result<(), String> {
    let cancel = state.cancel.clone();
    cancel.store(false, Ordering::Release);
    let url = catalog_url.unwrap_or_else(|| DEFAULT_CATALOG_URL.to_string());
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        const TOTAL: u64 = 5;
        let emit = |step: &str, detail: &str, completed: u64| {
            let _ = on_event.send(ProgressEvent {
                step: step.into(),
                detail: detail.into(),
                completed,
                total: TOTAL,
            });
        };
        let check_cancel = || -> Result<(), String> {
            if cancel.load(Ordering::Acquire) {
                Err("Operation cancelled by user.".into())
            } else {
                Ok(())
            }
        };

        check_cancel()?;
        emit("catalog", "Fetching RevisionOS catalog from GitHub...", 0);
        let catalog = fetch_merged_catalog(&url, &[]).map_err(|e| e.to_string())?;

        check_cancel()?;
        emit(
            "recipe",
            "Downloading RevisionOS core patch recipe (firmware.json & firmware.data)...",
            1,
        );
        let (fw_json, fw_data) = fetch_firmware_recipe(&catalog)?;

        check_cancel()?;
        emit("recover", "Locating or recovering Apple 2.0.5 firmware base...", 2);
        let osos_bytes = load_or_reconstruct_osos(&app, Some(Path::new(&root)), &fw_json)?;

        check_cancel()?;
        emit("assemble", "Assembling RevisionOS revision.bin (~10 MiB)...", 3);
        let mut inputs = BTreeMap::new();
        inputs.insert("osos".to_string(), osos_bytes.as_slice());
        let revision_bin =
            assemble_recipe(&fw_json, &fw_data, &inputs).map_err(|e| e.to_string())?;
        let loader_bin = try_assemble_companion_from_cache(&app, &catalog, &osos_bytes);

        check_cancel()?;
        emit(
            "write",
            if loader_bin.is_some() {
                "Writing /Revision/Firmware/revision.bin and loader.bin to iPod..."
            } else {
                "Writing /Revision/Firmware/revision.bin to iPod and verifying checksums..."
            },
            4,
        );
        core_upgrade_firmware(Path::new(&root), &revision_bin, loader_bin.as_deref())
            .map_err(|e| e.to_string())?;
        emit("complete", "Core firmware update complete.", 5);
        Ok(())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn import_decrypted_osos(
    app: AppHandle,
    catalog_url: Option<String>,
) -> Result<CachedFirmwareStatus, String> {
    let url = catalog_url.unwrap_or_else(|| DEFAULT_CATALOG_URL.to_string());
    tauri::async_runtime::spawn_blocking(move || {
        let Some(file) = app
            .dialog()
            .file()
            .set_title("Choose decrypted Apple 2.0.5 firmware (osos.bin or revision.bin)")
            .add_filter("Firmware binary", &["bin"])
            .blocking_pick_file()
        else {
            return cached_firmware_status(app);
        };
        let path = file.into_path().map_err(|e| e.to_string())?;
        if fs::metadata(&path).map_err(|e| e.to_string())?.len() > 32 * 1024 * 1024 {
            return Err("Firmware binary exceeds 32 MiB.".into());
        }
        let bytes = fs::read(&path).map_err(|e| e.to_string())?;
        let catalog = fetch_merged_catalog(&url, &[]).map_err(|e| e.to_string())?;
        let fw_json_meta = catalog
            .firmware
            .files
            .get("firmware.json")
            .ok_or("Catalog missing firmware.json")?;
        let client = build_http_client()?;
        let fw_json = http_download_verified(
            &client,
            &fw_json_meta.url,
            Some(&fw_json_meta.sha256),
            "firmware.json",
        )
        .map_err(|e| e.to_string())?;
        let osos = validate_or_reconstruct_osos(&fw_json, &bytes).map_err(|e| {
            format!(
                "Selected file is neither Apple 2.0.5 osos.bin nor a recoverable RevisionOS revision.bin: {e}"
            )
        })?;
        cache_osos_bytes(&app, &osos)?;
        cached_firmware_status(app)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn disk_mode_uninstall(root: String, keep_user_data: bool) -> Result<UninstallReport, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        core_uninstall(Path::new(&root), keep_user_data).map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn migrate_ipod_drive(
    app: AppHandle,
    state: State<'_, StoreTaskState>,
    root: String,
    options: MigrationOptions,
    on_event: Channel<ProgressEvent>,
    catalog_url: Option<String>,
    extra_catalog_urls: Option<Vec<String>>,
) -> Result<MigrationReport, String> {
    let cancel = state.cancel.clone();
    cancel.store(false, Ordering::Release);
    let url = catalog_url.unwrap_or_else(|| DEFAULT_CATALOG_URL.to_string());
    let extras = extra_catalog_urls.unwrap_or_default();
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let _ = on_event.send(ProgressEvent {
            step: "catalog".into(),
            detail: "Fetching catalog from GitHub".into(),
            completed: 0,
            total: 5,
        });
        let catalog = fetch_merged_catalog(&url, &extras).map_err(|e| e.to_string())?;
        let client = build_http_client()?;
        let revola_bin = if options.upgrade_firmware {
            let (fw_json, fw_data) = fetch_firmware_recipe(&catalog)?;
            let osos_bytes = load_or_reconstruct_osos(&app, Some(Path::new(&root)), &fw_json)?;
            let _ = on_event.send(ProgressEvent {
                step: "assemble".into(),
                detail: "Assembling RevisionOS core from Apple 2.0.5 firmware".into(),
                completed: 1,
                total: 5,
            });
            let mut inputs = BTreeMap::new();
            inputs.insert("osos".to_string(), osos_bytes.as_slice());
            Some(assemble_recipe(&fw_json, &fw_data, &inputs).map_err(|e| e.to_string())?)
        } else {
            None
        };
        migrate_to_revisionos_with_progress(
            Path::new(&root),
            &catalog,
            revola_bin.as_deref(),
            &options,
            |asset_url| http_download_verified(&client, asset_url, None, asset_url),
            |ev| {
                let _ = on_event.send(ev);
            },
            || cancel.load(Ordering::Acquire),
        )
        .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn list_nor_backups(app: AppHandle) -> Result<Vec<NorBackupEntry>, String> {
    let data_dir = app.path().app_data_dir().map_err(|e| e.to_string())?;
    tauri::async_runtime::spawn_blocking(move || collect_nor_backups(&data_dir))
        .await
        .map_err(|e| e.to_string())
}

fn collect_nor_backups(data_dir: &Path) -> Vec<NorBackupEntry> {
    let mut backups = Vec::new();
    let mut seen = std::collections::HashSet::new();
    for root in [data_dir.join("backups"), data_dir.to_path_buf()] {
        let Ok(devices) = fs::read_dir(&root) else {
            continue;
        };
        for dev in devices.flatten() {
            let nor_dir = dev.path().join("nor");
            let Ok(hashes) = fs::read_dir(&nor_dir) else {
                continue;
            };
            for h in hashes.flatten() {
                let nor_file = h.path().join("nor.bin");
                if let Ok(meta) = fs::metadata(&nor_file) {
                    if meta.is_file() && seen.insert(nor_file.clone()) {
                        backups.push(NorBackupEntry {
                            device_dir: dev.file_name().to_string_lossy().into_owned(),
                            sha256: h.file_name().to_string_lossy().into_owned(),
                            path: nor_file.to_string_lossy().into_owned(),
                            bytes: meta.len(),
                        });
                    }
                }
            }
        }
    }
    backups
}

#[tauri::command]
pub async fn open_backups_folder(app: AppHandle) -> Result<(), String> {
    let dir: PathBuf = app.path().app_data_dir().map_err(|e| e.to_string())?;
    fs::create_dir_all(&dir).map_err(|e| e.to_string())?;
    app.opener()
        .open_path(dir.to_string_lossy(), None::<&str>)
        .map_err(|e| e.to_string())
}

