// inject.rs — FFI to the C++ manual mapper and kdmapper static libraries.
#![allow(dead_code)]
use std::ffi::OsString;
use std::os::windows::ffi::OsStrExt;

extern "C" {
    fn bnny_inject_main(argc: i32, argv: *mut *mut u16) -> i32;
    fn bnny_map_driver_file(
        path: *const u16,
        entry_status: *mut u32,
        pool_tag: u32,
        stage_out: *mut i32,
    ) -> u64;
    fn bnny_unload_provider();
}

fn wide(s: &str) -> Vec<u16> {
    OsString::from(s).encode_wide().chain(std::iter::once(0)).collect()
}

/// Runs the injector in this process with the given arguments and returns its
/// exit code. stdout is captured by redirecting at the caller instead (the
/// worker process path); in-process use is for probes/selftests.
pub fn inject_main(args: &[String]) -> i32 {
    let mut keep: Vec<Vec<u16>> = Vec::new();
    keep.push(wide("BnnyMenu.exe --inject"));
    for a in args {
        keep.push(wide(a));
    }
    let mut ptrs: Vec<*mut u16> = keep.iter_mut().map(|v| v.as_mut_ptr()).collect();
    unsafe { bnny_inject_main(ptrs.len() as i32, ptrs.as_mut_ptr()) }
}

/// Maps be_shield.sys through kdmapper. Returns the mapped base or 0.
pub fn map_driver(path: &str, pool_tag: u32) -> (u64, u32, i32) {
    let w = wide(path);
    let mut entry: u32 = 0;
    let mut stage: i32 = 0;
    let base = unsafe { bnny_map_driver_file(w.as_ptr(), &mut entry, pool_tag, &mut stage) };
    (base, entry, stage)
}

pub fn unload_provider() {
    unsafe { bnny_unload_provider() };
}
