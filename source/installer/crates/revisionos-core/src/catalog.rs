use crate::rvx::ExtensionType;
use serde::{Deserialize, Serialize};
use std::{collections::BTreeMap, time::Duration};
use thiserror::Error;

pub const DEFAULT_CATALOG_URL: &str =
    "https://raw.githubusercontent.com/aurelian-th/ipod-things/main/catalog.json";

#[derive(Debug, Error)]
pub enum CatalogError {
    #[error("Unsupported catalog schema {0}")]
    UnsupportedSchema(u32),
    #[error("Invalid repository source: {0}")]
    InvalidRepo(String),
    #[error("Catalog failed integrity validation: {0}")]
    InvalidCatalog(String),
    #[error("Invalid catalog JSON: {0}")]
    Json(#[from] serde_json::Error),
    #[error("Failed to fetch catalog: {0}")]
    Http(#[from] reqwest::Error),
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct RepoSourceStatus {
    pub repo: String,
    #[serde(default)]
    pub name: Option<String>,
    #[serde(default)]
    pub description: Option<String>,
    #[serde(default)]
    pub maintainer: Option<String>,
    #[serde(default)]
    pub website: Option<String>,
    #[serde(default)]
    pub icon: Option<String>,
    pub url: String,
    #[serde(default)]
    pub official: bool,
    pub ok: bool,
    pub error: Option<String>,
    pub added_extensions: usize,
    pub added_games: usize,
    pub added_apps: usize,
    #[serde(default)]
    pub total_extensions: usize,
    #[serde(default)]
    pub total_games: usize,
    #[serde(default)]
    pub total_apps: usize,
    #[serde(default)]
    pub skipped_duplicates: usize,
    #[serde(default)]
    pub skipped_incompatible: usize,
    #[serde(default)]
    pub extensions: Vec<ExtensionItem>,
    #[serde(default)]
    pub games: Vec<BundleItem>,
    #[serde(default)]
    pub apps: Vec<BundleItem>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Catalog {
    pub schema: u32,
    pub repo: String,
    #[serde(default)]
    pub repo_name: Option<String>,
    #[serde(default)]
    pub repo_description: Option<String>,
    #[serde(default)]
    pub maintainer: Option<String>,
    #[serde(default)]
    pub website: Option<String>,
    #[serde(default)]
    pub repo_icon: Option<String>,
    #[serde(default)]
    pub branch: String,
    #[serde(default)]
    pub backbone_disclaimer: String,
    #[serde(default)]
    pub custom_build_notice: String,
    #[serde(default)]
    pub whats_new: Vec<WhatsNewItem>,
    #[serde(default)]
    pub categories: Vec<Category>,
    #[serde(default)]
    pub firmware: FirmwareCatalog,
    #[serde(default)]
    pub extensions: Vec<ExtensionItem>,
    #[serde(default)]
    pub games: Vec<BundleItem>,
    #[serde(default)]
    pub apps: Vec<BundleItem>,
    #[serde(default)]
    pub sources: Vec<RepoSourceStatus>,
    #[serde(default)]
    pub themes: Vec<ThemeItem>,
    #[serde(default)]
    pub apple_game_previews: Vec<AppleGamePreview>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct AppleGamePreview {
    pub guid: String,
    pub name: String,
    pub screenshots: Vec<String>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct ThemeItem {
    pub id: String,
    pub name: String,
    pub author: String,
    pub version: String,
    pub appearances: Vec<String>,
    pub description: String,
    pub preview_colors: BTreeMap<String, BTreeMap<String, String>>,
    pub file: String,
    pub bytes: u64,
    pub sha256: String,
    pub url: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Category {
    pub id: ExtensionType,
    pub label: String,
    pub description: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct WhatsNewItem {
    pub id: String,
    pub title: String,
    pub summary: String,
    pub version: String,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct FirmwareCatalog {
    pub name: String,
    pub version: String,
    pub api: String,
    pub target: String,
    pub checks: usize,
    pub output_bytes: usize,
    pub requires_custom_build: bool,
    pub files: BTreeMap<String, FirmwareFile>,
}

impl Default for FirmwareCatalog {
    fn default() -> Self {
        Self {
            name: String::new(),
            version: String::new(),
            api: "0.0".into(),
            target: String::new(),
            checks: 0,
            output_bytes: 0,
            requires_custom_build: false,
            files: BTreeMap::new(),
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct FirmwareFile {
    pub path: String,
    pub bytes: u64,
    pub sha256: String,
    pub url: String,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct ExtensionVersion {
    pub version: String,
    #[serde(default)]
    pub date: String,
    #[serde(default)]
    pub changelog: String,
    pub api: String,
    pub file: String,
    pub bytes: u64,
    pub sha256: String,
    pub url: String,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct ExtensionItem {
    pub id: String,
    pub name: String,
    #[serde(rename = "type")]
    pub extension_type: ExtensionType,
    pub version: String,
    pub author: String,
    #[serde(default)]
    pub note: String,
    pub stability: String,
    pub api: String,
    #[serde(default)]
    pub default_enabled: bool,
    #[serde(default)]
    pub requires_custom_core: bool,
    pub description: String,
    #[serde(default)]
    pub changelog: String,
    pub file: String,
    pub bytes: u64,
    pub sha256: String,
    pub url: String,
    #[serde(default)]
    pub icon: Option<String>,
    #[serde(default)]
    pub versions: Vec<ExtensionVersion>,
    #[serde(default)]
    pub source_repo: Option<String>,
    #[serde(default)]
    pub source_url: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct BundleVersion {
    pub version: String,
    #[serde(default)]
    pub date: String,
    #[serde(default)]
    pub changelog: String,
    pub total_bytes: u64,
    pub files: Vec<BundleFile>,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct BundleItem {
    pub id: String,
    pub folder: String,
    pub kind: String,
    pub name: String,
    pub version: String,
    pub author: String,
    #[serde(default)]
    pub note: String,
    pub description: String,
    #[serde(default)]
    pub changelog: String,
    pub total_bytes: u64,
    pub files: Vec<BundleFile>,
    #[serde(default)]
    pub icon: Option<String>,
    #[serde(default)]
    pub screenshots: Vec<String>,
    #[serde(default)]
    pub versions: Vec<BundleVersion>,
    #[serde(default)]
    pub source_repo: Option<String>,
    #[serde(default)]
    pub source_url: Option<String>,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct BundleFile {
    pub name: String,
    pub path: String,
    pub bytes: u64,
    pub sha256: String,
    pub url: String,
}

pub fn is_valid_sha256_hex(s: &str) -> bool {
    s.len() == 64 && s.bytes().all(|b| b.is_ascii_hexdigit())
}

pub fn is_valid_png_icon_url(url: &str) -> bool {
    let trimmed = url.trim();
    let lower = trimmed.to_ascii_lowercase();
    let path_part = lower.split(['?', '#']).next().unwrap_or(&lower);
    trimmed.starts_with("https://") && path_part.ends_with(".png")
}

fn is_valid_repo_ident(s: &str) -> bool {
    !s.is_empty()
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'.'))
}

pub fn normalize_catalog_url(input: &str) -> Result<String, CatalogError> {
    let trimmed = input.trim();
    if trimmed.is_empty() {
        return Err(CatalogError::InvalidRepo("Empty repository URL".into()));
    }
    if trimmed.starts_with("http://") {
        return Err(CatalogError::InvalidRepo(
            "Only HTTPS repository URLs are allowed".into(),
        ));
    }
    if trimmed.starts_with("https://") {
        if trimmed.ends_with(".json") {
            return Ok(trimmed.to_string());
        }
        if let Some(gh_rest) = trimmed.strip_prefix("https://github.com/") {
            let parts: Vec<&str> = gh_rest
                .trim_end_matches('/')
                .split('/')
                .filter(|p| !p.is_empty())
                .collect();
            let (owner, raw_repo, branch) = match parts.as_slice() {
                [owner, repo] => (*owner, repo.strip_suffix(".git").unwrap_or(repo), "main"),
                [owner, repo, "tree", branch] => {
                    (*owner, repo.strip_suffix(".git").unwrap_or(repo), *branch)
                }
                _ => {
                    return Err(CatalogError::InvalidRepo(format!(
                        "Unsupported GitHub repository URL: {trimmed}"
                    )))
                }
            };
            if !is_valid_repo_ident(owner)
                || !is_valid_repo_ident(raw_repo)
                || !is_valid_repo_ident(branch)
            {
                return Err(CatalogError::InvalidRepo(format!(
                    "Invalid characters in repository reference '{trimmed}'"
                )));
            }
            return Ok(format!(
                "https://raw.githubusercontent.com/{owner}/{raw_repo}/{branch}/catalog.json"
            ));
        }
        return Err(CatalogError::InvalidRepo(format!(
            "Custom HTTPS catalog URL must end with .json: {trimmed}"
        )));
    }
    let clean = trimmed.trim_end_matches('/');
    let (repo_part, branch) = match clean.split_once('@') {
        Some((r, b)) if !b.trim().is_empty() => (r, b.trim()),
        Some(_) => {
            return Err(CatalogError::InvalidRepo(format!(
                "Missing branch after @ in '{trimmed}'"
            )))
        }
        None => (clean, "main"),
    };
    let mut parts = repo_part.split('/');
    let (Some(owner), Some(raw_repo), None) = (parts.next(), parts.next(), parts.next()) else {
        return Err(CatalogError::InvalidRepo(format!(
            "Expected owner/repo[@branch], https://github.com/owner/repo, or https://.../catalog.json, got '{trimmed}'"
        )));
    };
    let repo = raw_repo.strip_suffix(".git").unwrap_or(raw_repo);
    if !is_valid_repo_ident(owner) || !is_valid_repo_ident(repo) || !is_valid_repo_ident(branch) {
        return Err(CatalogError::InvalidRepo(format!(
            "Invalid characters in repository reference '{trimmed}'"
        )));
    }
    Ok(format!(
        "https://raw.githubusercontent.com/{owner}/{repo}/{branch}/catalog.json"
    ))
}

pub fn parse_api_minor(api: &str) -> Option<(u32, u32)> {
    let mut parts = api.trim().trim_start_matches('v').split('.');
    let maj = parts.next()?.parse::<u32>().ok()?;
    let min = parts.next()?.parse::<u32>().ok()?;
    Some((maj, min))
}

pub fn api_compatible(item_api: &str, core_api: &str) -> bool {
    match (parse_api_minor(item_api), parse_api_minor(core_api)) {
        (Some((imaj, imin)), Some((cmaj, cmin))) => imaj == cmaj && imin <= cmin,
        _ => false,
    }
}

pub fn validate_catalog_integrity(catalog: &Catalog) -> Result<(), CatalogError> {
    if let Some(icon) = catalog.repo_icon.as_ref().filter(|s| !s.trim().is_empty()) {
        if !is_valid_png_icon_url(icon) {
            return Err(CatalogError::InvalidCatalog(format!(
                "Repository '{}' icon must be an HTTPS .png URL",
                catalog.repo
            )));
        }
    }
    for ext in &catalog.extensions {
        if !ext.url.starts_with("https://") {
            return Err(CatalogError::InvalidCatalog(format!(
                "Extension '{}' URL must use HTTPS",
                ext.id
            )));
        }
        if !is_valid_sha256_hex(&ext.sha256) {
            return Err(CatalogError::InvalidCatalog(format!(
                "Extension '{}' has invalid sha256",
                ext.id
            )));
        }
        if let Some(icon) = ext.icon.as_ref().filter(|s| !s.trim().is_empty()) {
            if !is_valid_png_icon_url(icon) {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Extension '{}' icon must be an HTTPS .png URL",
                    ext.id
                )));
            }
        }
        if !api_compatible(&ext.api, &catalog.firmware.api) && catalog.firmware.api != "0.0" {
            // Allow listing so UI can display compatibility status, but ensure version string parses cleanly
            if parse_api_minor(&ext.api).is_none() {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Extension '{}' has invalid api version '{}'",
                    ext.id, ext.api
                )));
            }
        }
        for ver in &ext.versions {
            if !ver.url.starts_with("https://") {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Extension '{}' version '{}' URL must use HTTPS",
                    ext.id, ver.version
                )));
            }
            if !is_valid_sha256_hex(&ver.sha256) {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Extension '{}' version '{}' has invalid sha256",
                    ext.id, ver.version
                )));
            }
            if parse_api_minor(&ver.api).is_none() {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Extension '{}' version '{}' has invalid api version '{}'",
                    ext.id, ver.version, ver.api
                )));
            }
        }
    }
    for bundle in catalog.games.iter().chain(catalog.apps.iter()) {
        if let Some(icon) = bundle.icon.as_ref().filter(|s| !s.trim().is_empty()) {
            if !is_valid_png_icon_url(icon) {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Bundle '{}' icon must be an HTTPS .png URL",
                    bundle.id
                )));
            }
        }
        for shot in &bundle.screenshots {
            if !shot.trim().starts_with("https://") {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Bundle '{}' screenshot URL must use HTTPS",
                    bundle.id
                )));
            }
        }
        for file in &bundle.files {
            if !file.url.starts_with("https://") {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Bundle '{}' file '{}' URL must use HTTPS",
                    bundle.id, file.name
                )));
            }
            if !is_valid_sha256_hex(&file.sha256) {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Bundle '{}' file '{}' has invalid sha256",
                    bundle.id, file.name
                )));
            }
        }
        for ver in &bundle.versions {
            for file in &ver.files {
                if !file.url.starts_with("https://") {
                    return Err(CatalogError::InvalidCatalog(format!(
                        "Bundle '{}' version '{}' file '{}' URL must use HTTPS",
                        bundle.id, ver.version, file.name
                    )));
                }
                if !is_valid_sha256_hex(&file.sha256) {
                    return Err(CatalogError::InvalidCatalog(format!(
                        "Bundle '{}' version '{}' file '{}' has invalid sha256",
                        bundle.id, ver.version, file.name
                    )));
                }
            }
        }
    }
    for preview in &catalog.apple_game_previews {
        if preview.guid.trim().is_empty() {
            return Err(CatalogError::InvalidCatalog(
                "Apple game preview must have a non-empty guid".into(),
            ));
        }
        for shot in &preview.screenshots {
            if !shot.trim().starts_with("https://") {
                return Err(CatalogError::InvalidCatalog(format!(
                    "Apple game preview '{}' screenshot URL must use HTTPS",
                    preview.guid
                )));
            }
        }
    }
    Ok(())
}

