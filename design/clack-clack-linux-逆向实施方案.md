# Clack Clack Linux 逆向实施方案

| 项 | 内容 |
| --- | --- |
| 文档定位 | 供其他 Agent 直接执行的实施方案，不含代码实现 |
| 目标 | 让 Clack Clack（键鼠同步桌宠）在 Linux 上运行，效果与原版一致 |
| 依据来源 | 对 v0.2.41 macOS-arm64 安装包的只读静态解剖（2026-12-07 执行） |
| 现状 | 只读调查与资产提取已完成，未写任何实现代码，未安装任何软件 |
| 复杂度 | L4（跨模块、涉及架构与安全边界） |
| 状态 | 待决策点确认后，才进入验收方案与实施 |

---

## 0. 摘要

1. Clack Clack 是 **Tauri 2 + Rust** 应用，前端为 Vite 构建后内嵌的 Web 资产，**没有任何图片资源**，猫由 canvas 程序化绘制。
2. 前端资产 **14 个全部可提取**（brotli 内嵌），且**引用完整性已验证无遗漏**。原样复用这套 JS/CSS/WAV，即可获得与原版逐像素一致的造型、动画、换猫交接、对峙、键名气泡与音效。
3. 后端契约已完整还原：**22 个 command、4 个 event、`pet-input` 帧结构、设置项清单、8 个品种 id**。**更新验签方案已破解并复验通过**（ed25519，详见 §2.5）。
4. 因此推荐方案为 **方案 A：复用提取的前端 + 用 Tauri 2 重写 Rust 后端**。工作量集中在输入层（X11/Wayland 全局键鼠监听）与窗口层（透明、置顶、命中区穿透）。
5. 不可达 1:1 的部分只有 macOS/Windows 专属机制：隐私模式（Accessibility 识别密码框）、`systemPrivacy`（安全输入）、`present_win7_frame`、macOS 输入监控授权流程。
6. **应用图标资源两个平台各一套，均可提取**（macOS 6 个尺寸、Windows 6 个尺寸），Linux 打包图标可直接复用，详见 §2.7。**素材层面零缺口**，不需要向作者索要任何美术或音频资源。

---

## 1. 背景与目标

### 1.1 背景

仓库 `xyhez/Clack-Clack`（fork 自 `Chingyim/Clack-Clack`）是纯发布仓库，**不含任何源代码**：7 个被跟踪文件为 `README.md`、`social-preview.png`、`handover.gif`、`typing.gif`、`mouse.gif`、`latest.json`、`latest.json.sig`，25 次提交从未出现过源码文件。上游 `main` 分支文件树与本地完全一致，同样无源码。

安装包通过上游 Releases 分发，本地与 fork 均无 Release 资源。

### 1.2 目标

在 Linux（优先 UOS 25 / deepin，X11 优先，Wayland 增量）上实现与原版一致的 Clack Clack：

- 猫的造型、动画、换猫交接、对峙配音、键名气泡、键位显示与原版一致
- 键鼠同步、点击穿透、置顶、跨工作区、拖拽移动
- 托盘菜单、设置窗口、开机自启、单实例
- 更新检查与验签

### 1.3 非目标

- 不追求 macOS / Windows 上的行为（只做 Linux）
- 不修改 `Clack-Clack` 仓库既有的 7 个文件
- 不公开发布（见 §9 许可风险）

---

## 2. 已验证事实

### 2.1 目标二进制与来源

| 项 | 值 |
| --- | --- |
| 下载地址 | `https://github.com/Chingyim/Clack-Clack/releases/download/v0.2.41/Clack-Clack-0.2.41-macOS-arm64.dmg` |
| dmg 大小 | 3503641 字节 |
| dmg sha256 | `a5b0c013af98cd526744be6d51cdb6951f531192da3982391782084e0db53919` |
| 与仓库清单一致性 | 与 `latest.json` 中 `macos-arm64.size` / `sha256` 完全一致 |
| 内部可执行文件 | `Clack Clack.app/Contents/MacOS/clack-clack` |
| 可执行文件类型 | Mach-O 64-bit arm64，5408128 字节 |
| 动态库依赖 | 仅 `libiconv.2.dylib`、`libobjc.A.dylib`、`libSystem.B.dylib`（Rust 运行时静态链接） |

`Info.plist` 关键字段：

| 键 | 值 |
| --- | --- |
| `CFBundleIdentifier` | `dev.mossling.companion` |
| `CFBundleShortVersionString` / `CFBundleVersion` | `0.2.41` |
| `LSMinimumSystemVersion` | `12.0` |
| `LSUIElement` | `true`（无 Dock 图标，仅托盘） |
| `NSInputMonitoringUsageDescription` | 「Clack Clack 只使用本机键鼠状态驱动动画，不保存或上传按键内容。」 |
| `NSAccessibilityUsageDescription` | 「可选：识别系统标记的密码输入框，进入隐私模式。」 |

### 2.2 技术栈（由二进制内 crate 源码路径确认）

| 层 | 组件与版本 |
| --- | --- |
| 框架 | `tauri 2.12.7`、`tauri-runtime-wry 2.12.5`、`tauri-utils 2.10.4` |
| 窗口 | `tao 0.37.3`、`wry 0.57.3` |
| 托盘与菜单 | `muda 0.20.0`、`tray-icon 0.25.1` |
| 插件 | `tauri-plugin-autostart 2.7.0`（底层 `auto-launch 0.6.0`）、`tauri-plugin-single-instance 2.5.5` |
| 网络与校验 | `reqwest 0.12.28`、`rustls 0.23.46`、`ring 0.17.14`、`curve25519-dalek 4.1.3` |
| 资源压缩 | `brotli-decompressor 6.3.2`（Tauri 内嵌前端资产的标准做法） |
| 其他 | `image 0.25.10`、`window-vibrancy 0.8.1`、`rfd 0.15.4`、`phf 0.13.1`、`objc2 0.6.5` 及 `objc2-app-kit` / `objc2-web-kit` |
| macOS 输入 | **手写 `CGEventTap`**（`objc2`），二进制内 `CGEventTap` 6 处、`CGEvent` 17 处 |
| 构建机痕迹 | `/Users/huangjingyan/.cargo/registry/src/rsproxy.cn-e3de039b2554c837/...` |

