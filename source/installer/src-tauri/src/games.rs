mod authorization;
mod inventory;
mod manifest;

#[cfg(test)]
mod tests;

pub use authorization::GameAuthorizationStatus;

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    collections::{HashMap, HashSet},
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
};
use tauri::{ipc::Channel, AppHandle, Manager, State};
use tauri_plugin_dialog::DialogExt;
use tauri_plugin_opener::OpenerExt;
use zip::ZipArchive;

use inventory::{
    ensure_no_symlink_components, find_child_ci_no_symlink, index_dir_bundle, index_zip_archive,
    is_archive_path, read_file_bounded, BundleInventory, EntryLocator, InventorySource,
    MAX_AGGREGATE_PREVIEW_BYTES, MAX_MANIFEST_BYTES, MAX_WALK_DEPTH,
};
use manifest::{
    is_safe_guid, looks_like_apple_game, normalize_guid, parse_manifest, validate_against_inventory,
};

const SPACE_MARGIN_BYTES: u64 = 4 * 1024 * 1024;
const COPY_BUF_LEN: usize = 64 * 1024;
const PROGRESS_STEP_BYTES: u64 = 128 * 1024;
const STAGE_PREFIX: &str = ".rv-game-stage-";

#[derive(Default)]
pub struct GamesState {
    pub running: AtomicBool,
    cancel: Arc<AtomicBool>,
}

struct RunningGuard<'a>(&'a AtomicBool);

