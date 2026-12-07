use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};

pub const BREEDS: [&str; 8] = [
    "black",
    "siamese",
    "huangzongzi",
    "wangcai",
    "tuxedo",
    "ragdoll",
    "zijun",
    "lihua",
];

pub const LAYOUTS: [&str; 9] = ["us", "gb", "fr", "de", "ja", "ko", "ru", "es", "uk"];

#[derive(Clone, Debug, Serialize, Deserialize, Default)]
#[serde(rename_all = "camelCase")]
pub struct AppRef {
    pub id: String,
    pub name: String,
    #[serde(default)]
    pub dir: Option<String>,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
pub struct Settings {
    pub language: String,
    pub system_language: String,
    pub keyboard_sound: bool,
    pub mouse_sound: bool,
    pub keyboard_tone: String,
    pub mouse_tone: String,
    pub keyboard_volume: u32,
    pub mouse_volume: u32,
    pub keyboard_layout: String,
    pub breed: String,
    pub breed_names: HashMap<String, String>,
    pub handover_animation: bool,
    pub duel_voice: bool,
    pub auto_swap: bool,
    pub auto_swap_minutes: u32,
    pub scale: f64,
    pub mirror_mode: bool,
    pub show_key_labels: bool,
    pub show_key_bubbles: bool,
    pub privacy_mode: bool,
    pub paused: bool,
    pub click_through: bool,
    pub stream_background: String,
    pub always_on_top: bool,
    pub show_on_all_spaces: bool,
    pub reduced_motion: bool,
    pub hide_in_fullscreen: bool,
    pub fullscreen_targets: Vec<AppRef>,
    pub hidden: bool,
    #[serde(flatten)]
    pub extra: HashMap<String, Value>,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            language: "auto".into(),
            system_language: detect_system_language(),
            keyboard_sound: false,
            mouse_sound: false,
            keyboard_tone: "mx-blue".into(),
            mouse_tone: "crisp".into(),
            keyboard_volume: 100,
            mouse_volume: 100,
            keyboard_layout: "auto".into(),
            breed: "black".into(),
            breed_names: HashMap::new(),
            handover_animation: true,
            duel_voice: true,
            auto_swap: false,
            auto_swap_minutes: 30,
            scale: 1.0,
            mirror_mode: false,
            show_key_labels: true,
            show_key_bubbles: true,
            privacy_mode: false,
            paused: false,
            click_through: false,
            stream_background: "transparent".into(),
            always_on_top: true,
            show_on_all_spaces: true,
            reduced_motion: false,
            hide_in_fullscreen: true,
            fullscreen_targets: Vec::new(),
            hidden: false,
            extra: HashMap::new(),
        }
    }
}

impl Settings {
    pub fn apply_patch(&self, patch: &Value) -> Result<Self, String> {
        let mut base = serde_json::to_value(self).map_err(|e| e.to_string())?;
        let object = base
            .as_object_mut()
            .ok_or_else(|| "settings 不是对象".to_string())?;
        if let Some(patch) = patch.as_object() {
            for (key, value) in patch {
                // systemLanguage 由后端探测，不接受前端写入。
                if key == "systemLanguage" {
                    continue;
                }
                object.insert(key.clone(), value.clone());
            }
        }
        let mut updated: Settings = serde_json::from_value(base).map_err(|e| e.to_string())?;
        updated.system_language = detect_system_language();
        Ok(updated)
    }

    pub fn normalize(mut self) -> Self {
        if !BREEDS.contains(&self.breed.as_str()) {
            self.breed = "black".into();
        }
        if !LAYOUTS.contains(&self.keyboard_layout.as_str()) && self.keyboard_layout != "auto" {
            self.keyboard_layout = "auto".into();
        }
        self.scale = self.scale.clamp(0.5, 2.0);
        self.auto_swap_minutes = self.auto_swap_minutes.clamp(1, 1440);
        self.keyboard_volume = self.keyboard_volume.min(100);
        self.mouse_volume = self.mouse_volume.min(100);
        self.system_language = detect_system_language();
        self
    }
}

