use tauri::image::Image;
use tauri::menu::{Menu, MenuItem};
use tauri::tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent};
use tauri::{AppHandle, Manager};

const TRAY_ID: &str = "clack-tray";

fn build_menu(app: &AppHandle) -> tauri::Result<Menu<tauri::Wry>> {
    let toggle = MenuItem::with_id(app, "toggle", "显示 / 隐藏", true, None::<&str>)?;
    let settings = MenuItem::with_id(app, "settings", "设置…", true, None::<&str>)?;
    let reset = MenuItem::with_id(app, "reset", "重置位置", true, None::<&str>)?;
    let quit = MenuItem::with_id(app, "quit", "退出", true, None::<&str>)?;
    Menu::with_items(app, &[&toggle, &settings, &reset, &quit])
}

pub fn setup(app: &AppHandle) -> tauri::Result<()> {
    let menu = build_menu(app)?;
    let icon = Image::from_bytes(include_bytes!("../../icons/32x32.png"))?;
    TrayIconBuilder::with_id(TRAY_ID)
        .icon(icon)
        .tooltip("Clack Clack")
        .menu(&menu)
        .show_menu_on_left_click(false)
        .on_menu_event(|app, event| handle_menu(app, event.id.as_ref()))
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                crate::commands::toggle_pet(tray.app_handle());
            }
        })
        .build(app)?;
    Ok(())
}

/// 右键猫身/托盘弹出同一个菜单。菜单事件由托盘注册的全局 menu handler 接收。
pub fn popup(app: &AppHandle) -> Result<(), String> {
    let menu = build_menu(app).map_err(|error| error.to_string())?;
    let Some(window) = app.get_webview_window("main") else {
        return Err("主窗口不存在".into());
    };
    window.popup_menu(&menu).map_err(|error| error.to_string())
}

fn handle_menu(app: &AppHandle, id: &str) {
    log::info!("菜单事件: {id}");
    match id {
        "toggle" => crate::commands::toggle_pet(app),
        "settings" => crate::commands::show_settings(app),
        "reset" => crate::commands::reset_pet_position(app),
        "quit" => app.exit(0),
        _ => {}
    }
}
