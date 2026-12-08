#!/usr/bin/env bash
# 用 ed25519 私钥给资产清单签名，产出 <清单>.sig（base64 文本）。
#
# 用法：
#   tools/sign_manifest.sh <清单文件> [私钥路径]
#
# 客户端的验签规则：签名对象是清单原始字节，签名是 64 字节，签名文件为清单地址加 .sig。
# 因此签名必须针对清单的原始字节，不能先做 JSON 规范化或重排。
set -euo pipefail

MANIFEST="${1:-}"
KEY="${2:-$HOME/.config/clack-clack/asset-signing-key.pem}"

if [ -z "$MANIFEST" ] || [ ! -f "$MANIFEST" ]; then
    echo "用法：$0 <清单文件> [私钥路径]" >&2
    exit 1
fi
if [ ! -f "$KEY" ]; then
    echo "私钥不存在：$KEY（先运行 tools/gen_keys.sh）" >&2
    exit 1
fi

TMP_SIG="$(mktemp)"
trap 'rm -f "$TMP_SIG"' EXIT

# -rawin 表示直接对消息签名，不做预哈希；ed25519 必须如此。
openssl pkeyutl -sign -inkey "$KEY" -rawin -in "$MANIFEST" -out "$TMP_SIG"
base64 -w0 "$TMP_SIG" > "$MANIFEST.sig"

echo "已签名：$MANIFEST.sig"
echo "签名长度：$(wc -c < "$TMP_SIG") 字节"
echo "清单 sha256：$(sha256sum "$MANIFEST" | cut -d' ' -f1)"
