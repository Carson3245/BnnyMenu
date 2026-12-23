// jobs.rs — worker jobs run on their own thread: MAP & VERIFY, LAUNCH GAME,
// INJECT. They own the held shield handle and post lines back to the board.
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Mutex, OnceLock};

use crate::inject;
use crate::win::{self, HANDLE};

pub const MENU_DLL: &str = "YimMenuV2.dll";
pub const DRIVER: &str = "be_shield.sys";

static HELD: OnceLock<Mutex<Option<usize>>> = OnceLock::new();
fn held_slot() -> &'static Mutex<Option<usize>> {
    HELD.get_or_init(|| Mutex::new(None))
}
pub static SHUTTING_DOWN: AtomicBool = AtomicBool::new(false);

pub fn held() -> Option<HANDLE> {
    held_slot().lock().unwrap().clone().map(|v| v as HANDLE)
}
fn set_held(h: Option<HANDLE>) {
    *held_slot().lock().unwrap() = h.map(|p| p as usize);
}
fn drop_held() {
    *held_slot().lock().unwrap() = None;
}

pub fn ping_online() -> Option<win::McPing> {
    win::ping_any(held())
}

fn banner(log: &dyn Fn(String)) {
    log(format!("BnnyMenu {}", env!("CARGO_PKG_VERSION")));
}

// ------------------------------------------------------------------ resolve --

fn run_child(args: &[String], log: &dyn Fn(String)) -> bool {
    let exe = match std::env::current_exe() {
        Ok(e) => e,
        Err(_) => return false,
    };
    let mut cmd = std::process::Command::new(exe);
    cmd.arg("--inject");
    for a in args {
        cmd.arg(a);
    }
    cmd.stdin(std::process::Stdio::null())
        .stdout(std::process::Stdio::piped())
        .stderr(std::process::Stdio::piped());
    let out = match cmd.output() {
        Ok(o) => o,
        Err(e) => {
            log(format!("[-] cannot start mapper: {}", e));
            return false;
        }
    };
    let mut text = String::from_utf8_lossy(&out.stdout).into_owned();
    let err = String::from_utf8_lossy(&out.stderr);
    if !err.trim().is_empty() {
        text.push_str(&err);
    }
    for line in text.lines() {
        let l = line.trim_end_matches('\r').trim_end();
        if !l.is_empty() {
            log(l.to_string());
        }
    }
    out.status.success()
}

pub fn menu_path() -> String {
    win::server_dir().join(MENU_DLL).to_string_lossy().into_owned()
}
pub fn driver_path() -> String {
    win::server_dir().join(DRIVER).to_string_lossy().into_owned()
}

// ------------------------------------------------------------- map & verify --

fn map_verify(log: &dyn Fn(String)) {
    let driver = driver_path();
    if !std::path::Path::new(&driver).is_file() {
        log(format!("[-] {} missing at {} - extract the whole release zip (or run --update to repair)", DRIVER, driver));
        return;
    }
    let (game_pid, _) = win::find_game_process();
    if game_pid != 0 {
        log("[-] GTA is running. Close it before mapping.".into());
        return;
    }
    if win::service_running("BEService") {
        log("[-] BEService is running. Run `sc stop BEService` first.".into());
        return;
    }

    let ping = if let Some(p) = ping_online() { p } else {
        if let Some(old) = held() {
            unsafe { win::close_handle(old) };
            drop_held();
            log("[=] resident shield is older than be_shield.sys; dropped the handle to map the new image".into());
        }
        win::delete_driver_keys();
        log("[*] step 1/3: loading the provider".into());
        let (base, entry_status, stage) = inject::map_driver(&driver, 0);
        if base == 0 {
            let why = match stage {
                1 => "shield image unreadable".to_string(),
                2 => "provider failed".to_string(),
                _ => format!("map call returned 0 (entry status 0x{:08X})", entry_status),
            };
            log(format!("[-] map failed: {}", why));
            let st = win::read_driver_status();
            if !st.is_empty() {
                log(format!("[i] driver status: {}", st));
            }
            log("[!] if a shield was cloaked earlier this boot, reboot first.".into());
            return;
        }
        log(format!("[+] mapped at 0x{:x}, entry status 0x{:08X}", base, entry_status));
        if entry_status < 0 {
            log(format!("[-] DriverEntry failed 0x{:08X}", entry_status));
            let st = win::read_driver_status();
            if !st.is_empty() {
                log(format!("[i] driver status: {}", st));
            }
            return;
        }

        log("[*] step 2/3: waiting for the device".into());
        let mut online = None;
        for _ in 0..80 {
            if let Some(p) = win::ping_any(None) {
                online = Some(p);
                break;
            }
            if SHUTTING_DOWN.load(Ordering::Relaxed) {
                return;
            }
            win::sleep_ms(250);
        }
        match online {
            Some(p) => p,
            None => {
                log("[-] device silent after map. Reboot if a prior shield was cloaked.".into());
                let st = win::read_driver_status();
                if !st.is_empty() {
                    log(format!("[i] driver status: {}", st));
                }
                return;
            }
        }
    };

    let ping = if ping_online().is_none() { ping } else { ping_online().unwrap() };
    log(format!("[+] shield online, build {}", ping.build));
    if ping.flags & 1 == 0 {
        log("[!] offset table does not match this build".into());
    }

    let (ok, verify) = win::run_selftest(held());
    if !ok {
        log(format!("[-] self-test failed: {}", verify));
        log("[!] offsets do not match this kernel; nothing else is loaded.".into());
        return;
    }
    log(format!("[+] {}", verify));

    match win::widen_device_dacl() {
        Ok(()) => log("[+] device DACL widened".into()),
        Err(e) if held().is_some() => {
            let _ = e;
            log("[=] device path already removed, DACL step skipped".into());
        }
        Err(e) => log(format!("[!] {}", e)),
    }
    if ping.flags & 2 == 0 {
        log("[!] device created without the secure variant".into());
    }

    log("[*] step 3/3: arming the inherited handle".into());
    match win::open_held() {
        Ok(mut h) => {
            // close the temporary probe handle; keep this one for the session
            drop_held();
            set_held(Some(h));
            log("[*] cloaking the driver and device names".into());
            let cloak = held()
                .map(|h| win::device_ioctl_simple(h, win::MC_IOCTL_CLOAK))
                .unwrap_or(Err(0));
            match cloak {
                Ok(()) => {
                    log("[+] handle held, names down. No \\Driver or \\Device entry remains.".into());
                    win::record_sys_stamp(std::path::Path::new(&driver));
                }
                Err(e) => {
                    log(format!("[-] cloak failed ({})", e));
                    let _ = h;
                    let _ = &mut h;
                    return;
                }
            }
        }
        Err(e) => {
            log(format!("[-] open for handle failed ({})", e));
            log("[!] if a previous shield was already cloaked, reboot first.".into());
            return;
        }
    }

    // Resolver: needs the held handle; the game stays closed during this.
    let h = held().map(|p| p as usize).unwrap_or(0);
    let args = vec!["--handle".to_string(), h.to_string(), "--resolve".to_string()];
    if run_child(&args, log) {
        log("[+] resolver verified; the injected image can resolve its exports".into());
        log("[+] Press LAUNCH GAME, then INJECT at the main menu.".into());
    } else {
        log("[-] resolver check failed".into());
        log("[!] do not inject through this image; it cannot resolve its exports.".into());
    }
}

