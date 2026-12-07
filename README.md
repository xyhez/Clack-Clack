# Clack Clack Linux

Clack Clack（键鼠同步桌宠）的 Linux 实现。前端资产原样复用上游 v0.2.41 的提取产物，后端用 Tauri 2 + Rust 重写。

## 来源与许可

- 前端资产与图标提取自上游发布包：
  - macOS arm64 dmg：`a5b0c013af98cd526744be6d51cdb6951f531192da3982391782084e0db53919`
  - Windows x64 setup：`dedc89f37c45ce0535b5e69c9a5441de91d2a348d219c126c57c66ab408327b4`
- 上游仓库未提供 LICENSE。**本仓库仅供私下使用，不公开发布、不再分发提取资产。**
- 提取脚本只做静态读取，不执行被逆向的二进制。

## 目录

| 路径 | 内容 |
| --- | --- |
| `ui/` | 原样复用的 14 个前端资产（禁止修改） |
| `icons/` | 从 macOS ICNS 与 Windows PE 提取的图标（禁止修改） |
| `scripts/extract_assets.py` | 从 macOS 可执行文件提取前端资产 |
| `scripts/extract_icons.py` | 从 ICNS 与 Windows PE 提取图标 |
| `scripts/verify_assets.py` | 按清单校验全部资产哈希 |
| `assets-manifest.json` | 资产、图标、来源包与期望哈希 |
| `src-tauri/` | Tauri 2 + Rust 后端 |

## 资产校验

```bash
python3 scripts/verify_assets.py
```

期望输出：`OK: 全部资产与图标哈希一致`。

重新提取（需要先准备上游发布包）：

```bash
mkdir -p /tmp/opencode/clack && cd /tmp/opencode/clack
curl -fLO https://github.com/Chingyim/Clack-Clack/releases/download/v0.2.41/Clack-Clack-0.2.41-macOS-arm64.dmg
7z x -y Clack-Clack-0.2.41-macOS-arm64.dmg

cd /path/to/clack-clack-linux
python3 scripts/extract_assets.py "/tmp/opencode/clack/Clack Clack.app/Contents/MacOS/clack-clack" ui
python3 scripts/extract_icons.py "/tmp/opencode/clack/Clack Clack.app/Contents/Resources/icon.icns" /tmp/opencode/clack/win/clack-clack.exe icons
```

Windows 图标需要额外下载 setup 并用 `7z x` 解出 `clack-clack.exe`。

## 构建

```bash
# 首次：安装 Rust、Tauri 依赖与 tauri-cli（需要 sudo）
bash scripts/install-deps.sh

# 开发运行
bash scripts/dev.sh

# 打 deb
bash scripts/build-deb.sh
```

产物：`src-tauri/target/release/bundle/deb/Clack Clack_0.2.41_amd64.deb`

安装/卸载：

```bash
sudo dpkg -i "src-tauri/target/release/bundle/deb/Clack Clack_0.2.41_amd64.deb"
# 启动：应用菜单里的 Clack Clack，或命令行 clack-clack
sudo dpkg -r clack-clack
```

deb 会把 9 个尺寸的图标安装到 `/usr/share/icons/hicolor/<size>x<size>/apps/clack-clack.png`，并安装 `/usr/share/applications/Clack Clack.desktop`。用户设置保留在 `~/.config/clack-clack/settings.json`；如启用过开机自启，卸载前先在设置里关闭，避免残留用户级 autostart 文件。

## 更新检查

- 清单：`https://raw.githubusercontent.com/Chingyim/Clack-Clack/main/latest.json`，失败时回退 Gitee。
- 签名：`latest.json.sig`，Ed25519。公钥以二进制内实际有效值为准：
  `khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=`（方案文档中的字符串多了一个前导 `R`）。
- 验签失败、清单获取失败、下载包 sha256 不符都会阻断更新。
- 上游当前没有 Linux 资产；Linux 端会显示当前版本，不提供下载。若上游未来增加 `linux-x64` 等键，代码会自动识别。

## 实现边界

- 先交付 X11；Wayland（libinput）为增量阶段。
- `present_win7_frame`、`win7Layered`、`systemPrivacy` 在 Linux 恒为不支持/`false`。
- 隐私模式默认关闭。
- 更新检查复用上游 `latest.json` 与 ed25519 公钥；验签失败必须阻断。
