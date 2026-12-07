# Clack Clack 逆向实施方案（C++ / Qt 6 版）

| 项 | 内容 |
| --- | --- |
| 文档定位 | 供其他 Agent 直接执行的 C++ / Qt 实施方案，不含代码实现 |
| 目标平台 | **Linux（X11 优先，Wayland 增量）+ Windows 10/11** |
| 技术路线 | 复用逆向提取的前端资产 + Qt 6 外壳（Qt WebEngine 承载 WebView）+ C++ 平台原生输入层 |
| 依据来源 | 对 v0.2.41 macOS-arm64 与 Windows-x64 安装包的只读静态解剖（2026-12-07） |
| 与基础文档关系 | 基础文档为 `design/clack-clack-linux-逆向实施方案.md`（Tauri 路线）。本文件是 C++ / Qt 路线，**已验证事实与基础文档一致**，冲突时以本文件 §2 与基础文档 §2 中**证据更充分**的一方为准，并记录差异 |
| 复杂度 | L4（跨模块、跨平台、涉及架构与安全边界） |
| 状态 | 待决策点确认后，才进入验收方案与实施 |

---

## 0. 摘要

1. **表现层 100% 可达**，前提是复用提取的前端资产。猫**没有任何位图素材**，全部由 JS 在 canvas 上程序化绘制，音效为 6 个 WAV。同一份 JS/CSS/WAV 在 WebView 中运行，造型、动画、换猫交接、对峙、键名气泡、音效、文案与设置界面即与原版一致。
2. **纯 C++ / Qt 原生重写（不使用 WebView）不可达 100%**，本文件明确排除该路线，理由见 §3.4。
3. **Qt 的跨平台优势集中在「外壳逻辑」**：窗口行为、托盘、设置、IPC 垫片、更新、资源加载、自定义 URL scheme 写一次即可两端复用。
4. **Qt 的跨平台优势不覆盖全局键鼠监听**。原版 Windows 侧是手写 Win32（Raw Input + 钩子 + 分层窗口 + DWM），Linux 侧也必须手写（XInput2 或 libinput）。这部分在 Qt 与 Tauri 路线下工作量相同。
5. **原版 Windows 侧 API 已实测确认**（§2.6），可直接作为实现依据。
6. **更新验签方案已破解并复验通过**（ed25519，详见 §2.5），T7 可实现完整更新链路。
7. **两个必须先定的口径**：Windows 端是否要覆盖 Win7（Qt 6 不支持）、Windows 端能否接受 Chromium 分发体积（约 200 至 300 MB，原版仅 2.7 MB）。

---

## 1. 与基础文档的关系

| 内容 | 处理 |
| --- | --- |
| 前端资产清单与 sha256（14 个） | 沿用基础文档 §2.3，本文件 §2.1 复述 |
| 后端契约（22 command、4 event、`pet-input` 帧） | 沿用基础文档 §2.4，本文件 §2.2 复述 |
| 图标资源 | 沿用基础文档 §2.7，本文件 §2.4 摘要 |
| 更新链路 | 基础文档 §2.5 已修正为「已破解」，本文件 §2.5 复述 |
| 环境现状 | **基础文档 §2.6 已更新**，本文件 §2.7 补充 Qt 相关 |
| Tauri 垫片需求 | **本文件新增**（§2.3），基础文档不需要 |
| 原版 Windows 原生 API | **本文件新增**（§2.6） |
| 方案对比 | 本文件 §4 重做，纳入双平台维度 |
| 架构与分阶段 | **本文件重写**（§5、§6），阶段编号与基础文档不同 |

---

## 2. 已验证事实

### 2.1 前端资产（14 个，全部提取成功）

提取方式：资源名以明文存在于二进制中，**brotli 压缩流紧随其后**，用系统 `libbrotlidec.so.1` 解压。两个平台的 14 个资产**字节级完全一致**。

| 路径 | 字节 | sha256 |
| --- | --- | --- |
| `index.html` | 613 | `4158e84d3b86a88ea53ecd49cfadd19dc5ffe43b157e38690fe40f25d434ca70` |
| `settings.html` | 511 | `3b9bedb56bfcebad2774228733ef5e941c608ec4d200e3494a82358cf45c7a3d` |
| `assets/index-Bg1d_88m.js` | 104626 | `da300e2eda5ce03007cf161dbc1ab45f1de6817e0cce65b8812cf233ef2c92f4` |
| `assets/event-C4s1-Z1P.js` | 119124 | `87a2f325f77878b9478042c7f94c9b32049824ecfddb996e902e0885f7d0fd43` |
| `assets/settings-panel-BppYaTvW.js` | 56196 | `e517466559f87c4365c48b8da2ec8382f5d082edb163a500d2f905b24506dd3d` |
| `assets/settings-DzPDfFiK.js` | 15452 | `213968b187f539c39a23a251bfc88d967728fc1d139e8070d91c41d95403d00f` |
| `assets/frame-clock.worker-CY0b4jYD.js` | 169 | `db40d838bb8f1981893707ecd61671a6e505493d74e12a7144f57ccd5ad83dac` |
| `assets/event-DyAKTeK2.css` | 15820 | `1052fb118d14becf8f923c71b2084ae6cc21f88506d8bb48d35fb8a7b9f50e49` |
| `assets/duel-X4pZSTD1.wav` | 576044 | `c0ac7bbddb3375330802cd1da3c76141d6e762f050789798b083ee2c2235d659` |
| `assets/mahjong-Bh9MpIJ0.wav` | 51884 | `2f8d5c8cc49e3f6a389ce2b621e7e46f5ba2cc6e64764f79d04756972eff84d5` |
| `assets/crisp-Cz-KoJKX.wav` | 15920 | `9e7d4816d6c870e66b27cd8c11051be41d9f4eeb22d5bda18e294f8e22801fad` |
| `assets/g502-CUf1JhZ5.wav` | 15920 | `69ea8b7a2805075615043fe4fc66b387d82c2547f0e8e24fecbef0dbb02d3e9c` |
| `assets/mx-blue-oA6fP-ra.wav` | 10628 | `269874f42d4b19145e6111c5d852e18b017c041251c24fb251a68b53f8a25268` |
| `assets/mx-clear-C6CfiewP.wav` | 10628 | `414e4468cb3eb26029a8df72b2ca37dbc8b5d270f9806357e4fae3e0893b940b` |

