use serde::Deserialize;
use std::time::Duration;

#[derive(Deserialize)]
struct Release {
    draft: bool,
    #[serde(default)]
    tag_name: Option<String>,
    published_at: Option<String>,
    assets: Vec<ReleaseAsset>,
}

#[derive(Deserialize)]
struct ReleaseAsset {
    name: String,
    browser_download_url: String,
}

fn is_firmware_release(release: &Release) -> bool {
    if release.draft || release.published_at.is_none() {
        return false;
    }
    if release
        .tag_name
        .as_deref()
        .is_some_and(|tag| tag.starts_with("sdk/"))
    {
        return false;
    }
    release
        .assets
        .iter()
        .any(|asset| asset.name.ends_with("manifest.json"))
}

fn newest_manifest(releases: Vec<Release>, target: &str) -> Result<String, String> {
    let release = releases
        .into_iter()
        .filter(is_firmware_release)
        .max_by(|a, b| a.published_at.cmp(&b.published_at))
        .ok_or(
            "No RevisionOS DFU firmware release has been published yet. Choose a local package to continue.",
        )?;
    let name = format!("{target}-manifest.json");
    release
        .assets
        .into_iter()
        .find(|asset| asset.name == name)
        .map(|asset| asset.browser_download_url)
        .ok_or_else(|| "The latest RevisionOS release does not include a compatible firmware package. Choose a local package to continue.".into())
}

pub(super) fn latest_manifest_url(target: &str) -> Result<String, String> {
    let client = reqwest::blocking::Client::builder()
        .user_agent(concat!("revisionos-manager/", env!("CARGO_PKG_VERSION")))
        .timeout(Duration::from_secs(30))
        .build()
        .map_err(|e| e.to_string())?;
    let mut releases = Vec::new();
    for page in 1.. {
        let response = client
            .get("https://api.github.com/repos/aurelian-th/ipod-things/releases")
            .header("Accept", "application/vnd.github+json")
            .query(&[("per_page", 100), ("page", page)])
            .send()
            .and_then(reqwest::blocking::Response::error_for_status)
            .map_err(|e| format!("Could not check RevisionOS releases: {e}"))?;
        let batch: Vec<Release> = serde_json::from_reader(response).map_err(|e| e.to_string())?;
        let last_page = batch.len() < 100;
        releases.extend(batch);
        if last_page {
            break;
        }
    }
    newest_manifest(releases, target)
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn newest_published_release_includes_prereleases_and_skips_drafts() {
        let release = |tag: &str, date: &str, draft: bool, prerelease: bool| {
            json!({
                "draft": draft,
                "prerelease": prerelease,
                "published_at": date,
                "assets": [{
                    "name": "classic-manifest.json",
                    "browser_download_url": format!("https://github.com/lgreitis/osos-lab/releases/download/{tag}/classic-manifest.json")
                }]
            })
        };
        let releases = serde_json::from_value(json!([
            release("v0.2.0", "2026-09-28T00:00:00Z", true, false),
            release("v0.1.0", "2026-09-25T00:00:00Z", false, false),
            release("v0.2.0-alpha.1", "2026-09-26T00:00:00Z", false, true)
        ]))
        .unwrap();
        assert_eq!(
            newest_manifest(releases, "classic").unwrap(),
            "https://github.com/lgreitis/osos-lab/releases/download/v0.2.0-alpha.1/classic-manifest.json"
        );
        assert!(newest_manifest(Vec::new(), "classic").is_err());
    }
    #[test]
    fn does_not_fall_back_to_old_firmware_packages_or_releases() {
        let release = |date, names: &[&str]| {
            json!({
                "draft": false, "published_at": date,
                "assets": names.iter().map(|name| json!({
                    "name": name, "browser_download_url": format!("https://example.com/{name}")
                })).collect::<Vec<_>>()
            })
        };
        let releases = serde_json::from_value(json!([
            release("2026-10-05", &["classic-manifest.json"]),
            release(
                "2026-10-06",
                &["classic7g-2.0.4-manifest.json", "manifest.json"]
            )
        ]))
        .unwrap();
        assert!(newest_manifest(releases, "classic").is_err());
    }

    #[test]
    fn skips_non_firmware_sdk_releases() {
        let releases = serde_json::from_value(json!([
            {
                "draft": false,
                "tag_name": "v0.3.1",
                "published_at": "2026-11-03T23:58:52Z",
                "assets": [{
                    "name": "classic-manifest.json",
                    "browser_download_url": "https://github.com/lgreitis/osos-lab/releases/download/v0.3.1/classic-manifest.json"
                }]
            },
            {
                "draft": false,
                "tag_name": "sdk/v1.82.0",
                "published_at": "2026-11-24T18:09:07Z",
                "assets": [{
                    "name": "repriseos-rvx-sdk-1.82.0.tar.gz",
                    "browser_download_url": "https://github.com/lgreitis/osos-lab/releases/download/sdk%2Fv1.82.0/repriseos-rvx-sdk-1.82.0.tar.gz"
                }]
            }
        ]))
        .unwrap();
        assert_eq!(
            newest_manifest(releases, "classic").unwrap(),
            "https://github.com/lgreitis/osos-lab/releases/download/v0.3.1/classic-manifest.json"
        );
    }
}
