use crate::music_sync::MusicSyncError;
use lofty::file::{AudioFile, TaggedFileExt};
use lofty::picture::PictureType;
use lofty::probe::Probe;
use lofty::tag::{Accessor, ItemKey};
use serde::{Deserialize, Serialize};
use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};

const SUPPORTED_AUDIO_EXTENSIONS: &[&str] = &[
    "flac", "opus", "ogg", "oga", "wv", "m4a", "m4b", "mp4", "mp3", "wav", "aif", "aiff", "aifc",
    "afc",
];

const SIDECAR_ART_NAMES: &[&str] = &[
    "cover.jpg",
    "cover.jpeg",
    "cover.png",
    "folder.jpg",
    "folder.jpeg",
    "folder.png",
    "front.jpg",
    "front.jpeg",
    "front.png",
    "album.jpg",
    "album.png",
];

#[derive(Clone, Debug)]
pub struct ExtractedTrackMeta {
    pub title: String,
    pub sort_title: String,
    pub artist: String,
    pub sort_artist: String,
    pub album: String,
    pub sort_album: String,
    pub album_artist: String,
    pub sort_album_artist: String,
    pub genre: String,
    pub composer: String,
    pub sort_composer: String,
    pub comment: String,
    pub track_number: u32,
    pub total_tracks: u32,
    pub disc_number: u32,
    pub total_discs: u32,
    pub year: u32,
    pub duration_ms: u32,
    pub bitrate_kbps: u32,
    pub sample_rate_hz: u32,
    pub file_size: u64,
    pub ext: String,
    pub filetype_code: u32,
    pub filetype_label: String,
    pub mp3_flag: u8,
    pub mpeg_audio_type: u16,
    pub cover_art: Option<Vec<u8>>,
}

#[derive(Clone, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct HostAudioPreview {
    pub path: String,
    pub file_name: String,
    pub title: String,
    pub artist: String,
    pub album: String,
    pub ext: String,
    pub duration_ms: u32,
    pub bitrate_kbps: u32,
    pub sample_rate_hz: u32,
    pub file_size: u64,
    pub has_cover_art: bool,
    pub error: Option<String>,
}

pub fn is_supported_audio_extension(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .map(|e| SUPPORTED_AUDIO_EXTENSIONS.contains(&e.to_ascii_lowercase().as_str()))
        .unwrap_or(false)
}

pub fn collect_audio_files(inputs: &[PathBuf]) -> Vec<PathBuf> {
    let mut files = Vec::new();
    let mut seen = HashSet::new();

    for input in inputs {
        collect_recursive(input, 0, &mut seen, &mut files);
    }

    files.sort();
    files
}

fn collect_recursive(
    path: &Path,
    depth: usize,
    seen: &mut HashSet<PathBuf>,
    out: &mut Vec<PathBuf>,
) {
    if depth > 32 {
        return;
    }
    let Ok(meta) = fs::symlink_metadata(path) else {
        return;
    };
    if meta.file_type().is_symlink() {
        return;
    }
    if meta.is_file() {
        if is_supported_audio_extension(path) {
            let key = fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf());
            if seen.insert(key) {
                out.push(path.to_path_buf());
            }
        }
        return;
    }
    if meta.is_dir() {
        let Ok(entries) = fs::read_dir(path) else {
            return;
        };
        let mut children: Vec<PathBuf> = entries
            .flatten()
            .filter(|e| !e.file_name().to_string_lossy().starts_with('.'))
            .map(|e| e.path())
            .collect();
        children.sort();
        for child in children {
            collect_recursive(&child, depth + 1, seen, out);
        }
    }
}

