// SPDX-License-Identifier: GPL-2.0-or-later

use serde_json::{json, Value};
use std::fs::{self, File};
use std::io::Read;
use std::os::windows::ffi::OsStrExt;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicI64, AtomicU64, Ordering};
use std::sync::{mpsc, Arc, Condvar, Mutex};
use std::time::Duration;
use tauri::http::{header, Response, StatusCode};
use tauri::webview::{NewWindowResponse, PageLoadEvent, PlatformWebview};
use tauri::{Manager, Url, WebviewUrl, WebviewWindow, WebviewWindowBuilder, WindowEvent};
use webview2_com::Microsoft::Web::WebView2::Win32::{ICoreWebView2Environment6, ICoreWebView2_7};
use webview2_com::{
    ExecuteScriptCompletedHandler, PrintToPdfCompletedHandler, WebMessageReceivedEventHandler,
};
use windows::core::{Interface, PCWSTR, PWSTR};
use windows::Win32::Foundation::HWND;

mod service;

const EDITOR: &str = "latex-editor";
const PRINTER: &str = "latex-print";
const EDITOR_PAGE: &str = "latex-editor/document.html";
const PRINT_URL: &str = "http://latex-print.localhost/page";
const READY_MESSAGE: &str = "mengshee-latex-print-ready";
const PRINT_CSP: &str = "default-src 'none'; style-src 'unsafe-inline'; img-src data:; \
    font-src data:; base-uri 'none'; form-action 'none'";
const SDK_CSP: &str = "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; \
    img-src 'self' data: blob:; font-src 'self' data:; media-src 'self' blob: data:; \
    worker-src 'self' blob:; object-src 'none'; base-uri 'none'; form-action 'none'";
const MAX_JSON: u64 = 6 * 1024 * 1024;
const MAX_HTML: usize = 16 * 1024 * 1024;
const MAX_PDF: u64 = 64 * 1024 * 1024;

struct Session {
    id: String,
    directory: PathBuf,
    owner: Option<isize>,
    request: Value,
    claim: Option<PathBuf>,
    client: Option<u32>,
}

struct Active {
    session: Arc<Session>,
    delivered: bool,
}

struct Runtime {
    mode: &'static str,
    service: Option<PathBuf>,
    active: Mutex<Option<Active>>,
    available: Condvar,
    ready: AtomicBool,
    stopping: AtomicBool,
    print_sequence: AtomicU64,
    printing: Mutex<Option<PrintJob>>,
}

type PrintResult = mpsc::Sender<Result<(), String>>;

struct PrintStart {
    output: PathBuf,
    width_pt: f64,
    height_pt: f64,
    complete: PrintResult,
}

struct PrintJob {
    id: u64,
    html: Vec<u8>,
    start: Option<PrintStart>,
    event_token: Arc<AtomicI64>,
}

fn read_request(directory: &Path) -> Result<Value, String> {
    let mut bytes = Vec::new();
    File::open(directory.join("request.json"))
        .map_err(|error| error.to_string())?
        .take(MAX_JSON + 1)
        .read_to_end(&mut bytes)
        .map_err(|error| error.to_string())?;
    if bytes.len() as u64 > MAX_JSON {
        return Err("LaTeX 编辑请求超出大小上限。".into());
    }
    let request: Value = serde_json::from_slice(&bytes).map_err(|error| error.to_string())?;
    if !request.is_object() {
        return Err("LaTeX 编辑请求格式无效。".into());
    }
    Ok(request)
}

fn write_response(directory: &Path, value: &Value) -> Result<(), String> {
    let json = serde_json::to_vec(value).map_err(|error| error.to_string())?;
    if json.len() as u64 > MAX_JSON {
        return Err("LaTeX 编辑结果超出大小上限。".into());
    }
    let temporary = directory.join("response.tmp");
    fs::write(&temporary, json).map_err(|error| error.to_string())?;
    fs::rename(temporary, directory.join("response.json")).map_err(|error| error.to_string())
}

