use std::{
    ffi::OsStr,
    fs,
    io::ErrorKind,
    path::{Path, PathBuf},
};

pub const LEGACY_APP_IDENTIFIER: &str = "com.aurelian.revisionos.installer";
pub const APP_IDENTIFIER: &str = "com.tag.revisionos.installer";
pub const DEFAULT_DEBUG_ZIP_NAME: &str = "revisionos-debug.zip";

/// Rename or merge a legacy `com.aurelian.revisionos.installer` directory into `new_dir`.
pub fn migrate_identifier_dir(new_dir: &Path) -> std::io::Result<bool> {
    if new_dir.file_name() != Some(OsStr::new(APP_IDENTIFIER)) {
        return Ok(false);
    }
    let old_dir = new_dir.with_file_name(LEGACY_APP_IDENTIFIER);
    match fs::symlink_metadata(&old_dir) {
        Ok(meta) if meta.is_dir() => {}
        Ok(_) => return Ok(false),
        Err(err) if err.kind() == ErrorKind::NotFound => return Ok(false),
        Err(err) => return Err(err),
    }

    match fs::symlink_metadata(new_dir) {
        Err(err) if err.kind() == ErrorKind::NotFound => {
            fs::rename(&old_dir, new_dir)?;
            Ok(true)
        }
        Ok(meta) if meta.is_dir() => merge_dir_contents(&old_dir, new_dir),
        Ok(_) => Ok(false),
        Err(err) => Err(err),
    }
}

fn merge_dir_contents(src: &Path, dst: &Path) -> std::io::Result<bool> {
    let mut moved = false;
    for entry in fs::read_dir(src)? {
        let entry = entry?;
        let src_path = entry.path();
        let dst_path = dst.join(entry.file_name());
        match fs::symlink_metadata(&dst_path) {
            Err(err) if err.kind() == ErrorKind::NotFound => {
                if fs::rename(&src_path, &dst_path).is_ok() {
                    moved = true;
                }
            }
            Ok(dst_meta) => {
                let src_is_dir = fs::symlink_metadata(&src_path).is_ok_and(|meta| meta.is_dir());
                if src_is_dir && dst_meta.is_dir() {
                    if merge_dir_contents(&src_path, &dst_path)? {
                        moved = true;
                    }
                    let _ = fs::remove_dir(&src_path);
                }
            }
            Err(_) => {}
        }
    }
    let _ = fs::remove_dir(src);
    Ok(moved || !src.exists())
}

fn env_dir(name: &str) -> Option<PathBuf> {
    std::env::var_os(name)
        .filter(|value| !value.is_empty())
        .map(PathBuf::from)
}

/// Return platform-standard directories scoped under `APP_IDENTIFIER`.
pub fn standard_os_identifier_dirs() -> Vec<PathBuf> {
    let mut dirs = Vec::new();
    #[cfg(windows)]
    {
        for var in ["APPDATA", "LOCALAPPDATA"] {
            if let Some(base) = env_dir(var) {
                dirs.push(base.join(APP_IDENTIFIER));
            }
        }
    }
    #[cfg(target_os = "macos")]
    {
        if let Some(home) = env_dir("HOME") {
            for rel in [
                "Library/Application Support",
                "Library/Caches",
                "Library/WebKit",
            ] {
                dirs.push(home.join(rel).join(APP_IDENTIFIER));
            }
        }
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        let home = env_dir("HOME");
        let data_base = env_dir("XDG_DATA_HOME")
            .or_else(|| home.as_ref().map(|h| h.join(".local/share")));
        let cache_base =
            env_dir("XDG_CACHE_HOME").or_else(|| home.as_ref().map(|h| h.join(".cache")));
        let config_base =
            env_dir("XDG_CONFIG_HOME").or_else(|| home.as_ref().map(|h| h.join(".config")));
        for base in [data_base, cache_base, config_base].into_iter().flatten() {
            dirs.push(base.join(APP_IDENTIFIER));
        }
    }
    dirs
}

