pub mod artworkdb;
pub mod hash58;
pub mod itunesdb;
pub mod metadata;

use crate::ipod_drive::{files_identical, looks_like_ipod_root, resolve_ci_dir, sha256_hex};
use crate::sync::ProgressEvent;
use artworkdb::load_or_init_artworkdb;
use hash58::{
    parse_firewire_guid, read_firewire_guid_from_ipod, write_sysinfo_guid, SigningMode,
};
use itunesdb::load_or_init_itunesdb;
use metadata::{collect_audio_files, extract_track_metadata, inspect_host_audio_paths};
use serde::{Deserialize, Serialize};
use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use thiserror::Error;

pub use metadata::HostAudioPreview;

const MUSIC_FOLDER_SLOTS: usize = 50;

#[derive(Debug, Error)]
pub enum MusicSyncError {
    #[error("Operation cancelled by user")]
    Cancelled,
    #[error("Selected folder does not look like an iPod drive (missing iPod_Control): {0}")]
    InvalidIpodRoot(String),
    #[error("Invalid FireWire GUID (expected 16 hex characters, e.g. 000A270012345678): {0}")]
    InvalidGuid(String),
    #[error(
        "Could not detect your iPod's FireWire GUID (check SysInfo / SysInfoExtended or enter it manually)"
    )]
    MissingGuid,
    #[error("Unsupported audio format: {0}")]
    UnsupportedFormat(String),
    #[error("Failed to read audio metadata: {0}")]
    Metadata(String),
    #[error("Artwork processing failed: {0}")]
    Artwork(String),
    #[error("iPod database error: {0}")]
    InvalidDatabase(String),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct MusicTrackSummary {
    pub track_id: u32,
    pub db_track_id: String,
    pub title: String,
    pub artist: String,
    pub album: String,
    pub genre: String,
    pub filetype: String,
    pub location: String,
    pub duration_ms: u32,
    pub bitrate_kbps: u32,
    pub sample_rate_hz: u32,
    pub file_size: u64,
    pub has_artwork: bool,
    pub is_flac: bool,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct MusicLibraryScan {
    pub root: String,
    pub has_itunesdb: bool,
    pub has_artworkdb: bool,
    pub has_flac_extension: bool,
    pub firewire_guid: Option<String>,
    pub guid_source: Option<String>,
    pub track_count: usize,
    pub flac_count: usize,
    pub total_audio_bytes: u64,
    pub tracks: Vec<MusicTrackSummary>,
}

#[derive(Clone, Debug, Default)]
pub struct MusicSyncOptions {
    pub firewire_guid: Option<String>,
    pub save_guid_to_sysinfo: bool,
    pub signing_mode_override: Option<SigningMode>,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct MusicSyncReport {
    pub added_tracks: usize,
    pub skipped_duplicates: usize,
    pub removed_tracks: usize,
    pub artwork_added: usize,
    pub copied_bytes: u64,
    pub total_tracks: usize,
    pub warnings: Vec<String>,
}

fn find_ci_file_in(dir: &Path, expected: &str) -> Option<PathBuf> {
    if !dir.is_dir() {
        return None;
    }
    let exact = dir.join(expected);
    if exact.is_file() {
        return Some(exact);
    }
    let lower = expected.to_ascii_lowercase();
    for entry in fs::read_dir(dir).ok()?.flatten() {
        if entry.file_name().to_string_lossy().to_ascii_lowercase() == lower && entry.path().is_file()
        {
            return Some(entry.path());
        }
    }
    None
}

fn resolve_ipod_colon_path(ipod_root: &Path, colon_location: &str) -> Option<PathBuf> {
    let trimmed = colon_location.trim_start_matches(':');
    if trimmed.is_empty() {
        return None;
    }
    let parts: Vec<&str> = trimmed.split(':').collect();
    if parts.is_empty() || !parts[0].eq_ignore_ascii_case("iPod_Control") {
        return None;
    }
    if parts.iter().any(|p| p.is_empty() || *p == "." || *p == ".." || p.contains('/') || p.contains('\\')) {
        return None;
    }
    let mut cur = ipod_root.to_path_buf();
    for (idx, part) in parts.iter().enumerate() {
        if idx + 1 == parts.len() {
            cur = find_ci_file_in(&cur, part).unwrap_or_else(|| cur.join(part));
        } else {
            cur = resolve_ci_dir(&cur, part);
        }
    }
    Some(cur)
}

pub fn scan_music_library(root: &Path) -> Result<MusicLibraryScan, MusicSyncError> {
    if !looks_like_ipod_root(root) {
        return Err(MusicSyncError::InvalidIpodRoot(root.display().to_string()));
    }

    let ipod_control = resolve_ci_dir(root, "iPod_Control");
    let itunes_dir = resolve_ci_dir(&ipod_control, "iTunes");
    let art_dir = resolve_ci_dir(&ipod_control, "Artwork");
    let has_itunesdb = find_ci_file_in(&itunes_dir, "iTunesDB").is_some();
    let has_artworkdb = find_ci_file_in(&art_dir, "ArtworkDB").is_some();

    let revision_dir = resolve_ci_dir(root, "Revision");
    let legacy_revola_dir = resolve_ci_dir(root, "Revola");
    let ext_dir = if resolve_ci_dir(&revision_dir, "Extensions").is_dir() {
        resolve_ci_dir(&revision_dir, "Extensions")
    } else {
        resolve_ci_dir(&legacy_revola_dir, "Extensions")
    };
    let has_flac_extension = find_ci_file_in(&ext_dir, "flac.rvx").is_some();

    let (firewire_guid, guid_source) = match read_firewire_guid_from_ipod(root) {
        Some((guid, src)) => (Some(guid), Some(src)),
        None => (None, None),
    };

    let db = load_or_init_itunesdb(root)?;
    let mut flac_count = 0usize;
    let mut total_audio_bytes = 0u64;
    let tracks: Vec<MusicTrackSummary> = db
        .tracks
        .iter()
        .map(|t| {
            if t.is_flac {
                flac_count += 1;
            }
            total_audio_bytes = total_audio_bytes.saturating_add(t.file_size);
            MusicTrackSummary {
                track_id: t.track_id,
                db_track_id: format!("{:016X}", t.db_track_id),
                title: t.title.clone(),
                artist: t.artist.clone(),
                album: t.album.clone(),
                genre: t.genre.clone(),
                filetype: t.filetype.clone(),
                location: t.location.clone(),
                duration_ms: t.duration_ms,
                bitrate_kbps: t.bitrate_kbps,
                sample_rate_hz: t.sample_rate_hz,
                file_size: t.file_size,
                has_artwork: t.has_artwork,
                is_flac: t.is_flac,
            }
        })
        .collect();

    Ok(MusicLibraryScan {
        root: root.to_string_lossy().into_owned(),
        has_itunesdb,
        has_artworkdb,
        has_flac_extension,
        firewire_guid,
        guid_source,
        track_count: tracks.len(),
        flac_count,
        total_audio_bytes,
        tracks,
    })
}

pub fn preview_host_audio(paths: &[PathBuf]) -> Vec<HostAudioPreview> {
    inspect_host_audio_paths(paths)
}

fn pick_destination_path(
    music_dir: &Path,
    src_path: &Path,
    ext: &str,
    slot_hint: usize,
) -> (String, PathBuf, String) {
    let dir_idx = slot_hint % MUSIC_FOLDER_SLOTS;
    let folder_name = format!("F{:02}", dir_idx);
    let slot_dir = resolve_ci_dir(music_dir, &folder_name);
    let path_tag = sha256_hex(src_path.to_string_lossy().as_bytes());
    let hex_part = &path_tag[..6].to_ascii_uppercase();

    for attempt in 0u32..1000 {
        // Keep filename <= 16 chars to stay well within RetailOS's 35-char path limit.
        let fname = if attempt == 0 {
            format!("RM{hex_part}.{ext}")
        } else {
            format!("RM{hex_part}{attempt:X}.{ext}")
        };
        let candidate = find_ci_file_in(&slot_dir, &fname).unwrap_or_else(|| slot_dir.join(&fname));
        if !candidate.exists() || files_identical(src_path, &candidate) {
            let colon_loc = format!(":iPod_Control:Music:{folder_name}:{fname}");
            return (folder_name, candidate, colon_loc);
        }
    }

    let fallback = format!("RM{slot_hint:06X}.{ext}");
    let candidate = slot_dir.join(&fallback);
    let colon_loc = format!(":iPod_Control:Music:{folder_name}:{fallback}");
    (folder_name, candidate, colon_loc)
}

fn resolve_signing_mode(
    root: &Path,
    options: &MusicSyncOptions,
) -> Result<(SigningMode, Option<[u8; 8]>), MusicSyncError> {
    if let Some(mode) = options.signing_mode_override {
        return Ok((mode, None));
    }
    if let Some(ref explicit) = options.firewire_guid {
        if !explicit.trim().is_empty() {
            let guid = parse_firewire_guid(explicit)?;
            return Ok((SigningMode::FirewireGuid(guid), Some(guid)));
        }
    }
    if let Some((found_hex, _)) = read_firewire_guid_from_ipod(root) {
        let guid = parse_firewire_guid(&found_hex)?;
        return Ok((SigningMode::FirewireGuid(guid), None));
    }
    Err(MusicSyncError::MissingGuid)
}

pub fn sync_music_library_with_progress<P, C>(
    ipod_root: &Path,
    add_paths: &[PathBuf],
    remove_track_ids: &[u32],
    options: &MusicSyncOptions,
    mut on_progress: P,
    is_cancelled: C,
) -> Result<MusicSyncReport, MusicSyncError>
where
    P: FnMut(ProgressEvent),
    C: Fn() -> bool,
{
    if !looks_like_ipod_root(ipod_root) {
        return Err(MusicSyncError::InvalidIpodRoot(
            ipod_root.display().to_string(),
        ));
    }
    if is_cancelled() {
        return Err(MusicSyncError::Cancelled);
    }

    let (signing_mode, explicit_guid) = resolve_signing_mode(ipod_root, options)?;
    if options.save_guid_to_sysinfo {
        if let Some(guid) = explicit_guid {
            write_sysinfo_guid(ipod_root, &guid)?;
        }
    }

    on_progress(ProgressEvent {
        step: "scan".into(),
        detail: "Scanning existing iPod music library...".into(),
        completed: 0,
        total: 1,
    });

    let files = collect_audio_files(add_paths);
    let total_steps = (files.len() as u64).saturating_add(3).max(3);
    let mut completed_steps = 1u64;

    let mut db = load_or_init_itunesdb(ipod_root)?;
    let mut artwork = load_or_init_artworkdb(ipod_root)?;
    let mut report = MusicSyncReport::default();

    let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
    let music_dir = resolve_ci_dir(&ipod_control, "Music");
    fs::create_dir_all(&music_dir)?;

    if !remove_track_ids.is_empty() {
        let remove_set: HashSet<u32> = remove_track_ids.iter().copied().collect();
        let (removed_locs, removed_db_ids) = db.remove_tracks(&remove_set);
        report.removed_tracks = removed_db_ids.len();
        artwork.remove_tracks_by_db_id(&removed_db_ids);

        for loc in removed_locs {
            if let Some(disk_path) = resolve_ipod_colon_path(ipod_root, &loc) {
                if disk_path.is_file() {
                    let _ = fs::remove_file(disk_path);
                }
            }
        }
    }

    for (idx, src_path) in files.iter().enumerate() {
        if is_cancelled() {
            return Err(MusicSyncError::Cancelled);
        }

        let name = src_path
            .file_name()
            .map(|n| n.to_string_lossy().into_owned())
            .unwrap_or_default();
        on_progress(ProgressEvent {
            step: "copy".into(),
            detail: format!("Syncing {name}..."),
            completed: completed_steps,
            total: total_steps,
        });

        let meta = match extract_track_metadata(src_path) {
            Ok(m) => m,
            Err(err) => {
                report.warnings.push(format!("Skipped {name}: {err}"));
                completed_steps += 1;
                continue;
            }
        };

        if db.contains_duplicate(&meta) {
            report.skipped_duplicates += 1;
            completed_steps += 1;
            continue;
        }

        let slot_hint = db.tracks.len().saturating_add(idx);
        let (_, dest_path, colon_location) =
            pick_destination_path(&music_dir, src_path, &meta.ext, slot_hint);
        if let Some(parent) = dest_path.parent() {
            fs::create_dir_all(parent)?;
        }

        if !files_identical(src_path, &dest_path) {
            let tmp_dest = dest_path.with_extension("tmp");
            fs::copy(src_path, &tmp_dest)?;
            if let Ok(file) = fs::OpenOptions::new().read(true).open(&tmp_dest) {
                let _ = file.sync_all();
            }
            fs::rename(&tmp_dest, &dest_path)?;
            report.copied_bytes = report.copied_bytes.saturating_add(meta.file_size);
        }

        let (track_id, db_track_id) = db.allocate_track_ids();
        let art_link = if let Some(ref art_bytes) = meta.cover_art {
            match artwork.add_track_artwork(ipod_root, db_track_id, art_bytes) {
                Ok(mhii_id) => {
                    report.artwork_added += 1;
                    Some((mhii_id, u32::try_from(art_bytes.len()).unwrap_or(u32::MAX)))
                }
                Err(err) => {
                    report
                        .warnings
                        .push(format!("Artwork skipped for {name}: {err}"));
                    None
                }
            }
        } else {
            None
        };

        db.add_track(track_id, db_track_id, &meta, &colon_location, art_link);
        report.added_tracks += 1;
        completed_steps += 1;
    }

    if is_cancelled() {
        return Err(MusicSyncError::Cancelled);
    }

    on_progress(ProgressEvent {
        step: "database".into(),
        detail: "Writing ArtworkDB and iTunesDB...".into(),
        completed: total_steps.saturating_sub(1),
        total: total_steps,
    });

    if artwork.image_count() > 0 || find_ci_file_in(&resolve_ci_dir(&ipod_control, "Artwork"), "ArtworkDB").is_some() {
        artwork.write_atomic(ipod_root)?;
    }
    db.write_atomic(ipod_root, signing_mode)?;

    report.total_tracks = db.tracks.len();
    on_progress(ProgressEvent {
        step: "done".into(),
        detail: format!("Synced {} tracks cleanly", report.total_tracks),
        completed: total_steps,
        total: total_steps,
    });

    Ok(report)
}

#[cfg(test)]
mod tests {
    use super::*;
    use image::{ImageFormat, Rgba, RgbaImage};
    use std::io::Cursor;
    use tempfile::tempdir;

    fn write_minimal_wav(path: &Path, sample_rate: u32) {
        let num_samples = sample_rate / 10; // 100 ms
        let data_bytes = num_samples * 4; // stereo 16-bit
        let mut wav = Vec::with_capacity(44 + data_bytes as usize);
        wav.extend_from_slice(b"RIFF");
        wav.extend_from_slice(&(36 + data_bytes).to_le_bytes());
        wav.extend_from_slice(b"WAVE");
        wav.extend_from_slice(b"fmt ");
        wav.extend_from_slice(&16u32.to_le_bytes());
        wav.extend_from_slice(&1u16.to_le_bytes()); // PCM
        wav.extend_from_slice(&2u16.to_le_bytes()); // stereo
        wav.extend_from_slice(&sample_rate.to_le_bytes());
        wav.extend_from_slice(&(sample_rate * 4).to_le_bytes());
        wav.extend_from_slice(&4u16.to_le_bytes());
        wav.extend_from_slice(&16u16.to_le_bytes());
        wav.extend_from_slice(b"data");
        wav.extend_from_slice(&data_bytes.to_le_bytes());
        wav.resize(44 + data_bytes as usize, 0);
        fs::write(path, wav).unwrap();
    }

    fn write_cover_png(path: &Path) {
        let mut img = RgbaImage::new(64, 64);
        for pixel in img.pixels_mut() {
            *pixel = Rgba([0, 128, 255, 255]);
        }
        let mut png_bytes = Vec::new();
        image::DynamicImage::ImageRgba8(img)
            .write_to(&mut Cursor::new(&mut png_bytes), ImageFormat::Png)
            .unwrap();
        fs::write(path, png_bytes).unwrap();
    }

    #[test]
    fn full_music_sync_incremental_and_removal_workflow() {
        let ipod = tempdir().unwrap();
        fs::create_dir_all(ipod.path().join("iPod_Control/Device")).unwrap();

        let src_dir = tempdir().unwrap();
        let album1 = src_dir.path().join("album1");
        fs::create_dir_all(&album1).unwrap();
        let wav1 = album1.join("Alpha Song.wav");
        let wav2 = src_dir.path().join("Beta Song.wav");
        write_minimal_wav(&wav1, 44_100);
        write_cover_png(&album1.join("cover.png"));
        write_minimal_wav(&wav2, 48_000);

        let opts = MusicSyncOptions {
            firewire_guid: Some("000A270012345678".to_string()),
            save_guid_to_sysinfo: true,
            signing_mode_override: None,
        };

        let report1 = sync_music_library_with_progress(
            ipod.path(),
            &[album1],
            &[],
            &opts,
            |_| {},
            || false,
        )
        .unwrap();
        assert_eq!(report1.added_tracks, 1);
        assert_eq!(report1.artwork_added, 1);
        assert_eq!(report1.total_tracks, 1);

        let scan1 = scan_music_library(ipod.path()).unwrap();
        assert!(scan1.has_itunesdb);
        assert!(scan1.has_artworkdb);
        assert_eq!(scan1.firewire_guid.as_deref(), Some("000A270012345678"));
        assert_eq!(scan1.tracks.len(), 1);
        assert!(scan1.tracks[0].has_artwork);
        let fname = scan1.tracks[0].location.rsplit(':').next().unwrap();
        assert!(fname.len() <= 35, "filename too long: {fname}");

        // Second sync with duplicate wav1 + new wav2.
        let report2 = sync_music_library_with_progress(
            ipod.path(),
            &[wav1, wav2],
            &[],
            &MusicSyncOptions::default(), // Picks up saved SysInfo GUID automatically!
            |_| {},
            || false,
        )
        .unwrap();
        assert_eq!(report2.added_tracks, 1);
        assert_eq!(report2.skipped_duplicates, 1);
        assert_eq!(report2.total_tracks, 2);

        // Remove first track and confirm deletion + DB update.
        let scan2 = scan_music_library(ipod.path()).unwrap();
        let first_id = scan2.tracks[0].track_id;
        let first_loc = scan2.tracks[0].location.clone();
        let report3 = sync_music_library_with_progress(
            ipod.path(),
            &[],
            &[first_id],
            &MusicSyncOptions::default(),
            |_| {},
            || false,
        )
        .unwrap();
        assert_eq!(report3.removed_tracks, 1);
        assert_eq!(report3.total_tracks, 1);
        assert!(!resolve_ipod_colon_path(ipod.path(), &first_loc).unwrap().exists());
    }
}