pub fn run_if_requested() -> bool {
    let mut arguments = std::env::args_os().skip(1);
    let Some(flag) = arguments.next() else { return false };
    let persistent = flag == "--latex-service";
    let Some(directory) = arguments.next().map(PathBuf::from) else {
        return persistent || flag == "--latex-editor" || flag == "--latex-render";
    };
    let mode = if persistent {
        match arguments.next().as_deref().and_then(|value| value.to_str()) {
            Some("edit") => "edit",
            Some("render") => "render",
            _ => return true,
        }
    } else if flag == "--latex-editor" {
        "edit"
    } else if flag == "--latex-render" {
        "render"
    } else {
        return false;
    };
    if !directory.is_absolute() || !directory.is_dir() {
        return true;
    }
    if persistent {
        let _ = run(mode, Some(directory.clone()), None);
        service::clear_ready(&directory);
        return true;
    }
    if directory.join("response.json").exists() {
        return true;
    }
    let owner = if arguments.next().as_deref().is_some_and(|value| value == "--parent-hwnd") {
        arguments.next().and_then(|value| value.to_str()?.parse::<isize>().ok())
    } else {
        None
    };
    let result = service::submit(&directory, mode, owner).and_then(|submitted| {
        if submitted {
            return Ok(());
        }
        let request = read_request(&directory)?;
        run(mode, None, Some(Session {
            id: "standalone".into(),
            directory: directory.clone(),
            owner,
            request,
            claim: None,
            client: None,
        }))
    });
    if let Err(error) = result {
        if !directory.join("response.json").exists() {
            let _ = write_response(&directory, &json!({"error": error}));
        }
    }
    true
}

fn profile() -> PathBuf {
    crate::data_root().join("latex-webview")
}

fn is_local_editor_url(url: &Url) -> bool {
    ((url.scheme() == "http" && url.host_str() == Some("tauri.localhost"))
        || (url.scheme() == "tauri" && url.host_str() == Some("localhost")))
        && url.path().starts_with("/latex-editor/")
}

fn start_service(app: &tauri::AppHandle) {
    let worker = app.clone();
    std::thread::spawn(move || {
        let runtime = worker.state::<Runtime>();
        let directory = runtime.service.as_ref().expect("LaTeX service directory");
        while !runtime.stopping.load(Ordering::Acquire) {
            if runtime.ready.load(Ordering::Acquire) {
                dispatch_service_request(&worker, &runtime, directory);
            }
            std::thread::sleep(service::POLL);
        }
    });

    let lifetime = app.clone();
    std::thread::spawn(move || {
        // QProcess keeps its write end open for the lifetime of the Qt application.
        let _ = std::io::copy(&mut std::io::stdin(), &mut std::io::sink());
        retire_service(&lifetime);
    });
}

fn retire_service(app: &tauri::AppHandle) {
    let runtime = app.state::<Runtime>();
    if let Ok(_active) = runtime.active.lock() {
        runtime.stopping.store(true, Ordering::Release);
        runtime.available.notify_all();
    }
    if let Some(directory) = &runtime.service {
        service::clear_ready(directory);
    }
    app.exit(0);
}

fn dispatch_service_request(app: &tauri::AppHandle, runtime: &Runtime, directory: &Path) {
    let Ok(mut active) = runtime.active.lock() else { return };
    if let Some(current) = active.as_ref() {
        let session = &current.session;
        if session.client.and_then(service::Process::open).is_some_and(|client| client.running()) {
            return;
        }
        if runtime.printing.lock().map_or(true, |printing| printing.is_some()) {
            return;
        }
        let session = session.clone();
        *active = None;
        drop(active);
        if let Some(claim) = &session.claim {
            let _ = fs::remove_file(claim);
        }
        if let Some(editor) = app.get_webview_window(EDITOR) {
            let dispatch = editor.clone();
            let _ = dispatch.run_on_main_thread(move || {
                let _ = editor.hide();
                set_owner(&editor, None);
                let _ = editor.eval(format!("window.mengsheeLatexAbandon?.({});", json!(session.id)));
            });
        }
        return;
    }
    drop(active);

    let Some(claim) = service::claim_next(directory, runtime.mode) else { return };
    if let Ok(mut active) = runtime.active.lock() {
        *active = Some(Active {
            delivered: false,
            session: Arc::new(Session {
                id: claim.token, directory: claim.directory, owner: claim.owner,
                request: claim.request, claim: Some(claim.path), client: Some(claim.client),
            }),
        });
        runtime.available.notify_all();
    }
}

