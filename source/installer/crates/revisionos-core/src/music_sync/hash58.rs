use crate::ipod_drive::resolve_ci_dir;
use crate::music_sync::MusicSyncError;
use hmac::{Hmac, Mac};
use sha1::{Digest, Sha1};
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

type HmacSha1 = Hmac<Sha1>;

const HASH58_SEED: [u8; 18] = [
    0x67, 0x23, 0xfe, 0x30, 0x45, 0x33, 0xf8, 0x90, 0x99, 0x21, 0x07, 0xc1, 0xd0, 0x12, 0xb2, 0xa1,
    0x07, 0x81,
];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SigningMode {
    FirewireGuid([u8; 8]),
    ZeroForQemu,
}

pub fn parse_firewire_guid(input: &str) -> Result<[u8; 8], MusicSyncError> {
    let trimmed = input.trim();
    let without_prefix = trimmed
        .strip_prefix("0x")
        .or_else(|| trimmed.strip_prefix("0X"))
        .unwrap_or(trimmed);
    let cleaned: String = without_prefix
        .chars()
        .filter(|c| !matches!(c, '-' | ':' | ' '))
        .collect();
    if cleaned.len() != 16 || !cleaned.chars().all(|c| c.is_ascii_hexdigit()) {
        return Err(MusicSyncError::InvalidGuid(input.to_string()));
    }
    let decoded =
        hex::decode(&cleaned).map_err(|_| MusicSyncError::InvalidGuid(input.to_string()))?;
    decoded
        .try_into()
        .map_err(|_| MusicSyncError::InvalidGuid(input.to_string()))
}

pub fn format_firewire_guid(guid: &[u8; 8]) -> String {
    hex::encode_upper(guid)
}

fn find_ci_file(dir: &Path, expected: &str) -> Option<PathBuf> {
    let exact = dir.join(expected);
    if exact.is_file() {
        return Some(exact);
    }
    let lower = expected.to_ascii_lowercase();
    let entries = fs::read_dir(dir).ok()?;
    for entry in entries.flatten() {
        let name = entry.file_name();
        if name.to_string_lossy().to_ascii_lowercase() == lower && entry.path().is_file() {
            return Some(entry.path());
        }
    }
    None
}

fn parse_sysinfo_guid(text: &str) -> Option<[u8; 8]> {
    for line in text.lines() {
        let trimmed = line.trim();
        let Some((key, value)) = trimmed.split_once(':') else {
            continue;
        };
        if key.trim().eq_ignore_ascii_case("FirewireGuid") {
            if let Ok(guid) = parse_firewire_guid(value) {
                return Some(guid);
            }
        }
    }
    None
}

fn extract_xml_plist_string(xml: &str, target_key: &str) -> Option<String> {
    let marker = format!("<key>{target_key}</key>");
    let start = xml.find(&marker)?;
    let after_key = &xml[start + marker.len()..];
    let str_open = after_key.find("<string>")?;
    let val_start = &after_key[str_open + "<string>".len()..];
    let str_close = val_start.find("</string>")?;
    Some(val_start[..str_close].trim().to_string())
}

pub fn read_firewire_guid_from_ipod(root: &Path) -> Option<(String, String)> {
    let ipod_control = resolve_ci_dir(root, "iPod_Control");
    let device_dir = resolve_ci_dir(&ipod_control, "Device");
    if !device_dir.is_dir() {
        return None;
    }

    if let Some(sysinfo_path) = find_ci_file(&device_dir, "SysInfo") {
        if let Ok(text) = fs::read_to_string(&sysinfo_path) {
            if let Some(guid) = parse_sysinfo_guid(&text) {
                return Some((format_firewire_guid(&guid), "SysInfo".to_string()));
            }
        }
    }

    if let Some(extended_path) = find_ci_file(&device_dir, "SysInfoExtended") {
        if let Ok(xml) = fs::read_to_string(&extended_path) {
            if let Some(raw) = extract_xml_plist_string(&xml, "FireWireGUID") {
                if let Ok(guid) = parse_firewire_guid(&raw) {
                    return Some((format_firewire_guid(&guid), "SysInfoExtended".to_string()));
                }
            }
        }
    }

    None
}