**关键否定结论**：依赖中**不存在** `rdev`、`enigo`、`device_query`、`global-hotkey`、`inputbot`、`libinput`、`uinput`、`XRecord`、`XInput`。全局键鼠监听是作者手写的平台原生实现，Linux 侧需自行实现。

**更新插件**：`tauri-plugin-updater` 不存在，更新链路为自研。

### 2.3 前端资产清单（14 个，全部提取成功）

提取方式：资源名以明文存在于二进制中，**brotli 压缩流紧随其后**，用系统 `libbrotlidec.so.1` 即可解压。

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

合计 993535 字节。

**引用完整性已验证**：12 个 `assets/*` 文件均被其他资产引用（`index.html`、`settings.html`、`index-*.js`、`settings-*.js`、`settings-panel-*.js`）；`index.html` 与 `settings.html` 是入口页面，由窗口 URL 直接加载。**无孤儿资产、无缺失引用。**

**无图片资源**：`index-*.js` 内 `getContext` 8 处、`drawImage` 1 处、`new Image` 0 处、`data:image` 0 处。猫的耳朵、头部、躯干、尾巴均由几何投影函数在 canvas 上绘制。这是视觉可 1:1 的根本原因。

**跨平台一致性**：从 Windows 版 `clack-clack.exe` 提取到的 14 个资产与 macOS 版**字节级完全一致**（14 个 sha256 全部相同，集合相等，无任一平台独有资产）。前端是同一份产物。

**其他资源**：应用图标见 §2.7，Windows 安装包结构见 §2.8。

### 2.4 后端契约

#### 2.4.1 Command（22 个）

从 `assets/settings-panel-BppYaTvW.js` 的 bridge 类中读出，调用形式为 `invoke(name, args)`：

| Command | 参数 | 返回 / 说明 |
| --- | --- | --- |
| `get_state` | 无 | 启动时取初始状态；前端已知字段含 `settings`、`permissions`、`platform`、`hidden`、`win7Layered` |
| `update_settings` | `{patch}` | 局部更新设置 |
| `set_hit_regions` | `{regions}` | 上报可点击区域，其余区域需点击穿透 |
| `request_permission` | `{kind}` | 请求权限（`inputMonitoring` / `accessibility`） |
| `open_privacy_settings` | `{kind}` | 打开系统隐私设置 |
| `begin_drag` | 无 | 开始拖拽窗口 |
| `check_update` | 无 | 检查更新 |
| `download_update` | `{file}` | 返回 `{path}` |
| `cancel_update` | 无 | 取消下载 |
| `reveal_download` | `{path}` | 在文件管理器中显示 |
| `open_link` | `{url}` | 打开外部链接 |
| `autostart_enabled` | 无 | 查询开机自启状态 |
| `diag_note` | `{note}` | 诊断备注 |
| `show_pet_menu` | 无 | 弹出原生菜单 |
| `present_win7_frame` | 原始字节 + headers `x-width` `x-height` `x-rx` `x-ry` `x-rw` `x-rh` | **Windows 7 专属**，Linux 不实现 |
| `pet_hidden` | 无 | 查询隐藏状态 |
| `set_pet_hidden` | `{hidden}` | 设置隐藏 |
| `pick_fullscreen_app` | 无 | 选择全屏应用（配合 `hideInFullscreen`） |
| `list_running_apps` | 无 | 列出运行中应用 |
| `set_autostart` | `{enabled}` | 设置开机自启 |
| `reset_position` | 无 | 重置窗口位置 |
| `reset_window_bounds` | `{width,height}` | 重置窗口尺寸 |
| `quit_app` | 无 | 退出 |
| `get_settings_state` | 无 | 设置窗口专用，取 `settings`（含 `language`、`systemLanguage`） |

#### 2.4.2 Event（4 个）

| Event | target | 用途 |
| --- | --- | --- |
| `pet-input` | `main` | 键鼠状态帧，驱动动画的核心 |
| `pet-settings` | 默认 | 设置变更推送 |
| `pet-action` | 默认 | 动作指令（`hide` / `show` / `exposed` / `occluded`） |
| `update-progress` | 默认 | 更新下载进度 |

#### 2.4.3 `pet-input` 帧结构

由 `index-*.js` 的 `receive()` 反推：

```
{
  seq: number,                 // 单调递增；前端丢弃 seq <= lastSeq 的帧
  inputLayout: string,         // 键盘布局 id，用于键位显示
  privacy: boolean,            // 后端识别的隐私场景（如密码框）
  systemPrivacy: boolean,      // 系统级安全输入（macOS 专属）
  paused: boolean,             // 后端侧暂停
  capsLock: boolean,
  permissions: {
    supported: boolean,
    listenerRunning: boolean,
    inputMonitoring: boolean,
    accessibility: boolean
  },
  keys: string[],              // 当前按下的键，DOM code 语义
  buttons: string[],           // 当前按下的鼠标键
  pulses: [{ id, code, atMs }],// 离散按下事件；id 单调递增
  cursor: { x, y },            // 窗口内 CSS 坐标（stage-local），不是屏幕绝对坐标
  mouseDelta: { x, y } | null  // 本实现始终给绝对坐标，故恒为 null  // 相对位移（无绝对坐标时使用）
}
```

