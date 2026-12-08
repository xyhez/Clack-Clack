#!/usr/bin/env bash
# 生成资产通道专用的 ed25519 密钥对。
#
# 用法：
#   tools/gen_keys.sh [输出目录]
#
# 默认输出到 ~/.config/clack-clack/：
#   asset-signing-key.pem  私钥（权限 600，绝不能进仓库）
#   asset-signing-pub.pem  公钥（PEM）
#
# 客户端内置的是公钥的 base64 原始 32 字节，脚本最后会打印该值，
# 需要填进 src/updater/assetupdater.cpp 的 kDefaultPublicKeyBase64。
set -euo pipefail

OUT_DIR="${1:-$HOME/.config/clack-clack}"
mkdir -p "$OUT_DIR"

KEY="$OUT_DIR/asset-signing-key.pem"
PUB="$OUT_DIR/asset-signing-pub.pem"

if [ -f "$KEY" ]; then
    echo "已存在私钥：$KEY（如需重新生成请先自行移走）"
else
    openssl genpkey -algorithm ed25519 -out "$KEY"
    chmod 600 "$KEY"
    echo "已生成私钥：$KEY"
fi

openssl pkey -in "$KEY" -pubout -out "$PUB"
echo "已导出公钥：$PUB"

echo
echo "客户端内置公钥（base64 原始 32 字节）："
openssl pkey -in "$KEY" -pubout -outform DER | tail -c 32 | base64 -w0
echo
