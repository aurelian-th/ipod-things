// SPDX-License-Identifier: GPL-3.0-only
//! RevisionOS v3 theme files. See firmware/themes/rvt/data/rvt.h and docs/format.md.
use image::{imageops::FilterType, DynamicImage, ImageReader, Limits};
use serde::{Deserialize, Serialize};
use std::{
    collections::{BTreeMap, HashMap},
    io::Cursor,
};

const FINGERPRINT: [u8; 8] = [0x4f, 0x2e, 0x84, 0xff, 0x03, 0x16, 0x16, 0xd7];
const HEADER: usize = 128;
const STYLE: usize = 856;
const PACK: usize = 16;
const MAX_ICONS: usize = 64;
const CATALOG_LEN: u32 = 599;
pub const MAX_IMAGE_BYTES: usize = 8 * 1024 * 1024;
// Both packs, including up to 64 whole BMaps each and all 599 native assets.
pub const MAX_RVT_BYTES: usize = 24 * 1024 * 1024;

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct CustomIconSwap {
    pub owner: String,
    pub asset: String,
    pub image_base64: String,
    pub auto_reflect: bool,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct CustomThemeAppearanceSpec {
    pub background: String,
    pub text: String,
    pub accent_fill: String,
    pub accent_text: String,
    pub on_accent: String,
    pub selection: String,
    pub cover_border: String,
    pub icon_tint: String,
    pub flat_selection: bool,
    pub flat_now_playing: bool,
    pub flat_icons: bool,
    pub menu_covers_default: bool,
    #[serde(default)]
    pub rounded_ui: bool,
    #[serde(default)]
    pub glass_ui: bool,
    #[serde(default)]
    pub no_split_screen: bool,
    #[serde(default)]
    pub font_preset: Option<String>,
    pub status_bar_top: Option<String>,
    pub status_bar_bottom: Option<String>,
    pub status_bar_border: Option<String>,
    pub status_bar_gloss: bool,
    pub background_image_base64: Option<String>,
    pub icon_swaps: Vec<CustomIconSwap>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct CustomThemeSpec {
    pub id: String,
    pub name: String,
    pub light: Option<CustomThemeAppearanceSpec>,
    pub dark: Option<CustomThemeAppearanceSpec>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct RvtMetadata {
    pub id: String,
    pub name: String,
    pub appearances: Vec<String>,
}

#[derive(Debug, thiserror::Error)]
pub enum RvtError {
    #[error("{0}")]
    Invalid(&'static str),
    #[error("Cannot decode image: {0}")]
    Image(#[from] image::ImageError),
}
use RvtError::Invalid;

fn crc32(data: &[u8]) -> u32 {
    const TABLE: [u32; 256] = {
        let mut table = [0; 256];
        let mut i = 0;
        while i < 256 {
            let mut c = i as u32;
            let mut bit = 0;
            while bit < 8 {
                c = (c >> 1) ^ if c & 1 == 1 { 0xedb88320 } else { 0 };
                bit += 1;
            }
            table[i] = c;
            i += 1;
        }
        table
    };
    !data
        .iter()
        .fold(u32::MAX, |c, &b| (c >> 8) ^ TABLE[(c as u8 ^ b) as usize])
}

fn fnv1a(key: &str) -> u32 {
    key.bytes()
        .fold(2166136261, |h, b| (h ^ b as u32).wrapping_mul(16777619))
}

// Match rvt/lz.py's 48 most recent candidates, nearest first, with one-byte lookahead.
fn lz_encode(data: &[u8]) -> Vec<u8> {
    let mut heads = HashMap::<&[u8], usize>::new();
    let mut previous = [usize::MAX; 4096];
    let search = |i: usize, heads: &HashMap<&[u8], usize>, previous: &[usize]| {
        let Some(mut pos) = data.get(i..i + 3).and_then(|key| heads.get(key)).copied() else {
            return (0, 0);
        };
        let mut best = (0, 0);
        for _ in 0..48 {
            if pos >= i || i - pos > 4096 {
                break;
            }
            let mut len = 3;
            while i + len < data.len() && data[pos + len] == data[i + len] {
                len += 1;
            }
            if len > best.0 {
                best = (len, i - pos);
            }
            if i + len == data.len() {
                break;
            }
            pos = previous[pos % 4096];
        }
        best
    };
    let mut out = Vec::new();
    let mut i = 0;
    while i < data.len() {
        let flag = out.len();
        out.push(0);
        for bit in 0..8 {
            if i == data.len() {
                break;
            }
            let (len, dist) = search(i, &heads, &previous);
            if let Some(key) = data.get(i..i + 3) {
                previous[i % 4096] = heads.insert(key, i).unwrap_or(usize::MAX);
            }
            if len == 0 || search(i + 1, &heads, &previous).0 > len + 1 {
                out.push(data[i]);
                i += 1;
                continue;
            }
            out[flag] |= 1 << bit;
            out.extend_from_slice(&((((len - 3).min(15) << 12) | (dist - 1)) as u16).to_be_bytes());
            if len >= 18 {
                let extra = len - 18;
                out.resize(out.len() + extra / 255, 255);
                out.push((extra % 255) as u8);
            }
            for k in i + 1..i + len {
                if let Some(key) = data.get(k..k + 3) {
                    previous[k % 4096] = heads.insert(key, k).unwrap_or(usize::MAX);
                }
            }
            i += len;
        }
    }
    out
}

fn lz_decode(data: &[u8], size: usize) -> Result<Vec<u8>, RvtError> {
    let mut input = data.iter().copied();
    let mut next = || input.next().ok_or(Invalid("Truncated RVT LZ stream"));
    let mut out = Vec::with_capacity(size);
    while out.len() < size {
        let flags = next()?;
        for bit in 0..8 {
            if out.len() == size {
                break;
            }
            if flags & (1 << bit) == 0 {
                out.push(next()?);
                continue;
            }
            let pair = u16::from_be_bytes([next()?, next()?]) as usize;
            let distance = (pair & 4095) + 1;
            let mut len = (pair >> 12) + 3;
            if len == 18 {
                loop {
                    let n = next()?;
                    len += n as usize;
                    if n != 255 {
                        break;
                    }
                }
            }
            if distance > out.len() || len > size - out.len() {
                return Err(Invalid("Invalid RVT LZ match"));
            }
            for _ in 0..len {
                out.push(out[out.len() - distance]);
            }
        }
    }
    if input.next().is_some() {
        return Err(Invalid("Trailing RVT LZ data"));
    }
    Ok(out)
}

fn word(data: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(data[at..at + 4].try_into().unwrap())
}

fn words(out: &mut Vec<u8>, values: &[u32]) {
    for value in values {
        out.extend_from_slice(&value.to_le_bytes());
    }
}

fn check_identity(id: &str, name: &str) -> Result<(), RvtError> {
    if !(1..=31).contains(&id.len())
        || !id.bytes().enumerate().all(|(i, c)| {
            c.is_ascii_lowercase() || c.is_ascii_digit() || (i > 0 && matches!(c, b'_' | b'-'))
        })
    {
        return Err(Invalid("Theme ID must match [a-z0-9][a-z0-9_-]{0,30}"));
    }
    if !(1..=47).contains(&name.len()) || name.bytes().any(|b| b.is_ascii_control()) {
        return Err(Invalid(
            "Theme name must be 1 to 47 UTF-8 bytes without control characters",
        ));
    }
    Ok(())
}

fn read_text(field: &[u8]) -> Result<String, RvtError> {
    let end = field
        .iter()
        .position(|&b| b == 0)
        .ok_or(Invalid("Unterminated RVT text"))?;
    if field[end..].iter().any(|&b| b != 0) {
        return Err(Invalid("Invalid RVT text padding"));
    }
    String::from_utf8(field[..end].to_vec()).map_err(|_| Invalid("Invalid UTF-8 in RVT header"))
}

pub fn inspect_rvt(bytes: &[u8]) -> Result<RvtMetadata, RvtError> {
    if bytes.len() < HEADER
        || bytes.len() > MAX_RVT_BYTES
        || &bytes[..4] != b"RVT0"
        || bytes[4..6] != 3u16.to_le_bytes()
    {
        return Err(Invalid("Expected an RVT v3 theme"));
    }
    let mut offset = u16::from_le_bytes([bytes[6], bytes[7]]) as usize;
    let mask = word(bytes, 16);
    if offset < HEADER
        || !offset.is_multiple_of(4)
        || bytes[8..16] != FINGERPRINT
        || !(1..=3).contains(&mask)
    {
        return Err(Invalid("Invalid RVT header or incompatible bitmap catalog"));
    }
    let mut header = [0; HEADER];
    header.copy_from_slice(&bytes[..HEADER]);
    header[36..40].fill(0);
    if crc32(&header) != word(bytes, 36) {
        return Err(Invalid("RVT header CRC mismatch"));
    }
    let id = read_text(&header[40..72])?;
    let name = read_text(&header[72..120])?;
    check_identity(&id, &name)?;
    let mut appearances = Vec::new();
    for (i, label) in ["light", "dark"].into_iter().enumerate() {
        let start = word(bytes, 20 + i * 8) as usize;
        let len = word(bytes, 24 + i * 8) as usize;
        if mask & (1 << i) == 0 {
            if start != 0 || len != 0 {
                return Err(Invalid("Absent RVT pack has a location"));
            }
            continue;
        }
        if start != offset
            || len < PACK + STYLE
            || !len.is_multiple_of(4)
            || len > bytes.len().saturating_sub(start)
        {
            return Err(Invalid("Invalid RVT pack location"));
        }
        offset += len;
        let pack = &bytes[start..offset];
        let body = &pack[PACK..];
        if word(pack, 0) as usize != body.len() || word(pack, 8) != crc32(body) {
            return Err(Invalid("RVT pack length or CRC mismatch"));
        }
        check_body(body, word(pack, 4), word(pack, 12))?;
        appearances.push(label.to_owned());
    }
    if offset != bytes.len() {
        return Err(Invalid("Trailing RVT data"));
    }
    Ok(RvtMetadata {
        id,
        name,
        appearances,
    })
}

// Each record has a fixed header and a separately aligned payload.
fn take<'a>(body: &mut &'a [u8], size: usize) -> Result<&'a [u8], RvtError> {
    let (payload, rest) = body
        .split_at_checked(size)
        .ok_or(Invalid("Truncated RVT record"))?;
    let (pad, rest) = rest
        .split_at_checked((4 - size % 4) % 4)
        .ok_or(Invalid("Truncated RVT padding"))?;
    if pad.iter().any(|&b| b != 0) {
        return Err(Invalid("Nonzero RVT padding"));
    }
    *body = rest;
    Ok(payload)
}

fn valid_record(kind: u32, data: &[u8]) -> bool {
    match kind {
        0 | 5 => !data.is_empty(),
        1 => {
            if data.len() < 12
                || !(1..=512).contains(&word(data, 0))
                || data.len() != 4 + 8 * word(data, 0) as usize
            {
                return false;
            }
            let mut previous = None;
            for pair in data[4..].chunks_exact(8) {
                let from = word(pair, 0);
                if previous >= Some(from) || from == word(pair, 4) {
                    return false;
                }
                previous = Some(from);
            }
            true
        }
        2 => data.len() == 4 && word(data, 0) < CATALOG_LEN,
        3 => data.is_empty(),
        4 => data.len() == 48,
        _ => false,
    }
}

fn valid_bmap(data: &[u8], tint: u32) -> bool {
    let half = |at: usize| u16::from_le_bytes([data[at], data[at + 1]]) as usize;
    let (format, stride, depth) = (half(0), half(4), half(6));
    let (Some(h), Some(w)) = (
        word(data, 16).checked_sub(word(data, 8)),
        word(data, 20).checked_sub(word(data, 12)),
    ) else {
        return false;
    };
    let payload = data.len() - 28;
    if word(data, 24) as usize != payload
        || h > 65535
        || w > 65535
        || depth > 32
        || w as usize * depth > stride * 8
        || (tint != 0 && !matches!(format, 100 | 0x1888))
    {
        return false;
    }
    let palette = if format == 100 {
        if payload < 4 || word(data, 28) > 256 {
            return false;
        }
        4 + 4 * word(data, 28) as usize
    } else {
        0
    };
    palette <= payload && h as usize * stride <= payload - palette
}

fn check_body(body: &[u8], records: u32, icons: u32) -> Result<(), RvtError> {
    if records > CATALOG_LEN
        || icons > MAX_ICONS as u32
        || word(body, 32) & !15 != 0
        || (3..216).step_by(4).any(|i| i != 35 && body[i] != 255)
        || body[216..STYLE]
            .iter()
            .any(|&t| t != 0 && (t & 0xc0 == 0xc0 || !(1..=8).contains(&(t & 63))))
    {
        return Err(Invalid("Invalid RVT style or record count"));
    }
    let mut rest = &body[STYLE..];
    let mut last = None;
    for _ in 0..records {
        let h = take(&mut rest, 12)?;
        let (index, kind) = (word(h, 0), word(h, 4));
        let data = take(&mut rest, word(h, 8) as usize)?;
        if index >= CATALOG_LEN || last >= Some(index) || !valid_record(kind, data) {
            return Err(Invalid("Invalid RVT bitmap record"));
        }
        last = Some(index);
        let layout = match index {
            8 => Some((20, 320 * 20, 1)),
            11 => Some((1530, 320 * 240, 2)),
            265 => Some((41, 320 * 24, 1)),
            _ => None,
        };
        if let (0 | 5, Some((colors, pixels, depth))) = (kind, layout) {
            let size = colors * 4 + pixels * depth;
            let decoded;
            let raw = if kind == 5 {
                decoded = lz_decode(data, size)?;
                &decoded[..]
            } else {
                data
            };
            if raw.len() != size
                || raw[colors * 4..].chunks_exact(depth).any(|v| {
                    (v[0] as usize + if depth == 2 { (v[1] as usize) << 8 } else { 0 }) >= colors
                })
            {
                return Err(Invalid("Invalid RVT palette or pixel length"));
            }
        }
    }
    let mut last = None;
    for _ in 0..icons {
        let h = take(&mut rest, 24)?;
        let key = (word(h, 0), word(h, 4));
        let size = word(h, 16) as usize;
        let data = take(&mut rest, word(h, 12) as usize)?;
        if last >= Some(key) || !(29..=65536).contains(&size) || word(h, 20) > 8 {
            return Err(Invalid("Invalid RVT extension bitmap"));
        }
        last = Some(key);
        let decoded;
        let bmap = match word(h, 8) {
            1 if data.len() == size => data,
            2 if data.len() <= size + size.div_ceil(8) => {
                decoded = lz_decode(data, size)?;
                &decoded[..]
            }
            _ => return Err(Invalid("Invalid RVT extension encoding")),
        };
        if !valid_bmap(bmap, word(h, 20)) {
            return Err(Invalid("Invalid BMap layout"));
        }
    }
    if !rest.is_empty() {
        return Err(Invalid("Unexpected RVT pack data"));
    }
    Ok(())
}

type Color = [u8; 4];

fn color(s: &str) -> Result<Color, RvtError> {
    let mut rgba = [255; 4];
    hex::decode_to_slice(s.strip_prefix('#').unwrap_or(s), &mut rgba[..3])
        .map_err(|_| Invalid("Expected a six-digit RGB color"))?;
    Ok(rgba)
}

fn style(a: &CustomThemeAppearanceSpec, dark: bool) -> Result<Vec<u8>, RvtError> {
    let roles = [
        &a.background,
        &a.text,
        &a.accent_fill,
        &a.accent_text,
        &a.on_accent,
        &a.selection,
        &a.cover_border,
        &a.icon_tint,
    ];
    let mut out = Vec::with_capacity(STYLE);
    for role in roles {
        out.extend_from_slice(&color(role)?);
    }
    let font_code: u32 = match a.font_preset.as_deref().unwrap_or("") {
        "sans" | "ios7" => 1,
        "serif" => 2,
        "zune" => 3,
        "retro" | "chicago" => 4,
        "mono" => 5,
        _ => 0,
    };
    let flags = a.flat_selection as u32
        | ((!a.menu_covers_default as u32) << 1)
        | ((a.flat_now_playing as u32) << 2)
        | ((a.flat_icons as u32) << 3)
        | ((a.rounded_ui as u32) << 4)
        | ((a.glass_ui as u32) << 5)
        | ((a.no_split_screen as u32) << 6)
        | (font_code << 8);
    words(&mut out, &[flags]);
    // Blue follows the user-selected roles. The other eight match rvt/style.py.
    for slot in [2, 3, 5, 4, 7] {
        out.extend_from_within(slot * 4..slot * 4 + 4);
    }
    for [light, fill, text] in [
        ["8944ab", "964ebc", "da8fff"],
        ["c41e56", "ce2660", "ff6491"],
        ["d02028", "d42830", "ff6961"],
        ["b84800", "be4c00", "ff9f0a"],
        ["1e803a", "20863e", "30d158"],
        ["007378", "00787d", "40d2d7"],
        ["826500", "846700", "ffd60a"],
        ["5c6066", "64686e", "bec2c8"],
    ] {
        let (fill, text) = if dark { (fill, text) } else { (light, light) };
        for slot in [fill, text, fill, &a.on_accent, text] {
            out.extend_from_slice(&color(slot)?);
        }
    }
    debug_assert_eq!(out.len(), 216);
    out.resize(STYLE, 0);
    Ok(out)
}

fn decode_base64(value: &str) -> Result<Vec<u8>, RvtError> {
    let invalid = || Invalid("Invalid base64 image");
    let raw = if value.starts_with("data:") {
        let (prefix, data) = value.split_once(',').ok_or_else(invalid)?;
        if !prefix.starts_with("data:image/") || !prefix.ends_with(";base64") {
            return Err(invalid());
        }
        data
    } else {
        value
    };
    let unpadded = raw.trim_end_matches('=');
    let padding = raw.len() - unpadded.len();
    if padding > 2 || (padding != 0 && !raw.len().is_multiple_of(4)) || unpadded.len() % 4 == 1 {
        return Err(invalid());
    }
    if unpadded.len() > (MAX_IMAGE_BYTES * 4).div_ceil(3) {
        return Err(Invalid("Image exceeds 8 MiB"));
    }
    let mut out = Vec::with_capacity(unpadded.len() * 3 / 4);
    let (mut bits, mut buffer) = (0, 0u16);
    for byte in unpadded.bytes() {
        let digit = match byte {
            b'A'..=b'Z' => byte - b'A',
            b'a'..=b'z' => byte - b'a' + 26,
            b'0'..=b'9' => byte - b'0' + 52,
            b'+' => 62,
            b'/' => 63,
            _ => return Err(invalid()),
        };
        buffer = (buffer << 6) | digit as u16;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((buffer >> bits) as u8);
        }
    }
    if buffer & ((1 << bits) - 1) != 0 {
        return Err(invalid());
    }
    Ok(out)
}

pub fn decode_theme_image(bytes: &[u8]) -> Result<(DynamicImage, &'static str), RvtError> {
    if bytes.len() > MAX_IMAGE_BYTES {
        return Err(Invalid("Image exceeds 8 MiB"));
    }
    let format = image::guess_format(bytes)?;
    let mut reader = ImageReader::with_format(Cursor::new(bytes), format);
    let mut limits = Limits::default();
    limits.max_image_width = Some(16384);
    limits.max_image_height = Some(16384);
    limits.max_alloc = Some(128 * 1024 * 1024);
    reader.limits(limits);
    Ok((reader.decode()?, format.to_mime_type()))
}

fn image_from_spec(data: &str) -> Result<DynamicImage, RvtError> {
    Ok(decode_theme_image(&decode_base64(data)?)?.0)
}

// Native Indexed8 and Indexed16 share a BGRA palette in first-use order.
fn indexed(pixels: impl Iterator<Item = Color>, capacity: usize) -> Vec<u8> {
    let mut palette = HashMap::new();
    let mut out = vec![0; capacity * 4];
    for rgba in pixels {
        let i = palette.len();
        let index = *palette.entry(rgba).or_insert_with(|| {
            let [r, g, b, a] = rgba;
            out[i * 4..i * 4 + 4].copy_from_slice(&[b, g, r, a]);
            i as u16
        });
        if capacity <= 256 {
            out.push(index as u8);
        } else {
            out.extend_from_slice(&index.to_le_bytes());
        }
    }
    out
}

fn mix(a: Color, b: Color, t: f64) -> Color {
    std::array::from_fn(|i| (a[i] as f64 + (b[i] as f64 - a[i] as f64) * t).round_ties_even() as u8)
}

fn status_bar(colors: [Color; 3], gloss: bool, height: usize, capacity: usize) -> Vec<u8> {
    let [top, bottom, border] = colors;
    let rows = (0..height).map(|y| {
        if y == height - 1 {
            return border;
        }
        let base = mix(top, bottom, y as f64 / (height - 2) as f64);
        if gloss && y < height / 2 {
            let sheen = if y == 0 {
                0.35
            } else {
                0.22 * (1.0 - 2.0 * y as f64 / height as f64)
            };
            mix(base, [255; 4], sheen)
        } else {
            base
        }
    });
    indexed(rows.flat_map(|row| std::iter::repeat_n(row, 320)), capacity)
}

// Split the most varied groups of pixels along their widest channel. Grouping
// repeated colors keeps flat artwork exact, even in a photographic background.
fn reduce_palette(pixels: &mut [Color], capacity: usize) {
    let mut counts = HashMap::new();
    for &c in pixels.iter() {
        *counts.entry(c).or_insert(0usize) += 1;
    }
    if counts.len() <= capacity {
        return;
    }
    let mut colors: Vec<_> = counts.into_iter().collect();
    let mut boxes = std::collections::BinaryHeap::new();
    let bounds = |colors: &[(Color, usize)], start: usize| {
        let mut lo = [255u8; 4];
        let mut hi = [0u8; 4];
        let mut total = 0;
        for &(color, n) in colors {
            total += n;
            for i in 0..4 {
                lo[i] = lo[i].min(color[i]);
                hi[i] = hi[i].max(color[i]);
            }
        }
        let axis = (0..4).max_by_key(|&i| hi[i] - lo[i]).unwrap();
        let score = (hi[axis] - lo[axis]) as u64;
        (
            score * score * total as u64,
            start,
            colors.len(),
            axis,
            total,
        )
    };
    boxes.push(bounds(&colors, 0));
    while boxes.len() < capacity {
        let (_, start, len, axis, total) = boxes.pop().unwrap();
        let group = &mut colors[start..start + len];
        group.sort_unstable_by_key(|&(color, _)| (color[axis], color));
        let mut sum = 0;
        let mut split = 0;
        while split < len - 1 && sum * 2 < total {
            sum += group[split].1;
            split += 1;
        }
        boxes.push(bounds(&group[..split], start));
        boxes.push(bounds(&group[split..], start + split));
    }
    let mut lookup = HashMap::new();
    for (_, start, len, _, total) in boxes {
        let group = &colors[start..start + len];
        let mean = std::array::from_fn(|i| {
            let sum = group
                .iter()
                .map(|(color, n)| color[i] as usize * n)
                .sum::<usize>();
            ((sum + total / 2) / total) as u8
        });
        for &(c, _) in group {
            lookup.insert(c, mean);
        }
    }
    for c in pixels {
        *c = lookup[c];
    }
}

fn background(data: &str) -> Result<Vec<u8>, RvtError> {
    let image = image_from_spec(data)?;
    // Crop before resampling so a very thin image cannot create a huge intermediate.
    let (w, h) = (image.width(), image.height());
    let (cw, ch) = if w * 3 > h * 4 {
        ((h * 4 / 3).max(1), h)
    } else {
        (w, (w * 3 / 4).max(1))
    };
    let resized = image
        .crop_imm((w - cw) / 2, (h - ch) / 2, cw, ch)
        .resize_exact(320, 240, FilterType::Lanczos3)
        .into_rgba8();
    let mut pixels: Vec<_> = resized.pixels().map(|p| p.0).collect();
    reduce_palette(&mut pixels, 1530);
    Ok(indexed(pixels.into_iter(), 1530))
}

fn icon(swap: &CustomIconSwap) -> Result<Vec<u8>, RvtError> {
    let image = image_from_spec(&swap.image_base64)?
        .resize(78, 78, FilterType::Lanczos3)
        .into_rgba8();
    let (w, h) = (image.width() as usize, image.height() as usize);
    let (left, top) = ((78 - w) / 2, (78 - h) / 2);
    let alpha = image.pixels().any(|p| p[3] != 255);
    let mut bmap = Vec::with_capacity(9708);
    for v in [8u16, 0, 80, 8] {
        bmap.extend_from_slice(&v.to_le_bytes());
    }
    words(&mut bmap, &[0, 0, 121, 78, 9680]);
    bmap.resize(9708, 0);
    let mask = &mut bmap[28..];
    for (x, y, p) in image.enumerate_pixels() {
        let [r, g, b, a] = p.0;
        mask[(y as usize + top) * 80 + left + x as usize] = if alpha {
            a
        } else {
            ((77 * r as u32 + 150 * g as u32 + 29 * b as u32) >> 8) as u8
        };
    }
    if swap.auto_reflect {
        for y in 0..41 {
            let fade = 0.42 * (1.0 - y as f32 / 40.0).powi(2);
            let source = top + h - 1 - y * h / 41;
            for x in 0..78 {
                mask[(80 + y) * 80 + x] = (mask[source * 80 + x] as f32 * fade).round() as u8;
            }
        }
    }
    Ok(bmap)
}

fn append_bitmap(out: &mut Vec<u8>, key: &[u32], raw: Vec<u8>, extension: bool) {
    let packed = lz_encode(&raw);
    let compressed = packed.len() < raw.len();
    let data = if compressed { &packed } else { &raw };
    let kind = match (extension, compressed) {
        (false, false) => 0,
        (false, true) => 5,
        (true, false) => 1,
        (true, true) => 2,
    };
    words(out, key);
    words(out, &[kind, data.len() as u32]);
    if extension {
        words(out, &[raw.len() as u32, 0]);
    }
    out.extend_from_slice(data);
    out.resize(out.len().next_multiple_of(4), 0);
}

fn pack(a: &CustomThemeAppearanceSpec, dark: bool) -> Result<Vec<u8>, RvtError> {
    let mut body = style(a, dark)?;
    let mut records = 0;
    let bars = if a.status_bar_top.is_some()
        || a.status_bar_bottom.is_some()
        || a.status_bar_border.is_some()
    {
        let top = color(a.status_bar_top.as_ref().unwrap_or(&a.background))?;
        let bottom = color(a.status_bar_bottom.as_ref().unwrap_or(&a.background))?;
        let border = color(a.status_bar_border.as_ref().unwrap_or(&a.cover_border))?;
        Some([top, bottom, border])
    } else {
        None
    };
    if let Some(colors) = bars {
        append_bitmap(
            &mut body,
            &[8],
            status_bar(colors, a.status_bar_gloss, 20, 20),
            false,
        );
        records += 1;
    }
    if let Some(data) = &a.background_image_base64 {
        append_bitmap(&mut body, &[11], background(data)?, false);
        records += 1;
    }
    if let Some(colors) = bars {
        append_bitmap(
            &mut body,
            &[265],
            status_bar(colors, a.status_bar_gloss, 24, 41),
            false,
        );
        records += 1;
    }
    let mut icons = BTreeMap::new();
    for swap in &a.icon_swaps {
        if swap.owner.is_empty() || swap.asset.is_empty() {
            return Err(Invalid("An icon needs both an owner and an asset"));
        }
        let key = (fnv1a(&swap.owner), fnv1a(&swap.asset));
        if let Some(old) = icons.insert(key, swap) {
            if old.owner != swap.owner || old.asset != swap.asset {
                return Err(Invalid("Icon hash collision"));
            }
        }
        if icons.len() > MAX_ICONS {
            return Err(Invalid("An appearance can have at most 64 icon swaps"));
        }
    }
    for (&(owner, asset), swap) in &icons {
        append_bitmap(&mut body, &[owner, asset], icon(swap)?, true);
    }
    let mut out = Vec::with_capacity(PACK + body.len());
    words(
        &mut out,
        &[body.len() as u32, records, crc32(&body), icons.len() as u32],
    );
    out.extend(body);
    Ok(out)
}

pub fn compile_rvt(spec: &CustomThemeSpec) -> Result<Vec<u8>, RvtError> {
    check_identity(&spec.id, &spec.name)?;
    if spec.light.is_none() && spec.dark.is_none() {
        return Err(Invalid("Choose at least one appearance"));
    }
    let mut out = vec![0; HEADER];
    out[..8].copy_from_slice(b"RVT0\x03\0\x80\0");
    out[8..16].copy_from_slice(&FINGERPRINT);
    out[40..40 + spec.id.len()].copy_from_slice(spec.id.as_bytes());
    out[72..72 + spec.name.len()].copy_from_slice(spec.name.as_bytes());
    for (i, a) in [&spec.light, &spec.dark].into_iter().enumerate() {
        if let Some(a) = a {
            let data = pack(a, i == 1)?;
            out[16] |= 1 << i;
            let start = out.len() as u32;
            let at = 20 + 8 * i;
            out[at..at + 4].copy_from_slice(&start.to_le_bytes());
            out[at + 4..at + 8].copy_from_slice(&(data.len() as u32).to_le_bytes());
            out.extend(data);
        }
    }
    let crc = crc32(&out[..HEADER]);
    out[36..40].copy_from_slice(&crc.to_le_bytes());
    Ok(out)
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    const PNG: &str = "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg0kAAAAEElEQVR4nGP4DwQMIPAfCgBhsAv1pHQE0wAAAABJRU5ErkJggg==";

    fn appearance() -> CustomThemeAppearanceSpec {
        CustomThemeAppearanceSpec {
            background: "#ffffff".into(),
            text: "#202020".into(),
            accent_fill: "#123456".into(),
            accent_text: "#654321".into(),
            on_accent: "#ffeecc".into(),
            selection: "#223344".into(),
            cover_border: "#7e8183".into(),
            icon_tint: "#3185d0".into(),
            flat_selection: true,
            flat_now_playing: true,
            flat_icons: false,
            menu_covers_default: false,
            rounded_ui: false,
            glass_ui: false,
            no_split_screen: false,
            font_preset: None,
            status_bar_top: None,
            status_bar_bottom: None,
            status_bar_border: None,
            status_bar_gloss: false,
            background_image_base64: None,
            icon_swaps: vec![],
        }
    }

    fn spec() -> CustomThemeSpec {
        CustomThemeSpec {
            id: "test-1".into(),
            name: "Test été".into(),
            light: Some(appearance()),
            dark: None,
        }
    }

    pub(crate) fn sample_theme() -> Vec<u8> {
        compile_rvt(&spec()).unwrap()
    }

    #[test]
    fn encodes_extended_rendering_flags_and_font_preset() {
        let mut s = spec();
        let a = s.light.as_mut().unwrap();
        a.rounded_ui = true;
        a.glass_ui = true;
        a.no_split_screen = true;
        a.font_preset = Some("serif".into());
        let bytes = compile_rvt(&s).unwrap();
        let pack_off = u32::from_le_bytes(bytes[20..24].try_into().unwrap()) as usize;
        let flags = u32::from_le_bytes(bytes[pack_off + PACK + 32..pack_off + PACK + 36].try_into().unwrap());
        assert_ne!(flags & 16, 0, "rounded_ui bit");
        assert_ne!(flags & 32, 0, "glass_ui bit");
        assert_ne!(flags & 64, 0, "no_split_screen bit");
        assert_eq!((flags >> 8) & 0x0f, 2, "serif font preset");
    }

    fn swap(asset: &str) -> CustomIconSwap {
        CustomIconSwap {
            owner: "appearance".into(),
            asset: asset.into(),
            image_base64: PNG.into(),
            auto_reflect: true,
        }
    }

    #[test]
    fn reference_checksums_and_lz_streams() {
        assert_eq!(crc32(b"123456789"), 0xcbf43926);
        assert_eq!(fnv1a("appearance"), 0xee11c37f);
        assert_eq!(lz_encode(b"abcabcabcabcx"), b"\x08abc\x60\x02x");
        assert_eq!(lz_encode(&[0; 40]), [2, 0, 240, 0, 21]);
        for bytes in [
            vec![],
            vec![4; 159720],
            (0..15000).map(|i| ((i % 11) * 7 + i % 17) as u8).collect(),
        ] {
            let data = lz_encode(&bytes);
            assert_eq!(lz_decode(&data, bytes.len()).unwrap(), bytes);
        }
        for invalid in [
            &[1, 0, 0][..],
            &[2, 3, 240, 0, 255],
            &[2, 3, 240, 0, 0],
            &[0, 1, 2, 3, 4, 5],
        ] {
            assert!(lz_decode(invalid, 4).is_err());
        }
    }

    #[test]
    fn checks_header_lengths_placement_and_crcs() {
        let bytes = sample_theme();
        assert_eq!(bytes.len(), 1000);
        assert_eq!(&bytes[..8], b"RVT0\x03\0\x80\0");
        assert_eq!(inspect_rvt(&bytes).unwrap().name, "Test été");
        for i in 0..bytes.len() {
            assert!(inspect_rvt(&bytes[..i]).is_err());
        }
        for i in [0, 4, 8, 36, 41, HEADER, HEADER + 8, HEADER + PACK] {
            let mut corrupt = bytes.clone();
            corrupt[i] ^= 1;
            assert!(inspect_rvt(&corrupt).is_err());
        }
        let mut extended = bytes.clone();
        extended.splice(128..128, [0; 4]);
        extended[6] = 132;
        extended[20] = 132;
        fn refresh_crc(data: &mut [u8]) {
            data[36..40].fill(0);
            let crc = crc32(&data[..HEADER]);
            data[36..40].copy_from_slice(&crc.to_le_bytes());
        }
        refresh_crc(&mut extended);
        assert!(inspect_rvt(&extended).is_ok());
        for i in [6, 8, 16, 20, 24, 28, 32] {
            let mut corrupt = bytes.clone();
            corrupt[i..i + 4].fill(255);
            refresh_crc(&mut corrupt);
            assert!(inspect_rvt(&corrupt).is_err());
        }
        extended.push(0);
        assert!(inspect_rvt(&extended).is_err());
    }

    #[test]
    fn style_layout_and_appearance_masks() {
        let mut s = spec();
        let light = style(s.light.as_ref().unwrap(), false).unwrap();
        assert_eq!(light.len(), 856);
        assert_eq!(word(&light, 32), 7);
        for (i, role) in [2, 3, 5, 4, 7].into_iter().enumerate() {
            assert_eq!(
                &light[36 + i * 4..40 + i * 4],
                &light[role * 4..role * 4 + 4]
            );
        }
        assert_eq!(&light[56..60], &[0x89, 0x44, 0xab, 255]);
        assert_eq!(&light[216..], &[0; 640]);
        s.dark = s.light.take();
        let bytes = compile_rvt(&s).unwrap();
        assert_eq!(word(&bytes, 20), 0);
        assert_eq!(word(&bytes, 28), 128);
        assert_eq!(inspect_rvt(&bytes).unwrap().appearances, ["dark"]);
        assert_eq!(
            &bytes[200..208],
            &[0x96, 0x4e, 0xbc, 255, 0xda, 0x8f, 0xff, 255]
        );
    }

    #[test]
    fn rejects_invalid_names_colors_and_images() {
        for id in ["", "_test", "../test", "UPPER", "a.b", &"x".repeat(32)] {
            assert!(compile_rvt(&CustomThemeSpec {
                id: id.into(),
                ..spec()
            })
            .is_err());
        }
        for name in ["", "test\0", "tab\t", &"é".repeat(24)] {
            assert!(compile_rvt(&CustomThemeSpec {
                name: name.into(),
                ..spec()
            })
            .is_err());
        }
        assert!(compile_rvt(&CustomThemeSpec {
            light: None,
            ..spec()
        })
        .is_err());
        let mut s = spec();
        s.light.as_mut().unwrap().text = "xx0011".into();
        assert!(compile_rvt(&s).is_err());
        for data in ["%%%", "a", "YW=J", "aB==", "data:text/plain;base64,YQ=="] {
            assert!(decode_base64(data).is_err());
        }
        assert_eq!(decode_base64("aGk=").unwrap(), b"hi");
        assert!(image_from_spec("aGk=").is_err());
    }

    #[test]
    fn native_records_and_sorted_deduplicated_reflections() {
        let mut a = appearance();
        a.status_bar_top = Some("#abcdef".into());
        a.status_bar_bottom = Some("#123456".into());
        a.status_bar_border = Some("#012345".into());
        a.status_bar_gloss = true;
        a.background_image_base64 = Some(format!("data:image/png;base64,{PNG}"));
        let mut flat = swap("settings-appearance");
        flat.auto_reflect = false;
        a.icon_swaps = vec![
            swap("settings-theme"),
            swap("settings-appearance"),
            flat.clone(),
        ];
        let bytes = compile_rvt(&CustomThemeSpec {
            light: Some(a.clone()),
            dark: Some(a),
            ..spec()
        })
        .unwrap();
        assert_eq!(inspect_rvt(&bytes).unwrap().appearances, ["light", "dark"]);
        let pack = &bytes[HEADER..word(&bytes, 28) as usize];
        assert_eq!((word(pack, 4), word(pack, 12)), (3, 2));
        let mut rest = &pack[PACK + STYLE..];
        for (index, size) in [(8, 6480), (11, 159720), (265, 7844)] {
            let header = take(&mut rest, 12).unwrap();
            assert_eq!(word(header, 0), index);
            let stored = take(&mut rest, word(header, 8) as usize).unwrap();
            let pixels = lz_decode(stored, size).unwrap();
            assert_eq!(word(header, 4), 5);
            if index != 11 {
                let offset = pixels[size - 1] as usize * 4;
                assert_eq!(&pixels[offset..offset + 4], &[0x45, 0x23, 1, 255]);
            }
        }
        let mut last = None;
        for _ in 0..2 {
            let header = take(&mut rest, 24).unwrap();
            let key = (word(header, 0), word(header, 4));
            assert!(last < Some(key));
            last = Some(key);
            assert_eq!(key.0, fnv1a("appearance"));
            assert_eq!(word(header, 8), 2);
            assert_eq!(word(header, 16), 9708);
            let stored = take(&mut rest, word(header, 12) as usize).unwrap();
            let bmap = lz_decode(stored, 9708).unwrap();
            assert_eq!(&bmap[..8], &[8, 0, 0, 0, 80, 0, 8, 0]);
            assert_eq!(
                (word(&bmap, 16), word(&bmap, 20), word(&bmap, 24)),
                (121, 78, 9680)
            );
            let rows = &bmap[28..];
            assert!(rows.chunks(80).all(|row| row[78..] == [0, 0]));
            if key.1 == fnv1a(&flat.asset) {
                assert!(rows[78 * 80..].iter().all(|&b| b == 0));
            } else {
                assert!(rows[80 * 80] > rows[100 * 80]);
                assert_eq!(rows[120 * 80], 0);
            }
        }
        assert!(rest.is_empty());
    }

    #[test]
    fn rejects_malformed_bitmap_headers_and_records() {
        let mut bmap = icon(&swap("settings-theme")).unwrap();
        assert!(valid_bmap(&bmap, 0));
        assert!(!valid_bmap(&bmap, 1));
        bmap[4] = 77;
        assert!(!valid_bmap(&bmap, 0));
        bmap[4] = 80;
        bmap[16] = 122;
        assert!(!valid_bmap(&bmap, 0));
        for (kind, bytes) in [
            (1, &[255; 12][..]),
            (2, &[0; 3]),
            (3, &[0; 4]),
            (4, &[0; 44]),
            (5, &[]),
        ] {
            assert!(!valid_record(kind, bytes));
        }
    }

    #[test]
    fn quantization_keeps_native_indices_in_bounds_and_is_repeatable() {
        let mut pixels: Vec<_> = (0..4000u16)
            .map(|i| [i as u8, (i >> 8) as u8, 8, 255])
            .collect();
        let mut again = pixels.clone();
        reduce_palette(&mut pixels, 1530);
        reduce_palette(&mut again, 1530);
        assert_eq!(pixels, again);
        let data = indexed(pixels.into_iter(), 1530);
        assert!(data[6120..]
            .chunks_exact(2)
            .all(|p| u16::from_le_bytes([p[0], p[1]]) < 1530));
        let mut record = Vec::new();
        append_bitmap(&mut record, &[11], (0..=255).collect(), false);
        assert_eq!(word(&record, 4), 0);
    }
}