pub fn write_sysinfo_guid(root: &Path, guid: &[u8; 8]) -> Result<(), MusicSyncError> {
    let ipod_control = resolve_ci_dir(root, "iPod_Control");
    let device_dir = resolve_ci_dir(&ipod_control, "Device");
    fs::create_dir_all(&device_dir)?;

    let sysinfo_path = find_ci_file(&device_dir, "SysInfo").unwrap_or_else(|| device_dir.join("SysInfo"));
    let guid_line = format!("FirewireGuid: 0x{}", hex::encode_upper(guid));
    let existing = fs::read_to_string(&sysinfo_path).unwrap_or_default();

    let mut replaced = false;
    let mut out_lines = Vec::new();
    for line in existing.lines() {
        let is_guid = line
            .split_once(':')
            .map(|(k, _)| k.trim().eq_ignore_ascii_case("FirewireGuid"))
            .unwrap_or(false);
        if is_guid {
            if !replaced {
                out_lines.push(guid_line.clone());
                replaced = true;
            }
        } else {
            out_lines.push(line.to_string());
        }
    }
    if !replaced {
        out_lines.push(guid_line);
    }

    let mut content = out_lines.join("\n");
    content.push('\n');

    let tmp_path = device_dir.join(".SysInfo.tmp");
    {
        let mut f = fs::File::create(&tmp_path)?;
        f.write_all(content.as_bytes())?;
        f.sync_all()?;
    }
    fs::rename(&tmp_path, &sysinfo_path)?;
    Ok(())
}

fn gf_mul(mut a: u8, mut b: u8) -> u8 {
    let mut acc = 0u8;
    for _ in 0..8 {
        if (b & 1) != 0 {
            acc ^= a;
        }
        let hi = a & 0x80;
        a <<= 1;
        if hi != 0 {
            a ^= 0x1b;
        }
        b >>= 1;
    }
    acc
}

fn gf_inv(a: u8) -> u8 {
    if a == 0 {
        return 0;
    }
    let mut acc = 1u8;
    let mut base = a;
    let mut exp = 254u8;
    while exp > 0 {
        if (exp & 1) != 0 {
            acc = gf_mul(acc, base);
        }
        base = gf_mul(base, base);
        exp >>= 1;
    }
    acc
}

fn build_sbox_pair() -> ([u8; 256], [u8; 256]) {
    let mut sbox = [0u8; 256];
    let mut inv = [0u8; 256];
    for x in 0..256usize {
        let inv_x = gf_inv(x as u8);
        let s = inv_x
            ^ inv_x.rotate_left(1)
            ^ inv_x.rotate_left(2)
            ^ inv_x.rotate_left(3)
            ^ inv_x.rotate_left(4)
            ^ 0x63;
        sbox[x] = s;
        inv[s as usize] = x as u8;
    }
    (sbox, inv)
}

fn gcd_u32(mut a: u32, mut b: u32) -> u32 {
    while b != 0 {
        let r = a % b;
        a = b;
        b = r;
    }
    a
}

pub fn derive_hash58_key(guid: &[u8; 8]) -> [u8; 20] {
    let (sbox, inv) = build_sbox_pair();
    let mut derived = [0u8; 16];
    for i in 0..4 {
        let a = u32::from(guid[2 * i]);
        let b = u32::from(guid[2 * i + 1]);
        let val = if a == 0 || b == 0 {
            1
        } else {
            (a * b) / gcd_u32(a, b)
        };
        let hi = ((val >> 8) & 0xff) as usize;
        let lo = (val & 0xff) as usize;
        derived[i * 4] = sbox[hi];
        derived[i * 4 + 1] = inv[hi];
        derived[i * 4 + 2] = sbox[lo];
        derived[i * 4 + 3] = inv[lo];
    }

    let mut hasher = Sha1::new();
    hasher.update(HASH58_SEED);
    hasher.update(derived);
    hasher.finalize().into()
}