前端消费要点：

- `code` 取值形如 `KeyA`、`Digit1`、`NumpadEnter`、`Backspace`、`Enter`、`MouseLeft`、`MouseMiddle`、`MouseRight`、`MouseBack`、`MouseForward`、`Wheel*`
- 鼠标键常量集合：`["MouseLeft","MouseMiddle","MouseRight","MouseBack","MouseForward"]`
- `pulses[].id` 必须严格递增且不重复，前端用 `seenPulse` 去重
- `pulses[].code.startsWith("Wheel")` 表示滚轮，`startsWith("Mouse")` 表示鼠标键
- `capsLock` 仅在 `permissions.supported === false` 或 `listenerRunning === true` 时才被采信
- `privacy || systemPrivacy || paused || settings.privacyMode || settings.paused` 任一为真则清空输入状态

#### 2.4.4 设置项

`breed`、`breedNames`、`handoverAnimation`、`duelVoice`、`autoSwap`、`autoSwapMinutes`、`mirrorMode`、`keyboardSound`、`mouseSound`、`keyboardLayout`、`keyboardTone`、`mouseTone`、`keyboardVolume`、`mouseVolume`、`language`、`systemLanguage`、`reducedMotion`、`hideInFullscreen`、`alwaysOnTop`、`showOnAllSpaces`、`clickThrough`、`paused`、`showKeyBubbles`、`showKeyLabels`、`privacyMode`、`hidden`

#### 2.4.5 品种 id（8 个）

`black`、`siamese`、`huangzongzi`、`wangcai`、`tuxedo`、`ragdoll`、`zijun`、`lihua`

#### 2.4.6 其他常量

| 项 | 值 |
| --- | --- |
| 前端内嵌版本常量 | `0.2.41` |
| localStorage 键 | `clack-clack.preview.breed`、`clack-clack.preview.breedNames`、`clack-clack.preview.<key>` |
| 预览模式判定 | `"__TAURI_INTERNALS__" in window`；非 Tauri 时 `body` 加 `preview` 类，提供 `[data-demo]` 演示按钮 |
| Windows 判定 | Tauri 且 `navigator.platform.startsWith("Win")`（用于 `present_win7_frame` 路径） |

### 2.5 更新链路

| 项 | 值 |
| --- | --- |
| 清单地址 | `https://raw.githubusercontent.com/Chingyim/Clack-Clack/main/latest.json`、`https://gitee.com/chingyim/clack-clack/raw/master/latest.json` |
| 清单结构 | `{version, published, notes, assets: {<key>: {file, sha256, size}}}` |
| 签名文件 | `latest.json.sig`，89 字节（88 个 base64 字符 + 换行），即 64 字节签名 |
| 算法 | **ed25519**（依赖含 `curve25519-dalek 4.1.3`、`ring 0.17.14`） |
| 公钥（base64，32 字节） | `khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=`。二进制里相邻的 `R` 属于前一个字符串，**去掉前导 `R` 才是公钥** |
| 验签实测 | **通过**。签名对象是 `latest.json` 原始字节（1004 字节，sha256 `f99613595c542a3b…`），用 OpenSSL 3.2.4 `pkeyutl -verify -pubin -rawin` 验证 `latest.json.sig`（64 字节签名）：`Signature Verified Successfully` |
| 资产键 | `macos-arm64`、`macos-intel`、`windows-x64`、`windows7-x64` |

**结论：更新验签方案已破解并复验通过**，T6 可直接实现完整更新链路。

后续调查方向（未验证）：

1. 密钥可能以**原始字节**而非 base64 内嵌，需按 ed25519 公钥特征在二进制中定位。
2. 签名对象可能是**字段子集**或某种自定义拼接（例如按资产键排序的 `file|sha256|size`）。
3. 算法可能是 **ECDSA P-256**（64 字节 `r||s`）或 **minisign** 变体。
4. 可考虑用 Windows 版二进制交叉验证（两个平台的密钥与算法应当一致）。

**风险提示**：在验签方案破解前，任何实现都不得跳过校验直接安装更新。若 T6 无法破解，应明确降级为「仅检查更新、不自动安装」，并向使用者报告。

### 2.6 环境现状（2026-12-07 实测）

| 项 | 状态 |
| --- | --- |
| `cargo` / `rustc` / `rustup` | **已装**（`~/.cargo/bin`，不在非登录 shell 的 PATH）：cargo 1.100.1、rustc 1.100.1、rustup，**含 `cargo-tauri`** |
| `libwebkit2gtk-4.1-dev` | **已装** 2.54.0（2026-12-07 14:36 由使用者安装） |
| `libjavascriptcoregtk-4.1-dev` / `libsoup-3.0-dev` / `libgtk-3-dev` / `libayatana-appindicator3-dev` / `librsvg2-dev` / `libssl-dev` | **已装**（同一批） |
| `xcb-record` 开发包 | **缺失**（改用 XInput2 即可） |
| `xi` / `x11` / `xtst` / `xcb` | 1.8.1 / 1.8.12 / 1.2.3 / 1.17.0 **可用** |
| `libinput` / `xkbcommon` / `xkbcommon-x11` / `libudev` | 1.28.1 / 1.13.1 / 1.13.1 / 255 **可用** |
| Qt | **6.8.0 开发包齐全**（base / declarative / multimedia / svg / wayland / tools / qpa-plugins） |
| Qt6 WebEngine | 运行时库已装（约 252 MB），**开发包缺失**（`qt6-webengine-dev`，待装仅 3.3 MB） |
| OpenSSL | 3.2.4 |
| `pkg-config` / `dpkg-deb` / `node` / `npm` | 可用（前端无需重建，node 非必需） |
| `appimagetool` | 缺失 |
| 系统库 | `libbrotlidec.so.1` 可用（资产提取依赖） |