// ------------------------------------------------------------------ launch --

fn launch(log: &dyn Fn(String)) {
    let ping = match ping_online() {
        Some(p) => p,
        None => {
            log("[-] shield offline at launch. MAP & VERIFY first, or reboot if it was online earlier.".into());
            let st = win::read_driver_status();
            if !st.is_empty() {
                log(format!("[i] driver status: {}", st));
            }
            return;
        }
    };
    let _ = ping;
    let (pid, _) = win::find_game_process();
    if pid != 0 {
        log("[=] game already running".into());
        return;
    }
    if win::service_running("BEService") {
        log("[-] BEService is running. Run `sc stop BEService` first.".into());
        return;
    }
    let h = match held() {
        Some(h) => h,
        None => {
            log("[-] no held handle. MAP & VERIFY once, then launch.".into());
            return;
        }
    };
    if let Err(e) = win::device_ioctl_simple(h, win::MC_IOCTL_PUBLISH) {
        let why = if e == 1 { "publish failed (invalid function)".to_string() } else { format!("publish failed ({})", e) };
        log(format!("[-] {}", why));
        log("[!] launch blocked: the game would start without the shield.".into());
        return;
    }
    log("[+] device name published for the game session".into());
    if win::shell_open("steam://rungameid/3240220") {
        log("[+] Steam launch issued".into());
        log("[*] once the main menu is up, press INJECT (menu comes from ring 0, no game files)".into());
    } else {
        log("[-] Steam launch failed, start GTA from the library".into());
    }
}

// ------------------------------------------------------------------ inject --

fn inject(log: &dyn Fn(String)) {
    if ping_online().is_none() {
        log("[-] shield offline. MAP & VERIFY before injecting.".into());
        return;
    }
    let (pid, _name) = win::find_game_process();
    if pid == 0 {
        log("[-] game not running. Launch it, reach the main menu, then INJECT.".into());
        return;
    }
    let h = match held() {
        Some(h) => h,
        None => {
            log("[-] no held shield handle. MAP & VERIFY first.".into());
            return;
        }
    };
    let menu = menu_path();
    if !std::path::Path::new(&menu).is_file() {
        log(format!("[-] {} missing next to BnnyMenu.exe", MENU_DLL));
        return;
    }
    log(format!("[*] mapping {} into pid {}", MENU_DLL, pid));
    if let Err(e) = win::device_ioctl_simple(h, win::MC_IOCTL_PUBLISH) {
        log(format!("[-] publish failed ({})", e));
        log("[!] injection skipped: the mapped menu could not apply the shield.".into());
        return;
    }
    let args = vec![
        "--pid".to_string(),
        pid.to_string(),
        "--handle".to_string(),
        (h as usize).to_string(),
        "--dll".to_string(),
        menu,
    ];
    if run_child(&args, log) {
        log("[+] injector completed".into());
    } else {
        log("[-] injector failed".into());
    }
}

pub enum Job {
    MapVerify,
    Launch,
    Inject,
}

pub fn run(job: Job, emit: &dyn Fn(String)) {
    banner(emit);
    match job {
        Job::MapVerify => map_verify(emit),
        Job::Launch => launch(emit),
        Job::Inject => inject(emit),
    }
}
