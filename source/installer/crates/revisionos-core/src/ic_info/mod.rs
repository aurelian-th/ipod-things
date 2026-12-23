// SPDX-License-Identifier: GPL-3.0-only
//! Native IC-Info.sidb device re-binding and account/key merging for Click Wheel games.
//!
//! Ported from iOpenPod (GPL-3.0) `src/iPodDB/ic_info/`.

mod binding;
mod cipher;
mod derivation;
mod envelope;
mod merge;
mod records;
mod sessions;
mod tables;
mod transfer;

pub use envelope::{decode_envelope, encode_envelope, VERSION_CLASSIC, VERSION_NANO5};
pub use transfer::{prepare_transfer, TransferResult};

use thiserror::Error;

/// Default updater family for iPod Classic 7G (RetailOS 2.0.5).
/// Classic 6G (24), 6.5G (33), 7G 2.0.4 (35), and 7G 2.0.5 (38) all share the
/// same Classic RSA session key group and 0x00060002 envelope format.
pub const CLASSIC_7G_FAMILY: u32 = 38;

/// Well-known FireWire GUID of the Classic 6.5 preservation IC-Info.sidb source.
pub const PRESERVATION_CLASSIC65_GUID: [u8; 8] = [0x00, 0x0a, 0x27, 0x00, 0x13, 0x8a, 0x42, 0x2d];

