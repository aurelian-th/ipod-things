use crate::ipod_drive::{resolve_ci_dir, sha256_hex};
use crate::music_sync::MusicSyncError;
use image::imageops::FilterType;
use image::{GenericImageView, RgbImage};
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fs::{self, OpenOptions};
use std::io::{Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

const MAX_ITHMB_SHARD_BYTES: u64 = 256 * 1024 * 1024;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ClassicCoverFormat {
    pub format_id: u32,
    pub width: u16,
    pub height: u16,
    pub row_bytes: usize,
    pub image_size: u32,
}

pub const CLASSIC_COVER_FORMATS: [ClassicCoverFormat; 4] = [
    ClassicCoverFormat {
        format_id: 1055,
        width: 128,
        height: 128,
        row_bytes: 256,
        image_size: 32_768,
    },
    ClassicCoverFormat {
        format_id: 1060,
        width: 320,
        height: 320,
        row_bytes: 640,
        image_size: 204_800,
    },
    ClassicCoverFormat {
        format_id: 1061,
        width: 55,
        height: 55,
        row_bytes: 112,
        image_size: 6_160,
    },
    ClassicCoverFormat {
        format_id: 1068,
        width: 128,
        height: 128,
        row_bytes: 256,
        image_size: 32_768,
    },
];

#[derive(Clone, Debug)]
struct EncodedThumbnail {
    format: ClassicCoverFormat,
    pixels_rgb565_le: Vec<u8>,
}

#[derive(Clone, Debug)]
struct WrittenThumbSlot {
    format: ClassicCoverFormat,
    ithmb_filename: String,
    ithmb_offset: u32,
}

#[derive(Clone, Debug)]
struct ArtworkImageItem {
    image_id: u32,
    db_track_id_ref: u64,
    raw_chunk: Vec<u8>,
    extents: Vec<(String, u32)>,
}

#[derive(Clone, Debug)]
struct ArtworkFileEntry {
    format_id: u32,
    image_size: u32,
    raw_chunk: Option<Vec<u8>>,
}

#[derive(Clone, Debug)]
pub struct ArtworkDatabaseState {
    mhfd_header: Vec<u8>,
    next_mhii_id: u32,
    max_order_key: u32,
    items: Vec<ArtworkImageItem>,
    album_dataset_raw: Option<Vec<u8>>,
    file_entries: Vec<ArtworkFileEntry>,
    batch_slot_cache: HashMap<String, Vec<WrittenThumbSlot>>,
    max_used_extent_by_file: HashMap<String, u64>,
}

impl Default for ArtworkDatabaseState {
    fn default() -> Self {
        let mut mhfd_header = vec![0u8; 0x84];
        mhfd_header[0x00..0x04].copy_from_slice(b"mhfd");
        mhfd_header[0x04..0x08].copy_from_slice(&0x84u32.to_le_bytes());
        mhfd_header[0x10..0x14].copy_from_slice(&1u32.to_le_bytes());
        mhfd_header[0x1c..0x20].copy_from_slice(&100u32.to_le_bytes());
        mhfd_header[0x30..0x34].copy_from_slice(&2u32.to_le_bytes());
        Self {
            mhfd_header,
            next_mhii_id: 100,
            max_order_key: 0,
            items: Vec::new(),
            album_dataset_raw: None,
            file_entries: default_file_entries(),
            batch_slot_cache: HashMap::new(),
            max_used_extent_by_file: HashMap::new(),
        }
    }
}

fn default_file_entries() -> Vec<ArtworkFileEntry> {
    CLASSIC_COVER_FORMATS
        .iter()
        .map(|f| ArtworkFileEntry {
            format_id: f.format_id,
            image_size: f.image_size,
            raw_chunk: None,
        })
        .collect()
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

fn decode_artwork_filename(raw_mhod: &[u8]) -> Option<String> {
    if raw_mhod.len() < 0x24 || &raw_mhod[0..4] != b"mhod" {
        return None;
    }
    let hdr_len = read_u32(raw_mhod, 4) as usize;
    let total_len = read_u32(raw_mhod, 8) as usize;
    if hdr_len < 0x18 || total_len > raw_mhod.len() || raw_mhod.len() < hdr_len + 0x0c {
        return None;
    }
    let prefix = &raw_mhod[hdr_len..hdr_len + 0x0c];
    let byte_len = read_u32(prefix, 0) as usize;
    let encoding = prefix[4];
    let str_start = hdr_len + 0x0c;
    let str_end = str_start.checked_add(byte_len)?;
    if str_end > total_len {
        return None;
    }
    let raw_bytes = &raw_mhod[str_start..str_end];
    // ArtworkDB string MHOD uses encoding=2 for UTF-16LE, else UTF-8.
    let decoded = if encoding == 2 {
        if raw_bytes.len() % 2 != 0 {
            return None;
        }
        let units: Vec<u16> = raw_bytes
            .chunks_exact(2)
            .map(|c| u16::from_le_bytes([c[0], c[1]]))
            .collect();
        String::from_utf16_lossy(&units)
    } else {
        String::from_utf8_lossy(raw_bytes).into_owned()
    };
    let clean = decoded
        .trim_end_matches('\0')
        .trim_start_matches(':')
        .replace(':', "/");
    let fname = clean.rsplit('/').next()?.to_string();
    if fname.is_empty() {
        None
    } else {
        Some(fname)
    }
}

fn parse_mhii_chunk(raw_chunk: &[u8]) -> Option<ArtworkImageItem> {
    if raw_chunk.len() < 0x34 || &raw_chunk[0..4] != b"mhii" {
        return None;
    }
    let hdr_len = read_u32(raw_chunk, 4) as usize;
    let total_len = read_u32(raw_chunk, 8) as usize;
    if hdr_len < 0x34 || total_len > raw_chunk.len() {
        return None;
    }
    let child_count = read_u32(raw_chunk, 0x0c) as usize;
    let image_id = read_u32(raw_chunk, 0x10);
    let db_track_id_ref = read_u64(raw_chunk, 0x14);

    let mut extents = Vec::new();
    let mut pos = hdr_len;
    for _ in 0..child_count {
        if pos + 0x18 > total_len {
            break;
        }
        if &raw_chunk[pos..pos + 4] != b"mhod" {
            break;
        }
        let mhod_len = read_u32(raw_chunk, pos + 8) as usize;
        if mhod_len < 0x18 || pos + mhod_len > total_len {
            break;
        }
        let mhod_type = read_u16(raw_chunk, pos + 0x0c);
        let mhod_hdr = read_u32(raw_chunk, pos + 4) as usize;
        if (mhod_type == 2 || mhod_type == 5) && mhod_hdr + 0x2c <= mhod_len {
            let child_off = pos + mhod_hdr;
            if &raw_chunk[child_off..child_off + 4] == b"mhni" {
                let mhni_hdr = read_u32(raw_chunk, child_off + 4) as usize;
                let mhni_total = read_u32(raw_chunk, child_off + 8) as usize;
                if mhni_hdr >= 0x2c && child_off + mhni_total <= pos + mhod_len {
                    let ithmb_offset = read_u32(raw_chunk, child_off + 0x14);
                    let image_size = read_u32(raw_chunk, child_off + 0x18);
                    let image_size_2 = read_u32(raw_chunk, child_off + 0x28);
                    let span = image_size.max(image_size_2);
                    let name_off = child_off + mhni_hdr;
                    if name_off + 0x18 <= child_off + mhni_total {
                        if let Some(fname) = decode_artwork_filename(&raw_chunk[name_off..child_off + mhni_total]) {
                            extents.push((fname, ithmb_offset.saturating_add(span)));
                        }
                    }
                }
            }
        }
        pos += mhod_len;
    }

    Some(ArtworkImageItem {
        image_id,
        db_track_id_ref,
        raw_chunk: raw_chunk[..total_len].to_vec(),
        extents,
    })
}

pub fn load_or_init_artworkdb(ipod_root: &Path) -> Result<ArtworkDatabaseState, MusicSyncError> {
    let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
    let art_dir = resolve_ci_dir(&ipod_control, "Artwork");
    let Some(db_path) = art_dir
        .is_dir()
        .then(|| find_ci_file(&art_dir, "ArtworkDB"))
        .flatten()
    else {
        return Ok(ArtworkDatabaseState::default());
    };

    let data = fs::read(&db_path)?;
    if data.len() < 0x44 || &data[0..4] != b"mhfd" {
        return Err(MusicSyncError::InvalidDatabase(
            "Existing ArtworkDB does not begin with an mhfd header".to_string(),
        ));
    }

    let mhfd_hdr_len = (read_u32(&data, 4) as usize).max(0x84).min(data.len());
    let mut state = ArtworkDatabaseState {
        mhfd_header: data[..mhfd_hdr_len].to_vec(),
        next_mhii_id: read_u32(&data, 0x1c).max(100),
        max_order_key: 0,
        items: Vec::new(),
        album_dataset_raw: None,
        file_entries: Vec::new(),
        batch_slot_cache: HashMap::new(),
        max_used_extent_by_file: HashMap::new(),
    };
    if state.mhfd_header.len() < 0x84 {
        state.mhfd_header.resize(0x84, 0);
        state.mhfd_header[0x04..0x08].copy_from_slice(&0x84u32.to_le_bytes());
    }

    let dataset_count = read_u32(&data, 0x14) as usize;
    let mut pos = read_u32(&data, 4) as usize;
    for _ in 0..dataset_count {
        if pos + 0x10 > data.len() || &data[pos..pos + 4] != b"mhsd" {
            break;
        }
        let mhsd_hdr_len = read_u32(&data, pos + 4) as usize;
        let mhsd_total = read_u32(&data, pos + 8) as usize;
        if mhsd_hdr_len < 0x10 || pos + mhsd_total > data.len() {
            break;
        }
        let dataset_type = read_u16(&data, pos + 0x0c);
        let child_off = pos + mhsd_hdr_len;
        let dataset_end = pos + mhsd_total;

        match dataset_type {
            1 if child_off + 0x0c <= dataset_end && &data[child_off..child_off + 4] == b"mhli" => {
                let list_hdr = read_u32(&data, child_off + 4) as usize;
                let item_count = read_u32(&data, child_off + 8) as usize;
                let mut item_pos = child_off + list_hdr;
                for _ in 0..item_count {
                    if item_pos + 0x0c > dataset_end || &data[item_pos..item_pos + 4] != b"mhii" {
                        break;
                    }
                    let item_len = read_u32(&data, item_pos + 8) as usize;
                    if item_len < 0x34 || item_pos + item_len > dataset_end {
                        break;
                    }
                    let order_key = read_u32(&data, item_pos + 0x24);
                    state.max_order_key = state.max_order_key.max(order_key);
                    if let Some(parsed) = parse_mhii_chunk(&data[item_pos..item_pos + item_len]) {
                        state.next_mhii_id = state.next_mhii_id.max(parsed.image_id.saturating_add(1));
                        for (fname, end_off) in &parsed.extents {
                            let entry = state
                                .max_used_extent_by_file
                                .entry(fname.to_ascii_lowercase())
                                .or_insert(0);
                            *entry = (*entry).max(u64::from(*end_off));
                        }
                        state.items.push(parsed);
                    }
                    item_pos += item_len;
                }
            }
            2 => {
                state.album_dataset_raw = Some(data[child_off..dataset_end].to_vec());
            }
            3 if child_off + 0x0c <= dataset_end && &data[child_off..child_off + 4] == b"mhlf" => {
                let list_hdr = read_u32(&data, child_off + 4) as usize;
                let file_count = read_u32(&data, child_off + 8) as usize;
                let mut fpos = child_off + list_hdr;
                for _ in 0..file_count {
                    if fpos + 0x18 > dataset_end || &data[fpos..fpos + 4] != b"mhif" {
                        break;
                    }
                    let flen = read_u32(&data, fpos + 8) as usize;
                    if flen < 0x18 || fpos + flen > dataset_end {
                        break;
                    }
                    let format_id = read_u32(&data, fpos + 0x10);
                    let image_size = read_u32(&data, fpos + 0x14);
                    state.file_entries.push(ArtworkFileEntry {
                        format_id,
                        image_size,
                        raw_chunk: Some(data[fpos..fpos + flen].to_vec()),
                    });
                    fpos += flen;
                }
            }
            _ => {}
        }

        pos = dataset_end;
    }

    ensure_classic_file_entries(&mut state.file_entries);
    Ok(state)
}

fn ensure_classic_file_entries(entries: &mut Vec<ArtworkFileEntry>) {
    let existing: HashSet<u32> = entries.iter().map(|e| e.format_id).collect();
    for fmt in CLASSIC_COVER_FORMATS {
        if !existing.contains(&fmt.format_id) {
            entries.push(ArtworkFileEntry {
                format_id: fmt.format_id,
                image_size: fmt.image_size,
                raw_chunk: None,
            });
        }
    }
    entries.sort_by_key(|e| e.format_id);
}

fn encode_rgb565_thumb(
    src: &image::DynamicImage,
    fmt: ClassicCoverFormat,
) -> EncodedThumbnail {
    let target_w = u32::from(fmt.width);
    let target_h = u32::from(fmt.height);
    let (src_w, src_h) = src.dimensions();

    // Scale proportionally to fit inside (width, height) onto a black canvas without cropping.
    let resized = if src_w > 0 && src_h > 0 {
        src.resize(target_w, target_h, FilterType::Lanczos3).to_rgb8()
    } else {
        RgbImage::new(target_w, target_h)
    };

    let (rw, rh) = resized.dimensions();
    let mut canvas = RgbImage::new(target_w, target_h);
    let x_off = (target_w.saturating_sub(rw)) / 2;
    let y_off = (target_h.saturating_sub(rh)) / 2;
    image::imageops::overlay(&mut canvas, &resized, i64::from(x_off), i64::from(y_off));

    let mut out = vec![0u8; fmt.image_size as usize];
    for y in 0..usize::from(fmt.height) {
        let row_start = y * fmt.row_bytes;
        for x in 0..usize::from(fmt.width) {
            let p = canvas.get_pixel(x as u32, y as u32);
            let r = u16::from(p[0] >> 3);
            let g = u16::from(p[1] >> 2);
            let b = u16::from(p[2] >> 3);
            let rgb565 = (r << 11) | (g << 5) | b;
            let px_off = row_start + x * 2;
            out[px_off..px_off + 2].copy_from_slice(&rgb565.to_le_bytes());
        }
    }

    EncodedThumbnail {
        format: fmt,
        pixels_rgb565_le: out,
    }
}

pub fn render_classic_thumbnails(image_bytes: &[u8]) -> Result<[Vec<u8>; 4], MusicSyncError> {
    let img = image::load_from_memory(image_bytes)
        .map_err(|e| MusicSyncError::Artwork(format!("Failed to decode cover image: {e}")))?;
    Ok([
        encode_rgb565_thumb(&img, CLASSIC_COVER_FORMATS[0]).pixels_rgb565_le,
        encode_rgb565_thumb(&img, CLASSIC_COVER_FORMATS[1]).pixels_rgb565_le,
        encode_rgb565_thumb(&img, CLASSIC_COVER_FORMATS[2]).pixels_rgb565_le,
        encode_rgb565_thumb(&img, CLASSIC_COVER_FORMATS[3]).pixels_rgb565_le,
    ])
}

fn find_or_create_shard_offset(
    art_dir: &Path,
    state: &mut ArtworkDatabaseState,
    fmt: ClassicCoverFormat,
) -> Result<(String, PathBuf, u64), MusicSyncError> {
    let size_needed = u64::from(fmt.image_size);
    for shard in 1u32..=99 {
        let fname = format!("F{}_{}.ithmb", fmt.format_id, shard);
        let lower_key = fname.to_ascii_lowercase();
        let disk_path = find_ci_file(art_dir, &fname).unwrap_or_else(|| art_dir.join(&fname));
        let disk_len = fs::metadata(&disk_path).map(|m| m.len()).unwrap_or(0);
        let reserved = state.max_used_extent_by_file.get(&lower_key).copied().unwrap_or(0);
        let offset = disk_len.max(reserved);
        if offset.saturating_add(size_needed) <= MAX_ITHMB_SHARD_BYTES {
            state
                .max_used_extent_by_file
                .insert(lower_key, offset.saturating_add(size_needed));
            return Ok((format!(":{fname}"), disk_path, offset));
        }
    }
    Err(MusicSyncError::Artwork(format!(
        "No available .ithmb shard space left for format {}",
        fmt.format_id
    )))
}

fn build_artwork_filename_mhod(colon_name: &str) -> Vec<u8> {
    let mut text_bytes = Vec::with_capacity(colon_name.len() * 2);
    for unit in colon_name.encode_utf16() {
        text_bytes.extend_from_slice(&unit.to_le_bytes());
    }
    let pad_len = (4 - (text_bytes.len() % 4)) % 4;
    let total_len = 0x18 + 0x0c + text_bytes.len() + pad_len;

    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&3u16.to_le_bytes());
    buf[0x0f] = pad_len as u8;

    // ArtworkDB MhodStringPrefix: RetailOS Classic expects UTF-16LE (encoding_indicator = 2).
    let prefix_off = 0x18;
    buf[prefix_off..prefix_off + 4].copy_from_slice(&(text_bytes.len() as u32).to_le_bytes());
    buf[prefix_off + 4] = 2;

    let str_off = prefix_off + 0x0c;
    buf[str_off..str_off + text_bytes.len()].copy_from_slice(&text_bytes);
    buf
}

fn build_auxiliary_mhaf_mhod() -> Vec<u8> {
    let total_len = 0x78;
    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&6u16.to_le_bytes());
    buf[0x18..0x1c].copy_from_slice(b"mhaf");
    buf[0x1c..0x20].copy_from_slice(&0x60u32.to_le_bytes());
    buf[0x20..0x24].copy_from_slice(&0x3cu32.to_le_bytes());
    buf
}

