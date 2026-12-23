// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/cipher.py.

use super::IcInfoError;

pub struct CipherTables {
    pub key_input: [u8; 256],
    pub key_substitution: [u8; 256],
    pub key_round_substitution: [u8; 2560],
    pub input: [u8; 256],
    pub output: [u8; 256],
    pub final_substitution: [u8; 256],
    pub rounds: [u32; 256],
    pub shift: [usize; 16],
    pub key_mixing: Option<&'static [u32; 256]>,
    pub reverse_schedule: bool,
}

fn inverse_perm(table: &[u8; 256]) -> Result<[u8; 256], IcInfoError> {
    let mut seen = [false; 256];
    let mut inv = [0u8; 256];
    for (src, &dst) in table.iter().enumerate() {
        if seen[dst as usize] {
            return Err(IcInfoError::Invalid("Invalid cipher permutation"));
        }
        seen[dst as usize] = true;
        inv[dst as usize] = src as u8;
    }
    Ok(inv)
}

pub struct TableCipher {
    tables: &'static CipherTables,
    input_inverse: [u8; 256],
    output_inverse: [u8; 256],
    final_inverse: [u8; 256],
    round_sub_inverse: [u8; 256],
    mix_inverse: [u32; 32],
    mix_origin: u32,
    keys: [[u8; 16]; 11],
}

impl TableCipher {
    pub fn new(tables: &'static CipherTables, key: &[u8; 16]) -> Result<Self, IcInfoError> {
        let input_inverse = inverse_perm(&tables.input)?;
        let output_inverse = inverse_perm(&tables.output)?;
        let final_inverse = inverse_perm(&tables.final_substitution)?;

        let mut round_top = [0u8; 256];
        for (i, &w) in tables.rounds.iter().enumerate() {
            round_top[i] = (w >> 24) as u8;
        }
        let round_sub_inverse = inverse_perm(&round_top)?;
        let (mix_inverse, mix_origin) = compute_inverse_matrix(&tables.rounds, &round_sub_inverse)?;

        let mut expanded = [0u8; 176];
        for (i, &b) in key.iter().enumerate() {
            expanded[i] = tables.key_input[b as usize];
        }
        for round_index in 0..10 {
            let prev_off = round_index * 16;
            let cur_off = (round_index + 1) * 16;
            expanded[cur_off] = expanded[prev_off]
                ^ tables.key_round_substitution[round_index * 256 + expanded[prev_off + 13] as usize];
            for index in 1..4 {
                expanded[cur_off + index] = expanded[prev_off + index]
                    ^ tables.key_substitution[expanded[prev_off + 12 + ((index + 1) % 4)] as usize];
            }
            for index in 4..16 {
                expanded[cur_off + index] = expanded[prev_off + index] ^ expanded[cur_off + index - 4];
            }
        }
        if let Some(key_mixing) = tables.key_mixing {
            for offset in (16..160).step_by(4) {
                let mut value = 0u32;
                for row in 0..4 {
                    value ^= key_mixing[expanded[offset + row] as usize].rotate_right((row * 8) as u32);
                }
                expanded[offset..offset + 4].copy_from_slice(&value.to_be_bytes());
            }
        }
        let mut keys = [[0u8; 16]; 11];
        for (i, slot) in keys.iter_mut().enumerate() {
            let src = if tables.reverse_schedule { (10 - i) * 16 } else { i * 16 };
            slot.copy_from_slice(&expanded[src..src + 16]);
        }

        Ok(Self {
            tables,
            input_inverse,
            output_inverse,
            final_inverse,
            round_sub_inverse,
            mix_inverse,
            mix_origin,
            keys,
        })
    }

    pub fn encode_input(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut out = [0u8; 16];
        for (o, &b) in out.iter_mut().zip(data.iter()) {
            *o = self.tables.input[b as usize];
        }
        out
    }

    pub fn decode_input(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut out = [0u8; 16];
        for (o, &b) in out.iter_mut().zip(data.iter()) {
            *o = self.input_inverse[b as usize];
        }
        out
    }

    pub fn encode_output(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut out = [0u8; 16];
        for (o, &b) in out.iter_mut().zip(data.iter()) {
            *o = self.tables.output[b as usize];
        }
        out
    }

    pub fn decode_output(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut out = [0u8; 16];
        for (o, &b) in out.iter_mut().zip(data.iter()) {
            *o = self.output_inverse[b as usize];
        }
        out
    }

