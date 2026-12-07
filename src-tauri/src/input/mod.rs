use crate::state::AppState;
use std::time::Duration;
use tauri::{AppHandle, Emitter, Manager};

mod keymap;
mod x11;

/// 选择输入源：默认 X11 Raw 监听；`CLACK_CLACK_INPUT=mock` 时只保留帧线程。
pub fn spawn(app: AppHandle) {
    if std::env::var("CLACK_CLACK_INPUT").as_deref() == Ok("mock") {
        log::info!("使用假输入源（仅帧线程）");
        return;
    }
    log::info!("使用 X11 Raw 输入源");
    x11::spawn(app);
}

/// 60Hz 帧生产：输入源只更新快照，帧线程负责递增 seq 与发送。
pub fn spawn_ticker(app: AppHandle) {
    std::thread::spawn(move || {
        let mut tick: u64 = 0;
        loop {
            std::thread::sleep(Duration::from_millis(16));
            tick = tick.wrapping_add(1);
            if tick % 60 == 0 {
                crate::commands::refresh_window_geometry(&app);
                crate::commands::update_fullscreen_visibility(&app);
            }
            let frame = {
                let state = app.state::<AppState>();
                state.next_frame()
            };
            if let Err(error) = app.emit_to("main", "pet-input", &frame) {
                log::debug!("pet-input 发送失败: {error}");
            }
            if tick % 120 == 0 {
                log::debug!(
                    "frame seq={} keys={} buttons={} pulses={}",
                    frame.seq,
                    frame.keys.len(),
                    frame.buttons.len(),
                    frame.pulses.len()
                );
            }
            if tick % 6 == 0 {
                if let Err(error) = app.emit_to("settings", "panel-status", &frame) {
                    log::debug!("panel-status 发送失败: {error}");
                }
            }
        }
    });
}