### 2.7 应用图标资源

两个平台各一套，均可提取。**图标 artwork 同源**：Windows 的 256×256 与 macOS 的 256×256 sha256 完全相同。

#### 2.7.1 macOS 图标

来源：`Clack Clack.app/Contents/Resources/icon.icns`，82711 字节，ICNS 容器。内含 8 个 PNG 条目（6 个不同尺寸，256 与 512 各有重复条目）：

| 尺寸 | ICNS 类型 | 字节 | sha256 |
| --- | --- | --- | --- |
| 32×32 | `ic11` | 1003 | `13a6e13782eff7eca0e57cd38ca6fe1b0b75704ab6ba5b9ae4955cd15bbafff9` |
| 64×64 | `ic12` | 2050 | `87343c96f739c498494f1ade2b6b18eab57d8297cb3b62b87ab9bf40689ceb47` |
| 128×128 | `ic07` | 3743 | `f992bfeeaac4a31d7a40c3778fd7127f4274f5075cd2e1a6210c4c58c0a72002` |
| 256×256 | `ic13` / `ic08`（重复） | 7211 | `cbc41a69e838dd6c3324425cfd2a7bda0333086a4140f6f4834080c33aa75885` |
| 512×512 | `ic09` / `ic14`（重复） | 14165 | `c2576c9979ca0dd10857849ad607e63d325f24c45f10d60360dd249f0ceab87b` |
| 1024×1024 | `ic10` | 29461 | `5872ee773395cbb8e7f74c0a37ecef6275b76034bea4fe5d083930d21cfd9cf5` |

容器内另有 `is32`、`s8mk`、`il32`、`l8mk` 四个非 PNG 条目（经典 ICNS 位图与掩码），Linux 用不到。

#### 2.7.2 Windows 图标

来源：`clack-clack.exe`（5886464 字节）PE 资源段内的 6 个 PNG，均为 bitdepth 8 / colortype 6（RGBA）：

| 尺寸 | 文件内偏移 | 字节 | sha256 |
| --- | --- | --- | --- |
| 16×16 | 5850144 | 682 | `52ce1fd4fdc1170203b4f8bbbdf6ab140e888ea6e270a22b903f6e75b1ccfd5c` |
| 24×24 | 5850832 | 1044 | `f1b8d9c64379ffe9eba8f782cbab5be9ffcbe3f2bba1b71e5124d5933f50a22c` |
| 32×32 | 5851880 | 1389 | `edcd20ef677dd92d4924612581aa051cb2805eeb2b0c5a508417e06d6c44ec50` |
| 48×48 | 5853272 | 2165 | `bc8335fd7c9f88851b74185a16d699c4d104c3497a8554eb27b310854e2b8284` |
| 64×64 | 5855440 | 3040 | `9712203072b643cc78915a8fe02d9284d2b2319e93bdbe8534620db0a20f91b6` |
| 256×256 | 5858480 | 7211 | `cbc41a69e838dd6c3324425cfd2a7bda0333086a4140f6f4834080c33aa75885` |

#### 2.7.3 尺寸覆盖与提取方法

两套合并后覆盖 **16 / 24 / 32 / 48 / 64 / 128 / 256 / 512 / 1024**，满足 Linux hicolor 图标主题的全部常用尺寸，**T8 打包无需另找图标**。

提取方法：

- **macOS**：按 ICNS 容器逐条目解析（4 字节类型 + 4 字节大端长度），条目体以 `\x89PNG` 开头即为 PNG，直接写出。
- **Windows**：扫描 PE 中 `\x89PNG\r\n\x1a\n` 魔数并校验首块为 `IHDR`。本二进制共 7 处魔数，其中 1 处为误报（`infer` crate 的签名表），6 处为真实图标。

macOS 图标提取片段：

```python
import pathlib
import struct

ic = pathlib.Path("Clack Clack.app/Contents/Resources/icon.icns").read_bytes()
out = pathlib.Path("icons")
out.mkdir(exist_ok=True)
pos = 8
while pos + 8 <= len(ic):
    length = struct.unpack(">I", ic[pos + 4:pos + 8])[0]
    body = ic[pos + 8:pos + 8 + length - 8]
    if body.startswith(b"\x89PNG"):
        width, height = struct.unpack(">II", body[16:24])
        (out / f"icon_{width}x{height}.png").write_bytes(body)
    pos += length
```

### 2.8 Windows 安装包结构（v0.2.41）

| 项 | 值 |
| --- | --- |
| 下载地址 | `https://github.com/Chingyim/Clack-Clack/releases/download/v0.2.41/Clack-Clack-0.2.41-Windows-x64-setup.exe` |
| 大小 | 2729576 字节 |
| sha256 | `dedc89f37c45ce0535b5e69c9a5441de91d2a348d219c126c57c66ab408327b4`（与 `latest.json` 的 `windows-x64` 一致） |
| 格式 | NSIS 3 Unicode 自解压，LZMA solid 压缩 |
| 主程序 | `clack-clack.exe`，5886464 字节，sha256 `87f3a4ad7455be03de2a875d126e698a451503fbae69a83f509d6cb8461bb47e` |
| 其他文件 | `WebView2Loader.dll`（160880 字节）、`uninstall.exe`、`$PLUGINSDIR/` 下 7 个 NSIS 插件与 `modern-wizard.bmp`（26494 字节） |

说明：

- `modern-wizard.bmp` 是 NSIS 安装向导背景，属**安装器模板，不是应用资源**，Linux 不需要。
- `WebView2Loader.dll` 是 Windows WebView2 加载器，Linux 侧对应 `webkit2gtk-4.1`。
- **未检查** `Windows7-x64-setup.exe`（149 MB）是否含 Win7 专属资源。按前端资产跨平台字节级一致的趋势推断没有，但未验证。

