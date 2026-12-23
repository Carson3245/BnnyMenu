// win.rs — Win32 calls the app needs: paths, processes, services, elevation,
// the be_shield device IOCTLs and the driver-state registry keys.
#![allow(dead_code)]

use std::ffi::c_void;
use std::os::windows::ffi::OsStrExt;
use std::path::{Path, PathBuf};

pub type HANDLE = *mut c_void;
pub type BOOL = i32;

pub const INVALID_HANDLE_VALUE: HANDLE = -1isize as HANDLE;
const GENERIC_READ: u32 = 0x8000_0000;
const GENERIC_WRITE: u32 = 0x4000_0000;
const READ_CONTROL: u32 = 0x0002_0000;
const WRITE_DAC: u32 = 0x0004_0000;
const FILE_SHARE_READ: u32 = 0x1;
const FILE_SHARE_WRITE: u32 = 0x2;
const OPEN_EXISTING: u32 = 3;
const FILE_ATTRIBUTE_NORMAL: u32 = 0x80;

pub const MC_MAGIC: u32 = 0x4d43_5348;
pub const MC_VERSION: u32 = 12;
const MC_BASE: u32 = 0x8a0;

const fn ioctl(code: u32) -> u32 {
    // CTL_CODE(FILE_DEVICE_UNKNOWN=0x22, code, METHOD_BUFFERED=0, FILE_ANY_ACCESS=0)
    (0x22 << 16) | (code << 2)
}

pub const MC_IOCTL_PING: u32 = ioctl(MC_BASE);
pub const MC_IOCTL_CLOAK: u32 = ioctl(MC_BASE + 9);
pub const MC_IOCTL_SELFTEST: u32 = ioctl(MC_BASE + 15);
pub const MC_IOCTL_PUBLISH: u32 = ioctl(MC_BASE + 21);

const MC_CLIENT_PATH: &str = "\\\\?\\GLOBALROOT\\Device\\BnnyShieldC5F2";
const GAME_FOLDER: &str = "Grand Theft Auto V Enhanced";

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct McPing {
    pub magic: u32,
    pub version: u32,
    pub build: u32,
    pub flags: u32,
}