#[derive(Debug, Error)]
pub enum IcInfoError {
    #[error("{0}")]
    Invalid(&'static str),
    #[error("IC-Info authentication failed for the supplied device GUID")]
    AuthFailed,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct IcInfoSummary {
    pub version: u32,
    pub account_count: usize,
    pub key_count: usize,
}

/// Authenticate and inspect an IC-Info.sidb blob against a specific 8-byte FireWire GUID.
pub fn inspect_ic_info(blob: &[u8], guid: &[u8; 8]) -> Result<IcInfoSummary, IcInfoError> {
    let (version, backing) = decode_envelope(blob, guid)?;
    let root = records::parse_records(&backing)?;
    let store = records::inspect_store(root, guid)?;
    let key_count = store.accounts.iter().map(|a| a.keys.len()).sum();
    Ok(IcInfoSummary {
        version,
        account_count: store.accounts.len(),
        key_count,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::ic_info::binding::wrap_value;
    use crate::ic_info::records::{write_records, Record};
    use crate::ic_info::sessions::encode_session;

    fn make_synthetic_store(guid: [u8; 8], accounts: &[(u32, u32, [u8; 16], &[(u32, u32, [u8; 16])])]) -> Vec<u8> {
        let mut group_children = vec![Record {
            tag: *b"head",
            identifier: 0,
            reserved: 0,
            payload: vec![],
            children: vec![Record {
                tag: *b"guid",
                identifier: 1,
                reserved: 0,
                payload: guid.to_vec(),
                children: vec![],
            }],
        }];
        for &(acc_id, acc_ver, session, keys) in accounts {
            let enc_session = encode_session(&session, 33).unwrap();
            let mut user_children = vec![
                Record {
                    tag: *b"vers",
                    identifier: 1,
                    reserved: 0,
                    payload: acc_ver.to_be_bytes().to_vec(),
                    children: vec![],
                },
                Record {
                    tag: *b"sess",
                    identifier: 1,
                    reserved: 0,
                    payload: enc_session,
                    children: vec![],
                },
            ];
            for &(key_id, kind, final_key) in keys {
                let wrapped = wrap_value(&final_key, &session, &guid, acc_id, key_id, acc_ver, kind).unwrap();
                user_children.push(Record {
                    tag: *b"key ",
                    identifier: key_id,
                    reserved: 0,
                    payload: vec![],
                    children: vec![
                        Record {
                            tag: *b"type",
                            identifier: 1,
                            reserved: 0,
                            payload: kind.to_be_bytes().to_vec(),
                            children: vec![],
                        },
                        Record {
                            tag: *b"valu",
                            identifier: 1,
                            reserved: 0,
                            payload: wrapped.to_vec(),
                            children: vec![],
                        },
                        Record {
                            tag: *b"sign",
                            identifier: 1,
                            reserved: 0,
                            payload: vec![],
                            children: vec![],
                        },
                    ],
                });
            }
            group_children.push(Record {
                tag: *b"user",
                identifier: acc_id,
                reserved: 0,
                payload: vec![],
                children: user_children,
            });
        }
        let root = Record {
            tag: *b"sean",
            identifier: 0,
            reserved: 0,
            payload: vec![],
            children: vec![Record {
                tag: *b"grup",
                identifier: 0,
                reserved: 0,
                payload: vec![],
                children: group_children,
            }],
        };
        let backing = write_records(&root).unwrap();
        encode_envelope(&backing, &guid, VERSION_CLASSIC).unwrap()
    }

    #[test]
    fn rebind_fresh_ipod_and_merge_existing() {
        let src_guid = [0x00, 0x0a, 0x27, 0x00, 0x13, 0x8a, 0x42, 0x2d];
        let dst_guid = [0x00, 0x0a, 0x27, 0x00, 0x99, 0x88, 0x77, 0x66];
        let sess_a = [0x11u8; 16];
        let sess_b = [0x22u8; 16];
        let k0 = [0xaa; 16];
        let k1 = [0xbb; 16];
        let k_existing = [0xcc; 16];

        let src_blob = make_synthetic_store(
            src_guid,
            &[(42, 0x0001_0101, sess_a, &[(1, 0, k0), (2, 1, k1)])],
        );

        // 1. Fresh iPod that never had games (existing = None)
        let fresh = prepare_transfer(&src_blob, &src_guid, &dst_guid, CLASSIC_7G_FAMILY, None).unwrap();
        assert_eq!(fresh.added_keys, 2);
        assert_eq!(fresh.replaced_keys, 0);
        let summary = inspect_ic_info(&fresh.data, &dst_guid).unwrap();
        assert_eq!(summary.account_count, 1);
        assert_eq!(summary.key_count, 2);

        // Wrong GUID must fail authentication
        assert!(matches!(inspect_ic_info(&fresh.data, &src_guid), Err(IcInfoError::AuthFailed)));

        // 2. Existing iPod with a different account and a shared account with different session
        let existing_blob = make_synthetic_store(
            dst_guid,
            &[
                (42, 0x0001_0101, sess_b, &[(9, 1, k_existing)]),
                (99, 0x0001_0101, sess_b, &[(1, 0, k_existing)]),
            ],
        );
        let merged = prepare_transfer(
            &src_blob,
            &src_guid,
            &dst_guid,
            CLASSIC_7G_FAMILY,
            Some(&existing_blob),
        )
        .unwrap();
        assert_eq!(merged.added_keys, 2);
        assert_eq!(merged.replaced_keys, 0);
        let merged_summary = inspect_ic_info(&merged.data, &dst_guid).unwrap();
        assert_eq!(merged_summary.account_count, 2);
        assert_eq!(merged_summary.key_count, 4);

        // 3. Re-running the same transfer is a no-op and preserves exact bytes
        let repeat = prepare_transfer(
            &src_blob,
            &src_guid,
            &dst_guid,
            CLASSIC_7G_FAMILY,
            Some(&merged.data),
        )
        .unwrap();
        assert_eq!(repeat.added_keys, 0);
        assert_eq!(repeat.replaced_keys, 0);
        assert_eq!(repeat.unchanged_keys, 2);
        assert_eq!(repeat.data, merged.data);
    }

    #[test]
    fn matches_reference_vectors_bit_for_bit() {
        use crate::ic_info::binding::derive_device_key;
        use crate::ic_info::derivation::{mix_byte, next_word};

        assert_eq!(next_word(0x1234), 0xe001_99de);
        assert_eq!(next_word(0xabcd), 0x7da0_28a1);
        assert_eq!(mix_byte(0x57, 0x83), 0xc1);

        let guid = PRESERVATION_CLASSIC65_GUID;
        assert_eq!(
            hex::encode(derive_device_key(&guid, 42, 7, 0x0001_0101, 0).unwrap()),
            "8e8980eeeb0588d662abbe36d51fef90"
        );
        assert_eq!(
            hex::encode(derive_device_key(&guid, 42, 7, 0x0001_0101, 1).unwrap()),
            "c4292760c3d6f362c4292760c3d6f362"
        );

        let backing = hex::decode(
            "000000000000000000000000000000587365616e000000000000000100000000000000446772757000000000000000010000000000000030686561640000000000000001000000000000001c67756964000000010000000000000000000a2700138a422d"
        ).unwrap();
        let expected_blob = hex::decode(
            "00060002964ad66f85a7f81ef412f992b111ae574ad7f033a7d1502f84474f776770a45b08c09cfb2afe196eb1c623a08dc6e68ed4b60455016ae26572e869c442f755347b5158c67051687bf64ba3e6748fa42916e32eace06104b92dc34e74495acae6759b63de1afe2281c56b27c597046c3f15f4f7fe9bae12eceb7e401db3d439a5"
        ).unwrap();

        let encoded = encode_envelope(&backing, &guid, VERSION_CLASSIC).unwrap();
        assert_eq!(encoded, expected_blob);
        let (ver, decoded) = decode_envelope(&expected_blob, &guid).unwrap();
        assert_eq!(ver, VERSION_CLASSIC);
        assert_eq!(decoded, backing);
    }
}
