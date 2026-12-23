// SPDX-License-Identifier: GPL-3.0-only
// Ported from iOpenPod (GPL-3.0) src/iPodDB/ic_info/sessions.py.

use std::collections::HashMap;
use std::sync::OnceLock;

use rand_core::OsRng;
use rsa::{BigUint, Oaep, RsaPrivateKey, RsaPublicKey};
use serde::Deserialize;
use sha1::Sha1;

use super::IcInfoError;

const SESSION_FACTORS_JSON: &str = include_str!("data/session_factors.json");

#[derive(Deserialize)]
struct FactorRow {
    p: String,
    q: String,
}

fn family_group(family: u32) -> Result<&'static str, IcInfoError> {
    match family {
        13 | 20 | 25 => Ok("video"),
        24 | 33 | 35 | 38 => Ok("classic"),
        26 | 31 => Ok("nano34"),
        34 => Ok("nano5"),
        _ => Err(IcInfoError::Invalid("Unsupported IC-Info updater family")),
    }
}

fn all_keys() -> Result<&'static HashMap<String, RsaPrivateKey>, IcInfoError> {
    static KEYS: OnceLock<Result<HashMap<String, RsaPrivateKey>, &'static str>> = OnceLock::new();
    let res = KEYS.get_or_init(|| {
        let map: HashMap<String, FactorRow> =
            serde_json::from_str(SESSION_FACTORS_JSON).map_err(|_| "Invalid IC-Info session JSON")?;
        let e = BigUint::from(65_537u32);
        let mut out = HashMap::with_capacity(map.len());
        for (group, row) in map {
            let p_bytes = hex::decode(&row.p).map_err(|_| "Invalid IC-Info RSA factor p")?;
            let q_bytes = hex::decode(&row.q).map_err(|_| "Invalid IC-Info RSA factor q")?;
            let p = BigUint::from_bytes_be(&p_bytes);
            let q = BigUint::from_bytes_be(&q_bytes);
            let key = RsaPrivateKey::from_primes(vec![p, q], e.clone())
                .map_err(|_| "Failed to construct IC-Info RSA key")?;
            out.insert(group, key);
        }
        Ok(out)
    });
    res.as_ref().map_err(|&msg| IcInfoError::Invalid(msg))
}

pub fn decode_session(ciphertext: &[u8], family: u32) -> Result<[u8; 16], IcInfoError> {
    if ciphertext.len() != 128 {
        return Err(IcInfoError::Invalid(
            "IC-Info account session must contain 128 encrypted bytes",
        ));
    }
    let group = family_group(family)?;
    let key = all_keys()?
        .get(group)
        .ok_or(IcInfoError::Invalid("Missing IC-Info session key"))?;
    let plain = key
        .decrypt(Oaep::new::<Sha1>(), ciphertext)
        .map_err(|_| IcInfoError::Invalid("Failed to decrypt IC-Info account session"))?;
    plain
        .try_into()
        .map_err(|_| IcInfoError::Invalid("IC-Info decoded account session must contain 16 bytes"))
}

pub fn encode_session(session: &[u8; 16], family: u32) -> Result<Vec<u8>, IcInfoError> {
    let group = family_group(family)?;
    let key = all_keys()?
        .get(group)
        .ok_or(IcInfoError::Invalid("Missing IC-Info session key"))?;
    let pub_key = RsaPublicKey::from(key);
    let mut rng = OsRng;
    pub_key
        .encrypt(&mut rng, Oaep::new::<Sha1>(), session)
        .map_err(|_| IcInfoError::Invalid("Failed to encrypt IC-Info account session"))
}
