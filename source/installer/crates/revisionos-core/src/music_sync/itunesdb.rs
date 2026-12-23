use crate::ipod_drive::resolve_ci_dir;
use crate::music_sync::hash58::{sign_itunesdb_hash58, SigningMode};
use crate::music_sync::metadata::ExtractedTrackMeta;
use crate::music_sync::MusicSyncError;
use std::collections::{BTreeMap, HashSet};
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

// Difference between Unix epoch (1970-01-01) and Mac HFS+ epoch (1904-01-01).
const MAC_EPOCH_OFFSET_SECS: u64 = 2_082_844_800;

const PLAYLIST_PREFS_NONZERO_AT_24: [u8; 100] = [
    0x84, 0x00, 0x01, 0x00, 0x05, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x01, 0x00, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00,
    0x64, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14,
    0x00, 0x32, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x14, 0x00, 0x5a, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x14, 0x00, 0x50, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x15, 0x00, 0x7d, 0x00, 0x01, 0x00, 0x00, 0x00,
];

const BROWSE_INDEX_KINDS: [u32; 10] = [3, 4, 5, 7, 0x12, 0x1d, 0x1e, 0x1f, 0x23, 0x24];

#[derive(Clone, Debug)]
pub struct ParsedTrackRecord {
    pub track_id: u32,
    pub db_track_id: u64,
    pub raw_chunk: Vec<u8>,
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
    pub show: String,
    pub sort_show: String,
    pub filetype: String,
    pub location: String,
    pub track_number: u32,
    pub disc_number: u32,
    pub season_number: u32,
    pub episode_number: u32,
    pub bitrate_kbps: u32,
    pub sample_rate_hz: u32,
    pub duration_ms: u32,
    pub file_size: u64,
    pub has_artwork: bool,
    pub is_flac: bool,
}

#[derive(Clone, Debug)]
struct PreservedPlaylist {
    raw_header: Vec<u8>,
    mhods_raw: Vec<Vec<u8>>,
    mhips: Vec<(u32, Vec<u8>)>,
}

#[derive(Clone, Debug)]
pub struct ItunesDatabaseState {
    mhbd_header: Vec<u8>,
    db_id: u64,
    db_id_2: u64,
    master_title: String,
    master_playlist_id: u64,
    pub tracks: Vec<ParsedTrackRecord>,
    user_playlists: Vec<PreservedPlaylist>,
    podcast_playlists: Vec<PreservedPlaylist>,
    next_track_id: u32,
    next_persistent_id: u64,
}

impl Default for ItunesDatabaseState {
    fn default() -> Self {
        let now_seed = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos() as u64)
            .unwrap_or(0x4950_4f44_2026_0001);
        let db_id = (now_seed ^ 0x5245_5649_5349_4f4e).max(0x1000_0001);
        let db_id_2 = (db_id.rotate_left(17) ^ 0x1234_5678_9abc_def1).max(0x2000_0001);

        let mut mhbd_header = vec![0u8; 0xf4];
        mhbd_header[0x00..0x04].copy_from_slice(b"mhbd");
        mhbd_header[0x04..0x08].copy_from_slice(&0xf4u32.to_le_bytes());
        mhbd_header[0x0c..0x10].copy_from_slice(&1u32.to_le_bytes());
        mhbd_header[0x10..0x14].copy_from_slice(&0x20u32.to_le_bytes());
        mhbd_header[0x18..0x20].copy_from_slice(&db_id.to_le_bytes());
        mhbd_header[0x20] = 2; // FAT32 / Windows platform
        mhbd_header[0x24..0x2c].copy_from_slice(&db_id_2.to_le_bytes());
        mhbd_header[0x30..0x32].copy_from_slice(&1u16.to_le_bytes());
        mhbd_header[0x46..0x48].copy_from_slice(b"en");
        mhbd_header[0x48..0x50].copy_from_slice(&db_id.to_le_bytes());
        mhbd_header[0x50..0x54].copy_from_slice(&1u32.to_le_bytes());
        mhbd_header[0x54..0x58].copy_from_slice(&15u32.to_le_bytes());

        Self {
            mhbd_header,
            db_id,
            db_id_2,
            master_title: "RevisionOS".to_string(),
            master_playlist_id: db_id ^ 0x0000_ffff_0000_0001,
            tracks: Vec::new(),
            user_playlists: Vec::new(),
            podcast_playlists: Vec::new(),
            next_track_id: 100,
            next_persistent_id: 0x1000_0000_0000_0100,
        }
    }
}

fn read_u16(buf: &[u8], off: usize) -> u16 {
    u16::from_le_bytes([buf[off], buf[off + 1]])
}

fn read_u32(buf: &[u8], off: usize) -> u32 {
    u32::from_le_bytes([buf[off], buf[off + 1], buf[off + 2], buf[off + 3]])
}

fn read_u64(buf: &[u8], off: usize) -> u64 {
    u64::from_le_bytes([
        buf[off],
        buf[off + 1],
        buf[off + 2],
        buf[off + 3],
        buf[off + 4],
        buf[off + 5],
        buf[off + 6],
        buf[off + 7],
    ])
}

fn find_ci_file(dir: &Path, expected: &str) -> Option<PathBuf> {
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

fn current_mac_timestamp() -> u32 {
    let unix_secs = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0);
    u32::try_from(unix_secs.saturating_add(MAC_EPOCH_OFFSET_SECS)).unwrap_or(u32::MAX)
}

fn decode_itunes_string_mhod(chunk: &[u8]) -> Option<(u16, String)> {
    if chunk.len() < 0x28 || &chunk[0..4] != b"mhod" {
        return None;
    }
    let hdr_len = read_u32(chunk, 4) as usize;
    let total_len = read_u32(chunk, 8) as usize;
    if hdr_len < 0x18 || total_len > chunk.len() {
        return None;
    }
    let mhod_type = read_u16(chunk, 0x0c);
    // String MHODs have type < 50 (with 17 chapter data / 32 video details handled carefully).
    if !(1..=44).contains(&mhod_type) || mhod_type == 17 || mhod_type == 32 {
        return None;
    }
    if hdr_len + 0x10 > total_len {
        return None;
    }
    let encoding = read_u32(chunk, hdr_len);
    let str_len = read_u32(chunk, hdr_len + 4) as usize;
    let str_start = hdr_len + 0x10;
    let str_end = str_start.checked_add(str_len)?;
    if str_end > total_len {
        return None;
    }
    let raw = &chunk[str_start..str_end];
    // iTunesDB MhodStringPrefix: encoding == 2 is UTF-8, otherwise UTF-16LE.
    let value = if encoding == 2 {
        String::from_utf8_lossy(raw).into_owned()
    } else {
        let units: Vec<u16> = raw
            .chunks_exact(2)
            .map(|c| u16::from_le_bytes([c[0], c[1]]))
            .collect();
        String::from_utf16_lossy(&units)
    };
    Some((mhod_type, value))
}