fn run(mode: &'static str, service: Option<PathBuf>, session: Option<Session>) -> Result<(), String> {
    let visible = mode == "edit" && service.is_none();
    let owner = session.as_ref().and_then(|session| session.owner);
    tauri::Builder::default()
        .manage(Runtime {
            mode, service,
            active: Mutex::new(session.map(|session| Active { session: Arc::new(session), delivered: false })),
            available: Condvar::new(),
            ready: false.into(), stopping: false.into(),
            print_sequence: AtomicU64::new(1), printing: Mutex::new(None),
        })
        .register_uri_scheme_protocol(PRINTER, |context, request| {
            let mut response = Response::builder()
                .header(header::CONTENT_TYPE, "text/html; charset=utf-8")
                .header(header::CACHE_CONTROL, "no-store")
                .header(header::CONTENT_SECURITY_POLICY, PRINT_CSP);
            let html = (context.webview_label() == PRINTER && request.uri().path() == "/page").then(|| {
                let Some(id) = request.uri().query() else { return Some(Vec::new()) };
                let runtime = context.app_handle().state::<Runtime>();
                let pending = runtime.printing.lock().ok()?;
                pending.as_ref().filter(|job| id.parse::<u64>().ok() == Some(job.id)).map(|job| job.html.clone())
            }).flatten();
            if html.is_none() {
                response = response.status(StatusCode::NOT_FOUND);
            }
            response.body(html.unwrap_or_default()).expect("static print response headers")
        })
        .invoke_handler(tauri::generate_handler![latex_request, latex_ready, latex_next_request, latex_show, latex_print, latex_cancel, latex_fail])
        .setup(move |app| {
            if option_env!("MENGSHEE_LATEX_EDITOR_BUNDLED").is_none() {
                return Err("当前构建未包含 LaTeX 可视化编辑器资源。".into());
            }
            create_printer(app.handle())?;
            let mut builder = WebviewWindowBuilder::new(app, EDITOR, WebviewUrl::App(EDITOR_PAGE.into()))
                .title("Mengshee · LaTeX 编辑器")
                .inner_size(1120.0, 800.0)
                .visible(visible)
                .focused(visible)
                .skip_taskbar(mode == "render")
                .data_directory(profile())
                .on_navigation(is_local_editor_url)
                .on_web_resource_request(|request, response| {
                    let path = request.uri().path();
                    if path.starts_with("/latex-editor/sdk/") && path.ends_with(".html")
                        && Url::parse(&request.uri().to_string()).is_ok_and(|url| is_local_editor_url(&url))
                    {
                        // Frames need their own offline policy. Keep SDK assets unchanged.
                        response.headers_mut().insert(header::CONTENT_SECURITY_POLICY, header::HeaderValue::from_static(SDK_CSP));
                    }
                })
                .on_new_window(|_, _| NewWindowResponse::Deny);
            if visible {
                if let Some(hwnd) = owner.filter(|hwnd| *hwnd != 0) {
                    builder = builder.owner_raw(HWND(hwnd as *mut core::ffi::c_void));
                }
            }
            let window = builder.build()?;
            if mode == "edit" {
                let editor = window.clone();
                window.on_window_event(move |event| {
                    if let WindowEvent::CloseRequested { api, .. } = event {
                        api.prevent_close();
                        let runtime = editor.state::<Runtime>();
                        let id = runtime.active.lock().ok().and_then(|active| active.as_ref().map(|active| active.session.id.clone()));
                        if let Some(id) = id {
                            let _ = editor.eval(format!(
                                "if (window.mengsheeLatexClose) window.mengsheeLatexClose(); \
                                 else window.__TAURI__.core.invoke('latex_cancel', {{sessionId:{}}});", json!(id),
                            ));
                        }
                    }
                });
            }
            if visible {
                let _ = window.set_focus();
            }
            if app.state::<Runtime>().service.is_some() {
                start_service(app.handle());
            }
            Ok(())
        })
        .run(tauri::generate_context!())
        .map_err(|error| error.to_string())
}