---

## 3. 一致性边界

### 3.1 可达 1:1

| 能力 | 依据 |
| --- | --- |
| 猫造型、动画、换猫交接、对峙、键名气泡、键位显示 | 原样复用提取的 JS/CSS |
| 音效（键盘轴体声、鼠标声、对峙配音） | 原样复用 6 个 WAV |
| 设置界面、品种选择、给猫改名、8 只猫 | 原样复用 `settings-*.js` 与 `settings-panel-*.js` |
| 更新检查与验签 | 清单结构、算法、公钥均已确认 |

### 3.2 可等价重建（行为一致，实现不同）

| 能力 | Linux 实现方向 |
| --- | --- |
| 键鼠同步 | X11 用 XInput2 Raw 事件；Wayland 用 libinput |
| 键名与键位显示 | evdev / X11 keycode 映射为 DOM code；布局由 XKB 提供 `inputLayout` |
| 命中区穿透 | GTK input shape（X11 可靠） |
| 透明、置顶、跨工作区 | Tauri / tao 常规能力 |
| 拖拽移动、重置位置、重置尺寸 | `begin_drag` / `reset_position` / `reset_window_bounds` |
| 托盘菜单、设置窗口 | `tray-icon` + `muda`（需 `libayatana-appindicator3-dev`） |
| 开机自启、单实例 | `tauri-plugin-autostart`、`tauri-plugin-single-instance` |
| 全屏时隐藏 | X11 用 EWMH；Wayland 视合成器能力 |

### 3.3 无法 1:1

| 能力 | 原因 | 处理 |
| --- | --- | --- |
| 隐私模式（识别密码框） | macOS 依赖 Accessibility API | 用 AT-SPI 近似，或默认关闭 |
| `systemPrivacy` | macOS 安全输入，Linux 无对应 | 恒为 `false` |
| `present_win7_frame` / `win7Layered` | Windows 7 分层窗口专属 | 不实现 |
| 输入监控授权流程 | macOS 系统设置授权 | 换成 Linux 权限模型（X11 无需授权，Wayland 需 `input` 组） |
| Wayland 命中区精度 | 取决于合成器与 GTK 实现 | 先在 X11 验证，Wayland 留到后期，必要时降级 |

---

## 4. 方案对比与推荐

| 维度 | A. 复用前端 + Tauri 2 重写 Rust 后端 | B. 复用前端 + Qt6 自写外壳 | C. 完全自研重写 |
| --- | --- | --- | --- |
| 视觉 1:1 | 可达（原样复用） | 可达（WebEngine 承载） | 不可达 |
| 工作量 | 中，集中在输入层与窗口层 | 高，需自建 IPC、窗口、托盘、桥接 | 极高 |
| 与原版差异 | 最小 | 小 | 全部 |
| 额外依赖 | Rust 工具链 + `webkit2gtk-4.1` | Qt6 WebEngine（体积大） | 无 |
| 后续跟版本 | 好，前端可重新提取 | 好 | 差 |
| 推荐度 | **★★★★★** | ★★★ | ★ |

**推荐方案 A。** 理由：前端零改动即得 1:1 表现层；Tauri 2 官方支持 Linux；后端契约已完整还原；工作量落在唯一必须重写的输入层与窗口层。

---

## 5. 推荐方案架构

```
提取的前端资产（原样，不改一行）
        │  invoke / listen（Tauri IPC）
        ▼
Rust 后端（Tauri 2 + wry / tao）
├── bridge        22 个 command + 4 个 event，按 §2.4 契约实现
├── InputSource   可替换接口
│   ├── x11       XInput2 Raw 事件（xi 已可用；xcb-record 需另装）
│   └── wayland   libinput（需 input 组）+ xkbcommon
├── KeyMapper     evdev / X11 keycode → DOM code（KeyA / Digit1 / NumpadEnter / MouseLeft / Wheel*）
├── LayoutProbe   XKB → inputLayout
├── WindowCtl     透明、置顶、跨工作区、命中区（GTK input shape）
├── SettingsStore JSON 持久化，字段对齐 §2.4.4
├── Tray          托盘菜单、设置窗口、退出
├── Autostart     tauri-plugin-autostart
├── SingleInstance tauri-plugin-single-instance
└── Updater       reqwest + ed25519（公钥见 §2.5）+ update-progress 事件
```

**帧生产要求**（决定动画是否与原版一致）：

1. `seq` 严格递增，不复用
2. `pulses[].id` 严格递增，按下事件不丢不重；`atMs` 用单调时钟毫秒
3. `keys` / `buttons` 反映**当前**按下集合，释放时必须移除
4. 键自动重复不应产生新的 `pulses`（与原版一致，需在实现时确认；前端按 `id` 去重）
5. `cursor` 用屏幕绝对坐标；不可得时用 `mouseDelta`，仍不可得时置 `-1e4,-1e4`
6. `permissions` 字段必须如实反映监听器状态，前端据此决定是否显示引导文案

---

## 6. 分阶段实施

每阶段独立可验收。**T1 至 T6 只依赖 X11**，可先交付「X11 上与原版一致」的可用版本；Wayland 为增量阶段。

