use std::collections::HashMap;
use std::sync::LazyLock;

/// X11 keycode 到 Linux evdev keycode 的固定偏移（X 服务默认约定）。
const X11_KEYCODE_OFFSET: u16 = 8;

static KEYS: LazyLock<HashMap<u16, &'static str>> = LazyLock::new(build_map);

pub fn dom_code(x11_keycode: u8) -> Option<&'static str> {
    if (x11_keycode as u16) < X11_KEYCODE_OFFSET {
        return None;
    }
    KEYS.get(&(x11_keycode as u16 - X11_KEYCODE_OFFSET))
        .copied()
}

fn build_map() -> HashMap<u16, &'static str> {
    let mut keys = HashMap::new();
    let mut add = |code: u16, name: &'static str| {
        keys.insert(code, name);
    };

    // 字母
    add(30, "KeyA");
    add(48, "KeyB");
    add(46, "KeyC");
    add(32, "KeyD");
    add(18, "KeyE");
    add(33, "KeyF");
    add(34, "KeyG");
    add(35, "KeyH");
    add(23, "KeyI");
    add(36, "KeyJ");
    add(37, "KeyK");
    add(38, "KeyL");
    add(50, "KeyM");
    add(49, "KeyN");
    add(24, "KeyO");
    add(25, "KeyP");
    add(16, "KeyQ");
    add(19, "KeyR");
    add(31, "KeyS");
    add(20, "KeyT");
    add(22, "KeyU");
    add(47, "KeyV");
    add(17, "KeyW");
    add(45, "KeyX");
    add(21, "KeyY");
    add(44, "KeyZ");

    // 数字行
    add(2, "Digit1");
    add(3, "Digit2");
    add(4, "Digit3");
    add(5, "Digit4");
    add(6, "Digit5");
    add(7, "Digit6");
    add(8, "Digit7");
    add(9, "Digit8");
    add(10, "Digit9");
    add(11, "Digit0");

    // 功能键
    add(59, "F1");
    add(60, "F2");
    add(61, "F3");
    add(62, "F4");
    add(63, "F5");
    add(64, "F6");
    add(65, "F7");
    add(66, "F8");
    add(67, "F9");
    add(68, "F10");
    add(87, "F11");
    add(88, "F12");

    // 修饰键与编辑键
    add(1, "Escape");
    add(14, "Backspace");
    add(15, "Tab");
    add(28, "Enter");
    add(29, "ControlLeft");
    add(97, "ControlRight");
    add(42, "ShiftLeft");
    add(54, "ShiftRight");
    add(56, "AltLeft");
    add(100, "AltRight");
    add(125, "MetaLeft");
    add(126, "MetaRight");
    add(58, "CapsLock");
    add(69, "NumLock");
    add(70, "ScrollLock");
    add(119, "Pause");
    add(99, "PrintScreen");
    add(127, "ContextMenu");
    add(57, "Space");

    // 标点与符号
    add(12, "Minus");
    add(13, "Equal");
    add(26, "BracketLeft");
    add(27, "BracketRight");
    add(43, "Backslash");
    add(39, "Semicolon");
    add(40, "Quote");
    add(41, "Backquote");
    add(51, "Comma");
    add(52, "Period");
    add(53, "Slash");
    add(86, "IntlBackslash");
    add(89, "IntlRo");
    add(124, "IntlYen");

    // 日文/韩文输入键
    add(85, "Backquote"); // ZenkakuHankaku（半/全）
    add(90, "KanaMode"); // Katakana
    add(91, "KanaMode"); // Hiragana
    add(92, "Convert"); // Henkan（変換）
    add(93, "KanaMode"); // KatakanaHiragana
    add(94, "NonConvert"); // Muhenkan（無変換）
    add(122, "Lang1"); // Hangeul（한/영）
    add(123, "Lang2"); // Hanja（한자）

    // 方向与导航
    add(102, "Home");
    add(103, "ArrowUp");
    add(104, "PageUp");
    add(105, "ArrowLeft");
    add(106, "ArrowRight");
    add(107, "End");
    add(108, "ArrowDown");
    add(109, "PageDown");
    add(110, "Insert");
    add(111, "Delete");

    // 小键盘
    add(98, "NumpadDivide");
    add(55, "NumpadMultiply");
    add(74, "NumpadSubtract");
    add(78, "NumpadAdd");
    add(96, "NumpadEnter");
    add(82, "Numpad0");
    add(79, "Numpad1");
    add(80, "Numpad2");
    add(81, "Numpad3");
    add(75, "Numpad4");
    add(76, "Numpad5");
    add(77, "Numpad6");
    add(71, "Numpad7");
    add(72, "Numpad8");
    add(73, "Numpad9");
    add(83, "NumpadDecimal");

    // 多媒体与浏览器键
    add(113, "AudioVolumeMute");
    add(114, "AudioVolumeDown");
    add(115, "AudioVolumeUp");
    add(163, "MediaTrackNext");
    add(164, "MediaPlayPause");
    add(165, "MediaTrackPrevious");
    add(166, "MediaStop");
    add(172, "BrowserHome");
    add(158, "BrowserBack");
    add(159, "BrowserForward");
    add(173, "BrowserRefresh");
    add(174, "BrowserStop");
    add(217, "BrowserSearch");
    add(156, "BrowserFavorites");
    add(140, "LaunchCalculator");
    add(142, "Sleep");
    add(143, "WakeUp");
    add(116, "Power");
    add(224, "BrightnessDown");
    add(225, "BrightnessUp");

    keys
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn maps_standard_keys() {
        assert_eq!(dom_code(38), Some("KeyA"));
        assert_eq!(dom_code(10), Some("Digit1"));
        assert_eq!(dom_code(104), Some("NumpadEnter"));
        assert_eq!(dom_code(37), Some("ControlLeft"));
        assert_eq!(dom_code(50), Some("ShiftLeft"));
    }

    #[test]
    fn maps_japanese_and_korean_keys() {
        assert_eq!(dom_code(85 + 8), Some("Backquote"));
        assert_eq!(dom_code(90 + 8), Some("KanaMode"));
        assert_eq!(dom_code(91 + 8), Some("KanaMode"));
        assert_eq!(dom_code(92 + 8), Some("Convert"));
        assert_eq!(dom_code(93 + 8), Some("KanaMode"));
        assert_eq!(dom_code(94 + 8), Some("NonConvert"));
        assert_eq!(dom_code(122 + 8), Some("Lang1"));
        assert_eq!(dom_code(123 + 8), Some("Lang2"));
    }

    #[test]
    fn unknown_key_returns_none() {
        assert_eq!(dom_code(255), None);
        assert_eq!(dom_code(3), None);
    }
}