fn editor_runtime(window: &WebviewWindow) -> Result<tauri::State<'_, Runtime>, String> {
    if window.label() != EDITOR {
        return Err("LaTeX 操作只能由编辑窗口发起。".into());
    }
    window.try_state::<Runtime>().ok_or_else(|| "LaTeX 编辑会话不存在。".into())
}

#[tauri::command]
fn latex_request(window: WebviewWindow) -> Result<Value, String> {
    let runtime = editor_runtime(&window)?;
    if runtime.service.is_some() {
        return Ok(json!({"mode": "warm", "data": {"role": runtime.mode}}));
    }
    let mut active = runtime.active.lock().map_err(|error| error.to_string())?;
    let active = active.as_mut().ok_or("LaTeX 编辑会话不存在。")?;
    Ok(deliver(runtime.mode, active))
}

#[tauri::command]
fn latex_ready(window: WebviewWindow) -> Result<(), String> {
    let runtime = editor_runtime(&window)?;
    if let Some(directory) = &runtime.service {
        let _active = runtime.active.lock().map_err(|error| error.to_string())?;
        if runtime.stopping.load(Ordering::Acquire) {
            return Err("LaTeX 预热服务已关闭。".into());
        }
        if !runtime.ready.load(Ordering::Acquire) {
            service::mark_ready(directory, runtime.mode)?;
            runtime.ready.store(true, Ordering::Release);
        }
    }
    Ok(())
}

fn deliver(mode: &str, active: &mut Active) -> Value {
    active.delivered = true;
    let session = &active.session;
    json!({"mode": mode, "data": session.request, "sessionId": session.id})
}

#[tauri::command]
async fn latex_next_request(window: WebviewWindow) -> Result<Value, String> {
    editor_runtime(&window)?;
    tauri::async_runtime::spawn_blocking(move || {
        let runtime = editor_runtime(&window)?;
        if runtime.service.is_none() {
            return Err("当前 LaTeX 编辑器未在后台服务中运行。".into());
        }
        let mut active = runtime.active.lock().map_err(|error| error.to_string())?;
        while !runtime.stopping.load(Ordering::Acquire) {
            if let Some(active) = active.as_mut().filter(|active| !active.delivered) {
                return Ok(deliver(runtime.mode, active));
            }
            active = runtime.available.wait(active).map_err(|error| error.to_string())?;
        }
        Err("LaTeX 预热服务已关闭。".into())
    }).await.map_err(|error| error.to_string())?
}

fn matching_session(runtime: &Runtime, active: &Option<Active>, session_id: Option<&str>) -> Result<Arc<Session>, String> {
    let active = active.as_ref().filter(|active| active.delivered).ok_or("LaTeX 编辑会话不存在。")?;
    let session = &active.session;
    if session_id != Some(session.id.as_str()) && (runtime.service.is_some() || session_id.is_some()) {
        return Err("LaTeX 编辑会话已更换。".into());
    }
    Ok(session.clone())
}

#[link(name = "user32")]
extern "system" {
    fn IsWindow(window: HWND) -> i32;
    #[cfg_attr(target_pointer_width = "32", link_name = "SetWindowLongW")]
    fn SetWindowLongPtrW(window: HWND, index: i32, value: isize) -> isize;
}

