use crate::contract::RunningApp;
use crate::state::AppRef;
use x11rb::connection::Connection;
use x11rb::protocol::xproto::{AtomEnum, ConnectionExt as _};
use x11rb::rust_connection::RustConnection;

const NET_CLIENT_LIST: &str = "_NET_CLIENT_LIST";
const NET_ACTIVE_WINDOW: &str = "_NET_ACTIVE_WINDOW";
const NET_WM_NAME: &str = "_NET_WM_NAME";
const NET_WM_PID: &str = "_NET_WM_PID";
const NET_WM_STATE: &str = "_NET_WM_STATE";
const NET_WM_STATE_HIDDEN: &str = "_NET_WM_STATE_HIDDEN";
const NET_WM_STATE_FULLSCREEN: &str = "_NET_WM_STATE_FULLSCREEN";
const NET_WM_WINDOW_TYPE: &str = "_NET_WM_WINDOW_TYPE";
const NET_WM_WINDOW_TYPE_DOCK: &str = "_NET_WM_WINDOW_TYPE_DOCK";
const NET_WM_WINDOW_TYPE_DESKTOP: &str = "_NET_WM_WINDOW_TYPE_DESKTOP";

pub fn list_running_apps() -> Result<Vec<RunningApp>, String> {
    let (conn, screen_num) = x11rb::connect(None).map_err(|error| error.to_string())?;
    let root = conn.setup().roots[screen_num].root;
    let client_list = intern(&conn, NET_CLIENT_LIST)?;
    let windows = get_property_u32(&conn, root, client_list, AtomEnum::WINDOW)?;

    let mut apps = Vec::new();
    for window in windows {
        if is_own_window(&conn, window) || !is_user_window(&conn, window)? {
            continue;
        }
        let title = window_title(&conn, window)?;
        if title.trim().is_empty() {
            continue;
        }
        let app_name = window_class(&conn, window).unwrap_or_else(|| title.clone());
        apps.push(RunningApp {
            id: format!("0x{window:x}"),
            app_name,
            title,
            dir: None,
        });
    }
    apps.sort_by(|left, right| {
        left.app_name
            .to_lowercase()
            .cmp(&right.app_name.to_lowercase())
            .then_with(|| left.title.cmp(&right.title))
    });
    Ok(apps)
}

pub fn active_app() -> Result<Option<AppRef>, String> {
    let (conn, screen_num) = x11rb::connect(None).map_err(|error| error.to_string())?;
    let root = conn.setup().roots[screen_num].root;
    let active_atom = intern(&conn, NET_ACTIVE_WINDOW)?;
    let windows = get_property_u32(&conn, root, active_atom, AtomEnum::WINDOW)?;
    let Some(window) = windows.first().copied().filter(|window| *window != 0) else {
        return Ok(None);
    };
    if is_own_window(&conn, window) {
        return Ok(None);
    }
    let title = window_title(&conn, window)?;
    if title.trim().is_empty() {
        return Ok(None);
    }
    let name = window_class(&conn, window).unwrap_or(title);
    Ok(Some(AppRef {
        id: format!("0x{window:x}"),
        name,
        dir: None,
    }))
}

pub fn active_fullscreen() -> Result<Option<AppRef>, String> {
    let (conn, screen_num) = x11rb::connect(None).map_err(|error| error.to_string())?;
    let root = conn.setup().roots[screen_num].root;
    let active_atom = intern(&conn, NET_ACTIVE_WINDOW)?;
    let windows = get_property_u32(&conn, root, active_atom, AtomEnum::WINDOW)?;
    let Some(window) = windows.first().copied().filter(|window| *window != 0) else {
        return Ok(None);
    };
    if is_own_window(&conn, window) {
        return Ok(None);
    }
    let state_atom = intern(&conn, NET_WM_STATE)?;
    let fullscreen_atom = intern(&conn, NET_WM_STATE_FULLSCREEN)?;
    let states = get_property_u32(&conn, window, state_atom, AtomEnum::ATOM).unwrap_or_default();
    if !states.contains(&fullscreen_atom) {
        return Ok(None);
    }
    let title = window_title(&conn, window)?;
    if title.trim().is_empty() {
        return Ok(None);
    }
    let name = window_class(&conn, window).unwrap_or(title);
    Ok(Some(AppRef {
        id: format!("0x{window:x}"),
        name,
        dir: None,
    }))
}

