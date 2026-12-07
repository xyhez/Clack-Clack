# Clack Clack Qt 版 TODO 清单

> 状态标记：✅ 已实现并验证 / ⚠️ 已实现但未验证 / ❌ 未实现
>
> 最后更新：2026-12-07
>
> 适用范围：`clack-clack-qt/`（Qt 6 + C++ 复刻工程，Linux 主平台，Windows 为增量目标）

## 一、未实现功能（❌）

### 1. Wayland 输入后端

| 项 | 内容 |
| --- | --- |
| 现状 | 只有 X11 实现（`src/input/x11inputsource.cpp`，XInput2 Raw 事件 + `XQueryPointer`） |
| 影响 | **Wayland 会话下完全没有键鼠同步**，桌宠只剩静态画面 |
| 方案 | 新增 `WaylandInputSource`：libinput 直读 `/dev/input`（需 `input` 组权限与 udev 规则）+ xkbcommon 取布局与大小写 |
| 涉及文件 | `src/input/waylandinputsource.{h,cpp}`、`src/main.cpp`（按会话类型选择输入源）、`CMakeLists.txt`（`pkg_check_modules(LIBINPUT ...)`） |
| 验收 | Wayland 会话下敲键、移动鼠标、滚轮、鼠标侧键均能驱动桌宠；权限不足时前端给出与原版同风格的引导文案 |

### 2. Windows 窗口层（命中区穿透、全屏隐藏）

| 项 | 内容 |
| --- | --- |
| 现状 | `src/window/x11windowops.cpp` 在非 Windows 平台只返回失败或空结果（桩实现） |
| 影响 | Windows 上点击穿透失效、全屏自动隐藏失效；置顶与跨工作区语义也不适用 |
| 方案 | 新增 `Win32WindowOps`：`SetWindowRgn` / 分层窗口实现输入区域；前台窗口矩形与全屏判定；`SetWindowPos` 置顶 |
| 涉及文件 | `src/window/win32windowops.{h,cpp}`、`src/window/petwindow.cpp`（按平台选择窗口操作） |
| 验收 | Windows 上猫身可点、猫外点击穿透到下层应用；全屏应用出现时桌宠自动隐藏，退出后恢复 |

### 3. 托盘左键切换显示 / 隐藏（自实现 SNI）

| 项 | 内容 |
| --- | --- |
| 现状 | 托盘走 libayatana-appindicator（StatusNotifierItem），菜单已验证可用（显示/隐藏、设置…、重置位置、退出） |
| 影响 | AppIndicator 不区分左右键，**点击托盘图标只能弹菜单**；且不导出 `IconPixmap`，图标依赖宿主主题查找 |
| 方案 | 用 QtDBus 自实现 `org.kde.StatusNotifierItem` + `com.canonical.dbusmenu`，提供 `Activate`（左键切换）、`SecondaryActivate`、`IconPixmap`（原始 ARGB） |
| 涉及文件 | `src/app/sniitem.{h,cpp}`、`src/app/dbusmenu.{h,cpp}`、`src/app/tray.cpp` |
| 验收 | 左键切换显示/隐藏、右键弹菜单；图标在任何宿主都能渲染，不依赖图标主题 |

## 二、已实现但未验证（⚠️）

| # | 项 | 未验证原因 | 验收方式 |
| --- | --- | --- | --- |
| 1 | **Windows 输入层**（`src/input/windowsinputsource.cpp`，Raw Input + 155 条扫描码映射） | 本机无 Windows 环境与 Qt Windows 工具链，**一行未编译未运行** | 在 Windows 上用 Qt 6.8（含 WebEngine）构建，验证按键、鼠标、滚轮、布局与大小写 |
| 2 | Windows 托盘（`QSystemTrayIcon`）与注册表 `Run` 自启 | 同上 | Windows 上验证托盘菜单与开机自启 |
| 3 | 命中区穿透 / 拖拽 / 全屏隐藏的实际交互 | 已实现（XShape 输入形状、`startSystemMove` + 手动回退、EWMH 全屏判定），但需实机操作确认 | 在猫身上点击有反应；猫外点击穿透；按住猫可拖动；全屏应用出现时隐藏 |
| 4 | 更新下载、取消与 sha256 校验 | 上游清单无 Linux 资产，`check_update` 恒为 `available:false`，下载链路无对象可测 | 自建含 Linux 资产的清单，验证下载、进度、取消、校验失败阻断 |
| 5 | deb 安装后运行 | 已打包（`build/clack-clack-qt-0.2.41-Linux.deb`，819 KB，关键路径已核验），未安装 | `sudo apt reinstall ./clack-clack-qt-0.2.41-Linux.deb` 后从启动器或 `/usr/bin/clack-clack-qt` 启动 |
| 6 | 音频实际发声 | 已放开 Chromium 自动播放策略，AudioContext 警告消失，但未确认真的出声 | 敲键与移动鼠标时确认键盘轴体声、鼠标声与对峙配音 |
| 7 | `platform:"linux"` 下的键名标签 | 前端只实现 macos / windows 两套键位标签表，Linux 走通用路径 | 逐键核对键位显示与原版一致（重点：Meta、Alt、Ctrl、Enter、Backspace） |