fn set_owner(window: &WebviewWindow, owner: Option<isize>) {
    const GWLP_HWNDPARENT: i32 = -8;
    if let Ok(hwnd) = window.hwnd() {
        let owner = owner.filter(|owner| unsafe { IsWindow(HWND(*owner as *mut core::ffi::c_void)) != 0 });
        unsafe { SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, owner.unwrap_or(0)) };
    }
}

#[tauri::command]
fn latex_show(window: WebviewWindow, session_id: Option<String>) -> Result<(), String> {
    let runtime = editor_runtime(&window)?;
    if runtime.mode != "edit" {
        return Err("LaTeX 渲染服务没有编辑窗口。".into());
    }
    let owner = {
        let active = runtime.active.lock().map_err(|error| error.to_string())?;
        matching_session(&runtime, &active, session_id.as_deref())?.owner
    };
    if runtime.service.is_some() {
        set_owner(&window, owner);
    }
    window.show().map_err(|error| error.to_string())?;
    let _ = window.set_focus();
    Ok(())
}

fn finish(window: &WebviewWindow, session_id: Option<&str>, response: Value, print_id: Option<u64>) -> Result<(), String> {
    let runtime = editor_runtime(window)?;
    let session = {
        let mut active = runtime.active.lock().map_err(|error| error.to_string())?;
        let session = matching_session(&runtime, &active, session_id)?;
        let mut print = runtime.printing.lock().map_err(|error| error.to_string())?;
        if print.as_ref().map(|job| job.id) != print_id {
            return Err("LaTeX 批注正在排版。".into());
        }
        write_response(&session.directory, &response)?;
        *print = None;
        *active = None;
        session
    };
    if let Some(claim) = &session.claim {
        let _ = fs::remove_file(claim);
    }
    if runtime.service.is_none() {
        window.app_handle().exit(0);
    } else if runtime.mode == "edit" {
        let _ = window.hide();
        set_owner(window, None);
    }
    Ok(())
}

#[tauri::command]
fn latex_cancel(window: WebviewWindow, session_id: Option<String>) -> Result<(), String> {
    finish(&window, session_id.as_deref(), json!({"cancelled": true}), None)
}

#[tauri::command]
fn latex_fail(window: WebviewWindow, error: String, session_id: Option<String>) -> Result<(), String> {
    let runtime = editor_runtime(&window)?;
    if runtime.service.is_some() && session_id.is_none()
        && runtime.active.lock().map_err(|error| error.to_string())?.is_none()
    {
        retire_service(window.app_handle());
        return Ok(());
    }
    finish(&window, session_id.as_deref(), json!({"error": error.chars().take(2048).collect::<String>()}), None)
}

