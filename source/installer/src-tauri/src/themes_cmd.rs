// SPDX-License-Identifier: GPL-3.0-only
use base64::{engine::general_purpose::STANDARD, Engine};
use revisionos_core::{
    catalog::{is_valid_sha256_hex, ThemeItem},
    ipod_drive::{active_root, looks_like_ipod_root, resolve_ci_dir, InstalledTheme},
    rvt_packer::{
        compile_rvt, decode_theme_image, CustomThemeSpec, MAX_IMAGE_BYTES, MAX_RVT_BYTES,
    },
};
use std::{
    fs,
    io::{Read, Write},
    path::{Path, PathBuf},
    time::Duration,
};
use tauri::AppHandle;
use tauri_plugin_dialog::DialogExt;

async fn blocking<T: Send + 'static>(
    work: impl FnOnce() -> Result<T, String> + Send + 'static,
) -> Result<T, String> {
    tauri::async_runtime::spawn_blocking(work)
        .await
        .map_err(|e| e.to_string())?
}

fn themes_dir(root: &Path) -> Result<PathBuf, String> {
    if !looks_like_ipod_root(root) {
        return Err("Choose an iPod storage root".into());
    }
    let active = active_root(root);
    let dir = resolve_ci_dir(&active, "Themes");
    if active.is_symlink() || dir.is_symlink() {
        return Err("Cannot manage themes through a symbolic link".into());
    }
    Ok(dir)
}

fn fonts_dir(root: &Path) -> Result<PathBuf, String> {
    if !looks_like_ipod_root(root) {
        return Err("Choose an iPod storage root".into());
    }
    let active = active_root(root);
    let dir = resolve_ci_dir(&active, "Fonts");
    if active.is_symlink() || dir.is_symlink() {
        return Err("Cannot manage fonts through a symbolic link".into());
    }
    Ok(dir)
}

fn is_font_file(path: &Path) -> bool {
    path.extension()
        .is_some_and(|ext| ext.eq_ignore_ascii_case("ttf") || ext.eq_ignore_ascii_case("otf"))
}

fn looks_like_ttf(bytes: &[u8]) -> bool {
    bytes.len() >= 12
        && matches!(
            [bytes[0], bytes[1], bytes[2], bytes[3]],
            [0x00, 0x01, 0x00, 0x00]
                | [b'O', b'T', b'T', b'O']
                | [b't', b'r', b'u', b'e']
                | [b't', b't', b'c', b'f']
        )
}

fn is_rvt(path: &Path) -> bool {
    path.extension()
        .is_some_and(|ext| ext.eq_ignore_ascii_case("rvt"))
}

fn read_limited(reader: impl Read, limit: usize) -> Result<Vec<u8>, String> {
    let mut bytes = Vec::new();
    reader
        .take(limit as u64 + 1)
        .read_to_end(&mut bytes)
        .map_err(|e| e.to_string())?;
    if bytes.len() > limit {
        return Err(format!("File exceeds {} MiB", limit / (1024 * 1024)));
    }
    Ok(bytes)
}

fn read_file(path: &Path, limit: usize) -> Result<Vec<u8>, String> {
    if !path.is_file() {
        return Err(format!("Expected a file at {}", path.display()));
    }
    read_limited(fs::File::open(path).map_err(|e| e.to_string())?, limit)
}

// A unique sibling lets rename replace an existing theme atomically on FAT32.
fn save(path: &Path, bytes: &[u8]) -> Result<(), String> {
    let parent = path.parent().ok_or("Missing theme folder")?;
    fs::create_dir_all(parent).map_err(|e| e.to_string())?;
    let mut tmp = tempfile::NamedTempFile::new_in(parent).map_err(|e| e.to_string())?;
    tmp.write_all(bytes)
        .and_then(|()| tmp.as_file().sync_all())
        .map_err(|e| e.to_string())?;
    tmp.persist(path).map_err(|e| e.to_string())?;
    Ok(())
}

fn install(
    root: &Path,
    bytes: &[u8],
    expected: Option<&ThemeItem>,
) -> Result<InstalledTheme, String> {
    let theme = InstalledTheme::from_bytes(bytes).map_err(|e| e.to_string())?;
    if let Some(item) = expected {
        if !theme.sha256.eq_ignore_ascii_case(&item.sha256)
            || (item.bytes != 0 && item.bytes != theme.bytes)
            || item.id != theme.id
        {
            return Err("Downloaded theme does not match its catalog entry".into());
        }
    }
    let dir = themes_dir(root)?;
    save(&dir.join(&theme.file_name), bytes)?;
    Ok(theme)
}

