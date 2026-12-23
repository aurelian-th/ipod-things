use revisionos_core::{
    music_sync::{
        hash58::{format_firewire_guid, parse_firewire_guid, write_sysinfo_guid},
        preview_host_audio, scan_music_library, sync_music_library_with_progress,
        HostAudioPreview, MusicLibraryScan, MusicSyncOptions, MusicSyncReport,
    },
    sync::ProgressEvent,
};
use std::{
    path::{Path, PathBuf},
    sync::{
        atomic::{AtomicBool, Ordering},
        Arc,
    },
};
use tauri::{ipc::Channel, AppHandle, State};
use tauri_plugin_dialog::DialogExt;

const APPLE_USB_VID: u16 = 0x05ac;

pub struct MusicSyncTaskState {
    pub cancel: Arc<AtomicBool>,
    pub running: Arc<AtomicBool>,
}

impl Default for MusicSyncTaskState {
    fn default() -> Self {
        Self {
            cancel: Arc::new(AtomicBool::new(false)),
            running: Arc::new(AtomicBool::new(false)),
        }
    }
}

struct RunningFlagGuard(Arc<AtomicBool>);

impl Drop for RunningFlagGuard {
    fn drop(&mut self) {
        self.0.store(false, Ordering::Release);
    }
}

fn detect_usb_firewire_guid() -> Option<String> {
    let devices = rusb::devices().ok()?;
    for device in devices.iter() {
        let Ok(desc) = device.device_descriptor() else {
            continue;
        };
        if desc.vendor_id() != APPLE_USB_VID || !(0x1200..=0x129f).contains(&desc.product_id()) {
            continue;
        }
        let Ok(handle) = device.open() else {
            continue;
        };
        let Ok(serial) = handle.read_serial_number_string_ascii(&desc) else {
            continue;
        };
        let hex_chars: String = serial
            .trim()
            .chars()
            .filter(|c| c.is_ascii_hexdigit())
            .take(16)
            .collect();
        if hex_chars.len() == 16 {
            if let Ok(parsed) = parse_firewire_guid(&hex_chars) {
                return Some(format_firewire_guid(&parsed));
            }
        }
    }
    None
}

#[tauri::command]
pub async fn scan_ipod_music(root: String) -> Result<MusicLibraryScan, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let mut scan = scan_music_library(Path::new(&root)).map_err(|e| e.to_string())?;
        if scan.firewire_guid.is_none() {
            if let Some(usb_guid) = detect_usb_firewire_guid() {
                scan.firewire_guid = Some(usb_guid);
                scan.guid_source = Some("USB serial".to_string());
            }
        }
        Ok(scan)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn pick_music_files(app: AppHandle) -> Result<Vec<String>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(files) = app
            .dialog()
            .file()
            .set_title("Choose audio files to sync")
            .add_filter(
                "Audio files",
                &["flac", "m4a", "m4b", "mp4", "mp3", "wav", "aif", "aiff"],
            )
            .blocking_pick_files()
        else {
            return Ok(Vec::new());
        };

        let mut paths = Vec::with_capacity(files.len());
        for f in files {
            let p = f.into_path().map_err(|e| e.to_string())?;
            paths.push(p.to_string_lossy().into_owned());
        }
        Ok(paths)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn pick_music_folders(app: AppHandle) -> Result<Vec<String>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(folders) = app
            .dialog()
            .file()
            .set_title("Choose music folders to sync")
            .blocking_pick_folders()
        else {
            return Ok(Vec::new());
        };

        let mut paths = Vec::with_capacity(folders.len());
        for f in folders {
            let p = f.into_path().map_err(|e| e.to_string())?;
            paths.push(p.to_string_lossy().into_owned());
        }
        Ok(paths)
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn inspect_music_paths(paths: Vec<String>) -> Result<Vec<HostAudioPreview>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let buf: Vec<PathBuf> = paths.into_iter().map(PathBuf::from).collect();
        preview_host_audio(&buf)
    })
    .await
    .map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn save_ipod_firewire_guid(root: String, guid: String) -> Result<String, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let parsed = parse_firewire_guid(&guid).map_err(|e| e.to_string())?;
        write_sysinfo_guid(Path::new(&root), &parsed).map_err(|e| e.to_string())?;
        Ok(format_firewire_guid(&parsed))
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub async fn sync_ipod_music(
    state: State<'_, MusicSyncTaskState>,
    root: String,
    add_paths: Vec<String>,
    remove_track_ids: Vec<u32>,
    firewire_guid: Option<String>,
    save_guid_to_sysinfo: bool,
    on_event: Channel<ProgressEvent>,
) -> Result<MusicSyncReport, String> {
    if state
        .running
        .compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
        .is_err()
    {
        return Err("A music sync task is already running.".to_string());
    }
    let running_guard = RunningFlagGuard(state.running.clone());
    let cancel = state.cancel.clone();
    cancel.store(false, Ordering::Release);

    tauri::async_runtime::spawn_blocking(move || {
        let _drive = crate::reserve_drive_operation()?;
        let _guard = running_guard;
        let resolved_guid = match firewire_guid {
            Some(g) if !g.trim().is_empty() => Some(g),
            _ => detect_usb_firewire_guid(),
        };
        let options = MusicSyncOptions {
            firewire_guid: resolved_guid,
            save_guid_to_sysinfo,
            signing_mode_override: None,
        };
        let inputs: Vec<PathBuf> = add_paths.into_iter().map(PathBuf::from).collect();
        sync_music_library_with_progress(
            Path::new(&root),
            &inputs,
            &remove_track_ids,
            &options,
            |ev| {
                let _ = on_event.send(ev);
            },
            || cancel.load(Ordering::Acquire),
        )
        .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
pub fn cancel_music_sync(state: State<'_, MusicSyncTaskState>) {
    state.cancel.store(true, Ordering::Release);
}
