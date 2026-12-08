use crate::ipod_drive::sha256_hex;
use serde::Deserialize;
use std::collections::BTreeMap;
use thiserror::Error;

#[derive(Debug, Error)]
pub enum RecipeError {
    #[error("Invalid recipe JSON: {0}")]
    Json(#[from] serde_json::Error),
    #[error("Unsupported recipe schema {0}")]
    UnsupportedSchema(u32),
    #[error("Missing recipe input {0}")]
    MissingInput(String),
    #[error("Recipe data hash or length mismatch")]
    DataMismatch,
    #[error("Apple input size or SHA-256 mismatch for {0}")]
    InputMismatch(String),
    #[error("Apple image verification check failed at offset {offset}")]
    CheckFailed { offset: usize },
    #[error("Recipe segment out of bounds")]
    SegmentBounds,
    #[error("Assembled size {actual} does not match expected {expected}")]
    OutputSizeMismatch { expected: usize, actual: usize },
}

#[derive(Deserialize)]
struct Check {
    name: String,
    offset: usize,
    hex: String,
}

#[derive(Deserialize)]
struct BlobFingerprint {
    bytes: usize,
    sha256: String,
}

#[derive(Deserialize)]
struct OutputSpec {
    bytes: usize,
}

#[derive(Deserialize)]
#[serde(tag = "kind", rename_all = "lowercase")]
enum Segment {
    Input {
        name: String,
        offset: usize,
        bytes: usize,
    },
    Data {
        offset: usize,
        bytes: usize,
    },
    Zero {
        bytes: usize,
    },
}

#[derive(Deserialize)]
struct Recipe {
    schema: u32,
    inputs: BTreeMap<String, BlobFingerprint>,
    data: BlobFingerprint,
    output: OutputSpec,
    checks: Vec<Check>,
    segments: Vec<Segment>,
}

pub fn assemble_recipe(
    recipe_json: &[u8],
    recipe_data: &[u8],
    inputs: &BTreeMap<String, &[u8]>,
) -> Result<Vec<u8>, RecipeError> {
    let recipe: Recipe = serde_json::from_slice(recipe_json)?;
    if recipe.schema != 2 {
        return Err(RecipeError::UnsupportedSchema(recipe.schema));
    }
    if recipe_data.len() != recipe.data.bytes || sha256_hex(recipe_data) != recipe.data.sha256 {
        return Err(RecipeError::DataMismatch);
    }
    for (name, expected) in &recipe.inputs {
        let Some(&bytes) = inputs.get(name) else {
            return Err(RecipeError::MissingInput(name.clone()));
        };
        if bytes.len() != expected.bytes || sha256_hex(bytes) != expected.sha256 {
            return Err(RecipeError::InputMismatch(name.clone()));
        }
    }
    for check in &recipe.checks {
        let Some(&bytes) = inputs.get(&check.name) else {
            return Err(RecipeError::MissingInput(check.name.clone()));
        };
        let expected = hex::decode(&check.hex).map_err(|_| RecipeError::CheckFailed {
            offset: check.offset,
        })?;
        let end = check
            .offset
            .checked_add(expected.len())
            .ok_or(RecipeError::CheckFailed {
                offset: check.offset,
            })?;
        let slice = bytes
            .get(check.offset..end)
            .ok_or(RecipeError::CheckFailed {
                offset: check.offset,
            })?;
        if slice != expected.as_slice() {
            return Err(RecipeError::CheckFailed {
                offset: check.offset,
            });
        }
    }

    let mut out = Vec::with_capacity(recipe.output.bytes);
    for segment in &recipe.segments {
        match segment {
            Segment::Input {
                name,
                offset,
                bytes,
            } => {
                let src = inputs
                    .get(name)
                    .ok_or_else(|| RecipeError::MissingInput(name.clone()))?;
                let end = offset.checked_add(*bytes).ok_or(RecipeError::SegmentBounds)?;
                let slice = src.get(*offset..end).ok_or(RecipeError::SegmentBounds)?;
                out.extend_from_slice(slice);
            }
            Segment::Data { offset, bytes } => {
                let end = offset.checked_add(*bytes).ok_or(RecipeError::SegmentBounds)?;
                let slice = recipe_data
                    .get(*offset..end)
                    .ok_or(RecipeError::SegmentBounds)?;
                out.extend_from_slice(slice);
            }
            Segment::Zero { bytes } => {
                out.resize(out.len() + *bytes, 0);
            }
        }
    }
    if out.len() != recipe.output.bytes {
        return Err(RecipeError::OutputSizeMismatch {
            expected: recipe.output.bytes,
            actual: out.len(),
        });
    }
    Ok(out)
}

/// Reconstruct a raw recipe input (such as Apple 2.0.5 `osos`) from an assembled output
/// (such as `revola.bin`) by reversing `Input` segments and restoring `checks` bytes.
pub fn reconstruct_input_from_output(
    recipe_json: &[u8],
    assembled_output: &[u8],
    input_name: &str,
) -> Result<Vec<u8>, RecipeError> {
    let recipe: Recipe = serde_json::from_slice(recipe_json)?;
    if recipe.schema != 2 {
        return Err(RecipeError::UnsupportedSchema(recipe.schema));
    }
    let expected = recipe
        .inputs
        .get(input_name)
        .ok_or_else(|| RecipeError::MissingInput(input_name.into()))?;
    if assembled_output.len() < expected.bytes {
        return Err(RecipeError::SegmentBounds);
    }

    let mut reconstructed = vec![0u8; expected.bytes];
    let mut covered = vec![false; expected.bytes];
    let mut out_pos = 0usize;

    for segment in &recipe.segments {
        match segment {
            Segment::Input {
                name,
                offset,
                bytes,
            } => {
                let out_end = out_pos.checked_add(*bytes).ok_or(RecipeError::SegmentBounds)?;
                if name == input_name {
                    let in_end = offset.checked_add(*bytes).ok_or(RecipeError::SegmentBounds)?;
                    let src = assembled_output
                        .get(out_pos..out_end)
                        .ok_or(RecipeError::SegmentBounds)?;
                    let dst = reconstructed
                        .get_mut(*offset..in_end)
                        .ok_or(RecipeError::SegmentBounds)?;
                    dst.copy_from_slice(src);
                    covered[*offset..in_end].fill(true);
                }
                out_pos = out_end;
            }
            Segment::Data { bytes, .. } | Segment::Zero { bytes } => {
                out_pos = out_pos.checked_add(*bytes).ok_or(RecipeError::SegmentBounds)?;
            }
        }
    }

    for check in &recipe.checks {
        if check.name != input_name {
            continue;
        }
        let bytes = hex::decode(&check.hex).map_err(|_| RecipeError::CheckFailed {
            offset: check.offset,
        })?;
        let end = check
            .offset
            .checked_add(bytes.len())
            .ok_or(RecipeError::CheckFailed {
                offset: check.offset,
            })?;
        let dst = reconstructed
            .get_mut(check.offset..end)
            .ok_or(RecipeError::CheckFailed {
                offset: check.offset,
            })?;
        dst.copy_from_slice(&bytes);
        covered[check.offset..end].fill(true);
    }

    if !covered.iter().all(|&b| b) || sha256_hex(&reconstructed) != expected.sha256 {
        return Err(RecipeError::InputMismatch(input_name.into()));
    }
    Ok(reconstructed)
}

/// Accept either raw Apple 2.0.5 `osos` bytes or a RevisionOS `revola.bin` image from which
/// `osos` can be reconstructed and verified against `firmware.json`.
pub fn validate_or_reconstruct_osos(
    recipe_json: &[u8],
    candidate_bytes: &[u8],
) -> Result<Vec<u8>, RecipeError> {
    let recipe: Recipe = serde_json::from_slice(recipe_json)?;
    if recipe.schema != 2 {
        return Err(RecipeError::UnsupportedSchema(recipe.schema));
    }
    let expected = recipe
        .inputs
        .get("osos")
        .ok_or_else(|| RecipeError::MissingInput("osos".into()))?;
    if candidate_bytes.len() == expected.bytes && sha256_hex(candidate_bytes) == expected.sha256 {
        return Ok(candidate_bytes.to_vec());
    }
    reconstruct_input_from_output(recipe_json, candidate_bytes, "osos")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn assembles_synthetic_recipe_and_rejects_bad_check() {
        let input_bytes = b"ABCDEFGH".to_vec();
        let data_bytes = b"XY".to_vec();
        let recipe = serde_json::json!({
            "schema": 2,
            "interface": "classic7g-file-v1",
            "inputs": {
                "osos": {
                    "bytes": input_bytes.len(),
                    "sha256": sha256_hex(&input_bytes),
                }
            },
            "data": {
                "bytes": data_bytes.len(),
                "sha256": sha256_hex(&data_bytes),
            },
            "output": { "bytes": 8 },
            "checks": [
                { "name": "osos", "offset": 2, "hex": hex::encode(b"CD") }
            ],
            "segments": [
                { "kind": "input", "name": "osos", "offset": 0, "bytes": 4 },
                { "kind": "data", "offset": 0, "bytes": 2 },
                { "kind": "zero", "bytes": 2 }
            ]
        });
        let recipe_bytes = serde_json::to_vec(&recipe).unwrap();
        let mut map = BTreeMap::new();
        map.insert("osos".to_string(), input_bytes.as_slice());

        let assembled = assemble_recipe(&recipe_bytes, &data_bytes, &map).unwrap();
        assert_eq!(&assembled, b"ABCDXY\0\0");

        let bad_input = b"ABXXEFGH";
        assert!(matches!(
            assemble_recipe(&recipe_bytes, &data_bytes, &BTreeMap::from([("osos".into(), bad_input.as_slice())])),
            Err(RecipeError::InputMismatch(_))
        ));
    }

    #[test]
    fn reconstructs_input_from_current_and_different_tail_outputs() {
        let input_bytes = b"ABCDEFGH".to_vec();
        let data_bytes = b"XY".to_vec();
        let recipe = serde_json::json!({
            "schema": 2,
            "interface": "classic7g-file-v1",
            "inputs": {
                "osos": {
                    "bytes": input_bytes.len(),
                    "sha256": sha256_hex(&input_bytes),
                }
            },
            "data": {
                "bytes": data_bytes.len(),
                "sha256": sha256_hex(&data_bytes),
            },
            "output": { "bytes": 10 },
            "checks": [
                { "name": "osos", "offset": 4, "hex": hex::encode(b"EF") }
            ],
            "segments": [
                { "kind": "input", "name": "osos", "offset": 0, "bytes": 4 },
                { "kind": "data", "offset": 0, "bytes": 2 },
                { "kind": "input", "name": "osos", "offset": 6, "bytes": 2 },
                { "kind": "zero", "bytes": 2 }
            ]
        });
        let recipe_bytes = serde_json::to_vec(&recipe).unwrap();
        let assembled =
            assemble_recipe(&recipe_bytes, &data_bytes, &BTreeMap::from([("osos".into(), input_bytes.as_slice())]))
                .unwrap();
        assert_eq!(&assembled, b"ABCDXYGH\0\0");

        let recovered = reconstruct_input_from_output(&recipe_bytes, &assembled, "osos").unwrap();
        assert_eq!(recovered, input_bytes);

        let mut different_tail = assembled.clone();
        different_tail.extend_from_slice(b"EXTRA_TAIL");
        assert_eq!(
            reconstruct_input_from_output(&recipe_bytes, &different_tail, "osos").unwrap(),
            input_bytes
        );

        let mut corrupt = assembled;
        corrupt[1] = b'!';
        assert!(matches!(
            reconstruct_input_from_output(&recipe_bytes, &corrupt, "osos"),
            Err(RecipeError::InputMismatch(_))
        ));
    }

    #[test]
    fn validate_or_reconstruct_accepts_raw_input_and_assembled_output() {
        let input_bytes = b"ABCDEFGH".to_vec();
        let data_bytes = b"XY".to_vec();
        let recipe = serde_json::json!({
            "schema": 2,
            "interface": "classic7g-file-v1",
            "inputs": {
                "osos": {
                    "bytes": input_bytes.len(),
                    "sha256": sha256_hex(&input_bytes),
                }
            },
            "data": {
                "bytes": data_bytes.len(),
                "sha256": sha256_hex(&data_bytes),
            },
            "output": { "bytes": 10 },
            "checks": [
                { "name": "osos", "offset": 4, "hex": hex::encode(b"EF") }
            ],
            "segments": [
                { "kind": "input", "name": "osos", "offset": 0, "bytes": 4 },
                { "kind": "data", "offset": 0, "bytes": 2 },
                { "kind": "input", "name": "osos", "offset": 6, "bytes": 2 },
                { "kind": "zero", "bytes": 2 }
            ]
        });
        let recipe_bytes = serde_json::to_vec(&recipe).unwrap();
        let assembled =
            assemble_recipe(&recipe_bytes, &data_bytes, &BTreeMap::from([("osos".into(), input_bytes.as_slice())]))
                .unwrap();

        assert_eq!(
            validate_or_reconstruct_osos(&recipe_bytes, &input_bytes).unwrap(),
            input_bytes
        );
        assert_eq!(
            validate_or_reconstruct_osos(&recipe_bytes, &assembled).unwrap(),
            input_bytes
        );
        assert!(validate_or_reconstruct_osos(&recipe_bytes, b"garbage").is_err());
    }

    #[test]
    fn reconstructs_real_osos_from_hw_package_if_present() {
        let root = std::path::PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../..");
        let fw_json = root.join("ipod-things/Firmware/firmware.json");
        let revision = root.join("releases/hw-package/revision.bin");
        if fw_json.is_file() && revision.is_file() {
            let recipe_bytes = std::fs::read(&fw_json).unwrap();
            let revision_bytes = std::fs::read(&revision).unwrap();
            let recovered = reconstruct_input_from_output(&recipe_bytes, &revision_bytes, "osos").unwrap();
            let parsed: Recipe = serde_json::from_slice(&recipe_bytes).unwrap();
            assert_eq!(recovered.len(), parsed.inputs["osos"].bytes);
            assert_eq!(sha256_hex(&recovered), parsed.inputs["osos"].sha256);
        }
    }
}