fn default_repo_website(catalog: &Catalog) -> Option<String> {
    if let Some(site) = catalog.website.as_ref().filter(|s| !s.trim().is_empty()) {
        return Some(site.clone());
    }
    let trimmed = catalog.repo.trim();
    let mut parts = trimmed.split('/');
    if let (Some(owner), Some(repo), None) = (parts.next(), parts.next(), parts.next()) {
        if is_valid_repo_ident(owner) && is_valid_repo_ident(repo) {
            return Some(format!("https://github.com/{owner}/{repo}"));
        }
    }
    None
}

pub fn merge_catalogs(
    mut primary: Catalog,
    extras: Vec<(String, Result<Catalog, String>)>,
) -> Catalog {
    use std::collections::HashSet;

    let core_api = primary.firmware.api.clone();
    let mut ext_ids: HashSet<String> = primary.extensions.iter().map(|e| e.id.clone()).collect();
    let mut theme_ids: HashSet<String> = primary.themes.iter().map(|t| t.id.clone()).collect();
    let mut game_ids: HashSet<String> = primary.games.iter().map(|g| g.id.clone()).collect();
    let mut app_ids: HashSet<String> = primary.apps.iter().map(|a| a.id.clone()).collect();
    let mut apple_preview_guids: HashSet<String> = primary
        .apple_game_previews
        .iter()
        .map(|p| p.guid.to_ascii_uppercase())
        .collect();

    let mut statuses = vec![RepoSourceStatus {
        repo: primary.repo.clone(),
        name: primary.repo_name.clone(),
        description: primary.repo_description.clone(),
        maintainer: primary.maintainer.clone(),
        website: default_repo_website(&primary),
        icon: primary.repo_icon.clone(),
        url: DEFAULT_CATALOG_URL.to_string(),
        official: true,
        ok: true,
        error: None,
        added_extensions: primary.extensions.len(),
        added_games: primary.games.len(),
        added_apps: primary.apps.len(),
        total_extensions: primary.extensions.len(),
        total_games: primary.games.len(),
        total_apps: primary.apps.len(),
        skipped_duplicates: 0,
        skipped_incompatible: 0,
        extensions: Vec::new(),
        games: Vec::new(),
        apps: Vec::new(),
    }];

    for (url, res) in extras {
        match res {
            Ok(extra) => {
                if let Err(err) = validate_catalog_integrity(&extra) {
                    statuses.push(RepoSourceStatus {
                        repo: extra.repo.clone(),
                        name: extra.repo_name.clone(),
                        description: extra.repo_description.clone(),
                        maintainer: extra.maintainer.clone(),
                        website: default_repo_website(&extra),
                        icon: extra.repo_icon.clone(),
                        url,
                        official: false,
                        ok: false,
                        error: Some(err.to_string()),
                        added_extensions: 0,
                        added_games: 0,
                        added_apps: 0,
                        total_extensions: 0,
                        total_games: 0,
                        total_apps: 0,
                        skipped_duplicates: 0,
                        skipped_incompatible: 0,
                        extensions: Vec::new(),
                        games: Vec::new(),
                        apps: Vec::new(),
                    });
                    continue;
                }
                let mut added_ext = 0usize;
                let mut added_games = 0usize;
                let mut added_apps = 0usize;
                let mut skipped_duplicates = 0usize;
                let mut skipped_incompatible = 0usize;
                let mut source_extensions = Vec::new();
                let mut source_games = Vec::new();
                let mut source_apps = Vec::new();
                let repo_label = extra.repo.clone();
                let source_website = default_repo_website(&extra);
                let source_name = extra.repo_name.clone();
                let source_description = extra.repo_description.clone();
                let source_maintainer = extra.maintainer.clone();
                let source_icon = extra.repo_icon.clone();

                for mut ext in extra.extensions {
                    if !api_compatible(&ext.api, &core_api) {
                        skipped_incompatible += 1;
                        continue;
                    }
                    ext.source_repo = Some(repo_label.clone());
                    ext.source_url = Some(url.clone());
                    if ext_ids.insert(ext.id.clone()) {
                        primary.extensions.push(ext.clone());
                        added_ext += 1;
                    } else {
                        skipped_duplicates += 1;
                    }
                    source_extensions.push(ext);
                }
                for theme in extra.themes {
                    if theme_ids.insert(theme.id.clone()) {
                        primary.themes.push(theme);
                    } else {
                        skipped_duplicates += 1;
                    }
                }
                for mut game in extra.games {
                    game.source_repo = Some(repo_label.clone());
                    game.source_url = Some(url.clone());
                    if game_ids.insert(game.id.clone()) {
                        primary.games.push(game.clone());
                        added_games += 1;
                    } else {
                        skipped_duplicates += 1;
                    }
                    source_games.push(game);
                }
                for mut app in extra.apps {
                    app.source_repo = Some(repo_label.clone());
                    app.source_url = Some(url.clone());
                    if app_ids.insert(app.id.clone()) {
                        primary.apps.push(app.clone());
                        added_apps += 1;
                    } else {
                        skipped_duplicates += 1;
                    }
                    source_apps.push(app);
                }
                for preview in extra.apple_game_previews {
                    if apple_preview_guids.insert(preview.guid.to_ascii_uppercase()) {
                        primary.apple_game_previews.push(preview);
                    }
                }
                statuses.push(RepoSourceStatus {
                    repo: repo_label,
                    name: source_name,
                    description: source_description,
                    maintainer: source_maintainer,
                    website: source_website,
                    icon: source_icon,
                    url,
                    official: false,
                    ok: true,
                    error: None,
                    added_extensions: added_ext,
                    added_games,
                    added_apps,
                    total_extensions: source_extensions.len(),
                    total_games: source_games.len(),
                    total_apps: source_apps.len(),
                    skipped_duplicates,
                    skipped_incompatible,
                    extensions: source_extensions,
                    games: source_games,
                    apps: source_apps,
                });
            }
            Err(err) => {
                statuses.push(RepoSourceStatus {
                    repo: url.clone(),
                    name: None,
                    description: None,
                    maintainer: None,
                    website: None,
                    icon: None,
                    url,
                    official: false,
                    ok: false,
                    error: Some(err),
                    added_extensions: 0,
                    added_games: 0,
                    added_apps: 0,
                    total_extensions: 0,
                    total_games: 0,
                    total_apps: 0,
                    skipped_duplicates: 0,
                    skipped_incompatible: 0,
                    extensions: Vec::new(),
                    games: Vec::new(),
                    apps: Vec::new(),
                });
            }
        }
    }

    primary.sources = statuses;
    primary
}

