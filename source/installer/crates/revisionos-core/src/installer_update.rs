use crate::sync::compare_versions;
use semver::Version;
use serde::{Deserialize, Serialize};
use std::{cmp::Ordering, time::Duration};

pub const INSTALLER_RELEASES_API: &str =
    "https://api.github.com/repos/aurelian-th/ipod-things/releases";
pub const INSTALLER_RELEASES_PAGE: &str =
    "https://github.com/aurelian-th/ipod-things/releases";

const INSTALLER_ASSET_SUFFIXES: &[&str] =
    &[".dmg", ".exe", ".msi", ".appimage", ".deb", ".rpm"];

#[derive(Clone, Debug, Deserialize)]
pub struct GitHubReleaseAsset {
    pub name: String,
}

#[derive(Clone, Debug, Deserialize)]
pub struct GitHubRelease {
    pub tag_name: String,
    #[serde(default)]
    pub name: Option<String>,
    pub html_url: String,
    #[serde(default)]
    pub body: Option<String>,
    #[serde(default)]
    pub draft: bool,
    #[serde(default)]
    pub prerelease: bool,
    #[serde(default)]
    pub assets: Vec<GitHubReleaseAsset>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize)]
pub struct InstallerReleaseCheck {
    pub latest_version: Option<String>,
    pub release_url: Option<String>,
    pub release_notes: Option<String>,
}

fn is_installer_asset(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    INSTALLER_ASSET_SUFFIXES
        .iter()
        .any(|suffix| lower.ends_with(suffix))
}

fn is_installer_release(release: &GitHubRelease) -> bool {
    if release.draft {
        return false;
    }
    let tag_lower = release.tag_name.to_ascii_lowercase();
    tag_lower.starts_with("manager-v")
        || tag_lower.starts_with("installer-v")
        || release.assets.iter().any(|a| is_installer_asset(&a.name))
}

fn parse_semver_token(raw: &str) -> Option<String> {
    let trimmed = raw.trim().trim_start_matches(['v', 'V']);
    let end = trimmed
        .find(|c: char| !(c.is_ascii_alphanumeric() || matches!(c, '.' | '-')))
        .unwrap_or(trimmed.len());
    let candidate = trimmed[..end].trim_end_matches(['.', '-']);
    Version::parse(candidate).ok()?;
    Some(candidate.to_string())
}

fn find_version_after_marker(text: &str, markers: &[&str]) -> Option<String> {
    let lower = text.to_ascii_lowercase();
    for marker in markers {
        let mut offset = 0;
        while let Some(pos) = lower[offset..].find(marker) {
            let start = offset + pos + marker.len();
            if let Some(ver) = parse_semver_token(&text[start..]) {
                return Some(ver);
            }
            offset = start;
        }
    }
    None
}

fn extract_release_version(release: &GitHubRelease) -> Option<String> {
    let tag = release.tag_name.trim();
    // Only trust tags explicitly scoped to the desktop app (manager-v* / installer-v*).
    // Bare vX.Y.Z tags are RevisionOS firmware versions (e.g. v1.74.0) and must not be
    // compared against the Revision Manager app version.
    for prefix in [
        "manager-v",
        "manager-V",
        "manager_v",
        "installer-v",
        "installer-V",
        "installer_v",
    ] {
        if let Some(rest) = tag.strip_prefix(prefix) {
            if Version::parse(rest).is_ok() {
                return Some(rest.to_string());
            }
        }
    }

    if let Some(title) = release.name.as_deref() {
        if let Some(ver) =
            find_version_after_marker(title, &["manager v", "manager ", "installer v", "installer "])
        {
            return Some(ver);
        }
    }

    for asset in &release.assets {
        if !is_installer_asset(&asset.name) {
            continue;
        }
        if let Some(ver) = find_version_after_marker(
            &asset.name,
            &["manager_", "manager-", "installer_", "installer-"],
        ) {
            return Some(ver);
        }
    }
    None
}

