#!/usr/bin/env bash
# 构建并运行（开发调试）
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -f "$HOME/.cargo/env" ]; then
  # shellcheck disable=SC1091
  . "$HOME/.cargo/env"
fi
exec cargo run --manifest-path src-tauri/Cargo.toml