fn encode_itunes_string_mhod(mhod_type: u16, value: &str) -> Vec<u8> {
    let mut utf16_bytes = Vec::with_capacity(value.len() * 2);
    for unit in value.encode_utf16() {
        utf16_bytes.extend_from_slice(&unit.to_le_bytes());
    }
    let total_len = 0x28 + utf16_bytes.len();
    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&mhod_type.to_le_bytes());

    // MhodStringPrefix (0x18..0x28): encoding_indicator=1 (UTF-16LE), len, bypass_pair_composition=1.
    buf[0x18..0x1c].copy_from_slice(&1u32.to_le_bytes());
    buf[0x1c..0x20].copy_from_slice(&(utf16_bytes.len() as u32).to_le_bytes());
    buf[0x20] = 1;
    buf[0x28..].copy_from_slice(&utf16_bytes);
    buf
}

fn parse_mhit_chunk(raw_chunk: &[u8]) -> Option<ParsedTrackRecord> {
    if raw_chunk.len() < 0x90 || &raw_chunk[0..4] != b"mhit" {
        return None;
    }
    let hdr_len = read_u32(raw_chunk, 4) as usize;
    let total_len = read_u32(raw_chunk, 8) as usize;
    if hdr_len < 0x90 || total_len > raw_chunk.len() {
        return None;
    }

    let child_count = read_u32(raw_chunk, 0x0c) as usize;
    let track_id = read_u32(raw_chunk, 0x10);
    let filetype_code = read_u32(raw_chunk, 0x18);
    let file_size = u64::from(read_u32(raw_chunk, 0x24));
    let duration_ms = read_u32(raw_chunk, 0x28);
    let track_number = read_u32(raw_chunk, 0x2c);
    let bitrate_kbps = read_u32(raw_chunk, 0x38);
    let sr_fixed = read_u32(raw_chunk, 0x3c) >> 16;
    let sr_float = if hdr_len >= 0x8c {
        let f = f32::from_le_bytes([
            raw_chunk[0x88],
            raw_chunk[0x89],
            raw_chunk[0x8a],
            raw_chunk[0x8b],
        ]);
        if f.is_finite() && f > 0.0 {
            f.round() as u32
        } else {
            0
        }
    } else {
        0
    };
    let sr1 = if sr_float > 0 { sr_float } else { sr_fixed };
    let disc_number = if hdr_len >= 0x60 { read_u32(raw_chunk, 0x5c) } else { 0 };
    let db_track_id = if hdr_len >= 0x78 {
        read_u64(raw_chunk, 0x70)
    } else {
        u64::from(track_id)
    };
    let artwork_count = if hdr_len >= 0x7e { read_u16(raw_chunk, 0x7c) } else { 0 };
    let has_artwork_flag = if hdr_len >= 0xa5 { raw_chunk[0xa4] == 1 } else { false };
    let season_number = if hdr_len >= 0xd8 { read_u32(raw_chunk, 0xd4) } else { 0 };
    let episode_number = if hdr_len >= 0xdc { read_u32(raw_chunk, 0xd8) } else { 0 };

    let mut rec = ParsedTrackRecord {
        track_id,
        db_track_id,
        raw_chunk: raw_chunk[..total_len].to_vec(),
        title: String::new(),
        sort_title: String::new(),
        artist: String::new(),
        sort_artist: String::new(),
        album: String::new(),
        sort_album: String::new(),
        album_artist: String::new(),
        sort_album_artist: String::new(),
        genre: String::new(),
        composer: String::new(),
        sort_composer: String::new(),
        show: String::new(),
        sort_show: String::new(),
        filetype: String::new(),
        location: String::new(),
        track_number,
        disc_number,
        season_number,
        episode_number,
        bitrate_kbps,
        sample_rate_hz: sr1,
        duration_ms,
        file_size,
        has_artwork: artwork_count > 0 || has_artwork_flag,
        is_flac: filetype_code == u32::from_be_bytes(*b"FLAC"),
    };

    let mut pos = hdr_len;
    for _ in 0..child_count {
        if pos + 0x18 > total_len || &raw_chunk[pos..pos + 4] != b"mhod" {
            break;
        }
        let mhod_len = read_u32(raw_chunk, pos + 8) as usize;
        if mhod_len < 0x18 || pos + mhod_len > total_len {
            break;
        }
        if let Some((mhod_type, val)) = decode_itunes_string_mhod(&raw_chunk[pos..pos + mhod_len]) {
            match mhod_type {
                1 => rec.title = val,
                2 => {
                    if val.to_ascii_lowercase().ends_with(".flac") {
                        rec.is_flac = true;
                    }
                    rec.location = val;
                }
                3 => rec.album = val,
                4 => rec.artist = val,
                5 => rec.genre = val,
                6 => rec.filetype = val,
                12 => rec.composer = val,
                19 => rec.show = val,
                22 => rec.album_artist = val,
                23 => rec.sort_artist = val,
                27 => rec.sort_title = val,
                28 => rec.sort_album = val,
                29 => rec.sort_album_artist = val,
                30 => rec.sort_composer = val,
                31 => rec.sort_show = val,
                _ => {}
            }
        }
        pos += mhod_len;
    }

    if rec.title.is_empty() {
        rec.title = rec
            .location
            .rsplit(':')
            .next()
            .unwrap_or("Track")
            .to_string();
    }

    Some(rec)
}

