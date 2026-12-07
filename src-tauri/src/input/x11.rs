use crate::input::keymap;
use crate::state::{AppState, Cursor};
use std::collections::HashMap;
use std::time::{Duration, Instant};
use tauri::{AppHandle, Manager};
use x11rb::connection::Connection;
use x11rb::protocol::xinput::{self, ConnectionExt as XinputConnectionExt};
use x11rb::protocol::xkb::{self, ConnectionExt as XkbConnectionExt};
use x11rb::protocol::xproto::{self, ConnectionExt as XprotoConnectionExt};
use x11rb::protocol::Event;
use x11rb::rust_connection::RustConnection;

pub fn spawn(app: AppHandle) {
    std::thread::spawn(move || loop {
        if let Err(error) = run(&app) {
            log::warn!("X11 输入监听退出: {error}; 2 秒后重连");
            set_listener(&app, false);
            std::thread::sleep(Duration::from_secs(2));
        }
    });
}

fn run(app: &AppHandle) -> Result<(), String> {
    let (conn, screen_num) = x11rb::connect(None).map_err(|e| e.to_string())?;
    let root = conn.setup().roots[screen_num].root;

    conn.xinput_xi_query_version(2, 1)
        .map_err(|e| e.to_string())?
        .reply()
        .map_err(|e| e.to_string())?;

    let masks = [xinput::EventMask {
        deviceid: 0,
        mask: vec![
            xinput::XIEventMask::RAW_KEY_PRESS
                | xinput::XIEventMask::RAW_KEY_RELEASE
                | xinput::XIEventMask::RAW_BUTTON_PRESS
                | xinput::XIEventMask::RAW_BUTTON_RELEASE
                | xinput::XIEventMask::RAW_MOTION,
        ],
    }];
    conn.xinput_xi_select_events(root, &masks)
        .map_err(|e| e.to_string())?
        .check()
        .map_err(|e| e.to_string())?;

    conn.xkb_use_extension(1, 0)
        .map_err(|e| e.to_string())?
        .reply()
        .map_err(|e| e.to_string())?;

    set_listener(app, true);
    refresh_layout(app);
    refresh_caps(app, &conn);
    if let Ok((x, y)) = pointer_position(&conn, root) {
        update_cursor(app, x, y);
    }
    log::info!("X11 Raw 输入监听已启动");

    let mut last_pointer_query = Instant::now() - Duration::from_secs(1);
    let mut last_layout = Instant::now();
    let mut last_caps = Instant::now();
    let mut deduper = Deduper::default();

    loop {
        if last_layout.elapsed() >= Duration::from_secs(5) {
            refresh_layout(app);
            last_layout = Instant::now();
        }
        if last_caps.elapsed() >= Duration::from_millis(500) {
            refresh_caps(app, &conn);
            last_caps = Instant::now();
        }

        match conn.poll_for_event().map_err(|e| e.to_string())? {
            Some(event) => match event {
                Event::XinputRawKeyPress(event) => {
                    if is_duplicate_device(&event, 1, &mut deduper) {
                        continue;
                    }
                    handle_key(app, &conn, event.detail as u8, true);
                }
                Event::XinputRawKeyRelease(event) => {
                    if is_duplicate_device(&event, 2, &mut deduper) {
                        continue;
                    }
                    handle_key(app, &conn, event.detail as u8, false);
                }
                Event::XinputRawButtonPress(event) => {
                    if is_duplicate_device(&event, 3, &mut deduper) {
                        continue;
                    }
                    handle_pointer_refresh(app, &conn, root, &mut last_pointer_query);
                    handle_button(app, event.detail as u8, true);
                }
                Event::XinputRawButtonRelease(event) => {
                    if is_duplicate_device(&event, 4, &mut deduper) {
                        continue;
                    }
                    handle_pointer_refresh(app, &conn, root, &mut last_pointer_query);
                    handle_button(app, event.detail as u8, false);
                }
                Event::XinputRawMotion(_) => {
                    handle_pointer_refresh(app, &conn, root, &mut last_pointer_query);
                }
                _ => {}
            },
            None => std::thread::sleep(Duration::from_millis(2)),
        }
    }
}

#[derive(Default)]
struct Deduper {
    last: HashMap<(u8, u8, u16), Instant>,
}

impl Deduper {
    fn duplicate(&mut self, kind: u8, detail: u8, source: u16) -> bool {
        let now = Instant::now();
        let key = (kind, detail, source);
        if let Some(previous) = self.last.get(&key) {
            if now.duration_since(*previous) < Duration::from_millis(3) {
                self.last.insert(key, now);
                return true;
            }
        }
        self.last.insert(key, now);
        self.last.retain(|_, time| now.duration_since(*time) < Duration::from_secs(1));
        false
    }
}

/// XIAllDevices 会同时投递主设备与从设备事件；保留 sourceid 对应的从设备事件，
/// 并对极短时间内的同源重复事件去重。
fn is_duplicate_device<T>(event: &T, kind: u8, deduper: &mut Deduper) -> bool
where
    T: RawDeviceEvent,
{
    if event.sourceid() != 0 && event.deviceid() != event.sourceid() {
        return true;
    }
    deduper.duplicate(kind, event.detail() as u8, event.sourceid())
}

trait RawDeviceEvent {
    fn deviceid(&self) -> u16;
    fn sourceid(&self) -> u16;
    fn detail(&self) -> u32;
}

impl RawDeviceEvent for xinput::RawKeyPressEvent {
    fn deviceid(&self) -> u16 {
        self.deviceid
    }
    fn sourceid(&self) -> u16 {
        self.sourceid
    }
    fn detail(&self) -> u32 {
        self.detail
    }
}

