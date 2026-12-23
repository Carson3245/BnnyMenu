#![windows_subsystem = "windows"]
// main.rs — one app: boot update, desktop terminal, manual mapper and driver
// mapping all live in BnnyMenu.exe. Subcommands stay in the same binary.
mod inject;
mod jobs;
mod rain;
mod ui;
mod updater;
mod win;

use std::io::Write;

/// Console output is best-effort: release builds are GUI-subsystem and have no
/// console unless the caller redirected stdout/stderr (pipes, files, tests).
fn say(line: &str) {
    let _ = writeln!(std::io::stdout(), "{}", line);
}

fn write_check_report() -> bool {
    let dir = win::server_dir();
    let driver = dir.join("be_shield.sys");
    let menu = dir.join("BnnyMenu.dll");
    let mut report = String::new();
    report.push_str("BnnyMenu preflight\r\n");
    report.push_str(&format!(
        "elevated: {}\r\n",
        if win::is_elevated() { "yes" } else { "no" }
    ));
    report.push_str(&format!("version:  {}\r\n", updater::current_version()));
    report.push_str(&format!(
        "driver:   {} ({})\r\n",
        driver.display(),
        win::file_size(&driver).map(|s| s.to_string()).unwrap_or("missing".into())
    ));
    report.push_str(&format!(
        "menu:     {} ({})\r\n",
        menu.display(),
        win::file_size(&menu).map(|s| s.to_string()).unwrap_or("missing".into())
    ));
    match jobs::ping_online() {
        Some(p) => report.push_str(&format!(
            "shield:   online build {} ({})\r\n",
            p.build,
            if p.flags & 1 != 0 { "offsets match" } else { "offsets mismatch" }
        )),
        None => report.push_str("shield:   offline\r\n"),
    }
    match win::find_game_dir() {
        Some(g) => report.push_str(&format!("game:     {}\r\n", g.display())),
        None => report.push_str("game:     not found\r\n"),
    }
    let (pid, name) = win::find_game_process();
    if pid != 0 {
        report.push_str(&format!("process:  {} pid {}\r\n", name, pid));
    } else {
        report.push_str("process:  closed\r\n");
    }
    report.push_str(&format!(
        "BEService: {}\r\n",
        if win::service_running("BEService") { "running" } else { "stopped" }
    ));
    report.push_str(&format!("driver state: {}\r\n", win::read_driver_status()));
    let path = dir.join("BnnyMenu.check.txt");
    match std::fs::File::create(&path) {
        Ok(mut f) => {
            let _ = f.write_all(report.as_bytes());
            let _ = f.flush();
        }
        Err(_) => return false,
    }
    let _ = std::io::stdout().write_all(report.as_bytes());
    win::file_size(&driver).is_some() && win::file_size(&menu).is_some()
}

fn relaunch_self(args: &[String]) -> bool {
    let dir = win::server_dir();
    let exe = dir.join("BnnyMenu.exe");
    if !exe.is_file() {
        return false;
    }
    let _ = std::process::Command::new(&exe)
        .args(args.iter().filter(|a| *a != "--no-update"))
        .spawn();
    true
}

fn run_ui(args: &[String]) -> i32 {
    updater::cleanup_old();
    if !args.iter().any(|a| a == "--no-update") {
        if let Some(plan) = updater::check_latest() {
            let repair = updater::kit_incomplete();
            if (repair || updater::newer(&plan.version, &updater::current_version()))
                && updater::install(&plan)
            {
                if relaunch_self(args) {
                    return 0;
                }
            }
        }
    }
    updater::ensure_stamp();
    if !win::is_elevated() && win::relaunch_elevated(args) {
        return 0;
    }
    match ui::run() {
        Ok(()) => 0,
        Err(e) => {
            let _ = writeln!(std::io::stderr(), "BnnyMenu: {}", e);
            1
        }
    }
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    if let Some(pos) = args.iter().position(|a| a == "--inject") {
        let tail = &args[pos + 1..];
        std::process::exit(inject::inject_main(tail));
    }
    match args.first().map(|s| s.as_str()) {
        Some("--selftest") => std::process::exit(inject::inject_main(&args)),
        Some("--update") => {
            updater::cleanup_old();
            match updater::check_latest() {
                None => {
                    say("offline or manifest unavailable");
                    std::process::exit(0);
                }
                Some(plan) => {
                    if !updater::newer(&plan.version, &updater::current_version())
                        && !updater::kit_incomplete()
                    {
                        say(&format!("up to date ({})", updater::current_version()));
                        std::process::exit(0);
                    }
                    if updater::install(&plan) {
                        say(&format!("updated to {}; restart the app", plan.version));
                        std::process::exit(0);
                    }
                    say(&format!("update to {} failed; files untouched", plan.version));
                    std::process::exit(1);
                }
            }
        }
        Some("--check") => std::process::exit(if write_check_report() { 0 } else { 1 }),
        _ => {}
    }
    std::process::exit(run_ui(&args));
}
