use super::*;
use tempfile::TempDir;
use zip::write::SimpleFileOptions;

const CLASSIC_GUID: &str = "1D000";
const VIDEO_ONLY_GUID: &str = "11002";
const TINY_PNG: &[u8] = include_bytes!("../../icons/32x32.png");

fn classic_manifest_xml(guid: &str, name: &str, bin_size: usize) -> String {
    format!(
        r#"<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>Name</key><string>{name}</string>
  <key>GUID</key><string>{guid}</string>
  <key>Version</key><string>1.0</string>
  <key>Platforms</key><array>
    <dict><key>PlatformID</key><integer>3</integer><key>ExecutablePath</key><string>Executables/Game.bin</string></dict>
  </array>
  <key>Files</key><array>
    <dict><key>Path</key><string>Executables/Game.bin</string><key>Size</key><integer>{bin_size}</integer><key>DRM</key><true/><key>Verify</key><true/></dict>
  </array>
</dict></plist>"#
    )
}

fn homebrew_manifest_xml() -> String {
    r#"<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>Name</key><string>Doodle Jump</string>
  <key>GUID</key><string>doodlejump</string>
  <key>Version</key><string>0.2.0</string>
  <key>Platforms</key><array>
    <dict><key>PlatformID</key><integer>3</integer><key>ExecutablePath</key><string>doodlejump.eapp</string></dict>
  </array>
  <key>Files</key><array>
    <dict><key>Path</key><string>doodlejump.eapp</string><key>Size</key><integer>16</integer></dict>
  </array>
</dict></plist>"#
        .to_string()
}

fn make_ipod_root() -> TempDir {
    let dir = TempDir::new().unwrap();
    fs::create_dir_all(dir.path().join("iPod_Control/Games_RO")).unwrap();
    fs::create_dir_all(dir.path().join("iPod_Control/iTunes")).unwrap();
    fs::write(dir.path().join("iPod_Control/iTunes/IC-Info.sidb"), b"auth").unwrap();
    dir
}

#[test]
fn detects_only_non_empty_ic_info_sidb() {
    let dir = TempDir::new().unwrap();
    let itunes = dir.path().join("iPod_Control/iTunes");
    fs::create_dir_all(&itunes).unwrap();

    // Wrong filename (IC-Info.sidv) must not count.
    fs::write(itunes.join("IC-Info.sidv"), b"auth").unwrap();
    let lib = scan_games_inner(&dir.path().to_string_lossy(), &[]).unwrap();
    assert!(!lib.authorization_present);

    // Empty IC-Info.sidb must not count.
    fs::write(itunes.join("IC-Info.sidb"), b"").unwrap();
    let lib = scan_games_inner(&dir.path().to_string_lossy(), &[]).unwrap();
    assert!(!lib.authorization_present);

    // Non-empty IC-Info.sidb counts.
    fs::write(itunes.join("IC-Info.sidb"), b"valid-auth").unwrap();
    let lib = scan_games_inner(&dir.path().to_string_lossy(), &[]).unwrap();
    assert!(lib.authorization_present);
}

