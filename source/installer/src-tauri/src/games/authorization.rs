use std::{
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    path::{Path, PathBuf},
    sync::atomic::{AtomicU64, Ordering},
    time::{SystemTime, UNIX_EPOCH},
};

use revisionos_core::{
    ic_info::{
        inspect_ic_info, prepare_transfer, CLASSIC_7G_FAMILY, PRESERVATION_CLASSIC65_GUID,
    },
    music_sync::hash58::{
        format_firewire_guid, parse_firewire_guid, read_firewire_guid_from_ipod, write_sysinfo_guid,
    },
};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};

use super::inventory::{
    ensure_no_symlink_components, find_child_ci_no_symlink, is_archive_path, MAX_WALK_DEPTH,
};
use super::{ensure_ipod_subdir, target_identity, validate_real_dir, verify_readback_hash, COPY_BUF_LEN};

pub const GAME_GUIDE_URL: &str =
    "https://github.com/Olsro/ipodclickwheelgamespreservationproject#5-syncing-using-itunes";

const SNAPSHOT_MANIFEST: &str = "snapshot.json";
const MODE_STATE_FILE: &str = ".ic-info-mode.json";
const STAGING_PREFIX: &str = ".staging-";
const AUTH_SOURCE_DIR: &str = ".auth-source";
const AUTH_SOURCE_FILE: &str = "source.sidb";
const AUTH_SOURCE_META: &str = "source.json";
const MAX_IC_INFO_BYTES: usize = 0x80000;

pub fn auth_source_dir(backups_root: &Path) -> PathBuf {
    backups_root.join(AUTH_SOURCE_DIR)
}

