//! Native dialogs are the only way to select backup files. Plaintext network
//! configuration never enters these commands; encryption lives in the UI.
use serde::Deserialize;
use std::io::Read;
use tauri_plugin_dialog::DialogExt;

const LIMIT: usize = 32768;

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Envelope {
    format: String,
    iv: String,
    salt: String,
    encrypted: String,
}

fn validate(content: &str) -> Result<(), String> {
    if content.len() > LIMIT {
        return Err("File exceeds the backup size limit.".into());
    }
    let record: Envelope =
        serde_json::from_str(content).map_err(|_| "Select an encrypted ESP32 KVM backup.")?;
    if record.format != "esp32-kvm-v1"
        || record.iv.len() != 16
        || record.salt.len() != 24
        || record.encrypted.is_empty()
    {
        return Err("Invalid encrypted backup.".into());
    }
    Ok(())
}

#[tauri::command]
pub async fn choose_directory(app: tauri::AppHandle) -> Result<Option<String>, String> {
    app.dialog()
        .file()
        .set_title("Choose KVM firmware folder")
        .blocking_pick_folder()
        .map(|file| {
            file.into_path()
                .map(|p| p.to_string_lossy().to_string())
                .map_err(|e| e.to_string())
        })
        .transpose()
}

#[tauri::command]
pub async fn save_backup(app: tauri::AppHandle, content: String) -> Result<bool, String> {
    validate(&content)?;
    let Some(file) = app
        .dialog()
        .file()
        .add_filter("Encrypted KVM backup", &["json"])
        .set_file_name("esp32-kvm-backup.json")
        .blocking_save_file()
    else {
        return Ok(false);
    };
    let path = file.into_path().map_err(|e| e.to_string())?;
    if path.is_symlink() || path.extension().and_then(|e| e.to_str()) != Some("json") {
        return Err("Choose a regular file ending in .json.".into());
    }
    if !std::fs::metadata(&path).is_ok_and(|m| m.len() == content.len() as u64)
        || std::fs::read(&path).as_deref().ok() != Some(content.as_bytes())
    {
        std::fs::write(&path, content).map_err(|e| e.to_string())?;
    }
    Ok(true)
}

#[tauri::command]
pub async fn load_backup(app: tauri::AppHandle) -> Result<Option<String>, String> {
    let Some(file) = app
        .dialog()
        .file()
        .add_filter("Encrypted KVM backup", &["json"])
        .blocking_pick_file()
    else {
        return Ok(None);
    };
    let path = file.into_path().map_err(|e| e.to_string())?;
    if !path.is_file() || path.is_symlink() {
        return Err("Select a regular backup file.".into());
    }
    let mut content = String::new();
    std::fs::File::open(path)
        .map_err(|e| e.to_string())?
        .take((LIMIT + 1) as u64)
        .read_to_string(&mut content)
        .map_err(|e| e.to_string())?;
    validate(&content)?;
    Ok(Some(content))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_encrypted_backups() {
        let mut envelope = serde_json::json!({"format":"esp32-kvm-v1","iv":"i".repeat(16),"salt":"s".repeat(24),"encrypted":"ciphertext"});
        assert!(validate(&envelope.to_string()).is_ok());
        envelope["password"] = "secret".into();
        assert!(validate(&envelope.to_string()).is_err());
        assert!(validate(&"a".repeat(LIMIT + 1)).is_err());
    }
}
