#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]
mod backup;
mod device;
mod firmware;

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .manage(device::Devices::default())
        .invoke_handler(tauri::generate_handler![
            device::list_ports,
            device::serial_request,
            device::release_port,
            device::probe,
            device::flash,
            firmware::firmware_catalog,
            backup::save_backup,
            backup::load_backup,
            backup::choose_directory,
        ])
        .run(tauri::generate_context!())
        .expect("Unable to start ESP32 KVM");
}