fn format_info_for_ext(ext: &str) -> (u32, &'static str, u8, u16) {
    match ext {
        "flac" => (u32::from_be_bytes(*b"FLAC"), "FLAC audio file", 0, 0),
        "opus" => (u32::from_be_bytes(*b"OPUS"), "Opus audio file", 0, 0),
        "ogg" | "oga" => (u32::from_be_bytes(*b"OGG "), "Ogg audio file", 0, 0),
        "wv" => (u32::from_be_bytes(*b"WV  "), "WavPack audio file", 0, 0),
        "m4b" => (u32::from_be_bytes(*b"M4B "), "Audiobook file", 0, 0),
        "m4a" | "mp4" => (u32::from_be_bytes(*b"M4A "), "AAC audio file", 0, 0),
        "mp3" => (u32::from_be_bytes(*b"MP3 "), "MPEG audio file", 1, 0x0100),
        "wav" => (u32::from_be_bytes(*b"WAV "), "WAV audio file", 0, 0),
        "aif" | "aiff" | "aifc" | "afc" => (u32::from_be_bytes(*b"AIFF"), "AIFF audio file", 0, 0),
        _ => (u32::from_be_bytes(*b"M4A "), "Audio file", 0, 0),
    }
}

fn parse_leading_year(value: &str) -> Option<u32> {
    let digits: String = value
        .trim()
        .chars()
        .take_while(|c| c.is_ascii_digit())
        .collect();
    if digits.len() >= 4 {
        digits[..4].parse().ok()
    } else {
        None
    }
}

fn read_sidecar_art(audio_path: &Path) -> Option<Vec<u8>> {
    let parent = audio_path.parent()?;
    let entries = fs::read_dir(parent).ok()?;
    let mut by_lower = Vec::new();
    for entry in entries.flatten() {
        if entry.path().is_file() {
            by_lower.push((
                entry.file_name().to_string_lossy().to_ascii_lowercase(),
                entry.path(),
            ));
        }
    }
    for wanted in SIDECAR_ART_NAMES {
        if let Some((_, path)) = by_lower.iter().find(|(name, _)| name == wanted) {
            if let Ok(bytes) = fs::read(path) {
                if !bytes.is_empty() {
                    return Some(bytes);
                }
            }
        }
    }
    None
}

pub fn extract_track_metadata(path: &Path) -> Result<ExtractedTrackMeta, MusicSyncError> {
    let file_size = fs::metadata(path)?.len();
    let ext = path
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .unwrap_or_default();
    if !SUPPORTED_AUDIO_EXTENSIONS.contains(&ext.as_str()) {
        return Err(MusicSyncError::UnsupportedFormat(path.display().to_string()));
    }

    let tagged = Probe::open(path)
        .map_err(|e| MusicSyncError::Metadata(format!("{}: {e}", path.display())))?
        .read()
        .map_err(|e| MusicSyncError::Metadata(format!("{}: {e}", path.display())))?;

    let props = tagged.properties();
    let duration_ms = u32::try_from(props.duration().as_millis()).unwrap_or(u32::MAX);
    let sample_rate_hz = props.sample_rate().unwrap_or(44_100);
    let mut bitrate_kbps = props
        .audio_bitrate()
        .or_else(|| props.overall_bitrate())
        .unwrap_or(0);
    if bitrate_kbps == 0 && duration_ms > 0 {
        let estimated = (file_size.saturating_mul(8)) / u64::from(duration_ms);
        bitrate_kbps = u32::try_from(estimated).unwrap_or(0);
    }

    let fallback_title = path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("Untitled")
        .to_string();

    let tag = tagged.primary_tag().or_else(|| tagged.first_tag());
    let mut title = fallback_title;
    let mut sort_title = String::new();
    let mut artist = "Unknown Artist".to_string();
    let mut sort_artist = String::new();
    let mut album = "Unknown Album".to_string();
    let mut sort_album = String::new();
    let mut album_artist = String::new();
    let mut sort_album_artist = String::new();
    let mut genre = String::new();
    let mut composer = String::new();
    let mut sort_composer = String::new();
    let mut comment = String::new();
    let mut track_number = 0;
    let mut total_tracks = 0;
    let mut disc_number = 0;
    let mut total_discs = 0;
    let mut year = 0;
    let mut cover_art = None;

    if let Some(tag) = tag {
        if let Some(v) = tag.title() {
            if !v.trim().is_empty() {
                title = v.trim().to_string();
            }
        }
        if let Some(v) = tag.artist() {
            if !v.trim().is_empty() {
                artist = v.trim().to_string();
            }
        }
        if let Some(v) = tag.album() {
            if !v.trim().is_empty() {
                album = v.trim().to_string();
            }
        }
        if let Some(v) = tag.genre() {
            genre = v.trim().to_string();
        }
        if let Some(v) = tag.comment() {
            comment = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::AlbumArtist) {
            album_artist = v.trim().to_string();
        }
        if album_artist.is_empty() {
            if let Some(key) = ItemKey::from_key(tag.tag_type(), "ALBUMARTISTS") {
                if let Some(v) = tag.get_string(key) {
                    album_artist = v.trim().to_string();
                }
            }
        }
        if let Some(v) = tag.get_string(ItemKey::TrackTitleSortOrder) {
            sort_title = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::TrackArtistSortOrder) {
            sort_artist = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::AlbumTitleSortOrder) {
            sort_album = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::AlbumArtistSortOrder) {
            sort_album_artist = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::Composer) {
            composer = v.trim().to_string();
        }
        if let Some(v) = tag.get_string(ItemKey::ComposerSortOrder) {
            sort_composer = v.trim().to_string();
        }
        track_number = tag.track().unwrap_or(0);
        total_tracks = tag.track_total().unwrap_or(0);
        disc_number = tag.disk().unwrap_or(0);
        total_discs = tag.disk_total().unwrap_or(0);
        year = tag
            .get_string(ItemKey::RecordingDate)
            .and_then(parse_leading_year)
            .or_else(|| tag.get_string(ItemKey::Year).and_then(parse_leading_year))
            .or_else(|| {
                tag.get_string(ItemKey::OriginalReleaseDate)
                    .and_then(parse_leading_year)
            })
            .unwrap_or(0);

        let pic = tag
            .pictures()
            .iter()
            .find(|p| p.pic_type() == PictureType::CoverFront)
            .or_else(|| tag.pictures().first());
        if let Some(pic) = pic {
            let data = pic.data();
            if !data.is_empty() {
                cover_art = Some(data.to_vec());
            }
        }
    }

    if cover_art.is_none() {
        cover_art = read_sidecar_art(path);
    }

    let (filetype_code, filetype_label, mp3_flag, mpeg_audio_type) = format_info_for_ext(&ext);

    Ok(ExtractedTrackMeta {
        title,
        sort_title,
        artist,
        sort_artist,
        album,
        sort_album,
        album_artist,
        sort_album_artist,
        genre,
        composer,
        sort_composer,
        comment,
        track_number,
        total_tracks,
        disc_number,
        total_discs,
        year,
        duration_ms,
        bitrate_kbps,
        sample_rate_hz,
        file_size,
        ext,
        filetype_code,
        filetype_label: filetype_label.to_string(),
        mp3_flag,
        mpeg_audio_type,
        cover_art,
    })
}

