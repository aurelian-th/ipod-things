mod device;
mod firmware;
mod game_catalog;
mod games;
mod install;
mod music;
mod package;
mod store;
mod theme;
mod themes_cmd;
mod updates;
mod usb_permissions;

// Disk Mode commands run on separate blocking workers. Keep a game install
// exclusive through its last rename, including against an eject request.
static GAME_INSTALL: std::sync::RwLock<()> = std::sync::RwLock::new(());

fn reserve_drive_operation() -> Result<std::sync::RwLockReadGuard<'static, ()>, String> {
    GAME_INSTALL
        .try_read()
        .map_err(|_| "Wait for the game installation to finish.".into())
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    revisionos_core::migration::migrate_legacy_app_dirs(&[]);
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_opener::init())
        .manage(updates::UpdateState::default())
        .manage(device::UsbState::default())
        .manage(package::PackageState::default())
        .manage(firmware::FirmwareState::default())
        .manage(install::InstallState::default())
        .manage(store::StoreTaskState::default())
        .manage(music::MusicSyncTaskState::default())
        .manage(games::GamesState::default())
        .setup(|app| {
            use tauri::Manager;
            let dirs: Vec<_> = [
                app.path().app_data_dir(),
                app.path().app_cache_dir(),
                app.path().app_config_dir(),
                app.path().app_local_data_dir(),
            ]
            .into_iter()
            .flatten()
            .collect();
            revisionos_core::migration::migrate_legacy_app_dirs(&dirs);
            Ok(())
        })
        .on_window_event(|window, event| {
            use tauri::Manager;
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                if window
                    .state::<install::InstallState>()
                    .running
                    .load(std::sync::atomic::Ordering::Acquire)
                    || window
                        .state::<updates::UpdateState>()
                        .installing
                        .load(std::sync::atomic::Ordering::Acquire)
                    || window
                        .state::<games::GamesState>()
                        .running
                        .load(std::sync::atomic::Ordering::Acquire)
                    || window
                        .state::<music::MusicSyncTaskState>()
                        .running
                        .load(std::sync::atomic::Ordering::Acquire)
                {
                    api.prevent_close();
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            usb_permissions::usb_permissions_ready,
            usb_permissions::enable_usb_access,
            device::discover_devices,
            device::check_device,
            package::choose_local_package,
            package::prepare_package,
            firmware::choose_firmware,
            firmware::cached_firmware,
            install::install,
            install::diagnostics::save_debug_zip,
            updates::check_installer_update,
            updates::install_installer_update,
            updates::open_installer_download,
            install::cancel_install,
            store::fetch_revision_catalog,
            store::detect_ipod_drives,
            store::pick_ipod_drive,
            store::scan_ipod_drive,
            games::pick_game_sources,
            games::scan_games,
            games::install_games,
            games::cancel_games,
            games::game_authorization_status,
            games::backup_game_data,
            games::set_game_protection,
            games::open_game_backups,
            games::open_game_guide,
            games::pick_game_auth_source,
            games::import_game_auth_source,
            games::authorize_ipod_games,
            themes_cmd::install_catalog_theme,
            themes_cmd::install_local_rvt_files,
            themes_cmd::remove_ipod_theme,
            themes_cmd::compile_and_install_theme,
            themes_cmd::export_custom_theme,
            themes_cmd::pick_rvt_files,
            themes_cmd::pick_font_files,
            themes_cmd::install_font_files,
            themes_cmd::read_image_as_data_url,
            store::eject_ipod_drive,
            store::apply_store_changes,
            store::disk_mode_upgrade_firmware,
            store::import_decrypted_osos,
            store::disk_mode_uninstall,
            store::migrate_ipod_drive,
            store::cancel_store_task,
            store::cached_firmware_status,
            store::list_nor_backups,
            store::open_backups_folder,
            music::scan_ipod_music,
            music::pick_music_files,
            music::pick_music_folders,
            music::inspect_music_paths,
            music::save_ipod_firewire_guid,
            music::sync_ipod_music,
            music::cancel_music_sync
        ])
        .build(tauri::generate_context!())
        .expect("error while building tauri application")
        .run(|app, event| {
            use tauri::Manager;
            if let tauri::RunEvent::ExitRequested { api, .. } = event {
                if app
                    .state::<install::InstallState>()
                    .running
                    .load(std::sync::atomic::Ordering::Acquire)
                    || app
                        .state::<updates::UpdateState>()
                        .installing
                        .load(std::sync::atomic::Ordering::Acquire)
                    || app
                        .state::<games::GamesState>()
                        .running
                        .load(std::sync::atomic::Ordering::Acquire)
                    || app
                        .state::<music::MusicSyncTaskState>()
                        .running
                        .load(std::sync::atomic::Ordering::Acquire)
                {
                    api.prevent_exit();
                }
            }
        });
}
