//! Windows: the editor's icon, name and version, which Explorer and the task bar show
//! (packaging/windows/hwvx.ico, as the game's). Needs windres (MinGW-w64) for the GNU target;
//! without it the program is the same but for that.
use std::path::Path;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");
    let ico = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../packaging/windows/hwvx.ico");
    println!("cargo:rerun-if-changed={}", ico.display());
    let var = |k: &str| std::env::var(k).unwrap_or_default();
    if var("CARGO_CFG_WINDOWS").is_empty() && var("CARGO_CFG_TARGET_OS") != "windows" || var("CARGO_CFG_TARGET_ENV") != "gnu" {
        return;
    }
    let out = std::path::PathBuf::from(var("OUT_DIR"));
    let version = var("CARGO_PKG_VERSION");
    let commas = version.split('.').chain(["0"]).collect::<Vec<_>>().join(",");
    let rc = format!(
        r#"1 ICON "{}"
1 VERSIONINFO
FILEVERSION {commas}
PRODUCTVERSION {commas}
FILEOS 0x40004
FILETYPE 1
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904B0"
        BEGIN
            VALUE "CompanyName", "HWVX-SDL (fan-made port)"
            VALUE "FileDescription", "HWVX Editor"
            VALUE "FileVersion", "{version}"
            VALUE "InternalName", "hwvx-browser"
            VALUE "LegalCopyright", "The port: MIT License, Alaxend0l and contributors"
            VALUE "OriginalFilename", "HWVX Editor.exe"
            VALUE "ProductName", "HWVX Editor"
            VALUE "ProductVersion", "{version}"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x409, 1200
    END
END
"#,
        ico.display().to_string().replace('\\', "/")
    );
    let (src, obj) = (out.join("editor.rc"), out.join("editor-res.o"));
    let made = std::fs::write(&src, rc).is_ok()
        && ["x86_64-w64-mingw32-windres", "windres"].iter().any(|w| Command::new(w).arg(&src).arg("-O").arg("coff").arg("-o").arg(&obj).status().is_ok_and(|s| s.success()));
    if made {
        println!("cargo:rustc-link-arg-bins={}", obj.display());
    } else {
        println!("cargo:warning=no windres: the editor has no icon of its own");
    }
}
