#!/usr/bin/env python3
"""提取 Clack Clack 应用图标。

用法:
    python3 extract_icons.py <macOS icon.icns 路径> <Windows clack-clack.exe 路径> <输出目录>

说明:
    macOS: 按 ICNS 容器逐条目解析, 体以 PNG 魔数开头的直接写出。
    Windows: 扫描 PE 内的 PNG 魔数并校验首个 chunk 为 IHDR,
             排除签名表等误报。

    本脚本只做静态读取, 不执行目标二进制。
"""
import hashlib
import pathlib
import struct
import sys

PNG_MAGIC = b"\x89PNG\r\n\x1a\n"


def png_size(blob):
    if not blob.startswith(PNG_MAGIC) or blob[12:16] != b"IHDR":
        return None
    return struct.unpack(">II", blob[16:24])


def png_slice(data, start):
    """按 chunk 链截取完整 PNG, 以 IEND 结束, 避免把后续数据一并写出。"""
    pos = start + 8
    while pos + 12 <= len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        chunk_type = data[pos + 4:pos + 8]
        pos += 12 + length
        if chunk_type == b"IEND":
            return data[start:pos]
    return None


def emit(out_dir, blob, source):
    size = png_size(blob)
    if size is None:
        return None
    width, height = size
    if width != height:
        return None
    target = out_dir / f"{width}x{height}.png"
    if target.exists() and target.read_bytes() == blob:
        return target
    target.write_bytes(blob)
    print(f"{len(blob):>8}  {hashlib.sha256(blob).hexdigest()}  {width}x{height}  {source}")
    return target


def extract_icns(path, out_dir):
    data = pathlib.Path(path).read_bytes()
    pos = 8
    count = 0
    while pos + 8 <= len(data):
        length = struct.unpack(">I", data[pos + 4:pos + 8])[0]
        if length < 8 or pos + length > len(data):
            raise SystemExit(f"ICNS 条目长度异常: pos={pos} length={length}")
        body = data[pos + 8:pos + length]
        if body.startswith(PNG_MAGIC):
            if emit(out_dir, body, f"icns:{data[pos:pos + 4].decode('ascii', 'replace')}"):
                count += 1
        pos += length
    return count


def extract_pe_pngs(path, out_dir):
    data = pathlib.Path(path).read_bytes()
    pieces = []
    start = 0
    while True:
        index = data.find(PNG_MAGIC, start)
        if index < 0:
            break
        pieces.append((index, data[index:]))
        start = index + len(PNG_MAGIC)
    count = 0
    for index, _ in pieces:
        blob = png_slice(data, index)
        if blob is None or png_size(blob) is None:
            continue
        if emit(out_dir, blob, f"exe:{index}"):
            count += 1
    return count


def main():
    if len(sys.argv) != 4:
        raise SystemExit(__doc__)
    icns, exe, out = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3])
    mac_dir = out / "macos"
    win_dir = out / "windows"
    mac_dir.mkdir(parents=True, exist_ok=True)
    win_dir.mkdir(parents=True, exist_ok=True)
    mac_count = extract_icns(icns, mac_dir)
    win_count = extract_pe_pngs(exe, win_dir)

    # 合并为 Linux 使用的尺寸覆盖: 同一尺寸优先保留 macOS 条目。
    for path in sorted(win_dir.glob("*.png")):
        (out / path.name).write_bytes(path.read_bytes())
    for path in sorted(mac_dir.glob("*.png")):
        (out / path.name).write_bytes(path.read_bytes())

    files = sorted(out.glob("*.png"), key=lambda p: int(p.stem.split("x")[0]))
    print(f"\nmacOS 条目 {mac_count} 个, Windows 条目 {win_count} 个, 合并后 {len(files)} 个尺寸:")
    for path in files:
        print(f"  {path.name:>12}  {path.stat().st_size:>7}  {hashlib.sha256(path.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
