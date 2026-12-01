use revisionos_core::installer_update::{check_latest_installer_release, INSTALLER_RELEASES_PAGE};
use serde::Serialize;
use std::sync::{atomic::AtomicBool, Mutex};
use tauri::{ipc::Channel, AppHandle, State};
use tauri_plugin_opener::OpenerExt;

#[derive(Default)]
pub struct UpdateState {
    pub installing: AtomicBool,
    pub latest_url: Mutex<Option<String>>,
}

#[derive(Clone, Copy, Serialize, PartialEq)]
#[serde(rename_all = "snake_case")]
pub enum UpdateMode {
    Automatic,
    Manual,
    Disabled,
}

#[derive(Serialize)]
pub struct UpdateInfo {
    current_version: String,
    version: Option<String>,
    mode: UpdateMode,
    release_url: Option<String>,
    release_notes: Option<String>,
}

#[derive(Serialize)]
pub struct UpdateProgress {
    stage: &'static str,
    downloaded: u64,
    total: Option<u64>,
}

#[tauri::command]
pub async fn check_installer_update(
    app: AppHandle,
    state: State<'_, UpdateState>,
) -> Result<UpdateInfo, String> {
    let current = app.package_info().version.to_string();
    let current_clone = current.clone();
    let check = tauri::async_runtime::spawn_blocking(move || {
        check_latest_installer_release(&current_clone)
    })
    .await
    .map_err(|e| e.to_string())??;

    if let Ok(mut guard) = state.latest_url.lock() {
        *guard = check.release_url.clone();
    }

    Ok(UpdateInfo {
        current_version: current,
        version: check.latest_version,
        mode: UpdateMode::Manual,
        release_url: check.release_url,
        release_notes: check.release_notes,
    })
}

#[tauri::command]
pub async fn install_installer_update(
    _app: AppHandle,
    _on_event: Channel<UpdateProgress>,
) -> Result<(), String> {
    Err("Automatic self-updates are not configured for this build.".into())
}

#[tauri::command]
pub async fn open_installer_download(
    app: AppHandle,
    state: State<'_, UpdateState>,
) -> Result<(), String> {
    let target = state
        .latest_url
        .lock()
        .ok()
        .and_then(|g| g.clone())
        .unwrap_or_else(|| INSTALLER_RELEASES_PAGE.to_string());
    app.opener()
        .open_url(target, None::<&str>)
        .map_err(|e| e.to_string())
}
