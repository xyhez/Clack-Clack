use crate::contract::{
    AutostartStatus, DownloadResult, HitRegion, RunningApp, SettingsState, StateView, UpdateInfo,
};
use crate::state::{AppState, Permissions, Settings};
use serde_json::Value;
use std::sync::atomic::Ordering;
use tauri::{AppHandle, Emitter, Manager, PhysicalPosition, PhysicalSize, State, WebviewWindow};
use tauri_plugin_autostart::ManagerExt;

fn read_settings(state: &AppState) -> Result<Settings, String> {
    state
        .settings
        .lock()
        .map(|settings| settings.clone())
        .map_err(|_| "设置锁失效".to_string())
}

fn emit_settings(app: &AppHandle, settings: &Settings) {
    if let Err(error) = app.emit("pet-settings", settings) {
        log::warn!("pet-settings 发送失败: {error}");
    }
}

fn emit_action(app: &AppHandle, action: &str) {
    if let Err(error) = app.emit("pet-action", action) {
        log::warn!("pet-action 发送失败: {error}");
    }
}

pub fn show_settings(app: &AppHandle) {
    log::info!("显示设置窗口");
    if let Some(window) = app.get_webview_window("settings") {
        if let Err(error) = window.show() {
            log::warn!("显示设置窗口失败: {error}");
        }
        if let Err(error) = window.set_focus() {
            log::warn!("聚焦设置窗口失败: {error}");
        }
    }
}

pub fn reset_pet_position(app: &AppHandle) {
    if let Some(window) = app.get_webview_window("main") {
        if let Err(error) = position_bottom_right(&window) {
            log::warn!("重置位置失败: {error}");
        }
    }
}

pub fn apply_pet_hidden(app: &AppHandle, hidden: bool) -> Result<(), String> {
    log::info!("设置桌宠隐藏: {hidden}");
    let state = app.state::<AppState>();
    state.auto_hidden.store(false, Ordering::SeqCst);
    let updated = {
        let guard = state
            .settings
            .lock()
            .map_err(|_| "设置锁失效".to_string())?;
        let mut next = guard.clone();
        next.hidden = hidden;
        next
    };
    state.save_settings(&updated)?;
    {
        let mut guard = state
            .settings
            .lock()
            .map_err(|_| "设置锁失效".to_string())?;
        *guard = updated.clone();
    }
    emit_settings(app, &updated);
    if let Some(window) = app.get_webview_window("main") {
        if hidden {
            emit_action(app, "hide");
            window.hide().map_err(|e| e.to_string())?;
        } else {
            window.show().map_err(|e| e.to_string())?;
            emit_action(app, "show");
        }
    }
    Ok(())
}

pub fn toggle_pet(app: &AppHandle) {
    let hidden = app
        .state::<AppState>()
        .settings
        .lock()
        .map(|settings| settings.hidden)
        .unwrap_or(false);
    if let Err(error) = apply_pet_hidden(app, !hidden) {
        log::warn!("切换显示状态失败: {error}");
    }
}

pub fn update_fullscreen_visibility(app: &AppHandle) {
    let state = app.state::<AppState>();
    let Ok(settings) = state.settings.lock().map(|settings| settings.clone()) else {
        return;
    };
    let Some(window) = app.get_webview_window("main") else {
        return;
    };

    if !settings.hide_in_fullscreen {
        if state.auto_hidden.swap(false, Ordering::SeqCst) && !settings.hidden {
            let _ = window.show();
            emit_action(app, "show");
        }
        return;
    }

    let active = crate::x11_windows::active_fullscreen().ok().flatten();
    let should_hide = active
        .as_ref()
        .map(|active| {
            settings.fullscreen_targets.is_empty()
                || settings
                    .fullscreen_targets
                    .iter()
                    .any(|target| target.id == active.id || target.name == active.name)
        })
        .unwrap_or(false);

    let was_auto_hidden = state.auto_hidden.swap(should_hide, Ordering::SeqCst);
    if should_hide && !was_auto_hidden && !settings.hidden {
        log::info!("检测到全屏应用，隐藏桌宠");
        let _ = window.hide();
        emit_action(app, "hide");
    } else if !should_hide && was_auto_hidden && !settings.hidden {
        log::info!("全屏应用退出，恢复桌宠");
        let _ = window.show();
        emit_action(app, "show");
    }
}

