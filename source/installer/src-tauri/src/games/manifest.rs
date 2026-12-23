use serde::Deserialize;
use std::collections::HashMap;

use super::inventory::{normalize_rel_path, BundleInventory};

pub const CLASSIC_PLATFORM_ID: i64 = 3;

#[derive(Debug, Clone, Deserialize)]
pub struct GameManifest {
    #[serde(rename = "Name")]
    pub name: String,
    #[serde(rename = "Version")]
    pub version: String,
    #[serde(rename = "GUID")]
    pub guid: String,
    #[serde(rename = "Files")]
    pub files: Vec<ManifestFile>,
    #[serde(rename = "Platforms", default)]
    pub platforms: Vec<ManifestPlatform>,
}

#[derive(Debug, Clone, Deserialize)]
pub struct ManifestFile {
    #[serde(rename = "Path")]
    pub path: String,
    #[serde(rename = "Size", default)]
    pub size: Option<u64>,
    #[serde(rename = "DRM", default)]
    pub drm: bool,
    #[serde(rename = "Verify", default)]
    pub verify: bool,
}

#[derive(Debug, Clone, Deserialize)]
pub struct ManifestPlatform {
    #[serde(rename = "PlatformID")]
    pub platform_id: i64,
    #[serde(rename = "ExecutablePath", default)]
    pub executable_path: Option<String>,
}

/// Parse an XML or binary `Manifest.plist` and enforce required top-level fields.
pub fn parse_manifest(bytes: &[u8]) -> Result<GameManifest, String> {
    let manifest: GameManifest =
        plist::from_bytes(bytes).map_err(|e| format!("Invalid Manifest.plist: {e}"))?;
    if manifest.name.trim().is_empty() {
        return Err("Manifest.plist is missing a non-empty Name.".to_string());
    }
    if manifest.version.trim().is_empty() {
        return Err("Manifest.plist is missing a non-empty Version.".to_string());
    }
    if manifest.guid.trim().is_empty() {
        return Err("Manifest.plist is missing a non-empty GUID.".to_string());
    }
    if manifest.files.is_empty() {
        return Err("Manifest.plist has an empty Files list.".to_string());
    }
    Ok(manifest)
}

pub fn normalize_guid(raw: &str) -> String {
    raw.trim().to_ascii_uppercase()
}

pub fn is_safe_guid(guid: &str) -> bool {
    !guid.is_empty()
        && guid.len() <= 64
        && guid
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
}

/// Identify the Apple bundle layout. Only the device can verify authorization.
pub fn looks_like_apple_game(manifest: &GameManifest) -> bool {
    let has_eapp = manifest
        .files
        .iter()
        .any(|f| f.path.trim().to_ascii_lowercase().ends_with(".eapp"))
        || manifest.platforms.iter().any(|p| {
            p.executable_path
                .as_deref()
                .map(|ep| ep.trim().to_ascii_lowercase().ends_with(".eapp"))
                .unwrap_or(false)
        });
    if has_eapp {
        return false;
    }
    manifest.files.iter().any(|f| f.drm || f.verify)
}

/// Validate `Platforms` (`PlatformID == 3` with real `ExecutablePath`) and all
/// `Files` entries (safe paths, present in inventory, matching sizes).
/// Duplicate `Files` references (present in real Phase manifests) are permitted.
pub fn validate_against_inventory(
    manifest: &GameManifest,
    inventory: &BundleInventory,
) -> Result<(), String> {
    let by_ci: HashMap<&str, u64> = inventory
        .entries
        .iter()
        .map(|e| (e.ci_key.as_str(), e.size))
        .collect();

    let classic_platform = manifest
        .platforms
        .iter()
        .find(|p| p.platform_id == CLASSIC_PLATFORM_ID)
        .ok_or_else(|| {
            "Manifest.plist does not include an iPod Classic platform entry (PlatformID = 3)."
                .to_string()
        })?;

    let exec_raw = classic_platform
        .executable_path
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .ok_or_else(|| "Classic platform entry is missing ExecutablePath.".to_string())?;

    if exec_raw.to_ascii_lowercase().ends_with(".eapp") {
        return Err("Unsigned .eapp executables are not supported here.".to_string());
    }
    let exec_norm = normalize_rel_path(exec_raw)
        .map_err(|e| format!("Classic ExecutablePath is unsafe ({exec_raw}): {e}"))?;
    if by_ci
        .get(exec_norm.to_ascii_lowercase().as_str())
        .copied()
        .unwrap_or(0)
        == 0
    {
        return Err(format!(
            "Classic executable is missing or empty: {exec_raw}"
        ));
    }

    for f in &manifest.files {
        let norm = normalize_rel_path(&f.path)
            .map_err(|e| format!("Manifest Files entry is unsafe ({}): {e}", f.path))?;
        let key = norm.to_ascii_lowercase();
        let Some(&actual_size) = by_ci.get(key.as_str()) else {
            return Err(format!("Manifest file is missing from bundle: {}", f.path));
        };
        if let Some(expected_size) = f.size {
            if actual_size != expected_size {
                return Err(format!(
                    "Size mismatch for {}: manifest expects {} bytes, found {} bytes.",
                    f.path, expected_size, actual_size
                ));
            }
        }
    }

    // RetailOS checks the detached manifest signature before listing a game.
    // The manager checks only that the signature file is present.
    if by_ci.get("manifest.plist.p7b").copied().unwrap_or(0) == 0 {
        return Err("Missing Manifest.plist.p7b. Choose the complete game package so the iPod can check its signature.".into());
    }

    Ok(())
}