    pub fn encrypt_internal(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut state = [0u8; 16];
        for i in 0..16 {
            state[i] = data[i] ^ self.keys[0][i];
        }
        for round_index in 1..10 {
            let mut next = [0u8; 16];
            for column in 0..4 {
                let off = column * 4;
                let mut value = u32::from_be_bytes([
                    self.keys[round_index][off],
                    self.keys[round_index][off + 1],
                    self.keys[round_index][off + 2],
                    self.keys[round_index][off + 3],
                ]);
                for row in 0..4 {
                    let s = state[self.tables.shift[off + row]] as usize;
                    value ^= self.tables.rounds[s].rotate_right((row * 8) as u32);
                }
                next[off..off + 4].copy_from_slice(&value.to_be_bytes());
            }
            state = next;
        }
        let mut out = [0u8; 16];
        for i in 0..16 {
            out[i] = self.tables.final_substitution[state[self.tables.shift[i]] as usize]
                ^ self.keys[10][i];
        }
        out
    }

    pub fn decrypt_internal(&self, data: &[u8; 16]) -> [u8; 16] {
        let mut state = [0u8; 16];
        for (output, &source) in self.tables.shift.iter().enumerate() {
            state[source] = self.final_inverse[(data[output] ^ self.keys[10][output]) as usize];
        }
        for round_index in (1..10).rev() {
            let mut prev = [0u8; 16];
            for column in 0..4 {
                let off = column * 4;
                let st = u32::from_be_bytes([
                    state[off],
                    state[off + 1],
                    state[off + 2],
                    state[off + 3],
                ]);
                let rk = u32::from_be_bytes([
                    self.keys[round_index][off],
                    self.keys[round_index][off + 1],
                    self.keys[round_index][off + 2],
                    self.keys[round_index][off + 3],
                ]);
                let value = st ^ rk ^ self.mix_origin;
                let mut decoded = 0u32;
                for (bit, &row_mask) in self.mix_inverse.iter().enumerate() {
                    if ((row_mask & value).count_ones() & 1) != 0 {
                        decoded |= 1u32 << bit;
                    }
                }
                for row in 0..4 {
                    prev[self.tables.shift[off + row]] =
                        self.round_sub_inverse[((decoded >> (row * 8)) & 0xff) as usize];
                }
            }
            state = prev;
        }
        let mut out = [0u8; 16];
        for i in 0..16 {
            out[i] = state[i] ^ self.keys[0][i];
        }
        out
    }

    pub fn encrypt(&self, data: &[u8; 16]) -> [u8; 16] {
        self.encode_output(&self.encrypt_internal(&self.encode_input(data)))
    }

    pub fn decrypt(&self, data: &[u8; 16]) -> [u8; 16] {
        self.decode_input(&self.decrypt_internal(&self.decode_output(data)))
    }
}

fn compute_inverse_matrix(
    table: &[u32; 256],
    inverse: &[u8; 256],
) -> Result<([u32; 32], u32), IcInfoError> {
    let origin = table[inverse[0] as usize];
    let affine = origin ^ origin.rotate_right(8) ^ origin.rotate_right(16) ^ origin.rotate_right(24);
    let mut columns = [0u32; 32];
    for row in 0..4 {
        for bit in 0..8 {
            columns[row * 8 + bit] =
                (table[inverse[1usize << bit] as usize] ^ origin).rotate_right((row * 8) as u32);
        }
    }
    for value in 0usize..256 {
        let mut linear = 0u32;
        for bit in 0..8 {
            if (value & (1 << bit)) != 0 {
                linear ^= columns[bit];
            }
        }
        if linear != (table[inverse[value] as usize] ^ origin) {
            return Err(IcInfoError::Invalid("Cipher mixing table is not linear"));
        }
    }
    let mut rows = [0u64; 32];
    for bit in 0..32 {
        let mut r = 1u64 << (32 + bit);
        for (index, &col) in columns.iter().enumerate() {
            if ((col >> bit) & 1) != 0 {
                r |= 1u64 << index;
            }
        }
        rows[bit] = r;
    }
    for bit in 0..32 {
        let pivot = (bit..32)
            .find(|&idx| (rows[idx] & (1u64 << bit)) != 0)
            .ok_or(IcInfoError::Invalid("Cipher mixing matrix is singular"))?;
        rows.swap(bit, pivot);
        let p = rows[bit];
        for (idx, row) in rows.iter_mut().enumerate() {
            if idx != bit && (*row & (1u64 << bit)) != 0 {
                *row ^= p;
            }
        }
    }
    let mut inv = [0u32; 32];
    for (i, &r) in rows.iter().enumerate() {
        inv[i] = (r >> 32) as u32;
    }
    Ok((inv, affine))
}