fn build_mhni_mhod(slot: &WrittenThumbSlot) -> Vec<u8> {
    let fname_mhod = build_artwork_filename_mhod(&slot.ithmb_filename);
    let mhni_total = 0x4c + fname_mhod.len();
    let outer_total = 0x18 + mhni_total;

    let mut buf = vec![0u8; outer_total];
    // Outer MHOD type 2 container
    buf[0x00..0x04].copy_from_slice(b"mhod");
    buf[0x04..0x08].copy_from_slice(&0x18u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(outer_total as u32).to_le_bytes());
    buf[0x0c..0x0e].copy_from_slice(&2u16.to_le_bytes());

    // Inner MHNI (0x4c header)
    let m = 0x18;
    buf[m..m + 4].copy_from_slice(b"mhni");
    buf[m + 0x04..m + 0x08].copy_from_slice(&0x4cu32.to_le_bytes());
    buf[m + 0x08..m + 0x0c].copy_from_slice(&(mhni_total as u32).to_le_bytes());
    buf[m + 0x0c..m + 0x10].copy_from_slice(&1u32.to_le_bytes());
    buf[m + 0x10..m + 0x14].copy_from_slice(&slot.format.format_id.to_le_bytes());
    buf[m + 0x14..m + 0x18].copy_from_slice(&slot.ithmb_offset.to_le_bytes());
    buf[m + 0x18..m + 0x1c].copy_from_slice(&slot.format.image_size.to_le_bytes());
    buf[m + 0x20..m + 0x22].copy_from_slice(&slot.format.height.to_le_bytes());
    buf[m + 0x22..m + 0x24].copy_from_slice(&slot.format.width.to_le_bytes());
    buf[m + 0x28..m + 0x2c].copy_from_slice(&slot.format.image_size.to_le_bytes());

    buf[m + 0x4c..].copy_from_slice(&fname_mhod);
    buf
}