#[tauri::command]
async fn latex_print(
    window: WebviewWindow,
    html: String,
    width_pt: f64,
    height_pt: f64,
    result: Value,
    session_id: Option<String>,
) -> Result<(), String> {
    let runtime = editor_runtime(&window)?;
    if html.is_empty() || html.len() > MAX_HTML
        || !(1.0..=14400.0).contains(&width_pt) || !(1.0..=14400.0).contains(&height_pt)
    {
        return Err("LaTeX 批注的排版尺寸无效，或排版内容超出大小上限。".into());
    }
    if !result["source"].is_string() || !result["document"].is_string() || !result["settings"].is_object()
        || serde_json::to_vec(&result).map_err(|error| error.to_string())?.len() as u64 > MAX_JSON
    {
        return Err("LaTeX 编辑结果格式无效或超出大小上限。".into());
    }
    let (session, id, receiver) = {
        let active = runtime.active.lock().map_err(|error| error.to_string())?;
        let session = matching_session(&runtime, &active, session_id.as_deref())?;
        let mut pending = runtime.printing.lock().map_err(|error| error.to_string())?;
        if pending.is_some() {
            return Err("LaTeX 批注正在排版。".into());
        }
        let output = session.directory.join("appearance.tmp.pdf");
        if output.exists() {
            fs::remove_file(&output).map_err(|error| error.to_string())?;
        }
        let id = runtime.print_sequence.fetch_add(1, Ordering::Relaxed);
        let (complete, receiver) = mpsc::channel();
        *pending = Some(PrintJob {
            id, html: html.into_bytes(),
            start: Some(PrintStart { output, width_pt, height_pt, complete }),
            event_token: Arc::new(AtomicI64::new(0)),
        });
        (session, id, receiver)
    };
    let partial = session.directory.join("appearance.tmp.pdf");
    let appearance = session.directory.join("appearance.pdf");
    let rendered = render_pdf(window.app_handle(), id, receiver).await
        .and_then(|_| commit_pdf(&partial, &appearance));
    reset_printer(window.app_handle(), id);
    if let Err(error) = rendered {
        let mut pending = runtime.printing.lock().map_err(|lock| lock.to_string())?;
        if pending.as_ref().is_some_and(|job| job.id == id) {
            *pending = None;
        }
        return Err(error);
    }
    if let Err(error) = finish(&window, session_id.as_deref(), result, Some(id)) {
        let _ = fs::remove_file(&appearance);
        if let Ok(mut pending) = runtime.printing.lock() {
            *pending = None;
        }
        return Err(error);
    }
    Ok(())
}

fn commit_pdf(partial: &Path, appearance: &Path) -> Result<(), String> {
    let mut file = File::open(partial).map_err(|error| error.to_string())?;
    let mut signature = [0; 5];
    if file.metadata().map_err(|error| error.to_string())?.len() > MAX_PDF
        || file.read_exact(&mut signature).is_err() || &signature != b"%PDF-"
    {
        return Err("LaTeX 批注 PDF 无效或超出大小上限。".into());
    }
    drop(file);
    fs::rename(partial, appearance).map_err(|error| error.to_string())
}

fn create_printer(app: &tauri::AppHandle) -> tauri::Result<WebviewWindow> {
    let url = Url::parse(PRINT_URL).expect("static print URL");
    WebviewWindowBuilder::new(app, PRINTER, WebviewUrl::CustomProtocol(url.clone()))
        .visible(false)
        .focused(false)
        .skip_taskbar(true)
        .data_directory(profile())
        .on_navigation(move |target| {
            let mut local = target.clone();
            local.set_query(None);
            local == url && target.query().is_none_or(|query| query.parse::<u64>().is_ok())
        })
        .on_new_window(|_, _| NewWindowResponse::Deny)
        .on_page_load(|window, payload| {
            if payload.event() != PageLoadEvent::Finished {
                return;
            }
            let Some(id) = payload.url().query().and_then(|query| query.parse::<u64>().ok()) else { return };
            let runtime = window.state::<Runtime>();
            let start = runtime.printing.lock().ok().and_then(|mut pending| {
                let job = pending.as_mut().filter(|job| job.id == id)?;
                Some((job.start.take()?, job.event_token.clone()))
            });
            let Some((start, token)) = start else { return };
            let complete = start.complete.clone();
            if let Err(error) = window.with_webview(move |webview| {
                let on_error = start.complete.clone();
                if let Err(error) = print_after_fonts(&webview, id, start, token) {
                    let _ = on_error.send(Err(error.to_string()));
                }
            }) {
                let _ = complete.send(Err(error.to_string()));
            }
        })
        .build()
}

async fn render_pdf(app: &tauri::AppHandle, id: u64, receiver: mpsc::Receiver<Result<(), String>>) -> Result<(), String> {
    let mut url = Url::parse(PRINT_URL).expect("static print URL");
    url.set_query(Some(&id.to_string()));
    let window = app.get_webview_window(PRINTER).ok_or("LaTeX 排版窗口不存在。")?;
    window.navigate(url).map_err(|error| error.to_string())?;
    tauri::async_runtime::spawn_blocking(move || {
        receiver.recv_timeout(Duration::from_secs(15)).map_err(|_| "等待 WebView2 生成 LaTeX 批注 PDF 超时。".to_string())?
    }).await.map_err(|error| error.to_string())?
}

