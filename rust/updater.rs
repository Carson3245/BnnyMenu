// updater.rs — boot-time self update from Carson3245/BnnyMenu releases.
//
// The latest release tag (v<version>) is the source of truth. If it is newer
// than this exe, its single BnnyMenu-<version>.zip asset is downloaded, checked
// and unpacked; the kit files inside replace the ones beside this exe and the
// app restarts. Offline or any failure starts the current build as-is.
use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

const REPO: &str = "Carson3245/BnnyMenu";
const KIT: &[&str] = &["BnnyMenu.exe", "be_shield.sys", "BnnyMenu.dll"];
const STAMP: &str = "version.txt";

pub struct UpdatePlan {
    pub version: String,
    pub asset_url: String,
    pub asset_name: String,
}

pub fn current_version() -> String {
    fs::read_to_string(stamp_path())
        .ok()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| env!("CARGO_PKG_VERSION").to_string())
}

fn stamp_path() -> PathBuf {
    crate::win::server_dir().join(STAMP)
}

fn agent() -> ureq::Agent {
    ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(120)))
        .max_redirects(5)
        .http_status_as_error(true)
        .build()
        .into()
}

fn version_key(v: &str) -> Vec<u64> {
    v.trim().trim_start_matches('v')
        .split('.')
        .map(|p| p.parse::<u64>().unwrap_or(0))
        .collect()
}

pub fn newer(remote: &str, local: &str) -> bool {
    let r = version_key(remote);
    let l = version_key(local);
    let n = r.len().max(l.len());
    for i in 0..n {
        let a = r.get(i).copied().unwrap_or(0);
        let b = l.get(i).copied().unwrap_or(0);
        if a != b {
            return a > b;
        }
    }
    false
}

fn tag_of(release: &serde_json::Value) -> Option<String> {
    release
        .get("tag_name")
        .and_then(|v| v.as_str())
        .map(|s| s.trim().trim_start_matches('v').to_string())
        .filter(|s| !s.is_empty())
}

/// Asks GitHub for the latest release. None when offline or the answer is
/// unusable (missing tag or zip asset).
pub fn check_latest() -> Option<UpdatePlan> {
    let url = format!("https://api.github.com/repos/{}/releases/latest", REPO);
    let mut resp = agent()
        .get(&url)
        .header("Accept", "application/vnd.github+json")
        .header("User-Agent", "BnnyMenu")
        .call()
        .ok()?;
    let body = resp.body_mut().read_to_string().ok()?;
    let release: serde_json::Value = serde_json::from_str(&body).ok()?;
    let version = tag_of(&release)?;
    let zip = format!("BnnyMenu-{}.zip", version);
    let assets = release.get("assets")?.as_array()?;
    let mut asset_url = None;
    for a in assets {
        let name = a.get("name").and_then(|v| v.as_str()).unwrap_or("");
        if name.eq_ignore_ascii_case(&zip) {
            // API asset URL with Accept: application/octet-stream resolves to a
            // signed CDN URL anonymously; browser_download_url can lag behind
            // visibility changes.
            if let Some(u) = a.get("url").and_then(|v| v.as_str()) {
                asset_url = Some(u.to_string());
            }
        }
    }
    Some(UpdatePlan {
        version,
        asset_url: asset_url?,
        asset_name: zip,
    })
}

/// Downloads the zip, extracts only the kit files into memory, verifies the
/// exe is a PE image, then replaces files beside this exe. Returns true when
/// an install happened (caller should restart).
pub fn install(plan: &UpdatePlan) -> bool {
    let dir = crate::win::server_dir();
    let tmp = dir.join("BnnyMenu-update.zip");
    if download(&plan.asset_url, &tmp).is_err() {
        let _ = fs::remove_file(&tmp);
        return false;
    }
    let mut files = match extract_kit(&tmp) {
        Ok(f) => f,
        Err(_) => {
            let _ = fs::remove_file(&tmp);
            return false;
        }
    };
    let _ = fs::remove_file(&tmp);
    if !files.get("BnnyMenu.exe").map(|b| is_pe64(b)).unwrap_or(false) {
        return false;
    }
    files.insert(STAMP.to_string(), plan.version.clone().into_bytes());
    write_kit(&dir, &files)
}

fn download(url: &str, to: &Path) -> Result<(), String> {
    let mut resp = agent()
        .get(url)
        .header("User-Agent", "BnnyMenu")
        .header("Accept", "application/octet-stream")
        .call()
        .map_err(|e| e.to_string())?;
    let mut file = fs::File::create(to).map_err(|e| e.to_string())?;
    let mut buf = vec![0u8; 64 * 1024];
    let mut total = 0u64;
    loop {
        let n = resp.body_mut().as_reader().read(&mut buf).map_err(|e| e.to_string())?;
        if n == 0 {
            break;
        }
        total += n as u64;
        if total > 512 * 1024 * 1024 {
            return Err("update too large".into());
        }
        file.write_all(&buf[..n]).map_err(|e| e.to_string())?;
    }
    file.flush().map_err(|e| e.to_string())
}

