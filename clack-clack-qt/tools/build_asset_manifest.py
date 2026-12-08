#!/usr/bin/env python3
"""按目录内容生成资产清单（assets-manifest.json）。

用法：
    tools/build_asset_manifest.py --root <资产目录> --version 3 [--notes "说明"] [--out manifest.json]

清单格式与 src/updater/assetupdater.h 的约定一致：
    {"version": "3", "notes": "...", "files": [{"path": ..., "sha256": ..., "size": ...}]}

path 一律是相对 root 的正斜杠路径；含 ".."、绝对路径或反斜杠的条目会被拒绝，
因为客户端只接受根目录下的相对路径。
"""

import argparse
import hashlib
import json
import pathlib
import sys

# 下载临时文件与版本状态不参与下发。
EXCLUDED_NAMES = {"assets-state.json", "assets-manifest.json", "assets-manifest.json.sig"}
EXCLUDED_PREFIXES = (".clack-asset-tmp-", ".")


def sha256_of(path: pathlib.Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def is_safe(relative: str) -> bool:
    if not relative or relative.startswith("/") or "\\" in relative or ".." in relative or ":" in relative:
        return False
    return all(part not in ("", ".", "..") for part in relative.split("/"))


def collect(root: pathlib.Path) -> list:
    entries = []
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(root).as_posix()
        if path.name in EXCLUDED_NAMES:
            continue
        if any(part.startswith(EXCLUDED_PREFIXES) for part in relative.split("/")):
            continue
        if not is_safe(relative):
            print(f"跳过非法路径：{relative}", file=sys.stderr)
            continue
        entries.append(
            {
                "path": relative,
                "sha256": sha256_of(path),
                "size": path.stat().st_size,
            }
        )
    return entries


def main() -> int:
    parser = argparse.ArgumentParser(description="生成资产清单")
    parser.add_argument("--root", required=True, help="资产根目录")
    parser.add_argument("--version", required=True, help="清单版本号，点分数字，例如 3 或 0.2.42")
    parser.add_argument("--notes", default="", help="可选说明")
    parser.add_argument("--out", default="-", help="输出文件，缺省写到标准输出")
    args = parser.parse_args()

    root = pathlib.Path(args.root).resolve()
    if not root.is_dir():
        print(f"目录不存在：{root}", file=sys.stderr)
        return 1

    files = collect(root)
    if not files:
        print("目录中没有可下发的文件", file=sys.stderr)
        return 1

    manifest = {"version": args.version, "notes": args.notes, "files": files}
    text = json.dumps(manifest, ensure_ascii=False, indent=2) + "\n"

    if args.out == "-":
        sys.stdout.write(text)
    else:
        pathlib.Path(args.out).write_text(text, encoding="utf-8")
        total = sum(entry["size"] for entry in files)
        print(f"已写入 {args.out}：{len(files)} 个文件，共 {total} 字节", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