#[test]
fn parses_xml_and_binary_plists_and_allows_duplicate_files_entries() {
    let src = TempDir::new().unwrap();
    let game_dir = src.path().join(CLASSIC_GUID);
    fs::create_dir_all(game_dir.join("Executables")).unwrap();
    fs::write(game_dir.join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(game_dir.join("Manifest.plist.p7b"), b"fixture").unwrap();

    // Build a binary plist with duplicate Files entries (as in real Phase).
    let xml = format!(
        r#"<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>Name</key><string>Phase</string>
  <key>GUID</key><string>{CLASSIC_GUID}</string>
  <key>Version</key><string>1.0</string>
  <key>Platforms</key><array>
    <dict><key>PlatformID</key><integer>3</integer><key>ExecutablePath</key><string>./Executables/Game.bin</string></dict>
  </array>
  <key>Files</key><array>
    <dict><key>Path</key><string>./Executables/Game.bin</string><key>Size</key><integer>4</integer><key>DRM</key><true/></dict>
    <dict><key>Path</key><string>Executables/Game.bin</string><key>Size</key><integer>4</integer><key>Verify</key><true/></dict>
  </array>
</dict></plist>"#
    );
    let val: plist::Value = plist::from_bytes(xml.as_bytes()).unwrap();
    let mut bin_buf = Vec::new();
    plist::to_writer_binary(&mut bin_buf, &val).unwrap();
    fs::write(game_dir.join("Manifest.plist"), bin_buf).unwrap();

    let lib = scan_games_inner("", &[src.path().to_string_lossy().into_owned()]).unwrap();
    assert_eq!(lib.available.len(), 1);
    assert_eq!(lib.available[0].guid, CLASSIC_GUID);
    assert!(lib.available[0].blocked.is_none());
}

#[test]
fn host_only_scan_handles_ipg_artwork_screenshots_mac_artifacts_and_filters() {
    let src = TempDir::new().unwrap();
    let ipg_path = src.path().join("pack.ipg");
    {
        let f = File::create(&ipg_path).unwrap();
        let mut zw = zip::ZipWriter::new(f);
        let opts = SimpleFileOptions::default();

        // Classic game nested in a folder with ./ prefix and Mac artifacts.
        zw.start_file("./Tetris/Manifest.plist.p7b", opts).unwrap();
        zw.write_all(b"fixture").unwrap();
        zw.start_file("./Tetris/Manifest.plist", opts).unwrap();
        zw.write_all(classic_manifest_xml(CLASSIC_GUID, "Tetris", 4).as_bytes())
            .unwrap();
        zw.start_file("./Tetris/Executables/Game.bin", opts)
            .unwrap();
        zw.write_all(b"GAME").unwrap();
        zw.start_file("./Tetris/iTunesArtwork", opts).unwrap();
        zw.write_all(TINY_PNG).unwrap();
        zw.start_file("./Tetris/Screenshots/Screenshot1.png", opts)
            .unwrap();
        zw.write_all(TINY_PNG).unwrap();
        zw.start_file("./Tetris/.DS_Store", opts).unwrap();
        zw.write_all(b"junk").unwrap();
        zw.start_file("./Tetris/._Game.bin", opts).unwrap();
        zw.write_all(b"junk").unwrap();
        zw.start_file("__MACOSX/Tetris/Manifest.plist", opts)
            .unwrap();
        zw.write_all(b"junk").unwrap();

        // Video-only game in the same multi-game ZIP.
        zw.start_file("VideoOnly/Manifest.plist", opts).unwrap();
        zw.write_all(classic_manifest_xml(VIDEO_ONLY_GUID, "Video Game", 4).as_bytes())
            .unwrap();
        zw.start_file("VideoOnly/Executables/Game.bin", opts)
            .unwrap();
        zw.write_all(b"VID!").unwrap();

        // Unsigned homebrew should be skipped.
        zw.start_file("Homebrew/Manifest.plist", opts).unwrap();
        zw.write_all(homebrew_manifest_xml().as_bytes()).unwrap();
        zw.start_file("Homebrew/doodlejump.eapp", opts).unwrap();
        zw.write_all(&[0u8; 16]).unwrap();

        zw.finish().unwrap();
    }

    let lib = scan_games_inner("", &[ipg_path.to_string_lossy().into_owned()]).unwrap();
    assert!(!lib.authorization_present);
    assert!(lib.free_bytes.is_none());
    assert!(lib.installed.is_empty());
    assert_eq!(lib.available.len(), 2);

    let tetris = lib
        .available
        .iter()
        .find(|g| g.guid == CLASSIC_GUID)
        .unwrap();
    assert_eq!(tetris.name, "Tetris");
    assert!(tetris.blocked.is_none());
    assert!(tetris
        .cover
        .as_deref()
        .unwrap_or("")
        .starts_with("data:image/png;base64,"));
    assert_eq!(tetris.screenshots.len(), 1);

    let video = lib
        .available
        .iter()
        .find(|g| g.guid == VIDEO_ONLY_GUID)
        .unwrap();
    assert!(video.blocked.is_some());
}

#[test]
fn preflight_rejects_missing_classic_platform_and_size_mismatch() {
    let src = TempDir::new().unwrap();
    let game_dir = src.path().join(CLASSIC_GUID);
    fs::create_dir_all(game_dir.join("Executables")).unwrap();
    fs::write(game_dir.join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(game_dir.join("Manifest.plist.p7b"), b"fixture").unwrap();

    let no_classic = classic_manifest_xml(CLASSIC_GUID, "Video", 4)
        .replace("<integer>3</integer>", "<integer>1</integer>");
    fs::write(game_dir.join("Manifest.plist"), no_classic).unwrap();
    let preview = scan_games_inner("", &[src.path().display().to_string()]).unwrap();
    assert!(preview.available[0]
        .blocked
        .as_deref()
        .unwrap()
        .contains("platform"));

    // Declared size 999 != actual size 4.
    fs::write(
        game_dir.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Mismatch", 999),
    )
    .unwrap();

    let lib = scan_games_inner("", &[src.path().to_string_lossy().into_owned()]).unwrap();
    assert_eq!(lib.available.len(), 1);
    assert!(lib.available[0]
        .blocked
        .as_deref()
        .unwrap_or("")
        .contains("Size mismatch"));
}

#[test]
fn rejects_case_collision_and_unsafe_fat_paths() {
    assert!(inventory::normalize_rel_path("./Executables/Game.bin").is_ok());
    assert!(inventory::normalize_rel_path("../escape.bin").is_err());
    assert!(inventory::normalize_rel_path("/abs/path.bin").is_err());
    assert!(inventory::normalize_rel_path("dir/file.").is_err());
    assert!(inventory::normalize_rel_path("dir/file ").is_err());
    assert!(inventory::normalize_rel_path("dir/CON.txt").is_err());

    let src = TempDir::new().unwrap();
    let ipg = src.path().join("bad.ipg");
    {
        let f = File::create(&ipg).unwrap();
        let mut zw = zip::ZipWriter::new(f);
        let opts = SimpleFileOptions::default();
        zw.start_file("Manifest.plist", opts).unwrap();
        zw.write_all(classic_manifest_xml(CLASSIC_GUID, "Collide", 4).as_bytes())
            .unwrap();
        zw.start_file("Executables/Game.bin", opts).unwrap();
        zw.write_all(b"1234").unwrap();
        zw.start_file("executables/game.bin", opts).unwrap();
        zw.write_all(b"5678").unwrap();
        zw.finish().unwrap();
    }

    let lib = scan_games_inner("", &[ipg.to_string_lossy().into_owned()]).unwrap();
    assert!(lib.available.is_empty());
    assert!(lib.warnings.iter().any(|w| w.contains("case collision")));
}

#[test]
fn blocks_ambiguous_duplicate_sources_and_renamed_occupied_targets() {
    let ipod = make_ipod_root();
    // Existing game installed under a renamed folder, plus homebrew preserved.
    let renamed = ipod.path().join("iPod_Control/Games_RO/MyCustomFolder");
    fs::create_dir_all(renamed.join("Executables")).unwrap();
    fs::write(
        renamed.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Tetris", 4),
    )
    .unwrap();
    fs::write(renamed.join("Executables/Game.bin"), b"GAME").unwrap();

    let hb = ipod.path().join("iPod_Control/Games_RO/doodlejump");
    fs::create_dir_all(&hb).unwrap();
    fs::write(hb.join("Manifest.plist"), homebrew_manifest_xml()).unwrap();
    fs::write(hb.join("doodlejump.eapp"), [0u8; 16]).unwrap();

    // Two sources with the same Classic GUID "20000" -> both must be blocked.
    let src = TempDir::new().unwrap();
    for sub in ["copyA", "copyB"] {
        let d = src.path().join(sub);
        fs::create_dir_all(d.join("Executables")).unwrap();
        fs::write(
            d.join("Manifest.plist"),
            classic_manifest_xml("20000", "DupGame", 4),
        )
        .unwrap();
        fs::write(d.join("Executables/Game.bin"), b"GAME").unwrap();
        fs::write(d.join("Manifest.plist.p7b"), b"fixture").unwrap();
    }
    let dup_installed = src.path().join("copyInstalled");
    fs::create_dir_all(dup_installed.join("Executables")).unwrap();
    fs::write(
        dup_installed.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Tetris", 4),
    )
    .unwrap();
    fs::write(dup_installed.join("Executables/Game.bin"), b"GAME").unwrap();

    let lib = scan_games_inner(
        &ipod.path().to_string_lossy(),
        &[src.path().to_string_lossy().into_owned()],
    )
    .unwrap();

    // Homebrew is preserved (not listed in installed).
    assert_eq!(lib.installed.len(), 1);
    assert_eq!(lib.installed[0].guid, CLASSIC_GUID);

    // Renamed folder still blocks CLASSIC_GUID as already installed.
    let inst_avail = lib
        .available
        .iter()
        .find(|g| g.guid == CLASSIC_GUID)
        .unwrap();
    assert!(inst_avail
        .blocked
        .as_deref()
        .unwrap_or("")
        .contains("Already installed"));

    // Both occurrences of 20000 are blocked as ambiguous duplicates.
    let dups: Vec<&Game> = lib.available.iter().filter(|g| g.guid == "20000").collect();
    assert_eq!(dups.len(), 2);
    assert!(dups
        .iter()
        .all(|g| g.blocked.as_deref().unwrap_or("").contains("duplicate")));
}

#[test]
fn installs_from_olsro_root_preserves_existing_dirs_and_creates_rw_wo() {
    let ipod = make_ipod_root();
    // Existing dir with stage prefix in Games_RO must NEVER be deleted.
    let existing_prefix_dir = ipod
        .path()
        .join(format!("iPod_Control/Games_RO/{STAGE_PREFIX}KEEP"));
    fs::create_dir_all(&existing_prefix_dir).unwrap();
    fs::write(existing_prefix_dir.join("keep.bin"), b"keep").unwrap();

    // Pre-existing GameData_RW content must be preserved.
    let rw_save = ipod.path().join("iPod_Control/GameData_RW/save.dat");
    fs::create_dir_all(rw_save.parent().unwrap()).unwrap();
    fs::write(&rw_save, b"save-data").unwrap();

    // Build an Olsro-style collection root.
    let src = TempDir::new().unwrap();
    let game_dir = src
        .path()
        .join(format!("All iPods/iPod_Control/Games_RO/{CLASSIC_GUID}"));
    fs::create_dir_all(game_dir.join("Executables")).unwrap();
    fs::write(
        game_dir.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Tetris", 4),
    )
    .unwrap();
    fs::write(game_dir.join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(game_dir.join("Manifest.plist.p7b"), b"fixture").unwrap();

    let root_str = ipod.path().to_string_lossy().into_owned();
    let src_str = src.path().to_string_lossy().into_owned();

    let backups = TempDir::new().unwrap();
    let cancel = AtomicBool::new(false);
    let mut events = Vec::new();
    let installed = install_games_inner(
        &root_str,
        &[src_str.clone()],
        &[CLASSIC_GUID.to_string()],
        &scan_games_inner(&root_str, &[src_str.clone()])
            .unwrap()
            .review_id,
        backups.path(),
        &cancel,
        |ev| events.push(ev),
    )
    .unwrap();

    assert_eq!(installed, vec![CLASSIC_GUID.to_string()]);
    assert!(
        existing_prefix_dir.join("keep.bin").is_file(),
        "must never remove existing dirs by prefix"
    );
    assert_eq!(fs::read(&rw_save).unwrap(), b"save-data");
    assert!(ipod.path().join("iPod_Control/GameStats_WO").is_dir());
    assert!(ipod
        .path()
        .join(format!(
            "iPod_Control/Games_RO/{CLASSIC_GUID}/Executables/Game.bin"
        ))
        .is_file());
    assert!(!events.is_empty());

    // No leftover temp staging dirs in iPod_Control.
    let leftover = fs::read_dir(ipod.path().join("iPod_Control"))
        .unwrap()
        .flatten()
        .any(|e| e.file_name().to_string_lossy().starts_with(STAGE_PREFIX));
    assert!(!leftover);
}

#[test]
fn cancellation_leaves_no_partial_install_or_temp_dir() {
    let ipod = make_ipod_root();
    let src = TempDir::new().unwrap();
    let game_dir = src.path().join(CLASSIC_GUID);
    fs::create_dir_all(game_dir.join("Executables")).unwrap();
    fs::write(
        game_dir.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Tetris", 4),
    )
    .unwrap();
    fs::write(game_dir.join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(game_dir.join("Manifest.plist.p7b"), b"fixture").unwrap();

    let backups = TempDir::new().unwrap();
    let cancel = AtomicBool::new(false);
    let review = scan_games_inner(
        &ipod.path().to_string_lossy(),
        &[src.path().to_string_lossy().into_owned()],
    )
    .unwrap();
    let err = install_games_inner(
        &ipod.path().to_string_lossy(),
        &[src.path().to_string_lossy().into_owned()],
        &[CLASSIC_GUID.to_string()],
        &review.review_id,
        backups.path(),
        &cancel,
        |_| cancel.store(true, Ordering::Release),
    )
    .unwrap_err();
    assert!(err.contains("cancelled"));
    assert!(fs::read_dir(ipod.path().join("iPod_Control"))
        .unwrap()
        .all(|entry| !entry
            .unwrap()
            .file_name()
            .to_string_lossy()
            .starts_with(STAGE_PREFIX)));
    assert!(!ipod
        .path()
        .join(format!("iPod_Control/Games_RO/{CLASSIC_GUID}"))
        .exists());
}

#[cfg(unix)]
#[test]
fn rejects_symlinks_in_destination_and_source() {
    use std::os::unix::fs::symlink;

    let ipod = TempDir::new().unwrap();
    let real_ctrl = TempDir::new().unwrap();
    symlink(real_ctrl.path(), ipod.path().join("iPod_Control")).unwrap();

    let err = scan_games_inner(&ipod.path().to_string_lossy(), &[]).unwrap_err();
    assert!(err.contains("symlink"));
    let source = TempDir::new().unwrap();
    symlink(real_ctrl.path(), source.path().join("source")).unwrap();
    let scan = scan_games_inner("", &[source.path().display().to_string()]).unwrap();
    assert!(scan
        .warnings
        .iter()
        .any(|warning| warning.contains("symlink")));
}

fn make_ipg(dir: &Path, prefix: &str, name: &str) -> String {
    let file = dir.join("example.ipg");
    let mut zip = zip::ZipWriter::new(File::create(&file).unwrap());
    let opts = SimpleFileOptions::default();
    zip.add_directory(format!("{prefix}Resources/Empty/"), opts)
        .unwrap();
    zip.start_file(format!("{prefix}Executables/Game.bin"), opts)
        .unwrap();
    zip.write_all(b"GAME").unwrap();
    zip.start_file(format!("{prefix}Manifest.plist.p7b"), opts)
        .unwrap();
    zip.write_all(b"fixture").unwrap();
    zip.start_file(format!("{prefix}Manifest.plist"), opts)
        .unwrap();
    zip.write_all(classic_manifest_xml(CLASSIC_GUID, name, 4).as_bytes())
        .unwrap();
    zip.finish().unwrap();
    file.display().to_string()
}

#[test]
fn installs_ipg_and_protects_existing_files_on_retry() {
    let ipod = make_ipod_root();
    let ctrl = ipod.path().join("iPod_Control");
    let source = TempDir::new().unwrap();
    let paths = [make_ipg(source.path(), "./", "Phase")];
    let root = ipod.path().to_str().unwrap();
    fs::write(ctrl.join("iTunes/iTunesDB"), b"music").unwrap();
    fs::create_dir(ctrl.join("GameStats_WO")).unwrap();
    fs::write(ctrl.join("GameStats_WO/session"), b"stats").unwrap();
    let leftover = ctrl.join(format!("{STAGE_PREFIX}older"));
    fs::create_dir(&leftover).unwrap();
    fs::write(leftover.join("unrelated"), b"keep").unwrap();
    let preview = scan_games_inner(root, &paths).unwrap();
    assert!(preview.warnings.iter().any(|w| w.contains("interrupted")));
    let backups = TempDir::new().unwrap();
    let install = || {
        install_games_inner(
            root,
            &paths,
            &[CLASSIC_GUID.into()],
            &preview.review_id,
            backups.path(),
            &AtomicBool::new(false),
            |_| {},
        )
    };
    assert_eq!(install().unwrap(), [CLASSIC_GUID]);
    let target = ctrl.join("Games_RO").join(CLASSIC_GUID);
    assert!(target.join("Resources/Empty").is_dir());
    assert_eq!(
        fs::read(target.join("Executables/Game.bin")).unwrap(),
        b"GAME"
    );
    assert!(install().unwrap_err().contains("Already installed"));
    assert_eq!(fs::read(ctrl.join("iTunes/IC-Info.sidb")).unwrap(), b"auth");
    assert_eq!(fs::read(ctrl.join("iTunes/iTunesDB")).unwrap(), b"music");
    assert_eq!(
        fs::read(ctrl.join("GameStats_WO/session")).unwrap(),
        b"stats"
    );
    assert_eq!(fs::read(leftover.join("unrelated")).unwrap(), b"keep");
}

#[test]
fn review_rejects_changed_device_or_manifest_before_writing() {
    let ipod = make_ipod_root();
    let ctrl = ipod.path().join("iPod_Control");
    let source = TempDir::new().unwrap();
    let paths = [make_ipg(source.path(), "", "Game A")];
    let root = ipod.path().to_str().unwrap();
    fs::remove_dir(ctrl.join("Games_RO")).unwrap();
    fs::create_dir(ctrl.join("Device")).unwrap();
    let info = ctrl.join("Device/SysInfo");
    fs::write(&info, b"test drive").unwrap();
    let preview = scan_games_inner(root, &paths).unwrap();
    let backups = TempDir::new().unwrap();
    let install = || {
        install_games_inner(
            root,
            &paths,
            &[CLASSIC_GUID.into()],
            &preview.review_id,
            backups.path(),
            &AtomicBool::new(false),
            |_| {},
        )
    };
    fs::write(&info, b"different drive").unwrap();
    assert!(install().unwrap_err().contains("changed"));
    fs::write(&info, b"test drive").unwrap();
    make_ipg(source.path(), "", "Game B");
    assert!(install().unwrap_err().contains("changed"));
    assert!(!ctrl.join("Games_RO").exists());
    assert!(!ctrl.join("GameData_RW").exists());
}

#[test]
fn rejects_traversal_above_the_bundle_root() {
    let dir = TempDir::new().unwrap();
    let preview = scan_games_inner("", &[make_ipg(dir.path(), "../Folder/", "Unsafe")]).unwrap();
    assert!(preview.available.is_empty());
    assert!(preview.warnings.iter().any(|w| w.contains("traversal")));
}

#[test]
fn checks_cluster_rounding_and_free_space_before_copying() {
    let bytes = rounded_alloc_size(32769, 32768);
    assert_eq!(bytes, 65536);
    assert!(check_space(bytes, bytes + SPACE_MARGIN_BYTES - 1).is_err());
    assert!(check_space(bytes, bytes + SPACE_MARGIN_BYTES).is_ok());
}

#[test]
fn changed_manifest_during_copy_is_not_published() {
    let ipod = make_ipod_root();
    let root = ipod.path().to_str().unwrap();
    let source = TempDir::new().unwrap();
    let manifest = source.path().join("Manifest.plist");
    fs::write(&manifest, classic_manifest_xml(CLASSIC_GUID, "Game A", 4)).unwrap();
    fs::create_dir(source.path().join("Executables")).unwrap();
    fs::write(source.path().join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(source.path().join("Manifest.plist.p7b"), b"fixture").unwrap();
    let paths = [source.path().display().to_string()];
    let backups = TempDir::new().unwrap();
    let review = scan_games_inner(root, &paths).unwrap();
    let error = install_games_inner(
        root,
        &paths,
        &[CLASSIC_GUID.into()],
        &review.review_id,
        backups.path(),
        &AtomicBool::new(false),
        |_| {
            fs::write(&manifest, classic_manifest_xml(CLASSIC_GUID, "Game B", 4)).unwrap();
        },
    )
    .unwrap_err();
    assert!(error.contains("verification failed"));
    assert!(!ipod.path().join("iPod_Control/Games_RO/1D000").exists());
}

#[test]
fn cancellation_during_second_game_keeps_first_game_and_allows_retry() {
    let ipod = make_ipod_root();
    let root = ipod.path().to_str().unwrap();
    let source = TempDir::new().unwrap();
    let paths = [source.path().display().to_string()];
    let ids = [CLASSIC_GUID.to_string(), "20000".to_string()];
    for id in &ids {
        let dir = source.path().join(id);
        fs::create_dir_all(dir.join("Executables")).unwrap();
        fs::write(dir.join("Manifest.plist.p7b"), b"fixture").unwrap();
        fs::write(
            dir.join("Manifest.plist"),
            classic_manifest_xml(id, id, 262144),
        )
        .unwrap();
        fs::write(dir.join("Executables/Game.bin"), vec![1u8; 262144]).unwrap();
    }
    let backups = TempDir::new().unwrap();
    let before = scan_games_inner(root, &paths).unwrap();
    let cancel = AtomicBool::new(false);
    let error = install_games_inner(
        root,
        &paths,
        &ids,
        &before.review_id,
        backups.path(),
        &cancel,
        |event| {
            if event.name == ids[1] && event.done > event.total / 2 {
                cancel.store(true, Ordering::Release);
            }
        },
    )
    .unwrap_err();
    assert!(error.contains("cancelled"));
    let after = scan_games_inner(root, &paths).unwrap();
    assert_eq!(after.installed.len(), 1);
    assert_eq!(after.installed[0].guid, ids[0]);
    assert!(after.warnings.is_empty());
    let retry = install_games_inner(
        root,
        &paths,
        &ids[1..],
        &after.review_id,
        backups.path(),
        &AtomicBool::new(false),
        |_| {},
    )
    .unwrap();
    assert_eq!(retry, ids[1..]);
    assert_eq!(scan_games_inner(root, &paths).unwrap().installed.len(), 2);
}

#[test]
fn drive_writes_and_eject_cannot_overlap_game_install() {
    let writing = crate::reserve_drive_operation().unwrap();
    assert!(crate::GAME_INSTALL.try_write().is_err());
    drop(writing);
    let games = crate::GAME_INSTALL.try_write().unwrap();
    assert!(crate::reserve_drive_operation().is_err());
    drop(games);
    assert!(crate::reserve_drive_operation().is_ok());
}

#[test]
fn damaged_installed_game_is_visible_and_reserves_the_folder_id() {
    let ipod = make_ipod_root();
    let dir = ipod.path().join("iPod_Control/Games_RO/1d000");
    fs::create_dir_all(&dir).unwrap();
    fs::write(dir.join("Manifest.plist"), b"invalid").unwrap();
    let source = TempDir::new().unwrap();
    let preview = scan_games_inner(
        ipod.path().to_str().unwrap(),
        &[make_ipg(source.path(), "", "Phase")],
    )
    .unwrap();
    assert_eq!(preview.installed[0].guid, CLASSIC_GUID);
    assert!(preview.installed[0].blocked.is_some());
    assert!(preview.available[0].blocked.is_some());
}

#[test]
fn missing_or_empty_signature_is_not_installable() {
    let source = TempDir::new().unwrap();
    let dir = source.path();
    fs::create_dir(dir.join("Executables")).unwrap();
    fs::write(dir.join("Executables/Game.bin"), b"GAME").unwrap();
    fs::write(
        dir.join("Manifest.plist"),
        classic_manifest_xml(CLASSIC_GUID, "Phase", 4),
    )
    .unwrap();
    for empty in [false, true] {
        if empty {
            fs::write(dir.join("Manifest.plist.p7b"), b"").unwrap();
        }
        let library = scan_games_inner("", &[dir.display().to_string()]).unwrap();
        assert!(library.available[0]
            .blocked
            .as_deref()
            .unwrap()
            .contains("Manifest.plist.p7b"));
    }
}

#[test]
fn authorization_status_reports_presence_readonly_and_latest_backup() {
    let ipod = TempDir::new().unwrap();
    let backups = TempDir::new().unwrap();
    let itunes = ipod.path().join("iPod_Control/iTunes");
    fs::create_dir_all(&itunes).unwrap();
    let root = ipod.path().to_str().unwrap();

    // Missing IC-Info.sidb.
    let status = authorization::authorization_status(backups.path(), root).unwrap();
    assert!(!status.present);
    assert!(!status.readonly);
    assert!(!status.supported);
    assert!(status.backup_path.is_none());

    // Empty IC-Info.sidb does not count.
    fs::write(itunes.join("IC-Info.sidb"), b"").unwrap();
    let status = authorization::authorization_status(backups.path(), root).unwrap();
    assert!(!status.present);

    // Non-empty IC-Info.sidb counts and is initially writable.
    fs::write(itunes.join("IC-Info.sidb"), b"auth-blob").unwrap();
    let status = authorization::authorization_status(backups.path(), root).unwrap();
    assert!(status.present);
    assert!(!status.readonly);
    assert!(status.supported);
    assert!(status.backup_path.is_none());
}

#[test]
fn backup_game_data_snapshots_atomically_never_deletes_and_handles_missing() {
    let ipod = TempDir::new().unwrap();
    let backups = TempDir::new().unwrap();
    let ctrl = ipod.path().join("iPod_Control");
    fs::create_dir_all(ctrl.join("iTunes")).unwrap();
    let root = ipod.path().to_str().unwrap();

    // Before-setup backup works even when IC-Info.sidb, GameData_RW, GameStats_WO are missing.
    let review1 = scan_games_inner(root, &[]).unwrap();
    let first = backup_game_data_inner(backups.path(), root, &review1.review_id, &[], "before-setup")
        .unwrap();
    assert!(!first.present);
    let first_path = PathBuf::from(first.backup_path.clone().unwrap());
    assert!(first_path.join("snapshot.json").is_file());
    let first_manifest: authorization::SnapshotManifest =
        serde_json::from_slice(&fs::read(first_path.join("snapshot.json")).unwrap()).unwrap();
    assert_eq!(first_manifest.stage, "before-setup");
    assert!(!first_manifest.ic_info_present);
    assert!(first_manifest.files.is_empty());

    // Populate IC-Info.sidb, GameData_RW, and GameStats_WO and take an after-setup backup.
    fs::write(ctrl.join("iTunes/IC-Info.sidb"), b"fairplay-auth").unwrap();
    fs::create_dir_all(ctrl.join("GameData_RW/1D000")).unwrap();
    fs::write(ctrl.join("GameData_RW/1D000/save.dat"), b"progress-1").unwrap();
    fs::create_dir_all(ctrl.join("GameStats_WO")).unwrap();
    fs::write(ctrl.join("GameStats_WO/stats.bin"), b"score-42").unwrap();

    let review2 = scan_games_inner(root, &[]).unwrap();
    let second =
        backup_game_data_inner(backups.path(), root, &review2.review_id, &[], "after-setup")
            .unwrap();
    assert!(second.present);
    let second_path = PathBuf::from(second.backup_path.clone().unwrap());
    assert_ne!(first_path, second_path);
    // Prior snapshot is never deleted.
    assert!(first_path.join("snapshot.json").is_file());
    assert_eq!(
        fs::read(second_path.join("iTunes/IC-Info.sidb")).unwrap(),
        b"fairplay-auth"
    );
    assert_eq!(
        fs::read(second_path.join("GameData_RW/1D000/save.dat")).unwrap(),
        b"progress-1"
    );
    assert_eq!(
        fs::read(second_path.join("GameStats_WO/stats.bin")).unwrap(),
        b"score-42"
    );

    // Invalid stage or stale review_id is rejected.
    assert!(
        backup_game_data_inner(backups.path(), root, "stale-review", &[], "after-setup").is_err()
    );
    assert!(
        backup_game_data_inner(backups.path(), root, &review2.review_id, &[], "../escape")
            .is_err()
    );
}

#[test]
fn set_game_protection_is_reversible_and_preserves_original_permissions() {
    let ipod = make_ipod_root();
    let backups = TempDir::new().unwrap();
    let root = ipod.path().to_str().unwrap();
    let sidb = ipod.path().join("iPod_Control/iTunes/IC-Info.sidb");

    #[cfg(unix)]
    let original_mode = {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(&sidb, fs::Permissions::from_mode(0o640)).unwrap();
        fs::symlink_metadata(&sidb).unwrap().permissions().mode() & 0o777
    };

    let review = scan_games_inner(root, &[]).unwrap();

    // Stale review_id is rejected.
    assert!(set_game_protection_inner(backups.path(), root, "bad-review", &[], true).is_err());

    // Protect (read-only).
    let protected =
        set_game_protection_inner(backups.path(), root, &review.review_id, &[], true).unwrap();
    assert!(protected.present);
    assert!(protected.readonly);
    assert!(protected.supported);
    assert!(fs::symlink_metadata(&sidb).unwrap().permissions().readonly());

    // Calling protect again must not clobber the saved original permissions.
    let protected_again =
        set_game_protection_inner(backups.path(), root, &review.review_id, &[], true).unwrap();
    assert!(protected_again.readonly);

    // Unprotect (restore original permissions).
    let restored =
        set_game_protection_inner(backups.path(), root, &review.review_id, &[], false).unwrap();
    assert!(restored.present);
    assert!(!restored.readonly);
    assert!(!fs::symlink_metadata(&sidb).unwrap().permissions().readonly());

    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        let restored_mode = fs::symlink_metadata(&sidb).unwrap().permissions().mode() & 0o777;
        assert_eq!(restored_mode, original_mode);
    }
}

#[test]
fn install_games_takes_automatic_pre_install_backup_before_drive_write() {
    let ipod = make_ipod_root();
    let backups = TempDir::new().unwrap();
    let ctrl = ipod.path().join("iPod_Control");
    fs::create_dir_all(ctrl.join("GameData_RW")).unwrap();
    fs::write(ctrl.join("GameData_RW/save.bin"), b"my-save").unwrap();

    let source = TempDir::new().unwrap();
    let paths = [make_ipg(source.path(), "", "Phase")];
    let root = ipod.path().to_str().unwrap();
    let review = scan_games_inner(root, &paths).unwrap();

    let installed = install_games_inner(
        root,
        &paths,
        &[CLASSIC_GUID.into()],
        &review.review_id,
        backups.path(),
        &AtomicBool::new(false),
        |_| {},
    )
    .unwrap();
    assert_eq!(installed, vec![CLASSIC_GUID.to_string()]);

    let status = authorization::authorization_status(backups.path(), root).unwrap();
    let snap_dir = PathBuf::from(status.backup_path.expect("pre-install backup expected"));
    let manifest: authorization::SnapshotManifest =
        serde_json::from_slice(&fs::read(snap_dir.join("snapshot.json")).unwrap()).unwrap();
    assert_eq!(manifest.stage, "pre-install");
    assert!(manifest.ic_info_present);
    assert_eq!(
        fs::read(snap_dir.join("GameData_RW/save.bin")).unwrap(),
        b"my-save"
    );
}

#[cfg(unix)]
#[test]
fn backup_and_install_fail_safe_on_symlinks_without_writing_to_drive() {
    use std::os::unix::fs::symlink;

    let ipod = make_ipod_root();
    let backups = TempDir::new().unwrap();
    let ctrl = ipod.path().join("iPod_Control");
    fs::remove_dir(ctrl.join("Games_RO")).unwrap();
    fs::create_dir_all(ctrl.join("GameData_RW")).unwrap();
    symlink("/etc/passwd", ctrl.join("GameData_RW/link.dat")).unwrap();

    let source = TempDir::new().unwrap();
    let paths = [make_ipg(source.path(), "", "Phase")];
    let root = ipod.path().to_str().unwrap();
    let review = scan_games_inner(root, &paths).unwrap();

    let err = install_games_inner(
        root,
        &paths,
        &[CLASSIC_GUID.into()],
        &review.review_id,
        backups.path(),
        &AtomicBool::new(false),
        |_| {},
    )
    .unwrap_err();
    assert!(err.contains("symbolic link"));
    // Fail-safe: Games_RO was not created because pre-install backup aborted first.
    assert!(!ctrl.join("Games_RO").exists());
}