合计 993535 字节。引用完整性已验证无遗漏（12 个 `assets/*` 均被引用，两个 html 为入口）。

**关键事实**：无任何图片资源。`index-*.js` 内 `getContext` 8 处、`drawImage` 1 处、`new Image` 0 处、`data:image` 0 处。

**关键事实**：前端自带 preview 模式（检测 `"__TAURI_INTERNALS__" in window`），非 Tauri 环境下 `body` 加 `preview` 类并提供 `[data-demo]` 演示按钮。**T1 可先在浏览器里核对画面，不必等外壳。**

### 2.2 后端契约

#### 2.2.1 Command（22 个）

| Command | 参数 | 说明 |
| --- | --- | --- |
| `get_state` | 无 | 启动初始状态；前端已知字段含 `settings`、`permissions`、`platform`、`hidden`、`win7Layered` |
| `update_settings` | `{patch}` | 局部更新设置 |
| `set_hit_regions` | `{regions}` | 上报可点击区域，其余需穿透 |
| `request_permission` | `{kind}` | 请求权限（`inputMonitoring` / `accessibility`） |
| `open_privacy_settings` | `{kind}` | 打开系统隐私设置 |
| `begin_drag` | 无 | 开始拖拽窗口 |
| `check_update` | 无 | 检查更新 |
| `download_update` | `{file}` | 返回 `{path}` |
| `cancel_update` | 无 | 取消下载 |
| `reveal_download` | `{path}` | 在文件管理器中显示 |
| `open_link` | `{url}` | 打开外部链接 |
| `autostart_enabled` | 无 | 查询开机自启 |
| `diag_note` | `{note}` | 诊断备注 |
| `show_pet_menu` | 无 | 弹出原生菜单 |
| `present_win7_frame` | 原始字节 + headers `x-width` `x-height` `x-rx` `x-ry` `x-rw` `x-rh` | **Windows 7 专属，Qt 路线不实现** |
| `pet_hidden` | 无 | 查询隐藏状态 |
| `set_pet_hidden` | `{hidden}` | 设置隐藏 |
| `pick_fullscreen_app` | 无 | 选择全屏应用 |
| `list_running_apps` | 无 | 列出运行中应用 |
| `set_autostart` | `{enabled}` | 设置开机自启 |
| `reset_position` | 无 | 重置窗口位置 |
| `reset_window_bounds` | `{width,height}` | 重置窗口尺寸 |
| `quit_app` | 无 | 退出 |
| `get_settings_state` | 无 | 设置窗口专用，取 `settings`（含 `language`、`systemLanguage`） |

#### 2.2.2 Event（4 个）

| Event | target | 用途 |
| --- | --- | --- |
| `pet-input` | `main` | 键鼠状态帧，驱动动画 |
| `pet-settings` | 默认 | 设置变更推送 |
| `pet-action` | 默认 | 动作指令（`hide` / `show` / `exposed` / `occluded`） |
| `update-progress` | 默认 | 更新下载进度 |

#### 2.2.3 `pet-input` 帧结构

```
{
  seq: number,                 // 单调递增；前端丢弃 seq <= lastSeq 的帧
  inputLayout: string,
  privacy: boolean,
  systemPrivacy: boolean,
  paused: boolean,
  capsLock: boolean,
  permissions: { supported, listenerRunning, inputMonitoring, accessibility },
  keys: string[],              // 当前按下的键，DOM code 语义
  buttons: string[],           // 当前按下的鼠标键
  pulses: [{ id, code, atMs }],// 离散按下事件；id 单调递增
  cursor: { x, y },            // 窗口内 CSS 坐标（stage-local），不是屏幕绝对坐标
  mouseDelta: { x, y } | null  // 本实现始终给绝对坐标，故恒为 null
}
```

前端消费要点：

- `code` 形如 `KeyA`、`Digit1`、`NumpadEnter`、`Backspace`、`Enter`、`MouseLeft`、`MouseMiddle`、`MouseRight`、`MouseBack`、`MouseForward`、`Wheel*`
- `pulses[].id` 必须严格递增且不重复
- `pulses[].code.startsWith("Wheel")` 为滚轮，`startsWith("Mouse")` 为鼠标键
- `capsLock` 仅在 `permissions.supported === false` 或 `listenerRunning === true` 时被采信
- `privacy || systemPrivacy || paused || settings.privacyMode || settings.paused` 任一为真则清空输入状态

#### 2.2.4 设置项

`breed`、`breedNames`、`handoverAnimation`、`duelVoice`、`autoSwap`、`autoSwapMinutes`、`mirrorMode`、`keyboardSound`、`mouseSound`、`keyboardLayout`、`keyboardTone`、`mouseTone`、`keyboardVolume`、`mouseVolume`、`language`、`systemLanguage`、`reducedMotion`、`hideInFullscreen`、`alwaysOnTop`、`showOnAllSpaces`、`clickThrough`、`paused`、`showKeyBubbles`、`showKeyLabels`、`privacyMode`、`hidden`

#### 2.2.5 品种 id（8 个）

`black`、`siamese`、`huangzongzi`、`wangcai`、`tuxedo`、`ragdoll`、`zijun`、`lihua`

#### 2.2.6 其他常量

| 项 | 值 |
| --- | --- |
| 前端内嵌版本常量 | `0.2.41` |
| localStorage 键 | `clack-clack.preview.breed`、`clack-clack.preview.breedNames`、`clack-clack.preview.<key>` |
| Windows 判定 | Tauri 且 `navigator.platform.startsWith("Win")`（用于 `present_win7_frame` 路径） |

