// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/records.py.

use std::collections::HashSet;

use super::IcInfoError;

pub const MAX_STORE_BYTES: usize = 0x80000;
const HEADER_SIZE: usize = 20;
const MAX_DEPTH: usize = 16;

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Record {
    pub tag: [u8; 4],
    pub identifier: u32,
    pub reserved: u32,
    pub payload: Vec<u8>,
    pub children: Vec<Record>,
}

impl Record {
    pub fn child(&self, tag: &[u8; 4]) -> Result<&Record, IcInfoError> {
        let mut iter = self.children.iter().filter(|r| &r.tag == tag);
        let first = iter
            .next()
            .ok_or(IcInfoError::Invalid("Missing required IC-Info child record"))?;
        if iter.next().is_some() {
            return Err(IcInfoError::Invalid("Duplicate singleton IC-Info child record"));
        }
        Ok(first)
    }

    pub fn replace_child(&self, replacement: Record) -> Result<Record, IcInfoError> {
        let count = self.children.iter().filter(|r| r.tag == replacement.tag).count();
        if count != 1 {
            return Err(IcInfoError::Invalid(
                "IC-Info requires exactly one matching child to replace",
            ));
        }
        let mut out = self.clone();
        for child in &mut out.children {
            if child.tag == replacement.tag {
                *child = replacement;
                break;
            }
        }
        Ok(out)
    }
}

#[derive(Clone, Debug)]
pub struct Account {
    pub record: Record,
    pub version: u32,
    pub session: [u8; 128],
    pub keys: Vec<Record>,
}

#[derive(Clone, Debug)]
pub struct Store {
    pub root: Record,
    pub group: Record,
    pub guid: [u8; 8],
    pub accounts: Vec<Account>,
}

pub fn parse_records(data: &[u8]) -> Result<Record, IcInfoError> {
    if !(32..=MAX_STORE_BYTES).contains(&data.len()) || data[..12] != [0u8; 12] {
        return Err(IcInfoError::Invalid("Invalid decoded IC-Info size or prefix"));
    }
    let (root, end) = read_record(data, 12, data.len(), 0)?;
    if &root.tag != b"sean" || end != data.len() {
        return Err(IcInfoError::Invalid(
            "IC-Info requires exactly one sean root record",
        ));
    }
    Ok(root)
}

fn read_record(
    data: &[u8],
    start: usize,
    end: usize,
    depth: usize,
) -> Result<(Record, usize), IcInfoError> {
    if depth > MAX_DEPTH || end.saturating_sub(start) < HEADER_SIZE {
        return Err(IcInfoError::Invalid(
            "Truncated or excessively nested IC-Info record",
        ));
    }
    let size = u32::from_be_bytes(data[start..start + 4].try_into().unwrap()) as usize;
    let tag: [u8; 4] = data[start + 4..start + 8].try_into().unwrap();
    let identifier = u32::from_be_bytes(data[start + 8..start + 12].try_into().unwrap());
    let count = u32::from_be_bytes(data[start + 12..start + 16].try_into().unwrap()) as usize;
    let reserved = u32::from_be_bytes(data[start + 16..start + 20].try_into().unwrap());

    if size < HEADER_SIZE || size > end - start {
        return Err(IcInfoError::Invalid(
            "IC-Info record crosses its parent boundary",
        ));
    }
    let stop = start + size;
    let mut cursor = start + HEADER_SIZE;
    if count > (size - HEADER_SIZE) / HEADER_SIZE {
        return Err(IcInfoError::Invalid(
            "IC-Info child count exceeds the record size",
        ));
    }
    let mut children = Vec::with_capacity(count);
    let payload = if count > 0 {
        for _ in 0..count {
            let (child, next) = read_record(data, cursor, stop, depth + 1)?;
            children.push(child);
            cursor = next;
        }
        if cursor != stop {
            return Err(IcInfoError::Invalid(
                "IC-Info child count leaves unclaimed bytes",
            ));
        }
        Vec::new()
    } else {
        data[cursor..stop].to_vec()
    };

    Ok((
        Record {
            tag,
            identifier,
            reserved,
            payload,
            children,
        },
        stop,
    ))
}

pub fn write_records(root: &Record) -> Result<Vec<u8>, IcInfoError> {
    if &root.tag != b"sean" {
        return Err(IcInfoError::Invalid("IC-Info requires a sean root record"));
    }
    let mut output = vec![0u8; 12];
    write_record(root, 0, &mut output)?;
    Ok(output)
}

