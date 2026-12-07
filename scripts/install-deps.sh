#!/usr/bin/env bash
# Clack Clack Linux 环境安装脚本
# 需要 sudo 密码与网络。由使用者手动执行，不在 Agent 会话内自动运行。
set -euo pipefail

if ! command -v cargo >/dev/null 2>&1; then
  echo "==> 安装 Rust 工具链"
  curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y
fi
# shellcheck disable=SC1091
source "$HOME/.cargo/env"
rustc --version
cargo --version

echo "==> 安装 Tauri 与输入层系统依赖"
sudo apt update
sudo apt install -y \
  libwebkit2gtk-4.1-dev \
  libjavascriptcoregtk-4.1-dev \
  libsoup-3.0-dev \
  libgtk-3-dev \
  libayatana-appindicator3-dev \
  librsvg2-dev \
  build-essential pkg-config libssl-dev \
  libxi-dev libxcb1-dev libx11-dev libxtst-dev \
  libinput-dev libxkbcommon-dev libxkbcommon-x11-dev libudev-dev

# 可选：XRecord 方案才需要，缺失不阻塞主链路
sudo apt install -y libxcb-record-dev || echo "提示: libxcb-record-dev 不可用，改用 XInput2 Raw"

echo "==> 安装 Tauri CLI"
if ! command -v cargo-tauri >/dev/null 2>&1; then
  cargo install tauri-cli --version "^2" --locked
fi

echo "==> 校验"
pkg-config --exists webkit2gtk-4.1 && echo "webkit2gtk-4.1 OK"
pkg-config --exists xi && echo "xi OK"
pkg-config --exists xcb && echo "xcb OK"
pkg-config --exists libinput && echo "libinput OK"
pkg-config --exists xkbcommon && echo "xkbcommon OK"
cargo tauri --version
echo "完成"