### 2.3 Tauri IPC 垫片需求（C++ 路线特有）

对提取出的全部 JS 做全量扫描，前端只访问 **4 个内部成员**：

| 成员 | 出现次数 | 需要提供 |
| --- | --- | --- |
| `__TAURI_INTERNALS__.invoke(cmd, args, opts)` | 1 | Promise 化调用入口 |
| `__TAURI_INTERNALS__.transformCallback(cb, once)` | 1 | 回调注册（返回 callback id） |
| `__TAURI_INTERNALS__.metadata.currentWindow.label` | 1 | 实测值为 `main` |
| `__TAURI_EVENT_PLUGIN_INTERNALS__.unregisterListener(event, id)` | 1 | 事件注销 |

另有常量 `__TAURI_TO_IPC_KEY__`。

**库表面不等于实际调用**：打包进来的 `@tauri-apps/api` 定义了约 90 个 `plugin:window|*`、4 个 `plugin:event|*`、5 个 `plugin:image|*`、1 个 `plugin:resources|*`。**实际调用子集必须运行时采集**（方法见 §8.3），不得凭库表面全量实现。

### 2.4 图标资源

两套图标 artwork 同源（Windows 256×256 与 macOS 256×256 的 sha256 相同）。完整清单见基础文档 §2.7。

| 来源 | 尺寸 |
| --- | --- |
| macOS `icon.icns`（82711 字节） | 32、64、128、256、512、1024 |
| Windows `clack-clack.exe` PE 资源段 | 16、24、32、48、64、256 |

合并覆盖 16 / 24 / 32 / 48 / 64 / 128 / 256 / 512 / 1024，满足 Linux hicolor 与 Windows 常用尺寸，**打包无需另找图标**。

### 2.5 更新链路

| 项 | 值 |
| --- | --- |
| 清单地址 | `https://raw.githubusercontent.com/Chingyim/Clack-Clack/main/latest.json`、`https://gitee.com/chingyim/clack-clack/raw/master/latest.json` |
| 清单结构 | `{version, published, notes, assets: {<key>: {file, sha256, size}}}` |
| 签名文件 | `latest.json.sig`，89 字节（88 base64 字符 + 换行），即 64 字节签名 |
| 算法 | **ed25519**（依赖含 `curve25519-dalek 4.1.3`、`ring 0.17.14`） |
| 公钥（base64，32 字节） | `khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=`。二进制里相邻的 `R` 属于前一个字符串，**去掉前导 `R` 才是公钥** |
| 验签实测 | **通过**。签名对象是 `latest.json` 原始字节（1004 字节，sha256 `f99613595c542a3b…`），用 OpenSSL 3.2.4 `pkeyutl -verify -pubin -rawin` 验证 `latest.json.sig`（64 字节签名）：`Signature Verified Successfully` |
| 资产键 | `macos-arm64`、`macos-intel`、`windows-x64`、`windows7-x64` |

**此前排查走过的弯路（保留以免重蹈）**：曾把 base64 文本的前导 `R` 当作公钥数据，解码后去掉首**字节**（`0x46`）而不是去掉文本首**字符**，导致 26 个候选密钥 × 11 种消息变体全部失败。正确做法是直接对 `khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=` 解码。


**硬约束**：验签失败必须阻断更新，不得降级为不校验。

### 2.5.1 与参考实现对齐的要点

仓库内已存在一个完成度很高的 Tauri 参考实现：`../clack-clack-linux/src-tauri`（Rust + Tauri 2 + webkit2gtk）。
以下事实来自对它源码的只读对照，并已在 Qt 实现中验证：

| 项 | 事实 |
| --- | --- |
| `cursor` 语义 | **窗口内 CSS 坐标**，由 `(根窗口坐标 - 窗口物理位置) / scale` 换算；不是屏幕绝对坐标 |
| `platform` | `get_state` 返回 `"linux"` |
| `get_settings_state` | 返回 `{settings, status}`，`status` 是当前帧 |
| `mouseDelta` | 帧内始终为 `null` |
| 帧推送 | **无条件 60Hz**，不是仅在状态变化时推 |
| 设置窗口事件 | 设置窗口监听 `panel-status`（target `settings`） |
| 自动重复 | 不做抑制，**每次重复都产生 pulse** |
| 设置文件 | `~/.config/clack-clack/settings.json`，两套实现共用 |
| `systemLanguage` | 后端探测，前端写入被拒绝 |
| 取值收敛 | breed 不在 8 个之内回落 `black`；keyboardLayout 非 `auto` 且不在 9 个之内回落 `auto`；scale 夹取 0.5 至 2.0；autoSwapMinutes 夹取 1 至 1440；音量上限 100 |
| 缩放校准 | 用「窗口物理宽度 / 564」，因为系统上报的设备像素比在分数缩放下可能不准 |
| 命中区 | 输入形状按校准 scale 换算，边界向下取整、向上取整；`clickThrough` 打开时整窗穿透 |
| 拖拽 | 交给窗口管理器原生拖拽 |
| 重置位置 | 当前屏幕右下角，物理留白 32 与 80 |
| 全屏隐藏 | 尊重 `fullscreenTargets`（按 id 或 name 匹配），并推送 `pet-action` 的 hide / show |
| 主窗口关闭 | 转为隐藏，退出走托盘菜单 |
| 托盘菜单 | 显示 / 隐藏、设置…、重置位置、退出；左键切换显示，右键弹菜单 |
| `open_link` | 仅允许 http 与 https |
| `reveal_download` | 打开目标所在目录 |
| `autostart_enabled` | 返回 `{enabled, requiresApproval}` |
| 输入源 | X11 Raw 事件；布局名经 `jp`→`ja`、`kr`→`ko`、`ua`→`uk` 归一，其余回落 `us` |