pub fn inspect_host_audio_paths(paths: &[PathBuf]) -> Vec<HostAudioPreview> {
    let files = collect_audio_files(paths);
    files
        .into_iter()
        .map(|path| {
            let file_name = path
                .file_name()
                .map(|n| n.to_string_lossy().into_owned())
                .unwrap_or_default();
            let ext = path
                .extension()
                .and_then(|e| e.to_str())
                .unwrap_or("")
                .to_ascii_lowercase();
            match extract_track_metadata(&path) {
                Ok(meta) => HostAudioPreview {
                    path: path.to_string_lossy().into_owned(),
                    file_name,
                    title: meta.title,
                    artist: meta.artist,
                    album: meta.album,
                    ext: meta.ext,
                    duration_ms: meta.duration_ms,
                    bitrate_kbps: meta.bitrate_kbps,
                    sample_rate_hz: meta.sample_rate_hz,
                    file_size: meta.file_size,
                    has_cover_art: meta.cover_art.is_some(),
                    error: None,
                },
                Err(err) => HostAudioPreview {
                    path: path.to_string_lossy().into_owned(),
                    file_name: file_name.clone(),
                    title: path
                        .file_stem()
                        .map(|s| s.to_string_lossy().into_owned())
                        .unwrap_or(file_name),
                    artist: "Unknown Artist".to_string(),
                    album: "Unknown Album".to_string(),
                    ext,
                    duration_ms: 0,
                    bitrate_kbps: 0,
                    sample_rate_hz: 0,
                    file_size: fs::metadata(&path).map(|m| m.len()).unwrap_or(0),
                    has_cover_art: false,
                    error: Some(err.to_string()),
                },
            }
        })
        .collect()
}