#[tauri::command]
pub async fn install_catalog_theme(
    root: String,
    theme: ThemeItem,
) -> Result<InstalledTheme, String> {
    blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        if !theme.url.starts_with("https://") || !is_valid_sha256_hex(&theme.sha256) {
            return Err("A catalog theme needs an HTTPS URL and SHA-256 checksum".into());
        }
        let response = reqwest::blocking::Client::builder()
            .https_only(true)
            .timeout(Duration::from_secs(30))
            .build()
            .and_then(|client| client.get(&theme.url).send())
            .and_then(|r| r.error_for_status())
            .map_err(|e| e.to_string())?;
        let bytes = read_limited(response, MAX_RVT_BYTES)?;
        install(Path::new(&root), &bytes, Some(&theme))
    })
    .await
}

#[tauri::command]
pub async fn install_local_rvt_files(
    root: String,
    paths: Vec<String>,
) -> Result<Vec<InstalledTheme>, String> {
    blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        paths
            .into_iter()
            .map(|path| {
                let file = Path::new(&path);
                if !is_rvt(file) {
                    return Err(format!("Expected an .rvt file at {path}"));
                }
                let bytes = read_file(file, MAX_RVT_BYTES)?;
                install(Path::new(&root), &bytes, None).map_err(|e| format!("{path}: {e}"))
            })
            .collect()
    })
    .await
}

fn remove(root: &Path, file_name: &str) -> Result<(), String> {
    let file = Path::new(file_name);
    if file_name.contains(['/', '\\', ':', '\0'])
        || !is_rvt(file)
        || file.file_name() != Some(file_name.as_ref())
    {
        return Err("Expected a single .rvt filename".into());
    }
    fs::remove_file(themes_dir(root)?.join(file)).map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn remove_ipod_theme(root: String, file_name: String) -> Result<(), String> {
    blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        remove(Path::new(&root), &file_name)
    })
    .await
}

#[tauri::command]
pub async fn compile_and_install_theme(
    root: String,
    spec: CustomThemeSpec,
) -> Result<InstalledTheme, String> {
    blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let bytes = compile_rvt(&spec).map_err(|e| e.to_string())?;
        install(Path::new(&root), &bytes, None)
    })
    .await
}

#[tauri::command]
pub async fn export_custom_theme(
    app: AppHandle,
    spec: CustomThemeSpec,
) -> Result<Option<String>, String> {
    blocking(move || {
        let bytes = compile_rvt(&spec).map_err(|e| e.to_string())?;
        let Some(file) = app
            .dialog()
            .file()
            .set_title("Export theme")
            .add_filter("RevisionOS theme", &["rvt"])
            .set_file_name(format!("{}.rvt", spec.id))
            .blocking_save_file()
        else {
            return Ok(None);
        };
        let mut path = file.into_path().map_err(|e| e.to_string())?;
        if path.extension().is_none() {
            path.set_extension("rvt");
        }
        if !is_rvt(&path) {
            return Err("Save the theme with an .rvt extension".into());
        }
        save(&path, &bytes)?;
        Ok(Some(path.to_string_lossy().into_owned()))
    })
    .await
}

#[tauri::command]
pub async fn pick_rvt_files(app: AppHandle) -> Result<Vec<String>, String> {
    blocking(move || {
        app.dialog()
            .file()
            .set_title("Choose themes")
            .add_filter("RevisionOS themes", &["rvt"])
            .blocking_pick_files()
            .unwrap_or_default()
            .into_iter()
            .map(|file| {
                file.into_path()
                    .map(|p| p.to_string_lossy().into_owned())
                    .map_err(|e| e.to_string())
            })
            .collect()
    })
    .await
}

#[tauri::command]
pub async fn pick_font_files(app: AppHandle) -> Result<Vec<String>, String> {
    blocking(move || {
        app.dialog()
            .file()
            .set_title("Choose TrueType fonts")
            .add_filter("TrueType / OpenType fonts", &["ttf", "otf"])
            .blocking_pick_files()
            .unwrap_or_default()
            .into_iter()
            .map(|file| {
                file.into_path()
                    .map(|p| p.to_string_lossy().into_owned())
                    .map_err(|e| e.to_string())
            })
            .collect()
    })
    .await
}