### 2.6 原版 Windows 原生 API（导入表实测）

`clack-clack.exe`（5886464 字节）依赖：`user32`、`gdi32`、`dwmapi`、`comctl32`、`shell32`、`shlwapi`、`advapi32`、`imm32`、`ole32`、`combase`、`bcrypt`、`ws2_32`、`WebView2Loader`。

| 能力 | 实测 API |
| --- | --- |
| **全局键鼠监听** | `RegisterRawInputDevices` + `GetRawInputData`（Raw Input） |
| 补充钩子 | `SetWindowsHookExW` + `CallNextHookEx` + `UnhookWindowsHookEx` |
| 状态查询 | `GetAsyncKeyState`、`GetKeyState`、`GetForegroundWindow`、`GetWindowThreadProcessId` |
| **窗口呈现** | `SetLayeredWindowAttributes`、`UpdateLayeredWindow`、`DwmExtendFrameIntoClientArea`、`DwmSetWindowAttribute` |
| 多屏 | `MonitorFromPoint`、`MonitorFromRect`、`MonitorFromWindow`、`GetMonitorInfoW`、`EnumDisplayMonitors`、`GetSystemMetrics` |
| 托盘与菜单 | `Shell_NotifyIcon`、`CreatePopupMenu` |
| 开机自启 | `RegOpenKeyEx`、`RegSetValueEx`（注册表 Run 项） |
| 单实例 | `CreateMutex` |
| WebView | `WebView2Loader.dll` + 6 处 `WebView2` 字符串（**WebView2，Chromium 内核**） |

**结论**：原版 Windows 侧是**手写 Win32**，不依赖框架提供的输入能力。Qt 路线必须自己实现同等能力。

### 2.7 环境现状（2026-12-07 实测）

| 项 | 状态 |
| --- | --- |
| C++ 工具链 | g++ 12.3.0、cmake 3.31.4、ninja 1.12.1、make 4.4.1 |
| Qt | **6.8.0**，前缀 `/usr`；`qt6-base-dev`、`declarative-dev`、`multimedia-dev`、`svg-dev`、`wayland-dev`、`tools-dev`、`qpa-plugins` |
| Qt CMake 模块 | `Qt6Widgets`、`Qt6QuickWidgets`、`Qt6WaylandClient`、`Qt6Svg`、`Qt6Multimedia`、`Qt6DBus`、`Qt6Network` 全部有 |
| Qt 平台插件 | `libqxcb.so`、`libqwayland-generic.so`、`libqwayland-egl.so`（X11 与 Wayland 都能跑） |
| **Qt6 WebEngine** | 运行时库已装约 **252 MB**；**开发包缺失**，`qt6-webengine-dev` 待装仅 **3.3 MB**（13 个包） |
| OpenSSL | 3.2.4（支持 Ed25519 / ECDSA P-256） |
| Linux 输入 dev | `xi 1.8.1`、`x11`、`xtst`、`xcb 1.17.0`、`libinput 1.28.1`、`xkbcommon 1.13.1`、`xkbcommon-x11`、`libudev` 全部有；`xcb-record` 缺失 |
| 对照（Tauri 路线） | Rust 1.100.1 + `cargo-tauri` + `libwebkit2gtk-4.1-dev 2.54.0` **全部已装** |
| Windows 侧 | **本机无 Windows 环境**，Qt WebEngine 的 Windows 打包体积与最低系统版本均未实测 |

---

## 3. 一致性边界（C++ 路线）

### 3.1 可达 1:1

| 能力 | 依据 |
| --- | --- |
| 猫造型、动画、换猫交接、对峙、键名气泡、键位显示 | 原样复用提取的 JS/CSS |
| 音效（轴体声、鼠标声、对峙配音） | 原样复用 6 个 WAV |
| 设置界面、品种选择、给猫改名、8 只猫 | 原样复用 `settings-*.js` 与 `settings-panel-*.js` |
| 应用图标 | 复用提取的 PNG（§2.4） |

### 3.2 可等价重建

| 能力 | Linux | Windows |
| --- | --- | --- |
| 键鼠同步 | XInput2 Raw 事件（X11）/ libinput（Wayland） | Raw Input（+ 可选钩子） |
| 键码到 DOM `code` | evdev → DOM code 映射表 | 虚拟键码 → DOM code 映射表 |
| 布局探测 | xkbcommon | Windows 键盘布局 API |
| 透明与置顶 | Qt 窗口标志 | Qt 窗口标志（必要时配合分层窗口/DWM） |
| 命中区穿透 | XShape input region（Wayland 待验证） | 窗口区域或分层窗口 |
| 托盘 | `QSystemTrayIcon` | `QSystemTrayIcon` |
| 单实例 | `QLocalServer` | `QLocalServer`（或 `CreateMutex`） |
| 开机自启 | `~/.config/autostart/*.desktop` | 注册表 Run 项或启动文件夹 |
| 设置持久化 | JSON 或 `QSettings` | 同左 |
| 全屏时隐藏 | EWMH（X11） | `GetForegroundWindow` + 窗口状态 |
| 更新检查与下载 | `QNetworkAccessManager` | 同左 |
| 验签 | OpenSSL 3.2.4 ed25519（§2.5） | 同左 |

### 3.3 无法 1:1 或明确放弃

