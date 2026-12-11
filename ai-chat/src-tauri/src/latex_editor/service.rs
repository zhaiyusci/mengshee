// SPDX-License-Identifier: GPL-2.0-or-later

use super::{read_request, write_response};
use serde_json::{json, Value};
use std::ffi::c_void;
use std::fs::{self, File};
use std::io::Read;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

pub(super) const POLL: Duration = Duration::from_millis(40);
const STARTUP: Duration = Duration::from_secs(5);
const SMALL_JSON: u64 = 64 * 1024;

#[link(name = "kernel32")]
extern "system" {
    fn OpenProcess(access: u32, inherit: i32, pid: u32) -> *mut c_void;
    fn WaitForSingleObject(handle: *mut c_void, milliseconds: u32) -> u32;
    fn CloseHandle(handle: *mut c_void) -> i32;
}

pub(super) struct Process(*mut c_void);

impl Process {
    pub(super) fn open(pid: u32) -> Option<Self> {
        const SYNCHRONIZE: u32 = 0x00100000;
        let handle = unsafe { OpenProcess(SYNCHRONIZE, 0, pid) };
        (!handle.is_null()).then_some(Self(handle))
    }

    pub(super) fn running(&self) -> bool {
        const WAIT_TIMEOUT: u32 = 258;
        unsafe { WaitForSingleObject(self.0, 0) == WAIT_TIMEOUT }
    }
}

impl Drop for Process {
    fn drop(&mut self) {
        unsafe { CloseHandle(self.0) };
    }
}

pub(super) struct Claim {
    pub(super) path: PathBuf,
    pub(super) token: String,
    pub(super) client: u32,
    pub(super) directory: PathBuf,
    pub(super) owner: Option<isize>,
    pub(super) request: Value,
}

fn read_small_json(path: &Path) -> Option<Value> {
    let mut bytes = Vec::new();
    File::open(path).ok()?.take(SMALL_JSON + 1).read_to_end(&mut bytes).ok()?;
    (bytes.len() as u64 <= SMALL_JSON).then(|| serde_json::from_slice(&bytes).ok()).flatten()
}

fn atomic_json(path: &Path, value: &Value) -> std::io::Result<()> {
    let pending = path.with_extension("pending");
    fs::write(&pending, serde_json::to_vec(value)?)?;
    let result = fs::rename(&pending, path);
    if result.is_err() {
        let _ = fs::remove_file(pending);
    }
    result
}

pub(super) fn mark_ready(directory: &Path, mode: &str) -> Result<(), String> {
    atomic_json(&directory.join("ready"), &json!({"pid": std::process::id(), "mode": mode}))
        .map_err(|error| error.to_string())
}

pub(super) fn clear_ready(directory: &Path) {
    let _ = fs::remove_file(directory.join("ready"));
}

pub(super) fn submit(directory: &Path, mode: &str, owner: Option<isize>) -> Result<bool, String> {
    let variable = if mode == "edit" { "MENGSHEE_LATEX_EDIT_SERVICE" } else { "MENGSHEE_LATEX_RENDER_SERVICE" };
    let Some(service) = std::env::var_os(variable).map(PathBuf::from) else { return Ok(false) };
    if !service.is_absolute() || !service.is_dir() || directory == service {
        return Ok(false);
    }

    let started = Instant::now();
    let process = loop {
        if let Some(ready) = read_small_json(&service.join("ready")) {
            if ready["mode"] != mode {
                return Ok(false);
            }
            let Some(process) = ready["pid"].as_u64().and_then(|pid| u32::try_from(pid).ok()).and_then(Process::open) else {
                return Ok(false);
            };
            if !process.running() {
                return Ok(false);
            }
            break process;
        }
        if started.elapsed() >= STARTUP || !service.is_dir() {
            return Ok(false);
        }
        std::thread::sleep(POLL);
    };

    let client = std::process::id();
    let nonce = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_nanos();
    let token = format!("{nonce:032}-{client:010}");
    let queued = service.join(format!("{token}.request"));
    let accepted = queued.with_extension("accepted");
    let withdrawn = queued.with_extension("withdrawn");
    if atomic_json(&queued, &json!({"directory": directory, "mode": mode, "owner": owner, "client": client})).is_err() {
        return Ok(false);
    }

    let response = directory.join("response.json");
    let deadline = if mode == "edit" { Duration::from_millis(500) } else { Duration::from_secs(8) };
    let submitted = Instant::now();
    let mut claimed = false;
    loop {
        if response.is_file() {
            return Ok(true);
        }
        claimed |= accepted.is_file();
        if (claimed || submitted.elapsed() >= deadline) && !queued.is_file() && !accepted.is_file() {
            // A completed job publishes its response before removing the claim.
            return if response.is_file() { Ok(true) } else { Err("LaTeX 预热服务未返回批注结果。".into()) };
        }
        if !process.running() || (!claimed && submitted.elapsed() >= deadline) {
            // Only a client that wins this rename may start a standalone WebView.
            if !claimed && fs::rename(&queued, &withdrawn).is_ok() {
                let _ = fs::remove_file(withdrawn);
                return Ok(false);
            }
            if response.is_file() {
                return Ok(true);
            }
            if !process.running() {
                return Err("LaTeX 预热服务在处理批注时退出。".into());
            }
        }
        std::thread::sleep(POLL);
    }
}

pub(super) fn claim_next(service: &Path, mode: &str) -> Option<Claim> {
    let mut queued: Vec<_> = fs::read_dir(service).ok()?.flatten()
        .map(|entry| entry.path()).filter(|path| path.extension().is_some_and(|value| value == "request"))
        .collect();
    queued.sort_unstable();
    for request in queued {
        let Some(token) = request.file_stem().and_then(|name| name.to_str()) else { continue };
        if token.len() != 43 || !token.bytes().all(|byte| byte.is_ascii_digit() || byte == b'-') {
            continue;
        }
        let path = request.with_extension("accepted");
        if fs::rename(&request, &path).is_err() {
            continue;
        }
        if let Some(claim) = read_claim(service, mode, token, &path) {
            return Some(claim);
        }
        let _ = fs::remove_file(path);
    }
    None
}

fn read_claim(service: &Path, mode: &str, token: &str, path: &Path) -> Option<Claim> {
    let job = read_small_json(path)?;
    let client = u32::try_from(job["client"].as_u64()?).ok()?;
    let directory = PathBuf::from(job["directory"].as_str()?);
    if job["mode"] != mode || !Process::open(client)?.running() || !directory.is_absolute()
        || directory == service || !directory.is_dir() || directory.join("response.json").exists()
    {
        return None;
    }
    match read_request(&directory) {
        Ok(request) => Some(Claim {
            path: path.to_owned(), token: token.to_owned(), client, directory, request,
            owner: job["owner"].as_i64().and_then(|owner| isize::try_from(owner).ok()),
        }),
        Err(error) => {
            let _ = write_response(&directory, &json!({"error": error}));
            None
        }
    }
}
