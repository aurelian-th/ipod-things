use crate::{
    catalog::{BundleFile, BundleItem, Catalog, ExtensionItem, RepoSourceStatus},
    ipod_drive::{
        files_identical, scan_ipod_root, sha256_hex, DriveError, FirmwareLayout, IpodScan,
    },
};
use semver::Version;
use serde::{Deserialize, Serialize};
use std::{cmp::Ordering, fs, io::Write, path::Path};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum SyncError {
    #[error("Operation cancelled by user")]
    Cancelled,
    #[error("Unknown item id: {0}")]
    UnknownItem(String),
    #[error("Download failed: {0}")]
    Download(String),
    #[error("Checksum mismatch for {name}: expected {expected}, got {actual}")]
    ChecksumMismatch {
        name: String,
        expected: String,
        actual: String,
    },
    #[error("Size mismatch for {name}: expected {expected} bytes, got {actual}")]
    SizeMismatch {
        name: String,
        expected: u64,
        actual: u64,
    },
    #[error("{0}")]
    Drive(#[from] DriveError),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct ProgressEvent {
    pub step: String,
    pub detail: String,
    pub completed: u64,
    pub total: u64,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "status", rename_all = "snake_case")]
pub enum StoreStatus {
    UpToDate { installed: String },
    UpdateAvailable { installed: String, latest: String },
    NotInstalled,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(tag = "action", rename_all = "snake_case")]
