#!/usr/bin/env python3
"""从 Chromium 的 dom_code_data.inc 生成 evdev 到 DOM code 的映射表头文件。

用法:
    python3 gen_domcodes.py <dom_code_data.inc> <输出头文件>

数据来源:
    Chromium ui/events/keycodes/dom/dom_code_data.inc（BSD 许可）。
    该文件的 DOM_CODE 宏列为 usb, evdev, xkb, win, mac, code, enum。
    只保留 evdev 非 0 且 code 非 NULL 的条目。
"""
import pathlib
import re
import sys

SRC = sys.argv[1] if len(sys.argv) > 1 else "tools/dom_code_data.inc"
OUT = sys.argv[2] if len(sys.argv) > 2 else "src/input/domcodes.h"

PATTERN = re.compile(
    r'DOM_CODE\(\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,'
    r'\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(NULL|"[^"]*")\s*,\s*([A-Z0-9_]+)\s*\)')

source = pathlib.Path(SRC).read_text(encoding="utf-8")

entries = []
for match in PATTERN.finditer(source):
    evdev = int(match.group(2), 16)
    code = match.group(6)
    if evdev == 0 or code == "NULL":
        continue
    entries.append((evdev, code.strip('"')))

entries.sort()

seen = {}
for evdev, code in entries:
    if evdev in seen:
        sys.exit(f"evdev {evdev} 重复: {seen[evdev]} 与 {code}")
    seen[evdev] = code

lines = []
lines.append("// 由 tools/gen_domcodes.py 生成，请勿手改。")
lines.append("//")
lines.append("// 数据来源：Chromium ui/events/keycodes/dom/dom_code_data.inc（BSD 许可）。")
lines.append("// 只保留 evdev 非 0 且 code 非 NULL 的条目，共 %d 条。" % len(entries))
lines.append("")
lines.append("#pragma once")
lines.append("")
lines.append("#include <cstdint>")
lines.append("")
lines.append("namespace DomCodes {")
lines.append("")
lines.append("struct Entry")
lines.append("{")
lines.append("    std::uint16_t evdev;")
lines.append("    const char *code;")
lines.append("};")
lines.append("")
lines.append("inline constexpr Entry kTable[] = {")
for evdev, code in entries:
    lines.append('    {%d, "%s"},' % (evdev, code))
lines.append("};")
lines.append("")
lines.append("/**")
lines.append(" * @brief 按 evdev 键码查 DOM code。")
lines.append(" * @return 未收录时返回 nullptr。")
lines.append(" */")
lines.append("inline const char *codeForEvdev(std::uint16_t evdev)")
lines.append("{")
lines.append("    for (const Entry &entry : kTable) {")
lines.append("        if (entry.evdev == evdev) {")
lines.append("            return entry.code;")
lines.append("        }")
lines.append("    }")
lines.append("    return nullptr;")
lines.append("}")
lines.append("")
lines.append("} // namespace DomCodes")
lines.append("")

pathlib.Path(OUT).write_text("\n".join(lines), encoding="utf-8")
print("已生成 %s，共 %d 条映射" % (OUT, len(entries)))