#[tauri::command]
pub async fn install_font_files(
    root: String,
    paths: Vec<String>,
) -> Result<Vec<String>, String> {
    const MAX_FONT_BYTES: usize = 16 * 1024 * 1024;
    blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let dir = fonts_dir(Path::new(&root))?;
        let mut installed = Vec::new();
        for path in paths {
            let file = Path::new(&path);
            if !is_font_file(file) {
                return Err(format!("Expected a .ttf or .otf font at {path}"));
            }
            let name = file
                .file_name()
                .and_then(|n| n.to_str())
                .ok_or_else(|| format!("Invalid font filename at {path}"))?;
            let bytes = read_file(file, MAX_FONT_BYTES)?;
            if !looks_like_ttf(&bytes) {
                return Err(format!("{name} is not a valid TrueType or OpenType font"));
            }
            save(&dir.join(name), &bytes)?;
            installed.push(name.to_string());
        }
        Ok(installed)
    })
    .await
}

#[tauri::command]
pub async fn read_image_as_data_url(path: String) -> Result<String, String> {
    blocking(move || {
        let bytes = read_file(Path::new(&path), MAX_IMAGE_BYTES)?;
        let (_, mime) = decode_theme_image(&bytes).map_err(|e| e.to_string())?;
        Ok(format!("data:{mime};base64,{}", STANDARD.encode(bytes)))
    })
    .await
}

#[cfg(test)]
mod tests {
    use super::*;
    use revisionos_core::ipod_drive::{scan_ipod_root, sha256_hex};

    fn test_spec() -> CustomThemeSpec {
        serde_json::from_value(serde_json::json!({
            "id":"sample", "name":"Sample", "light":{
                "background":"ffffff","text":"111111","accent_fill":"111122",
                "accent_text":"221122","on_accent":"ffffff","selection":"331122",
                "cover_border":"221133","icon_tint":"121212","flat_selection":true,
                "flat_now_playing":false,"flat_icons":false,"menu_covers_default":true,
                "status_bar_gloss":false,"icon_swaps":[]
            }
        }))
        .unwrap()
    }

    #[test]
    fn catalog_integrity_and_replacement() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path();
        let mut spec = test_spec();
        let bytes = compile_rvt(&spec).unwrap();
        assert!(install(root, &bytes, None).is_err());
        fs::create_dir(root.join("Revola")).unwrap();
        let mut item = ThemeItem {
            id: spec.id.clone(),
            sha256: sha256_hex(&bytes),
            bytes: bytes.len() as u64,
            ..Default::default()
        };
        let saved = install(root, &bytes, Some(&item)).unwrap();
        let dest = root.join("Revola/Themes/sample.rvt");
        assert_eq!(saved.file_name, "sample.rvt");
        item.id = "other".into();
        assert!(install(root, &bytes, Some(&item)).is_err());
        item.id = spec.id.clone();
        item.sha256 = "0".repeat(64);
        assert!(install(root, &bytes, Some(&item)).is_err());
        assert!(install(root, b"broken", None).is_err());
        assert_eq!(fs::read(&dest).unwrap(), bytes);
        spec.name = "Updated".into();
        let root_str = root.to_string_lossy().into_owned();
        tauri::async_runtime::block_on(compile_and_install_theme(root_str.clone(), spec)).unwrap();
        assert_eq!(scan_ipod_root(root).unwrap().themes[0].name, "Updated");
        let source = root.join("arbitrary.RVT");
        fs::write(&source, &bytes).unwrap();
        let themes = tauri::async_runtime::block_on(install_local_rvt_files(
            root_str,
            vec![source.display().to_string()],
        ))
        .unwrap();
        assert_eq!(themes[0].name, "Sample");
        assert_eq!(fs::read(&dest).unwrap(), bytes);
        for path in [
            "../sample.rvt",
            "..\\sample.rvt",
            "sample.bin",
            "x:sample.rvt",
            "/sample.rvt",
        ] {
            assert!(remove(root, path).is_err());
        }
        remove(root, &saved.file_name).unwrap();
        assert!(!dest.exists());
    }

    #[test]
    fn checks_size_and_image_contents_before_returning_data_url() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("image.jpg");
        let read =
            || tauri::async_runtime::block_on(read_image_as_data_url(path.display().to_string()));
        fs::write(&path, b"not an image").unwrap();
        assert!(read().is_err());
        fs::write(&path, include_bytes!("../icons/32x32.png")).unwrap();
        assert!(read().unwrap().starts_with("data:image/png;base64,"));
        fs::File::create(&path)
            .unwrap()
            .set_len(MAX_IMAGE_BYTES as u64 + 1)
            .unwrap();
        assert!(read().is_err());
    }

    #[cfg(unix)]
    #[test]
    fn rejects_links_to_non_ipod_themes() {
        let root = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        fs::create_dir(root.path().join("Revision")).unwrap();
        std::os::unix::fs::symlink(outside.path(), root.path().join("Revision/Themes")).unwrap();
        assert!(themes_dir(root.path()).is_err());
    }
}