/// Best-effort migration of legacy app directories before Tauri/WebView initialization.
pub fn migrate_legacy_app_dirs(extra_dirs: &[PathBuf]) {
    let mut targets = Vec::new();
    for dir in standard_os_identifier_dirs()
        .into_iter()
        .chain(extra_dirs.iter().cloned())
    {
        if !targets.contains(&dir) {
            targets.push(dir);
        }
    }
    for dir in targets {
        if let Err(err) = migrate_identifier_dir(&dir) {
            eprintln!(
                "Warning: could not migrate legacy app directory {}: {err}",
                dir.display()
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn constants_match_expected_branding() {
        assert_eq!(LEGACY_APP_IDENTIFIER, "com.aurelian.revisionos.installer");
        assert_eq!(APP_IDENTIFIER, "com.tag.revisionos.installer");
        assert_eq!(DEFAULT_DEBUG_ZIP_NAME, "revisionos-debug.zip");
    }

    #[test]
    fn renames_legacy_directory_atomically_when_target_missing() {
        let root = tempfile::tempdir().unwrap();
        let legacy = root.path().join(LEGACY_APP_IDENTIFIER);
        let target = root.path().join(APP_IDENTIFIER);
        let nor_dir = legacy.join("backups/dev123/nor/deadbeef");
        let fw_dir = legacy.join("firmware");
        fs::create_dir_all(&nor_dir).unwrap();
        fs::create_dir_all(&fw_dir).unwrap();
        fs::write(nor_dir.join("nor.bin"), b"nor-bytes").unwrap();
        fs::write(fw_dir.join("iPod_38.2.0.5.ipsw"), b"ipsw-bytes").unwrap();

        assert!(migrate_identifier_dir(&target).unwrap());
        assert!(!legacy.exists());
        assert_eq!(
            fs::read(target.join("backups/dev123/nor/deadbeef/nor.bin")).unwrap(),
            b"nor-bytes"
        );
        assert_eq!(
            fs::read(target.join("firmware/iPod_38.2.0.5.ipsw")).unwrap(),
            b"ipsw-bytes"
        );
    }

    #[test]
    fn merges_legacy_directory_into_existing_target_without_overwriting_newer_files() {
        let root = tempfile::tempdir().unwrap();
        let legacy = root.path().join(LEGACY_APP_IDENTIFIER);
        let target = root.path().join(APP_IDENTIFIER);
        fs::create_dir_all(legacy.join("backups/dev1/nor/hash1")).unwrap();
        fs::create_dir_all(legacy.join("firmware")).unwrap();
        fs::write(legacy.join("backups/dev1/nor/hash1/nor.bin"), b"legacy-nor").unwrap();
        fs::write(legacy.join("firmware/iPod_38.2.0.5.ipsw"), b"old-ipsw").unwrap();
        fs::write(legacy.join("firmware/osos-2.0.5.bin"), b"legacy-osos").unwrap();

        fs::create_dir_all(target.join("firmware")).unwrap();
        fs::write(target.join("firmware/iPod_38.2.0.5.ipsw"), b"new-ipsw").unwrap();

        assert!(migrate_identifier_dir(&target).unwrap());
        assert_eq!(
            fs::read(target.join("backups/dev1/nor/hash1/nor.bin")).unwrap(),
            b"legacy-nor"
        );
        assert_eq!(
            fs::read(target.join("firmware/iPod_38.2.0.5.ipsw")).unwrap(),
            b"new-ipsw"
        );
        assert_eq!(
            fs::read(target.join("firmware/osos-2.0.5.bin")).unwrap(),
            b"legacy-osos"
        );
        assert!(!legacy.join("backups").exists());
    }

    #[test]
    fn ignores_unrelated_or_missing_directories() {
        let root = tempfile::tempdir().unwrap();
        let unrelated = root.path().join("com.example.other");
        let missing_target = root.path().join(APP_IDENTIFIER);
        assert!(!migrate_identifier_dir(&unrelated).unwrap());
        assert!(!migrate_identifier_dir(&missing_target).unwrap());
    }
}
