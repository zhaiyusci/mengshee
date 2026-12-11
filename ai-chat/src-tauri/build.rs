fn main() {
    // The release executable embeds these files; a frontend-only hotfix must
    // invalidate Cargo's cached build even when no Rust source has changed.
    println!("cargo:rerun-if-changed=../src");
    if std::path::Path::new("../src/latex-editor/document.html").is_file() {
        println!("cargo:rustc-env=MENGSHEE_LATEX_EDITOR_BUNDLED=1");
    }
    tauri_build::build()
}