fn summarize_release_notes(body: Option<&str>) -> Option<String> {
    let text = body?.trim();
    if text.is_empty() {
        return None;
    }
    let count = text.chars().count();
    if count <= 400 {
        return Some(text.to_string());
    }
    let truncated: String = text.chars().take(397).collect();
    Some(format!("{}...", truncated.trim_end()))
}

pub fn find_newer_installer_release(
    current_version: &str,
    releases: &[GitHubRelease],
) -> InstallerReleaseCheck {
    let mut best_version: Option<String> = None;
    let mut best_url: Option<String> = None;
    let mut best_notes: Option<String> = None;

    for release in releases {
        if !is_installer_release(release) {
            continue;
        }
        let Some(candidate) = extract_release_version(release) else {
            continue;
        };
        if compare_versions(current_version, &candidate) != Ordering::Less {
            continue;
        }
        let dominates = best_version
            .as_deref()
            .is_none_or(|prev| compare_versions(prev, &candidate) == Ordering::Less);
        if dominates {
            best_version = Some(candidate);
            best_url = Some(release.html_url.clone());
            best_notes = summarize_release_notes(release.body.as_deref());
        }
    }

    InstallerReleaseCheck {
        latest_version: best_version,
        release_url: best_url,
        release_notes: best_notes,
    }
}