fn extract_kit(zip_path: &Path) -> Result<std::collections::HashMap<String, Vec<u8>>, String> {
    let file = fs::File::open(zip_path).map_err(|e| e.to_string())?;
    let mut archive = zip::ZipArchive::new(file).map_err(|e| e.to_string())?;
    let mut out = std::collections::HashMap::new();
    for i in 0..archive.len() {
        let mut entry = archive.by_index(i).map_err(|e| e.to_string())?;
        let name = entry.name().map_err(|e| e.to_string())?.replace('\\', "/");
        let base = name.rsplit('/').next().unwrap_or("").to_string();
        if !KIT.iter().any(|k| k.eq_ignore_ascii_case(&base)) {
            continue;
        }
        let canonical = KIT.iter().find(|k| k.eq_ignore_ascii_case(&base)).unwrap();
        if entry.size() > 128 * 1024 * 1024 {
            return Err("kit member too large".into());
        }
        let mut data = Vec::with_capacity(entry.size() as usize);
        entry.read_to_end(&mut data).map_err(|e| e.to_string())?;
        out.insert(canonical.to_string(), data);
    }
    for k in KIT {
        if !out.contains_key(*k) {
            return Err(format!("update zip lacks {}", k));
        }
    }
    Ok(out)
}

fn is_pe64(data: &[u8]) -> bool {
    if data.len() < 0x40 || &data[0..2] != b"MZ" {
        return false;
    }
    let pe = u32::from_le_bytes([data[0x3c], data[0x3d], data[0x3e], data[0x3f]]) as usize;
    pe + 6 <= data.len()
        && &data[pe..pe + 4] == b"PE\0\0"
        && u16::from_le_bytes([data[pe + 4], data[pe + 5]]) == 0x8664
}

fn write_kit(dir: &Path, files: &std::collections::HashMap<String, Vec<u8>>) -> bool {
    // Write every file to <name>.new first, check all writes, then swap.
    // A target whose bytes already match is left alone: the driver file can be
    // loaded by the kernel and cannot be renamed while it is in use, and an
    // unchanged file needs no swap.
    let mut staged = Vec::new();
    for (name, data) in files {
        let target = dir.join(name);
        if let Ok(existing) = fs::read(&target) {
            if existing == *data {
                continue;
            }
        }
        let tmp = dir.join(format!("{}.new", name));
        if fs::write(&tmp, data).is_err() {
            for (_, p) in &staged {
                let _ = fs::remove_file(p);
            }
            let _ = fs::remove_file(&tmp);
            return false;
        }
        staged.push((name.clone(), tmp));
    }

    // Data files first, then the running exe (renamed aside by the OS path).
    let mut order: Vec<_> = staged.iter().filter(|(n, _)| n != "BnnyMenu.exe").collect();
    if let Some(exe) = staged.iter().find(|(n, _)| n == "BnnyMenu.exe") {
        order.push(exe);
    }
    let mut swapped: Vec<(PathBuf, Option<PathBuf>)> = Vec::new();
    for (name, tmp) in order {
        let target = dir.join(name);
        let old = dir.join(format!("{}.old", name));
        let _ = fs::remove_file(&old);
        let had_old = if target.exists() {
            fs::rename(&target, &old).is_ok()
        } else {
            false
        };
        if fs::rename(tmp, &target).is_err() {
            // put everything back
            if had_old {
                let _ = fs::rename(&old, &target);
            }
            for (t, o) in swapped.iter().rev() {
                let _ = fs::remove_file(t);
                if let Some(o) = o {
                    let _ = fs::rename(o, t);
                }
            }
            for (_, p) in &staged {
                let _ = fs::remove_file(p);
            }
            return false;
        }
        swapped.push((target, if had_old { Some(old) } else { None }));
    }
    for (_, old) in &swapped {
        if let Some(o) = old {
            let _ = fs::remove_file(o);
        }
    }
    true
}

/// Best-effort removal of leftovers from an earlier swap.
pub fn cleanup_old() {
    let dir = crate::win::server_dir();
    for k in KIT.iter().chain([STAMP].iter()) {
        let _ = fs::remove_file(dir.join(format!("{}.old", k)));
        let _ = fs::remove_file(dir.join(format!("{}.new", k)));
    }
    // Releases before the rename shipped the menu as YimMenuV2.dll. Once the
    // renamed kit is on disk the old file is dead weight; drop it.
    if dir.join("BnnyMenu.dll").is_file() {
        for name in ["YimMenuV2.dll", "YimMenuV2.dll.old", "YimMenuV2.dll.new"] {
            let _ = fs::remove_file(dir.join(name));
        }
    }
}

/// True when one of the kit files is missing beside the exe, even though
/// version.txt already matches the release. A boot repair reinstalls the kit.
pub fn kit_incomplete() -> bool {
    let dir = crate::win::server_dir();
    KIT.iter().any(|k| !dir.join(k).is_file())
}

/// Persists the version this build writes on first start when running from a
/// release staging folder that carries none.
pub fn ensure_stamp() {
    let p = stamp_path();
    if !p.exists() {
        let _ = fs::write(p, env!("CARGO_PKG_VERSION"));
    }
}
