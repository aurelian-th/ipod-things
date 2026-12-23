use base64::Engine;
use std::{
    collections::{BTreeMap, HashMap, HashSet},
    fs::{self, File},
    io::Read,
    path::{Component, Path, PathBuf},
};
use zip::ZipArchive;

pub const MAX_WALK_DEPTH: usize = 6;
const MAX_ARCHIVE_BYTES: u64 = 2 * 1024 * 1024 * 1024;
const MAX_ARCHIVE_ENTRIES: usize = 100_000;
const MAX_ARCHIVE_GAMES: usize = 64;
pub const MAX_BUNDLE_BYTES: u64 = 512 * 1024 * 1024;
pub const MAX_BUNDLE_ENTRIES: usize = 20_000;
pub const MAX_MANIFEST_BYTES: u64 = 2 * 1024 * 1024;
pub const MAX_PREVIEW_IMAGE_BYTES: usize = 2 * 1024 * 1024;
pub const MAX_AGGREGATE_PREVIEW_BYTES: usize = 16 * 1024 * 1024;
pub const MAX_SCREENSHOTS: usize = 6;

#[derive(Clone, Debug)]
pub enum InventorySource {
    Dir(PathBuf),
    Zip { archive: PathBuf },
}

#[derive(Clone, Debug)]
pub enum EntryLocator {
    Dir(PathBuf),
    Zip(usize),
}

#[derive(Clone, Debug)]
pub struct InventoryEntry {
    pub rel_path: String,
    pub ci_key: String,
    pub size: u64,
    pub locator: EntryLocator,
}

#[derive(Clone, Debug)]
pub struct BundleInventory {
    pub source: InventorySource,
    pub directories: Vec<String>,
    pub entries: Vec<InventoryEntry>,
    pub total_bytes: u64,
    pub manifest_entry_idx: usize,
    pub fallback_cover: Option<EntryLocator>,
}

/// Verify that no existing component along `path` is a symbolic link.
pub fn ensure_no_symlink_components(path: &Path) -> Result<(), String> {
    let mut cur = PathBuf::new();
    for comp in path.components() {
        cur.push(comp.as_os_str());
        if matches!(comp, Component::Prefix(_) | Component::RootDir) {
            continue;
        }
        match fs::symlink_metadata(&cur) {
            Ok(meta) => {
                if meta.file_type().is_symlink() {
                    return Err(format!("Refusing to follow symlink: {}", cur.display()));
                }
            }
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => break,
            Err(e) => {
                return Err(format!("Failed to inspect {}: {e}", cur.display()));
            }
        }
    }
    Ok(())
}

/// Case-insensitive child lookup that never follows symlinks and surfaces read errors.
pub fn find_child_ci_no_symlink(dir: &Path, target: &str) -> Result<Option<PathBuf>, String> {
    let rd = fs::read_dir(dir)
        .map_err(|e| format!("Failed to read directory {}: {e}", dir.display()))?;
    let mut found = None;
    for entry_res in rd {
        let entry =
            entry_res.map_err(|e| format!("Failed to read entry in {}: {e}", dir.display()))?;
        if entry
            .file_name()
            .to_string_lossy()
            .eq_ignore_ascii_case(target)
        {
            let path = entry.path();
            let meta = fs::symlink_metadata(&path)
                .map_err(|e| format!("Failed to stat {}: {e}", path.display()))?;
            if meta.file_type().is_symlink() {
                return Err(format!("Refusing to follow symlink: {}", path.display()));
            }
            if found.replace(path).is_some() {
                return Err(format!("More than one {target} in {}.", dir.display()));
            }
        }
    }
    Ok(found)
}

pub fn is_archive_path(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .map(|e| e.eq_ignore_ascii_case("ipg") || e.eq_ignore_ascii_case("zip"))
        .unwrap_or(false)
}