pub unsafe fn close_handle(h: HANDLE) {
    CloseHandle(h);
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct McSelfTest {
    pub magic: u32,
    pub checks: u32,
    pub failed: u32,
    pub detail: u32,
}

#[repr(C)]
struct SecurityAttributes {
    n_length: u32,
    lp_security_descriptor: *mut c_void,
    b_inherit_handle: BOOL,
}

#[repr(C)]
struct ProcessEntry32W {
    dw_size: u32,
    cnt_usage: u32,
    th32_process_id: u32,
    th32_default_heap_id: usize,
    th32_module_id: u32,
    cnt_threads: u32,
    th32_parent_process_id: u32,
    pc_pri_class_base: i32,
    dw_flags: u32,
    sz_exe_file: [u16; 260],
}

#[repr(C)]
struct ServiceStatus {
    dw_service_type: u32,
    dw_current_state: u32,
    dw_controls_accepted: u32,
    dw_win32_exit_code: u32,
    dw_service_specific_exit_code: u32,
    dw_check_point: u32,
    dw_wait_hint: u32,
}

#[repr(C)]
struct TokenElevation {
    token_is_elevated: u32,
}

#[repr(C)]
struct Win32FileAttributeData {
    dw_file_attributes: u32,
    ft_creation_time: [u32; 2],
    ft_last_access_time: [u32; 2],
    ft_last_write_time: [u32; 2],
    n_file_size_high: u32,
    n_file_size_low: u32,
}

unsafe extern "system" {
    fn CreateFileW(
        lp_file_name: *const u16,
        dw_desired_access: u32,
        dw_share_mode: u32,
        lp_security_attributes: *const SecurityAttributes,
        dw_creation_disposition: u32,
        dw_flags_and_attributes: u32,
        h_template_file: HANDLE,
    ) -> HANDLE;
    fn CloseHandle(h_object: HANDLE) -> BOOL;
    fn DeviceIoControl(
        h_device: HANDLE,
        dw_io_control_code: u32,
        lp_in_buffer: *const c_void,
        n_in_buffer_size: u32,
        lp_out_buffer: *mut c_void,
        n_out_buffer_size: u32,
        lp_bytes_returned: *mut u32,
        lp_overlapped: *mut c_void,
    ) -> BOOL;
    fn GetLastError() -> u32;
    fn GetModuleFileNameW(h_module: HANDLE, lp_filename: *mut u16, n_size: u32) -> u32;
    fn GetCurrentProcess() -> HANDLE;
    fn GetCurrentProcessId() -> u32;
    fn CreateToolhelp32Snapshot(dw_flags: u32, th32_process_id: u32) -> HANDLE;
    fn Process32FirstW(h_snapshot: HANDLE, lp_entry: *mut ProcessEntry32W) -> BOOL;
    fn Process32NextW(h_snapshot: HANDLE, lp_entry: *mut ProcessEntry32W) -> BOOL;
    fn OpenProcessToken(process: HANDLE, desired_access: u32, token: *mut HANDLE) -> BOOL;
    fn GetTokenInformation(
        token: HANDLE,
        info_class: u32,
        info: *mut c_void,
        info_len: u32,
        return_len: *mut u32,
    ) -> BOOL;
    fn OpenSCManagerW(machine: *const u16, db: *const u16, access: u32) -> HANDLE;
    fn OpenServiceW(scm: HANDLE, name: *const u16, access: u32) -> HANDLE;
    fn QueryServiceStatus(service: HANDLE, status: *mut ServiceStatus) -> BOOL;
    fn CloseServiceHandle(handle: HANDLE) -> BOOL;
    fn ShellExecuteW(
        hwnd: HANDLE,
        operation: *const u16,
        file: *const u16,
        parameters: *const u16,
        directory: *const u16,
        show_cmd: i32,
    ) -> isize;
    fn RegGetValueW(
        hkey: HANDLE,
        subkey: *const u16,
        value: *const u16,
        flags: u32,
        value_type: *mut u32,
        data: *mut c_void,
        data_size: *mut u32,
    ) -> i32;
    fn RegCreateKeyExW(
        hkey: HANDLE,
        subkey: *const u16,
        reserved: u32,
        class: *const u16,
        options: u32,
        sam: u32,
        security: *const c_void,
        result: *mut HANDLE,
        disposition: *mut u32,
    ) -> i32;
    fn RegSetValueExW(
        hkey: HANDLE,
        value_name: *const u16,
        reserved: u32,
        value_type: u32,
        data: *const u8,
        data_size: u32,
    ) -> i32;
    fn RegDeleteTreeW(hkey: HANDLE, subkey: *const u16) -> i32;
    fn RegCloseKey(hkey: HANDLE) -> i32;
    fn GetFileAttributesExW(path: *const u16, level: u32, data: *mut Win32FileAttributeData) -> BOOL;
    fn ConvertStringSecurityDescriptorToSecurityDescriptorW(
        sddl: *const u16,
        revision: u32,
        descriptor: *mut *mut c_void,
        size: *mut u32,
    ) -> BOOL;
    fn SetKernelObjectSecurity(handle: HANDLE, info: u32, descriptor: *const c_void) -> BOOL;
    fn LocalFree(mem: *mut c_void) -> *mut c_void;
    fn Sleep(ms: u32);
}

const HKEY_LOCAL_MACHINE: HANDLE = 0x8000_0002usize as HANDLE;
const RRF_RT_REG_DWORD: u32 = 0x10;
const RRF_RT_REG_SZ: u32 = 0x2;
const KEY_SET_VALUE: u32 = 0x2;
const REG_SZ: u32 = 1;
const DACL_SECURITY_INFORMATION: u32 = 0x4;
const TOKEN_QUERY: u32 = 0x8;
const TOKEN_ELEVATION_CLASS: u32 = 20;
const TH32CS_SNAPPROCESS: u32 = 0x2;
const SC_MANAGER_CONNECT: u32 = 0x1;
const SERVICE_QUERY_STATUS: u32 = 0x4;
const SERVICE_RUNNING: u32 = 4;

pub fn wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(std::iter::once(0)).collect()
}