fn parse_mhyp_chunk(raw_chunk: &[u8]) -> Option<(bool, u64, Option<String>, PreservedPlaylist)> {
    if raw_chunk.len() < 0x5c || &raw_chunk[0..4] != b"mhyp" {
        return None;
    }
    let hdr_len = read_u32(raw_chunk, 4) as usize;
    let total_len = read_u32(raw_chunk, 8) as usize;
    if hdr_len < 0x5c || total_len > raw_chunk.len() {
        return None;
    }
    let mhod_count = read_u32(raw_chunk, 0x0c) as usize;
    let mhip_count = read_u32(raw_chunk, 0x10) as usize;
    let is_master = (raw_chunk[0x14] & 1) != 0 && read_u16(raw_chunk, 0x50) == 0;
    let playlist_id = read_u64(raw_chunk, 0x1c);

    let mut pos = hdr_len;
    let mut mhods_raw = Vec::new();
    let mut title = None;
    for _ in 0..mhod_count {
        if pos + 0x18 > total_len || &raw_chunk[pos..pos + 4] != b"mhod" {
            break;
        }
        let len = read_u32(raw_chunk, pos + 8) as usize;
        if len < 0x18 || pos + len > total_len {
            break;
        }
        if title.is_none() {
            if let Some((1, s)) = decode_itunes_string_mhod(&raw_chunk[pos..pos + len]) {
                title = Some(s);
            }
        }
        mhods_raw.push(raw_chunk[pos..pos + len].to_vec());
        pos += len;
    }

    let mut mhips = Vec::new();
    for _ in 0..mhip_count {
        if pos + 0x1c > total_len || &raw_chunk[pos..pos + 4] != b"mhip" {
            break;
        }
        let len = read_u32(raw_chunk, pos + 8) as usize;
        if len < 0x1c || pos + len > total_len {
            break;
        }
        let track_id = read_u32(raw_chunk, pos + 0x18);
        mhips.push((track_id, raw_chunk[pos..pos + len].to_vec()));
        pos += len;
    }

    Some((
        is_master,
        playlist_id,
        title,
        PreservedPlaylist {
            raw_header: raw_chunk[..hdr_len].to_vec(),
            mhods_raw,
            mhips,
        },
    ))
}

pub fn load_or_init_itunesdb(ipod_root: &Path) -> Result<ItunesDatabaseState, MusicSyncError> {
    let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
    let itunes_dir = resolve_ci_dir(&ipod_control, "iTunes");
    let Some(db_path) = itunes_dir
        .is_dir()
        .then(|| find_ci_file(&itunes_dir, "iTunesDB"))
        .flatten()
    else {
        return Ok(ItunesDatabaseState::default());
    };

    let data = fs::read(&db_path)?;
    if data.len() < 0x6c || &data[0..4] != b"mhbd" {
        return Err(MusicSyncError::InvalidDatabase(
            "Existing iTunesDB does not begin with a valid mhbd header".to_string(),
        ));
    }

    let mhbd_hdr_len = (read_u32(&data, 4) as usize).max(0xf4).min(data.len());
    let mut state = ItunesDatabaseState::default();
    state.mhbd_header = data[..mhbd_hdr_len].to_vec();
    if state.mhbd_header.len() < 0xf4 {
        state.mhbd_header.resize(0xf4, 0);
        state.mhbd_header[0x04..0x08].copy_from_slice(&0xf4u32.to_le_bytes());
    }
    state.db_id = read_u64(&state.mhbd_header, 0x18).max(1);
    state.db_id_2 = read_u64(&state.mhbd_header, 0x24).max(1);
    state.mhbd_header[0x10..0x14].copy_from_slice(&0x20u32.to_le_bytes());

    let dataset_count = read_u32(&data, 0x14) as usize;
    let mut pos = read_u32(&data, 4) as usize;
    let mut parsed_dataset2 = false;
    let mut parsed_dataset3 = false;

    for _ in 0..dataset_count {
        if pos + 0x10 > data.len() || &data[pos..pos + 4] != b"mhsd" {
            break;
        }
        let mhsd_hdr = read_u32(&data, pos + 4) as usize;
        let mhsd_total = read_u32(&data, pos + 8) as usize;
        if mhsd_hdr < 0x10 || pos + mhsd_total > data.len() {
            break;
        }
        let kind = read_u32(&data, pos + 0x0c);
        let child_off = pos + mhsd_hdr;
        let end_off = pos + mhsd_total;

        if kind == 1 && child_off + 0x0c <= end_off && &data[child_off..child_off + 4] == b"mhlt" {
            let mhlt_hdr = read_u32(&data, child_off + 4) as usize;
            let track_count = read_u32(&data, child_off + 8) as usize;
            let mut tpos = child_off + mhlt_hdr;
            for _ in 0..track_count {
                if tpos + 0x0c > end_off || &data[tpos..tpos + 4] != b"mhit" {
                    break;
                }
                let mhit_len = read_u32(&data, tpos + 8) as usize;
                if mhit_len < 0x90 || tpos + mhit_len > end_off {
                    break;
                }
                if let Some(rec) = parse_mhit_chunk(&data[tpos..tpos + mhit_len]) {
                    state.next_track_id = state.next_track_id.max(rec.track_id.saturating_add(1));
                    state.next_persistent_id =
                        state.next_persistent_id.max(rec.db_track_id.saturating_add(1));
                    state.tracks.push(rec);
                }
                tpos += mhit_len;
            }
        } else if (kind == 2 || kind == 3)
            && child_off + 0x0c <= end_off
            && &data[child_off..child_off + 4] == b"mhlp"
        {
            if kind == 2 && parsed_dataset2 {
                pos = end_off;
                continue;
            }
            if kind == 3 && parsed_dataset3 {
                pos = end_off;
                continue;
            }
            let mhlp_hdr = read_u32(&data, child_off + 4) as usize;
            let pl_count = read_u32(&data, child_off + 8) as usize;
            let mut ppos = child_off + mhlp_hdr;
            for _ in 0..pl_count {
                if ppos + 0x0c > end_off || &data[ppos..ppos + 4] != b"mhyp" {
                    break;
                }
                let plen = read_u32(&data, ppos + 8) as usize;
                if plen < 0x5c || ppos + plen > end_off {
                    break;
                }
                if let Some((is_master, pid, maybe_title, preserved)) =
                    parse_mhyp_chunk(&data[ppos..ppos + plen])
                {
                    if is_master {
                        if kind == 2 {
                            state.master_playlist_id = pid;
                            if let Some(t) = maybe_title.filter(|s| !s.trim().is_empty()) {
                                state.master_title = t;
                            }
                        }
                    } else if kind == 2 {
                        state.user_playlists.push(preserved);
                    } else {
                        state.podcast_playlists.push(preserved);
                    }
                }
                ppos += plen;
            }
            if kind == 2 {
                parsed_dataset2 = true;
            } else {
                parsed_dataset3 = true;
            }
        }

        pos = end_off;
    }

    Ok(state)
}

fn strip_leading_article_lower(input: &str) -> String {
    let trimmed = input.trim();
    let lower = trimmed.to_lowercase();
    for article in ["the ", "an ", "a "] {
        if lower.starts_with(article) {
            return trimmed[article.len()..].to_lowercase();
        }
    }
    lower
}