pub fn parse_catalog(bytes: &[u8]) -> Result<Catalog, CatalogError> {
    let catalog: Catalog = serde_json::from_slice(bytes)?;
    if catalog.schema != 1 {
        return Err(CatalogError::UnsupportedSchema(catalog.schema));
    }
    Ok(catalog)
}

pub fn fetch_catalog(url: &str) -> Result<Catalog, CatalogError> {
    let normalized = normalize_catalog_url(url)?;
    let client = reqwest::blocking::Client::builder()
        .user_agent(concat!("revisionos-installer/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(30))
        .build()?;
    let bytes = client.get(&normalized).send()?.error_for_status()?.bytes()?;
    parse_catalog(&bytes)
}

pub fn fetch_merged_catalog(
    primary_url: &str,
    extra_urls: &[String],
) -> Result<Catalog, CatalogError> {
    let primary = fetch_catalog(primary_url)?;
    let mut extras = Vec::new();
    let mut seen = std::collections::HashSet::new();
    seen.insert(normalize_catalog_url(primary_url).unwrap_or_else(|_| primary_url.to_string()));

    for raw in extra_urls {
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            continue;
        }
        match normalize_catalog_url(trimmed) {
            Ok(norm) => {
                if !seen.insert(norm.clone()) {
                    continue;
                }
                let res = fetch_catalog(&norm).map_err(|e| e.to_string());
                extras.push((norm, res));
            }
            Err(e) => {
                extras.push((trimmed.to_string(), Err(e.to_string())));
            }
        }
    }
    Ok(merge_catalogs(primary, extras))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    #[test]
    fn theme_catalogs_support_missing_fields_and_keep_primary_ids() {
        let mut primary = parse_catalog(br#"{"schema":1,"repo":"primary"}"#).unwrap();
        assert!(primary.themes.is_empty());
        primary.themes.push(ThemeItem {
            id: "flat".into(),
            name: "Flat".into(),
            ..Default::default()
        });
        let extra = parse_catalog(br##"{"schema":1,"repo":"extra","themes":[
            {"id":"flat"},
            {"id":"custom","preview_colors":{"light":{"text":"#001122"}}}
        ]}"##).unwrap();
        let merged = merge_catalogs(primary, vec![("https://example.org/catalog.json".into(), Ok(extra))]);
        assert_eq!(merged.themes.len(), 2);
        assert_eq!(merged.themes[0].name, "Flat");
        assert_eq!(merged.themes[1].preview_colors["light"]["text"], "#001122");
        assert_eq!(merged.sources[1].skipped_duplicates, 1);
    }

    #[test]
    fn parses_synthetic_and_optional_real_catalog() {
        let sample = serde_json::json!({
            "schema": 1,
            "repo": "aurelian-th/ipod-things",
            "repo_name": "RevisionOS Official",
            "maintainer": "0xAu",
            "branch": "main",
            "backbone_disclaimer": "RevisionOS native /Revision/ layout",
            "custom_build_notice": "Use RevisionOS revision.bin",
            "whats_new": [],
            "categories": [
                { "id": "customization", "label": "Customization", "description": "Look and feel" }
            ],
            "firmware": {
                "name": "RevisionOS Core",
                "version": "1.74.0",
                "api": "1.74",
                "target": "classic7g",
                "checks": 172,
                "output_bytes": 10728704,
                "requires_custom_build": true,
                "files": {}
            },
            "extensions": [],
            "games": [],
            "apps": []
        });
        let parsed = parse_catalog(&serde_json::to_vec(&sample).unwrap()).unwrap();
        assert_eq!(parsed.schema, 1);
        assert_eq!(parsed.repo_name.as_deref(), Some("RevisionOS Official"));

        let sha_good = "b".repeat(64);
        let minimal_community = serde_json::json!({
            "schema": 1,
            "repo": "community/extra-mods",
            "repo_name": "Community Mods",
            "repo_icon": "https://raw.githubusercontent.com/community/extra-mods/main/icon.png",
            "maintainer": "community",
            "extensions": [
                {
                    "id": "mod-a",
                    "name": "Mod A",
                    "type": "utility",
                    "version": "1.0.0",
                    "author": "community",
                    "stability": "beta",
                    "api": "1.74",
                    "description": "Minimal repo package",
                    "icon": "https://raw.githubusercontent.com/community/extra-mods/main/Extensions/mod-a.png",
                    "file": "Extensions/mod-a.rvx",
                    "bytes": 64,
                    "sha256": sha_good,
                    "url": "https://raw.githubusercontent.com/community/extra-mods/main/Extensions/mod-a.rvx"
                }
            ]
        });
        let parsed_min = parse_catalog(&serde_json::to_vec(&minimal_community).unwrap()).unwrap();
        assert_eq!(parsed_min.firmware.api, "0.0");
        validate_catalog_integrity(&parsed_min).unwrap();

        let mut bad_icon = parsed_min.clone();
        bad_icon.repo_icon = Some("https://example.com/icon.jpg".into());
        assert!(validate_catalog_integrity(&bad_icon).is_err());

        let path = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
            .join("../../../ipod-things/catalog.json");
        if path.is_file() {
            let raw = std::fs::read(&path).unwrap();
            let catalog = parse_catalog(&raw).unwrap();
            assert!(catalog.extensions.len() >= 25);
            assert!(catalog.games.len() >= 2);
            assert!(catalog.apps.len() >= 1);
            assert_eq!(catalog.categories.len(), 6);
            assert!(catalog.firmware.files.contains_key("firmware.json"));
            validate_catalog_integrity(&catalog).unwrap();
        }
    }

    #[test]
    fn custom_repo_normalization_integrity_api_and_merge() {
        assert_eq!(
            normalize_catalog_url("alice/my-repo").unwrap(),
            "https://raw.githubusercontent.com/alice/my-repo/main/catalog.json"
        );
        assert_eq!(
            normalize_catalog_url("alice/my-repo@dev").unwrap(),
            "https://raw.githubusercontent.com/alice/my-repo/dev/catalog.json"
        );
        assert_eq!(
            normalize_catalog_url("https://github.com/alice/my-repo").unwrap(),
            "https://raw.githubusercontent.com/alice/my-repo/main/catalog.json"
        );
        assert_eq!(
            normalize_catalog_url("https://github.com/alice/my-repo.git").unwrap(),
            "https://raw.githubusercontent.com/alice/my-repo/main/catalog.json"
        );
        assert_eq!(
            normalize_catalog_url("https://github.com/alice/my-repo/tree/dev").unwrap(),
            "https://raw.githubusercontent.com/alice/my-repo/dev/catalog.json"
        );
        assert_eq!(
            normalize_catalog_url("https://example.com/custom/catalog.json").unwrap(),
            "https://example.com/custom/catalog.json"
        );
        assert!(normalize_catalog_url("http://insecure.example/catalog.json").is_err());

        assert!(api_compatible("1.74", "1.74"));
        assert!(api_compatible("1.70", "1.74"));
        assert!(!api_compatible("1.80", "1.74"));
        assert!(!api_compatible("2.0", "1.74"));

        let sha_good = "a".repeat(64);
        let mk_ext = |id: &str, api: &str| ExtensionItem {
            id: id.into(),
            name: id.into(),
            extension_type: ExtensionType::Utility,
            version: "1.0.0".into(),
            author: "Community".into(),
            note: String::new(),
            stability: "beta".into(),
            api: api.into(),
            default_enabled: false,
            requires_custom_core: false,
            description: "Desc".into(),
            changelog: "Init".into(),
            file: format!("{id}.rvx"),
            bytes: 128,
            sha256: sha_good.clone(),
            url: format!("https://example.com/{id}.rvx"),
            icon: None,
            versions: vec![ExtensionVersion {
                version: "0.9.0".into(),
                date: "2026-11-20".into(),
                changelog: "Older build".into(),
                api: api.into(),
                file: format!("Archive/Extensions/{id}/{id}-0.9.0.rvx"),
                bytes: 100,
                sha256: sha_good.clone(),
                url: format!("https://example.com/Archive/Extensions/{id}/{id}-0.9.0.rvx"),
            }],
            source_repo: None,
            source_url: None,
        };
        let mut primary: Catalog = serde_json::from_value(serde_json::json!({
            "schema": 1,
            "repo": "aurelian-th/ipod-things",
            "repo_name": "RevisionOS Official",
            "maintainer": "0xAu",
            "branch": "main",
            "backbone_disclaimer": "",
            "custom_build_notice": "",
            "whats_new": [],
            "categories": [],
            "firmware": {
                "name": "RevisionOS Core",
                "version": "1.74.0",
                "api": "1.74",
                "target": "classic7g",
                "checks": 1,
                "output_bytes": 1,
                "requires_custom_build": true,
                "files": {}
            },
            "extensions": [mk_ext("official-ext", "1.74")],
            "games": [],
            "apps": []
        }))
        .unwrap();
        primary.extensions[0].versions = vec![];

        let mut bad_hist = primary.clone();
        bad_hist.extensions = vec![mk_ext("bad-ver", "1.74")];
        bad_hist.extensions[0].versions[0].sha256 = "not-hex".into();
        assert!(validate_catalog_integrity(&bad_hist).is_err());

        let mut third_party = primary.clone();
        third_party.repo = "alice/extra-rvx".into();
        third_party.repo_name = Some("Alice's Package Repo".into());
        third_party.maintainer = Some("Alice".into());
        third_party.repo_icon = Some("https://example.com/alice.png".into());
        third_party.extensions = vec![
            mk_ext("official-ext", "1.74"), // duplicate kept source-locally, skipped in primary
            mk_ext("too-new-ext", "1.90"),  // incompatible API skipped
            mk_ext("community-ext", "1.73"),
        ];

        let merged = merge_catalogs(
            primary,
            vec![
                (
                    "https://raw.githubusercontent.com/alice/extra-rvx/main/catalog.json".into(),
                    Ok(third_party),
                ),
                (
                    "https://raw.githubusercontent.com/bob/broken/main/catalog.json".into(),
                    Err("404 Not Found".into()),
                ),
            ],
        );

        assert_eq!(merged.extensions.len(), 2);
        assert_eq!(merged.extensions[0].source_repo, None);
        assert_eq!(merged.extensions[1].id, "community-ext");
        assert_eq!(
            merged.extensions[1].source_repo.as_deref(),
            Some("alice/extra-rvx")
        );
        assert_eq!(merged.sources.len(), 3);
        assert!(merged.sources[0].official);
        assert!(!merged.sources[1].official);
        assert!(merged.sources[1].ok);
        assert_eq!(
            merged.sources[1].name.as_deref(),
            Some("Alice's Package Repo")
        );
        assert_eq!(
            merged.sources[1].icon.as_deref(),
            Some("https://example.com/alice.png")
        );
        assert_eq!(merged.sources[1].maintainer.as_deref(), Some("Alice"));
        assert_eq!(
            merged.sources[1].website.as_deref(),
            Some("https://github.com/alice/extra-rvx")
        );
        assert_eq!(merged.sources[1].added_extensions, 1);
        assert_eq!(merged.sources[1].total_extensions, 2);
        assert_eq!(merged.sources[1].extensions.len(), 2);
        assert_eq!(merged.sources[1].skipped_duplicates, 1);
        assert_eq!(merged.sources[1].skipped_incompatible, 1);
        assert!(!merged.sources[2].ok);
    }

    #[test]
    fn bundle_screenshots_and_apple_game_previews_validate_and_merge() {
        let sha_good = "c".repeat(64);
        let mk_game = |id: &str, name: &str, shots: Vec<&str>| BundleItem {
            id: id.into(),
            folder: id.into(),
            kind: "game".into(),
            name: name.into(),
            version: "1.0.0".into(),
            author: "Author".into(),
            note: String::new(),
            description: "Game".into(),
            changelog: String::new(),
            total_bytes: 16,
            files: vec![BundleFile {
                name: "Manifest.plist".into(),
                path: format!("Games/{id}/Manifest.plist"),
                bytes: 16,
                sha256: sha_good.clone(),
                url: format!("https://example.com/Games/{id}/Manifest.plist"),
            }],
            icon: None,
            screenshots: shots.into_iter().map(String::from).collect(),
            versions: vec![],
            source_repo: None,
            source_url: None,
        };

        let mut primary = parse_catalog(br#"{"schema":1,"repo":"primary/repo"}"#).unwrap();
        assert!(primary.apple_game_previews.is_empty());
        primary.games.push(mk_game(
            "doodlejump",
            "Doodle Jump",
            vec!["https://example.com/Games/DoodleJump/Screenshots/01.png"],
        ));
        primary.apple_game_previews.push(AppleGamePreview {
            guid: "1D000".into(),
            name: "Vortex".into(),
            screenshots: vec!["https://example.com/AppleGamePreviews/1D000/01.png".into()],
        });
        validate_catalog_integrity(&primary).unwrap();

        let mut bad_bundle_shot = primary.clone();
        bad_bundle_shot.games[0]
            .screenshots
            .push("http://insecure.example/02.png".into());
        assert!(validate_catalog_integrity(&bad_bundle_shot).is_err());

        let mut bad_preview_shot = primary.clone();
        bad_preview_shot.apple_game_previews[0]
            .screenshots
            .push("http://insecure.example/vortex.jpg".into());
        assert!(validate_catalog_integrity(&bad_preview_shot).is_err());

        let mut bad_preview_guid = primary.clone();
        bad_preview_guid.apple_game_previews[0].guid = "  ".into();
        assert!(validate_catalog_integrity(&bad_preview_guid).is_err());

        let mut extra = parse_catalog(br#"{"schema":1,"repo":"extra/repo"}"#).unwrap();
        extra.games.push(mk_game(
            "doodlejump",
            "Doodle Jump Fork",
            vec!["https://example.com/extra/doodle/01.jpg"],
        ));
        extra.apple_game_previews.push(AppleGamePreview {
            guid: "1d000".into(),
            name: "Vortex Duplicate".into(),
            screenshots: vec!["https://example.com/extra/1d000/01.png".into()],
        });
        extra.apple_game_previews.push(AppleGamePreview {
            guid: "2A000".into(),
            name: "Peggle".into(),
            screenshots: vec!["https://example.com/extra/2A000/01.jpeg".into()],
        });

        let merged = merge_catalogs(
            primary,
            vec![("https://example.com/extra/catalog.json".into(), Ok(extra))],
        );

        // Primary game kept; duplicate source game preserved in source_games.
        assert_eq!(merged.games.len(), 1);
        assert_eq!(merged.games[0].name, "Doodle Jump");
        assert_eq!(merged.sources[1].games.len(), 1);
        assert_eq!(merged.sources[1].games[0].name, "Doodle Jump Fork");
        assert_eq!(merged.sources[1].skipped_duplicates, 1);

        // Apple game previews merged by GUID (case-insensitive), never added to games.
        assert_eq!(merged.apple_game_previews.len(), 2);
        assert_eq!(merged.apple_game_previews[0].guid, "1D000");
        assert_eq!(merged.apple_game_previews[0].name, "Vortex");
        assert_eq!(merged.apple_game_previews[1].guid, "2A000");
        assert_eq!(merged.apple_game_previews[1].name, "Peggle");
        assert!(!merged.games.iter().any(|g| g.id == "1D000" || g.id == "2A000"));
    }
}