pub fn detect_system_language() -> String {
    for key in ["LC_ALL", "LC_MESSAGES", "LANGUAGE", "LANG"] {
        let Ok(raw) = std::env::var(key) else {
            continue;
        };
        if raw.is_empty() {
            continue;
        }
        let first = raw.split(':').next().unwrap_or("");
        let lang = first
            .split('.')
            .next()
            .unwrap_or("")
            .split('_')
            .next()
            .unwrap_or("")
            .to_lowercase();
        if LAYOUTS.contains(&lang.as_str()) || lang == "zh" {
            return lang;
        }
    }
    "en".into()
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Cursor {
    pub x: f64,
    pub y: f64,
}

impl Default for Cursor {
    fn default() -> Self {
        Self { x: 230.0, y: 172.0 }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Pulse {
    pub id: u64,
    pub code: String,
    pub at_ms: u64,
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Permissions {
    pub supported: bool,
    pub listener_running: bool,
    pub input_monitoring: bool,
    pub accessibility: bool,
}

impl Default for Permissions {
    fn default() -> Self {
        Self {
            supported: true,
            listener_running: true,
            input_monitoring: true,
            accessibility: false,
        }
    }
}

#[derive(Clone, Debug, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct InputFrame {
    pub seq: u64,
    pub input_layout: String,
    pub privacy: bool,
    pub system_privacy: bool,
    pub paused: bool,
    pub typing_active: bool,
    pub caps_lock: bool,
    pub permissions: Permissions,
    pub keys: Vec<String>,
    pub buttons: Vec<String>,
    pub pulses: Vec<Pulse>,
    pub cursor: Cursor,
    pub mouse_delta: Option<Cursor>,
}

pub struct InputSnapshot {
    pub keys: Vec<String>,
    pub buttons: Vec<String>,
    pub pulses: Vec<Pulse>,
    pub cursor: Cursor,
    pub mouse_delta: Option<Cursor>,
    pub caps_lock: bool,
    pub input_layout: String,
    pub privacy: bool,
    pub system_privacy: bool,
    pub paused: bool,
    pub typing_active: bool,
    pub permissions: Permissions,
}

impl Default for InputSnapshot {
    fn default() -> Self {
        Self {
            keys: Vec::new(),
            buttons: Vec::new(),
            pulses: Vec::new(),
            cursor: Cursor::default(),
            mouse_delta: None,
            caps_lock: false,
            input_layout: "us".into(),
            privacy: false,
            system_privacy: false,
            paused: false,
            typing_active: false,
            permissions: Permissions::default(),
        }
    }
}

impl InputSnapshot {
    pub fn press_key(&mut self, code: &str, pulse_id: u64) {
        if self.keys.iter().any(|key| key == code) {
            return;
        }
        self.keys.push(code.to_string());
        self.pulses.push(Pulse {
            id: pulse_id,
            code: code.to_string(),
            at_ms: now_epoch_ms(),
        });
    }

    pub fn release_key(&mut self, code: &str) {
        self.keys.retain(|key| key != code);
    }

    pub fn press_button(&mut self, code: &str, pulse_id: u64) {
        if self.buttons.iter().any(|button| button == code) {
            return;
        }
        self.buttons.push(code.to_string());
        self.pulses.push(Pulse {
            id: pulse_id,
            code: code.to_string(),
            at_ms: now_epoch_ms(),
        });
    }

    pub fn release_button(&mut self, code: &str) {
        self.buttons.retain(|button| button != code);
    }

    pub fn wheel(&mut self, code: &str, pulse_id: u64) {
        self.pulses.push(Pulse {
            id: pulse_id,
            code: code.to_string(),
            at_ms: now_epoch_ms(),
        });
    }
}

pub fn now_epoch_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|duration| duration.as_millis() as u64)
        .unwrap_or(0)
}

#[derive(Clone, Copy, Debug)]
pub struct WindowGeometry {
    pub x: f64,
    pub y: f64,
    pub scale: f64,
    pub valid: bool,
}

impl Default for WindowGeometry {
    fn default() -> Self {
        Self {
            x: 0.0,
            y: 0.0,
            scale: 1.0,
            valid: false,
        }
    }
}

pub struct AppState {
    pub settings: Mutex<Settings>,
    pub snapshot: Mutex<InputSnapshot>,
    pub hit_regions: Mutex<Vec<crate::contract::HitRegion>>,
    pub window_geometry: Mutex<WindowGeometry>,
    pub seq: AtomicU64,
    pub pulse_id: AtomicU64,
    pub update_cancel: AtomicBool,
    pub auto_hidden: AtomicBool,
    pub settings_path: PathBuf,
}

impl AppState {
    pub fn load() -> Self {
        Self::load_from(settings_path())
    }

    fn load_from(settings_path: PathBuf) -> Self {
        let settings = match fs::read_to_string(&settings_path) {
            Ok(text) => serde_json::from_str::<Settings>(&text)
                .map(Settings::normalize)
                .unwrap_or_else(|error| {
                    log::warn!("设置文件解析失败，使用默认值: {error}");
                    Settings::default().normalize()
                }),
            Err(_) => Settings::default().normalize(),
        };
        log::info!("设置文件: {}", settings_path.display());
        Self {
            settings: Mutex::new(settings),
            snapshot: Mutex::new(InputSnapshot::default()),
            hit_regions: Mutex::new(Vec::new()),
            window_geometry: Mutex::new(WindowGeometry::default()),
            seq: AtomicU64::new(1),
            pulse_id: AtomicU64::new(0),
            update_cancel: AtomicBool::new(false),
            auto_hidden: AtomicBool::new(false),
            settings_path,
        }
    }

    pub fn save_settings(&self, settings: &Settings) -> Result<(), String> {
        let text = serde_json::to_string_pretty(settings).map_err(|e| e.to_string())?;
        if let Some(parent) = self.settings_path.parent() {
            fs::create_dir_all(parent).map_err(|e| e.to_string())?;
        }
        let tmp = self.settings_path.with_extension("json.tmp");
        fs::write(&tmp, text).map_err(|e| e.to_string())?;
        fs::rename(&tmp, &self.settings_path).map_err(|e| e.to_string())
    }

    pub fn next_pulse_id(&self) -> u64 {
        self.pulse_id.fetch_add(1, Ordering::Relaxed) + 1
    }

    pub fn current_frame(&self) -> InputFrame {
        let snapshot = self.snapshot.lock().expect("input snapshot poisoned");
        let paused = self
            .settings
            .lock()
            .map(|settings| settings.paused)
            .unwrap_or(false);
        InputFrame {
            seq: self.seq.load(Ordering::Relaxed),
            input_layout: snapshot.input_layout.clone(),
            privacy: snapshot.privacy,
            system_privacy: snapshot.system_privacy,
            paused: snapshot.paused || paused,
            typing_active: snapshot.typing_active,
            caps_lock: snapshot.caps_lock,
            permissions: snapshot.permissions.clone(),
            keys: snapshot.keys.clone(),
            buttons: snapshot.buttons.clone(),
            pulses: snapshot.pulses.clone(),
            cursor: snapshot.cursor.clone(),
            mouse_delta: snapshot.mouse_delta.clone(),
        }
    }

    pub fn next_frame(&self) -> InputFrame {
        let paused = self
            .settings
            .lock()
            .map(|settings| settings.paused)
            .unwrap_or(false);
        let mut snapshot = self.snapshot.lock().expect("input snapshot poisoned");
        let pulses = std::mem::take(&mut snapshot.pulses);
        InputFrame {
            seq: self.seq.fetch_add(1, Ordering::Relaxed) + 1,
            input_layout: snapshot.input_layout.clone(),
            privacy: snapshot.privacy,
            system_privacy: snapshot.system_privacy,
            paused: snapshot.paused || paused,
            typing_active: snapshot.typing_active,
            caps_lock: snapshot.caps_lock,
            permissions: snapshot.permissions.clone(),
            keys: snapshot.keys.clone(),
            buttons: snapshot.buttons.clone(),
            pulses,
            cursor: snapshot.cursor.clone(),
            mouse_delta: snapshot.mouse_delta.clone(),
        }
    }
}

fn settings_path() -> PathBuf {
    dirs::config_dir()
        .unwrap_or_else(|| PathBuf::from("."))
        .join("clack-clack")
        .join("settings.json")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn patch_updates_known_fields_and_keeps_unknown() {
        let settings = Settings::default();
        let patch = serde_json::json!({
            "breed": "tuxedo",
            "keyboardSound": true,
            "scale": 1.25,
            "futureField": { "a": 1 }
        });
        let updated = settings.apply_patch(&patch).expect("patch");
        assert_eq!(updated.breed, "tuxedo");
        assert!(updated.keyboard_sound);
        assert!((updated.scale - 1.25).abs() < f64::EPSILON);
        assert_eq!(
            updated.extra.get("futureField"),
            Some(&serde_json::json!({"a": 1}))
        );
    }

    #[test]
    fn patch_rejects_system_language_write() {
        let settings = Settings::default();
        let before = settings.system_language.clone();
        let updated = settings
            .apply_patch(&serde_json::json!({"systemLanguage": "xx"}))
            .expect("patch");
        assert_eq!(updated.system_language, before);
    }

    #[test]
    fn settings_roundtrip_preserves_fields() {
        let mut settings = Settings {
            breed: "ragdoll".into(),
            ..Settings::default()
        };
        settings.breed_names.insert("ragdoll".into(), "球球".into());
        settings.fullscreen_targets.push(AppRef {
            id: "steam".into(),
            name: "Steam".into(),
            dir: None,
        });
        let text = serde_json::to_string(&settings).expect("serialize");
        let back: Settings = serde_json::from_str(&text).expect("deserialize");
        assert_eq!(back.breed, "ragdoll");
        assert_eq!(back.breed_names.get("ragdoll").map(String::as_str), Some("球球"));
        assert_eq!(back.fullscreen_targets.len(), 1);
        assert_eq!(back.fullscreen_targets[0].id, "steam");
    }

    #[test]
    fn frame_serializes_frontend_contract_fields() {
        let directory = tempfile::tempdir().expect("tempdir");
        let state = AppState::load_from(directory.path().join("settings.json"));
        let frame = state.current_frame();
        let value = serde_json::to_value(&frame).expect("frame");
        for key in [
            "seq",
            "inputLayout",
            "privacy",
            "systemPrivacy",
            "paused",
            "typingActive",
            "capsLock",
            "permissions",
            "keys",
            "buttons",
            "pulses",
            "cursor",
            "mouseDelta",
        ] {
            assert!(value.get(key).is_some(), "缺少字段 {key}");
        }
        let permissions = value.get("permissions").expect("permissions");
        for key in [
            "supported",
            "listenerRunning",
            "inputMonitoring",
            "accessibility",
        ] {
            assert!(permissions.get(key).is_some(), "缺少 permissions.{key}");
        }
        assert_eq!(value.get("mouseDelta"), Some(&serde_json::Value::Null));
    }

    #[test]
    fn settings_persist_and_reload() {
        let directory = tempfile::tempdir().expect("tempdir");
        let path = directory.path().join("settings.json");
        let state = AppState::load_from(path.clone());
        let mut updated = state.settings.lock().expect("settings").clone();
        updated.breed = "lihua".into();
        updated.keyboard_volume = 42;
        state.save_settings(&updated).expect("save");
        let reloaded = AppState::load_from(path);
        let settings = reloaded.settings.lock().expect("settings");
        assert_eq!(settings.breed, "lihua");
        assert_eq!(settings.keyboard_volume, 42);
    }
}