pub enum StoreAction {
    InstallExtension {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    UpdateExtension {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    RemoveExtension {
        id: String,
    },
    InstallGame {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    UpdateGame {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    RemoveGame {
        id: String,
    },
    InstallApp {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    UpdateApp {
        id: String,
        #[serde(default)]
        version: Option<String>,
        #[serde(default)]
        source_url: Option<String>,
    },
    RemoveApp {
        id: String,
    },
}

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct ApplyReport {
    pub installed_extensions: Vec<String>,
    pub removed_extensions: Vec<String>,
    pub installed_games: Vec<String>,
    pub removed_games: Vec<String>,
    pub installed_apps: Vec<String>,
    pub removed_apps: Vec<String>,
}

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
pub struct UninstallReport {
    pub removed_paths: Vec<String>,
    pub kept_user_data: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct MigrationOptions {
    pub migrate_games_ro: bool,
    pub cleanup_legacy_bins: bool,
    pub upgrade_firmware: bool,
    pub update_extensions: bool,
}

impl Default for MigrationOptions {
    fn default() -> Self {
        Self {
            migrate_games_ro: true,
            cleanup_legacy_bins: true,
            upgrade_firmware: true,
            update_extensions: true,
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct MigrationReport {
    pub source_layout: FirmwareLayout,
    pub migrated_games: Vec<String>,
    pub updated_extensions: Vec<String>,
    pub installed_homebrew: bool,
    pub firmware_updated: bool,
    pub cleaned_legacy_files: Vec<String>,
    pub notes: Vec<String>,
}

fn normalize_semver(raw: &str) -> Option<Version> {
    let trimmed = raw.trim().trim_start_matches('v');
    if let Ok(v) = Version::parse(trimmed) {
        return Some(v);
    }
    let parts: Vec<&str> = trimmed.split('.').collect();
    if parts.len() == 2 {
        return Version::parse(&format!("{}.{}.0", parts[0], parts[1])).ok();
    }
    None
}

pub fn compare_versions(installed: &str, latest: &str) -> Ordering {
    if let (Some(a), Some(b)) = (normalize_semver(installed), normalize_semver(latest)) {
        return a.cmp(&b);
    }
    let a_nums: Vec<u64> = installed
        .split('.')
        .filter_map(|p| p.parse::<u64>().ok())
        .collect();
    let b_nums: Vec<u64> = latest
        .split('.')
        .filter_map(|p| p.parse::<u64>().ok())
        .collect();
    if !a_nums.is_empty() && !b_nums.is_empty() {
        return a_nums.cmp(&b_nums);
    }
    installed.cmp(latest)
}

pub fn extension_status(item: &ExtensionItem, scan: &IpodScan) -> StoreStatus {
    match scan.extensions.iter().find(|e| e.id == item.id) {
        None => StoreStatus::NotInstalled,
        Some(installed) => {
            if compare_versions(&installed.version, &item.version) == Ordering::Less
                || (installed.version == item.version && installed.sha256 != item.sha256)
            {
                StoreStatus::UpdateAvailable {
                    installed: installed.version.clone(),
                    latest: item.version.clone(),
                }
            } else {
                StoreStatus::UpToDate {
                    installed: installed.version.clone(),
                }
            }
        }
    }
}

pub fn bundle_status(item: &BundleItem, scan: &IpodScan) -> StoreStatus {
    let existing = match item.kind.as_str() {
        "game" => scan.games.iter().find(|g| g.id == item.id),
        _ => scan.apps.iter().find(|a| a.id == item.id),
    };
    match existing {
        None => StoreStatus::NotInstalled,
        Some(installed) => {
            if compare_versions(&installed.version, &item.version) == Ordering::Less {
                StoreStatus::UpdateAvailable {
                    installed: installed.version.clone(),
                    latest: item.version.clone(),
                }
            } else {
                StoreStatus::UpToDate {
                    installed: installed.version.clone(),
                }
            }
        }
    }
}

pub fn atomic_write_verified(
    dest: &Path,
    bytes: &[u8],
    expected_sha256: Option<&str>,
    name: &str,
) -> Result<(), SyncError> {
    if let Some(expected) = expected_sha256 {
        let actual = sha256_hex(bytes);
        if actual != expected {
            return Err(SyncError::ChecksumMismatch {
                name: name.into(),
                expected: expected.into(),
                actual,
            });
        }
    }
    if let Some(parent) = dest.parent() {
        fs::create_dir_all(parent)?;
    }
    let tmp = dest.with_extension("tmp");
    {
        let mut f = fs::File::create(&tmp)?;
        f.write_all(bytes)?;
        f.sync_all()?;
    }
    fs::rename(&tmp, dest)?;
    Ok(())
}

pub fn apply_store_actions<F>(
    root: &Path,
    catalog: &Catalog,
    actions: &[StoreAction],
    fetch: F,
) -> Result<ApplyReport, SyncError>
where
    F: Fn(&str) -> Result<Vec<u8>, SyncError>,
{
    apply_store_actions_with_progress(root, catalog, actions, fetch, |_| {}, || false)
}

fn resolve_extension_target<'a>(
    item: &'a ExtensionItem,
    requested: Option<&str>,
) -> Result<(&'a str, &'a str, u64, &'a str), SyncError> {
    match requested.map(str::trim).filter(|v| !v.is_empty()) {
        None => Ok((&item.version, &item.url, item.bytes, &item.sha256)),
        Some(req) if req == item.version => {
            Ok((&item.version, &item.url, item.bytes, &item.sha256))
        }
        Some(req) => {
            let found = item
                .versions
                .iter()
                .find(|v| v.version == req)
                .ok_or_else(|| SyncError::UnknownItem(format!("{}@{req}", item.id)))?;
            Ok((&found.version, &found.url, found.bytes, &found.sha256))
        }
    }
}

fn resolve_bundle_target<'a>(
    item: &'a BundleItem,
    requested: Option<&str>,
) -> Result<(&'a str, &'a [BundleFile]), SyncError> {
    match requested.map(str::trim).filter(|v| !v.is_empty()) {
        None => Ok((&item.version, &item.files)),
        Some(req) if req == item.version => Ok((&item.version, &item.files)),
        Some(req) => {
            let found = item
                .versions
                .iter()
                .find(|v| v.version == req)
                .ok_or_else(|| SyncError::UnknownItem(format!("{}@{req}", item.id)))?;
            Ok((&found.version, &found.files))
        }
    }
}

fn find_catalog_item<'a, T, FId, FSrc, FLookup>(
    primary: &'a [T],
    sources: &'a [RepoSourceStatus],
    id: &str,
    source_url: Option<&str>,
    get_id: FId,
    get_source_url: FSrc,
    get_source_items: FLookup,
) -> Option<&'a T>
where
    FId: Fn(&T) -> &str,
    FSrc: Fn(&T) -> Option<&str>,
    FLookup: Fn(&RepoSourceStatus) -> &[T],
{
    if let Some(src) = source_url {
        return sources
            .iter()
            .find(|s| s.url == src)
            .and_then(|s| get_source_items(s).iter().find(|item| get_id(item) == id))
            .or_else(|| {
                primary
                    .iter()
                    .find(|item| get_id(item) == id && get_source_url(item) == Some(src))
            });
    }
    primary.iter().find(|item| get_id(item) == id)
}

pub fn apply_store_actions_with_progress<F, P, C>(
    root: &Path,
    catalog: &Catalog,
    actions: &[StoreAction],
    fetch: F,
    mut on_progress: P,
    is_cancelled: C,
) -> Result<ApplyReport, SyncError>
where
    F: Fn(&str) -> Result<Vec<u8>, SyncError>,
    P: FnMut(ProgressEvent),
    C: Fn() -> bool,
{
    let mut report = ApplyReport::default();
    let revision = crate::ipod_drive::resolve_ci_dir(root, "Revision");
    let total = actions.len() as u64;

    for (idx, action) in actions.iter().enumerate() {
        if is_cancelled() {
            return Err(SyncError::Cancelled);
        }
        let step_num = idx as u64;
        match action {
            StoreAction::InstallExtension {
                id,
                version,
                source_url,
            }
            | StoreAction::UpdateExtension {
                id,
                version,
                source_url,
            } => {
                let item = find_catalog_item(
                    &catalog.extensions,
                    &catalog.sources,
                    id,
                    source_url.as_deref(),
                    |e| &e.id,
                    |e| e.source_url.as_deref(),
                    |s| &s.extensions,
                )
                .ok_or_else(|| SyncError::UnknownItem(id.clone()))?;
                let (target_ver, target_url, target_bytes, target_sha256) =
                    resolve_extension_target(item, version.as_deref())?;
                on_progress(ProgressEvent {
                    step: "extension".into(),
                    detail: format!("Downloading and writing {}.rvx (v{target_ver})", item.id),
                    completed: step_num,
                    total,
                });
                let bytes = fetch(target_url)?;
                if bytes.len() as u64 != target_bytes {
                    return Err(SyncError::SizeMismatch {
                        name: item.id.clone(),
                        expected: target_bytes,
                        actual: bytes.len() as u64,
                    });
                }
                let dest = revision.join("Extensions").join(format!("{}.rvx", item.id));
                atomic_write_verified(&dest, &bytes, Some(target_sha256), &item.id)?;
                report.installed_extensions.push(item.id.clone());
            }
            StoreAction::RemoveExtension { id } => {
                on_progress(ProgressEvent {
                    step: "remove".into(),
                    detail: format!("Removing {id}.rvx"),
                    completed: step_num,
                    total,
                });
                let target = revision.join("Extensions").join(format!("{id}.rvx"));
                if target.exists() {
                    fs::remove_file(&target)?;
                    report.removed_extensions.push(id.clone());
                }
            }
            StoreAction::InstallGame {
                id,
                version,
                source_url,
            }
            | StoreAction::UpdateGame {
                id,
                version,
                source_url,
            } => {
                let item = find_catalog_item(
                    &catalog.games,
                    &catalog.sources,
                    id,
                    source_url.as_deref(),
                    |g| &g.id,
                    |g| g.source_url.as_deref(),
                    |s| &s.games,
                )
                .ok_or_else(|| SyncError::UnknownItem(id.clone()))?;
                let (target_ver, target_files) = resolve_bundle_target(item, version.as_deref())?;
                on_progress(ProgressEvent {
                    step: "game".into(),
                    detail: format!("Installing game {} (v{target_ver})", item.name),
                    completed: step_num,
                    total,
                });
                write_bundle(
                    &revision.join("Games"),
                    &item.folder,
                    target_files,
                    &fetch,
                    &is_cancelled,
                )?;
                report.installed_games.push(item.id.clone());
            }
            StoreAction::RemoveGame { id } => {
                let folder = catalog
                    .games
                    .iter()
                    .find(|g| &g.id == id)
                    .map(|g| g.folder.as_str())
                    .unwrap_or(id.as_str());
                on_progress(ProgressEvent {
                    step: "remove".into(),
                    detail: format!("Removing game {folder}"),
                    completed: step_num,
                    total,
                });
                let target = revision.join("Games").join(folder);
                if target.exists() {
                    fs::remove_dir_all(&target)?;
                    report.removed_games.push(id.clone());
                }
            }
            StoreAction::InstallApp {
                id,
                version,
                source_url,
            }
            | StoreAction::UpdateApp {
                id,
                version,
                source_url,
            } => {
                let item = find_catalog_item(
                    &catalog.apps,
                    &catalog.sources,
                    id,
                    source_url.as_deref(),
                    |a| &a.id,
                    |a| a.source_url.as_deref(),
                    |s| &s.apps,
                )
                .ok_or_else(|| SyncError::UnknownItem(id.clone()))?;
                let (target_ver, target_files) = resolve_bundle_target(item, version.as_deref())?;
                on_progress(ProgressEvent {
                    step: "app".into(),
                    detail: format!("Installing app {} (v{target_ver})", item.name),
                    completed: step_num,
                    total,
                });
                write_bundle(
                    &revision.join("Apps"),
                    &item.folder,
                    target_files,
                    &fetch,
                    &is_cancelled,
                )?;
                report.installed_apps.push(item.id.clone());
            }
            StoreAction::RemoveApp { id } => {
                let folder = catalog
                    .apps
                    .iter()
                    .find(|a| &a.id == id)
                    .map(|a| a.folder.as_str())
                    .unwrap_or(id.as_str());
                on_progress(ProgressEvent {
                    step: "remove".into(),
                    detail: format!("Removing app {folder}"),
                    completed: step_num,
                    total,
                });
                let target = revision.join("Apps").join(folder);
                if target.exists() {
                    fs::remove_dir_all(&target)?;
                    report.removed_apps.push(id.clone());
                }
            }
        }
        on_progress(ProgressEvent {
            step: "done_item".into(),
            detail: format!("Finished step {} of {total}", step_num + 1),
            completed: step_num + 1,
            total,
        });
    }
    Ok(report)
}

fn write_bundle<F, C>(
    base_dir: &Path,
    folder: &str,
    files: &[BundleFile],
    fetch: &F,
    is_cancelled: &C,
) -> Result<(), SyncError>
where
    F: Fn(&str) -> Result<Vec<u8>, SyncError>,
    C: Fn() -> bool,
{
    let dest_dir = base_dir.join(folder);
    fs::create_dir_all(&dest_dir)?;
    for file in files {
        if is_cancelled() {
            return Err(SyncError::Cancelled);
        }
        let bytes = fetch(&file.url)?;
        if bytes.len() as u64 != file.bytes {
            return Err(SyncError::SizeMismatch {
                name: file.path.clone(),
                expected: file.bytes,
                actual: bytes.len() as u64,
            });
        }
        atomic_write_verified(
            &dest_dir.join(&file.name),
            &bytes,
            Some(&file.sha256),
            &file.path,
        )?;
    }
    Ok(())
}

fn copy_dir_missing<C>(src: &Path, dst: &Path, is_cancelled: &C) -> Result<(), SyncError>
where
    C: Fn() -> bool,
{
    fs::create_dir_all(dst)?;
    for entry in fs::read_dir(src)? {
        if is_cancelled() {
            return Err(SyncError::Cancelled);
        }
        let entry = entry?;
        let path = entry.path();
        let target = dst.join(entry.file_name());
        if path.is_dir() {
            copy_dir_missing(&path, &target, is_cancelled)?;
        } else if path.is_file() && !target.exists() {
            fs::copy(&path, &target)?;
        }
    }
    Ok(())
}

fn copy_dir_all<C>(src: &Path, dst: &Path, is_cancelled: &C) -> Result<(), SyncError>
where
    C: Fn() -> bool,
{
    fs::create_dir_all(dst)?;
    for entry in fs::read_dir(src)? {
        if is_cancelled() {
            return Err(SyncError::Cancelled);
        }
        let entry = entry?;
        let path = entry.path();
        let target = dst.join(entry.file_name());
        if path.is_dir() {
            copy_dir_all(&path, &target, is_cancelled)?;
        } else if path.is_file() {
            fs::copy(&path, &target)?;
        }
    }
    Ok(())
}

pub fn migrate_to_revisionos<F>(
    root: &Path,
    catalog: &Catalog,
    revola_bin: Option<&[u8]>,
    options: &MigrationOptions,
    fetch: F,
) -> Result<MigrationReport, SyncError>
where
    F: Fn(&str) -> Result<Vec<u8>, SyncError>,
{
    migrate_to_revisionos_with_progress(
        root,
        catalog,
        revola_bin,
        options,
        fetch,
        |_| {},
        || false,
    )
}

pub fn migrate_to_revisionos_with_progress<F, P, C>(
    root: &Path,
    catalog: &Catalog,
    revola_bin: Option<&[u8]>,
    options: &MigrationOptions,
    fetch: F,
    mut on_progress: P,
    is_cancelled: C,
) -> Result<MigrationReport, SyncError>
where
    F: Fn(&str) -> Result<Vec<u8>, SyncError>,
    P: FnMut(ProgressEvent),
    C: Fn() -> bool,
{
    on_progress(ProgressEvent {
        step: "scan".into(),
        detail: format!("Scanning iPod storage at {}", root.display()),
        completed: 0,
        total: 5,
    });
    if is_cancelled() {
        return Err(SyncError::Cancelled);
    }

    let scan = scan_ipod_root(root)?;
    let revision = crate::ipod_drive::resolve_ci_dir(root, "Revision");
    let legacy_revola = crate::ipod_drive::resolve_ci_dir(root, "Revola");
    let ipod_control = crate::ipod_drive::resolve_ci_dir(root, "iPod_Control");
    let games_ro_dir = crate::ipod_drive::resolve_ci_dir(&ipod_control, "Games_RO");
    for sub in ["Firmware", "Extensions", "Games", "Apps"] {
        fs::create_dir_all(crate::ipod_drive::resolve_ci_dir(&revision, sub))?;
    }

    let mut report = MigrationReport {
        source_layout: scan.layout,
        migrated_games: Vec::new(),
        updated_extensions: Vec::new(),
        installed_homebrew: false,
        firmware_updated: false,
        cleaned_legacy_files: Vec::new(),
        notes: Vec::new(),
    };

    /* Merge legacy /Revola/ folders into /Revision/ without overwriting newer files. */
    if legacy_revola.is_dir() && legacy_revola != revision {
        for sub in ["Extensions", "Games", "Apps", "Data", "Settings", "Themes"] {
            let src = crate::ipod_drive::resolve_ci_dir(&legacy_revola, sub);
            if src.is_dir() {
                let dst = crate::ipod_drive::resolve_ci_dir(&revision, sub);
                copy_dir_missing(&src, &dst, &is_cancelled)?;
            }
        }
        let old_loader = crate::ipod_drive::resolve_ci_dir(&legacy_revola, "Firmware").join("loader.bin");
        let new_loader = crate::ipod_drive::resolve_ci_dir(&revision, "Firmware").join("loader.bin");
        if old_loader.is_file() && !new_loader.is_file() {
            let bytes = fs::read(&old_loader)?;
            atomic_write_verified(&new_loader, &bytes, None, "loader.bin")?;
        }
        report.notes.push(
            "Migrated legacy /Revola/ content into /Revision/.".into(),
        );
    }

    /* Clean up any orphaned .reprise-*.part temp files left by interrupted DFU uploads. */
    if let Ok(entries) = fs::read_dir(root) {
        for entry in entries.flatten() {
            let name = entry.file_name().to_string_lossy().to_ascii_lowercase();
            if name.starts_with(".reprise-") && name.ends_with(".part") && entry.path().is_file() {
                let _ = fs::remove_file(entry.path());
            }
        }
    }

    let fw_revision = crate::ipod_drive::resolve_ci_dir(&revision, "Firmware").join("revision.bin");
    let fw_loader = crate::ipod_drive::resolve_ci_dir(&revision, "Firmware").join("loader.bin");

    if options.upgrade_firmware {
        if let Some(bin) = revola_bin {
            on_progress(ProgressEvent {
                step: "firmware".into(),
                detail: "Writing /Revision/Firmware/revision.bin".into(),
                completed: 1,
                total: 5,
            });
            disk_mode_upgrade_firmware_inner(root, bin, None, true)?;
            report.firmware_updated = true;
        } else {
            report.notes.push(
                "Skipped firmware update because Apple 2.0.5 is not cached yet; run DFU Install once to cache it."
                    .into(),
            );
        }
    }

    if is_cancelled() {
        return Err(SyncError::Cancelled);
    }

    if !fw_loader.is_file() && root.join("loader.bin").is_file() {
        on_progress(ProgressEvent {
            step: "loader".into(),
            detail: "Copying /loader.bin to /Revision/Firmware/loader.bin".into(),
            completed: 2,
            total: 5,
        });
        let legacy_loader = fs::read(root.join("loader.bin"))?;
        atomic_write_verified(&fw_loader, &legacy_loader, None, "loader.bin")?;
    }

    if !fw_loader.is_file() {
        report.notes.push(
            "/Revision/Firmware/loader.bin is missing. Run Install or reapply RevisionOS in DFU mode to install the companion loader and bootloader."
                .into(),
        );
    }

    if options.migrate_games_ro {
        let total_ro = scan.reprise_games.len() as u64;
        for (i, game) in scan.reprise_games.iter().enumerate() {
            if is_cancelled() {
                return Err(SyncError::Cancelled);
            }
            let src_dir = games_ro_dir.join(&game.folder);
            let dst_dir = crate::ipod_drive::resolve_ci_dir(&revision, "Games").join(&game.folder);
            if src_dir.is_dir() && !dst_dir.exists() {
                on_progress(ProgressEvent {
                    step: "games".into(),
                    detail: format!(
                        "Copying homebrew game {} ({}/{})",
                        game.name,
                        i + 1,
                        total_ro
                    ),
                    completed: 2,
                    total: 5,
                });
                copy_dir_all(&src_dir, &dst_dir, &is_cancelled)?;
                report.migrated_games.push(game.folder.clone());
            }
        }
        if scan.apple_games_count > 0 {
            report.notes.push(format!(
                "Kept {} Apple Click Wheel archival game(s) untouched in /iPod_Control/Games_RO/.",
                scan.apple_games_count
            ));
        }
    }

    if options.update_extensions {
        if is_cancelled() {
            return Err(SyncError::Cancelled);
        }
        let mut actions = Vec::new();
        for ext in &catalog.extensions {
            if matches!(extension_status(ext, &scan), StoreStatus::UpdateAvailable { .. }) {
                actions.push(StoreAction::UpdateExtension {
                    id: ext.id.clone(),
                    version: None,
                    source_url: ext.source_url.clone(),
                });
            }
        }
        let has_homebrew = scan.extensions.iter().any(|e| e.id == "homebrew");
        let has_any_bundles =
            !scan.games.is_empty() || !scan.apps.is_empty() || !report.migrated_games.is_empty();
        if has_any_bundles && !has_homebrew && catalog.extensions.iter().any(|e| e.id == "homebrew")
        {
            actions.push(StoreAction::InstallExtension {
                id: "homebrew".into(),
                version: None,
                source_url: None,
            });
            report.installed_homebrew = true;
        }
        if !actions.is_empty() {
            on_progress(ProgressEvent {
                step: "extensions".into(),
                detail: format!("Updating {} extension(s)", actions.len()),
                completed: 3,
                total: 5,
            });
            let apply = apply_store_actions_with_progress(
                root,
                catalog,
                &actions,
                &fetch,
                |ev| on_progress(ev),
                &is_cancelled,
            )?;
            report.updated_extensions = apply.installed_extensions;
        }
    }

    if options.cleanup_legacy_bins {
        on_progress(ProgressEvent {
            step: "cleanup".into(),
            detail: "Checking legacy root firmware files".into(),
            completed: 4,
            total: 5,
        });
        if fw_revision.is_file() {
            for legacy in ["revola.bin", "loader.bin"] {
                let target = root.join(legacy);
                if target.is_file() {
                    fs::remove_file(&target)?;
                    report.cleaned_legacy_files.push(format!("/{legacy}"));
                }
            }
        }
        if scan.has_reprise_osos || scan.has_reprise_loader {
            report.notes.push(
                "Kept /osos-cfw.bin and /cfw-loader.bin because Disk Mode cannot verify whether NOR uses the RepriseOS bootloader. If you flash the RevisionOS bootloader via DFU, those two files are no longer needed."
                    .into(),
            );
        }
    }

    on_progress(ProgressEvent {
        step: "complete".into(),
        detail: "Migration finished".into(),
        completed: 5,
        total: 5,
    });

    Ok(report)
}

pub fn disk_mode_upgrade_firmware(
    root: &Path,
    revision_bin: &[u8],
    loader_bin: Option<&[u8]>,
) -> Result<(), SyncError> {
    disk_mode_upgrade_firmware_inner(root, revision_bin, loader_bin, false)
}

fn disk_mode_upgrade_firmware_inner(
    root: &Path,
    revision_bin: &[u8],
    loader_bin: Option<&[u8]>,
    force_mirror_osos_cfw: bool,
) -> Result<(), SyncError> {
    let revision_dir = crate::ipod_drive::resolve_ci_dir(root, "Revision");
    let revola_dir = crate::ipod_drive::resolve_ci_dir(root, "Revola");
    let fw_revision = crate::ipod_drive::resolve_ci_dir(&revision_dir, "Firmware").join("revision.bin");
    let legacy_revola_fw = crate::ipod_drive::resolve_ci_dir(&revola_dir, "Firmware").join("revola.bin");
    let root_revola = crate::ipod_drive::resolve_ci_dir(root, "revola.bin");
    let osos_cfw = crate::ipod_drive::resolve_ci_dir(root, "osos-cfw.bin");

    let existing_primary = if fw_revision.is_file() {
        &fw_revision
    } else {
        &legacy_revola_fw
    };
    let osos_mirrored = osos_cfw.is_file()
        && (force_mirror_osos_cfw
            || !existing_primary.is_file()
            || files_identical(&osos_cfw, existing_primary));

    atomic_write_verified(&fw_revision, revision_bin, None, "revision.bin")?;
    if legacy_revola_fw.is_file() {
        atomic_write_verified(&legacy_revola_fw, revision_bin, None, "legacy revola.bin")?;
    }
    if root_revola.is_file() {
        atomic_write_verified(&root_revola, revision_bin, None, "root revola.bin")?;
    }
    if osos_mirrored {
        atomic_write_verified(&osos_cfw, revision_bin, None, "osos-cfw.bin")?;
    }
    if let Some(loader) = loader_bin {
        let fw_loader = crate::ipod_drive::resolve_ci_dir(&revision_dir, "Firmware").join("loader.bin");
        atomic_write_verified(&fw_loader, loader, None, "loader.bin")?;
        let legacy_loader = crate::ipod_drive::resolve_ci_dir(&revola_dir, "Firmware").join("loader.bin");
        if legacy_loader.is_file() {
            atomic_write_verified(&legacy_loader, loader, None, "legacy loader.bin")?;
        }
        if root.join("loader.bin").is_file() {
            atomic_write_verified(&root.join("loader.bin"), loader, None, "root loader.bin")?;
        }
    }
    Ok(())
}

pub fn disk_mode_uninstall(root: &Path, keep_user_data: bool) -> Result<UninstallReport, SyncError> {
    let mut removed_paths = Vec::new();
    let mut folders = vec![
        "Firmware",
        "Extensions",
        "Games",
        "Apps",
        "Themes",
        "Crashes",
        "Logs",
    ];
    if !keep_user_data {
        folders.push("Data");
        folders.push("Settings");
    }
    for root_name in ["Revision", "Revola"] {
        let base = crate::ipod_drive::resolve_ci_dir(root, root_name);
        if !base.is_dir() {
            continue;
        }
        for sub in &folders {
            let path = crate::ipod_drive::resolve_ci_dir(&base, sub);
            if path.exists() {
                fs::remove_dir_all(&path)?;
                removed_paths.push(format!("/{root_name}/{sub}"));
            }
        }
        if fs::read_dir(&base)
            .map(|mut d| d.next().is_none())
            .unwrap_or(false)
        {
            fs::remove_dir(&base)?;
            removed_paths.push(format!("/{root_name}"));
        }
    }
    for legacy in ["revision.bin", "revola.bin", "loader.bin"] {
        let path = root.join(legacy);
        if path.is_file() {
            fs::remove_file(&path)?;
            removed_paths.push(format!("/{legacy}"));
        }
    }
    Ok(UninstallReport {
        removed_paths,
        kept_user_data: keep_user_data,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        catalog::{BundleFile, Category, FirmwareCatalog},
        rvx::{test_helpers::build_test_rvx, ExtensionType},
    };
    use std::collections::BTreeMap;
    use tempfile::tempdir;

    const SAMPLE_EAPP_PLIST: &str = r#"<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>Name</key><string>2048</string>
  <key>BuildIdentifier</key><string>2048</string>
  <key>Version</key><string>0.2.0</string>
  <key>Files</key><array>
    <dict><key>Path</key><string>2048.eapp</string><key>Size</key><integer>100</integer></dict>
  </array>
</dict></plist>"#;

    const SAMPLE_APPLE_DRM_PLIST: &str = r#"<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>BuildIdentifier</key><string>1462222666-fc4e9559d11</string>
  <key>Files</key><array>
    <dict><key>DRM</key><true/><key>Path</key><string>Executables/Phase.bin</string><key>Verify</key><true/></dict>
  </array>
</dict></plist>"#;

    fn make_synthetic_assets() -> (Catalog, BTreeMap<String, Vec<u8>>) {
        use crate::catalog::{BundleVersion, ExtensionVersion};

        let mut blobs = BTreeMap::new();
        let hsc_bytes = build_test_rvx(
            "hold-standby-clock",
            "Hold Standby Clock",
            "1.0.0",
            "0xAu",
            2 | (2 << 2),
        );
        let hsc_old_bytes = build_test_rvx(
            "hold-standby-clock",
            "Hold Standby Clock",
            "0.9.0",
            "0xAu",
            2 | (2 << 2),
        );
        let hb_bytes = build_test_rvx("homebrew", "Homebrew", "0.1.0", "RevolaOS", 2 | (4 << 2));
        let dice_plist = b"<plist><dict><key>Name</key><string>Dice</string><key>Version</key><string>0.2.0</string></dict></plist>".to_vec();
        let dice_old_plist = b"<plist><dict><key>Name</key><string>Dice</string><key>Version</key><string>0.1.0</string></dict></plist>".to_vec();

        blobs.insert("https://example.invalid/hsc.rvx".to_string(), hsc_bytes.clone());
        blobs.insert(
            "https://example.invalid/Archive/Extensions/hold-standby-clock/hold-standby-clock-0.9.0.rvx"
                .to_string(),
            hsc_old_bytes.clone(),
        );
        blobs.insert("https://example.invalid/homebrew.rvx".to_string(), hb_bytes.clone());
        blobs.insert("https://example.invalid/dice/Manifest.plist".to_string(), dice_plist.clone());
        blobs.insert(
            "https://example.invalid/Archive/Apps/dice/0.1.0/Manifest.plist".to_string(),
            dice_old_plist.clone(),
        );

        let hsc_latest = ExtensionVersion {
            version: "1.0.0".into(),
            date: "2026-11-25".into(),
            changelog: "v1.0.0".into(),
            api: "1.74".into(),
            file: "Extensions/hold-standby-clock.rvx".into(),
            bytes: hsc_bytes.len() as u64,
            sha256: sha256_hex(&hsc_bytes),
            url: "https://example.invalid/hsc.rvx".into(),
        };
        let hsc_archived = ExtensionVersion {
            version: "0.9.0".into(),
            date: "2026-11-20".into(),
            changelog: "Initial beta".into(),
            api: "1.74".into(),
            file: "Archive/Extensions/hold-standby-clock/hold-standby-clock-0.9.0.rvx".into(),
            bytes: hsc_old_bytes.len() as u64,
            sha256: sha256_hex(&hsc_old_bytes),
            url: "https://example.invalid/Archive/Extensions/hold-standby-clock/hold-standby-clock-0.9.0.rvx"
                .into(),
        };

        let dice_latest_file = BundleFile {
            name: "Manifest.plist".into(),
            path: "Apps/dice/Manifest.plist".into(),
            bytes: dice_plist.len() as u64,
            sha256: sha256_hex(&dice_plist),
            url: "https://example.invalid/dice/Manifest.plist".into(),
        };
        let dice_old_file = BundleFile {
            name: "Manifest.plist".into(),
            path: "Archive/Apps/dice/0.1.0/Manifest.plist".into(),
            bytes: dice_old_plist.len() as u64,
            sha256: sha256_hex(&dice_old_plist),
            url: "https://example.invalid/Archive/Apps/dice/0.1.0/Manifest.plist".into(),
        };

        let catalog = Catalog {
            themes: Vec::new(),
            apple_game_previews: Vec::new(),
            schema: 1,
            repo: "aurelian-th/ipod-things".into(),
            repo_name: Some("RevisionOS Official".into()),
            repo_description: None,
            repo_icon: None,
            maintainer: Some("0xAu".into()),
            website: None,
            branch: "main".into(),
            backbone_disclaimer: "RevisionOS native /Revision/ layout".into(),
            custom_build_notice: "Use RevisionOS revision.bin".into(),
            whats_new: vec![],
            categories: vec![Category {
                id: ExtensionType::Customization,
                label: "Customization".into(),
                description: "Look".into(),
            }],
            firmware: FirmwareCatalog {
                name: "RevisionOS Core".into(),
                version: "1.74.0".into(),
                api: "1.74".into(),
                target: "classic7g".into(),
                checks: 172,
                output_bytes: 1024,
                requires_custom_build: true,
                files: BTreeMap::new(),
            },
            extensions: vec![
                ExtensionItem {
                    id: "hold-standby-clock".into(),
                    name: "Hold Standby Clock".into(),
                    extension_type: ExtensionType::Customization,
                    version: "1.0.0".into(),
                    author: "0xAu".into(),
                    note: String::new(),
                    stability: "beta".into(),
                    api: "1.74".into(),
                    default_enabled: false,
                    requires_custom_core: true,
                    description: "Standby clock".into(),
                    changelog: "v1.0.0".into(),
                    file: "Extensions/hold-standby-clock.rvx".into(),
                    bytes: hsc_bytes.len() as u64,
                    sha256: sha256_hex(&hsc_bytes),
                    url: "https://example.invalid/hsc.rvx".into(),
                    icon: None,
                    versions: vec![hsc_latest, hsc_archived],
                    source_repo: None,
                    source_url: None,
                },
                ExtensionItem {
                    id: "homebrew".into(),
                    name: "Homebrew".into(),
                    extension_type: ExtensionType::Utility,
                    version: "0.1.0".into(),
                    author: "RevolaOS".into(),
                    note: String::new(),
                    stability: "beta".into(),
                    api: "1.54".into(),
                    default_enabled: true,
                    requires_custom_core: false,
                    description: "Launcher".into(),
                    changelog: "v0.1.0".into(),
                    file: "Extensions/homebrew.rvx".into(),
                    bytes: hb_bytes.len() as u64,
                    sha256: sha256_hex(&hb_bytes),
                    url: "https://example.invalid/homebrew.rvx".into(),
                    icon: None,
                    versions: vec![],
                    source_repo: None,
                    source_url: None,
                },
            ],
            games: vec![],
            apps: vec![BundleItem {
                id: "dice".into(),
                folder: "dice".into(),
                kind: "app".into(),
                name: "Dice".into(),
                version: "0.2.0".into(),
                author: "RevolaOS".into(),
                note: String::new(),
                description: "Dice".into(),
                changelog: "v0.2.0".into(),
                icon: None,
                screenshots: Vec::new(),
                total_bytes: dice_plist.len() as u64,
                files: vec![dice_latest_file.clone()],
                versions: vec![
                    BundleVersion {
                        version: "0.2.0".into(),
                        date: "2026-11-23".into(),
                        changelog: "v0.2.0".into(),
                        total_bytes: dice_plist.len() as u64,
                        files: vec![dice_latest_file],
                    },
                    BundleVersion {
                        version: "0.1.0".into(),
                        date: "2026-11-20".into(),
                        changelog: "v0.1.0".into(),
                        total_bytes: dice_old_plist.len() as u64,
                        files: vec![dice_old_file],
                    },
                ],
                source_repo: None,
                source_url: None,
            }],
            sources: vec![],
        };
        (catalog, blobs)
    }

    #[test]
    fn compares_versions_cleanly() {
        assert_eq!(compare_versions("0.1.0", "1.0.0"), Ordering::Less);
        assert_eq!(compare_versions("1.0", "1.0.0"), Ordering::Equal);
        assert_eq!(compare_versions("1.3.0", "0.2.0"), Ordering::Greater);
    }

    #[test]
    fn installs_updates_emits_progress_and_supports_cancel() {
        let (catalog, blobs) = make_synthetic_assets();

        let ipod_dir = tempdir().unwrap();
        let ipod = ipod_dir.path();
        fs::create_dir_all(ipod.join("iPod_Control")).unwrap();
        fs::create_dir_all(ipod.join("Revision/Data")).unwrap();
        fs::write(ipod.join("Revision/Data/save.bin"), b"keep").unwrap();

        let actions = vec![
            StoreAction::InstallExtension {
                id: "hold-standby-clock".into(),
                version: None,
                source_url: None,
            },
            StoreAction::InstallApp {
                id: "dice".into(),
                version: None,
                source_url: None,
            },
        ];
        let mut events = Vec::new();
        let report = apply_store_actions_with_progress(
            ipod,
            &catalog,
            &actions,
            |url| {
                blobs
                    .get(url)
                    .cloned()
                    .ok_or_else(|| SyncError::Download(url.into()))
            },
            |ev| events.push(ev),
            || false,
        )
        .unwrap();
        assert_eq!(report.installed_extensions, vec!["hold-standby-clock"]);
        assert_eq!(report.installed_apps, vec!["dice"]);
        assert_eq!(events.len(), 4);

        // Downgrade to archived versions and verify disk scan picks up the older version.
        let downgrade_actions = vec![
            StoreAction::InstallExtension {
                id: "hold-standby-clock".into(),
                version: Some("0.9.0".into()),
                source_url: None,
            },
            StoreAction::InstallApp {
                id: "dice".into(),
                version: Some("0.1.0".into()),
                source_url: None,
            },
        ];
        apply_store_actions(ipod, &catalog, &downgrade_actions, |url| {
            blobs
                .get(url)
                .cloned()
                .ok_or_else(|| SyncError::Download(url.into()))
        })
        .unwrap();

        let scan = scan_ipod_root(ipod).unwrap();
        assert_eq!(
            extension_status(&catalog.extensions[0], &scan),
            StoreStatus::UpdateAvailable {
                installed: "0.9.0".into(),
                latest: "1.0.0".into(),
            }
        );
        assert_eq!(
            bundle_status(&catalog.apps[0], &scan),
            StoreStatus::UpdateAvailable {
                installed: "0.1.0".into(),
                latest: "0.2.0".into(),
            }
        );

        let missing_ver = apply_store_actions(
            ipod,
            &catalog,
            &[StoreAction::InstallExtension {
                id: "hold-standby-clock".into(),
                version: Some("9.9.9".into()),
                source_url: None,
            }],
            |_| unreachable!(),
        );
        assert!(matches!(missing_ver, Err(SyncError::UnknownItem(_))));

        let cancelled = apply_store_actions_with_progress(
            ipod,
            &catalog,
            &actions,
            |_| unreachable!(),
            |_| {},
            || true,
        );
        assert!(matches!(cancelled, Err(SyncError::Cancelled)));

        let uninstall = disk_mode_uninstall(ipod, true).unwrap();
        assert!(uninstall.kept_user_data);
        assert!(ipod.join("Revision/Data/save.bin").is_file());
    }

    #[test]
    fn installs_duplicate_package_from_requested_custom_source() {
        let (mut catalog, mut blobs) = make_synthetic_assets();
        let custom_url = "https://example.invalid/custom/catalog.json".to_string();
        let custom_rvx_url = "https://example.invalid/custom/hsc.rvx".to_string();
        let custom_bytes = build_test_rvx(
            "hold-standby-clock",
            "Hold Standby Clock (Fork)",
            "1.0.5",
            "community",
            2 | (2 << 2),
        );
        blobs.insert(custom_rvx_url.clone(), custom_bytes.clone());

        let mut custom_ext = catalog.extensions[0].clone();
        custom_ext.version = "1.0.5".into();
        custom_ext.author = "community".into();
        custom_ext.bytes = custom_bytes.len() as u64;
        custom_ext.sha256 = sha256_hex(&custom_bytes);
        custom_ext.url = custom_rvx_url;
        custom_ext.versions = vec![];
        custom_ext.source_repo = Some("community/custom-repo".into());
        custom_ext.source_url = Some(custom_url.clone());

        catalog.sources.push(RepoSourceStatus {
            repo: "community/custom-repo".into(),
            name: Some("Custom Repo".into()),
            description: None,
            icon: None,
            maintainer: None,
            website: None,
            url: custom_url.clone(),
            official: false,
            ok: true,
            error: None,
            added_extensions: 0,
            added_games: 0,
            added_apps: 0,
            total_extensions: 1,
            total_games: 0,
            total_apps: 0,
            skipped_duplicates: 1,
            skipped_incompatible: 0,
            extensions: vec![custom_ext],
            games: vec![],
            apps: vec![],
        });

        let ipod_dir = tempdir().unwrap();
        let ipod = ipod_dir.path();
        fs::create_dir_all(ipod.join("iPod_Control")).unwrap();

        let report = apply_store_actions(
            ipod,
            &catalog,
            &[StoreAction::InstallExtension {
                id: "hold-standby-clock".into(),
                version: None,
                source_url: Some(custom_url),
            }],
            |url| {
                blobs
                    .get(url)
                    .cloned()
                    .ok_or_else(|| SyncError::Download(url.into()))
            },
        )
        .unwrap();
        assert_eq!(report.installed_extensions, vec!["hold-standby-clock"]);
        assert_eq!(
            fs::read(ipod.join("Revision/Extensions/hold-standby-clock.rvx")).unwrap(),
            custom_bytes
        );
    }

    #[test]
    fn migrates_homebrew_skips_apple_games_and_preserves_osos_cfw() {
        let (catalog, blobs) = make_synthetic_assets();

        let dir = tempdir().unwrap();
        let ipod = dir.path();
        fs::create_dir_all(ipod.join("iPod_Control/Games_RO/2048")).unwrap();
        fs::create_dir_all(ipod.join("iPod_Control/Games_RO/1D000")).unwrap();
        fs::write(ipod.join("osos-cfw.bin"), b"old-bin").unwrap();
        fs::write(ipod.join("cfw-loader.bin"), b"reprise-loader").unwrap();
        fs::write(
            ipod.join("iPod_Control/Games_RO/2048/Manifest.plist"),
            SAMPLE_EAPP_PLIST,
        )
        .unwrap();
        fs::write(
            ipod.join("iPod_Control/Games_RO/1D000/Manifest.plist"),
            SAMPLE_APPLE_DRM_PLIST,
        )
        .unwrap();

        let report = migrate_to_revisionos(
            ipod,
            &catalog,
            Some(b"revision-bin"),
            &MigrationOptions::default(),
            |url| {
                blobs
                    .get(url)
                    .cloned()
                    .ok_or_else(|| SyncError::Download(url.into()))
            },
        )
        .unwrap();

        assert_eq!(report.source_layout, FirmwareLayout::RepriseOs);
        assert_eq!(report.migrated_games, vec!["2048"]);
        assert!(!ipod.join("Revision/Games/1D000").exists());
        assert!(report.installed_homebrew);
        assert!(report.firmware_updated);
        assert!(ipod.join("Revision/Games/2048/Manifest.plist").is_file());
        assert!(ipod.join("Revision/Extensions/homebrew.rvx").is_file());
        assert_eq!(fs::read(ipod.join("osos-cfw.bin")).unwrap(), b"revision-bin");
        assert!(ipod.join("cfw-loader.bin").is_file());

        /* Re-running migration when revision.bin already exists and differs from
         * a RepriseOS osos-cfw.bin must still replace osos-cfw.bin with RevisionOS. */
        fs::write(ipod.join("osos-cfw.bin"), b"reprise-old-osos").unwrap();
        let report2 = migrate_to_revisionos(
            ipod,
            &catalog,
            Some(b"revision-bin-v2"),
            &MigrationOptions::default(),
            |url| {
                blobs
                    .get(url)
                    .cloned()
                    .ok_or_else(|| SyncError::Download(url.into()))
            },
        )
        .unwrap();
        assert!(report2.firmware_updated);
        assert_eq!(
            fs::read(ipod.join("osos-cfw.bin")).unwrap(),
            b"revision-bin-v2"
        );
        assert_eq!(
            fs::read(ipod.join("Revision/Firmware/revision.bin")).unwrap(),
            b"revision-bin-v2"
        );
    }

    #[test]
    fn migrates_legacy_root_revola_and_cleans_up_root_bins() {
        let (catalog, _) = make_synthetic_assets();

        let dir = tempdir().unwrap();
        let ipod = dir.path();
        fs::create_dir_all(ipod.join("iPod_Control")).unwrap();
        fs::write(ipod.join("revola.bin"), b"old-revola").unwrap();
        fs::write(ipod.join("loader.bin"), b"old-loader").unwrap();

        let report = migrate_to_revisionos(
            ipod,
            &catalog,
            Some(b"new-revision-bin"),
            &MigrationOptions::default(),
            |_| unreachable!(),
        )
        .unwrap();

        assert_eq!(report.source_layout, FirmwareLayout::RevolaRootLegacy);
        assert!(report.firmware_updated);
        assert!(ipod.join("Revision/Firmware/revision.bin").is_file());
        assert!(ipod.join("Revision/Firmware/loader.bin").is_file());
        assert!(!ipod.join("revola.bin").exists());
        assert!(!ipod.join("loader.bin").exists());
        assert_eq!(report.cleaned_legacy_files, vec!["/revola.bin", "/loader.bin"]);
    }

    #[test]
    fn migrates_legacy_revola_folder_and_games_ro_into_revision() {
        let (catalog, _) = make_synthetic_assets();

        let dir = tempdir().unwrap();
        let ipod = dir.path();
        fs::create_dir_all(ipod.join("ipod_control/games_ro/2048")).unwrap();
        fs::create_dir_all(ipod.join("revola/Data/Extensions/foldersync")).unwrap();
        fs::write(
            ipod.join("revola/Data/Extensions/foldersync/covers.db"),
            b"cached-art",
        )
        .unwrap();
        fs::write(
            ipod.join("ipod_control/games_ro/2048/Manifest.plist"),
            SAMPLE_EAPP_PLIST,
        )
        .unwrap();

        let report = migrate_to_revisionos(
            ipod,
            &catalog,
            Some(b"revision-bin"),
            &MigrationOptions {
                migrate_games_ro: true,
                cleanup_legacy_bins: true,
                upgrade_firmware: false,
                update_extensions: false,
            },
            |_| unreachable!(),
        )
        .unwrap();

        assert_eq!(report.migrated_games, vec!["2048"]);
        assert!(ipod.join("Revision/Extensions").is_dir());
        assert!(ipod.join("Revision/Games/2048/Manifest.plist").is_file());
        assert_eq!(
            fs::read(ipod.join("Revision/Data/Extensions/foldersync/covers.db")).unwrap(),
            b"cached-art"
        );
    }

    #[test]
    fn apple_game_previews_never_install_as_games_and_screenshots_stay_out_of_install() {
        let (mut catalog, blobs) = make_synthetic_assets();
        catalog.apple_game_previews.push(crate::catalog::AppleGamePreview {
            guid: "1D000".into(),
            name: "Vortex".into(),
            screenshots: vec!["https://example.invalid/AppleGamePreviews/1D000/01.png".into()],
        });
        catalog.apps[0].screenshots = vec![
            "https://example.invalid/Apps/dice/Screenshots/01.png".into(),
        ];

        let dir = tempdir().unwrap();
        let ipod = dir.path();
        fs::create_dir_all(ipod.join("iPod_Control")).unwrap();

        let err = apply_store_actions(
            ipod,
            &catalog,
            &[StoreAction::InstallGame {
                id: "1D000".into(),
                version: None,
                source_url: None,
            }],
            |_| unreachable!(),
        );
        assert!(matches!(err, Err(SyncError::UnknownItem(_))));

        let report = apply_store_actions(
            ipod,
            &catalog,
            &[StoreAction::InstallApp {
                id: "dice".into(),
                version: None,
                source_url: None,
            }],
            |url| {
                assert!(!url.contains("Screenshots"));
                blobs
                    .get(url)
                    .cloned()
                    .ok_or_else(|| SyncError::Download(url.into()))
            },
        )
        .unwrap();
        assert_eq!(report.installed_apps, vec!["dice"]);
        assert!(!ipod.join("Revision/Apps/dice/Screenshots").exists());
    }
}