impl RawDeviceEvent for xinput::RawButtonPressEvent {
    fn deviceid(&self) -> u16 {
        self.deviceid
    }
    fn sourceid(&self) -> u16 {
        self.sourceid
    }
    fn detail(&self) -> u32 {
        self.detail
    }
}

fn set_listener(app: &AppHandle, running: bool) {
    let state = app.state::<AppState>();
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    snapshot.permissions.supported = true;
    snapshot.permissions.listener_running = running;
    snapshot.permissions.input_monitoring = running;
    snapshot.permissions.accessibility = false;
}

fn refresh_layout(app: &AppHandle) {
    let layout = detect_layout();
    let state = app.state::<AppState>();
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    if snapshot.input_layout != layout {
        log::info!("键盘布局: {layout}");
        snapshot.input_layout = layout;
    }
}

fn refresh_caps(app: &AppHandle, conn: &RustConnection) {
    let device = u16::from(xkb::ID::USE_CORE_KBD);
    let Ok(cookie) = conn.xkb_get_state(device) else {
        return;
    };
    let Ok(reply) = cookie.reply() else {
        return;
    };
    let caps = reply.locked_mods.contains(xproto::ModMask::LOCK);
    let state = app.state::<AppState>();
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    if snapshot.caps_lock != caps {
        log::debug!("capsLock={caps}");
    }
    snapshot.caps_lock = caps;
}

fn handle_key(app: &AppHandle, conn: &RustConnection, keycode: u8, pressed: bool) {
    let Some(code) = keymap::dom_code(keycode) else {
        log::debug!("未映射按键 keycode={keycode} pressed={pressed}");
        return;
    };
    let state = app.state::<AppState>();
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    if pressed {
        let pulse_id = state.next_pulse_id();
        snapshot.press_key(code, pulse_id);
        log::debug!("key press {code} pulse={pulse_id}");
    } else {
        snapshot.release_key(code);
        log::debug!("key release {code}");
    }
    drop(snapshot);
    refresh_caps(app, conn);
}

fn handle_button(app: &AppHandle, button: u8, pressed: bool) {
    let code = match button {
        1 => "MouseLeft",
        2 => "MouseMiddle",
        3 => "MouseRight",
        8 => "MouseBack",
        9 => "MouseForward",
        4 | 5 => {
            if pressed {
                let wheel = if button == 4 { "WheelUp" } else { "WheelDown" };
                let state = app.state::<AppState>();
                let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
                let pulse_id = state.next_pulse_id();
                snapshot.wheel(wheel, pulse_id);
                log::debug!("wheel {wheel} pulse={pulse_id}");
            }
            return;
        }
        _ => {
            log::debug!("未映射鼠标键 button={button} pressed={pressed}");
            return;
        }
    };
    let state = app.state::<AppState>();
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    if pressed {
        let pulse_id = state.next_pulse_id();
        snapshot.press_button(code, pulse_id);
        log::debug!("button press {code} pulse={pulse_id}");
    } else {
        snapshot.release_button(code);
        log::debug!("button release {code}");
    }
}

fn handle_pointer_refresh(
    app: &AppHandle,
    conn: &RustConnection,
    root: u32,
    last_query: &mut Instant,
) {
    if last_query.elapsed() < Duration::from_millis(8) {
        return;
    }
    *last_query = Instant::now();
    if let Ok((x, y)) = pointer_position(conn, root) {
        update_cursor(app, x, y);
    }
}

fn pointer_position(conn: &RustConnection, root: u32) -> Result<(i16, i16), String> {
    let reply = conn
        .query_pointer(root)
        .map_err(|e| e.to_string())?
        .reply()
        .map_err(|e| e.to_string())?;
    if !reply.same_screen {
        return Err("指针不在当前屏幕".into());
    }
    Ok((reply.root_x, reply.root_y))
}

fn update_cursor(app: &AppHandle, root_x: i16, root_y: i16) {
    let state = app.state::<AppState>();
    let geometry = *state
        .window_geometry
        .lock()
        .expect("window geometry poisoned");
    if !geometry.valid {
        return;
    }
    let scale = if geometry.scale > 0.0 {
        geometry.scale
    } else {
        1.0
    };
    // 前端 cursor 使用窗口内 CSS 坐标（stage-local），不是屏幕绝对坐标。
    let cursor = Cursor {
        x: (root_x as f64 - geometry.x) / scale,
        y: (root_y as f64 - geometry.y) / scale,
    };
    let mut snapshot = state.snapshot.lock().expect("input snapshot poisoned");
    let moved = (cursor.x - snapshot.cursor.x).abs() > 20.0
        || (cursor.y - snapshot.cursor.y).abs() > 20.0;
    if moved {
        log::debug!("cursor {:.1},{:.1}", cursor.x, cursor.y);
    }
    snapshot.cursor = cursor;
    snapshot.mouse_delta = None;
}

fn detect_layout() -> String {
    if let Ok(output) = std::process::Command::new("setxkbmap")
        .arg("-query")
        .output()
    {
        let text = String::from_utf8_lossy(&output.stdout);
        for line in text.lines() {
            if let Some(value) = line.strip_prefix("layout:") {
                let first = value.trim().split(',').next().unwrap_or("us");
                return normalize_layout(first);
            }
        }
    }
    normalize_layout(&std::env::var("XKB_DEFAULT_LAYOUT").unwrap_or_default())
}

fn normalize_layout(layout: &str) -> String {
    let layout = layout.trim().to_lowercase();
    match layout.as_str() {
        "jp" => "ja".into(),
        "kr" => "ko".into(),
        "ua" => "uk".into(),
        "us" | "gb" | "fr" | "de" | "ja" | "ko" | "ru" | "es" | "uk" => layout,
        _ => "us".into(),
    }
}