pub fn check_latest_installer_release(
    current_version: &str,
) -> Result<InstallerReleaseCheck, String> {
    let client = reqwest::blocking::Client::builder()
        .user_agent(concat!("revisionos-installer/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(10))
        .build()
        .map_err(|e| e.to_string())?;
    let response = client
        .get(INSTALLER_RELEASES_API)
        .header("Accept", "application/vnd.github+json")
        .query(&[("per_page", 20)])
        .send()
        .and_then(reqwest::blocking::Response::error_for_status)
        .map_err(|e| format!("Could not check for installer updates: {e}"))?;
    let releases: Vec<GitHubRelease> =
        serde_json::from_reader(response).map_err(|e| e.to_string())?;
    Ok(find_newer_installer_release(current_version, &releases))
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn existing_v030_release_does_not_trigger_update_for_v031() {
        let releases: Vec<GitHubRelease> = serde_json::from_value(json!([
            {
                "tag_name": "RevisionOS",
                "name": "RevisionOS v1.74.0 (Installer v0.3.0)",
                "html_url": "https://github.com/aurelian-th/ipod-things/releases/tag/RevisionOS",
                "body": "Initial release.",
                "draft": false,
                "prerelease": true,
                "assets": [
                    { "name": "RevisionOS.Installer_0.3.0_universal.dmg" }
                ]
            }
        ]))
        .unwrap();
        let res = find_newer_installer_release("0.3.1", &releases);
        assert_eq!(res.latest_version, None);
    }

    #[test]
    fn detects_newer_tag_title_and_asset_releases_skipping_drafts() {
        let releases: Vec<GitHubRelease> = serde_json::from_value(json!([
            {
                "tag_name": "installer-v9.9.9",
                "name": "Draft",
                "html_url": "https://example.invalid/draft",
                "draft": true,
                "assets": [{ "name": "RevisionOS.Installer_9.9.9_universal.dmg" }]
            },
            {
                "tag_name": "docs-only",
                "name": "Installer v8.0.0",
                "html_url": "https://example.invalid/docs",
                "draft": false,
                "assets": [{ "name": "notes.txt" }]
            },
            {
                "tag_name": "installer-v0.3.2",
                "name": "RevisionOS Installer 0.3.2",
                "html_url": "https://github.com/aurelian-th/ipod/releases/tag/installer-v0.3.2",
                "body": "Updated Store design and custom repos.",
                "draft": false,
                "assets": []
            },
            {
                "tag_name": "release-2026",
                "name": "RevisionOS v1.75.0 (Installer v0.4.0)",
                "html_url": "https://github.com/aurelian-th/ipod-things/releases/tag/release-2026",
                "body": "Newer release",
                "draft": false,
                "assets": [{ "name": "RevisionOS.Installer_0.4.0_universal.dmg" }]
            }
        ]))
        .unwrap();

        let only_tag = find_newer_installer_release("0.3.1", &releases[..3]);
        assert_eq!(only_tag.latest_version.as_deref(), Some("0.3.2"));
        assert_eq!(
            only_tag.release_url.as_deref(),
            Some("https://github.com/aurelian-th/ipod/releases/tag/installer-v0.3.2")
        );
        assert_eq!(
            only_tag.release_notes.as_deref(),
            Some("Updated Store design and custom repos.")
        );

        let highest = find_newer_installer_release("0.3.1", &releases);
        assert_eq!(highest.latest_version.as_deref(), Some("0.4.0"));

        let manager_releases: Vec<GitHubRelease> = serde_json::from_value(json!([
            {
                "tag_name": "manager-v0.5.0",
                "name": "Revision Manager 0.5.0",
                "html_url": "https://github.com/aurelian-th/ipod/releases/tag/manager-v0.5.0",
                "body": "Renamed app to Revision Manager and added Music sync.",
                "draft": false,
                "assets": [{ "name": "Revision.Manager_0.5.0_universal.dmg" }]
            },
            {
                "tag_name": "notes-only",
                "name": "Changelog",
                "html_url": "https://example.invalid/asset-only",
                "draft": false,
                "assets": [{ "name": "Revision.Manager_0.5.1_amd64.deb" }]
            }
        ]))
        .unwrap();
        let manager_tag = find_newer_installer_release("0.3.3", &manager_releases[..1]);
        assert_eq!(manager_tag.latest_version.as_deref(), Some("0.5.0"));
        let manager_asset = find_newer_installer_release("0.3.3", &manager_releases);
        assert_eq!(manager_asset.latest_version.as_deref(), Some("0.5.1"));
    }

    #[test]
    fn falls_back_to_installer_asset_filename_when_tag_and_title_lack_version() {
        let releases: Vec<GitHubRelease> = serde_json::from_value(json!([
            {
                "tag_name": "latest-build",
                "name": "RevisionOS Build",
                "html_url": "https://example.invalid/latest",
                "draft": false,
                "assets": [{ "name": "RevisionOS.Installer_0.3.5_amd64.AppImage" }]
            }
        ]))
        .unwrap();
        let res = find_newer_installer_release("0.3.1", &releases);
        assert_eq!(res.latest_version.as_deref(), Some("0.3.5"));
    }

    #[test]
    fn os_version_tag_with_old_installer_assets_does_not_trigger_false_update() {
        let releases: Vec<GitHubRelease> = serde_json::from_value(json!([
            {
                "tag_name": "v1.74.0",
                "name": "RevisionOS v1.74.0 (Installer v0.3.0)",
                "html_url": "https://github.com/aurelian-th/ipod-things/releases/tag/v1.74.0",
                "body": "Initial RevisionOS release.",
                "draft": false,
                "prerelease": true,
                "assets": [
                    { "name": "RevisionOS.Installer_0.3.0_universal.dmg" },
                    { "name": "RevisionOS.Installer_0.3.0_x64_en-US.msi" }
                ]
            },
            {
                "tag_name": "v1.78.0",
                "name": "RevisionOS v1.78.0",
                "html_url": "https://github.com/aurelian-th/ipod-things/releases/tag/v1.78.0",
                "body": "OS firmware bundle only.",
                "draft": false,
                "prerelease": false,
                "assets": [
                    { "name": "classic-manifest.json" },
                    { "name": "revisionos-classic-1.78.0.zip" }
                ]
            },
            {
                "tag_name": "manager-v0.4.1",
                "name": "Revision Manager v0.4.1",
                "html_url": "https://github.com/aurelian-th/ipod-things/releases/tag/manager-v0.4.1",
                "body": "Current app release.",
                "draft": false,
                "prerelease": false,
                "assets": [
                    { "name": "Revision.Manager_0.4.1_universal.dmg" }
                ]
            }
        ]))
        .unwrap();
        let res = find_newer_installer_release("0.4.1", &releases);
        assert_eq!(res.latest_version, None);
    }
}