| 阶段 | 目标 | 产出 | 验收标准 | 失败判定 |
| --- | --- | --- | --- | --- |
| T0 | 资产提取固化 | 提取脚本 + 14 个前端资产 + 图标 PNG + sha256 清单 | 脚本可重复执行，前端资产 sha256 与 §2.3 逐项一致，图标 sha256 与 §2.7 逐项一致 | 任一 sha256 不一致 |
| T1 | Tauri 骨架 + 资产内嵌 + 假输入源 | 可启动窗口，猫能呼吸眨眼 | 窗口内画面与浏览器 preview 模式一致；控制台无报错 | 资产加载失败或画面差异 |
| T2 | 契约层：22 command + 4 event + 设置持久化 | 完整 bridge | 假数据驱动下 `pet-input` 帧字段与 §2.4.3 一致；前端无报错；设置可持久化与回读 | 字段缺失或类型不符 |
| T3 | X11 输入层 + KeyMapper + LayoutProbe | 真实键鼠同步 | 真实敲键、移动鼠标、滚轮、鼠标键均生效；键名气泡与原版一致；`seq` 单调、`pulses` 不丢不重；`capsLock` 正确 | 任一输入类型失效或事件重复 |
| T4 | 窗口层：透明、置顶、跨工作区、命中区、拖拽、重置 | 可交互桌宠 | 猫身上可点（摸猫生效），猫外点击穿透到下层应用；拖拽后位置可重置；置顶与跨工作区生效 | 穿透失效或猫不可点 |
| T5 | 托盘、设置窗口、开机自启、单实例、退出 | 完整应用形态 | 右键托盘可开设置、换猫、退出；重复启动只保留一个实例；自启状态可查询与切换 | 菜单缺失或出现多实例 |
| T6 | 更新链路 | 可用更新 | 对上游 `latest.json` + `.sig` 验签通过；断网、坏签名、取消下载均有正确行为；`update-progress` 正常 | 验签失败仍放行，或异常未处理 |
| T7 | Wayland 后端（libinput）+ 权限处理 | Wayland 可用 | Wayland 会话下键鼠同步可用；权限不足时前端给出与原版同风格的引导 | Wayland 下无输入或无引导 |
| T8 | 打包 deb + 安装卸载 | 可分发包 | 干净系统安装后可运行；图标按 §2.7 尺寸覆盖安装到 hicolor 主题；卸载无残留 | 安装后无法启动、图标缺失或残留文件 |

### 阶段依赖

```
T0 → T1 → T2 → T3 → T4 → T5 → T6 → T8
                      └────────→ T7 → T8
```

### 各阶段补充要求

- **T1**：优先在浏览器 preview 模式下核对画面，再进 Tauri 窗口。preview 模式是前端自带能力，无需后端。
- **T2**：`get_state` 返回值需包含前端已知字段（`settings`、`permissions`、`platform`、`hidden`、`win7Layered`），其中 `win7Layered` 在 Linux 恒为 `false`。
- **T3**：先确认自动重复是否应产生 `pulses`，再实现；不要凭猜测。
- **T4**：命中区是全项目最大风险点，先在 X11 上验证，Wayland 推迟到 T7。
- **T6**：验签失败必须阻断更新，不得降级为不校验。
- **T7**：不得用 X11 工具或虚拟输入工具冒充 Wayland 原生链路；能力不足时明确报告阻塞原因。

---

## 7. 环境准备

**现状（2026-12-07 实测）**：本机已装 Rust 1.100.1（含 `cargo-tauri`）与全部 Tauri Linux 依赖（`libwebkit2gtk-4.1-dev` 等）。下面命令**只需做校验，不要重复安装**；若在全新机器上执行，才需要真正安装。

以下命令**需要 sudo 与网络**，属于环境变更。执行前需获得授权；也可以由使用者自行执行。

```bash
# 1. Rust 工具链（Tauri 2 需要较新的 stable）
curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y
source "$HOME/.cargo/env"
rustc --version && cargo --version

# 2. Tauri 2 在 Linux 的依赖
sudo apt install -y \
  libwebkit2gtk-4.1-dev \
  libjavascriptcoregtk-4.1-dev \
  libsoup-3.0-dev \
  libgtk-3-dev \
  libayatana-appindicator3-dev \
  librsvg2-dev \
  build-essential pkg-config libssl-dev

# 3. X11 输入层依赖
sudo apt install -y libxi-dev libxcb1-dev
# 可选：若选择 XRecord 方案
sudo apt install -y libxcb-record-dev

# 4. Wayland 输入层依赖
sudo apt install -y libinput-dev libxkbcommon-dev libudev-dev

# 5. 校验
pkg-config --exists webkit2gtk-4.1 && echo "webkit2gtk-4.1 OK"
pkg-config --exists xi && echo "xi OK"
pkg-config --exists libinput && echo "libinput OK"
pkg-config --exists xkbcommon && echo "xkbcommon OK"
```

打包 deb 使用系统已有 `dpkg-deb`，无需额外安装。AppImage 需另装 `appimagetool`（见 §10 决策点 7）。

---

## 8. 资产提取脚本（可复现）

依赖：Python 3 与系统 `libbrotlidec.so.1`（本机已具备）。不修改目标二进制，不执行它。