static SNAPSHOT_SEQ: AtomicU64 = AtomicU64::new(0);

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq, Eq)]
pub struct GameAuthorizationStatus {
    pub present: bool,
    pub readonly: bool,
    pub supported: bool,
    pub backup_path: Option<String>,
    pub firewire_guid: Option<String>,
    pub source_ready: bool,
    pub source_accounts: usize,
    pub source_keys: usize,
    pub last_transfer_summary: Option<String>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AuthSourceMeta {
    pub guid: String,
    pub accounts: usize,
    pub keys: usize,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct SnapshotFileEntry {
    pub rel_path: String,
    pub size: u64,
    pub sha256: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct SnapshotManifest {
    pub stage: String,
    pub created_unix: u64,
    pub device_id: String,
    pub ic_info_present: bool,
    pub ic_info_sha256: Option<String>,
    pub ic_info_size: Option<u64>,
    pub files: Vec<SnapshotFileEntry>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
struct SavedPermissions {
    #[cfg(unix)]
    mode: u32,
    readonly: bool,
}

pub fn authorization_status(
    backups_root: &Path,
    root: &str,
) -> Result<GameAuthorizationStatus, String> {
    let auth_dir = auth_source_dir(backups_root);
    let source_meta = load_auth_source_meta(&auth_dir);
    let source_ready = source_meta.is_some();
    let source_accounts = source_meta.as_ref().map(|m| m.accounts).unwrap_or(0);
    let source_keys = source_meta.as_ref().map(|m| m.keys).unwrap_or(0);

    let trimmed = root.trim();
    if trimmed.is_empty() {
        return Ok(GameAuthorizationStatus {
            present: false,
            readonly: false,
            supported: false,
            backup_path: None,
            firewire_guid: None,
            source_ready,
            source_accounts,
            source_keys,
            last_transfer_summary: None,
        });
    }
    let root_path = Path::new(trimmed);
    validate_real_dir(root_path, "iPod root folder")?;
    let firewire_guid = read_firewire_guid_from_ipod(root_path).map(|(g, _)| g);

    let Some(ipod_ctrl) = find_child_ci_no_symlink(root_path, "iPod_Control")? else {
        return Ok(GameAuthorizationStatus {
            present: false,
            readonly: false,
            supported: false,
            backup_path: None,
            firewire_guid,
            source_ready,
            source_accounts,
            source_keys,
            last_transfer_summary: None,
        });
    };
    validate_real_dir(&ipod_ctrl, "iPod_Control")?;

    let target = target_identity(&ipod_ctrl)?;
    let backup_path = target.and_then(|id| latest_backup_path(backups_root, &id));

    let Some(sidb) = find_ic_info_sidb(&ipod_ctrl)? else {
        return Ok(GameAuthorizationStatus {
            present: false,
            readonly: false,
            supported: false,
            backup_path,
            firewire_guid,
            source_ready,
            source_accounts,
            source_keys,
            last_transfer_summary: None,
        });
    };
    let meta = fs::symlink_metadata(&sidb)
        .map_err(|e| format!("Failed to stat {}: {e}", sidb.display()))?;
    let present = meta.file_type().is_file() && meta.len() > 0;
    let readonly = present && meta.permissions().readonly();
    let supported = present && readonly_toggle_supported(&sidb);

    Ok(GameAuthorizationStatus {
        present,
        readonly,
        supported,
        backup_path,
        firewire_guid,
        source_ready,
        source_accounts,
        source_keys,
        last_transfer_summary: None,
    })
}

pub fn load_auth_source_meta(auth_dir: &Path) -> Option<AuthSourceMeta> {
    let sidb_path = auth_dir.join(AUTH_SOURCE_FILE);
    let meta_path = auth_dir.join(AUTH_SOURCE_META);
    if !sidb_path.is_file() || !meta_path.is_file() {
        return None;
    }
    let bytes = fs::read(&meta_path).ok()?;
    serde_json::from_slice(&bytes).ok()
}

pub fn save_auth_source(
    auth_dir: &Path,
    sidb_bytes: &[u8],
    explicit_guid: Option<&str>,
) -> Result<AuthSourceMeta, String> {
    if sidb_bytes.is_empty() || sidb_bytes.len() > MAX_IC_INFO_BYTES {
        return Err("Source IC-Info.sidb is empty or exceeds the maximum size.".into());
    }
    let guid_bytes = if let Some(raw) = explicit_guid.map(str::trim).filter(|s| !s.is_empty()) {
        parse_firewire_guid(raw).map_err(|e| format!("Invalid source FireWire GUID: {e}"))?
    } else {
        PRESERVATION_CLASSIC65_GUID
    };
    let summary = inspect_ic_info(sidb_bytes, &guid_bytes).map_err(|e| {
        if explicit_guid.map(str::trim).filter(|s| !s.is_empty()).is_some() {
            format!("Could not verify source IC-Info.sidb with that GUID: {e}")
        } else {
            format!(
                "Could not verify source IC-Info.sidb with the default Classic 6.5 preservation GUID. \
                 Provide the 16-hex FireWire GUID of the donor iPod if using a different file. ({e})"
            )
        }
    })?;

    ensure_private_dir(auth_dir)?;
    let meta = AuthSourceMeta {
        guid: format_firewire_guid(&guid_bytes),
        accounts: summary.account_count,
        keys: summary.key_count,
    };
    let meta_bytes = serde_json::to_vec_pretty(&meta)
        .map_err(|e| format!("Failed to serialize auth source metadata: {e}"))?;
    write_private_atomic(auth_dir, &auth_dir.join(AUTH_SOURCE_FILE), sidb_bytes)?;
    write_private_atomic(auth_dir, &auth_dir.join(AUTH_SOURCE_META), &meta_bytes)?;
    Ok(meta)
}

/// Inspect user-dropped folders or ZIP archives for a valid source IC-Info.sidb and cache it.
pub fn try_auto_import_auth_source_from_paths(auth_dir: &Path, paths: &[String]) {
    if load_auth_source_meta(auth_dir).is_some() {
        return;
    }
    for raw in paths {
        let path = Path::new(raw);
        if path.is_file() && is_sidb_filename(path) {
            if let Ok(bytes) = fs::read(path) {
                let sibling_guid = read_sibling_source_guid(path);
                if save_auth_source(auth_dir, &bytes, sibling_guid.as_deref()).is_ok() {
                    return;
                }
            }
        } else if path.is_dir() {
            if scan_dir_for_auth_source(auth_dir, path, 0) {
                return;
            }
        } else if path.is_file() && is_archive_path(path) {
            if scan_zip_for_auth_source(auth_dir, path) {
                return;
            }
        }
    }
}

fn is_sidb_filename(path: &Path) -> bool {
    let Some(name) = path.file_name().and_then(|n| n.to_str()) else {
        return false;
    };
    let lower = name.to_ascii_lowercase();
    lower == "ic-info.sidb" || lower == "classic65-ic-info.sidb" || lower.ends_with(".sidb")
}

fn read_sibling_source_guid(sidb_path: &Path) -> Option<String> {
    let parent = sidb_path.parent()?;
    for candidate in ["source.json", "ic-info.json"] {
        let p = parent.join(candidate);
        if let Ok(text) = fs::read_to_string(&p) {
            if let Ok(val) = serde_json::from_str::<serde_json::Value>(&text) {
                if let Some(g) = val.get("guid").and_then(|v| v.as_str()) {
                    return Some(g.to_string());
                }
            }
        }
    }
    None
}

fn scan_dir_for_auth_source(auth_dir: &Path, dir: &Path, depth: usize) -> bool {
    if depth > 3 {
        return false;
    }
    let Ok(rd) = fs::read_dir(dir) else {
        return false;
    };
    for entry in rd.flatten() {
        let p = entry.path();
        if let Ok(meta) = fs::symlink_metadata(&p) {
            if meta.file_type().is_symlink() {
                continue;
            }
            if meta.file_type().is_file() && is_sidb_filename(&p) && meta.len() <= MAX_IC_INFO_BYTES as u64 {
                if let Ok(bytes) = fs::read(&p) {
                    let guid = read_sibling_source_guid(&p);
                    if save_auth_source(auth_dir, &bytes, guid.as_deref()).is_ok() {
                        return true;
                    }
                }
            } else if meta.file_type().is_dir() && scan_dir_for_auth_source(auth_dir, &p, depth + 1) {
                return true;
            }
        }
    }
    false
}

fn scan_zip_for_auth_source(auth_dir: &Path, archive_path: &Path) -> bool {
    let Ok(file) = File::open(archive_path) else {
        return false;
    };
    let Ok(mut zip) = zip::ZipArchive::new(file) else {
        return false;
    };
    let mut source_guid: Option<String> = None;
    let mut sidb_index: Option<usize> = None;
    for i in 0..zip.len() {
        let Ok(entry) = zip.by_index(i) else {
            continue;
        };
        if entry.is_dir() || entry.size() > MAX_IC_INFO_BYTES as u64 {
            continue;
        }
        let name_lower = entry.name().to_ascii_lowercase();
        let base = name_lower.rsplit('/').next().unwrap_or(&name_lower);
        if base == "source.json" || base == "ic-info.json" {
            let mut text = String::new();
            let mut reader = entry;
            if reader.read_to_string(&mut text).is_ok() {
                if let Ok(val) = serde_json::from_str::<serde_json::Value>(&text) {
                    if let Some(g) = val.get("guid").and_then(|v| v.as_str()) {
                        source_guid = Some(g.to_string());
                    }
                }
            }
        } else if base == "ic-info.sidb" || base == "classic65-ic-info.sidb" {
            sidb_index = Some(i);
        }
    }
    if let Some(idx) = sidb_index {
        if let Ok(mut entry) = zip.by_index(idx) {
            let mut bytes = Vec::new();
            if entry.read_to_end(&mut bytes).is_ok()
                && save_auth_source(auth_dir, &bytes, source_guid.as_deref()).is_ok()
            {
                return true;
            }
        }
    }
    false
}

/// Re-bind and merge the cached source IC-Info.sidb for the connected iPod's FireWire GUID.
/// Works on both fresh iPods (no existing IC-Info.sidb) and iPods with existing authorizations.
pub fn authorize_ipod_ic_info(
    backups_root: &Path,
    auth_dir: &Path,
    ipod_root: &Path,
    ipod_ctrl: &Path,
    target: [u8; 32],
    explicit_dest_guid: Option<&str>,
) -> Result<String, String> {
    let source_meta = load_auth_source_meta(auth_dir).ok_or_else(|| {
        "No source IC-Info.sidb is loaded yet. Pick a preserved source IC-Info.sidb file once to enable automatic authorization.".to_string()
    })?;
    let source_bytes = fs::read(auth_dir.join(AUTH_SOURCE_FILE))
        .map_err(|e| format!("Failed to read cached source IC-Info.sidb: {e}"))?;
    let source_guid = parse_firewire_guid(&source_meta.guid)
        .map_err(|e| format!("Invalid cached source GUID: {e}"))?;

    let dest_guid = if let Some(raw) = explicit_dest_guid.map(str::trim).filter(|s| !s.is_empty()) {
        let parsed = parse_firewire_guid(raw).map_err(|e| format!("Invalid iPod FireWire GUID: {e}"))?;
        if read_firewire_guid_from_ipod(ipod_root).is_none() {
            let _ = write_sysinfo_guid(ipod_root, &parsed);
        }
        parsed
    } else if let Some((found_hex, _)) = read_firewire_guid_from_ipod(ipod_root) {
        parse_firewire_guid(&found_hex)
            .map_err(|e| format!("Invalid FireWire GUID in iPod SysInfo: {e}"))?
    } else {
        return Err(
            "Could not detect this iPod's FireWire GUID from SysInfo. Enter your iPod's 16-hex FireWire GUID and try again."
                .to_string(),
        );
    };

    validate_real_dir(ipod_ctrl, "iPod_Control")?;
    if target_identity(ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed. Refresh and try again.".into());
    }

    // Back up existing authorization and saves before touching IC-Info.sidb.
    create_verified_backup(backups_root, ipod_ctrl, target, "pre-authorize")?;

    let existing_path = find_ic_info_sidb(ipod_ctrl)?;
    let (existing_bytes, was_readonly) = if let Some(ref p) = existing_path {
        let meta = fs::symlink_metadata(p)
            .map_err(|e| format!("Failed to stat {}: {e}", p.display()))?;
        if meta.file_type().is_symlink() || !meta.file_type().is_file() {
            return Err("Existing IC-Info.sidb is not a regular file.".into());
        }
        let ro = meta.permissions().readonly();
        let bytes = fs::read(p)
            .map_err(|e| format!("Failed to read existing IC-Info.sidb: {e}"))?;
        if bytes.is_empty() {
            (None, ro)
        } else {
            (Some(bytes), ro)
        }
    } else {
        (None, false)
    };

    let result = prepare_transfer(
        &source_bytes,
        &source_guid,
        &dest_guid,
        CLASSIC_7G_FAMILY,
        existing_bytes.as_deref(),
    )
    .map_err(|e| format!("Failed to prepare IC-Info.sidb for this iPod: {e}"))?;

    let itunes_dir = ensure_ipod_subdir(ipod_ctrl, "iTunes")?;
    let dest_path = existing_path.unwrap_or_else(|| itunes_dir.join("IC-Info.sidb"));

    if was_readonly {
        set_ic_info_readonly(backups_root, ipod_ctrl, target, false)?;
    }

    // Write atomically via sibling temp file and SHA-256 readback verification.
    let mut temp = tempfile::Builder::new()
        .prefix(".rv-ic-info-")
        .tempfile_in(&itunes_dir)
        .map_err(|e| format!("Failed to create IC-Info staging file: {e}"))?;
    temp.write_all(&result.data)
        .and_then(|()| temp.as_file().sync_all())
        .map_err(|e| format!("Failed to write IC-Info.sidb: {e}"))?;
    let expected_hash: [u8; 32] = Sha256::digest(&result.data).into();
    verify_readback_hash(temp.path(), &expected_hash, "IC-Info.sidb")?;
    temp.persist(&dest_path)
        .map_err(|e| format!("Failed to publish IC-Info.sidb: {e}"))?;

    if was_readonly {
        let _ = set_ic_info_readonly(backups_root, ipod_ctrl, target, true);
    }

    let guid_hex = format_firewire_guid(&dest_guid);
    let summary = if existing_bytes.is_none() {
        format!(
            "Created fresh IC-Info.sidb for {guid_hex} ({} keys added).",
            result.added_keys
        )
    } else {
        format!(
            "Updated IC-Info.sidb for {guid_hex} ({} added, {} updated, {} unchanged).",
            result.added_keys, result.replaced_keys, result.unchanged_keys
        )
    };
    Ok(summary)
}

pub fn create_verified_backup(
    backups_root: &Path,
    ipod_ctrl: &Path,
    target: [u8; 32],
    stage: &str,
) -> Result<PathBuf, String> {
    let stage_slug = sanitize_stage(stage)?;
    validate_real_dir(ipod_ctrl, "iPod_Control")?;
    if target_identity(ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed. Refresh and try again.".into());
    }

    ensure_private_dir(backups_root)?;
    let device_id = device_hex(&target);
    let device_dir = backups_root.join(&device_id);
    ensure_private_dir(&device_dir)?;

    let temp_dir = tempfile::Builder::new()
        .prefix(STAGING_PREFIX)
        .tempdir_in(&device_dir)
        .map_err(|e| format!("Failed to create backup staging directory: {e}"))?;
    set_private_dir_perms(temp_dir.path())?;

    let mut files = Vec::new();
    let mut ic_info_present = false;
    let mut ic_info_sha256 = None;
    let mut ic_info_size = None;

    // 1. Back up IC-Info.sidb if present.
    if let Some(sidb) = find_ic_info_sidb(ipod_ctrl)? {
        let meta = fs::symlink_metadata(&sidb)
            .map_err(|e| format!("Failed to stat {}: {e}", sidb.display()))?;
        if meta.file_type().is_symlink() || !meta.file_type().is_file() {
            return Err(format!(
                "IC-Info.sidb is not a regular file: {}",
                sidb.display()
            ));
        }
        let rel_path = "iTunes/IC-Info.sidb".to_string();
        let dest = temp_dir.path().join(&rel_path);
        let (size, hash_hex) = copy_and_verify_private(&sidb, &dest, &rel_path)?;
        ic_info_present = size > 0;
        ic_info_sha256 = Some(hash_hex.clone());
        ic_info_size = Some(size);
        files.push(SnapshotFileEntry {
            rel_path,
            size,
            sha256: hash_hex,
        });
    }

    // 2. Back up GameData_RW and GameStats_WO if present.
    for dir_name in ["GameData_RW", "GameStats_WO"] {
        if let Some(src_dir) = find_child_ci_no_symlink(ipod_ctrl, dir_name)? {
            validate_real_dir(&src_dir, dir_name)?;
            let dest_dir = temp_dir.path().join(dir_name);
            ensure_private_dir(&dest_dir)?;
            copy_dir_recursive_verified(&src_dir, &dest_dir, dir_name, 0, &mut files)?;
        }
    }

    // Re-verify device identity before publishing the snapshot.
    if target_identity(ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed during backup. Refresh and try again.".into());
    }

    let created_unix = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs();
    let manifest = SnapshotManifest {
        stage: stage_slug.clone(),
        created_unix,
        device_id,
        ic_info_present,
        ic_info_sha256,
        ic_info_size,
        files,
    };
    let manifest_bytes = serde_json::to_vec_pretty(&manifest)
        .map_err(|e| format!("Failed to serialize backup manifest: {e}"))?;
    let manifest_path = temp_dir.path().join(SNAPSHOT_MANIFEST);
    write_private_verified(&manifest_path, &manifest_bytes, SNAPSHOT_MANIFEST)?;

    let seq = SNAPSHOT_SEQ.fetch_add(1, Ordering::Relaxed);
    let final_name = format!("{created_unix:012}-{seq:04}-{stage_slug}");
    let final_path = device_dir.join(final_name);
    if final_path.exists() {
        return Err(format!(
            "Backup snapshot destination already exists: {}",
            final_path.display()
        ));
    }

    let staged_path = temp_dir.keep();
    if let Err(e) = fs::rename(&staged_path, &final_path) {
        let _ = fs::remove_dir_all(&staged_path);
        return Err(format!("Failed to publish backup snapshot: {e}"));
    }

    Ok(final_path)
}

pub fn set_ic_info_readonly(
    backups_root: &Path,
    ipod_ctrl: &Path,
    target: [u8; 32],
    readonly: bool,
) -> Result<(), String> {
    validate_real_dir(ipod_ctrl, "iPod_Control")?;
    if target_identity(ipod_ctrl)? != Some(target) {
        return Err("The selected iPod changed. Refresh and try again.".into());
    }

    let sidb = find_ic_info_sidb(ipod_ctrl)?
        .ok_or_else(|| "IC-Info.sidb was not found on this iPod.".to_string())?;
    let meta = fs::symlink_metadata(&sidb)
        .map_err(|e| format!("Failed to stat {}: {e}", sidb.display()))?;
    if meta.file_type().is_symlink() || !meta.file_type().is_file() || meta.len() == 0 {
        return Err("IC-Info.sidb is missing, empty, or not a regular file.".to_string());
    }

    if !readonly_toggle_supported(&sidb) {
        return Err("Read-only protection is not supported on this filesystem.".to_string());
    }

    ensure_private_dir(backups_root)?;
    let device_dir = backups_root.join(device_hex(&target));
    ensure_private_dir(&device_dir)?;
    let mode_path = device_dir.join(MODE_STATE_FILE);

    if readonly {
        if !mode_path.exists() {
            let saved = capture_permissions(&meta);
            let bytes = serde_json::to_vec(&saved)
                .map_err(|e| format!("Failed to serialize original permissions: {e}"))?;
            write_private_atomic(&device_dir, &mode_path, &bytes)?;
        }
        apply_readonly(&sidb, &meta)?;
        let updated = fs::symlink_metadata(&sidb)
            .map_err(|e| format!("Failed to verify IC-Info.sidb permissions: {e}"))?;
        if !updated.permissions().readonly() {
            return Err(
                "This filesystem did not honor read-only protection for IC-Info.sidb.".to_string(),
            );
        }
    } else {
        let saved = if mode_path.exists() {
            fs::read(&mode_path)
                .ok()
                .and_then(|b| serde_json::from_slice::<SavedPermissions>(&b).ok())
        } else {
            None
        };
        restore_writable(&sidb, &meta, saved.as_ref())?;
        let updated = fs::symlink_metadata(&sidb)
            .map_err(|e| format!("Failed to verify IC-Info.sidb permissions: {e}"))?;
        if updated.permissions().readonly() {
            return Err(
                "Failed to restore writable permissions on IC-Info.sidb.".to_string(),
            );
        }
        if mode_path.exists() {
            let _ = fs::remove_file(&mode_path);
        }
    }

    Ok(())
}

pub fn ensure_private_dir(path: &Path) -> Result<(), String> {
    fs::create_dir_all(path)
        .map_err(|e| format!("Failed to create directory {}: {e}", path.display()))?;
    set_private_dir_perms(path)
}

fn find_ic_info_sidb(ipod_ctrl: &Path) -> Result<Option<PathBuf>, String> {
    let Some(itunes) = find_child_ci_no_symlink(ipod_ctrl, "iTunes")? else {
        return Ok(None);
    };
    let itunes_meta = fs::symlink_metadata(&itunes)
        .map_err(|e| format!("Failed to stat {}: {e}", itunes.display()))?;
    if itunes_meta.file_type().is_symlink() {
        return Err(format!("iTunes must not be a symbolic link: {}", itunes.display()));
    }
    if !itunes_meta.file_type().is_dir() {
        return Ok(None);
    }
    find_child_ci_no_symlink(&itunes, "IC-Info.sidb")
}

fn latest_backup_path(backups_root: &Path, target: &[u8; 32]) -> Option<String> {
    let device_dir = backups_root.join(device_hex(target));
    let rd = fs::read_dir(&device_dir).ok()?;
    let mut candidates = Vec::new();
    for entry in rd.flatten() {
        let name = entry.file_name();
        let name_str = name.to_string_lossy();
        if name_str.starts_with('.') {
            continue;
        }
        let path = entry.path();
        if path.is_dir() && path.join(SNAPSHOT_MANIFEST).is_file() {
            candidates.push((name_str.into_owned(), path));
        }
    }
    candidates.sort_by(|a, b| a.0.cmp(&b.0));
    candidates
        .pop()
        .map(|(_, path)| path.to_string_lossy().into_owned())
}

fn device_hex(target: &[u8; 32]) -> String {
    let mut out = String::with_capacity(32);
    for byte in &target[..16] {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{byte:02x}");
    }
    out
}

fn sanitize_stage(stage: &str) -> Result<String, String> {
    let trimmed = stage.trim();
    if trimmed.is_empty() || trimmed.len() > 32 {
        return Err("Invalid backup stage label.".to_string());
    }
    let mut out = String::with_capacity(trimmed.len());
    for ch in trimmed.chars() {
        if ch.is_ascii_alphanumeric() || ch == '-' || ch == '_' {
            out.push(ch.to_ascii_lowercase());
        } else {
            return Err("Invalid backup stage label.".to_string());
        }
    }
    if out.starts_with('.') {
        return Err("Invalid backup stage label.".to_string());
    }
    Ok(out)
}

fn copy_dir_recursive_verified(
    src_dir: &Path,
    dest_dir: &Path,
    rel_prefix: &str,
    depth: usize,
    files: &mut Vec<SnapshotFileEntry>,
) -> Result<(), String> {
    if depth > MAX_WALK_DEPTH {
        return Err(format!(
            "Directory nested too deeply while backing up {rel_prefix}."
        ));
    }
    let rd = fs::read_dir(src_dir)
        .map_err(|e| format!("Failed to read {}: {e}", src_dir.display()))?;
    let mut children = Vec::new();
    for entry in rd {
        let entry = entry.map_err(|e| format!("Failed to read entry in {}: {e}", src_dir.display()))?;
        children.push(entry.path());
    }
    children.sort();

    for child in children {
        let Some(name) = child.file_name() else {
            continue;
        };
        let name_str = name.to_string_lossy();
        let rel_path = format!("{rel_prefix}/{name_str}");
        let meta = fs::symlink_metadata(&child)
            .map_err(|e| format!("Failed to stat {}: {e}", child.display()))?;
        if meta.file_type().is_symlink() {
            return Err(format!(
                "Refusing to follow symbolic link during backup: {rel_path}"
            ));
        }
        let dest = dest_dir.join(name);
        if meta.file_type().is_dir() {
            ensure_private_dir(&dest)?;
            copy_dir_recursive_verified(&child, &dest, &rel_path, depth + 1, files)?;
        } else if meta.file_type().is_file() {
            let (size, hash_hex) = copy_and_verify_private(&child, &dest, &rel_path)?;
            files.push(SnapshotFileEntry {
                rel_path,
                size,
                sha256: hash_hex,
            });
        }
    }
    Ok(())
}

fn copy_and_verify_private(
    src: &Path,
    dest: &Path,
    rel_path: &str,
) -> Result<(u64, String), String> {
    ensure_no_symlink_components(src)?;
    if let Some(parent) = dest.parent() {
        ensure_private_dir(parent)?;
    }

    let mut src_file =
        File::open(src).map_err(|e| format!("Failed to open {rel_path} for backup: {e}"))?;
    let mut dst_file = open_private_new_file(dest, rel_path)?;

    let mut buf = [0u8; COPY_BUF_LEN];
    let mut hasher = Sha256::new();
    let mut total = 0u64;
    loop {
        let n = src_file
            .read(&mut buf)
            .map_err(|e| format!("Failed to read {rel_path} during backup: {e}"))?;
        if n == 0 {
            break;
        }
        dst_file
            .write_all(&buf[..n])
            .map_err(|e| format!("Failed to write backup for {rel_path}: {e}"))?;
        hasher.update(&buf[..n]);
        total = total.saturating_add(n as u64);
    }
    dst_file
        .flush()
        .map_err(|e| format!("Failed to flush backup for {rel_path}: {e}"))?;
    dst_file
        .sync_data()
        .map_err(|e| format!("Failed to sync backup for {rel_path}: {e}"))?;
    drop(dst_file);

    let expected: [u8; 32] = hasher.finalize().into();
    verify_readback_hash(dest, &expected, rel_path)?;
    Ok((total, hex_digest(&expected)))
}

fn write_private_verified(dest: &Path, bytes: &[u8], label: &str) -> Result<(), String> {
    let mut file = open_private_new_file(dest, label)?;
    file.write_all(bytes)
        .map_err(|e| format!("Failed to write {label}: {e}"))?;
    file.flush()
        .map_err(|e| format!("Failed to flush {label}: {e}"))?;
    file.sync_data()
        .map_err(|e| format!("Failed to sync {label}: {e}"))?;
    drop(file);
    let expected: [u8; 32] = Sha256::digest(bytes).into();
    verify_readback_hash(dest, &expected, label)
}

fn write_private_atomic(dir: &Path, dest: &Path, bytes: &[u8]) -> Result<(), String> {
    let mut temp = tempfile::Builder::new()
        .prefix(".tmp-mode-")
        .tempfile_in(dir)
        .map_err(|e| format!("Failed to create temporary permissions file: {e}"))?;
    set_private_file_perms(temp.path())?;
    temp.write_all(bytes)
        .map_err(|e| format!("Failed to write original permissions state: {e}"))?;
    temp.as_file()
        .sync_data()
        .map_err(|e| format!("Failed to sync original permissions state: {e}"))?;
    temp.persist(dest)
        .map_err(|e| format!("Failed to save original permissions state: {e}"))?;
    Ok(())
}

fn open_private_new_file(path: &Path, label: &str) -> Result<File, String> {
    let mut opts = OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    opts.open(path)
        .map_err(|e| format!("Failed to create backup file {label}: {e}"))
}

fn set_private_dir_perms(path: &Path) -> Result<(), String> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(path, fs::Permissions::from_mode(0o700))
            .map_err(|e| format!("Failed to set private permissions on {}: {e}", path.display()))?;
    }
    #[cfg(not(unix))]
    {
        let _ = path;
    }
    Ok(())
}

fn set_private_file_perms(path: &Path) -> Result<(), String> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(path, fs::Permissions::from_mode(0o600))
            .map_err(|e| format!("Failed to set private permissions on {}: {e}", path.display()))?;
    }
    #[cfg(not(unix))]
    {
        let _ = path;
    }
    Ok(())
}