fn write_record(record: &Record, depth: usize, output: &mut Vec<u8>) -> Result<(), IcInfoError> {
    if depth > MAX_DEPTH {
        return Err(IcInfoError::Invalid(
            "IC-Info nesting exceeds the supported bound",
        ));
    }
    if !record.children.is_empty() && !record.payload.is_empty() {
        return Err(IcInfoError::Invalid("Invalid IC-Info record fields"));
    }
    let start = output.len();
    if HEADER_SIZE > MAX_STORE_BYTES.saturating_sub(start) {
        return Err(IcInfoError::Invalid("IC-Info exceeds the supported byte limit"));
    }
    output.resize(start + HEADER_SIZE, 0);
    if !record.children.is_empty() {
        for child in &record.children {
            write_record(child, depth + 1, output)?;
        }
    } else {
        if record.payload.len() > MAX_STORE_BYTES.saturating_sub(output.len()) {
            return Err(IcInfoError::Invalid("IC-Info exceeds the supported byte limit"));
        }
        output.extend_from_slice(&record.payload);
    }
    let size = (output.len() - start) as u32;
    let count = record.children.len() as u32;
    output[start..start + 4].copy_from_slice(&size.to_be_bytes());
    output[start + 4..start + 8].copy_from_slice(&record.tag);
    output[start + 8..start + 12].copy_from_slice(&record.identifier.to_be_bytes());
    output[start + 12..start + 16].copy_from_slice(&count.to_be_bytes());
    output[start + 16..start + 20].copy_from_slice(&record.reserved.to_be_bytes());
    Ok(())
}

fn singleton_field<'a>(parent: &'a Record, tag: &[u8; 4]) -> Result<&'a Record, IcInfoError> {
    let field = parent.child(tag)?;
    if field.identifier != 1 {
        return Err(IcInfoError::Invalid(
            "IC-Info singleton fields require identifier one",
        ));
    }
    Ok(field)
}

pub fn key_kind(key: &Record) -> Result<u32, IcInfoError> {
    let kind = singleton_field(key, b"type")?;
    if !kind.children.is_empty() || kind.payload.len() != 4 {
        return Err(IcInfoError::Invalid(
            "IC-Info key type must be a four-byte leaf",
        ));
    }
    Ok(u32::from_be_bytes(kind.payload.as_slice().try_into().unwrap()))
}

pub fn inspect_store(root: Record, guid: &[u8; 8]) -> Result<Store, IcInfoError> {
    if &root.tag != b"sean" {
        return Err(IcInfoError::Invalid(
            "IC-Info requires an eight-byte GUID and a sean root",
        ));
    }
    let group = root.child(b"grup")?.clone();
    let head = group.child(b"head")?;
    let identity = singleton_field(head, b"guid")?;
    if !identity.children.is_empty() || identity.payload.as_slice() != guid {
        return Err(IcInfoError::Invalid(
            "IC-Info group GUID does not match the device",
        ));
    }

    let mut accounts = Vec::new();
    let mut seen_accounts = HashSet::new();
    for user in &group.children {
        if &user.tag != b"user" {
            continue;
        }
        if !seen_accounts.insert(user.identifier) {
            return Err(IcInfoError::Invalid("Duplicate IC-Info account selector"));
        }
        let version = singleton_field(user, b"vers")?;
        let session = singleton_field(user, b"sess")?;
        if !version.children.is_empty() || version.payload.len() != 4 {
            return Err(IcInfoError::Invalid(
                "IC-Info account version must be a four-byte leaf",
            ));
        }
        if !session.children.is_empty() || session.payload.len() != 128 {
            return Err(IcInfoError::Invalid(
                "IC-Info account session must be a 128-byte leaf",
            ));
        }
        let mut keys = Vec::new();
        let mut seen_keys = HashSet::new();
        for key in &user.children {
            if &key.tag != b"key " {
                continue;
            }
            if !seen_keys.insert(key.identifier) {
                return Err(IcInfoError::Invalid(
                    "Duplicate IC-Info key selector within an account",
                ));
            }
            let kind = key_kind(key)?;
            let value = singleton_field(key, b"valu")?;
            if !value.children.is_empty() {
                return Err(IcInfoError::Invalid("IC-Info key value must be a leaf"));
            }
            if matches!(kind, 0 | 1 | 2) {
                if value.payload.len() != 16 {
                    return Err(IcInfoError::Invalid(
                        "Known IC-Info key values must contain sixteen bytes",
                    ));
                }
                if !singleton_field(key, b"sign")?.children.is_empty() {
                    return Err(IcInfoError::Invalid(
                        "IC-Info key signature must be a leaf",
                    ));
                }
            }
            keys.push(key.clone());
        }
        accounts.push(Account {
            record: user.clone(),
            version: u32::from_be_bytes(version.payload.as_slice().try_into().unwrap()),
            session: session.payload.as_slice().try_into().unwrap(),
            keys,
        });
    }

    Ok(Store {
        root,
        group,
        guid: *guid,
        accounts,
    })
}