pub fn is_mac_artifact(raw_rel: &str) -> bool {
    let normalized = raw_rel.replace('\\', "/");
    for seg in normalized.split('/') {
        if seg.eq_ignore_ascii_case("__MACOSX")
            || seg.eq_ignore_ascii_case(".DS_Store")
            || seg.starts_with("._")
        {
            return true;
        }
    }
    false
}

/// Normalize a bundle-relative path (supporting `./` prefixes) and enforce FAT32 safety.
pub fn normalize_rel_path(raw: &str) -> Result<String, String> {
    if raw.is_empty() || raw.contains('\0') || raw.starts_with('/') || raw.starts_with('\\') {
        return Err(format!("Unsafe path: {raw}"));
    }
    let replaced = raw.replace('\\', "/");
    let mut parts = Vec::new();
    for seg in replaced.split('/') {
        if seg.is_empty() || seg == "." {
            continue;
        }
        if seg == ".." {
            return Err(format!("Path traversal is not allowed: {raw}"));
        }
        if parts.len() >= 64 || seg.encode_utf16().count() > 255 {
            return Err(format!("Path is too long for the iPod: {raw}"));
        }
        validate_fat_component(seg, raw)?;
        parts.push(seg);
    }
    if parts.is_empty() {
        return Err(format!("Empty relative path: {raw}"));
    }
    Ok(parts.join("/"))
}

fn validate_fat_component(seg: &str, full: &str) -> Result<(), String> {
    if seg.ends_with('.') || seg.ends_with(' ') {
        return Err(format!("FAT-unsafe trailing dot or space in path: {full}"));
    }
    for b in seg.bytes() {
        if b < 0x20 || matches!(b, b'<' | b'>' | b':' | b'"' | b'|' | b'?' | b'*') {
            return Err(format!("FAT-unsafe character in path: {full}"));
        }
    }
    let stem = seg.split('.').next().unwrap_or(seg);
    if is_reserved_fat_name(stem) {
        return Err(format!("FAT-reserved device name in path: {full}"));
    }
    Ok(())
}

fn is_reserved_fat_name(stem: &str) -> bool {
    let upper = stem.to_ascii_uppercase();
    matches!(
        upper.as_str(),
        "CON"
            | "PRN"
            | "AUX"
            | "NUL"
            | "COM1"
            | "COM2"
            | "COM3"
            | "COM4"
            | "COM5"
            | "COM6"
            | "COM7"
            | "COM8"
            | "COM9"
            | "LPT1"
            | "LPT2"
            | "LPT3"
            | "LPT4"
            | "LPT5"
            | "LPT6"
            | "LPT7"
            | "LPT8"
            | "LPT9"
    )
}

struct InventoryBuilder {
    entries: Vec<InventoryEntry>,
    seen_files_ci: HashSet<String>,
    seen_dirs_ci: HashMap<String, String>,
    total_bytes: u64,
}

impl InventoryBuilder {
    fn new() -> Self {
        Self {
            entries: Vec::new(),
            seen_files_ci: HashSet::new(),
            seen_dirs_ci: HashMap::new(),
            total_bytes: 0,
        }
    }

    fn record_dir(&mut self, norm_dir: &str) -> Result<(), String> {
        let mut prefix = String::new();
        for seg in norm_dir.split('/') {
            if !prefix.is_empty() {
                prefix.push('/');
            }
            prefix.push_str(seg);
            let ci = prefix.to_ascii_lowercase();
            if self.seen_files_ci.contains(&ci) {
                return Err(format!("Ambiguous case collision in bundle: {norm_dir}"));
            }
            if let Some(existing) = self.seen_dirs_ci.get(&ci) {
                if existing != &prefix {
                    return Err(format!("Ambiguous case collision in bundle: {norm_dir}"));
                }
            } else {
                if self.seen_dirs_ci.len() + self.entries.len() >= MAX_BUNDLE_ENTRIES {
                    return Err(format!(
                        "Bundle exceeds maximum entry count ({MAX_BUNDLE_ENTRIES})."
                    ));
                }
                self.seen_dirs_ci.insert(ci, prefix.clone());
            }
        }
        Ok(())
    }