fn is_own_window(conn: &RustConnection, window: u32) -> bool {
    let Ok(atom) = intern(conn, NET_WM_PID) else {
        return false;
    };
    let Ok(pids) = get_property_u32(conn, window, atom, AtomEnum::CARDINAL) else {
        return false;
    };
    pids.first()
        .is_some_and(|pid| *pid == std::process::id())
}

fn is_user_window(conn: &RustConnection, window: u32) -> Result<bool, String> {
    let state_atom = intern(conn, NET_WM_STATE)?;
    let hidden_atom = intern(conn, NET_WM_STATE_HIDDEN)?;
    if let Ok(states) = get_property_u32(conn, window, state_atom, AtomEnum::ATOM) {
        if states.contains(&hidden_atom) {
            return Ok(false);
        }
    }

    let type_atom = intern(conn, NET_WM_WINDOW_TYPE)?;
    let dock_atom = intern(conn, NET_WM_WINDOW_TYPE_DOCK)?;
    let desktop_atom = intern(conn, NET_WM_WINDOW_TYPE_DESKTOP)?;
    if let Ok(types) = get_property_u32(conn, window, type_atom, AtomEnum::ATOM) {
        if types.contains(&dock_atom) || types.contains(&desktop_atom) {
            return Ok(false);
        }
    }
    Ok(true)
}

fn window_title(conn: &RustConnection, window: u32) -> Result<String, String> {
    let name_atom = intern(conn, NET_WM_NAME)?;
    if let Ok(title) = get_property_text(conn, window, name_atom, AtomEnum::ANY) {
        if !title.trim().is_empty() {
            return Ok(title);
        }
    }
    get_property_text(conn, window, u32::from(AtomEnum::WM_NAME), AtomEnum::ANY)
}

fn window_class(conn: &RustConnection, window: u32) -> Option<String> {
    let atom = u32::from(AtomEnum::WM_CLASS);
    let reply = conn
        .get_property(false, window, atom, AtomEnum::STRING, 0, 1024)
        .ok()?
        .reply()
        .ok()?;
    let text = String::from_utf8_lossy(&reply.value);
    let mut parts = text.split('\0').filter(|part| !part.is_empty());
    let instance = parts.next().unwrap_or("").trim();
    let class = parts.next().unwrap_or(instance).trim();
    if class.is_empty() {
        None
    } else {
        Some(class.to_string())
    }
}

fn intern(conn: &RustConnection, name: &str) -> Result<u32, String> {
    conn.intern_atom(false, name.as_bytes())
        .map_err(|error| error.to_string())?
        .reply()
        .map(|reply| reply.atom)
        .map_err(|error| error.to_string())
}

fn get_property_u32(
    conn: &RustConnection,
    window: u32,
    property: u32,
    property_type: AtomEnum,
) -> Result<Vec<u32>, String> {
    let reply = conn
        .get_property(false, window, property, property_type, 0, 4096)
        .map_err(|error| error.to_string())?
        .reply()
        .map_err(|error| error.to_string())?;
    Ok(reply.value32().map(|values| values.collect()).unwrap_or_default())
}

fn get_property_text(
    conn: &RustConnection,
    window: u32,
    property: u32,
    property_type: AtomEnum,
) -> Result<String, String> {
    let reply = conn
        .get_property(false, window, property, property_type, 0, 4096)
        .map_err(|error| error.to_string())?
        .reply()
        .map_err(|error| error.to_string())?;
    Ok(String::from_utf8_lossy(&reply.value).into_owned())
}
