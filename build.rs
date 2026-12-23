// build.rs — links the C++ static libraries that live inside BnnyMenu.exe.
// kdmapper_lib: provider + manual driver map. bnny_inject_lib: the ring-0 PE mapper.
// Both are built by release.ps1 (CMake) before cargo.
use std::path::Path;

fn link(name: &str, dir: &str) {
    let p = Path::new(dir);
    if p.exists() {
        println!("cargo:rustc-link-search=native={}", p.display());
    }
    println!("cargo:rustc-link-lib=static={}", name);
}

fn main() {
    println!("cargo:rerun-if-changed=tools/kdmapper/bnny_map.cpp");
    println!("cargo:rerun-if-changed=src/inject/main.cpp");

    link("kdmapper_lib", "tools/kdmapper/build/Release");
    link("bnny_inject_lib", "src/inject/build/Release");

    // System libraries the C++ sides import.
    for lib in [
        "psapi", "version", "dbghelp", "user32", "gdi32", "dwmapi", "shell32", "advapi32",
        "ole32", "oleaut32", "winhttp", "bcrypt",
    ] {
        println!("cargo:rustc-link-lib={}", lib);
    }
    println!("cargo:rustc-link-arg=/STACK:0x800000");
}
