// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/merge.py.

use std::collections::HashMap;

use super::{
    records::{inspect_store, Account, Record, Store},
    IcInfoError,
};

pub struct MergeResult {
    pub store: Store,
    pub added_keys: usize,
    pub replaced_keys: usize,
    pub unchanged_keys: usize,
}

pub fn merge_prepared_stores(destination: Store, incoming: Store) -> Result<MergeResult, IcInfoError> {
    if destination.guid != incoming.guid {
        return Err(IcInfoError::Invalid(
            "Cannot merge IC-Info groups for different devices",
        ));
    }
    let destination = inspect_store(destination.root, &destination.guid)?;
    let incoming = inspect_store(incoming.root, &incoming.guid)?;

    let old_accounts: HashMap<u32, &Account> = destination
        .accounts
        .iter()
        .map(|row| (row.record.identifier, row))
        .collect();

    let mut replacements: HashMap<u32, Record> = HashMap::new();
    let mut additions: Vec<Record> = Vec::new();
    let (mut added, mut replaced_count, mut unchanged) = (0usize, 0usize, 0usize);

    for account in &incoming.accounts {
        let Some(old) = old_accounts.get(&account.record.identifier) else {
            additions.push(account.record.clone());
            added += account.keys.len();
            continue;
        };
        if old.version != account.version || old.session != account.session {
            return Err(IcInfoError::Invalid(
                "IC-Info merge requires reconciled account sessions and versions",
            ));
        }

        let old_keys: HashMap<u32, &Record> = old.keys.iter().map(|k| (k.identifier, k)).collect();
        let mut new_keys: HashMap<u32, Record> = HashMap::new();
        for key in &account.keys {
            let merged_key = match old_keys.get(&key.identifier) {
                None => {
                    added += 1;
                    key.clone()
                }
                Some(&previous) => {
                    let updated = replace_key_values(previous, key)?;
                    if &updated == previous {
                        unchanged += 1;
                    } else {
                        replaced_count += 1;
                    }
                    updated
                }
            };
            new_keys.insert(key.identifier, merged_key);
        }

        let mut children: Vec<Record> = old
            .record
            .children
            .iter()
            .map(|row| {
                if &row.tag == b"key " {
                    new_keys.get(&row.identifier).cloned().unwrap_or_else(|| row.clone())
                } else {
                    row.clone()
                }
            })
            .collect();
        for key in &account.keys {
            if !old_keys.contains_key(&key.identifier) {
                children.push(key.clone());
            }
        }
        let mut updated_user = old.record.clone();
        updated_user.children = children;
        replacements.insert(account.record.identifier, updated_user);
    }

    let mut group_children = Vec::new();
    let mut inserted = false;
    for row in &destination.group.children {
        if &row.tag == b"tail" && !inserted {
            group_children.extend(additions.iter().cloned());
            inserted = true;
        }
        if &row.tag == b"user" {
            if let Some(rep) = replacements.get(&row.identifier) {
                group_children.push(rep.clone());
                continue;
            }
        }
        group_children.push(row.clone());
    }
    if !inserted {
        group_children.extend(additions);
    }
    let mut new_group = destination.group.clone();
    new_group.children = group_children;
    let new_root = destination.root.replace_child(new_group)?;
    let store = inspect_store(new_root, &destination.guid)?;

    Ok(MergeResult {
        store,
        added_keys: added,
        replaced_keys: replaced_count,
        unchanged_keys: unchanged,
    })
}

fn replace_key_values(previous: &Record, incoming: &Record) -> Result<Record, IcInfoError> {
    let known: [[u8; 4]; 3] = [*b"valu", *b"type", *b"sign"];
    let mut reps: HashMap<[u8; 4], Record> = HashMap::new();
    for tag in known {
        reps.insert(tag, incoming.child(&tag)?.clone());
    }
    let mut children: Vec<Record> = previous
        .children
        .iter()
        .map(|row| reps.get(&row.tag).cloned().unwrap_or_else(|| row.clone()))
        .collect();
    for tag in known {
        if !previous.children.iter().any(|r| r.tag == tag) {
            children.push(reps[&tag].clone());
        }
    }
    for row in &incoming.children {
        if known.contains(&row.tag) || children.contains(row) {
            continue;
        }
        if children
            .iter()
            .any(|old| old.tag == row.tag && old.identifier == row.identifier)
        {
            return Err(IcInfoError::Invalid("Conflicting unknown IC-Info key metadata"));
        }
        children.push(row.clone());
    }
    let mut out = previous.clone();
    out.children = children;
    Ok(out)
}