fn reset_printer(app: &tauri::AppHandle, id: u64) {
    let runtime = app.state::<Runtime>();
    let token = runtime.printing.lock().ok().and_then(|pending| {
        Some(pending.as_ref().filter(|job| job.id == id)?.event_token.swap(0, Ordering::AcqRel))
    });
    if let Some(window) = app.get_webview_window(PRINTER) {
        if let Some(token) = token.filter(|token| *token != 0) {
            let _ = window.with_webview(move |webview| unsafe {
                if let Ok(core) = webview.controller().CoreWebView2() {
                    let _ = core.remove_WebMessageReceived(token);
                }
            });
        }
        let _ = window.navigate(Url::parse(PRINT_URL).expect("static print URL"));
    }
}

fn print_after_fonts(webview: &PlatformWebview, id: u64, start: PrintStart, event_token: Arc<AtomicI64>) -> windows::core::Result<()> {
    unsafe {
        let core = webview.controller().CoreWebView2()?;
        let environment: ICoreWebView2Environment6 = webview.environment().cast()?;
        let settings = environment.CreatePrintSettings()?;
        settings.SetPageWidth(start.width_pt / 72.0)?;
        settings.SetPageHeight(start.height_pt / 72.0)?;
        settings.SetMarginLeft(0.0)?;
        settings.SetMarginTop(0.0)?;
        settings.SetMarginRight(0.0)?;
        settings.SetMarginBottom(0.0)?;
        settings.SetShouldPrintHeaderAndFooter(false)?;
        settings.SetShouldPrintBackgrounds(true)?;
        let path: Vec<u16> = start.output.as_os_str().encode_wide().chain(std::iter::once(0)).collect();
        let completion = start.complete.clone();
        let ready = format!("{READY_MESSAGE}:{id}");
        let expected = ready.clone();
        let token_ref = event_token.clone();
        let mut token = 0;
        core.add_WebMessageReceived(&WebMessageReceivedEventHandler::create(Box::new(move |sender, event| {
            let (Some(sender), Some(event)) = (sender, event) else { return Ok(()) };
            let mut message = PWSTR::null();
            if event.TryGetWebMessageAsString(&mut message).is_err()
                || webview2_com::take_pwstr(message) != expected
            {
                return Ok(());
            }
            let token = token_ref.swap(0, Ordering::AcqRel);
            if token == 0 {
                return Ok(());
            }
            let _ = sender.remove_WebMessageReceived(token);
            let complete = completion.clone();
            let done = PrintToPdfCompletedHandler::create(Box::new(move |status, success| {
                let result = status.map_err(|error| error.to_string()).and_then(|_| {
                    success.then_some(()).ok_or_else(|| "WebView2 无法生成 LaTeX 批注 PDF。".to_string())
                });
                let _ = complete.send(result);
                Ok(())
            }));
            let start = sender.cast::<ICoreWebView2_7>().and_then(|core| {
                core.PrintToPdf(PCWSTR(path.as_ptr()), &settings, &done)
            });
            if let Err(error) = start {
                let _ = completion.send(Err(error.to_string()));
            }
            Ok(())
        })), &mut token)?;
        event_token.store(token, Ordering::Release);
        let script: Vec<u16> = format!("document.fonts.ready.then(() => window.chrome.webview.postMessage('{ready}')); true;")
            .encode_utf16().chain(std::iter::once(0)).collect();
        let done = ExecuteScriptCompletedHandler::create(Box::new(move |status, _| {
            if let Err(error) = status {
                let _ = start.complete.send(Err(error.to_string()));
            }
            Ok(())
        }));
        core.ExecuteScript(PCWSTR(script.as_ptr()), &done)
    }
}
