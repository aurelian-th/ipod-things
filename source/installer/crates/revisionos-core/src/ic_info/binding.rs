// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/binding.py.

use aes::{
    cipher::{BlockDecrypt, BlockEncrypt, KeyInit},
    Aes128,
};
use md5::{Digest as _, Md5};
use sha1::Sha1;

use super::{
    cipher::TableCipher,
    derivation::{mix_byte, next_word},
    tables::DEVICE,
    IcInfoError,
};

const BINDING_TABLES: &[u8; 42_496] = include_bytes!("data/binding_tables.bin");
const SHIFT: [usize; 16] = [0, 5, 10, 15, 4, 9, 14, 3, 8, 13, 2, 7, 12, 1, 6, 11];
const PREFIX: [u8; 17] = [
    0x5b, 0x53, 0xba, 0xe2, 0xa6, 0x6f, 0x01, 0x67, 0x73, 0x29, 0x10, 0xc5, 0x20, 0x99, 0xb7, 0x33,
    0x81,
];
const SUFFIX: [u8; 12] = [
    0x54, 0xda, 0x7b, 0x97, 0xe1, 0xf9, 0x0e, 0xc3, 0xae, 0x64, 0x6e, 0x3a,
];

fn mixing_word(idx: usize) -> u32 {
    let off = 40_960 + idx * 4;
    u32::from_be_bytes([
        BINDING_TABLES[off],
        BINDING_TABLES[off + 1],
        BINDING_TABLES[off + 2],
        BINDING_TABLES[off + 3],
    ])
}

fn fixed_transform(value: &[u8; 16]) -> [u8; 16] {
    let tables = &BINDING_TABLES[..40_960];
    let mut state = *value;
    for round_index in 0..9 {
        let mut next = [0u8; 16];
        for column in 0..4 {
            let mut word = 0u32;
            for row in 0..4 {
                let position = column * 4 + row;
                let substituted = tables[round_index * 4096 + position * 256 + state[SHIFT[position]] as usize];
                word ^= mixing_word(substituted as usize).rotate_right((row * 8) as u32);
            }
            next[column * 4..column * 4 + 4].copy_from_slice(&word.to_be_bytes());
        }
        state = next;
    }
    let mut out = [0u8; 16];
    for position in 0..16 {
        out[position] = tables[9 * 4096 + position * 256 + state[SHIFT[position]] as usize];
    }
    out
}

pub fn derive_device_key(
    guid: &[u8; 8],
    account: u32,
    key: u32,
    account_version: u32,
    kind: u32,
) -> Result<[u8; 16], IcInfoError> {
    if (account_version & 0x00ff_00ff) != 0x0001_0001 {
        return Err(IcInfoError::Invalid(
            "Unsupported IC-Info account-version binding",
        ));
    }
    let mut identity = [0u8; 16];
    identity[..8].copy_from_slice(guid);
    identity[8..12].copy_from_slice(&key.to_be_bytes());
    identity[12..16].copy_from_slice(&account.to_be_bytes());

    match kind {
        1 => {
            let mut hasher = Sha1::new();
            hasher.update(PREFIX);
            hasher.update(identity);
            hasher.update(SUFFIX);
            let digest = hasher.finalize();
            let first16: [u8; 16] = digest[..16].try_into().unwrap();
            let transformed = fixed_transform(&first16);
            let w0 = next_word(u16::from_be_bytes([digest[16], digest[17]])).to_be_bytes();
            let w1 = next_word(u16::from_be_bytes([digest[18], digest[19]])).to_be_bytes();
            let generated = [w0[0], w0[1], w0[2], w0[3], w1[0], w1[1], w1[2], w1[3]];
            let mut output = [0u8; 16];
            for position in 0..16 {
                let mut val = 0u8;
                for (index, &left) in generated.iter().enumerate() {
                    val ^= mix_byte(left, transformed[(position + index) & 7]);
                }
                output[position] = val.wrapping_mul(239).wrapping_add(154);
            }
            Ok(output)
        }
        0 => {
            let transformed = fixed_transform(&identity);
            let first = &BINDING_TABLES[41_984..42_240];
            let second = &BINDING_TABLES[42_240..42_496];
            let mut expanded = [0u8; 32];
            for (i, &v) in transformed.iter().enumerate() {
                expanded[i * 2] = first[v as usize];
                expanded[i * 2 + 1] = second[v as usize];
            }
            let w0 = next_word(u16::from_be_bytes([transformed[0], transformed[1]])).to_be_bytes();
            let w1 = next_word(u16::from_be_bytes([transformed[2], transformed[3]])).to_be_bytes();
            let mut tail = [0u8; 32];
            let mut ti = 0;
            for column in 0..4 {
                for &idx in &[column * 4, column * 4 + 2, column * 4 + 1, column * 4 + 3] {
                    let v = transformed[idx] as usize;
                    tail[ti] = first[v];
                    tail[ti + 1] = second[v];
                    ti += 2;
                }
            }
            let mut md5 = Md5::new();
            md5.update(w0);
            md5.update(w1);
            md5.update(&expanded[8..]);
            md5.update(tail);
            let digest: [u8; 16] = md5.finalize().into();
            let mut output = [0u8; 16];
            for (o, &v) in output.iter_mut().zip(digest.iter()) {
                *o = v.wrapping_mul(239).wrapping_add(154);
            }
            Ok(output)
        }
        _ => Err(IcInfoError::Invalid(
            "This IC-Info kind has no evidenced final device-key transform",
        )),
    }
}