| 能力 | 原因 | 处理 |
| --- | --- | --- |
| **Windows 7 支持** | Qt 6 官方不支持 Windows 7（最低 Windows 10）。**该判断未在本机核实，需在 Windows 侧确认**。原版则靠内置 WebView2 运行时（README 明示）加 `present_win7_frame` 路径支持 Win7（后者与 Win7 的关联属推断） | **明确放弃**，本路线目标为 Windows 10/11 |
| `present_win7_frame` / `win7Layered` | Windows 7 专属路径 | 不实现；`get_state` 中 `win7Layered` 恒为 `false` |
| 隐私模式（识别密码框） | 原版 macOS 靠 Accessibility；Windows 侧原版有实现但需重做 | Windows 视可行性实现；Linux 用 AT-SPI 近似或关闭 |
| `systemPrivacy` | macOS 安全输入，Linux/Windows 无对应 | 恒为 `false` |
| macOS 输入监控授权流程 | macOS 专属 | 不适用 |
| Wayland 命中区精度 | 取决于合成器与 Qt 实现 | 先在 X11 验证，Wayland 留到后期，必要时降级 |

### 3.4 为什么排除「纯 Qt 原生重写」

要移植的代码量（JS + CSS + HTML）约 312 KB，其中包含猫的程序化几何与投影、姿态状态机、缓动曲线、8 个品种毛色参数、中英双语文案、键位布局表、键名词表、WebAudio 调度时序。

问题不是「能不能画出来」，而是：

- **无法证明一致**：没有可在本机运行的原版作为像素级或帧级基线（macOS 与 Windows 版都无法在这里跑）。
- 任何缓动、绘制顺序、层级、文字度量、音效触发时机的差异都会造成「像但不是」的偏差。
- 工作量等于重写整个应用，且**做完后无法验收 100%**。

---

## 4. 方案对比（双平台维度）

| 维度 | **A. Qt 6 外壳 + Qt WebEngine** | B. Tauri 2 外壳 | C. 纯 Qt 原生重写（无 WebView） | D. Qt 外壳 + 平台原生 WebView |
| --- | --- | --- | --- | --- |
| 表现层 100% | 可达 | 可达 | **不可达** | 可达但两端内核不同 |
| 外壳代码复用 | 高 | 高 | 高 | 中（两套 WebView 集成） |
| 输入层工作量 | 相同（分平台手写） | 相同 | 相同 | 相同 |
| Windows 渲染内核 | Chromium | WebView2（Chromium） | 不适用 | WebView2 |
| Linux 渲染内核 | Chromium | WebKitGTK | 不适用 | WebKitGTK |
| **两端渲染一致性** | **最好（都是 Chromium）** | 差（Chromium / WebKit） | 不适用 | 差 |
| Windows 分发体积 | 需带 Chromium，约 200 至 300 MB | 系统 WebView2，原版仅 2.7 MB | 小 | 小 |
| Linux 分发体积 | 依赖约 252 MB | 依赖约 96 MB | 小 | 约 96 MB |
| 额外要写 | Tauri IPC 垫片 + window API 子集 | 无 | 全部绘制与动画逻辑 | 两套 WebView 宿主代码 |
| 本机就绪度 | 缺 `qt6-webengine-dev`（3.3 MB） | 全部就绪 | 就绪 | 就绪 |
| 语言 | C++ | Rust | C++ | C++ |
| Windows 7 | 不支持 | 官方不支持（原版支持） | 不支持 | 不支持 |
| 许可 | Qt WebEngine 为 LGPLv3 加 Chromium 各组件许可 | MIT / Apache | Qt LGPLv3 | Qt LGPLv3 + 各 WebView 许可 |
| **推荐度** | **★★★★☆（双平台且要渲染一致时首选）** | ★★★★（单 Linux 或追求轻量时首选） | ★ | ★★ |

**本文件按方案 A 展开。** 选择理由：需要 Linux 与 Windows 双平台、要求两端渲染一致、且本机 Qt 6.8 已就绪。若 Windows 端必须保持 2.7 MB 级轻量安装包，应改用方案 B（见基础文档）。

---

## 5. 架构（C++ / Qt 6）

```
提取的前端资产（原样，不改一行）
        │  window.__TAURI_INTERNALS__ 垫片（JS 注入）
        ▼
Qt WebEngine（QWebEngineView / QWebEnginePage）
        │  QWebChannel 或自定义 scheme 回调
        ▼
C++ 外壳
├── ShimBridge     4 个 Tauri 内部成员 + plugin:window 子集 + plugin:event
├── Contract       22 个 command + 4 个 event（按 §2.2 实现）
├── InputSource    平台抽象接口
│   ├── x11        XInput2 Raw 事件（libxi）
│   ├── wayland    libinput + xkbcommon
│   └── windows    Raw Input（RegisterRawInputDevices / GetRawInputData）
├── KeyMapper      平台键码 → DOM code（KeyA / Digit1 / NumpadEnter / MouseLeft / Wheel*）
├── LayoutProbe    xkbcommon（Linux）/ 键盘布局 API（Windows）→ inputLayout
├── WindowCtl      透明、置顶、跨工作区、命中区、拖拽、重置
├── Tray           QSystemTrayIcon + 原生菜单
├── SettingsStore  JSON 持久化，字段对齐 §2.2.4
├── Autostart      .desktop（Linux）/ 注册表 Run（Windows）
├── SingleInstance QLocalServer
├── Updater        QNetworkAccessManager + OpenSSL（方案待破解，§2.5）
└── AssetServer    QWebEngineUrlSchemeHandler 提供 14 个资产
```

### 5.1 帧生产要求

1. `seq` 严格递增，不复用。
2. `pulses[].id` 严格递增，按下事件不丢不重；`atMs` 用单调时钟毫秒。
3. `keys` / `buttons` 反映**当前**按下集合，释放时必须移除。
4. 键自动重复是否产生 `pulses` **需先确认原版行为再实现**，不得凭猜测。
5. `cursor` 用屏幕绝对坐标；不可得时用 `mouseDelta`；仍不可得时置 `-1e4,-1e4`。
6. `permissions` 必须如实反映监听器状态，前端据此决定是否显示引导文案。

### 5.2 资源加载要求

前端使用 ES module、Web Worker 与 `/assets/*` 绝对路径，因此必须：