/// Sign an iTunesDB `mhbd` buffer in-place for Classic 6G/6.5G/7G (`hashing_scheme = 1`).
pub fn sign_itunesdb_hash58(buf: &mut [u8], mode: SigningMode) -> Result<(), MusicSyncError> {
    if buf.len() < 0x6c || &buf[0..4] != b"mhbd" {
        return Err(MusicSyncError::InvalidDatabase(
            "Buffer is not a valid mhbd header for hash58 signing".to_string(),
        ));
    }
    // mhbd+0x30: hashing_scheme = 1 (HASH58)
    buf[0x30..0x32].copy_from_slice(&1u16.to_le_bytes());

    match mode {
        SigningMode::ZeroForQemu => {
            buf[0x58..0x6c].fill(0);
            Ok(())
        }
        SigningMode::FirewireGuid(guid) => {
            let mut normalized = buf.to_vec();
            // Zero db_id (0x18..0x20), unk0x32 (0x32..0x46), and hash58 (0x58..0x6c).
            normalized[0x18..0x20].fill(0);
            normalized[0x32..0x46].fill(0);
            normalized[0x58..0x6c].fill(0);

            let key = derive_hash58_key(&guid);
            let mut mac = <HmacSha1 as Mac>::new_from_slice(&key)
                .map_err(|e| MusicSyncError::InvalidDatabase(e.to_string()))?;
            mac.update(&normalized);
            let digest: [u8; 20] = mac.finalize().into_bytes().into();
            buf[0x58..0x6c].copy_from_slice(&digest);
            Ok(())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[test]
    fn hash58_matches_golden_vector() {
        let guid = parse_firewire_guid("0x000a-2700-1234-5678").unwrap();
        assert_eq!(
            hex::encode(derive_hash58_key(&guid)),
            "3731e4392413766b9ebda282aa45c50775668ab7"
        );

        let mut mhbd = vec![0u8; 244];
        mhbd[0..4].copy_from_slice(b"mhbd");
        mhbd[0x04..0x08].copy_from_slice(&244u32.to_le_bytes());
        mhbd[0x08..0x0c].copy_from_slice(&244u32.to_le_bytes());
        mhbd[0x10..0x14].copy_from_slice(&0x20u32.to_le_bytes());
        mhbd[0x18..0x20].copy_from_slice(&0x123456789abcdef0u64.to_le_bytes());

        sign_itunesdb_hash58(&mut mhbd, SigningMode::FirewireGuid(guid)).unwrap();
        assert_eq!(u16::from_le_bytes([mhbd[0x30], mhbd[0x31]]), 1);
        assert_eq!(
            hex::encode(&mhbd[0x58..0x6c]),
            "9862c6fb10c1198ff54184f2e32dd1df1b2906ab"
        );

        sign_itunesdb_hash58(&mut mhbd, SigningMode::ZeroForQemu).unwrap();
        assert_eq!(u16::from_le_bytes([mhbd[0x30], mhbd[0x31]]), 1);
        assert!(mhbd[0x58..0x6c].iter().all(|&b| b == 0));
    }

    #[test]
    fn sysinfo_and_sysinfo_extended_roundtrip() {
        let dir = tempdir().unwrap();
        let dev = dir.path().join("iPod_Control").join("Device");
        fs::create_dir_all(&dev).unwrap();
        fs::write(
            dev.join("SysInfoExtended"),
            "<?xml version=\"1.0\"?><plist><dict><key>FireWireGUID</key>\n<string>000A270012345678</string></dict></plist>",
        )
        .unwrap();

        let found = read_firewire_guid_from_ipod(dir.path()).unwrap();
        assert_eq!(found, ("000A270012345678".to_string(), "SysInfoExtended".to_string()));

        fs::write(dev.join("SysInfo"), "ModelNumStr: MC297\nBoardHwName: iPod\n").unwrap();
        let new_guid = parse_firewire_guid("000A2700AABBCCDD").unwrap();
        write_sysinfo_guid(dir.path(), &new_guid).unwrap();

        let text = fs::read_to_string(dev.join("SysInfo")).unwrap();
        assert!(text.contains("ModelNumStr: MC297"));
        assert!(text.contains("FirewireGuid: 0x000A2700AABBCCDD"));

        let reread = read_firewire_guid_from_ipod(dir.path()).unwrap();
        assert_eq!(reread, ("000A2700AABBCCDD".to_string(), "SysInfo".to_string()));
    }
}