fn readonly_toggle_supported(sidb: &Path) -> bool {
    fs::symlink_metadata(sidb)
        .map(|m| m.file_type().is_file() && m.len() > 0)
        .unwrap_or(false)
}

fn capture_permissions(meta: &fs::Metadata) -> SavedPermissions {
    SavedPermissions {
        #[cfg(unix)]
        mode: {
            use std::os::unix::fs::PermissionsExt;
            meta.permissions().mode()
        },
        readonly: meta.permissions().readonly(),
    }
}

fn apply_readonly(sidb: &Path, meta: &fs::Metadata) -> Result<(), String> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let current = meta.permissions().mode();
        let ro_mode = current & !0o222;
        fs::set_permissions(sidb, fs::Permissions::from_mode(ro_mode))
            .map_err(|e| format!("Failed to mark IC-Info.sidb read-only: {e}"))
    }
    #[cfg(not(unix))]
    {
        let mut perms = meta.permissions();
        perms.set_readonly(true);
        fs::set_permissions(sidb, perms)
            .map_err(|e| format!("Failed to mark IC-Info.sidb read-only: {e}"))
    }
}

fn restore_writable(
    sidb: &Path,
    meta: &fs::Metadata,
    saved: Option<&SavedPermissions>,
) -> Result<(), String> {
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let restored = match saved {
            Some(s) if (s.mode & 0o222) != 0 => s.mode,
            _ => meta.permissions().mode() | 0o200,
        };
        fs::set_permissions(sidb, fs::Permissions::from_mode(restored))
            .map_err(|e| format!("Failed to restore IC-Info.sidb permissions: {e}"))
    }
    #[cfg(not(unix))]
    {
        let mut perms = meta.permissions();
        let _ = saved;
        perms.set_readonly(false);
        fs::set_permissions(sidb, perms)
            .map_err(|e| format!("Failed to restore IC-Info.sidb permissions: {e}"))
    }
}

fn hex_digest(bytes: &[u8; 32]) -> String {
    let mut out = String::with_capacity(64);
    for byte in bytes {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{byte:02x}");
    }
    out
}