fn build_mhii_chunk(
    image_id: u32,
    db_track_id_ref: u64,
    order_key: u32,
    source_image_size: u32,
    slots: &[WrittenThumbSlot],
) -> Vec<u8> {
    let mut children = Vec::new();
    for slot in slots {
        children.extend_from_slice(&build_mhni_mhod(slot));
    }
    children.extend_from_slice(&build_auxiliary_mhaf_mhod());

    let total_len = 0x98 + children.len();
    let mut buf = vec![0u8; total_len];
    buf[0x00..0x04].copy_from_slice(b"mhii");
    buf[0x04..0x08].copy_from_slice(&0x98u32.to_le_bytes());
    buf[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    buf[0x0c..0x10].copy_from_slice(&((slots.len() + 1) as u32).to_le_bytes());
    buf[0x10..0x14].copy_from_slice(&image_id.to_le_bytes());
    buf[0x14..0x1c].copy_from_slice(&db_track_id_ref.to_le_bytes());
    buf[0x24..0x28].copy_from_slice(&order_key.to_le_bytes());
    buf[0x30..0x34].copy_from_slice(&source_image_size.to_le_bytes());
    buf[0x98..].copy_from_slice(&children);
    buf
}

impl ArtworkDatabaseState {
    pub fn remove_tracks_by_db_id(&mut self, removed_db_ids: &HashSet<u64>) {
        if removed_db_ids.is_empty() {
            return;
        }
        self.items
            .retain(|item| !removed_db_ids.contains(&item.db_track_id_ref));
    }

    pub fn add_track_artwork(
        &mut self,
        ipod_root: &Path,
        db_track_id: u64,
        image_bytes: &[u8],
    ) -> Result<u32, MusicSyncError> {
        let digest = sha256_hex(image_bytes);
        let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
        let art_dir = resolve_ci_dir(&ipod_control, "Artwork");
        fs::create_dir_all(&art_dir)?;

        let slots = if let Some(cached) = self.batch_slot_cache.get(&digest) {
            cached.clone()
        } else {
            let decoded = image::load_from_memory(image_bytes).map_err(|e| {
                MusicSyncError::Artwork(format!("Failed to decode cover image: {e}"))
            })?;
            let encoded: Vec<EncodedThumbnail> = CLASSIC_COVER_FORMATS
                .iter()
                .map(|&fmt| encode_rgb565_thumb(&decoded, fmt))
                .collect();

            let mut written_slots = Vec::with_capacity(encoded.len());
            for thumb in encoded {
                let (colon_name, disk_path, offset) =
                    find_or_create_shard_offset(&art_dir, self, thumb.format)?;
                let mut f = OpenOptions::new()
                    .create(true)
                    .read(true)
                    .write(true)
                    .open(&disk_path)?;
                f.seek(SeekFrom::Start(offset))?;
                f.write_all(&thumb.pixels_rgb565_le)?;
                f.sync_all()?;

                let offset_u32 = u32::try_from(offset).map_err(|_| {
                    MusicSyncError::Artwork(".ithmb shard offset exceeds u32".to_string())
                })?;
                written_slots.push(WrittenThumbSlot {
                    format: thumb.format,
                    ithmb_filename: colon_name,
                    ithmb_offset: offset_u32,
                });
            }
            self.batch_slot_cache.insert(digest, written_slots.clone());
            written_slots
        };

        let image_id = self.next_mhii_id;
        self.next_mhii_id = self.next_mhii_id.saturating_add(1);
        self.max_order_key = self.max_order_key.saturating_add(1);
        let source_size = u32::try_from(image_bytes.len()).unwrap_or(u32::MAX);

        let raw_chunk = build_mhii_chunk(
            image_id,
            db_track_id,
            self.max_order_key,
            source_size,
            &slots,
        );
        let extents = slots
            .iter()
            .map(|s| {
                (
                    s.ithmb_filename.trim_start_matches(':').to_string(),
                    s.ithmb_offset.saturating_add(s.format.image_size),
                )
            })
            .collect();

        self.items.push(ArtworkImageItem {
            image_id,
            db_track_id_ref: db_track_id,
            raw_chunk,
            extents,
        });
        ensure_classic_file_entries(&mut self.file_entries);

        Ok(image_id)
    }

    pub fn serialize(&self) -> Vec<u8> {
        let dataset1 = build_mhsd_list(1, b"mhli", &self.items.iter().map(|i| i.raw_chunk.as_slice()).collect::<Vec<_>>());
        let dataset2 = if let Some(ref album_raw) = self.album_dataset_raw {
            wrap_artwork_mhsd(2, album_raw)
        } else {
            build_mhsd_list(2, b"mhla", &[])
        };

        let mut file_chunks: Vec<Vec<u8>> = Vec::with_capacity(self.file_entries.len());
        let mut by_id: BTreeMap<u32, &ArtworkFileEntry> = BTreeMap::new();
        for entry in &self.file_entries {
            by_id.insert(entry.format_id, entry);
        }
        for entry in by_id.values() {
            if let Some(ref raw) = entry.raw_chunk {
                file_chunks.push(raw.clone());
            } else {
                let mut mhif = vec![0u8; 0x7c];
                mhif[0x00..0x04].copy_from_slice(b"mhif");
                mhif[0x04..0x08].copy_from_slice(&0x7cu32.to_le_bytes());
                mhif[0x08..0x0c].copy_from_slice(&0x7cu32.to_le_bytes());
                mhif[0x10..0x14].copy_from_slice(&entry.format_id.to_le_bytes());
                mhif[0x14..0x18].copy_from_slice(&entry.image_size.to_le_bytes());
                file_chunks.push(mhif);
            }
        }
        let dataset3 = build_mhsd_list(
            3,
            b"mhlf",
            &file_chunks.iter().map(|c| c.as_slice()).collect::<Vec<_>>(),
        );

        let body_len = dataset1.len() + dataset2.len() + dataset3.len();
        let total_len = self.mhfd_header.len() + body_len;

        let mut out = self.mhfd_header.clone();
        out[0x04..0x08].copy_from_slice(&(self.mhfd_header.len() as u32).to_le_bytes());
        out[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
        out[0x14..0x18].copy_from_slice(&3u32.to_le_bytes());
        out[0x1c..0x20].copy_from_slice(&self.next_mhii_id.to_le_bytes());
        out[0x30..0x34].copy_from_slice(&2u32.to_le_bytes());

        out.extend_from_slice(&dataset1);
        out.extend_from_slice(&dataset2);
        out.extend_from_slice(&dataset3);
        out
    }

    pub fn write_atomic(&self, ipod_root: &Path) -> Result<(), MusicSyncError> {
        let ipod_control = resolve_ci_dir(ipod_root, "iPod_Control");
        let art_dir = resolve_ci_dir(&ipod_control, "Artwork");
        fs::create_dir_all(&art_dir)?;

        let db_path = find_ci_file(&art_dir, "ArtworkDB").unwrap_or_else(|| art_dir.join("ArtworkDB"));
        if db_path.is_file() {
            let bak_path = art_dir.join("ArtworkDB.bak");
            fs::copy(&db_path, &bak_path)?;
        }

        let bytes = self.serialize();
        let tmp_path = art_dir.join(".ArtworkDB.tmp");
        {
            let mut f = fs::File::create(&tmp_path)?;
            f.write_all(&bytes)?;
            f.sync_all()?;
        }
        fs::rename(&tmp_path, &db_path)?;
        Ok(())
    }

    pub fn image_count(&self) -> usize {
        self.items.len()
    }
}

fn wrap_artwork_mhsd(dataset_type: u16, body: &[u8]) -> Vec<u8> {
    let total_len = 0x60 + body.len();
    let mut out = vec![0u8; 0x60];
    out[0x00..0x04].copy_from_slice(b"mhsd");
    out[0x04..0x08].copy_from_slice(&0x60u32.to_le_bytes());
    out[0x08..0x0c].copy_from_slice(&(total_len as u32).to_le_bytes());
    out[0x0c..0x0e].copy_from_slice(&dataset_type.to_le_bytes());
    out.extend_from_slice(body);
    out
}

fn build_mhsd_list(dataset_type: u16, list_marker: &[u8; 4], children: &[&[u8]]) -> Vec<u8> {
    let mut list = vec![0u8; 0x5c];
    list[0x00..0x04].copy_from_slice(list_marker);
    list[0x04..0x08].copy_from_slice(&0x5cu32.to_le_bytes());
    list[0x08..0x0c].copy_from_slice(&(children.len() as u32).to_le_bytes());
    for child in children {
        list.extend_from_slice(child);
    }
    wrap_artwork_mhsd(dataset_type, &list)
}

#[cfg(test)]
mod tests {
    use super::*;
    use image::{ImageFormat, Rgba, RgbaImage};
    use std::io::Cursor;
    use tempfile::tempdir;

    #[test]
    fn renders_all_four_classic_rgb565_formats_and_roundtrips() {
        let mut img = RgbaImage::new(200, 100);
        for pixel in img.pixels_mut() {
            *pixel = Rgba([248, 0, 0, 255]); // Pure red -> RGB565 0xF800
        }
        let mut png_bytes = Vec::new();
        image::DynamicImage::ImageRgba8(img)
            .write_to(&mut Cursor::new(&mut png_bytes), ImageFormat::Png)
            .unwrap();

        let dir = tempdir().unwrap();
        let mut state = ArtworkDatabaseState::default();
        let id1 = state.add_track_artwork(dir.path(), 0x1001, &png_bytes).unwrap();
        let id2 = state.add_track_artwork(dir.path(), 0x1002, &png_bytes).unwrap();
        assert_eq!(id1, 100);
        assert_eq!(id2, 101);
        state.write_atomic(dir.path()).unwrap();

        let art_dir = dir.path().join("iPod_Control").join("Artwork");
        assert!(art_dir.join("ArtworkDB").is_file());
        // Deduplicated pixels mean each ithmb shard only holds one thumbnail.
        assert_eq!(fs::metadata(art_dir.join("F1055_1.ithmb")).unwrap().len(), 32_768);
        assert_eq!(fs::metadata(art_dir.join("F1060_1.ithmb")).unwrap().len(), 204_800);
        assert_eq!(fs::metadata(art_dir.join("F1061_1.ithmb")).unwrap().len(), 6_160);
        assert_eq!(fs::metadata(art_dir.join("F1068_1.ithmb")).unwrap().len(), 32_768);

        // Verify F1061 row 27 center pixel has red RGB565 (0xF800) and trailing 2 pad bytes are 0.
        let f1061 = fs::read(art_dir.join("F1061_1.ithmb")).unwrap();
        let row27 = &f1061[27 * 112..28 * 112];
        assert_eq!(u16::from_le_bytes([row27[54], row27[55]]), 0xf800);
        assert_eq!(&row27[110..112], &[0, 0]);

        let reloaded = load_or_init_artworkdb(dir.path()).unwrap();
        assert_eq!(reloaded.image_count(), 2);
        assert_eq!(reloaded.next_mhii_id, 102);
    }
}