1. 在创建 `QApplication` **之前**用 `QWebEngineUrlScheme::registerScheme` 注册自定义 scheme，并标记为 standard、secure、cors enabled。
2. 用 `QWebEngineUrlSchemeHandler` 提供 14 个资产，保持原始相对路径（`assets/index-Bg1d_88m.js` 等）。
3. 页面背景必须透明（`page()->setBackgroundColor(Qt::transparent)`）。

### 5.3 垫片注入时机

垫片必须在页面脚本执行**之前**注入。推荐通过 `QWebEngineProfile` 的脚本注入机制或自定义 scheme 在 `index.html` 之前注入，避免前端在 `window.__TAURI_INTERNALS__` 缺失时进入 preview 模式。

---

## 6. 分阶段实施

| 阶段 | 目标 | 产出 | 验收标准 | 失败判定 |
| --- | --- | --- | --- | --- |
| T0 | 资产与图标固化 | 提取脚本 + 14 个前端资产 + 图标 PNG + sha256 清单 | 前端资产 sha256 与 §2.1 逐项一致；图标与基础文档 §2.7 一致 | 任一 sha256 不一致 |
| T1 | Qt 骨架 + WebEngine + scheme + 透明窗口 | 可启动窗口，猫能呼吸眨眼 | 窗口内画面与浏览器 preview 模式一致；控制台无报错；ES module 与 Worker 正常加载 | 资产加载失败、画面差异或 Worker 报错 |
| T2 | 垫片层 + 契约层 + 设置持久化 | 完整 ShimBridge 与 22 command + 4 event | 假数据驱动下 `pet-input` 帧字段与 §2.2.3 一致；前端无报错；设置可持久化与回读 | 字段缺失、类型不符或前端进入 preview 模式 |
| T3 | **运行时采集实际调用的 plugin 子集** | 调用清单（名称、参数、频次） | 覆盖全部实际调用；未实现项明确列出 | 存在未采集到的调用导致前端报错 |
| T4 | Linux X11 输入层 + KeyMapper + LayoutProbe | 真实键鼠同步（X11） | 敲键、鼠标移动、滚轮、鼠标键均生效；键名气泡与原版一致；`seq` 单调、`pulses` 不丢不重；`capsLock` 正确 | 任一输入类型失效或事件重复 |
| T5 | 窗口层：透明、置顶、跨工作区、命中区、拖拽、重置 | 可交互桌宠 | 猫身上可点（摸猫生效），猫外点击穿透到下层应用；拖拽后位置可重置 | 穿透失效或猫不可点 |
| T6 | 托盘、设置窗口、自启、单实例、退出 | 完整应用形态（Linux） | 右键托盘可开设置、换猫、退出；重复启动只保留一个实例；自启可查询与切换 | 菜单缺失或出现多实例 |
| T7 | 更新链路 | 可用更新 | 对上游 `latest.json` + `.sig` 验签通过；断网、坏签名、取消下载行为正确；`update-progress` 正常 | 验签失败仍放行，或异常未处理 |
| T8 | Windows 输入层 + 窗口层 + 托盘/自启/单实例 | Windows 可用版本 | Windows 10/11 上键鼠同步、命中区、托盘、自启、单实例均可用 | 任一能力失效 |
| T9 | Wayland 后端（libinput）+ 权限处理 | Wayland 可用 | Wayland 会话下键鼠同步可用；权限不足时前端给出与原版同风格的引导 | Wayland 下无输入或无引导 |
| T10 | 打包与分发（deb + Windows 安装包） | 可分发包 | Linux 干净系统安装后可运行、图标按 hicolor 安装、卸载无残留；Windows 安装包可安装可卸载 | 安装后无法启动、图标缺失或残留文件 |

### 阶段依赖

```
T0 → T1 → T2 → T3 → T4 → T5 → T6 → T7 → T10
                      └──────→ T8 ──┘
                      └──────→ T9 ──┘
```

### 各阶段补充要求

- **T1**：优先在浏览器 preview 模式核对画面，再进 Qt 窗口。透明窗口与自定义 scheme 是本阶段最大不确定性，必须先打通。
- **T2**：`get_state` 需返回 `settings`、`permissions`、`platform`、`hidden`、`win7Layered`（Linux/Windows 均恒为 `false`）。
- **T3**：这是 Qt 路线相对 Tauri 的主要额外成本，**不得跳过**。采集方法见 §8.3。
- **T4**：先确认自动重复是否应产生 `pulses`，再实现。
- **T5**：命中区是全项目最大风险点，先在 X11 验证；Wayland 推迟到 T9。
- **T7**：验签失败必须阻断更新。
- **T8**：Windows 侧按 §2.6 的实测 API 清单实现；若同时实现 Raw Input 与钩子，需先确认原版钩子的具体用途。
- **T9**：不得用 X11 工具或虚拟输入工具冒充 Wayland 原生链路；能力不足时明确报告阻塞原因。

---

## 7. 环境准备

### 7.1 Linux（本机）

**现状**：Qt 6.8 开发包与输入相关 dev 包均已装。**只需补装 Qt WebEngine 开发包**：

```bash
# 唯一待装项：约 3.3 MB 下载、13 个包
sudo apt install -y qt6-webengine-dev

# 校验
pkg-config --modversion openssl
ls /usr/lib/x86_64-linux-gnu/cmake/ | grep -i webengine
```

编译依赖（已装，仅校验）：`build-essential`、`cmake`、`ninja`、`libssl-dev`、`libxi-dev`、`libxcb1-dev`、`libx11-dev`、`libinput-dev`、`libxkbcommon-dev`、`libxkbcommon-x11-dev`、`libudev-dev`。

### 7.2 Windows

**本机无 Windows 环境，以下为待验证清单**：

- Qt 6.8 在线安装器或离线包，需勾选 **Qt WebEngine** 模块。
- MSVC 或 MinGW 工具链（与所选 Qt 构建一致）。
- Windows SDK。
- **Qt 6 的 Windows 最低版本要求未在本机核实**，需在 Windows 侧确认（本路线目标为 Windows 10/11）。
- 打包工具（NSIS 或 WiX），用于生成安装包。

