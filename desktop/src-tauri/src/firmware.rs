//! One verified, in-memory image per flash. Never reopen binaries after hashing.
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::path::Path;

include!(concat!(env!("OUT_DIR"), "/embedded.rs"));

const ROLES: [&str; 3] = ["master", "receiver", "bluetooth"];
const MAX_MANIFEST: u64 = 16 * 1024;
const MAX_BINARY: u64 = 16 * 1024 * 1024;

#[derive(Deserialize, Serialize, Debug)]
pub struct Manifest {
    pub role: String,
    pub chip: String,
    pub version: String,
    pub flash_mb: u32,
    #[serde(skip_serializing)]
    segments: Vec<Segment>,
}

#[derive(Deserialize, Debug)]
struct Segment {
    file: String,
    offset: u32,
    sha256: String,
}

#[derive(Debug)]
pub struct Image {
    pub manifest: Manifest,
    pub binaries: Vec<(u32, Vec<u8>)>,
}

fn read(
    directory: Option<&Path>,
    role: &str,
    name: &str,
    limit: u64,
) -> Result<Option<Vec<u8>>, String> {
    let Some(root) = directory else {
        return Ok(bundled(role, name).map(ToOwned::to_owned));
    };
    let path = root.join(role).join(name);
    if !path.try_exists().map_err(|e| e.to_string())? {
        return Ok(None);
    }
    let metadata = path.symlink_metadata().map_err(|e| e.to_string())?;
    if !metadata.is_file() || metadata.len() > limit || root.join(role).is_symlink() {
        return Err(format!("Invalid or oversized {role}/{name} file"));
    }
    std::fs::read(path)
        .map(Some)
        .map_err(|e| format!("Cannot read {name}: {e}"))
}

pub fn load(directory: Option<&Path>, role: &str) -> Result<Option<Image>, String> {
    if !ROLES.contains(&role) {
        return Err("Unknown board role".into());
    }
    let Some(raw) = read(directory, role, "manifest.json", MAX_MANIFEST)? else {
        return Ok(None);
    };
    let meta: Manifest =
        serde_json::from_slice(&raw).map_err(|e| format!("{role} manifest: {e}"))?;
    verify(role, meta, |name| {
        read(directory, role, name, MAX_BINARY)?.ok_or_else(|| format!("Missing {role}/{name}"))
    })
    .map(Some)
}

fn verify(
    role: &str,
    mut manifest: Manifest,
    mut get: impl FnMut(&str) -> Result<Vec<u8>, String>,
) -> Result<Image, String> {
    let (chip, chip_id, flash_mb, boot) = match role {
        "master" | "receiver" => ("esp32s3", 9u16, 16, 0),
        "bluetooth" => ("esp32", 0u16, 4, 0x1000),
        _ => return Err("Unknown board role".into()),
    };
    if manifest.role != role
        || manifest.chip != chip
        || manifest.flash_mb != flash_mb
        || manifest.version.is_empty()
        || manifest.segments.len() != 3
    {
        return Err(format!("Incompatible {role} manifest"));
    }
    // Only the three fixed regions in the project's single-app IDF layout are
    // writable. In particular 0x9000..0x10000 (NVS + PHY) must never be touched.
    manifest.segments.sort_by_key(|s| s.offset);
    let mut binaries = Vec::new();
    let mut app_limit = 0;
    for (segment, (start, end)) in
        manifest
            .segments
            .iter()
            .zip([(boot, 0x8000), (0x8000, 0x9000), (0x10000, flash_mb << 20)])
    {
        let name = &segment.file;
        if !name.ends_with(".bin")
            || !name
                .bytes()
                .all(|c| c.is_ascii_alphanumeric() || b"-_.".contains(&c))
            || segment.offset != start
        {
            return Err(format!("Invalid {role} firmware path or offset"));
        }
        let data = get(name)?;
        if data.len() < 24 || data.len() > (end - start) as usize || data.len() % 4 != 0 {
            return Err(format!("Invalid size for {name}"));
        }
        if !format!("{:x}", Sha256::digest(&data)).eq_ignore_ascii_case(&segment.sha256) {
            return Err(format!("SHA-256 mismatch for {name}"));
        }
        if start == 0x8000 {
            app_limit = factory_size(&data, flash_mb << 20)?;
        } else if data[0] != 0xe9 || data[12..14] != chip_id.to_le_bytes() {
            return Err(format!("Wrong ESP image header for {name}"));
        } else if start == 0x10000 {
            verify_app(&data, app_limit, role, &manifest.version)?;
        }
        binaries.push((start, data));
    }
    Ok(Image { manifest, binaries })
}

