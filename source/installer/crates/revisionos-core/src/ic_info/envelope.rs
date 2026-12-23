// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/envelope.py.

use md5::{Digest, Md5};

use super::{
    cipher::TableCipher,
    tables::{AUTH, BODY},
    IcInfoError,
};

pub const MAX_ENVELOPE_BYTES: usize = 0x80000;
pub const VERSION_CLASSIC: u32 = 0x0006_0002;
pub const VERSION_NANO5: u32 = 0x0006_0003;

const IV: [u8; 16] = [
    0x16, 0xb8, 0xc8, 0x43, 0x0c, 0xce, 0x4e, 0xe8, 0xd4, 0x48, 0x72, 0xfd, 0x98, 0xbd, 0xd7, 0x37,
];

fn identity_material(guid: &[u8; 8]) -> ([u8; 16], [u8; 16]) {
    let mut auth_key = [0u8; 16];
    let mut body_key = [0u8; 16];
    for index in 0..16 {
        let value = ((index as u64) << 8) | (guid[index % 8] as u64);
        auth_key[index] = (205 * ((34835 * value + 142_695_406) % 65_014) + 205) as u8;
        body_key[index] = (185 * ((15280 * value + 125_213_766) % 63_140) + 210) as u8;
    }
    (auth_key, body_key)
}

fn backing_length(backing: &[u8]) -> Result<usize, IcInfoError> {
    if backing.len() < 32
        || backing[..12] != [0u8; 12]
        || &backing[16..20] != b"sean"
    {
        return Err(IcInfoError::Invalid(
            "The decoded authorization store has an invalid root",
        ));
    }
    let body_len = u32::from_be_bytes([backing[12], backing[13], backing[14], backing[15]]) as usize;
    let total = body_len.saturating_add(12);
    if total < 32 || total > backing.len() {
        return Err(IcInfoError::Invalid(
            "The decoded authorization store has an invalid length",
        ));
    }
    Ok(total)
}

fn ct_eq(a: &[u8; 16], b: &[u8]) -> bool {
    if b.len() != 16 {
        return false;
    }
    let mut diff = 0u8;
    for (&x, &y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}

pub fn decode_envelope(blob: &[u8], guid: &[u8; 8]) -> Result<(u32, Vec<u8>), IcInfoError> {
    if !(52..=MAX_ENVELOPE_BYTES).contains(&blob.len()) || (blob.len() - 20) % 16 != 0 {
        return Err(IcInfoError::Invalid("Invalid IC-Info envelope size"));
    }
    let version = u32::from_be_bytes([blob[0], blob[1], blob[2], blob[3]]);
    if version != VERSION_CLASSIC && version != VERSION_NANO5 {
        return Err(IcInfoError::Invalid("Unsupported IC-Info envelope version"));
    }
    let (auth_key, body_key) = identity_material(guid);
    let mac_input: [u8; 16] = Md5::digest(&blob[..blob.len() - 16]).into();
    let expected = TableCipher::new(&AUTH, &auth_key)?.encrypt(&mac_input);
    if !ct_eq(&expected, &blob[blob.len() - 16..]) {
        return Err(IcInfoError::AuthFailed);
    }

    let cipher = TableCipher::new(&BODY, &body_key)?;
    let mut chain = IV;
    let mut result = Vec::with_capacity(blob.len() - 20);
    for chunk in blob[4..blob.len() - 16].chunks_exact(16) {
        let block: [u8; 16] = chunk.try_into().unwrap();
        let encrypted = cipher.decode_output(&block);
        let plain = cipher.decrypt_internal(&encrypted);
        let mut xored = [0u8; 16];
        for i in 0..16 {
            xored[i] = plain[i] ^ chain[i];
        }
        let decoded = cipher.decode_input(&xored);
        for b in decoded {
            result.push(b.wrapping_mul(157));
        }
        chain = encrypted;
    }

    let len = backing_length(&result)?;
    if result.len() - len >= 16 || result[len..].iter().any(|&b| b != 0) {
        return Err(IcInfoError::Invalid("Invalid IC-Info envelope padding"));
    }
    result.truncate(len);
    Ok((version, result))
}

pub fn encode_envelope(backing: &[u8], guid: &[u8; 8], version: u32) -> Result<Vec<u8>, IcInfoError> {
    if version != VERSION_CLASSIC && version != VERSION_NANO5 {
        return Err(IcInfoError::Invalid("Unsupported IC-Info envelope version"));
    }
    if backing_length(backing)? != backing.len() {
        return Err(IcInfoError::Invalid(
            "The authorization tree has trailing bytes",
        ));
    }
    let padded_len = (backing.len() + 15) & !15;
    if padded_len + 20 > MAX_ENVELOPE_BYTES {
        return Err(IcInfoError::Invalid("IC-Info envelope exceeds its size limit"));
    }

    let (auth_key, body_key) = identity_material(guid);
    let cipher = TableCipher::new(&BODY, &body_key)?;
    let mut result = Vec::with_capacity(padded_len + 20);
    result.extend_from_slice(&version.to_be_bytes());

    let mut chain = IV;
    for offset in (0..padded_len).step_by(16) {
        let mut block = [0u8; 16];
        for i in 0..16 {
            let b = backing.get(offset + i).copied().unwrap_or(0);
            block[i] = b.wrapping_mul(181);
        }
        let plain = cipher.encode_input(&block);
        let mut xored = [0u8; 16];
        for i in 0..16 {
            xored[i] = plain[i] ^ chain[i];
        }
        chain = cipher.encrypt_internal(&xored);
        result.extend_from_slice(&cipher.encode_output(&chain));
    }

    let mac_input: [u8; 16] = Md5::digest(&result).into();
    let mac = TableCipher::new(&AUTH, &auth_key)?.encrypt(&mac_input);
    result.extend_from_slice(&mac);
    Ok(result)
}