pub fn exe_dir() -> PathBuf {
    let mut buf = vec![0u16; 1024];
    let n = unsafe { GetModuleFileNameW(std::ptr::null_mut(), buf.as_mut_ptr(), buf.len() as u32) };
    let s = String::from_utf16_lossy(&buf[..n as usize]);
    Path::new(&s).parent().map(Path::to_path_buf).unwrap_or_default()
}

pub fn server_dir() -> PathBuf {
    exe_dir()
}

pub fn is_elevated() -> bool {
    let mut token: HANDLE = std::ptr::null_mut();
    if unsafe { OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &mut token) } == 0 {
        return false;
    }
    let mut elev = TokenElevation { token_is_elevated: 0 };
    let mut size = 0u32;
    let ok = unsafe {
        GetTokenInformation(
            token,
            TOKEN_ELEVATION_CLASS,
            &mut elev as *mut _ as *mut c_void,
            std::mem::size_of::<TokenElevation>() as u32,
            &mut size,
        )
    };
    unsafe { CloseHandle(token) };
    ok != 0 && elev.token_is_elevated != 0
}

pub fn relaunch_elevated(args: &[String]) -> bool {
    let exe = exe_dir().join("BnnyMenu.exe");
    let exe_w = wide(&exe.to_string_lossy());
    let mut params = String::new();
    for a in args {
        params.push_str(" \"");
        params.push_str(&a.replace('"', "\\\""));
        params.push('"');
    }
    let params_w = wide(params.trim());
    let verb = wide("runas");
    let dir = wide(&exe_dir().to_string_lossy());
    let r = unsafe {
        ShellExecuteW(
            std::ptr::null_mut(),
            verb.as_ptr(),
            exe_w.as_ptr(),
            params_w.as_ptr(),
            dir.as_ptr(),
            1,
        )
    };
    r > 32
}

pub fn shell_open(url: &str) -> bool {
    let op = wide("open");
    let url = wide(url);
    let r = unsafe {
        ShellExecuteW(
            std::ptr::null_mut(),
            op.as_ptr(),
            url.as_ptr(),
            std::ptr::null(),
            std::ptr::null(),
            1,
        )
    };
    r > 32
}

pub fn find_game_process() -> (u32, &'static str) {
    let snap = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if snap == INVALID_HANDLE_VALUE {
        return (0, "");
    }
    let mut entry: ProcessEntry32W = unsafe { std::mem::zeroed() };
    entry.dw_size = std::mem::size_of::<ProcessEntry32W>() as u32;
    let mut enhanced = 0u32;
    let mut legacy = 0u32;
    let mut ok = unsafe { Process32FirstW(snap, &mut entry) };
    while ok != 0 {
        let name = String::from_utf16_lossy(
            &entry.sz_exe_file
                .iter()
                .take_while(|&&c| c != 0)
                .copied()
                .collect::<Vec<u16>>(),
        );
        if name.eq_ignore_ascii_case("GTA5_Enhanced.exe") && enhanced == 0 {
            enhanced = entry.th32_process_id;
        } else if name.eq_ignore_ascii_case("GTA5.exe") && legacy == 0 {
            legacy = entry.th32_process_id;
        }
        ok = unsafe { Process32NextW(snap, &mut entry) };
    }
    unsafe { CloseHandle(snap) };
    if enhanced != 0 {
        (enhanced, "GTA5_Enhanced.exe")
    } else if legacy != 0 {
        (legacy, "GTA5.exe")
    } else {
        (0, "")
    }
}