// ESP-IDF's binary table uses 32-byte records. The first 12 bytes identify
// magic, type/subtype, start and size. Require the exact NVS and PHY regions
// used by this project's single-app layout before retaining their contents.
fn factory_size(table: &[u8], flash_size: u32) -> Result<usize, String> {
    let mut entries = table.chunks_exact(32);
    for (kind, start, size) in [
        (0x0201u16, 0x9000u32, 0x6000u32),
        (0x0101, 0xf000, 0x1000),
        (0, 0x10000, 0),
    ] {
        let entry = entries.next().ok_or("Incomplete partition table")?;
        if entry[..2] != [0xaa, 0x50]
            || entry[2..4] != kind.to_le_bytes()
            || entry[4..8] != start.to_le_bytes()
        {
            return Err("Unsupported KVM partition layout".into());
        }
        let actual = u32::from_le_bytes(entry[8..12].try_into().unwrap());
        if kind == 0
            && actual > 0
            && actual <= flash_size - start
            && entries.next().is_some_and(|next| next[..2] == [0xeb, 0xeb])
        {
            return Ok(actual as usize);
        }
        if actual != size {
            return Err("Unexpected KVM partition size".into());
        }
    }
    Err("Missing KVM application partition".into())
}

fn verify_app(data: &[u8], limit: usize, role: &str, version: &str) -> Result<(), String> {
    // esp_app_desc_t begins immediately after the image and first segment
    // headers. This also distinguishes a receiver from a master on the same S3.
    let desc = data
        .get(32..288)
        .ok_or("Truncated application descriptor")?;
    let project = format!("kvm_{role}");
    if data.len() > limit
        || desc[..4] != 0xabcd5432u32.to_le_bytes()
        || desc[16..48].split(|&b| b == 0).next() != Some(version.as_bytes())
        || desc[48..80].split(|&b| b == 0).next() != Some(project.as_bytes())
    {
        return Err("ESP-IDF application does not match the role, version or partition.".into());
    }
    Ok(())
}

#[tauri::command]
pub async fn firmware_catalog(directory: Option<String>) -> Result<Vec<Manifest>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let root = directory.as_deref().map(Path::new);
        let mut catalog = Vec::new();
        for role in ROLES {
            if let Some(image) = load(root, role)? { catalog.push(image.manifest); }
        }
        if root.is_some() && catalog.is_empty() {
            return Err("Select the firmware folder containing master, receiver or bluetooth subdirectories.".into());
        }
        Ok(catalog)
    }).await.map_err(|e| e.to_string())?
}

#[cfg(test)]
mod tests {
    use super::*;
    fn bytes(name: &str) -> Result<Vec<u8>, String> {
        let mut data = vec![0u8; 320];
        data[0] = 0xe9;
        data[12] = 9;
        if name == "table.bin" {
            for (record, (kind, offset, size)) in data.chunks_exact_mut(32).zip([
                (0x0201u16, 0x9000u32, 0x6000u32),
                (0x0101, 0xf000, 0x1000),
                (0, 0x10000, 0x177000),
            ]) {
                record[..2].copy_from_slice(&[0xaa, 0x50]);
                record[2..4].copy_from_slice(&kind.to_le_bytes());
                record[4..8].copy_from_slice(&offset.to_le_bytes());
                record[8..12].copy_from_slice(&size.to_le_bytes());
            }
            data[96..98].copy_from_slice(&[0xeb, 0xeb]);
        } else if name == "main.bin" {
            data[32..36].copy_from_slice(&0xabcd5432u32.to_le_bytes());
            data[48..53].copy_from_slice(b"0.1.0");
            data[80..90].copy_from_slice(b"kvm_master");
        }
        Ok(data)
    }
    fn sample() -> Manifest {
        Manifest {
            role: "master".into(),
            chip: "esp32s3".into(),
            version: "0.1.0".into(),
            flash_mb: 16,
            segments: [
                ("boot.bin", 0),
                ("table.bin", 0x8000),
                ("main.bin", 0x10000),
            ]
            .map(|(f, offset)| Segment {
                file: f.into(),
                offset,
                sha256: format!("{:x}", Sha256::digest(bytes(f).unwrap())),
            })
            .into(),
        }
    }

    #[test]
    fn catalog_validates_available_bundles() {
        for role in ROLES {
            if let Some(image) = load(None, role).unwrap() {
                assert_eq!(image.manifest.role, role);
                assert_eq!(image.binaries.len(), 3);
            }
        }
    }

    #[test]
    fn verify_regions_before_writing() {
        assert_eq!(
            verify("master", sample(), bytes).unwrap().binaries[2].0,
            0x10000
        );
        for offset in [0x8000, 0x9000, 0xa000, 0xffff, 0x11000, u32::MAX] {
            let mut image = sample();
            image.segments[2].offset = offset;
            assert!(verify("master", image, bytes).is_err());
        }
    }

    #[test]
    fn reject_corruption_role_mismatch_and_traversal() {
        assert!(verify("receiver", sample(), bytes).is_err());
        let mut image = sample();
        image.segments[2].sha256 = "11".repeat(32);
        assert!(verify("master", image, bytes).is_err());
        let mut relabeled = sample();
        relabeled.role = "receiver".into();
        assert!(verify("receiver", relabeled, bytes).is_err());
        let mut wrong_version = sample();
        wrong_version.version = "0.2.0".into();
        assert!(verify("master", wrong_version, bytes).is_err());
        let mut image = sample();
        image.segments[0].file = "../app.bin".into();
        assert!(verify("master", image, |_| panic!("must not open")).is_err());
        let mut image = sample();
        image.flash_mb = 4;
        assert!(verify("master", image, bytes).is_err());
    }
}