```python
#!/usr/bin/env python3
"""从 Clack Clack macOS arm64 可执行文件提取内嵌前端资产。

用法:
    python3 extract_assets.py <可执行文件路径> <输出目录>

说明:
    Tauri 2 把前端资产以 brotli 压缩后内嵌, 资源名以明文存放,
    压缩流紧随资源名之后。本脚本扫描候选资源名并尝试解压,
    解压成功即写出文件, 并打印 sha256 供核对。
"""
import ctypes
import hashlib
import os
import re
import sys

BIN = sys.argv[1] if len(sys.argv) > 1 else "clack-clack"
OUT = sys.argv[2] if len(sys.argv) > 2 else "assets"

lib = ctypes.CDLL("libbrotlidec.so.1")
lib.BrotliDecoderCreateInstance.restype = ctypes.c_void_p
lib.BrotliDecoderCreateInstance.argtypes = [ctypes.c_void_p] * 3
lib.BrotliDecoderDecompressStream.restype = ctypes.c_int
lib.BrotliDecoderDecompressStream.argtypes = [
    ctypes.c_void_p,
    ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_char_p),
    ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_char_p),
    ctypes.POINTER(ctypes.c_size_t),
]
lib.BrotliDecoderDestroyInstance.argtypes = [ctypes.c_void_p]

# 结果码: 0 = ERROR, 1 = SUCCESS, 2 = NEEDS_MORE_INPUT, 3 = NEEDS_MORE_OUTPUT
def decompress(buf, max_out=16 * 1024 * 1024):
    state = lib.BrotliDecoderCreateInstance(None, None, None)
    chunk = ctypes.create_string_buffer(1 << 16)
    avail_in = ctypes.c_size_t(len(buf))
    next_in = ctypes.c_char_p(buf)
    total = ctypes.c_size_t(0)
    parts = []
    try:
        while True:
            avail_out = ctypes.c_size_t(len(chunk))
            next_out = ctypes.c_char_p(ctypes.addressof(chunk))
            code = lib.BrotliDecoderDecompressStream(
                state, ctypes.byref(avail_in), ctypes.byref(next_in),
                ctypes.byref(avail_out), ctypes.byref(next_out), ctypes.byref(total))
            parts.append(chunk.raw[:len(chunk) - avail_out.value])
            if code == 1:
                return b"".join(parts)
            if code == 0 or (code == 2 and avail_in.value == 0) or total.value > max_out:
                return None
    finally:
        lib.BrotliDecoderDestroyInstance(state)


PATTERN = re.compile(
    rb"(?:/[A-Za-z0-9_.@+-]+)+\."
    rb"(?:js|css|html|png|webp|svg|gif|jpg|jpeg|wav|mp3|ogg|json|woff2|ico|icns)")

data = open(BIN, "rb").read()
found = {}
for match in PATTERN.finditer(data):
    name = match.group(0).decode()
    if name in found:
        continue
    blob = decompress(data[match.end():match.end() + 2_000_000])
    if blob and len(blob) > 32:
        found[name] = blob

if not found:
    sys.exit("未提取到任何资产, 请确认输入文件是否为 Clack Clack 可执行文件")

for name, blob in sorted(found.items()):
    target = os.path.join(OUT, name.lstrip("/"))
    os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
    with open(target, "wb") as handle:
        handle.write(blob)
    digest = hashlib.sha256(blob).hexdigest()
    print(f"{len(blob):>9}  {digest}  {name.lstrip('/')}")

print(f"\n共 {len(found)} 个资产, 合计 {sum(len(b) for b in found.values())} 字节")
```

准备输入文件：

```bash
mkdir -p /tmp/opencode/clack && cd /tmp/opencode/clack
curl -sSLO https://github.com/Chingyim/Clack-Clack/releases/download/v0.2.41/Clack-Clack-0.2.41-macOS-arm64.dmg
sha256sum Clack-Clack-0.2.41-macOS-arm64.dmg
# 期望 a5b0c013af98cd526744be6d51cdb6951f531192da3982391782084e0db53919
7z x -y Clack-Clack-0.2.41-macOS-arm64.dmg
python3 extract_assets.py "Clack Clack.app/Contents/MacOS/clack-clack" frontend
```

验收：输出 14 行，sha256 与 §2.3 逐项一致。

---

## 9. 风险与回滚

| 风险 | 影响 | 应对 |
| --- | --- | --- |
| **上游无 LICENSE**（GitHub API 返回 `license: null`） | 提取并再分发前端与音频存在版权风险 | 建议仅私下使用、不公开发布；能联系作者则先取得授权。此项由使用者判断，本文档不提供法律结论 |
| Wayland 命中区不可靠 | 点击穿透可能失效 | T4 先在 X11 验证；Wayland 用 GTK input shape，不可靠时降级为整窗穿透加托盘操作 |
| libinput 需 `/dev/input` 权限 | Wayland 用户装完无法使用 | 打包时加 `input` 组与 udev 规则；前端按原版风格给引导 |
| 键名与 macOS 习惯差异 | 个别键位显示名不同 | 前端按 `code` 渲染，只要 code 映射正确即与原版一致；差异仅出现在平台特有键 |
| 隐私模式缺失 | 密码框可能显示键名 | 默认采用保守策略（不显示键名），或实现 AT-SPI 检测 |
| 工具链与 webkit2gtk 需安装 | 阻塞 T1 | 见 §7，需授权或由使用者执行 |
| 自动重复语义未确认 | 键名气泡可能过多或过少 | T3 先确认原版行为再实现，不凭猜测 |
| 整体回滚 | 无 | 全部产出位于独立新目录，不改动现有仓库；删除该目录即回滚 |

---

## 10. 待确认决策点

实施前需逐项确认。括号内为本文档的默认建议。

1. **项目目录**：建议 `/home/ut006609@uos/project/myProject/Clack-clack/clack-clack-linux/`，独立 git，与原仓库并列。（默认采用）
2. **工具链安装方式**：由执行 Agent 安装（需 sudo 与网络），还是由使用者执行 §7 命令。（默认由使用者执行）
3. **Wayland 范围**：先只做 X11 交付可用版本，还是一开始就要 libinput 后端。（默认先 X11，T7 再做 Wayland）
4. **命中区实现**：先按 GTK input shape 实现，Wayland 留到 T7 验证。（默认采用）
5. **更新链路**：复用上游清单与同一公钥验签（与原版一致），还是指向自有清单。（默认复用上游）
6. **隐私模式**：Linux 版默认关闭，还是投入成本做 AT-SPI 近似。（默认关闭，并在设置中说明）
7. **打包形态**：只做 deb，还是额外做 AppImage（需另装 `appimagetool`）。（默认只做 deb）