    fn record_file(
        &mut self,
        norm_rel: String,
        size: u64,
        locator: EntryLocator,
    ) -> Result<(), String> {
        if let Some((parent, _)) = norm_rel.rsplit_once('/') {
            self.record_dir(parent)?;
        }
        if self.seen_dirs_ci.len() + self.entries.len() >= MAX_BUNDLE_ENTRIES {
            return Err(format!(
                "Bundle exceeds maximum entry count ({MAX_BUNDLE_ENTRIES})."
            ));
        }
        let ci_key = norm_rel.to_ascii_lowercase();
        if self.seen_dirs_ci.contains_key(&ci_key) || !self.seen_files_ci.insert(ci_key.clone()) {
            return Err(format!("Ambiguous case collision in bundle: {norm_rel}"));
        }
        self.total_bytes = self
            .total_bytes
            .checked_add(size)
            .ok_or_else(|| "Bundle size overflow.".to_string())?;
        if self.total_bytes > MAX_BUNDLE_BYTES {
            return Err(format!(
                "Bundle exceeds maximum uncompressed size ({} MiB).",
                MAX_BUNDLE_BYTES / (1024 * 1024)
            ));
        }
        self.entries.push(InventoryEntry {
            rel_path: norm_rel,
            ci_key,
            size,
            locator,
        });
        Ok(())
    }

    fn finish(
        mut self,
        source: InventorySource,
        fallback_cover: Option<EntryLocator>,
    ) -> Result<BundleInventory, String> {
        // Keep the manifest last, even inside the private staging folder.
        self.entries.sort_by(|a, b| {
            (a.ci_key == "manifest.plist", &a.rel_path)
                .cmp(&(b.ci_key == "manifest.plist", &b.rel_path))
        });
        let manifest_entry_idx = self
            .entries
            .iter()
            .position(|e| e.ci_key == "manifest.plist")
            .ok_or_else(|| "Bundle is missing Manifest.plist.".to_string())?;
        Ok(BundleInventory {
            source,
            directories: self.seen_dirs_ci.into_values().collect(),
            entries: self.entries,
            total_bytes: self.total_bytes,
            manifest_entry_idx,
            fallback_cover,
        })
    }
}

/// Build an indexed inventory for a directory bundle.
pub fn index_dir_bundle(dir: &Path) -> Result<BundleInventory, String> {
    ensure_no_symlink_components(dir)?;
    let mut builder = InventoryBuilder::new();
    walk_bundle_dir(dir, dir, &mut builder)?;
    builder.finish(InventorySource::Dir(dir.to_path_buf()), None)
}

fn walk_bundle_dir(root: &Path, cur: &Path, builder: &mut InventoryBuilder) -> Result<(), String> {
    let rd = fs::read_dir(cur)
        .map_err(|e| format!("Failed to read directory {}: {e}", cur.display()))?;
    let mut paths = Vec::new();
    for entry_res in rd {
        let entry =
            entry_res.map_err(|e| format!("Failed to read entry in {}: {e}", cur.display()))?;
        if paths.len() >= MAX_BUNDLE_ENTRIES {
            return Err(format!("Too many files in {}", cur.display()));
        }
        paths.push(entry.path());
    }
    paths.sort();

    for path in paths {
        let meta = fs::symlink_metadata(&path)
            .map_err(|e| format!("Failed to stat {}: {e}", path.display()))?;
        let rel = path
            .strip_prefix(root)
            .map_err(|e| format!("Relative path error: {e}"))?;
        let rel_raw = rel.to_string_lossy().replace('\\', "/");
        if is_mac_artifact(&rel_raw) {
            continue;
        }
        if meta.file_type().is_symlink() {
            return Err(format!("Bundle contains symlink: {rel_raw}"));
        }
        let norm = normalize_rel_path(&rel_raw)?;
        if meta.is_dir() {
            builder.record_dir(&norm)?;
            walk_bundle_dir(root, &path, builder)?;
        } else if meta.is_file() {
            builder.record_file(norm, meta.len(), EntryLocator::Dir(path))?;
        } else {
            return Err(format!(
                "Bundle contains unsupported special file: {rel_raw}"
            ));
        }
    }
    Ok(())
}