fn browse_sort_key(track: &ParsedTrackRecord, sort_type: u32) -> (Vec<String>, String) {
    let title = strip_leading_article_lower(if track.sort_title.is_empty() {
        &track.title
    } else {
        &track.sort_title
    });
    let album = strip_leading_article_lower(if track.sort_album.is_empty() {
        &track.album
    } else {
        &track.sort_album
    });
    let artist = strip_leading_article_lower(if track.sort_artist.is_empty() {
        &track.artist
    } else {
        &track.sort_artist
    });
    let album_artist = strip_leading_article_lower(if !track.sort_album_artist.is_empty() {
        &track.sort_album_artist
    } else if !track.album_artist.is_empty() {
        &track.album_artist
    } else if !track.sort_artist.is_empty() {
        &track.sort_artist
    } else {
        &track.artist
    });
    let composer = strip_leading_article_lower(if track.sort_composer.is_empty() {
        &track.composer
    } else {
        &track.sort_composer
    });
    let genre = strip_leading_article_lower(&track.genre);
    let show = strip_leading_article_lower(if track.sort_show.is_empty() {
        &track.show
    } else {
        &track.sort_show
    });
    let disc = format!("{:020}", track.disc_number);
    let trk = format!("{:020}", track.track_number);
    let season = format!("{:020}", track.season_number);
    let episode = format!("{:020}", track.episode_number);

    let parts = match sort_type {
        3 => vec![title],
        4 => vec![album, album_artist, disc, trk, title],
        5 => vec![artist, album, disc, trk, title],
        7 => vec![genre, artist, album, disc, trk, title],
        0x12 => vec![composer, album, disc, trk, title],
        0x1d => vec![show, season, episode, title],
        0x1e => vec![season, episode, show, title],
        0x1f => vec![episode, season, show, title],
        0x23 | 0x24 => vec![album_artist, album, disc, trk, title],
        _ => vec![title],
    };
    let jump_text = parts.first().cloned().unwrap_or_default();
    (parts, jump_text)
}

fn jump_letter_code(value: &str) -> u16 {
    if value.is_empty() {
        return 0;
    }
    for ch in value.chars() {
        if ch.is_alphanumeric() {
            if ch.is_ascii_digit() {
                return u16::from(b'0');
            }
            if let Some(upper) = ch.to_uppercase().next() {
                let code = upper as u32;
                if code <= 0xffff {
                    return code as u16;
                }
            }
        }
    }
    u16::from(b'0')
}

fn build_playlist_preferences_mhod() -> Vec<u8> {
    let body_len = 624;
    let total_len = 0x18 + body_len;
    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&100u16.to_le_bytes());
    buf[0x18 + 24..0x18 + 24 + PLAYLIST_PREFS_NONZERO_AT_24.len()]
        .copy_from_slice(&PLAYLIST_PREFS_NONZERO_AT_24);
    buf
}