impl Drop for RunningGuard<'_> {
    fn drop(&mut self) {
        self.0.store(false, Ordering::Release);
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct GameProgress {
    pub name: String,
    pub done: u64,
    pub total: u64,
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
pub struct Game {
    pub guid: String,
    pub name: String,
    pub version: String,
    pub bytes: u64,
    pub allocated_bytes: Option<u64>,
    pub cover: Option<String>,
    pub screenshots: Vec<String>,
    pub blocked: Option<String>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct GameLibrary {
    pub review_id: String,
    pub installed: Vec<Game>,
    pub available: Vec<Game>,
    pub warnings: Vec<String>,
    pub authorization_present: bool,
    pub free_bytes: Option<u64>,
    pub space_margin: u64,
}

#[derive(Clone, Debug)]
struct DiscoveredBundle {
    manifest_hash: [u8; 32],
    game: Game,
    inventory: BundleInventory,
}

#[tauri::command]
pub async fn pick_game_sources(app: AppHandle, folders: bool) -> Vec<String> {
    tauri::async_runtime::spawn_blocking(move || {
        let picked = if folders {
            app.dialog()
                .file()
                .set_title("Choose iPod game folders")
                .blocking_pick_folders()
        } else {
            app.dialog()
                .file()
                .set_title("Choose iPod game archives (.ipg / .zip)")
                .add_filter("iPod Games", &["ipg", "zip"])
                .blocking_pick_files()
        };
        let Some(items) = picked else {
            return Vec::new();
        };
        items
            .into_iter()
            .filter_map(|p| p.into_path().ok())
            .map(|p| p.to_string_lossy().into_owned())
            .collect()
    })
    .await
    .unwrap_or_default()
}

#[tauri::command]
pub async fn scan_games(root: String, paths: Vec<String>) -> Result<GameLibrary, String> {
    tauri::async_runtime::spawn_blocking(move || scan_games_inner(&root, &paths))
        .await
        .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn install_games(
    app: AppHandle,
    root: String,
    paths: Vec<String>,
    selected: Vec<String>,
    review_id: String,
    on_event: Channel<GameProgress>,
    state: State<'_, GamesState>,
) -> Result<Vec<String>, String> {
    if state
        .running
        .compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
        .is_err()
    {
        return Err("A game installation is already in progress.".to_string());
    }
    state.cancel.store(false, Ordering::Release);
    let _guard = RunningGuard(&state.running);
    let cancel = Arc::clone(&state.cancel);
    let backups_root = game_backups_root(&app)?;

    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::GAME_INSTALL
            .try_write()
            .map_err(|_| "Another iPod operation is running. Wait for it to finish.".to_string())?;
        install_games_inner(
            &root,
            &paths,
            &selected,
            &review_id,
            &backups_root,
            &cancel,
            |progress| {
                let _ = on_event.send(progress);
            },
        )
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub fn cancel_games(state: State<'_, GamesState>) {
    state.cancel.store(true, Ordering::Release);
}

#[tauri::command]
pub async fn game_authorization_status(
    app: AppHandle,
    root: String,
) -> Result<GameAuthorizationStatus, String> {
    let backups_root = game_backups_root(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        authorization::authorization_status(&backups_root, &root)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn backup_game_data(
    app: AppHandle,
    root: String,
    review_id: String,
    paths: Vec<String>,
    stage: String,
) -> Result<GameAuthorizationStatus, String> {
    let backups_root = game_backups_root(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::GAME_INSTALL
            .try_write()
            .map_err(|_| "Another iPod operation is running. Wait for it to finish.".to_string())?;
        backup_game_data_inner(&backups_root, &root, &review_id, &paths, &stage)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn set_game_protection(
    app: AppHandle,
    root: String,
    review_id: String,
    paths: Vec<String>,
    readonly: bool,
) -> Result<GameAuthorizationStatus, String> {
    let backups_root = game_backups_root(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::GAME_INSTALL
            .try_write()
            .map_err(|_| "Another iPod operation is running. Wait for it to finish.".to_string())?;
        set_game_protection_inner(&backups_root, &root, &review_id, &paths, readonly)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn open_game_backups(app: AppHandle) -> Result<(), String> {
    let dir = game_backups_root(&app)?;
    authorization::ensure_private_dir(&dir)?;
    app.opener()
        .open_path(dir.to_string_lossy(), None::<&str>)
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn open_game_guide(app: AppHandle) -> Result<(), String> {
    app.opener()
        .open_url(authorization::GAME_GUIDE_URL, None::<&str>)
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn pick_game_auth_source(app: AppHandle) -> Option<String> {
    tauri::async_runtime::spawn_blocking(move || {
        app.dialog()
            .file()
            .set_title("Choose source IC-Info.sidb file")
            .add_filter("IC-Info authorization file", &["sidb"])
            .blocking_pick_file()
            .and_then(|p| p.into_path().ok())
            .map(|p| p.to_string_lossy().into_owned())
    })
    .await
    .ok()
    .flatten()
}

#[tauri::command]
pub async fn import_game_auth_source(
    app: AppHandle,
    root: String,
    path: String,
    guid: Option<String>,
) -> Result<GameAuthorizationStatus, String> {
    let backups_root = game_backups_root(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        let sidb_path = Path::new(&path);
        if !sidb_path.is_file() {
            return Err(format!("Expected a file at {path}"));
        }
        let bytes = fs::read(sidb_path).map_err(|e| format!("Failed to read {path}: {e}"))?;
        let auth_dir = authorization::auth_source_dir(&backups_root);
        let meta = authorization::save_auth_source(&auth_dir, &bytes, guid.as_deref())?;
        let mut status = authorization::authorization_status(&backups_root, &root)?;
        status.last_transfer_summary = Some(format!(
            "Loaded source IC-Info.sidb ({} accounts, {} keys).",
            meta.accounts, meta.keys
        ));
        Ok(status)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn authorize_ipod_games(
    app: AppHandle,
    root: String,
    review_id: String,
    paths: Vec<String>,
    destination_guid: Option<String>,
) -> Result<GameAuthorizationStatus, String> {
    let backups_root = game_backups_root(&app)?;
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::GAME_INSTALL
            .try_write()
            .map_err(|_| "Another iPod operation is running. Wait for it to finish.".to_string())?;
        let (ipod_ctrl, target) = verify_review_binding(&root, &paths, &review_id)?;
        let auth_dir = authorization::auth_source_dir(&backups_root);
        authorization::try_auto_import_auth_source_from_paths(&auth_dir, &paths);
        let summary = authorization::authorize_ipod_ic_info(
            &backups_root,
            &auth_dir,
            Path::new(root.trim()),
            &ipod_ctrl,
            target,
            destination_guid.as_deref(),
        )?;
        let mut status = authorization::authorization_status(&backups_root, &root)?;
        status.last_transfer_summary = Some(summary);
        Ok(status)
    })
    .await
    .map_err(|e| e.to_string())?
}

fn game_backups_root(app: &AppHandle) -> Result<PathBuf, String> {
    app.path()
        .app_data_dir()
        .map(|dir| dir.join("game-backups"))
        .map_err(|e| e.to_string())
}

fn verify_review_binding(
    root: &str,
    paths: &[String],
    review_id: &str,
) -> Result<(PathBuf, [u8; 32]), String> {
    let trimmed_root = root.trim();
    if trimmed_root.is_empty() {
        return Err("Select an iPod drive first.".to_string());
    }
    let root_path = Path::new(trimmed_root);
    validate_real_dir(root_path, "iPod root folder")?;

    let ipod_ctrl = find_child_ci_no_symlink(root_path, "iPod_Control")?
        .ok_or_else(|| "Selected folder does not contain iPod_Control.".to_string())?;
    let target = target_identity(&ipod_ctrl)?
        .ok_or_else(|| "Choose the mounted iPod, not a game collection folder.".to_string())?;

    let mut occupied = HashSet::new();
    let mut scan_warnings = Vec::new();
    let mut zero_budget = 0usize;
    if let Some(games_ro) = find_child_ci_no_symlink(&ipod_ctrl, "Games_RO")? {
        validate_real_dir(&games_ro, "Games_RO")?;
        scan_installed_games(&games_ro, &mut occupied, None, &mut scan_warnings)?;
    }
    let discovered = discover_sources(paths, &occupied, &mut zero_budget, &mut scan_warnings);
    if review_fingerprint(&target, &discovered) != review_id {
        return Err(
            "The iPod or game files changed. Refresh and review the selection again.".into(),
        );
    }

    Ok((ipod_ctrl, target))
}

fn backup_game_data_inner(
    backups_root: &Path,
    root: &str,
    review_id: &str,
    paths: &[String],
    stage: &str,
) -> Result<GameAuthorizationStatus, String> {
    let (ipod_ctrl, target) = verify_review_binding(root, paths, review_id)?;
    let snapshot_path = authorization::create_verified_backup(backups_root, &ipod_ctrl, target, stage)?;
    let mut status = authorization::authorization_status(backups_root, root)?;
    status.backup_path = Some(snapshot_path.to_string_lossy().into_owned());
    Ok(status)
}

fn set_game_protection_inner(
    backups_root: &Path,
    root: &str,
    review_id: &str,
    paths: &[String],
    readonly: bool,
) -> Result<GameAuthorizationStatus, String> {
    let (ipod_ctrl, target) = verify_review_binding(root, paths, review_id)?;
    authorization::set_ic_info_readonly(backups_root, &ipod_ctrl, target, readonly)?;
    authorization::authorization_status(backups_root, root)
}

fn scan_games_inner(root: &str, paths: &[String]) -> Result<GameLibrary, String> {
    let mut warnings = Vec::new();
    let mut installed = Vec::new();
    let mut occupied = HashSet::new();
    let mut authorization_present = false;
    let mut free_bytes = None;
    let mut cluster_bytes = None;
    let mut target = None;
    let mut preview_budget = MAX_AGGREGATE_PREVIEW_BYTES;

    let trimmed_root = root.trim();
    if !trimmed_root.is_empty() {
        let root_path = Path::new(trimmed_root);
        validate_real_dir(root_path, "iPod root folder")?;
        free_bytes = fs2::available_space(root_path).ok();
        cluster_bytes = Some(cluster_size(root_path));
        if let Some(ipod_ctrl) = find_child_ci_no_symlink(root_path, "iPod_Control")? {
            validate_real_dir(&ipod_ctrl, "iPod_Control")?;
            authorization_present = detect_authorization(&ipod_ctrl)?;
            target = target_identity(&ipod_ctrl)?;
            if target.is_none() {
                warnings.push(
                    "Choose a mounted iPod with an iTunes or Device folder to install games."
                        .into(),
                );
            }
            for entry in fs::read_dir(&ipod_ctrl).map_err(|e| e.to_string())? {
                let entry = entry.map_err(|e| e.to_string())?;
                if entry
                    .file_name()
                    .to_string_lossy()
                    .starts_with(STAGE_PREFIX)
                {
                    warnings.push(format!("Possible interrupted copy at {}. It is outside Games_RO. Retry missing games after checking free space.", entry.path().display()));
                }
            }
            if let Some(games_ro) = find_child_ci_no_symlink(&ipod_ctrl, "Games_RO")? {
                validate_real_dir(&games_ro, "Games_RO")?;
                installed = scan_installed_games(
                    &games_ro,
                    &mut occupied,
                    Some(&mut preview_budget),
                    &mut warnings,
                )?;
            }
        } else {
            warnings.push(
                "This drive has no iPod_Control folder. Choose the iPod root to install games."
                    .into(),
            );
        }
    }

    let discovered = discover_sources(paths, &occupied, &mut preview_budget, &mut warnings);
    let review_id = target
        .map(|id| review_fingerprint(&id, &discovered))
        .unwrap_or_default();
    let available = discovered
        .into_iter()
        .map(|mut bundle| {
            bundle.game.allocated_bytes =
                cluster_bytes.map(|size| allocation(&bundle.inventory, size));
            bundle.game
        })
        .collect();

    Ok(GameLibrary {
        review_id,
        installed,
        available,
        warnings,
        authorization_present,
        free_bytes,
        space_margin: SPACE_MARGIN_BYTES,
    })
}

// Detect changes to the selected mount and the reviewed package layout without
// reading the authorization file or sending device identifiers to the frontend.
fn target_identity(control: &Path) -> Result<Option<[u8; 32]>, String> {
    validate_real_dir(control, "iPod_Control")?;
    let mut hash = Sha256::new();
    hash.update(control.as_os_str().as_encoded_bytes());
    let meta = fs::symlink_metadata(control).map_err(|e| e.to_string())?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::MetadataExt;
        hash.update(meta.dev().to_le_bytes());
        hash.update(meta.ino().to_le_bytes());
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        hash.update(meta.creation_time().to_le_bytes());
    }
    let itunes = find_child_ci_no_symlink(control, "iTunes")?;
    if let Some(path) = &itunes {
        validate_real_dir(path, "iTunes")?;
    }
    if let Some(device) = find_child_ci_no_symlink(control, "Device")? {
        validate_real_dir(&device, "Device")?;
        for name in ["SysInfo", "SysInfoExtended"] {
            if let Some(path) = find_child_ci_no_symlink(&device, name)? {
                hash.update(name.as_bytes());
                hash.update(read_file_bounded(&path, MAX_MANIFEST_BYTES)?);
            }
        }
    } else if itunes.is_none() {
        return Ok(None);
    }
    Ok(Some(hash.finalize().into()))
}

fn review_fingerprint(target: &[u8; 32], bundles: &[DiscoveredBundle]) -> String {
    let mut hash = Sha256::new();
    hash.update(target);
    for bundle in bundles {
        hash.update(bundle.manifest_hash);
        for entry in &bundle.inventory.entries {
            hash.update(entry.rel_path.as_bytes());
            hash.update([0]);
            hash.update(entry.size.to_le_bytes());
        }
    }
    format!("{:x}", hash.finalize())
}

fn install_games_inner<P>(
    root: &str,
    paths: &[String],
    selected: &[String],
    review_id: &str,
    backups_root: &Path,
    cancel: &AtomicBool,
    mut on_progress: P,
) -> Result<Vec<String>, String>
where
    P: FnMut(GameProgress),
{
    let trimmed_root = root.trim();
    if trimmed_root.is_empty() {
        return Err("Select an iPod drive before installing games.".to_string());
    }
    let root_path = Path::new(trimmed_root);
    validate_real_dir(root_path, "iPod root folder")?;

    let ipod_ctrl = find_child_ci_no_symlink(root_path, "iPod_Control")?
        .ok_or_else(|| "Selected folder does not contain iPod_Control.".to_string())?;
    let target = target_identity(&ipod_ctrl)?
        .ok_or_else(|| "Choose the mounted iPod, not a game collection folder.".to_string())?;
    let games_ro = find_child_ci_no_symlink(&ipod_ctrl, "Games_RO")?;

    let mut wanted = Vec::new();
    let mut seen_wanted = HashSet::new();
    for guid in selected {
        let norm = normalize_guid(guid);
        if !norm.is_empty() && seen_wanted.insert(norm.clone()) {
            wanted.push(norm);
        }
    }
    if wanted.is_empty() {
        return Ok(Vec::new());
    }

    let mut occupied = HashSet::new();
    let mut scan_warnings = Vec::new();
    let mut zero_budget = 0usize;
    if let Some(dir) = &games_ro {
        validate_real_dir(dir, "Games_RO")?;
        scan_installed_games(dir, &mut occupied, None, &mut scan_warnings)?;
    }

    let discovered = discover_sources(paths, &occupied, &mut zero_budget, &mut scan_warnings);
    if review_fingerprint(&target, &discovered) != review_id {
        return Err(
            "The iPod or game files changed. Refresh and review the selection again.".into(),
        );
    }
    let mut by_guid: HashMap<String, Vec<DiscoveredBundle>> = HashMap::new();
    for item in discovered {
        by_guid
            .entry(item.game.guid.clone())
            .or_default()
            .push(item);
    }

    let granularity = cluster_size(root_path);

    let mut plan = Vec::with_capacity(wanted.len());
    let mut total_bytes = 0u64;
    let mut allocated_bytes = 0u64;

    for guid in &wanted {
        let Some(matches) = by_guid.get(guid) else {
            return Err(format!(
                "Selected game {guid} was not found in the current sources."
            ));
        };
        if matches.len() > 1 {
            return Err(format!("Ambiguous duplicate sources for game {guid}."));
        }
        let bundle = &matches[0];
        if let Some(reason) = &bundle.game.blocked {
            return Err(format!(
                "Cannot install {} ({guid}): {reason}",
                bundle.game.name
            ));
        }
        if !is_safe_guid(guid) {
            return Err(format!("Unsafe game GUID: {guid}"));
        }
        if occupied.contains(guid) {
            return Err(format!("Game {guid} already exists on the iPod."));
        }
        total_bytes = total_bytes
            .checked_add(bundle.game.bytes)
            .ok_or_else(|| "Total installation size overflow.".to_string())?;
        allocated_bytes =
            allocated_bytes.saturating_add(allocation(&bundle.inventory, granularity));
        plan.push(bundle);
    }

    let available = fs2::available_space(root_path)
        .map_err(|e| format!("Failed to check free space on iPod: {e}"))?;
    check_space(allocated_bytes, available)?;
    if cancel.load(Ordering::Acquire) {
        return Err("Game installation cancelled.".into());
    }
    if target_identity(&ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed. Refresh and try again.".into());
    }
    for name in ["GameData_RW", "GameStats_WO"] {
        if let Some(dir) = find_child_ci_no_symlink(&ipod_ctrl, name)? {
            validate_real_dir(&dir, name)?;
        }
    }
    // Always capture a verified local snapshot before any write to the iPod drive.
    authorization::create_verified_backup(backups_root, &ipod_ctrl, target, "pre-install")?;
    // Auto-authorize games natively (no VM) if a source IC-Info.sidb is cached or inside the
    // dropped archive/folder and the iPod's FireWire GUID is known.
    let auth_dir = authorization::auth_source_dir(backups_root);
    authorization::try_auto_import_auth_source_from_paths(&auth_dir, paths);
    if authorization::load_auth_source_meta(&auth_dir).is_some()
        && revisionos_core::music_sync::hash58::read_firewire_guid_from_ipod(root_path).is_some()
    {
        authorization::authorize_ipod_ic_info(
            backups_root,
            &auth_dir,
            root_path,
            &ipod_ctrl,
            target,
            None,
        )?;
    }
    let games_ro = ensure_ipod_subdir(&ipod_ctrl, "Games_RO")?;
    ensure_ipod_subdir(&ipod_ctrl, "GameData_RW")?;
    ensure_ipod_subdir(&ipod_ctrl, "GameStats_WO")?;
    let mut installed_guids = Vec::with_capacity(plan.len());

    let mut done_bytes = 0u64;

    for bundle in plan {
        if cancel.load(Ordering::Acquire) {
            return Err("Game installation cancelled.".to_string());
        }

        let guid = &bundle.game.guid;
        revalidate_destination(&ipod_ctrl, &games_ro, guid, target)?;
        revalidate_source(&bundle.inventory.source)?;

        // Stage inside iPod_Control (same volume, outside Games_RO) so no partial
        // Manifest.plist is ever visible in Games_RO and TempDir cleans up on drop.
        let temp_dir = tempfile::Builder::new()
            .prefix(STAGE_PREFIX)
            .tempdir_in(&ipod_ctrl)
            .map_err(|e| format!("Failed to create staging directory for {guid}: {e}"))?;
        let stage_dir = temp_dir.path().join(guid);
        fs::create_dir(&stage_dir)
            .map_err(|e| format!("Failed to create bundle staging folder for {guid}: {e}"))?;

        on_progress(GameProgress {
            name: bundle.game.name.clone(),
            done: done_bytes,
            total: total_bytes,
        });

        stage_inventory(
            &bundle.inventory,
            &stage_dir,
            cancel,
            &bundle.game.name,
            &mut done_bytes,
            total_bytes,
            &mut on_progress,
        )?;

        if cancel.load(Ordering::Acquire) {
            return Err("Game installation cancelled.".to_string());
        }
        revalidate_destination(&ipod_ctrl, &games_ro, guid, target)?;

        let manifest = &bundle.inventory.entries[bundle.inventory.manifest_entry_idx];
        verify_readback_hash(
            &stage_dir.join(&manifest.rel_path),
            &bundle.manifest_hash,
            "Manifest.plist",
        )?;
        let final_dir = games_ro.join(guid);
        fs::rename(&stage_dir, &final_dir)
            .map_err(|e| format!("Failed to publish game {guid}: {e}"))?;
        installed_guids.push(guid.clone());
    }

    on_progress(GameProgress {
        name: "Complete".to_string(),
        done: done_bytes,
        total: total_bytes,
    });

    Ok(installed_guids)
}

fn check_space(allocated_bytes: u64, available: u64) -> Result<(), String> {
    let required = allocated_bytes.saturating_add(SPACE_MARGIN_BYTES);
    if available < required {
        return Err(format!(
            "Not enough free space on iPod: need {} bytes (including cluster rounding and safety margin), have {} bytes.",
            required, available
        ));
    }

    Ok(())
}

fn validate_real_dir(path: &Path, label: &str) -> Result<(), String> {
    ensure_no_symlink_components(path)?;
    let meta = fs::symlink_metadata(path).map_err(|e| {
        format!(
            "{label} does not exist or cannot be read ({}): {e}",
            path.display()
        )
    })?;
    if meta.file_type().is_symlink() {
        return Err(format!(
            "{label} must not be a symbolic link: {}",
            path.display()
        ));
    }
    if !meta.file_type().is_dir() {
        return Err(format!("{label} is not a directory: {}", path.display()));
    }
    Ok(())
}

fn ensure_ipod_subdir(ipod_ctrl: &Path, name: &str) -> Result<PathBuf, String> {
    if let Some(existing) = find_child_ci_no_symlink(ipod_ctrl, name)? {
        validate_real_dir(&existing, name)?;
        return Ok(existing);
    }
    let target = ipod_ctrl.join(name);
    fs::create_dir(&target).map_err(|e| format!("Failed to create {name} directory: {e}"))?;
    Ok(target)
}

fn revalidate_destination(
    ipod_ctrl: &Path,
    games_ro: &Path,
    guid: &str,
    target: [u8; 32],
) -> Result<(), String> {
    if target_identity(ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed. Refresh and try again.".into());
    }
    validate_real_dir(games_ro, "Games_RO")?;
    if find_child_ci_no_symlink(games_ro, guid)?.is_some() {
        return Err(format!("Destination already exists for {guid}."));
    }
    Ok(())
}

fn revalidate_source(source: &InventorySource) -> Result<(), String> {
    match source {
        InventorySource::Dir(dir) => validate_real_dir(dir, "Source bundle directory"),
        InventorySource::Zip { archive } => {
            ensure_no_symlink_components(archive)?;
            let meta = fs::symlink_metadata(archive)
                .map_err(|e| format!("Source archive disappeared ({}): {e}", archive.display()))?;
            if meta.file_type().is_symlink() || !meta.file_type().is_file() {
                return Err(format!(
                    "Source archive is not a regular file: {}",
                    archive.display()
                ));
            }
            Ok(())
        }
    }
}

/// Presence of the file does not establish authorization for any game.
fn detect_authorization(ipod_ctrl: &Path) -> Result<bool, String> {
    let Some(itunes) = find_child_ci_no_symlink(ipod_ctrl, "iTunes")? else {
        return Ok(false);
    };
    let itunes_meta = fs::symlink_metadata(&itunes)
        .map_err(|e| format!("Failed to stat {}: {e}", itunes.display()))?;
    if !itunes_meta.file_type().is_dir() {
        return Ok(false);
    }
    let Some(sidb) = find_child_ci_no_symlink(&itunes, "IC-Info.sidb")? else {
        return Ok(false);
    };
    let meta = fs::symlink_metadata(&sidb)
        .map_err(|e| format!("Failed to stat {}: {e}", sidb.display()))?;
    Ok(meta.file_type().is_file() && meta.len() > 0)
}

fn scan_installed_games(
    games_ro: &Path,
    occupied: &mut HashSet<String>,
    mut preview_budget: Option<&mut usize>,
    warnings: &mut Vec<String>,
) -> Result<Vec<Game>, String> {
    let rd =
        fs::read_dir(games_ro).map_err(|e| format!("Failed to read Games_RO directory: {e}"))?;
    let mut children = Vec::new();
    for entry_res in rd {
        let entry = entry_res.map_err(|e| format!("Failed to read Games_RO entry: {e}"))?;
        children.push(entry.path());
    }
    children.sort();

    let mut games = Vec::new();
    for path in children {
        let Some(name_os) = path.file_name() else {
            continue;
        };
        let folder_upper = normalize_guid(&name_os.to_string_lossy());
        if !folder_upper.is_empty() {
            occupied.insert(folder_upper);
        }

        let meta = match fs::symlink_metadata(&path) {
            Ok(m) => m,
            Err(e) => {
                warnings.push(format!("Could not stat {}: {e}", path.display()));
                continue;
            }
        };
        if meta.file_type().is_symlink() {
            warnings.push(format!("Skipped symlink in Games_RO: {}", path.display()));
            continue;
        }
        if !meta.file_type().is_dir() {
            continue;
        }

        let manifest_path = match find_child_ci_no_symlink(&path, "Manifest.plist") {
            Ok(Some(p)) => p,
            Ok(None) => {
                if crate::game_catalog::is_classic(&name_os.to_string_lossy()) {
                    warnings.push(format!(
                        "Existing folder {} has no manifest. Its game ID is reserved.",
                        path.display()
                    ));
                }
                continue;
            }
            Err(e) => {
                warnings.push(e);
                continue;
            }
        };
        let manifest = match read_file_bounded(&manifest_path, MAX_MANIFEST_BYTES)
            .and_then(|bytes| parse_manifest(&bytes))
        {
            Ok(m) => m,
            Err(e) => {
                let message = format!("Cannot read the game manifest in {}: {e}", path.display());
                warnings.push(message.clone());
                games.push(Game {
                    name: name_os.to_string_lossy().into_owned(),
                    guid: normalize_guid(&name_os.to_string_lossy()),
                    version: String::new(),
                    bytes: 0,
                    allocated_bytes: None,
                    cover: None,
                    screenshots: Vec::new(),
                    blocked: Some(message),
                });
                continue;
            }
        };

        // Record the manifest GUID as occupied even if the folder was renamed
        // or belongs to an unsigned homebrew app.
        let guid = normalize_guid(&manifest.guid);
        if !guid.is_empty() {
            occupied.insert(guid.clone());
        }

        // The write preflight only needs the occupied identifiers.
        let Some(preview_budget) = preview_budget.as_deref_mut() else {
            continue;
        };
        if !looks_like_apple_game(&manifest) {
            continue;
        }

        let (bytes, cover, screenshots) = match index_dir_bundle(&path) {
            Ok(inv) => {
                let (c, s) = inv.read_previews(preview_budget);
                (inv.total_bytes, c, s)
            }
            Err(e) => {
                warnings.push(format!("Installed game {} has issues: {e}", path.display()));
                (0, None, Vec::new())
            }
        };

        games.push(Game {
            guid,
            name: manifest.name.trim().to_string(),
            version: manifest.version.trim().to_string(),
            bytes,
            allocated_bytes: None,
            cover,
            screenshots,
            blocked: None,
        });
    }

    Ok(games)
}

fn discover_sources(
    paths: &[String],
    occupied: &HashSet<String>,
    preview_budget: &mut usize,
    warnings: &mut Vec<String>,
) -> Vec<DiscoveredBundle> {
    let mut out = Vec::new();

    for raw in paths {
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            continue;
        }
        let path = PathBuf::from(trimmed);
        if let Err(e) = ensure_no_symlink_components(&path) {
            warnings.push(e);
            continue;
        }
        let meta = match fs::symlink_metadata(&path) {
            Ok(m) => m,
            Err(e) => {
                warnings.push(format!("Source path not found ({trimmed}): {e}"));
                continue;
            }
        };
        if meta.file_type().is_symlink() {
            warnings.push(format!("Skipped symlink source: {trimmed}"));
            continue;
        }
        if meta.is_file() {
            if is_archive_path(&path) {
                for inv_res in index_zip_archive(&path, warnings) {
                    handle_indexed_bundle(inv_res, occupied, preview_budget, warnings, &mut out);
                }
            } else {
                warnings.push(format!("Choose .ipg or .zip files. For a .7z collection, extract it and select All iPods. Skipped {trimmed}."));
            }
        } else if meta.is_dir() {
            walk_source_dir(&path, 0, occupied, preview_budget, warnings, &mut out);
        }
    }

    // Block all occurrences of any ambiguous duplicate GUID across sources.
    let mut guid_counts: HashMap<String, usize> = HashMap::new();
    for item in &out {
        *guid_counts.entry(item.game.guid.clone()).or_insert(0) += 1;
    }
    for item in &mut out {
        if guid_counts.get(&item.game.guid).copied().unwrap_or(0) > 1 && item.game.blocked.is_none()
        {
            item.game.blocked = Some("Ambiguous duplicate source for this game GUID.".to_string());
        }
    }

    out
}

fn walk_source_dir(
    dir: &Path,
    depth: usize,
    occupied: &HashSet<String>,
    preview_budget: &mut usize,
    warnings: &mut Vec<String>,
    out: &mut Vec<DiscoveredBundle>,
) {
    if depth > MAX_WALK_DEPTH {
        warnings.push(format!(
            "Folder nested too deeply. Select {} directly.",
            dir.display()
        ));
        return;
    }
    match find_child_ci_no_symlink(dir, "Manifest.plist") {
        Ok(Some(_)) => {
            let inv_res = index_dir_bundle(dir);
            handle_indexed_bundle(inv_res, occupied, preview_budget, warnings, out);
            return;
        }
        Ok(None) => {}
        Err(e) => {
            warnings.push(e);
            return;
        }
    }

    let rd = match fs::read_dir(dir) {
        Ok(r) => r,
        Err(e) => {
            warnings.push(format!("Could not read folder {}: {e}", dir.display()));
            return;
        }
    };
    let mut children = Vec::new();
    for entry_res in rd {
        match entry_res {
            Ok(e) => children.push(e.path()),
            Err(e) => warnings.push(format!("Error reading entry in {}: {e}", dir.display())),
        }
    }
    children.sort();

    for child in children {
        if child
            .file_name()
            .is_some_and(|name| inventory::is_mac_artifact(&name.to_string_lossy()))
        {
            continue;
        }
        let meta = match fs::symlink_metadata(&child) {
            Ok(m) => m,
            Err(e) => {
                warnings.push(format!("Could not stat {}: {e}", child.display()));
                continue;
            }
        };
        if meta.file_type().is_symlink() {
            warnings.push(format!("Skipped symlink: {}", child.display()));
            continue;
        }
        if meta.is_file() && is_archive_path(&child) {
            for inv_res in index_zip_archive(&child, warnings) {
                handle_indexed_bundle(inv_res, occupied, preview_budget, warnings, out);
            }
        } else if meta.is_dir() {
            walk_source_dir(&child, depth + 1, occupied, preview_budget, warnings, out);
        }
    }
}

fn handle_indexed_bundle(
    inv_res: Result<BundleInventory, String>,
    occupied: &HashSet<String>,
    preview_budget: &mut usize,
    warnings: &mut Vec<String>,
    out: &mut Vec<DiscoveredBundle>,
) {
    let inventory = match inv_res {
        Ok(inv) => inv,
        Err(e) => {
            warnings.push(e);
            return;
        }
    };
    let manifest_bytes = match inventory.read_manifest_bytes() {
        Ok(b) => b,
        Err(e) => {
            warnings.push(e);
            return;
        }
    };
    let manifest = match parse_manifest(&manifest_bytes) {
        Ok(m) => m,
        Err(e) => {
            warnings.push(e);
            return;
        }
    };

    // Skip unsigned .eapp / homebrew bundles.
    if !looks_like_apple_game(&manifest) {
        return;
    }

    let guid = normalize_guid(&manifest.guid);
    let blocked = if !is_safe_guid(&guid) {
        Some("Invalid or unsafe game GUID.".to_string())
    } else if !crate::game_catalog::is_classic(&guid) {
        Some("Not a supported iPod Classic 7G game (Video-only or unknown GUID).".to_string())
    } else if occupied.contains(&guid) {
        Some("Already installed on iPod.".to_string())
    } else {
        validate_against_inventory(&manifest, &inventory).err()
    };

    let (cover, screenshots) = inventory.read_previews(preview_budget);
    out.push(DiscoveredBundle {
        manifest_hash: Sha256::digest(&manifest_bytes).into(),
        game: Game {
            guid,
            name: manifest.name.trim().to_string(),
            version: manifest.version.trim().to_string(),
            bytes: inventory.total_bytes,
            allocated_bytes: None,
            cover,
            screenshots,
            blocked,
        },
        inventory,
    });
}

#[allow(clippy::too_many_arguments)]
fn stage_inventory<P>(
    inventory: &BundleInventory,
    stage_dir: &Path,
    cancel: &AtomicBool,
    game_name: &str,
    done_bytes: &mut u64,
    total_bytes: u64,
    on_progress: &mut P,
) -> Result<(), String>
where
    P: FnMut(GameProgress),
{
    let mut zip_handle = match &inventory.source {
        InventorySource::Zip { archive } => {
            let file = File::open(archive)
                .map_err(|e| format!("Failed to open archive {}: {e}", archive.display()))?;
            Some(
                ZipArchive::new(file)
                    .map_err(|e| format!("Invalid ZIP archive {}: {e}", archive.display()))?,
            )
        }
        InventorySource::Dir(_) => None,
    };

    for rel in &inventory.directories {
        if cancel.load(Ordering::Acquire) {
            return Err("Game installation cancelled.".into());
        }
        fs::create_dir_all(stage_dir.join(rel))
            .map_err(|e| format!("Failed to create staged folder {rel}: {e}"))?;
    }

    for entry in &inventory.entries {
        if cancel.load(Ordering::Acquire) {
            return Err("Game installation cancelled.".to_string());
        }
        let dest = stage_dir.join(&entry.rel_path);
        let mut dst_file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&dest)
            .map_err(|e| format!("Failed to create staged file {}: {e}", entry.rel_path))?;

        let max_remaining = entry.size;
        let (copied, expected_hash) = match &entry.locator {
            EntryLocator::Dir(src_path) => {
                ensure_no_symlink_components(src_path)?;
                let meta = fs::symlink_metadata(src_path)
                    .map_err(|e| format!("Failed to stat {}: {e}", src_path.display()))?;
                if meta.file_type().is_symlink() || !meta.file_type().is_file() {
                    return Err(format!(
                        "Refusing to copy non-regular file: {}",
                        entry.rel_path
                    ));
                }
                let mut src_file = File::open(src_path)
                    .map_err(|e| format!("Failed to open {}: {e}", src_path.display()))?;
                copy_and_hash(
                    &mut src_file,
                    &mut dst_file,
                    max_remaining,
                    cancel,
                    game_name,
                    done_bytes,
                    total_bytes,
                    on_progress,
                )?
            }
            EntryLocator::Zip(idx) => {
                let zip = zip_handle
                    .as_mut()
                    .ok_or_else(|| "Missing ZIP handle during staging.".to_string())?;
                let mut zf = zip
                    .by_index(*idx)
                    .map_err(|e| format!("Failed to read ZIP entry {}: {e}", entry.rel_path))?;
                copy_and_hash(
                    &mut zf,
                    &mut dst_file,
                    max_remaining,
                    cancel,
                    game_name,
                    done_bytes,
                    total_bytes,
                    on_progress,
                )?
            }
        };

        if copied != entry.size {
            return Err(format!(
                "Size changed while staging {}: expected {} bytes, copied {} bytes.",
                entry.rel_path, entry.size, copied
            ));
        }
        dst_file
            .sync_data()
            .map_err(|e| format!("Failed to sync {}: {e}", entry.rel_path))?;
        drop(dst_file);

        verify_readback_hash(&dest, &expected_hash, &entry.rel_path)?;
    }

    Ok(())
}

#[allow(clippy::too_many_arguments)]
fn copy_and_hash<R, W, P>(
    reader: &mut R,
    writer: &mut W,
    max_bytes: u64,
    cancel: &AtomicBool,
    game_name: &str,
    done_bytes: &mut u64,
    total_bytes: u64,
    on_progress: &mut P,
) -> Result<(u64, [u8; 32]), String>
where
    R: Read,
    W: Write,
    P: FnMut(GameProgress),
{
    let mut buf = [0u8; COPY_BUF_LEN];
    let mut hasher = Sha256::new();
    let mut copied = 0u64;
    let mut since_emit = 0u64;

    loop {
        if cancel.load(Ordering::Acquire) {
            return Err("Game installation cancelled.".to_string());
        }
        let n = reader
            .read(&mut buf)
            .map_err(|e| format!("Read error while staging: {e}"))?;
        if n == 0 {
            break;
        }
        copied = copied.saturating_add(n as u64);
        if copied > max_bytes {
            return Err(
                "A game file grew during installation. Refresh the sources and try again."
                    .to_string(),
            );
        }
        writer
            .write_all(&buf[..n])
            .map_err(|e| format!("Write error while staging: {e}"))?;
        hasher.update(&buf[..n]);
        *done_bytes = done_bytes.saturating_add(n as u64);
        since_emit = since_emit.saturating_add(n as u64);
        if since_emit >= PROGRESS_STEP_BYTES {
            since_emit = 0;
            on_progress(GameProgress {
                name: game_name.to_string(),
                done: *done_bytes,
                total: total_bytes,
            });
        }
    }
    writer
        .flush()
        .map_err(|e| format!("Flush error while staging: {e}"))?;

    let digest: [u8; 32] = hasher.finalize().into();
    Ok((copied, digest))
}

fn verify_readback_hash(path: &Path, expected: &[u8; 32], rel_path: &str) -> Result<(), String> {
    let mut file = File::open(path)
        .map_err(|e| format!("Failed to reopen staged file {rel_path} for verification: {e}"))?;
    let mut hasher = Sha256::new();
    let mut buf = [0u8; COPY_BUF_LEN];
    loop {
        let n = file
            .read(&mut buf)
            .map_err(|e| format!("Read-back error verifying {rel_path}: {e}"))?;
        if n == 0 {
            break;
        }
        hasher.update(&buf[..n]);
    }
    let actual: [u8; 32] = hasher.finalize().into();
    if &actual != expected {
        return Err(format!(
            "Read-back SHA-256 verification failed for {rel_path}."
        ));
    }
    Ok(())
}

fn cluster_size(root: &Path) -> u64 {
    fs2::allocation_granularity(root)
        .ok()
        .filter(|&g| g > 0)
        .unwrap_or(32 * 1024)
}

fn allocation(inventory: &BundleInventory, granularity: u64) -> u64 {
    let directories = granularity.saturating_mul(inventory.directories.len() as u64 + 1);
    inventory.entries.iter().fold(directories, |sum, entry| {
        sum.saturating_add(rounded_alloc_size(entry.size, granularity))
    })
}

fn rounded_alloc_size(size: u64, granularity: u64) -> u64 {
    if size == 0 {
        return 0;
    }
    let g = granularity.max(1);
    size.div_ceil(g).saturating_mul(g)
}