/// Discover and index all game bundles inside a ZIP or `.ipg` archive.
pub fn index_zip_archive(
    archive_path: &Path,
    warnings: &mut Vec<String>,
) -> Vec<Result<BundleInventory, String>> {
    if let Err(e) = ensure_no_symlink_components(archive_path) {
        warnings.push(e);
        return Vec::new();
    }
    let meta = match fs::symlink_metadata(archive_path) {
        Ok(m) => m,
        Err(e) => {
            warnings.push(format!(
                "Could not stat archive {}: {e}",
                archive_path.display()
            ));
            return Vec::new();
        }
    };
    if !meta.file_type().is_file() {
        warnings.push(format!(
            "Archive is not a regular file: {}",
            archive_path.display()
        ));
        return Vec::new();
    }
    if meta.len() > MAX_ARCHIVE_BYTES {
        warnings.push(format!(
            "Archive exceeds {} MiB limit: {}",
            MAX_ARCHIVE_BYTES / (1024 * 1024),
            archive_path.display()
        ));
        return Vec::new();
    }

    let file = match File::open(archive_path) {
        Ok(f) => f,
        Err(e) => {
            warnings.push(format!(
                "Could not open archive {}: {e}",
                archive_path.display()
            ));
            return Vec::new();
        }
    };
    let mut zip = match ZipArchive::new(file) {
        Ok(z) => z,
        Err(e) => {
            warnings.push(format!(
                "Invalid ZIP/IPG archive {}: {e}",
                archive_path.display()
            ));
            return Vec::new();
        }
    };

    if zip.len() > MAX_ARCHIVE_ENTRIES {
        warnings.push(format!("Too many entries in {}", archive_path.display()));
        return Vec::new();
    }

    // Read each header once. Assign files to the closest enclosing manifest,
    // including archives where the manifest follows the executable.
    let mut items = Vec::with_capacity(zip.len());
    let mut builders = BTreeMap::new();
    let mut root_cover = None;
    for i in 0..zip.len() {
        let entry = match zip.by_index(i) {
            Ok(e) => e,
            Err(e) => {
                return vec![Err(format!(
                    "Cannot read {} entry {i}: {e}",
                    archive_path.display()
                ))]
            }
        };
        if is_mac_artifact(entry.name()) || (entry.is_dir() && entry.name() == "./") {
            continue;
        }
        if entry.is_symlink() {
            return vec![Err(format!("Archive contains symlink: {}", entry.name()))];
        }
        let path = match normalize_rel_path(entry.name()) {
            Ok(n) => n,
            Err(e) => return vec![Err(e)],
        };
        if !entry.is_dir() {
            let (parent, leaf) = path.rsplit_once('/').unwrap_or(("", &path));
            if leaf.eq_ignore_ascii_case("Manifest.plist") {
                if builders
                    .insert(parent.to_ascii_lowercase(), Ok(InventoryBuilder::new()))
                    .is_some()
                {
                    return vec![Err(format!("Multiple manifests in {parent}."))];
                }
                if builders.len() > MAX_ARCHIVE_GAMES {
                    return vec![Err("Too many game folders in one archive.".to_string())];
                }
            } else if is_cover_rel(&path) {
                root_cover = Some(EntryLocator::Zip(i));
            }
        }
        items.push((i, path, entry.is_dir(), entry.size()));
    }
    if builders.is_empty() {
        return vec![Err(format!(
            "No Manifest.plist found in {}",
            archive_path.display()
        ))];
    }
    for (idx, path, is_dir, size) in items {
        let mut parent = path.as_str();
        loop {
            parent = parent.rsplit_once('/').map_or("", |(p, _)| p);
            if let Some(result) = builders.get_mut(&parent.to_ascii_lowercase()) {
                if let Ok(builder) = result {
                    let rel = if parent.is_empty() {
                        &path[..]
                    } else {
                        &path[parent.len() + 1..]
                    };
                    let record = if is_dir {
                        builder.record_dir(rel)
                    } else {
                        builder.record_file(rel.to_string(), size, EntryLocator::Zip(idx))
                    };
                    if let Err(error) = record {
                        *result = Err(error);
                    }
                }
                break;
            }
            if parent.is_empty() {
                break;
            }
        }
    }

    let single = builders.len() == 1;
    builders
        .into_iter()
        .map(|(prefix, result)| {
            let cover = if single && !prefix.is_empty() {
                root_cover.clone()
            } else {
                None
            };
            result?.finish(
                InventorySource::Zip {
                    archive: archive_path.to_path_buf(),
                },
                cover,
            )
        })
        .collect()
}