pub fn aes_ecb_encrypt(key: &[u8; 16], block: &[u8; 16]) -> [u8; 16] {
    let cipher = Aes128::new_from_slice(key).unwrap();
    let mut buf = (*block).into();
    cipher.encrypt_block(&mut buf);
    buf.into()
}

pub fn aes_ecb_decrypt(key: &[u8; 16], block: &[u8; 16]) -> [u8; 16] {
    let cipher = Aes128::new_from_slice(key).unwrap();
    let mut buf = (*block).into();
    cipher.decrypt_block(&mut buf);
    buf.into()
}

pub fn unwrap_value(
    value: &[u8; 16],
    session: &[u8; 16],
    guid: &[u8; 8],
    account: u32,
    key: u32,
    account_version: u32,
    kind: u32,
) -> Result<[u8; 16], IcInfoError> {
    let dev_key = derive_device_key(guid, account, key, account_version, kind)?;
    let cipher = TableCipher::new(&DEVICE, &dev_key)?;
    let inner = if (account_version & 0x100) != 0 {
        aes_ecb_decrypt(session, value)
    } else {
        *value
    };
    Ok(cipher.encrypt(&inner))
}

pub fn wrap_value(
    value: &[u8; 16],
    session: &[u8; 16],
    guid: &[u8; 8],
    account: u32,
    key: u32,
    account_version: u32,
    kind: u32,
) -> Result<[u8; 16], IcInfoError> {
    let dev_key = derive_device_key(guid, account, key, account_version, kind)?;
    let cipher = TableCipher::new(&DEVICE, &dev_key)?;
    let inner = cipher.decrypt(value);
    Ok(if (account_version & 0x100) != 0 {
        aes_ecb_encrypt(session, &inner)
    } else {
        inner
    })
}

pub fn rebind_value(
    value: &[u8; 16],
    session: &[u8; 16],
    source_guid: &[u8; 8],
    destination_guid: &[u8; 8],
    account: u32,
    key: u32,
    account_version: u32,
    kind: u32,
) -> Result<[u8; 16], IcInfoError> {
    let final_key = unwrap_value(value, session, source_guid, account, key, account_version, kind)?;
    let rebound = wrap_value(
        &final_key,
        session,
        destination_guid,
        account,
        key,
        account_version,
        kind,
    )?;
    let checked = unwrap_value(
        &rebound,
        session,
        destination_guid,
        account,
        key,
        account_version,
        kind,
    )?;
    if checked != final_key {
        return Err(IcInfoError::Invalid("IC-Info final-key verification failed"));
    }
    Ok(rebound)
}