pub fn apply_window_settings(app: &AppHandle, settings: &Settings) {
    let Some(window) = app.get_webview_window("main") else {
        return;
    };
    if let Err(error) = window.set_always_on_top(settings.always_on_top) {
        log::warn!("设置置顶失败: {error}");
    }
    if let Err(error) = window.set_visible_on_all_workspaces(settings.show_on_all_spaces) {
        log::warn!("设置跨工作区失败: {error}");
    }
    if settings.click_through {
        if let Err(error) = window.set_ignore_cursor_events(true) {
            log::warn!("开启整窗穿透失败: {error}");
        }
    } else {
        if let Err(error) = window.set_ignore_cursor_events(false) {
            log::warn!("关闭整窗穿透失败: {error}");
        }
        let state = app.state::<AppState>();
        let regions = state
            .hit_regions
            .lock()
            .map(|regions| regions.clone())
            .unwrap_or_default();
        let scale = state
            .window_geometry
            .lock()
            .map(|geometry| geometry.scale)
            .unwrap_or(1.0);
        if let Err(error) = crate::window::apply_hit_regions(&window, &regions, scale) {
            log::warn!("应用命中区失败: {error}");
        }
    }
    if settings.hidden {
        if let Err(error) = window.hide() {
            log::warn!("隐藏窗口失败: {error}");
        }
    } else if let Err(error) = window.show() {
        log::warn!("显示窗口失败: {error}");
    }
}

pub fn update_window_geometry(
    app: &AppHandle,
    position: Option<(f64, f64)>,
    scale: Option<f64>,
) {
    let state = app.state::<AppState>();
    let Ok(mut geometry) = state.window_geometry.lock() else {
        return;
    };
    let previous = *geometry;
    if let Some((x, y)) = position {
        geometry.x = x;
        geometry.y = y;
    }
    if let Some(scale) = scale {
        if scale > 0.0 {
            geometry.scale = scale;
        }
    }
    geometry.valid = true;
    if (previous.x - geometry.x).abs() > 0.5
        || (previous.y - geometry.y).abs() > 0.5
        || (previous.scale - geometry.scale).abs() > 0.001
        || !previous.valid
    {
        log::debug!(
            "窗口几何: x={:.1} y={:.1} scale={:.3}",
            geometry.x,
            geometry.y,
            geometry.scale
        );
    }
}

pub fn refresh_window_geometry(app: &AppHandle) {
    let Some(window) = app.get_webview_window("main") else {
        return;
    };
    let position = window
        .outer_position()
        .ok()
        .map(|position| (position.x as f64, position.y as f64));
    let reported = window.scale_factor().ok();
    // UOS 上 GTK 分数缩放可能让 scale_factor 报 1.0，而实际窗口是 1.25。
    // 用物理外框宽度 / 逻辑宽度 564 校准。
    let ratio = window
        .outer_size()
        .ok()
        .map(|size| size.width as f64 / 564.0)
        .filter(|value| (1.0..=4.0).contains(value));
    let scale = match (reported, ratio) {
        (Some(reported), Some(ratio)) if (reported - ratio).abs() > 0.01 => Some(ratio),
        (Some(reported), _) => Some(reported),
        (None, Some(ratio)) => Some(ratio),
        (None, None) => None,
    };
    update_window_geometry(app, position, scale);
}