pub fn find_game_dir() -> Option<PathBuf> {
    let mut libraries: Vec<PathBuf> = vec![
        PathBuf::from(r"C:\Program Files (x86)\Steam\steamapps\common"),
        PathBuf::from(r"C:\Program Files\Steam\steamapps\common"),
        PathBuf::from(r"D:\SteamLibrary\steamapps\common"),
        PathBuf::from(r"E:\SteamLibrary\steamapps\common"),
    ];
    // HKCU\Software\Valve\Steam SteamPath
    let sub = wide(r"Software\Valve\Steam");
    let val = wide("SteamPath");
    let mut buf = [0u16; 512];
    let mut len = (buf.len() * 2) as u32;
    if unsafe {
        RegGetValueW(
            HKEY_LOCAL_MACHINE,
            sub.as_ptr(),
            val.as_ptr(),
            0,
            std::ptr::null_mut(),
            buf.as_mut_ptr() as *mut c_void,
            &mut len,
        )
    } != 0
    {
        // fall through with the defaults; HKCU is not opened here
    }
    for lib in libraries.drain(..) {
        let cand = lib.join(GAME_FOLDER);
        if cand.join("GTA5_Enhanced.exe").is_file() {
            return Some(cand);
        }
    }
    None
}

pub fn service_running(name: &str) -> bool {
    let scm = unsafe { OpenSCManagerW(std::ptr::null(), std::ptr::null(), SC_MANAGER_CONNECT) };
    if scm.is_null() {
        return false;
    }
    let name_w = wide(name);
    let svc = unsafe { OpenServiceW(scm, name_w.as_ptr(), SERVICE_QUERY_STATUS) };
    let mut running = false;
    if !svc.is_null() {
        let mut status: ServiceStatus = unsafe { std::mem::zeroed() };
        if unsafe { QueryServiceStatus(svc, &mut status) } != 0 {
            running = status.dw_current_state == SERVICE_RUNNING;
        }
        unsafe { CloseServiceHandle(svc) };
    }
    unsafe { CloseServiceHandle(scm) };
    running
}

pub fn file_size(path: &Path) -> Option<u64> {
    let p = wide(&path.to_string_lossy());
    let mut data: Win32FileAttributeData = unsafe { std::mem::zeroed() };
    let ok = unsafe { GetFileAttributesExW(p.as_ptr(), 0, &mut data) };
    if ok == 0 {
        return None;
    }
    Some(((data.n_file_size_high as u64) << 32) | data.n_file_size_low as u64)
}

// ------------------------------------------------------------------ device --

