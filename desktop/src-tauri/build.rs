use std::{env, fs, path::PathBuf};

fn main() {
    // A native binary can be built before bringing up any boards. Embed the
    // firmware available at build time, without copying files into the app tree.
    let root = PathBuf::from("../../dist/firmware");
    println!("cargo:rerun-if-changed={}", root.display());
    let mut source = String::from(
        "fn bundled(role:&str, name:&str)->Option<&'static [u8]>{ match (role,name) {\n",
    );
    for role in ["master", "receiver", "bluetooth"] {
        let dir = root.join(role);
        let manifest = dir.join("manifest.json");
        if !manifest.exists() {
            println!(
                "cargo:warning=No {role} firmware bundled. Select a firmware directory in the application."
            );
            continue;
        }
        let doc: serde_json::Value = serde_json::from_slice(&fs::read(&manifest).unwrap()).unwrap();
        let segments = doc["segments"].as_array().expect("Invalid KVM manifest");
        for name in std::iter::once("manifest.json")
            .chain(segments.iter().map(|s| s["file"].as_str().unwrap()))
        {
            let path = dir.join(name);
            assert!(
                path.file_name().unwrap() == name && path.symlink_metadata().unwrap().is_file(),
                "Expected a plain firmware file"
            );
            let path = path.canonicalize().unwrap();
            source.push_str(&format!(
                "({role:?},{name:?}) => Some(include_bytes!({path:?})),\n"
            ));
        }
    }
    source.push_str("_=>None, }}\n");
    let dest = PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("embedded.rs");
    if fs::read_to_string(&dest).as_deref().ok() != Some(&source) {
        fs::write(dest, source).unwrap();
    }
    tauri_build::build();
}
