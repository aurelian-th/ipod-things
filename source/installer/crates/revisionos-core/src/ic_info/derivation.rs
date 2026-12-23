// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/derivation.py.

const DERIVATION_WORDS: &[u8; 65536 * 4] = include_bytes!("data/derivation_words.bin");

pub fn next_word(seed: u16) -> u32 {
    let raw_seed = seed.wrapping_mul(0x8945).wrapping_add(0xe16b) as usize;
    let off = raw_seed * 4;
    let raw = u32::from_le_bytes([
        DERIVATION_WORDS[off],
        DERIVATION_WORDS[off + 1],
        DERIVATION_WORDS[off + 2],
        DERIVATION_WORDS[off + 3],
    ]);
    raw.wrapping_mul(0xd6dd_f37f).wrapping_add(0x5c2c_d6ff)
}

pub fn mix_byte(mut left: u8, mut right: u8) -> u8 {
    let mut result = 0u8;
    for _ in 0..8 {
        if (right & 1) != 0 {
            result ^= left;
        }
        let hi = (left & 0x80) != 0;
        left <<= 1;
        if hi {
            left ^= 0x1b;
        }
        right >>= 1;
    }
    result
}
