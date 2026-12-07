use tauri::Manager;

mod commands;
mod contract;
mod input;
mod state;
mod tray;
mod updater;
mod window;
mod x11_windows;

pub fn run() {
    let _ = env_logger::Builder::from_env(
        env_logger::Env::default().default_filter_or("info"),
    )
    .try_init();

    let state = state::AppState::load();

    tauri::Builder::default()
        .plugin(tauri_plugin_single_instance::init(|app, _argv, _cwd| {
            if let Err(error) = commands::apply_pet_hidden(app, false) {
                log::warn!("单实例唤醒显示失败: {error}");
            }
            if let Some(window) = app.get_webview_window("main") {
                let _ = window.show();
                let _ = window.set_focus();
            }
        }))
        .plugin(tauri_plugin_autostart::init(
            tauri_plugin_autostart::MacosLauncher::LaunchAgent,
            None,
        ))
        .manage(state)
        .invoke_handler(tauri::generate_handler![
            commands::get_state,
            commands::get_settings_state,
            commands::update_settings,
            commands::set_hit_regions,
            commands::request_permission,
            commands::open_privacy_settings,
            commands::begin_drag,
            commands::check_update,
            commands::download_update,
            commands::cancel_update,
            commands::reveal_download,
            commands::open_link,
            commands::autostart_enabled,
            commands::diag_note,
            commands::show_pet_menu,
            commands::present_win7_frame,
            commands::pet_hidden,
            commands::set_pet_hidden,
            commands::pick_fullscreen_app,
            commands::list_running_apps,
            commands::set_autostart,
            commands::reset_position,
            commands::reset_window_bounds,
            commands::quit_app,
        ])
        .setup(|app| {
            let state = app.state::<state::AppState>();
            let settings = state
                .settings
                .lock()
                .map(|settings| settings.clone())
                .unwrap_or_default();
            commands::apply_window_settings(app.handle(), &settings);
            if let Some(window) = app.get_webview_window("main") {
                if let Err(error) = commands::position_bottom_right(&window) {
                    log::warn!("初始定位失败: {error}");
                }
            }
            commands::refresh_window_geometry(app.handle());
            tray::setup(app.handle())?;
            input::spawn(app.handle().clone());
            input::spawn_ticker(app.handle().clone());
            Ok(())
        })
        .on_window_event(|window, event| {
            let app = window.app_handle();
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                api.prevent_close();
                if window.label() == "settings" {
                    let _ = window.hide();
                } else if window.label() == "main" {
                    if let Err(error) = commands::apply_pet_hidden(app, true) {
                        log::warn!("关闭主窗口时隐藏失败: {error}");
                    }
                }
                return;
            }
            if window.label() != "main" {
                return;
            }
            match event {
                tauri::WindowEvent::Moved(position) => {
                    commands::update_window_geometry(
                        app,
                        Some((position.x as f64, position.y as f64)),
                        None,
                    );
                }
                tauri::WindowEvent::ScaleFactorChanged { scale_factor, .. } => {
                    commands::update_window_geometry(app, None, Some(*scale_factor));
                }
                _ => {}
            }
        })
        .run(tauri::generate_context!())
        .expect("Clack Clack 启动失败");
}