pub fn position_bottom_right(window: &WebviewWindow) -> Result<(), String> {
    let monitor = window
        .current_monitor()
        .map_err(|e| e.to_string())?
        .ok_or_else(|| "未找到当前显示器".to_string())?;
    let screen = monitor.size();
    let origin = monitor.position();
    let outer = window.outer_size().map_err(|e| e.to_string())?;
    let x = origin.x + screen.width.saturating_sub(outer.width) as i32 - 32;
    let y = origin.y + screen.height.saturating_sub(outer.height) as i32 - 80;
    window
        .set_position(PhysicalPosition::new(x, y))
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub fn get_state(state: State<'_, AppState>) -> Result<StateView, String> {
    let settings = read_settings(&state)?;
    let input = state.current_frame();
    Ok(StateView {
        hidden: settings.hidden,
        settings,
        permissions: input.permissions.clone(),
        platform: "linux".into(),
        exposed: true,
        win7_layered: false,
        input,
    })
}

#[tauri::command]
pub fn get_settings_state(state: State<'_, AppState>) -> Result<SettingsState, String> {
    Ok(SettingsState {
        settings: read_settings(&state)?,
        status: state.current_frame(),
    })
}

#[tauri::command]
pub fn update_settings(
    app: AppHandle,
    state: State<'_, AppState>,
    patch: Value,
) -> Result<Settings, String> {
    if let Some(object) = patch.as_object() {
        log::debug!("更新设置字段: {:?}", object.keys().collect::<Vec<_>>());
    }
    let updated = {
        let current = state
            .settings
            .lock()
            .map_err(|_| "设置锁失效".to_string())?;
        current.apply_patch(&patch)?.normalize()
    };
    state.save_settings(&updated)?;
    {
        let mut guard = state
            .settings
            .lock()
            .map_err(|_| "设置锁失效".to_string())?;
        *guard = updated.clone();
    }
    apply_window_settings(&app, &updated);
    emit_settings(&app, &updated);
    Ok(updated)
}

#[tauri::command]
pub fn set_hit_regions(
    app: AppHandle,
    state: State<'_, AppState>,
    regions: Vec<HitRegion>,
) -> Result<(), String> {
    let click_through = read_settings(&state)?.click_through;
    let scale = state
        .window_geometry
        .lock()
        .map(|geometry| geometry.scale)
        .unwrap_or(1.0);
    {
        let mut guard = state
            .hit_regions
            .lock()
            .map_err(|_| "命中区锁失效".to_string())?;
        *guard = regions.clone();
    }
    if !click_through {
        if let Some(window) = app.get_webview_window("main") {
            if let Err(error) = crate::window::apply_hit_regions(&window, &regions, scale) {
                log::warn!("应用命中区失败: {error}");
                return Err(error);
            }
        }
    }
    Ok(())
}

#[tauri::command]
pub fn request_permission(
    state: State<'_, AppState>,
    kind: String,
) -> Result<Permissions, String> {
    log::info!("请求权限: {kind}");
    let snapshot = state
        .snapshot
        .lock()
        .map_err(|_| "输入状态锁失效".to_string())?;
    Ok(snapshot.permissions.clone())
}

#[tauri::command]
pub fn open_privacy_settings(kind: String) -> Result<(), String> {
    log::info!("打开隐私设置: {kind}");
    Ok(())
}

#[tauri::command]
pub fn begin_drag(window: WebviewWindow) -> Result<(), String> {
    log::info!("begin_drag 收到");
    window.start_dragging().map_err(|e| e.to_string())
}

#[tauri::command]
pub async fn check_update(app: AppHandle) -> Result<UpdateInfo, String> {
    tauri::async_runtime::spawn_blocking(move || crate::updater::check(&app))
        .await
        .map_err(|error| error.to_string())?
}

#[tauri::command]
pub async fn download_update(
    app: AppHandle,
    file: String,
) -> Result<DownloadResult, String> {
    let result = tauri::async_runtime::spawn_blocking(move || {
        crate::updater::download(&app, &file)
    })
    .await
    .map_err(|error| error.to_string())?;
    result.map(|path| DownloadResult { path })
}

#[tauri::command]
pub fn cancel_update(app: AppHandle) -> Result<(), String> {
    crate::updater::cancel(&app);
    Ok(())
}

#[tauri::command]
pub fn reveal_download(path: String) -> Result<(), String> {
    let target = std::path::Path::new(&path);
    let parent = target.parent().unwrap_or(target);
    open_external(&parent.to_string_lossy())
}

#[tauri::command]
pub fn open_link(url: String) -> Result<(), String> {
    if !(url.starts_with("https://") || url.starts_with("http://")) {
        return Err("仅允许打开 http/https 链接".into());
    }
    open_external(&url)
}

#[tauri::command]
pub fn autostart_enabled(app: AppHandle) -> Result<AutostartStatus, String> {
    let enabled = app
        .autolaunch()
        .is_enabled()
        .map_err(|error| error.to_string())?;
    Ok(AutostartStatus {
        enabled,
        requires_approval: false,
    })
}

#[tauri::command]
pub fn diag_note(note: String) -> Result<(), String> {
    log::info!("diag: {note}");
    Ok(())
}

#[tauri::command]
pub fn show_pet_menu(app: AppHandle) -> Result<(), String> {
    crate::tray::popup(&app)
}

#[tauri::command]
pub fn present_win7_frame() -> Result<(), String> {
    Err("present_win7_frame 仅支持 Windows 7".into())
}

#[tauri::command]
pub fn pet_hidden(state: State<'_, AppState>) -> Result<bool, String> {
    Ok(read_settings(&state)?.hidden)
}

#[tauri::command]
pub fn set_pet_hidden(app: AppHandle, hidden: bool) -> Result<(), String> {
    apply_pet_hidden(&app, hidden)
}

#[tauri::command]
pub fn pick_fullscreen_app() -> Result<Option<crate::state::AppRef>, String> {
    crate::x11_windows::active_app()
}

#[tauri::command]
pub fn list_running_apps() -> Result<Vec<RunningApp>, String> {
    crate::x11_windows::list_running_apps()
}

#[tauri::command]
pub fn set_autostart(app: AppHandle, enabled: bool) -> Result<AutostartStatus, String> {
    let autolaunch = app.autolaunch();
    if enabled {
        autolaunch.enable().map_err(|error| error.to_string())?;
    } else {
        autolaunch.disable().map_err(|error| error.to_string())?;
    }
    Ok(AutostartStatus {
        enabled,
        requires_approval: false,
    })
}

#[tauri::command]
pub fn reset_position(app: AppHandle) -> Result<(), String> {
    reset_pet_position(&app);
    Ok(())
}

#[tauri::command]
pub fn reset_window_bounds(
    window: WebviewWindow,
    width: f64,
    height: f64,
) -> Result<(), String> {
    let width = width.round().max(1.0) as u32;
    let height = height.round().max(1.0) as u32;
    window
        .set_size(PhysicalSize::new(width, height))
        .map_err(|e| e.to_string())
}

#[tauri::command]
pub fn quit_app(app: AppHandle) {
    app.exit(0);
}

fn open_external(target: &str) -> Result<(), String> {
    let mut child = std::process::Command::new("xdg-open")
        .arg(target)
        .spawn()
        .map_err(|e| e.to_string())?;
    std::thread::spawn(move || {
        let _ = child.wait();
    });
    Ok(())
}