fn build_library_index_mhods(tracks: &[ParsedTrackRecord], sort_type: u32) -> (Vec<u8>, Vec<u8>) {
    let mut keyed: Vec<(usize, Vec<String>, String)> = tracks
        .iter()
        .enumerate()
        .map(|(idx, t)| {
            let (parts, jump) = browse_sort_key(t, sort_type);
            (idx, parts, jump)
        })
        .collect();
    keyed.sort_by(|a, b| a.1.cmp(&b.1).then_with(|| a.0.cmp(&b.0)));

    let entry_count = keyed.len() as u32;
    let idx_total = 0x48 + keyed.len() * 4;
    let mut mhod52 = vec![0u8; idx_total];
    mhod52[0x00..0x04].copy_from_slice(b"mhod");
    mhod52[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    mhod52[0x08..0x0c].copy_from_slice(&(idx_total as u32).to_le_bytes());
    mhod52[0x0c..0x0e].copy_from_slice(&52u16.to_le_bytes());
    mhod52[0x18..0x1c].copy_from_slice(&sort_type.to_le_bytes());
    mhod52[0x1c..0x20].copy_from_slice(&entry_count.to_le_bytes());
    for (pos, (track_idx, _, _)) in keyed.iter().enumerate() {
        let off = 0x48 + pos * 4;
        mhod52[off..off + 4].copy_from_slice(&(*track_idx as u32).to_le_bytes());
    }

    let mut jumps: Vec<(u16, u32, u32)> = Vec::new();
    for (pos, (_, _, jump_text)) in keyed.iter().enumerate() {
        let letter = jump_letter_code(jump_text);
        if let Some(last) = jumps.last_mut() {
            if last.0 == letter {
                last.2 += 1;
                continue;
            }
        }
        jumps.push((letter, pos as u32, 1));
    }

    let jump_total = 0x28 + jumps.len() * 12;
    let mut mhod53 = vec![0u8; jump_total];
    mhod53[0x00..0x04].copy_from_slice(b"mhod");
    mhod53[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    mhod53[0x08..0x0c].copy_from_slice(&(jump_total as u32).to_le_bytes());
    mhod53[0x0c..0x0e].copy_from_slice(&53u16.to_le_bytes());
    mhod53[0x18..0x1c].copy_from_slice(&sort_type.to_le_bytes());
    mhod53[0x1c..0x20].copy_from_slice(&(jumps.len() as u32).to_le_bytes());
    for (pos, (letter, start_idx, count)) in jumps.iter().enumerate() {
        let off = 0x28 + pos * 12;
        mhod53[off..off + 2].copy_from_slice(&letter.to_le_bytes());
        mhod53[off + 4..off + 8].copy_from_slice(&start_idx.to_le_bytes());
        mhod53[off + 8..off + 12].copy_from_slice(&count.to_le_bytes());
    }

    (mhod52, mhod53)
}

fn build_position_mhod100(position: u32) -> Vec<u8> {
    let mut buf = vec![0u8; 0x2c];
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&0x2cu32.to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&100u16.to_le_bytes());
    buf[0x18..0x1c].copy_from_slice(&position.to_le_bytes());
    buf
}

fn build_mhip_chunk(
    track_id: u32,
    db_track_id: u64,
    group_id: u32,
    mhip_persistent_id: u64,
    position: u32,
) -> Vec<u8> {
    let pos_mhod = build_position_mhod100(position);
    let total_len = 0x4c + pos_mhod.len();
    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhip");
    buf[0x04..0x08].copy_from_slice(&0x4cu32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x10].copy_from_slice(&1u32.to_le_bytes());
    buf[0x14..0x18].copy_from_slice(&group_id.to_le_bytes());
    buf[0x18..0x1c].copy_from_slice(&track_id.to_le_bytes());
    buf[0x2c..0x34].copy_from_slice(&db_track_id.to_le_bytes());
    buf[0x3c..0x44].copy_from_slice(&mhip_persistent_id.to_le_bytes());
    buf[0x4c..].copy_from_slice(&pos_mhod);
    buf
}

fn build_master_playlist_chunk(
    title: &str,
    playlist_id: u64,
    db_id_2: u64,
    tracks: &[ParsedTrackRecord],
) -> Vec<u8> {
    let mut mhods = vec![
        encode_itunes_string_mhod(1, title),
        build_playlist_preferences_mhod(),
    ];
    for sort_type in BROWSE_INDEX_KINDS {
        let (idx_mhod, jump_mhod) = build_library_index_mhods(tracks, sort_type);
        mhods.push(idx_mhod);
        mhods.push(jump_mhod);
    }

    let mut mhips = Vec::with_capacity(tracks.len());
    for (idx, track) in tracks.iter().enumerate() {
        let group_id = (idx as u32).saturating_add(1);
        let mhip_pid = playlist_id.wrapping_add((idx as u64).saturating_add(1) << 16);
        mhips.push(build_mhip_chunk(
            track.track_id,
            track.db_track_id,
            group_id,
            mhip_pid,
            idx as u32,
        ));
    }

    let body_len: usize = mhods.iter().map(|v| v.len()).sum::<usize>()
        + mhips.iter().map(|v| v.len()).sum::<usize>();
    let total_len = 0xb8 + body_len;

    let mut buf = vec![0u8; 0xb8];
    buf[0x00..0x04].copy_from_slice(b"mhyp");
    buf[0x04..0x08].copy_from_slice(&0xb8u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x10].copy_from_slice(&(mhods.len() as u32).to_le_bytes());
    buf[0x10..0x14].copy_from_slice(&(mhips.len() as u32).to_le_bytes());
    buf[0x14] = 1; // master_flag = 1
    buf[0x1c..0x24].copy_from_slice(&playlist_id.to_le_bytes());
    buf[0x28..0x2a].copy_from_slice(&1u16.to_le_bytes());
    buf[0x2c..0x30].copy_from_slice(&5u32.to_le_bytes());
    buf[0x3c..0x44].copy_from_slice(&db_id_2.to_le_bytes());
    buf[0x44..0x4c].copy_from_slice(&playlist_id.to_le_bytes());

    let mut out = Vec::with_capacity(total_len);
    out.extend_from_slice(&buf);
    for m in mhods {
        out.extend_from_slice(&m);
    }
    for m in mhips {
        out.extend_from_slice(&m);
    }
    out
}

fn serialize_preserved_playlist(
    pl: &PreservedPlaylist,
    surviving_ids: &HashSet<u32>,
) -> Vec<u8> {
    let kept_mhips: Vec<&[u8]> = pl
        .mhips
        .iter()
        .filter(|(tid, _)| surviving_ids.contains(tid))
        .map(|(_, bytes)| bytes.as_slice())
        .collect();
    let body_len: usize = pl.mhods_raw.iter().map(|v| v.len()).sum::<usize>()
        + kept_mhips.iter().map(|v| v.len()).sum::<usize>();
    let hdr_len = pl.raw_header.len();
    let total_len = hdr_len + body_len;

    let mut hdr = pl.raw_header.clone();
    hdr[0x04..0x08].copy_from_slice(&(hdr_len as u32).to_le_bytes());
    hdr[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    hdr[0x0c..0x10].copy_from_slice(&(pl.mhods_raw.len() as u32).to_le_bytes());
    hdr[0x10..0x14].copy_from_slice(&(kept_mhips.len() as u32).to_le_bytes());

    let mut out = Vec::with_capacity(total_len);
    out.extend_from_slice(&hdr);
    for m in &pl.mhods_raw {
        out.extend_from_slice(m);
    }
    for m in kept_mhips {
        out.extend_from_slice(m);
    }
    out
}

fn build_list_chunk(marker: &[u8; 4], items: &[&[u8]]) -> Vec<u8> {
    let mut hdr = vec![0u8; 0x5c];
    hdr[0x00..0x04].copy_from_slice(marker);
    hdr[0x04..0x08].copy_from_slice(&0x5cu32.to_le_bytes());
    hdr[0x08..0x0c].copy_from_slice(&(items.len() as u32).to_le_bytes());
    let total = 0x5c + items.iter().map(|v| v.len()).sum::<usize>();
    let mut out = Vec::with_capacity(total);
    out.extend_from_slice(&hdr);
    for item in items {
        out.extend_from_slice(item);
    }
    out
}

fn build_mhsd_chunk(dataset_type: u32, child: &[u8]) -> Vec<u8> {
    let total = 0x60 + child.len();
    let mut hdr = vec![0u8; 0x60];
    hdr[0x00..0x04].copy_from_slice(b"mhsd");
    hdr[0x04..0x08].copy_from_slice(&0x60u32.to_le_bytes());
    hdr[0x08..0x0c].copy_from_slice(&(total as u32).to_le_bytes());
    hdr[0x0c..0x10].copy_from_slice(&dataset_type.to_le_bytes());
    let mut out = Vec::with_capacity(total);
    out.extend_from_slice(&hdr);
    out.extend_from_slice(child);
    out
}

impl ItunesDatabaseState {
    pub fn allocate_track_ids(&mut self) -> (u32, u64) {
        let track_id = self.next_track_id;
        self.next_track_id = self.next_track_id.saturating_add(1);
        let db_track_id = self.next_persistent_id;
        self.next_persistent_id = self.next_persistent_id.saturating_add(1);
        (track_id, db_track_id)
    }

    pub fn add_track(
        &mut self,
        track_id: u32,
        db_track_id: u64,
        meta: &ExtractedTrackMeta,
        ipod_colon_location: &str,
        artwork: Option<(u32, u32)>,
    ) {
        let mut mhods = vec![
            encode_itunes_string_mhod(1, &meta.title),
            encode_itunes_string_mhod(2, ipod_colon_location),
            encode_itunes_string_mhod(3, &meta.album),
            encode_itunes_string_mhod(4, &meta.artist),
            encode_itunes_string_mhod(5, &meta.genre),
            encode_itunes_string_mhod(6, &meta.filetype_label),
        ];
        if !meta.comment.is_empty() {
            mhods.push(encode_itunes_string_mhod(8, &meta.comment));
        }
        if !meta.composer.is_empty() {
            mhods.push(encode_itunes_string_mhod(12, &meta.composer));
        }
        if !meta.album_artist.is_empty() {
            mhods.push(encode_itunes_string_mhod(22, &meta.album_artist));
        }
        if !meta.sort_artist.is_empty() {
            mhods.push(encode_itunes_string_mhod(23, &meta.sort_artist));
        }
        if !meta.sort_title.is_empty() {
            mhods.push(encode_itunes_string_mhod(27, &meta.sort_title));
        }
        if !meta.sort_album.is_empty() {
            mhods.push(encode_itunes_string_mhod(28, &meta.sort_album));
        }
        if !meta.sort_album_artist.is_empty() {
            mhods.push(encode_itunes_string_mhod(29, &meta.sort_album_artist));
        }
        if !meta.sort_composer.is_empty() {
            mhods.push(encode_itunes_string_mhod(30, &meta.sort_composer));
        }

        let body_len: usize = mhods.iter().map(|v| v.len()).sum();
        let total_len = 0x270 + body_len;
        let mut hdr = vec![0u8; 0x270];

        let mac_now = current_mac_timestamp();
        let file_size_u32 = u32::try_from(meta.file_size).unwrap_or(u32::MAX);
        // RetailOS reads float sample rate at +0x88 (e.g. 96000.0) and falls back
        // to 16.16 at +0x3c only when +0x88 is 0; write 0 to +0x3c above 65535 Hz.
        let sr_fixed16 = if meta.sample_rate_hz <= 65_535 {
            meta.sample_rate_hz << 16
        } else {
            0
        };
        let sr_float = meta.sample_rate_hz.max(8_000) as f32;

        hdr[0x00..0x04].copy_from_slice(b"mhit");
        hdr[0x04..0x08].copy_from_slice(&0x270u32.to_le_bytes());
        hdr[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
        hdr[0x0c..0x10].copy_from_slice(&(mhods.len() as u32).to_le_bytes());
        hdr[0x10..0x14].copy_from_slice(&track_id.to_le_bytes());
        hdr[0x14..0x18].copy_from_slice(&1u32.to_le_bytes()); // record_class
        hdr[0x18..0x1c].copy_from_slice(&meta.filetype_code.to_le_bytes());
        hdr[0x1d] = meta.mp3_flag;
        hdr[0x20..0x24].copy_from_slice(&mac_now.to_le_bytes());
        hdr[0x24..0x28].copy_from_slice(&file_size_u32.to_le_bytes());
        hdr[0x28..0x2c].copy_from_slice(&meta.duration_ms.to_le_bytes());
        hdr[0x2c..0x30].copy_from_slice(&meta.track_number.to_le_bytes());
        hdr[0x30..0x34].copy_from_slice(&meta.total_tracks.to_le_bytes());
        hdr[0x34..0x38].copy_from_slice(&meta.year.to_le_bytes());
        hdr[0x38..0x3c].copy_from_slice(&meta.bitrate_kbps.to_le_bytes());
        hdr[0x3c..0x40].copy_from_slice(&sr_fixed16.to_le_bytes());
        hdr[0x5c..0x60].copy_from_slice(&meta.disc_number.to_le_bytes());
        hdr[0x60..0x64].copy_from_slice(&meta.total_discs.to_le_bytes());
        hdr[0x68..0x6c].copy_from_slice(&mac_now.to_le_bytes());
        hdr[0x70..0x78].copy_from_slice(&db_track_id.to_le_bytes());
        hdr[0x7e..0x80].copy_from_slice(&0xffffu16.to_le_bytes());
        hdr[0x88..0x8c].copy_from_slice(&sr_float.to_le_bytes());
        hdr[0x90..0x92].copy_from_slice(&meta.mpeg_audio_type.to_le_bytes());
        hdr[0xa8..0xb0].copy_from_slice(&db_track_id.to_le_bytes());
        hdr[0xb2] = 2; // not_played_flag
        hdr[0xd0..0xd4].copy_from_slice(&1u32.to_le_bytes()); // media_type = Audio
        hdr[0x124..0x12c].copy_from_slice(&self.db_id_2.to_le_bytes());
        hdr[0x12c..0x130].copy_from_slice(&file_size_u32.to_le_bytes());
        hdr[0x168..0x16c].copy_from_slice(&1u32.to_le_bytes());
        hdr[0x197] = 1;
        hdr[0x1ec..0x1f0].copy_from_slice(&1u32.to_le_bytes());
        hdr[0x20c..0x210].copy_from_slice(&2u32.to_le_bytes());

        if let Some((mhii_image_id, source_bytes)) = artwork {
            hdr[0x7c..0x7e].copy_from_slice(&1u16.to_le_bytes());
            hdr[0x80..0x84].copy_from_slice(&source_bytes.to_le_bytes());
            hdr[0xa4] = 1; // has_artwork
            hdr[0x160..0x164].copy_from_slice(&mhii_image_id.to_le_bytes());
        }

        let mut raw_chunk = Vec::with_capacity(total_len);
        raw_chunk.extend_from_slice(&hdr);
        for m in mhods {
            raw_chunk.extend_from_slice(&m);
        }

        self.tracks.push(ParsedTrackRecord {
            track_id,
            db_track_id,
            raw_chunk,
            title: meta.title.clone(),
            sort_title: meta.sort_title.clone(),
            artist: meta.artist.clone(),
            sort_artist: meta.sort_artist.clone(),
            album: meta.album.clone(),
            sort_album: meta.sort_album.clone(),
            album_artist: meta.album_artist.clone(),
            sort_album_artist: meta.sort_album_artist.clone(),
            genre: meta.genre.clone(),
            composer: meta.composer.clone(),
            sort_composer: meta.sort_composer.clone(),
            show: String::new(),
            sort_show: String::new(),
            filetype: meta.filetype_label.clone(),
            location: ipod_colon_location.to_string(),
            track_number: meta.track_number,
            disc_number: meta.disc_number,
            season_number: 0,
            episode_number: 0,
            bitrate_kbps: meta.bitrate_kbps,
            sample_rate_hz: meta.sample_rate_hz,
            duration_ms: meta.duration_ms,
            file_size: meta.file_size,
            has_artwork: artwork.is_some(),
            is_flac: meta.ext == "flac",
        });
    }

    pub fn remove_tracks(&mut self, remove_ids: &HashSet<u32>) -> (Vec<String>, HashSet<u64>) {
        if remove_ids.is_empty() {
            return (Vec::new(), HashSet::new());
        }
        let mut removed_locations = Vec::new();
        let mut removed_db_ids = HashSet::new();
        self.tracks.retain(|t| {
            if remove_ids.contains(&t.track_id) {
                removed_locations.push(t.location.clone());
                removed_db_ids.insert(t.db_track_id);
                false
            } else {
                true
            }
        });
        (removed_locations, removed_db_ids)
    }

    pub fn contains_duplicate(&self, meta: &ExtractedTrackMeta) -> bool {
        self.tracks.iter().any(|t| {
            t.file_size == meta.file_size
                && t.title.eq_ignore_ascii_case(&meta.title)
                && t.artist.eq_ignore_ascii_case(&meta.artist)
                && t.album.eq_ignore_ascii_case(&meta.album)
        })
    }

    pub fn serialize_and_sign(&self, mode: SigningMode) -> Result<Vec<u8>, MusicSyncError> {
        let surviving_ids: HashSet<u32> = self.tracks.iter().map(|t| t.track_id).collect();

        // Build Dataset 4 (mhla) grouped by (album, effective_album_artist) so tracks
        // with featured artists stay unified under one album_id in RetailOS.
        let mut album_ids: BTreeMap<(String, String), (u32, String, String)> = BTreeMap::new();
        let mut next_album_id: u32 = 1;
        let mut mhia_chunks: Vec<Vec<u8>> = Vec::new();
        let mut patched_tracks: Vec<Vec<u8>> = Vec::with_capacity(self.tracks.len());

        for track in &self.tracks {
            let eff_aa = if !track.album_artist.is_empty() {
                track.album_artist.as_str()
            } else {
                track.artist.as_str()
            };
            let key = (
                track.album.to_lowercase(),
                eff_aa.to_lowercase(),
            );
            let album_id = if let Some((existing_id, _, _)) = album_ids.get(&key) {
                *existing_id
            } else {
                let id = next_album_id;
                next_album_id = next_album_id.saturating_add(1);
                album_ids.insert(key, (id, track.album.clone(), eff_aa.to_string()));

                let mut mhods = Vec::new();
                if !track.album.is_empty() {
                    mhods.push(encode_itunes_string_mhod(200, &track.album));
                }
                if !eff_aa.is_empty() {
                    mhods.push(encode_itunes_string_mhod(201, eff_aa));
                }
                let body_len: usize = mhods.iter().map(|m| m.len()).sum();
                let total_len = 88 + body_len;
                let mut mhia = vec![0u8; 88];
                let sql_id = self.db_id ^ 0x414c_4255_0000_0000u64 ^ u64::from(id);
                mhia[0..4].copy_from_slice(b"mhia");
                mhia[4..8].copy_from_slice(&88u32.to_le_bytes());
                mhia[8..12].copy_from_slice(&(total_len as u32).to_le_bytes());
                mhia[12..16].copy_from_slice(&(mhods.len() as u32).to_le_bytes());
                mhia[16..20].copy_from_slice(&id.to_le_bytes());
                mhia[20..28].copy_from_slice(&sql_id.to_le_bytes());
                mhia[28..32].copy_from_slice(&2u32.to_le_bytes());
                for m in mhods {
                    mhia.extend_from_slice(&m);
                }
                mhia_chunks.push(mhia);
                id
            };

            let mut chunk = track.raw_chunk.clone();
            if chunk.len() >= 0x124 && read_u32(&chunk, 4) >= 0x124 {
                chunk[0x120..0x124].copy_from_slice(&album_id.to_le_bytes());
            }
            patched_tracks.push(chunk);
        }

        let track_slices: Vec<&[u8]> = patched_tracks.iter().map(|t| t.as_slice()).collect();
        let mhlt = build_list_chunk(b"mhlt", &track_slices);
        let dataset1 = build_mhsd_chunk(1, &mhlt);

        let master_chunk = build_master_playlist_chunk(
            &self.master_title,
            self.master_playlist_id,
            self.db_id_2,
            &self.tracks,
        );

        let mut d2_playlists: Vec<Vec<u8>> = Vec::with_capacity(1 + self.user_playlists.len());
        d2_playlists.push(master_chunk.clone());
        for pl in &self.user_playlists {
            d2_playlists.push(serialize_preserved_playlist(pl, &surviving_ids));
        }
        let mhlp2 = build_list_chunk(
            b"mhlp",
            &d2_playlists.iter().map(|v| v.as_slice()).collect::<Vec<_>>(),
        );
        let dataset2 = build_mhsd_chunk(2, &mhlp2);

        let mut d3_playlists: Vec<Vec<u8>> = Vec::with_capacity(1 + self.podcast_playlists.len());
        d3_playlists.push(master_chunk);
        for pl in &self.podcast_playlists {
            d3_playlists.push(serialize_preserved_playlist(pl, &surviving_ids));
        }
        let mhlp3 = build_list_chunk(
            b"mhlp",
            &d3_playlists.iter().map(|v| v.as_slice()).collect::<Vec<_>>(),
        );
        let dataset3 = build_mhsd_chunk(3, &mhlp3);

        let mhia_slices: Vec<&[u8]> = mhia_chunks.iter().map(|c| c.as_slice()).collect();
        let mhla = build_list_chunk(b"mhla", &mhia_slices);
        let dataset4 = build_mhsd_chunk(4, &mhla);

        // Dataset 2 MUST precede Dataset 3 for RetailOS 2.0.5.
        let total_len =
            self.mhbd_header.len() + dataset1.len() + dataset2.len() + dataset3.len() + dataset4.len();
        let mut out = Vec::with_capacity(total_len);
        out.extend_from_slice(&self.mhbd_header);
        out[0x04..0x08].copy_from_slice(&(self.mhbd_header.len() as u32).to_le_bytes());
        out[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
        out[0x14..0x18].copy_from_slice(&4u32.to_le_bytes());
        out[0x18..0x20].copy_from_slice(&self.db_id.to_le_bytes());
        out[0x24..0x2c].copy_from_slice(&self.db_id_2.to_le_bytes());

        out.extend_from_slice(&dataset1);
        out.extend_from_slice(&dataset2);
        out.extend_from_slice(&dataset3);
        out.extend_from_slice(&dataset4);

        sign_itunesdb_hash58(&mut out, mode)?;
        Ok(out)
    }

    pub fn write_atomic(&self, ipod_root: &Path, mode: SigningMode) -> Result<(), MusicSyncError> {
        let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
        let itunes_dir = resolve_ci_dir(&ipod_control, "iTunes");
        fs::create_dir_all(&itunes_dir)?;

        let db_path = find_ci_file(&itunes_dir, "iTunesDB").unwrap_or_else(|| itunes_dir.join("iTunesDB"));
        if db_path.is_file() {
            let bak_path = itunes_dir.join("iTunesDB.bak");
            fs::copy(&db_path, &bak_path)?;
        }

        let bytes = self.serialize_and_sign(mode)?;
        let tmp_path = itunes_dir.join(".iTunesDB.tmp");
        {
            let mut f = fs::File::create(&tmp_path)?;
            f.write_all(&bytes)?;
            f.sync_all()?;
        }
        fs::rename(&tmp_path, &db_path)?;
        Ok(())
    }
}

pub fn grouped_playlist_check(tracks: &[ParsedTrackRecord]) -> BTreeMap<String, usize> {
    let mut map = BTreeMap::new();
    for t in tracks {
        *map.entry(t.album.clone()).or_insert(0) += 1;
    }
    map
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::music_sync::hash58::parse_firewire_guid;
    use tempfile::tempdir;

    fn sample_meta(title: &str, artist: &str, album: &str, sr: u32) -> ExtractedTrackMeta {
        ExtractedTrackMeta {
            title: title.to_string(),
            sort_title: String::new(),
            artist: artist.to_string(),
            sort_artist: String::new(),
            album: album.to_string(),
            sort_album: String::new(),
            album_artist: artist.to_string(),
            sort_album_artist: String::new(),
            genre: "Rock".to_string(),
            composer: String::new(),
            sort_composer: String::new(),
            comment: String::new(),
            track_number: 1,
            total_tracks: 1,
            disc_number: 1,
            total_discs: 1,
            year: 2026,
            duration_ms: 12_000,
            bitrate_kbps: 1411,
            sample_rate_hz: sr,
            file_size: 2048,
            ext: "flac".to_string(),
            filetype_code: u32::from_be_bytes(*b"FLAC"),
            filetype_label: "FLAC audio file".to_string(),
            mp3_flag: 0,
            mpeg_audio_type: 0,
            cover_art: None,
        }
    }

    #[test]
    fn serializes_sorted_mhod52_dataset2_before_3_and_clamps_96k_sample_rate() {
        let dir = tempdir().unwrap();
        let mut db = ItunesDatabaseState::default();
        let (id1, db1) = db.allocate_track_ids();
        db.add_track(
            id1,
            db1,
            &sample_meta("The Zebra Song", "Alpha", "Album B", 96_000),
            ":iPod_Control:Music:F00:RM00000001.flac",
            None,
        );
        let (id2, db2) = db.allocate_track_ids();
        db.add_track(
            id2,
            db2,
            &sample_meta("Apple Song", "Beta", "Album A", 44_100),
            ":iPod_Control:Music:F01:RM00000002.flac",
            None,
        );

        let guid = parse_firewire_guid("000A270012345678").unwrap();
        db.write_atomic(dir.path(), SigningMode::FirewireGuid(guid))
            .unwrap();

        let reloaded = load_or_init_itunesdb(dir.path()).unwrap();
        assert_eq!(reloaded.tracks.len(), 2);
        // 96 kHz is preserved via float +0x88 while 16.16 +0x3c stays 0 above 65535 Hz.
        assert_eq!(reloaded.tracks[0].sample_rate_hz, 96_000);
        assert_eq!(reloaded.tracks[1].sample_rate_hz, 44_100);

        // Verify Dataset 2 precedes Dataset 3 and Dataset 4 (mhla) is present.
        let raw = fs::read(dir.path().join("iPod_Control/iTunes/iTunesDB")).unwrap();
        let mut kinds = Vec::new();
        let mut off = read_u32(&raw, 4) as usize;
        for _ in 0..read_u32(&raw, 0x14) {
            kinds.push(read_u32(&raw, off + 0x0c));
            off += read_u32(&raw, off + 8) as usize;
        }
        assert_eq!(kinds, vec![1, 2, 3, 4]);
    }

    #[test]
    fn featured_artist_keeps_single_album_id_and_disc_track_order() {
        let mut db = ItunesDatabaseState::default();
        let mut t1 = sample_meta("Intro", "Tink", "Shared Album", 44_100);
        t1.track_number = 1;
        let mut t2 = sample_meta("Second", "Tink", "Shared Album", 44_100);
        t2.track_number = 2;
        let mut t3 = sample_meta("GANG", "Tink & G Herbo", "Shared Album", 44_100);
        t3.album_artist = "Tink".to_string();
        t3.sort_artist = "Tink & G Herbo".to_string();
        t3.sort_album_artist = "Tink".to_string();
        t3.track_number = 3;
        let mut t4 = sample_meta("Outro", "Tink", "Shared Album", 44_100);
        t4.track_number = 4;

        for (i, meta) in [t1, t2, t3, t4].iter().enumerate() {
            let (id, dbid) = db.allocate_track_ids();
            db.add_track(
                id,
                dbid,
                meta,
                &format!(":iPod_Control:Music:F00:RM0000000{}.flac", i + 1),
                None,
            );
        }

        // Album browse index (sort type 4) must keep track 3 between tracks 2 and 4.
        let (idx_mhod, _) = build_library_index_mhods(&db.tracks, 4);
        let count = read_u32(&idx_mhod, 0x1c) as usize;
        assert_eq!(count, 4);
        let order: Vec<u32> = (0..count)
            .map(|k| read_u32(&idx_mhod, 0x48 + k * 4))
            .collect();
        assert_eq!(order, vec![0, 1, 2, 3]);

        // Serialized DB must assign all 4 tracks the same album_id and emit 1 mhia album.
        let guid = parse_firewire_guid("000A270012345678").unwrap();
        let raw = db
            .serialize_and_sign(SigningMode::FirewireGuid(guid))
            .unwrap();
        let mut off = read_u32(&raw, 4) as usize;
        let mut mhia_count = 0u32;
        let mut track_album_ids = Vec::new();
        for _ in 0..read_u32(&raw, 0x14) {
            let mhsd_hdr = read_u32(&raw, off + 4) as usize;
            let mhsd_len = read_u32(&raw, off + 8) as usize;
            let kind = read_u32(&raw, off + 0x0c);
            let child = &raw[off + mhsd_hdr..off + mhsd_len];
            if kind == 1 {
                let mut pos = read_u32(child, 4) as usize;
                let n = read_u32(child, 8);
                for _ in 0..n {
                    let tl = read_u32(child, pos + 8) as usize;
                    track_album_ids.push(read_u32(child, pos + 0x120));
                    pos += tl;
                }
            } else if kind == 4 {
                assert_eq!(&child[0..4], b"mhla");
                mhia_count = read_u32(child, 8);
            }
            off += mhsd_len;
        }
        assert_eq!(mhia_count, 1);
        assert_eq!(track_album_ids, vec![1, 1, 1, 1]);
    }
}
