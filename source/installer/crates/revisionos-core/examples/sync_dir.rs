use revisionos_core::music_sync::hash58::SigningMode;
use revisionos_core::music_sync::{sync_music_library_with_progress, MusicSyncOptions};
use std::path::PathBuf;

fn main() {
    let mut args = std::env::args().skip(1);
    let Some(root) = args.next() else {
        eprintln!("Usage: sync_dir <ipod_root> [--qemu-zero-hash | --guid <hex>] <audio_or_dir>...");
        std::process::exit(2);
    };

    let mut options = MusicSyncOptions::default();
    let mut inputs = Vec::new();
    while let Some(arg) = args.next() {
        if arg == "--qemu-zero-hash" {
            options.signing_mode_override = Some(SigningMode::ZeroForQemu);
        } else if arg == "--guid" {
            let val = args.next().expect("--guid requires a value");
            options.firewire_guid = Some(val);
            options.save_guid_to_sysinfo = true;
        } else {
            inputs.push(PathBuf::from(arg));
        }
    }

    let report = sync_music_library_with_progress(
        &PathBuf::from(&root),
        &inputs,
        &[],
        &options,
        |ev| println!("[{}/{}] {}: {}", ev.completed, ev.total, ev.step, ev.detail),
        || false,
    )
    .expect("music sync failed");

    println!(
        "SYNC_DONE added={} skipped={} removed={} artwork={} total={} bytes={}",
        report.added_tracks,
        report.skipped_duplicates,
        report.removed_tracks,
        report.artwork_added,
        report.total_tracks,
        report.copied_bytes
    );
}