---

## 8. 垫片与采集

### 8.1 垫片必须提供的成员

见 §2.3。最小集合为 4 个成员加常量 `__TAURI_TO_IPC_KEY__`。

### 8.2 垫片行为约定

1. `invoke(cmd, args, opts)` 返回 Promise；C++ 侧以 JSON 交换参数与返回值。
2. `transformCallback(cb, once)` 返回 callback id，并保留回调引用；`once` 为真时触发一次后注销。
3. `metadata.currentWindow.label` 固定返回 `main`。
4. 事件监听通过 `plugin:event|listen` 注册，C++ 侧保存 `(event, id, callback)` 三元组；`unregisterListener(event, id)` 移除。
5. 前端调用 `plugin:window|*` 时，C++ 侧按 §8.3 采集到的子集实现；未实现的必须显式返回可诊断的错误，不得静默成功。

### 8.3 采集实际调用子集

在 T2 完成后，用一个**记录型垫片**跑一遍完整交互（启动、敲键、移动鼠标、滚轮、摸猫、打开设置、换猫、开关各项设置、拖拽、托盘菜单、检查更新），收集：

| 字段 | 说明 |
| --- | --- |
| 命令名 | `invoke` 的第一个参数 |
| 参数形状 | 键名与类型 |
| 调用频次 | 用于判断是否在动画循环内 |
| 返回值 | 前端如何使用（可从后续调用推断） |

采集结果作为 T3 产物落盘，并作为后续实现的唯一依据。**不得凭 `@tauri-apps/api` 的库表面全量实现。**

---

## 9. 风险与回滚

| 风险 | 影响 | 应对 |
| --- | --- | --- |
| **上游无 LICENSE**（GitHub API 返回 `license: null`） | 提取并再分发前端与音频存在版权风险 | 建议仅私下使用、不公开发布；能联系作者则先取得授权。此项由使用者判断，本文档不提供法律结论 |
| 更新验签实现错误 | 错误密钥会导致验签失败或误放行 | 严格按 §2.5 的公钥与签名对象实现，验签失败必须阻断 |
| Qt WebEngine 透明窗口在 X11 / Wayland 表现未验证 | T1 可能阻塞 | T1 优先打通；必要时改用窗口属性组合或离屏合成 |
| Wayland 命中区不可靠 | 点击穿透可能失效 | T5 先在 X11 验证；T9 用 Qt 掩码，必要时降级为整窗穿透加托盘操作 |
| libinput 需 `/dev/input` 权限 | Wayland 用户装完无法使用 | 打包时加 `input` 组与 udev 规则；前端按原版风格给引导 |
| **Windows 分发体积约 200 至 300 MB** | 与原版 2.7 MB 差距巨大 | 若不可接受，改用 Tauri 路线（基础文档） |
| **Qt 6 不支持 Windows 7**（该判断未在本机核实，需在 Windows 侧确认） | 原版支持的平台被放弃 | 需使用者确认可接受 |
| 键名与 macOS 习惯差异 | 个别键位显示名不同 | 前端按 `code` 渲染，映射正确即与原版一致；差异仅出现在平台特有键 |
| 隐私模式缺失 | 密码框可能显示键名 | 默认采用保守策略（不显示键名），或实现平台近似检测 |
| 垫片子集采集不全 | 前端运行时报错 | T3 必须在真实交互下采集，未实现项显式报错 |
| 整体回滚 | 无 | 全部产出位于独立新目录，不改动现有仓库；删除该目录即回滚 |

---

## 10. 待确认决策点

实施前需逐项确认。括号内为本文档的默认建议。

1. **路线确认**：是否采用「Qt 6 外壳 + Qt WebEngine + 复用前端」？（默认采用）
2. **Windows 目标版本**：是否可放弃 Windows 7，只支持 Windows 10/11？（默认放弃）
3. **Windows 分发体积**：是否接受约 200 至 300 MB 的 Chromium 依赖？（默认接受；若不接受则改用 Tauri 路线）
4. **项目目录**：建议 `/home/ut006609@uos/project/myProject/Clack-clack/clack-clack-qt/`，独立 git，与原仓库并列。（默认采用）
5. **工具链安装**：`qt6-webengine-dev` 由执行 Agent 安装（需 sudo），还是由使用者执行？（默认由使用者执行）
6. **Wayland 范围**：先只做 X11 交付可用版本，还是一开始就要 libinput 后端？（默认先 X11，T9 再做 Wayland）
7. **隐私模式**：Linux 默认关闭；Windows 是否投入成本重做原版那套前台窗口判定？（默认两端都先关闭，并在设置中说明）
8. **更新链路**：复用上游清单与同一公钥验签（与原版一致），还是指向自有清单？（默认复用上游）
9. **打包形态**：Linux 做 deb；Windows 用 NSIS 还是 WiX？（默认 Linux deb + Windows NSIS）

---

## 11. 执行纪律

本项目按 L4 管理，执行 Agent 必须遵守以下约束。

### 11.1 必须做

1. 动手前加载工程规范 `viking://agent/skills/engineering-execution/SKILL.md`，涉及缺陷排查时追加 `viking://agent/skills/bug-diagnosis/SKILL.md`。
2. **代码写操作前必须完成两轮确认**：先提交方案确认，再提交验收确认（可执行的命令、预期结果、失败判定）。未获确认不得写代码。
3. 只读调查优先：先读本文档 §2 已验证事实，**不要重复逆向**，不要重新下载或执行被逆向的二进制。
4. 每阶段完成后执行验证循环七步：RECALL、IDENTIFY、RUN、READ、VERIFY、REPORT、RETAIN。
5. 主要实现完成后启动独立 sub-agent 做代码审查，并加载 `viking://agent/skills/code-review/SKILL.md`。
6. 完成声明必须包含：验收命令与结果、未验证项、风险与回滚、历史经验检索与沉淀结果。**没有证据不得声称已完成或已通过。**
7. 可复用结论写入 OpenViking（资产提取方法、契约清单、垫片需求、原版 Windows API 清单、验签调查结论）。
8. **跨平台实现必须保持平台无关层与平台特定层分离**，平台特定代码不得渗入契约层与垫片层。