impl BundleInventory {
    pub fn read_manifest_bytes(&self) -> Result<Vec<u8>, String> {
        let entry = &self.entries[self.manifest_entry_idx];
        self.read_locator_bounded(&entry.locator, MAX_MANIFEST_BYTES)
    }

    pub fn read_locator_bounded(
        &self,
        locator: &EntryLocator,
        max_bytes: u64,
    ) -> Result<Vec<u8>, String> {
        match (locator, &self.source) {
            (EntryLocator::Dir(path), _) => read_file_bounded(path, max_bytes),
            (EntryLocator::Zip(idx), InventorySource::Zip { archive }) => {
                let file = File::open(archive)
                    .map_err(|e| format!("Failed to open archive {}: {e}", archive.display()))?;
                let mut zip = ZipArchive::new(file)
                    .map_err(|e| format!("Failed to open ZIP {}: {e}", archive.display()))?;
                read_zip_entry_bounded(&mut zip, *idx, max_bytes)
            }
            _ => Err("Mismatched inventory entry locator.".to_string()),
        }
    }

    pub fn read_previews(&self, budget: &mut usize) -> (Option<String>, Vec<String>) {
        if *budget == 0 {
            return (None, Vec::new());
        }
        let mut zip_handle = match &self.source {
            InventorySource::Zip { archive } => File::open(archive)
                .ok()
                .and_then(|f| ZipArchive::new(f).ok()),
            InventorySource::Dir(_) => None,
        };

        let cover_locator = self
            .entries
            .iter()
            .find(|e| is_cover_rel(&e.rel_path))
            .map(|e| &e.locator)
            .or(self.fallback_cover.as_ref());

        let cover =
            cover_locator.and_then(|loc| read_preview_with_budget(loc, &mut zip_handle, budget));

        let mut screenshot_locs: BTreeMap<&str, &EntryLocator> = BTreeMap::new();
        for entry in &self.entries {
            if is_screenshot_rel(&entry.rel_path) {
                screenshot_locs.insert(&entry.ci_key, &entry.locator);
            }
        }

        let mut screenshots = Vec::new();
        for loc in screenshot_locs.into_values().take(MAX_SCREENSHOTS) {
            if *budget == 0 {
                break;
            }
            if let Some(url) = read_preview_with_budget(loc, &mut zip_handle, budget) {
                screenshots.push(url);
            }
        }
        (cover, screenshots)
    }
}

fn read_preview_with_budget(
    locator: &EntryLocator,
    zip_handle: &mut Option<ZipArchive<File>>,
    budget: &mut usize,
) -> Option<String> {
    let limit = (*budget).min(MAX_PREVIEW_IMAGE_BYTES) as u64;
    if limit == 0 {
        return None;
    }
    let bytes = match locator {
        EntryLocator::Dir(path) => read_file_bounded(path, limit).ok()?,
        EntryLocator::Zip(idx) => {
            let zip = zip_handle.as_mut()?;
            read_zip_entry_bounded(zip, *idx, limit).ok()?
        }
    };
    let encoded = encode_image_data_url(&bytes)?;
    *budget = budget.saturating_sub(bytes.len());
    Some(encoded)
}

