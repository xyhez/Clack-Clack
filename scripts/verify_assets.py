#!/usr/bin/env python3
"""按 assets-manifest.json 校验提取产物。只读，不修改文件。"""
import hashlib
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "assets-manifest.json"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(entry, label):
    path = ROOT / entry["path"]
    if not path.is_file():
        print(f"MISSING  {label}  {entry['path']}")
        return False
    data = path.read_bytes()
    ok = True
    if len(data) != entry["bytes"]:
        print(f"SIZE     {label}  {entry['path']}  {len(data)} != {entry['bytes']}")
        ok = False
    if digest(path) != entry["sha256"]:
        print(f"SHA256   {label}  {entry['path']}  {digest(path)} != {entry['sha256']}")
        ok = False
    return ok


def main():
    manifest = json.loads(MANIFEST.read_text())
    failures = 0
    total_bytes = 0
    for entry in manifest["frontend"]:
        total_bytes += entry["bytes"]
        if not check(entry, "frontend"):
            failures += 1
    for platform, entries in manifest["icons"].items():
        for entry in entries:
            if not check(entry, f"icons/{platform}"):
                failures += 1

    frontend_count = len(manifest["frontend"])
    print(f"frontend: {frontend_count} 个, 合计 {total_bytes} 字节 (期望 14 个 / 993535 字节)")
    if frontend_count != 14:
        print(f"COUNT    frontend 数量 {frontend_count} != 14")
        failures += 1
    if total_bytes != 993535:
        print(f"COUNT    frontend 总字节 {total_bytes} != 993535")
        failures += 1

    print(f"icons: macOS {len(manifest['icons']['macos'])} 个, "
          f"Windows {len(manifest['icons']['windows'])} 个, "
          f"Linux {len(manifest['icons']['linux'])} 个")
    if failures:
        print(f"\nFAILED: {failures} 项不一致")
        return 1
    print("\nOK: 全部资产与图标哈希一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