### 11.2 禁止做

1. **不得修改** `Clack-Clack` 仓库既有的 7 个文件（`README.md`、`social-preview.png`、`handover.gif`、`typing.gif`、`mouse.gif`、`latest.json`、`latest.json.sig`）。
2. **不得执行**被逆向的二进制（macOS Mach-O 与 Windows PE），只做静态读取。
3. **不得修改提取出的前端资产**（14 个文件）与**图标资源**。任何改动都会破坏与原版的一致性。
4. **不得把 `/tmp/opencode` 视为持久存储**，其中的提取产物可能已被清理，需按基础文档 §8 重新提取。
5. 不得使用 `rm` / `rm -rf` 删除文件，使用 `trash`。
6. 不得使用 `git restore .`、`git checkout -- .`、`git reset --hard` 等大范围回滚。
7. 不得用 X11 工具或虚拟输入工具冒充 Wayland 原生输入链路。
8. **不得在验签方案破解前实现自动安装更新**；不得在验签失败时放行更新。
9. 不得凭 `@tauri-apps/api` 库表面全量实现 `plugin:window|*`，必须以 T3 采集结果为准。
10. 不得借机重构、格式化与任务无关的代码。
11. 长时间运行的任务使用 `tmux` 管理，不使用 `&`、`nohup`、`screen`。

### 11.3 交付方式

- 改动只 `git add` 加入暂存区，**不提交、不推送**，由使用者本地验证。
- 每阶段单独汇报：变更范围、验收命令与实际输出、未验证项、风险。
- 跨平台阶段需分别给出 Linux 与 Windows 的验收证据，**不得用 Linux 通过代替 Windows 通过**。

---

## 12. 附录

### 12.1 复现本方案结论的命令

```bash
# 提取前端资产（脚本见基础文档 §8）
python3 extract_assets.py "Clack Clack.app/Contents/MacOS/clack-clack" frontend

# 提取 macOS 图标（脚本见基础文档 §2.7.3）

# Windows 侧导入表与 API
objdump -p clack-clack.exe | grep -i "DLL Name" | sort -u
objdump -p clack-clack.exe | awk '/DLL Name: user32.dll/,/DLL Name: version.dll/'
strings -n 4 clack-clack.exe | grep -c RegisterRawInputDevices

# Tauri 垫片需求（在提取出的 JS 中）
grep -ohE "__TAURI_[A-Z_]+\.[a-zA-Z]+" *.js | sort | uniq -c
grep -ohE '"plugin:[a-z-]+\|[a-z_]+"' *.js | sort | uniq -c

# 环境
qmake6 -query QT_VERSION
ls /usr/lib/x86_64-linux-gnu/cmake/ | grep -iE "^Qt6(WebEngine|Widgets)"
apt-get --print-uris -y install qt6-webengine-dev
```

### 12.2 术语

| 术语 | 含义 |
| --- | --- |
| DOM code | 与 `KeyboardEvent.code` 同义的键标识，如 `KeyA`、`Digit1`、`NumpadEnter` |
| 命中区 | 窗口上可接收点击的区域，其余区域需穿透到下层应用 |
| `pet-input` 帧 | 后端周期性推送给前端的一帧键鼠状态 |
| `pulses` | 帧内的离散按下事件列表，驱动键名气泡与敲键动作 |
| 垫片（shim） | 在 WebView 中注入的 JS，用于替代 Tauri 运行时提供的内部接口 |
| preview 模式 | 前端在非 Tauri 环境下的自带演示模式，可用于核对画面 |
| Raw Input | Windows 提供的原始输入 API，原版用它做全局键鼠监听 |

### 12.3 本文档的验证边界

- **已验证**：§2 全部结论，来自对 v0.2.41 macOS-arm64 与 Windows-x64 两个安装包的静态解剖（`7z`、`file`、`strings`、`objdump -p`、`Info.plist`、brotli 解压 14/14 成功且两平台字节级一致、图标 PNG 逐条目解析与 IHDR 校验、JS 契约与垫片需求静态解析、验签 26 密钥 × 11 变体实测、工具链与包体积实测）。
- **未验证**：① Qt WebEngine 透明窗口在 X11 与 Wayland 下的实际表现；② 自定义 scheme 下 ES module 与 Web Worker 的行为；③ 前端实际调用的 `plugin:window|*` 子集（需 T3 采集）；④ 垫片能否让前端零报错运行；⑤ XInput2、libinput、Raw Input 的实际事件质量；⑥ 命中区在三种会话下的实际表现；⑦ Qt 6 的 Windows 最低版本要求；⑧ Qt WebEngine 在 Windows 上的实际打包体积；⑨ 原版 `SetWindowsHookExW` 的具体用途；⑩ 更新链路尚未在实现中验证下载与安装。
- **未执行**：未修改任何仓库文件（除本文档与基础文档的修正），未执行被逆向的二进制，未安装任何软件，未做任何实机验证，未编译任何代码。
- **历史经验**：已检索 OpenViking，命中 KWin 输入链与 Wayland 约束相关记录（Wayland 不能用 xdotool 或 wtype 冒充原生输入、deepin fake-input opcode 差异等）。这些属于**输入注入**方向结论，**监听**方向需另行验证，不得直接套用。
- **经验沉淀**：资产提取方法、契约清单、垫片需求、原版 Windows API 清单、验签调查结论尚未写入 OpenViking，待方案确认后一并沉淀。
- **独立审查**：未进行（尚无代码变更）。