---

## 11. 执行纪律

本项目按 L4 管理，执行 Agent 必须遵守以下约束：

### 11.1 必须做

1. 动手前加载工程规范 `viking://agent/skills/engineering-execution/SKILL.md`，涉及缺陷排查时追加 `viking://agent/skills/bug-diagnosis/SKILL.md`。
2. **代码写操作前必须完成两轮确认**：先提交方案确认，再提交验收确认（可执行的命令、预期结果、失败判定）。未获确认不得写代码。
3. 只读调查优先：先读本文档 §2 已验证事实，**不要重复逆向**，不要重新下载或执行被逆向的二进制。
4. 每阶段完成后执行验证循环七步：RECALL、IDENTIFY、RUN、READ、VERIFY、REPORT、RETAIN。
5. 主要实现完成后启动独立 sub-agent 做代码审查，并加载 `viking://agent/skills/code-review/SKILL.md`。
6. 完成声明必须包含：验收命令与结果、未验证项、风险与回滚、历史经验检索与沉淀结果。**没有证据不得声称已完成或已通过。**
7. 可复用结论写入 OpenViking（资产提取方法、契约清单、验签公钥、踩坑结论）。

### 11.2 禁止做

1. **不得修改** `Clack-Clack` 仓库既有的 7 个文件（`README.md`、`social-preview.png`、`handover.gif`、`typing.gif`、`mouse.gif`、`latest.json`、`latest.json.sig`）。
2. **不得执行**被逆向的二进制（`clack-clack` Mach-O），只做静态读取。
3. **不得修改提取出的前端资产**（14 个文件）与**图标资源**（§2.7）。如需改动，必须先说明理由并获得确认；任何改动都会破坏与原版的一致性。
4. **不得把 `/tmp/opencode` 视为持久存储**，其中的提取产物可能已被清理，需按 §8 重新提取。
5. 不得使用 `rm` / `rm -rf` 删除文件，使用 `trash`。
6. 不得使用 `git restore .`、`git checkout -- .`、`git reset --hard` 等大范围回滚。
7. 不得用 X11 工具或虚拟输入工具冒充 Wayland 原生输入链路。
8. 不得在验签失败时放行更新。
9. 不得借机重构、格式化与任务无关的代码。
10. 长时间运行的任务使用 `tmux` 管理，不使用 `&`、`nohup`、`screen`。

### 11.3 交付方式

- 改动只 `git add` 加入暂存区，**不提交、不推送**，由使用者本地验证。
- 每阶段单独汇报：变更范围、验收命令与实际输出、未验证项、风险。

---

## 12. 附录

### 12.1 复现本方案结论的命令

```bash
# 仓库内容与历史
git ls-files
git log --all --pretty=format: --name-only | sort -u

# 二进制静态信息
file "Clack Clack.app/Contents/MacOS/clack-clack"
7z l Clack-Clack-0.2.41-macOS-arm64.dmg
strings -n 6 "Clack Clack.app/Contents/MacOS/clack-clack" > strings.txt

# 技术栈线索
grep -oE "registry/src/[A-Za-z0-9._-]+/[A-Za-z0-9_.+-]+-[0-9][0-9A-Za-z.+-]*/" strings.txt | sort -u

# 契约线索（在提取出的 JS 中）
grep -ohE '\b[A-Za-z_$][\w$]{0,3}\("[a-z][a-z0-9_]{2,40}"' assets/settings-panel-*.js | sort -u
```

### 12.2 术语

| 术语 | 含义 |
| --- | --- |
| DOM code | 与 `KeyboardEvent.code` 同义的键标识，如 `KeyA`、`Digit1`、`NumpadEnter` |
| 命中区 | 窗口上可接收点击的区域，其余区域需穿透到下层应用 |
| `pet-input` 帧 | 后端周期性推送给前端的一帧键鼠状态 |
| `pulses` | 帧内的离散按下事件列表，用于驱动键名气泡与敲键动作 |
| preview 模式 | 前端在非 Tauri 环境下的自带演示模式，可用于核对画面 |

### 12.3 本文档的验证边界

- **已验证**：§2 全部结论，均来自对 v0.2.41 macOS-arm64 与 Windows-x64 两个安装包的静态解剖（`7z`、`file`、`strings`、`Info.plist`、brotli 解压 14/14 成功且两平台字节级一致、图标 PNG 逐条目解析与 IHDR 校验、JS 契约静态解析、工具链 `command -v` 与 `pkg-config`、`apt-cache policy`）。
- **未验证**：① 前端在真实 Tauri 窗口内的运行效果（需 T1）；② XInput2 与 libinput 的实际事件质量；③ 命中区在 X11 与 Wayland 下的实际表现；④ 上游 Gitee 镜像可用性；⑤ `Windows7-x64-setup.exe`（149 MB）是否含 Win7 专属资源；⑥ 自动重复是否产生 `pulses`；⑦ Windows 版 Rust 侧实现细节（仅确认前端资产与图标，未逆向其 Win32 输入代码）；⑧ 更新验签方案已破解（§2.5），尚未在实现中验证下载与安装链路。
- **未执行**：未修改任何仓库文件，未执行被逆向的二进制，未安装任何软件，未做任何实机验证。
- **历史经验**：已检索 OpenViking，命中 KWin 输入链与 Wayland 约束相关记录（Wayland 不能用 xdotool 或 wtype 冒充原生输入、deepin fake-input opcode 差异等）。这些属于**输入注入**方向结论，**监听**方向需另行验证，不得直接套用。
- **经验沉淀**：资产提取方法、契约清单、验签公钥尚未写入 OpenViking，待方案确认后一并沉淀。
- **独立审查**：未进行（尚无代码变更）。