## 三、已知风险与待确认

| # | 风险 | 说明 | 建议 |
| --- | --- | --- | --- |
| 1 | **两套实现共用设置文件** | Qt 版与 Tauri 版都读写 `~/.config/clack-clack/settings.json`，同时运行会互相覆盖（实测 `breed` 在多个值间跳变） | 避免同时运行两个实例；或为 Qt 版改用独立路径 |
| 2 | **设置页加载时主动写设置** | 观察到加载后写入 `scale` 与 `breed`，可能覆盖用户取值 | 确认是否为原版行为；若不是，定位前端触发点 |
| 3 | **提取资产的许可** | `frontend/` 与 `resources/icons/` 提取自官方 v0.2.41 安装包，上游仓库 `license: null` | 公开分发前自行确认授权；`src/shim/qwebchannel.js` 为 Qt LGPL、`tools/dom_code_data.inc` 为 Chromium BSD，许可清晰 |
| 4 | **上游清单无 Linux 资产** | 更新检查永远返回 `available:false` | 自建清单并在 `src/updater/updater.cpp` 增加来源 |
| 5 | **SSH 推送不稳定** | 直连 SSH 握手偶发卡死，需带 `ConnectTimeout` 与 `ServerAliveInterval` 才稳定 | 推送时使用 `GIT_SSH_COMMAND="ssh -o ConnectTimeout=15 -o ServerAliveInterval=10"` |

## 四、已闭环（✅）

| 模块 | 验证证据 |
| --- | --- |
| T0 前端资产与图标 | 20 个文件 sha256 与方案文档逐项一致 |
| T1 Qt 骨架 + 自定义 scheme + 透明窗口 | 透明探针页验证窗口透明；`viewport 564x480`、`preview false` |
| T2 Tauri IPC 垫片 + 契约 + 设置持久化 | 22 个 command、4 个 event、`pet-input` 帧；前端错误 0 条 |
| T3 插件命令子集 | 未实现的 `plugin:*` 命令 0 条 |
| T4 X11 输入层 | 真实键盘（`KeyN`/`KeyS`/`Backspace` 等）与鼠标键、滚轮均捕获，DOM code 映射正确，`seq` 递增 |
| T6 托盘 / 自启 / 单实例 | SNI 项经 `busctl` 验证（Id、IconName、Status、Menu 与 4 项菜单）；第二实例退出码 0 |
| T7 更新检查 | 真实上游清单 + ed25519 验签通过（`Signature Verified Successfully`），版本比较正确 |
| 设置窗口 | 900×680，独立 Bridge + 按窗口注入 shim label，`panel-status` 推送正常 |
| deb 打包 | 819 KB，`/usr/bin`、`/usr/share/clack-clack-qt/{frontend,shim}`、`.desktop`、6 个尺寸图标均已核验 |

## 五、建议实施顺序

1. **实机确认三项交互**（命中区穿透、拖拽、全屏隐藏）—— 成本最低，且是「可验收」的唯一阻塞项。
2. **Wayland 输入后端** —— deepin 25 默认会话可能是 Wayland，这是最大的功能性缺口。
3. **自实现 SNI** —— 一次解决「托盘左键切换」与「图标渲染可靠性」两个问题。
4. **Windows 窗口层 + 在 Windows 上编译验证** —— 输入层已就位，补齐窗口层后才能真正运行。
5. **Windows 打包** —— 需 Qt 6 + WebEngine + `windeployqt`（随包 Chromium 约 200 至 300 MB）。