pub fn read_file_bounded(path: &Path, max_bytes: u64) -> Result<Vec<u8>, String> {
    let meta = fs::symlink_metadata(path)
        .map_err(|e| format!("Failed to stat {}: {e}", path.display()))?;
    if meta.file_type().is_symlink() {
        return Err(format!("Refusing to follow symlink: {}", path.display()));
    }
    if !meta.file_type().is_file() {
        return Err(format!("Not a regular file: {}", path.display()));
    }
    if meta.len() > max_bytes {
        return Err(format!(
            "File {} exceeds limit of {} bytes.",
            path.display(),
            max_bytes
        ));
    }
    let mut buf = Vec::with_capacity(meta.len() as usize);
    File::open(path)
        .map_err(|e| format!("Failed to open {}: {e}", path.display()))?
        .take(max_bytes + 1)
        .read_to_end(&mut buf)
        .map_err(|e| format!("Failed to read {}: {e}", path.display()))?;
    if buf.len() as u64 > max_bytes {
        return Err(format!(
            "File {} exceeds limit of {} bytes.",
            path.display(),
            max_bytes
        ));
    }
    Ok(buf)
}

fn read_zip_entry_bounded(
    zip: &mut ZipArchive<File>,
    idx: usize,
    max_bytes: u64,
) -> Result<Vec<u8>, String> {
    let entry = zip
        .by_index(idx)
        .map_err(|e| format!("Failed to read ZIP entry #{idx}: {e}"))?;
    if entry.is_dir() {
        return Err(format!("ZIP entry #{idx} is a directory."));
    }
    if entry.size() > max_bytes {
        return Err(format!(
            "ZIP entry #{idx} exceeds limit of {max_bytes} bytes."
        ));
    }
    let mut buf = Vec::with_capacity(entry.size() as usize);
    entry
        .take(max_bytes + 1)
        .read_to_end(&mut buf)
        .map_err(|e| format!("Failed to read ZIP entry #{idx}: {e}"))?;
    if buf.len() as u64 > max_bytes {
        return Err(format!(
            "ZIP entry #{idx} exceeds limit of {max_bytes} bytes."
        ));
    }
    Ok(buf)
}

fn encode_image_data_url(bytes: &[u8]) -> Option<String> {
    if bytes.is_empty() || bytes.len() > MAX_PREVIEW_IMAGE_BYTES {
        return None;
    }
    let (image, mime) = revisionos_core::rvt_packer::decode_theme_image(bytes).ok()?;
    if !matches!(mime, "image/jpeg" | "image/png") || image.width() > 2048 || image.height() > 2048
    {
        return None;
    }
    let b64 = base64::engine::general_purpose::STANDARD.encode(bytes);
    Some(format!("data:{mime};base64,{b64}"))
}

fn is_cover_rel(rel: &str) -> bool {
    !rel.contains('/')
        && (rel.eq_ignore_ascii_case("iTunesArtwork")
            || rel.eq_ignore_ascii_case("iTunesArtwork.png")
            || rel.eq_ignore_ascii_case("iTunesArtwork.jpg"))
}

fn is_screenshot_rel(rel: &str) -> bool {
    if let Some((dir, file)) = rel.split_once('/') {
        dir.eq_ignore_ascii_case("Screenshots")
            && !file.contains('/')
            && is_screenshot_filename(file)
    } else {
        is_screenshot_filename(rel)
    }
}

fn is_screenshot_filename(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    lower.starts_with("screenshot")
        && (lower.ends_with(".png") || lower.ends_with(".jpg") || lower.ends_with(".jpeg"))
}