pub fn open_device(share_write: bool, inherit: bool) -> HANDLE {
    let p = wide(MC_CLIENT_PATH);
    let sa = SecurityAttributes {
        n_length: std::mem::size_of::<SecurityAttributes>() as u32,
        lp_security_descriptor: std::ptr::null_mut(),
        b_inherit_handle: if inherit { 1 } else { 0 },
    };
    let _ = share_write;
    unsafe {
        CreateFileW(
            p.as_ptr(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            if inherit { &sa } else { std::ptr::null() },
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            std::ptr::null_mut(),
        )
    }
}

pub fn ping_handle(handle: HANDLE) -> Option<McPing> {
    if handle.is_null() || handle == INVALID_HANDLE_VALUE {
        return None;
    }
    let mut ping = McPing {
        magic: MC_MAGIC,
        version: MC_VERSION,
        ..Default::default()
    };
    let mut returned = 0u32;
    let ok = unsafe {
        DeviceIoControl(
            handle,
            MC_IOCTL_PING,
            &ping as *const _ as *const c_void,
            std::mem::size_of::<McPing>() as u32,
            &mut ping as *mut _ as *mut c_void,
            std::mem::size_of::<McPing>() as u32,
            &mut returned,
            std::ptr::null_mut(),
        )
    };
    if ok == 0 || returned as usize != std::mem::size_of::<McPing>() || ping.magic != MC_MAGIC {
        return None;
    }
    Some(ping)
}

pub fn ping_any(held: Option<HANDLE>) -> Option<McPing> {
    if let Some(h) = held {
        if let Some(p) = ping_handle(h) {
            return Some(p);
        }
    }
    let h = open_device(true, false);
    if h == INVALID_HANDLE_VALUE || h.is_null() {
        return None;
    }
    let out = ping_handle(h);
    unsafe { CloseHandle(h) };
    out
}

pub fn open_held() -> Result<HANDLE, u32> {
    let h = open_device(true, true);
    if h == INVALID_HANDLE_VALUE || h.is_null() {
        Err(unsafe { GetLastError() })
    } else {
        Ok(h)
    }
}

pub fn device_ioctl_simple(handle: HANDLE, code: u32) -> Result<(), u32> {
    let mut bytes = 0u32;
    let ok = unsafe {
        DeviceIoControl(
            handle,
            code,
            std::ptr::null(),
            0,
            std::ptr::null_mut(),
            0,
            &mut bytes,
            std::ptr::null_mut(),
        )
    };
    if ok == 0 {
        Err(unsafe { GetLastError() })
    } else {
        Ok(())
    }
}

pub fn run_selftest(held: Option<HANDLE>) -> (bool, String) {
    let (device, owned) = match held {
        Some(h) => (h, false),
        None => (open_device(true, false), true),
    };
    if device == INVALID_HANDLE_VALUE || device.is_null() {
        return (false, "device unavailable".into());
    }
    let mut test = McSelfTest {
        magic: MC_MAGIC,
        ..Default::default()
    };
    let mut returned = 0u32;
    let ok = unsafe {
        DeviceIoControl(
            device,
            MC_IOCTL_SELFTEST,
            &test as *const _ as *const c_void,
            std::mem::size_of::<McSelfTest>() as u32,
            &mut test as *mut _ as *mut c_void,
            std::mem::size_of::<McSelfTest>() as u32,
            &mut returned,
            std::ptr::null_mut(),
        )
    };
    if owned {
        unsafe { CloseHandle(device) };
    }
    if ok == 0 || returned as usize != std::mem::size_of::<McSelfTest>() {
        return (false, "self-test ioctl failed".into());
    }
    if test.failed != 0 {
        return (false, format!("offset mask 0x{:x}", test.failed));
    }
    (true, "offsets verified".into())
}

pub fn widen_device_dacl() -> Result<(), String> {
    let p = wide(MC_CLIENT_PATH);
    let device = unsafe {
        CreateFileW(
            p.as_ptr(),
            READ_CONTROL | WRITE_DAC,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            std::ptr::null(),
            OPEN_EXISTING,
            0,
            std::ptr::null_mut(),
        )
    };
    if device == INVALID_HANDLE_VALUE || device.is_null() {
        return Err(format!("open for DACL failed ({})", unsafe { GetLastError() }));
    }
    let sddl = wide("D:(A;;GA;;;BU)");
    let mut descriptor: *mut c_void = std::ptr::null_mut();
    if unsafe {
        ConvertStringSecurityDescriptorToSecurityDescriptorW(
            sddl.as_ptr(),
            1,
            &mut descriptor,
            std::ptr::null_mut(),
        )
    } == 0
    {
        let e = unsafe { GetLastError() };
        unsafe { CloseHandle(device) };
        return Err(format!("SDDL convert failed ({})", e));
    }
    let ok = unsafe { SetKernelObjectSecurity(device, DACL_SECURITY_INFORMATION, descriptor) };
    let err = unsafe { GetLastError() };
    unsafe {
        LocalFree(descriptor);
        CloseHandle(device);
    }
    if ok == 0 {
        Err(format!("set DACL failed ({})", err))
    } else {
        Ok(())
    }
}

// ---------------------------------------------------------------- registry --

pub fn delete_driver_keys() {
    let sub = wide(r"SOFTWARE\BnnyShield");
    unsafe { RegDeleteTreeW(HKEY_LOCAL_MACHINE, sub.as_ptr()) };
}

pub fn read_driver_status() -> String {
    let names = [
        "Load", "Entry", "Retry", "Anon", "Attempts", "Retrying", "Device", "Secure", "Plain",
        "Link", "Notify", "Ready", "Pings", "Hidden", "Cloaked", "Unload",
    ];
    let sub = wide(r"SOFTWARE\BnnyShield");
    let mut parts = Vec::new();
    for name in names {
        let val = wide(name);
        let mut value: u32 = 0;
        let mut size = std::mem::size_of::<u32>() as u32;
        let st = unsafe {
            RegGetValueW(
                HKEY_LOCAL_MACHINE,
                sub.as_ptr(),
                val.as_ptr(),
                RRF_RT_REG_DWORD,
                std::ptr::null_mut(),
                &mut value as *mut u32 as *mut c_void,
                &mut size,
            )
        };
        if st == 0 {
            parts.push(format!("{}=0x{:08x}", name, value));
        }
    }
    parts.join("  ")
}

pub fn read_reg_sz(subkey: &str, name: &str) -> Option<String> {
    let sub = wide(subkey);
    let val = wide(name);
    let mut buf = [0u16; 256];
    let mut len = (buf.len() * 2) as u32;
    let st = unsafe {
        RegGetValueW(
            HKEY_LOCAL_MACHINE,
            sub.as_ptr(),
            val.as_ptr(),
            RRF_RT_REG_SZ,
            std::ptr::null_mut(),
            buf.as_mut_ptr() as *mut c_void,
            &mut len,
        )
    };
    if st != 0 {
        return None;
    }
    let n = (len as usize / 2).saturating_sub(1);
    Some(String::from_utf16_lossy(&buf[..n]))
}

pub fn write_reg_sz(subkey: &str, name: &str, value: &str) -> bool {
    let sub = wide(subkey);
    let mut key: HANDLE = std::ptr::null_mut();
    let mut disp = 0u32;
    let st = unsafe {
        RegCreateKeyExW(
            HKEY_LOCAL_MACHINE,
            sub.as_ptr(),
            0,
            std::ptr::null(),
            0,
            KEY_SET_VALUE,
            std::ptr::null(),
            &mut key,
            &mut disp,
        )
    };
    if st != 0 {
        return false;
    }
    let val = wide(name);
    let data = wide(value);
    let ok = unsafe {
        RegSetValueExW(
            key,
            val.as_ptr(),
            0,
            REG_SZ,
            data.as_ptr() as *const u8,
            (data.len() * 2) as u32,
        )
    } == 0;
    unsafe { RegCloseKey(key) };
    ok
}

pub fn sys_stamp(driver_path: &Path) -> String {
    let p = wide(&driver_path.to_string_lossy());
    let mut data: Win32FileAttributeData = unsafe { std::mem::zeroed() };
    let ok = unsafe { GetFileAttributesExW(p.as_ptr(), 0, &mut data) };
    if ok == 0 {
        return "0".into();
    }
    let stamp = ((data.ft_last_write_time[1] as u64) << 32) | data.ft_last_write_time[0] as u64;
    stamp.to_string()
}

pub fn sys_stamp_stale(driver_path: &Path) -> bool {
    match read_reg_sz(r"SOFTWARE\BnnyShield", "SysStamp") {
        None => true,
        Some(v) => v != sys_stamp(driver_path),
    }
}

pub fn record_sys_stamp(driver_path: &Path) {
    let stamp = sys_stamp(driver_path);
    let _ = write_reg_sz(r"SOFTWARE\BnnyShield", "SysStamp", &stamp);
}

pub fn sleep_ms(ms: u32) {
    unsafe { Sleep(ms) };
}

pub fn game_running() -> bool {
    !find_game_process().0 == 0
}

// --------------------------------------------------------------- processes --

pub fn start_inject_worker(args: &[String]) -> Option<std::process::Child> {
    let exe = std::env::current_exe().ok()?;
    let mut cmd = std::process::Command::new(exe);
    cmd.arg("--inject");
    for a in args {
        cmd.arg(a);
    }
    cmd.stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped())
        .spawn()
        .ok()
}
