// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/transfer.py.

use std::collections::HashMap;

use super::{
    binding::{aes_ecb_decrypt, aes_ecb_encrypt, rebind_value},
    envelope::{decode_envelope, encode_envelope, VERSION_CLASSIC},
    merge::merge_prepared_stores,
    records::{inspect_store, key_kind, parse_records, write_records, Account, Record, Store},
    sessions::{decode_session, encode_session},
    IcInfoError,
};

const SUPPORTED_FAMILIES: [u32; 10] = [13, 20, 25, 24, 33, 35, 38, 26, 31, 34];
const CLASSIC_FAMILIES: [u32; 4] = [24, 33, 35, 38];

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TransferResult {
    pub data: Vec<u8>,
    pub added_keys: usize,
    pub replaced_keys: usize,
    pub unchanged_keys: usize,
}

pub fn prepare_transfer(
    source: &[u8],
    source_guid: &[u8; 8],
    destination_guid: &[u8; 8],
    destination_family: u32,
    existing: Option<&[u8]>,
) -> Result<TransferResult, IcInfoError> {
    if !SUPPORTED_FAMILIES.contains(&destination_family) {
        return Err(IcInfoError::Invalid(
            "Unsupported IC-Info destination updater family",
        ));
    }
    let (mut version, backing) = decode_envelope(source, source_guid)?;
    if version != VERSION_CLASSIC {
        return Err(IcInfoError::Invalid(
            "The Classic source must use IC-Info version 0x00060002",
        ));
    }
    let incoming = inspect_store(parse_records(&backing)?, source_guid)?;

    let mut destination: Option<Store> = None;
    let mut destination_backing: Option<Vec<u8>> = None;
    if let Some(existing_bytes) = existing {
        let (dest_version, dest_backing) = decode_envelope(existing_bytes, destination_guid)?;
        version = dest_version;
        let dest_store = inspect_store(parse_records(&dest_backing)?, destination_guid)?;
        destination = Some(dest_store);
        destination_backing = Some(dest_backing);
    }

    let prepared = convert_store(&incoming, destination.as_ref(), destination_guid, destination_family)?;
    let (merged, added_keys, replaced_keys, unchanged_keys) = match destination {
        None => {
            let count = prepared.accounts.iter().map(|a| a.keys.len()).sum();
            (prepared, count, 0, 0)
        }
        Some(dest) => {
            let m = merge_prepared_stores(dest, prepared)?;
            (m.store, m.added_keys, m.replaced_keys, m.unchanged_keys)
        }
    };

    let output_backing = write_records(&merged.root)?;
    if let (Some(existing_bytes), Some(dest_backing)) = (existing, destination_backing.as_deref()) {
        if output_backing == dest_backing {
            return Ok(TransferResult {
                data: existing_bytes.to_vec(),
                added_keys,
                replaced_keys,
                unchanged_keys,
            });
        }
    }

    let output = encode_envelope(&output_backing, destination_guid, version)?;
    let (checked_version, checked_backing) = decode_envelope(&output, destination_guid)?;
    if checked_version != version || checked_backing != output_backing {
        return Err(IcInfoError::Invalid(
            "Prepared IC-Info failed its authentication round trip",
        ));
    }
    inspect_store(parse_records(&checked_backing)?, destination_guid)?;

    Ok(TransferResult {
        data: output,
        added_keys,
        replaced_keys,
        unchanged_keys,
    })
}

fn convert_store(
    incoming: &Store,
    destination: Option<&Store>,
    guid: &[u8; 8],
    family: u32,
) -> Result<Store, IcInfoError> {
    let existing: HashMap<u32, &Account> = destination
        .map(|d| d.accounts.iter().map(|a| (a.record.identifier, a)).collect())
        .unwrap_or_default();

    let mut converted: HashMap<u32, Record> = HashMap::new();
    for row in &incoming.accounts {
        let dest_acc = existing.get(&row.record.identifier).copied();
        let rec = convert_account(row, dest_acc, &incoming.guid, guid, family)?;
        converted.insert(row.record.identifier, rec);
    }

    let mut group = incoming.group.clone();
    group.children = incoming
        .group
        .children
        .iter()
        .map(|row| {
            if &row.tag == b"user" {
                converted[&row.identifier].clone()
            } else {
                row.clone()
            }
        })
        .collect();

    let head = group.child(b"head")?.clone();
    let mut guid_rec = head.child(b"guid")?.clone();
    guid_rec.payload = guid.to_vec();
    let new_head = head.replace_child(guid_rec)?;
    let new_group = group.replace_child(new_head)?;
    let new_root = incoming.root.replace_child(new_group)?;
    inspect_store(new_root, guid)
}

fn convert_account(
    incoming: &Account,
    destination: Option<&Account>,
    source_guid: &[u8; 8],
    guid: &[u8; 8],
    family: u32,
) -> Result<Record, IcInfoError> {
    if let Some(dest) = destination {
        if dest.version != incoming.version {
            return Err(IcInfoError::Invalid(
                "Cannot merge incompatible IC-Info account versions",
            ));
        }
    }
    let source_session = decode_session(&incoming.session, 33)?;
    let (target_session, target_session_record) = match destination {
        None => {
            let mut rec = incoming.record.child(b"sess")?.clone();
            if !CLASSIC_FAMILIES.contains(&family) {
                rec.payload = encode_session(&source_session, family)?;
            }
            (source_session, rec)
        }
        Some(dest) => {
            let sess = decode_session(&dest.session, family)?;
            (sess, dest.record.child(b"sess")?.clone())
        }
    };

    let mut keys: HashMap<u32, Record> = HashMap::new();
    for key in &incoming.keys {
        let kind = key_kind(key)?;
        let value_rec = key.child(b"valu")?;
        if !matches!(kind, 0 | 1 | 2) || value_rec.payload.len() != 16 {
            return Err(IcInfoError::Invalid(
                "Unsupported bundled IC-Info key kind or length",
            ));
        }
        let signature = key.child(b"sign")?;
        if !signature.children.is_empty() || !signature.payload.is_empty() {
            return Err(IcInfoError::Invalid(
                "Signed IC-Info key conversion is not supported",
            ));
        }
        let val_bytes: [u8; 16] = value_rec.payload.as_slice().try_into().unwrap();
        let mut rebound = if kind == 2 {
            val_bytes
        } else {
            rebind_value(
                &val_bytes,
                &source_session,
                source_guid,
                guid,
                incoming.record.identifier,
                key.identifier,
                incoming.version,
                kind,
            )?
        };
        if target_session != source_session {
            if (incoming.version & 0x100) == 0 {
                return Err(IcInfoError::Invalid(
                    "Cannot reconcile an unprotected account session",
                ));
            }
            let plain = aes_ecb_decrypt(&source_session, &rebound);
            rebound = aes_ecb_encrypt(&target_session, &plain);
        }
        let mut new_val = value_rec.clone();
        new_val.payload = rebound.to_vec();
        keys.insert(key.identifier, key.replace_child(new_val)?);
    }

    let mut user = incoming.record.clone();
    user.children = incoming
        .record
        .children
        .iter()
        .map(|row| {
            if &row.tag == b"key " {
                keys[&row.identifier].clone()
            } else {
                row.clone()
            }
        })
        .collect();
    user.replace_child(target_session_record)
}
