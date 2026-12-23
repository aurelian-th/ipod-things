use crate::{
    plist::parse_manifest_plist,
    rvt_packer::{inspect_rvt, RvtError, MAX_RVT_BYTES},
    rvx::{parse_rvx, ExtensionType, Stability},
};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    fs,
    path::{Path, PathBuf},
    process::Command,
};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum DriveError {
    #[error("Folder is not a valid iPod storage root (missing iPod_Control, Revision, or firmware files)")]
    NotAnIpod,
    #[error("Failed to eject iPod: {0}")]
    EjectFailed(String),
    #[error("I/O error reading iPod drive: {0}")]
    Io(#[from] std::io::Error),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum FirmwareLayout {
    RevolaBackbone,
    RepriseBootloaderWithRevisionOs,
    RevolaRootLegacy,
    RepriseOs,
    Mixed,
    Fresh,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct InstalledExtension {
    pub id: String,
    pub name: String,
    pub version: String,
    pub author: String,
    pub extension_type: Option<ExtensionType>,
    pub stability: Option<Stability>,
    pub file_name: String,
    pub bytes: u64,
    pub sha256: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct InstalledTheme {
    pub id: String,
    pub name: String,
    pub appearances: Vec<String>,
    pub file_name: String,
    pub bytes: u64,
    pub sha256: String,
}

impl InstalledTheme {
    pub fn from_bytes(bytes: &[u8]) -> Result<Self, RvtError> {
        let meta = inspect_rvt(bytes)?;
        Ok(Self {
            file_name: format!("{}.rvt", meta.id),
            id: meta.id,
            name: meta.name,
            appearances: meta.appearances,
            bytes: bytes.len() as u64,
            sha256: sha256_hex(bytes),
        })
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct InstalledBundle {
    pub id: String,
    pub folder: String,
    pub kind: String,
    pub name: String,
    pub version: String,
    pub total_bytes: u64,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct IpodDriveSummary {
    pub root: String,
    pub label: String,
    pub layout: FirmwareLayout,
    pub has_revola_bin: bool,
    pub has_loader_bin: bool,
    pub has_reprise_osos: bool,
    pub has_root_revola_bin: bool,
    pub reprise_osos_matches_revola: bool,
    pub migration_recommended: bool,
    pub installed_firmware_version: Option<String>,
    #[serde(default)]
    pub themes_count: usize,
    pub extensions_count: usize,
    pub games_count: usize,
    pub reprise_games_count: usize,
    pub apple_games_count: usize,
    pub apps_count: usize,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct IpodScan {
    pub root: String,
    pub layout: FirmwareLayout,
    pub has_revola_bin: bool,
    pub revola_bin_sha256: Option<String>,
    pub has_loader_bin: bool,
    pub has_reprise_osos: bool,
    pub has_reprise_loader: bool,
    pub has_root_revola_bin: bool,
    pub has_root_loader_bin: bool,
    pub reprise_osos_matches_revola: bool,
    pub migration_recommended: bool,
    pub has_ipod_control: bool,
    pub installed_firmware_version: Option<String>,
    #[serde(default)]
    pub themes: Vec<InstalledTheme>,
    pub extensions: Vec<InstalledExtension>,
    pub games: Vec<InstalledBundle>,
    pub reprise_games: Vec<InstalledBundle>,
    pub apple_games_count: usize,
    pub apps: Vec<InstalledBundle>,
}

pub fn sha256_hex(bytes: &[u8]) -> String {
    hex::encode(Sha256::digest(bytes))
}

pub fn files_identical(a: &Path, b: &Path) -> bool {
    let Ok(ma) = fs::metadata(a) else {
        return false;
    };
    let Ok(mb) = fs::metadata(b) else {
        return false;
    };
    if !ma.is_file() || !mb.is_file() || ma.len() != mb.len() {
        return false;
    }
    let (Ok(ba), Ok(bb)) = (fs::read(a), fs::read(b)) else {
        return false;
    };
    sha256_hex(&ba) == sha256_hex(&bb)
}

pub fn resolve_ci_dir(parent: &Path, expected: &str) -> PathBuf {
    let exact = parent.join(expected);
    if exact.exists() {
        return exact;
    }
    if let Ok(entries) = fs::read_dir(parent) {
        for entry in entries.flatten() {
            let name = entry.file_name();
            if name.to_string_lossy().eq_ignore_ascii_case(expected) {
                return entry.path();
            }
        }
    }
    exact
}

pub fn looks_like_ipod_root(path: &Path) -> bool {
    path.is_dir()
        && (resolve_ci_dir(path, "iPod_Control").is_dir()
            || resolve_ci_dir(path, "Revision").is_dir()
            || resolve_ci_dir(path, "Revola").is_dir()
            || path.join("osos-cfw.bin").is_file()
            || path.join("revision.bin").is_file()
            || path.join("revola.bin").is_file())
}

pub fn detect_in_roots(mount_roots: &[PathBuf]) -> Vec<IpodDriveSummary> {
    let mut found = Vec::new();
    for root in mount_roots {
        if looks_like_ipod_root(root) {
            if let Ok(scan) = scan_ipod_root(root) {
                found.push(scan.summary());
            }
            continue;
        }
        let Ok(entries) = fs::read_dir(root) else {
            continue;
        };
        for entry in entries.flatten() {
            let candidate = entry.path();
            if looks_like_ipod_root(&candidate) {
                if let Ok(scan) = scan_ipod_root(&candidate) {
                    found.push(scan.summary());
                }
            }
        }
    }
    found.sort_by(|a, b| a.root.cmp(&b.root));
    found.dedup_by(|a, b| a.root == b.root);
    found
}

pub fn platform_mount_roots() -> Vec<PathBuf> {
    #[cfg(target_os = "linux")]
    {
        let mut roots = vec![
            PathBuf::from("/mnt"),
            PathBuf::from("/media"),
            PathBuf::from("/run/media"),
        ];
        if let Ok(user) = std::env::var("USER") {
            roots.push(PathBuf::from("/media").join(&user));
            roots.push(PathBuf::from("/run/media").join(&user));
        }
        roots
    }
    #[cfg(target_os = "macos")]
    {
        vec![PathBuf::from("/Volumes")]
    }
    #[cfg(target_os = "windows")]
    {
        ('D'..='Z')
            .map(|letter| PathBuf::from(format!("{letter}:\\")))
            .collect()
    }
}

pub fn detect_ipod_drives() -> Vec<IpodDriveSummary> {
    detect_in_roots(&platform_mount_roots())
}

impl IpodScan {
    pub fn summary(&self) -> IpodDriveSummary {
        let label = Path::new(&self.root)
            .file_name()
            .and_then(|s| s.to_str())
            .filter(|s| !s.is_empty())
            .unwrap_or(&self.root)
            .to_owned();
        IpodDriveSummary {
            root: self.root.clone(),
            label,
            layout: self.layout,
            has_revola_bin: self.has_revola_bin,
            has_loader_bin: self.has_loader_bin,
            has_reprise_osos: self.has_reprise_osos,
            has_root_revola_bin: self.has_root_revola_bin,
            reprise_osos_matches_revola: self.reprise_osos_matches_revola,
            migration_recommended: self.migration_recommended,
            installed_firmware_version: self.installed_firmware_version.clone(),
            themes_count: self.themes.len(),
            extensions_count: self.extensions.len(),
            games_count: self.games.len(),
            reprise_games_count: self.reprise_games.len(),
            apple_games_count: self.apple_games_count,
            apps_count: self.apps.len(),
        }
    }
}

fn dir_bytes(dir: &Path) -> u64 {
    fs::read_dir(dir)
        .ok()
        .into_iter()
        .flatten()
        .flatten()
        .filter_map(|e| e.metadata().ok())
        .filter(|m| m.is_file())
        .map(|m| m.len())
        .sum()
}

fn scan_bundles(dir: &Path, kind: &str) -> Vec<InstalledBundle> {
    let mut items = Vec::new();
    let Ok(entries) = fs::read_dir(dir) else {
        return items;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let plist_path = path.join("Manifest.plist");
        let Ok(xml) = fs::read_to_string(&plist_path) else {
            continue;
        };
        if let Ok(manifest) = parse_manifest_plist(&xml) {
            let folder = entry.file_name().to_string_lossy().into_owned();
            let id = if manifest.build_identifier.is_empty() {
                folder.clone()
            } else {
                manifest.build_identifier
            };
            items.push(InstalledBundle {
                id,
                folder: folder.clone(),
                kind: kind.into(),
                name: if manifest.name.is_empty() {
                    folder
                } else {
                    manifest.name
                },
                version: manifest.version,
                total_bytes: dir_bytes(&path),
            });
        }
    }
    items.sort_by(|a, b| a.id.cmp(&b.id));
    items
}

fn scan_games_ro(dir: &Path) -> (Vec<InstalledBundle>, usize) {
    let mut homebrew = Vec::new();
    let mut apple_count = 0usize;
    let Ok(entries) = fs::read_dir(dir) else {
        return (homebrew, apple_count);
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let plist_path = path.join("Manifest.plist");
        let Ok(xml) = fs::read_to_string(&plist_path) else {
            apple_count += 1;
            continue;
        };
        match parse_manifest_plist(&xml) {
            Ok(manifest) if !manifest.is_apple_signed() => {
                let folder = entry.file_name().to_string_lossy().into_owned();
                let id = if manifest.build_identifier.is_empty() {
                    folder.clone()
                } else {
                    manifest.build_identifier
                };
                homebrew.push(InstalledBundle {
                    id,
                    folder: folder.clone(),
                    kind: "game".into(),
                    name: if manifest.name.is_empty() {
                        folder
                    } else {
                        manifest.name
                    },
                    version: manifest.version,
                    total_bytes: dir_bytes(&path),
                });
            }
            _ => apple_count += 1,
        }
    }
    homebrew.sort_by(|a, b| a.id.cmp(&b.id));
    (homebrew, apple_count)
}

// A firmware image also contains strings such as "RevisionOS crash report".
pub fn extract_firmware_version(bytes: &[u8]) -> Option<String> {
    const PREFIX: &[u8] = b"RevisionOS ";
    let mut remaining = bytes;
    while let Some(i) = remaining.iter().position(|&c| c == PREFIX[0]) {
        let candidate = &remaining[i..];
        remaining = &candidate[1..];
        let Some(version) = candidate.strip_prefix(PREFIX) else {
            continue;
        };
        let len = version
            .iter()
            .take(32)
            .take_while(|&&c| c.is_ascii_alphanumeric() || matches!(c, b'.' | b'_' | b'-'))
            .count();
        let token = &version[..len];
        let number = token.strip_prefix(b"v").unwrap_or(token);
        if number.first().is_some_and(u8::is_ascii_digit) {
            return String::from_utf8(token.to_vec()).ok();
        }
    }
    None
}

pub fn active_root(root: &Path) -> PathBuf {
    let revision = resolve_ci_dir(root, "Revision");
    let revola = resolve_ci_dir(root, "Revola");
    if !revision.is_dir() && revola.is_dir() {
        revola
    } else {
        revision
    }
}

fn scan_themes(dir: &Path) -> Vec<InstalledTheme> {
    let mut themes = Vec::new();
    let Ok(entries) = fs::read_dir(dir) else {
        return themes;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        if !path
            .extension()
            .is_some_and(|e| e.eq_ignore_ascii_case("rvt"))
            || !entry
                .metadata()
                .is_ok_and(|m| m.is_file() && m.len() <= MAX_RVT_BYTES as u64)
        {
            continue;
        }
        let Ok(bytes) = fs::read(path) else { continue };
        if let Ok(mut theme) = InstalledTheme::from_bytes(&bytes) {
            theme.file_name = entry.file_name().to_string_lossy().into_owned();
            themes.push(theme);
        }
    }
    themes.sort_by(|a, b| (&a.id, &a.file_name).cmp(&(&b.id, &b.file_name)));
    themes
}

pub fn scan_ipod_root(root: &Path) -> Result<IpodScan, DriveError> {
    if !looks_like_ipod_root(root) {
        return Err(DriveError::NotAnIpod);
    }

    let revision_dir = resolve_ci_dir(root, "Revision");
    let revola_dir = resolve_ci_dir(root, "Revola");
    let ipod_control_dir = resolve_ci_dir(root, "iPod_Control");
    let rev_firmware_bin =
        resolve_ci_dir(&resolve_ci_dir(&revision_dir, "Firmware"), "revision.bin");
    let rev_loader_bin = resolve_ci_dir(&revision_dir, "Firmware").join("loader.bin");
    let legacy_revola_fw_bin = resolve_ci_dir(&revola_dir, "Firmware").join("revola.bin");
    let legacy_revola_loader_bin = resolve_ci_dir(&revola_dir, "Firmware").join("loader.bin");
    let firmware_bin = if rev_firmware_bin.is_file() {
        rev_firmware_bin.clone()
    } else if resolve_ci_dir(root, "revision.bin").is_file() {
        resolve_ci_dir(root, "revision.bin")
    } else {
        legacy_revola_fw_bin.clone()
    };
    let loader_bin = if rev_loader_bin.is_file() {
        rev_loader_bin.clone()
    } else {
        legacy_revola_loader_bin.clone()
    };
    let active_root_dir = &active_root(root);
    let themes = scan_themes(&resolve_ci_dir(active_root_dir, "Themes"));
    let legacy_bin = resolve_ci_dir(root, "revola.bin");
    let legacy_loader = resolve_ci_dir(root, "loader.bin");
    let reprise_osos = resolve_ci_dir(root, "osos-cfw.bin");
    let reprise_loader = resolve_ci_dir(root, "cfw-loader.bin");

    let has_firmware_bin = firmware_bin.is_file();
    let has_firmware_loader = loader_bin.is_file();
    let has_legacy_revola_dir = revola_dir.is_dir() && !rev_firmware_bin.is_file();
    let has_root_revola_bin = legacy_bin.is_file();
    let has_root_loader_bin = legacy_loader.is_file();
    let has_reprise_osos = reprise_osos.is_file();
    let has_reprise_loader = reprise_loader.is_file();
    let reprise_osos_matches_revola = files_identical(&reprise_osos, &firmware_bin);

    let mut extensions = Vec::new();
    if let Ok(entries) = fs::read_dir(resolve_ci_dir(active_root_dir, "Extensions")) {
        for entry in entries.flatten() {
            let path = entry.path();
            if path.extension().and_then(|s| s.to_str()) != Some("rvx") {
                continue;
            }
            let Ok(bytes) = fs::read(&path) else {
                continue;
            };
            if let Ok(meta) = parse_rvx(&bytes) {
                extensions.push(InstalledExtension {
                    id: meta.id,
                    name: meta.name,
                    version: meta.version,
                    author: meta.author,
                    extension_type: meta.extension_type,
                    stability: meta.stability,
                    file_name: entry.file_name().to_string_lossy().into_owned(),
                    bytes: bytes.len() as u64,
                    sha256: sha256_hex(&bytes),
                });
            }
        }
    }
    extensions.sort_by(|a, b| a.id.cmp(&b.id));

    let games = scan_bundles(&resolve_ci_dir(active_root_dir, "Games"), "game");
    let (reprise_games, apple_games_count) = scan_games_ro(&resolve_ci_dir(&ipod_control_dir, "Games_RO"));
    let apps = scan_bundles(&resolve_ci_dir(active_root_dir, "Apps"), "app");

    let has_revola_backbone_files = has_firmware_bin
        || has_firmware_loader
        || !themes.is_empty()
        || !extensions.is_empty()
        || !games.is_empty()
        || !apps.is_empty();
    let has_revola_root_legacy = has_root_revola_bin || has_root_loader_bin;
    let has_reprise = has_reprise_osos || has_reprise_loader || !reprise_games.is_empty();

    let layout = if reprise_osos_matches_revola
        && !has_revola_root_legacy
        && reprise_games.is_empty()
    {
        FirmwareLayout::RepriseBootloaderWithRevisionOs
    } else if (has_reprise && (has_revola_backbone_files || has_revola_root_legacy))
        || (has_revola_backbone_files && has_revola_root_legacy)
    {
        FirmwareLayout::Mixed
    } else if has_reprise {
        FirmwareLayout::RepriseOs
    } else if has_revola_root_legacy {
        FirmwareLayout::RevolaRootLegacy
    } else if revision_dir.is_dir() || revola_dir.is_dir() {
        FirmwareLayout::RevolaBackbone
    } else {
        FirmwareLayout::Fresh
    };

    let bin_path = if has_firmware_bin {
        Some(firmware_bin)
    } else if has_root_revola_bin {
        Some(legacy_bin)
    } else {
        None
    };

    let (revola_bin_sha256, installed_firmware_version) = bin_path
        .as_ref()
        .and_then(|p| fs::read(p).ok())
        .map(|bytes| (Some(sha256_hex(&bytes)), extract_firmware_version(&bytes)))
        .unwrap_or_default();

    let migration_recommended = has_root_revola_bin
        || has_root_loader_bin
        || has_legacy_revola_dir
        || !reprise_games.is_empty()
        || ((has_reprise_osos || has_reprise_loader) && !reprise_osos_matches_revola);

    Ok(IpodScan {
        root: root.to_string_lossy().into_owned(),
        layout,
        has_revola_bin: has_firmware_bin || has_root_revola_bin,
        revola_bin_sha256,
        installed_firmware_version,
        themes,
        has_loader_bin: has_firmware_loader || has_root_loader_bin,
        has_reprise_osos,
        has_reprise_loader,
        has_root_revola_bin,
        has_root_loader_bin,
        reprise_osos_matches_revola,
        migration_recommended,
        has_ipod_control: ipod_control_dir.is_dir(),
        extensions,
        games,
        reprise_games,
        apple_games_count,
        apps,
    })
}

pub fn parse_windows_drive_letter(path: &str) -> Option<char> {
    let stripped = path.trim().trim_start_matches(r"\\?\");
    let mut chars = stripped.chars();
    let letter = chars.next()?.to_ascii_uppercase();
    let colon = chars.next()?;
    if colon != ':' || !('A'..='Z').contains(&letter) || letter == 'C' {
        return None;
    }
    Some(letter)
}

pub fn parse_proc_mount_source(mounts_content: &str, target: &Path) -> Option<String> {
    let target_str = target.to_string_lossy();
    let canonical = fs::canonicalize(target).ok();
    for line in mounts_content.lines() {
        let mut parts = line.split_whitespace();
        let Some(dev_raw) = parts.next() else {
            continue;
        };
        let Some(mnt_raw) = parts.next() else {
            continue;
        };
        let mnt = mnt_raw.replace("\\040", " ");
        if mnt == target_str.as_ref()
            || canonical
                .as_ref()
                .is_some_and(|c| c.to_string_lossy() == mnt)
        {
            return Some(dev_raw.replace("\\040", " "));
        }
    }
    None
}

fn command_stderr(output: &std::process::Output) -> String {
    let err = String::from_utf8_lossy(&output.stderr).trim().to_string();
    if err.is_empty() {
        String::from_utf8_lossy(&output.stdout).trim().to_string()
    } else {
        err
    }
}

pub fn parse_linux_parent_disk(pkname_stdout: &str, block: &str) -> String {
    if let Some(name) = pkname_stdout
        .lines()
        .map(str::trim)
        .find(|line| !line.is_empty())
    {
        return if name.starts_with("/dev/") {
            name.to_owned()
        } else {
            format!("/dev/{name}")
        };
    }
    if block.starts_with("/dev/") {
        let base = block.trim_end_matches(|c: char| c.is_ascii_digit());
        if (base.contains("nvme") || base.contains("mmcblk"))
            && base.ends_with('p')
            && base.len() < block.len()
        {
            return base[..base.len() - 1].to_owned();
        }
        if !base.is_empty() && base.len() < block.len() {
            return base.to_owned();
        }
    }
    block.to_owned()
}

pub fn eject_ipod_root(root: &Path) -> Result<String, DriveError> {
    if !looks_like_ipod_root(root) {
        return Err(DriveError::NotAnIpod);
    }

    #[cfg(target_os = "macos")]
    {
        let root_str = root.to_string_lossy().into_owned();
        let out = Command::new("diskutil").args(["eject", &root_str]).output()?;
        if out.status.success() {
            return Ok(format!(
                "Safely ejected {}. You can now disconnect your iPod.",
                root.display()
            ));
        }
        return Err(DriveError::EjectFailed(command_stderr(&out)));
    }

    #[cfg(target_os = "linux")]
    {
        let root_str = root.to_string_lossy().into_owned();
        let findmnt_dev = Command::new("findmnt")
            .args(["-n", "-o", "SOURCE", "--target", &root_str])
            .output()
            .ok()
            .filter(|o| o.status.success())
            .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
            .filter(|s| !s.is_empty());

        let proc_dev = fs::read_to_string("/proc/mounts")
            .ok()
            .and_then(|txt| parse_proc_mount_source(&txt, root));

        let dev = findmnt_dev.or(proc_dev);
        let parent_disk = dev.as_deref().map(|block| {
            let pkname = Command::new("lsblk")
                .args(["-no", "PKNAME", block])
                .output()
                .ok()
                .filter(|o| o.status.success())
                .map(|o| String::from_utf8_lossy(&o.stdout).into_owned())
                .unwrap_or_default();
            parse_linux_parent_disk(&pkname, block)
        });
        let success_msg = format!(
            "Safely ejected {}. Wait for \"OK to disconnect\" on your iPod, then unplug it.",
            root.display()
        );
        let mut last_err = String::new();

        if let Some(ref block) = dev {
            let parent = parent_disk.as_deref().unwrap_or(block.as_str());
            if let Ok(unmount) = Command::new("udisksctl")
                .args(["unmount", "-b", block, "--no-user-interaction"])
                .output()
            {
                if unmount.status.success() {
                    let mut power_err = String::new();
                    if let Ok(power_off) = Command::new("udisksctl")
                        .args(["power-off", "-b", parent, "--no-user-interaction"])
                        .output()
                    {
                        if power_off.status.success() {
                            return Ok(success_msg);
                        }
                        power_err = command_stderr(&power_off);
                    }
                    if let Ok(ej) = Command::new("eject").arg(parent).output() {
                        if ej.status.success() {
                            return Ok(success_msg);
                        }
                        if power_err.is_empty() {
                            power_err = command_stderr(&ej);
                        }
                    }
                    if parent != block.as_str() {
                        if let Ok(power_off) = Command::new("udisksctl")
                            .args(["power-off", "-b", block, "--no-user-interaction"])
                            .output()
                        {
                            if power_off.status.success() {
                                return Ok(success_msg);
                            }
                            if power_err.is_empty() {
                                power_err = command_stderr(&power_off);
                            }
                        }
                    }
                    return Err(DriveError::EjectFailed(format!(
                        "Unmounted {}, but could not eject/power off {}: {}. Eject it from your file manager before unplugging.",
                        root.display(),
                        parent,
                        if power_err.is_empty() {
                            "device power-off failed".to_string()
                        } else {
                            power_err
                        }
                    )));
                }
                last_err = command_stderr(&unmount);
            }
        }

        if let Ok(gio) = Command::new("gio").args(["mount", "-e", &root_str]).output() {
            if gio.status.success() {
                if let Some(ref parent) = parent_disk {
                    let _ = Command::new("udisksctl")
                        .args(["power-off", "-b", parent, "--no-user-interaction"])
                        .output();
                }
                return Ok(success_msg);
            }
            if last_err.is_empty() {
                last_err = command_stderr(&gio);
            }
        }

        let eject_target = parent_disk.as_deref().unwrap_or(root_str.as_str());
        if let Ok(ej) = Command::new("eject").arg(eject_target).output() {
            if ej.status.success() {
                return Ok(success_msg);
            }
            if last_err.is_empty() {
                last_err = command_stderr(&ej);
            }
        }

        return Err(DriveError::EjectFailed(if last_err.is_empty() {
            format!("Could not unmount {}", root.display())
        } else {
            last_err
        }));
    }

    #[cfg(target_os = "windows")]
    {
        let letter = parse_windows_drive_letter(&root.to_string_lossy()).ok_or_else(|| {
            DriveError::EjectFailed(format!(
                "Cannot determine removable drive letter from {}",
                root.display()
            ))
        })?;
        let script = format!(
            "(New-Object -ComObject Shell.Application).NameSpace(17).ParseName('{letter}:').InvokeVerb('Eject')"
        );
        let out = Command::new("powershell")
            .args(["-NoProfile", "-NonInteractive", "-Command", &script])
            .output()?;
        if out.status.success() {
            return Ok(format!(
                "Safely ejected {}. You can now disconnect your iPod.",
                root.display()
            ));
        }
        return Err(DriveError::EjectFailed(command_stderr(&out)));
    }

    #[cfg(not(any(target_os = "macos", target_os = "linux", target_os = "windows")))]
    {
        Err(DriveError::EjectFailed(
            "Drive ejection is not supported on this platform".into(),
        ))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rvx::test_helpers::build_test_rvx;
    use tempfile::tempdir;

    #[test]
    fn extracts_revisionos_version_only_from_version_strings() {
        for (bytes, expected) in [
            (
                b"RevisionOS Phase 1\0RevisionOS crash report\0RevisionOS 1.80.0\0".as_slice(),
                Some("1.80.0"),
            ),
            (b"RevisionOS 0.0.0-dev (dirty)", Some("0.0.0-dev")),
            (b"RevisionOS v1.2.3-rc_4+build", Some("v1.2.3-rc_4")),
            (
                b"RevisionOS 123456789012345678901234567890123",
                Some("12345678901234567890123456789012"),
            ),
            (b"RevisionOS info\0RevisionOS ", None),
            (b"RevolaOS 1.2.3", None),
        ] {
            assert_eq!(extract_firmware_version(bytes).as_deref(), expected);
        }
    }

    #[test]
    fn scans_valid_themes_in_the_active_directory() {
        let root = tempdir().unwrap();
        let path = root.path();
        let bytes = crate::rvt_packer::tests::sample_theme();
        for folder in ["Revola", "revision"] {
            let dir = path.join(folder).join("themes");
            fs::create_dir_all(&dir).unwrap();
            let file = format!("{folder}.RVT");
            fs::write(dir.join(&file), &bytes).unwrap();
            fs::write(dir.join("broken.rvt"), b"RVT0").unwrap();
            fs::write(dir.join("other.bin"), &bytes).unwrap();
            let scan = scan_ipod_root(path).unwrap();
            assert_eq!(scan.summary().themes_count, 1);
            assert_eq!(scan.themes[0].file_name, file);
            assert_eq!(scan.themes[0].sha256, sha256_hex(&bytes));
            assert_eq!(scan.themes[0].appearances, ["light"]);
        }
        fs::create_dir(path.join("revision/Firmware")).unwrap();
        fs::write(
            path.join("revision/Firmware/revision.bin"),
            b"RevisionOS 1.80.0",
        )
        .unwrap();
        let scan = scan_ipod_root(path).unwrap();
        assert_eq!(scan.installed_firmware_version.as_deref(), Some("1.80.0"));
        assert_eq!(
            scan.summary().installed_firmware_version,
            scan.installed_firmware_version
        );
    }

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

    #[test]
    fn scans_mock_disk_mode_ipod() {
        let dir = tempdir().unwrap();
        let ipod = dir.path().join("IPOD");
        fs::create_dir_all(ipod.join("iPod_Control")).unwrap();
        fs::create_dir_all(ipod.join("Revision/Firmware")).unwrap();
        fs::create_dir_all(ipod.join("Revision/Extensions")).unwrap();
        fs::create_dir_all(ipod.join("Revision/Games/2048")).unwrap();
        fs::write(ipod.join("Revision/Firmware/revision.bin"), b"firmware").unwrap();

        fs::write(
            ipod.join("Revision/Extensions/hold-standby-clock.rvx"),
            build_test_rvx(
                "hold-standby-clock",
                "Hold Standby Clock",
                "1.0.0",
                "0xAu",
                2 | (2 << 2),
            ),
        )
        .unwrap();
        fs::write(ipod.join("Revision/Games/2048/Manifest.plist"), SAMPLE_EAPP_PLIST).unwrap();

        let detected = detect_in_roots(&[dir.path().to_path_buf()]);
        assert_eq!(detected.len(), 1);
        assert_eq!(detected[0].extensions_count, 1);
        assert_eq!(detected[0].games_count, 1);
        assert!(!detected[0].migration_recommended);

        let scan = scan_ipod_root(&ipod).unwrap();
        assert_eq!(scan.layout, FirmwareLayout::RevolaBackbone);
        assert!(scan.has_revola_bin);
        assert_eq!(scan.extensions[0].id, "hold-standby-clock");
        assert_eq!(scan.games[0].id, "2048");
    }

    #[test]
    fn filters_apple_games_and_detects_renamed_revision_layout() {
        let dir = tempdir().unwrap();

        let ipod = dir.path().join("RENAMED");
        fs::create_dir_all(ipod.join("iPod_Control/Games_RO/1D000")).unwrap();
        fs::create_dir_all(ipod.join("iPod_Control/Games_RO/2048")).unwrap();
        fs::create_dir_all(ipod.join("Revision/Firmware")).unwrap();
        fs::write(ipod.join("Revision/Firmware/revision.bin"), b"same-firmware").unwrap();
        fs::write(ipod.join("Revision/Firmware/loader.bin"), b"loader").unwrap();
        fs::write(ipod.join("osos-cfw.bin"), b"same-firmware").unwrap();
        fs::write(ipod.join("cfw-loader.bin"), b"loader").unwrap();
        fs::write(
            ipod.join("iPod_Control/Games_RO/1D000/Manifest.plist"),
            SAMPLE_APPLE_DRM_PLIST,
        )
        .unwrap();
        fs::write(
            ipod.join("iPod_Control/Games_RO/2048/Manifest.plist"),
            SAMPLE_EAPP_PLIST,
        )
        .unwrap();

        let scan = scan_ipod_root(&ipod).unwrap();
        assert_eq!(scan.apple_games_count, 1);
        assert_eq!(scan.reprise_games.len(), 1);
        assert_eq!(scan.reprise_games[0].id, "2048");
        assert!(scan.reprise_osos_matches_revola);

        fs::remove_dir_all(ipod.join("iPod_Control/Games_RO/2048")).unwrap();
        let clean_scan = scan_ipod_root(&ipod).unwrap();
        assert_eq!(
            clean_scan.layout,
            FirmwareLayout::RepriseBootloaderWithRevisionOs
        );
        assert!(!clean_scan.migration_recommended);
    }

    #[test]
    fn detects_legacy_revola_layout() {
        let dir = tempdir().unwrap();
        let legacy_ipod = dir.path().join("LEGACY");
        fs::create_dir_all(legacy_ipod.join("iPod_Control")).unwrap();
        fs::write(legacy_ipod.join("revola.bin"), b"legacy-revola").unwrap();
        fs::write(legacy_ipod.join("loader.bin"), b"legacy-loader").unwrap();

        let legacy_scan = scan_ipod_root(&legacy_ipod).unwrap();
        assert_eq!(legacy_scan.layout, FirmwareLayout::RevolaRootLegacy);
        assert!(legacy_scan.has_root_revola_bin);
        assert!(legacy_scan.has_root_loader_bin);
        assert!(legacy_scan.migration_recommended);
    }

    #[test]
    fn eject_helpers_parse_drive_letters_mounts_and_reject_non_ipods() {
        assert_eq!(parse_windows_drive_letter(r"E:\"), Some('E'));
        assert_eq!(parse_windows_drive_letter(r"\\?\f:\iPod"), Some('F'));
        assert_eq!(parse_windows_drive_letter(r"C:\"), None);

        let mounts = "/dev/nvme0n1p2 / ext4 rw 0 0\n/dev/sdb1 /run/media/phantom/0XAU_S\\040IPOD vfat rw 0 0\n";
        assert_eq!(
            parse_proc_mount_source(mounts, Path::new("/run/media/phantom/0XAU_S IPOD")).as_deref(),
            Some("/dev/sdb1")
        );

        let empty_dir = tempdir().unwrap();
        assert!(matches!(
            eject_ipod_root(empty_dir.path()),
            Err(DriveError::NotAnIpod)
        ));

        assert_eq!(parse_linux_parent_disk("sdb\n", "/dev/sdb1"), "/dev/sdb");
        assert_eq!(parse_linux_parent_disk("", "/dev/sdb1"), "/dev/sdb");
        assert_eq!(
            parse_linux_parent_disk("", "/dev/nvme0n1p1"),
            "/dev/nvme0n1"
        );
        assert_eq!(parse_linux_parent_disk("", "/dev/sdb"), "/dev/sdb");
    }
}
