#!/usr/bin/env python3
"""从 macOS 的 icon.icns 提取内嵌 PNG 图标。

用法:
    python3 extract_icons.py <icon.icns 路径> <输出目录>

说明:
    ICNS 容器由若干条目组成, 每个条目为 4 字节类型加 4 字节大端长度。
    条目体以 PNG 魔数开头时即为 PNG, 按 IHDR 中的宽高命名写出。
    本脚本只读取目标文件, 不执行它。
"""
import pathlib
import struct
import sys

SRC = sys.argv[1] if len(sys.argv) > 1 else "icon.icns"
OUT = sys.argv[2] if len(sys.argv) > 2 else "icons"

ic = pathlib.Path(SRC).read_bytes()
out = pathlib.Path(OUT)
out.mkdir(parents=True, exist_ok=True)

pos = 8
written = {}
while pos + 8 <= len(ic):
    length = struct.unpack(">I", ic[pos + 4:pos + 8])[0]
    body = ic[pos + 8:pos + 8 + length - 8]
    if body.startswith(b"\x89PNG"):
        width, height = struct.unpack(">II", body[16:24])
        name = f"icon_{width}x{height}.png"
        # 同一尺寸可能重复出现, 只保留首次
        if name not in written:
            (out / name).write_bytes(body)
            written[name] = len(body)
    pos += length

if not written:
    sys.exit("未提取到任何 PNG 图标, 请确认输入文件是否为 ICNS 容器")

for name, size in sorted(written.items()):
    print(f"{size:>9}  {name}")

print(f"\n共 {len(written)} 个图标")
