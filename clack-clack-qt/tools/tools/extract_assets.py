#!/usr/bin/env python3
"""从 Clack Clack 可执行文件提取内嵌前端资产。

用法:
    python3 extract_assets.py <可执行文件路径> <输出目录>

说明:
    Tauri 2 把前端资产以 brotli 压缩后内嵌, 资源名以明文存放,
    压缩流紧随资源名之后。本脚本扫描候选资源名并尝试解压,
    解压成功即写出文件, 保持原始相对路径, 并打印 sha256 供核对。

依赖:
    Python 3 与系统 libbrotlidec.so.1。本脚本只读取目标文件, 不执行它。
"""
import ctypes
import hashlib
import os
import re
import sys

BIN = sys.argv[1] if len(sys.argv) > 1 else "clack-clack"
OUT = sys.argv[2] if len(sys.argv) > 2 else "frontend"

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
    relative = name.lstrip("/")
    target = os.path.join(OUT, relative)
    os.makedirs(os.path.dirname(target) or ".", exist_ok=True)
    with open(target, "wb") as handle:
        handle.write(blob)
    digest = hashlib.sha256(blob).hexdigest()
    print(f"{len(blob):>9}  {digest}  {relative}")

print(f"\n共 {len(found)} 个资产, 合计 {sum(len(b) for b in found.values())} 字节")
