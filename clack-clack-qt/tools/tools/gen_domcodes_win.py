#!/usr/bin/env python3
"""从 Chromium 的 dom_code_data.inc 生成 Windows 扫描码到 DOM code 的映射表头文件。

用法:
    python3 gen_domcodes_win.py <dom_code_data.inc> <输出头文件>

数据来源:
    Chromium ui/events/keycodes/dom/dom_code_data.inc（BSD 许可）。
    该文件的 DOM_CODE 宏列为 usb, evdev, xkb, win, mac, code, enum。
    win 列是 Windows 扫描码，扩展键以 0xE0xx 形式给出，对应 Raw Input 的 RI_KEY_E0。
"""
import pathlib
import re
import sys

SRC = sys.argv[1] if len(sys.argv) > 1 else "tools/dom_code_data.inc"
OUT = sys.argv[2] if len(sys.argv) > 2 else "src/input/domcodes_win.h"

PATTERN = re.compile(
    r'DOM_CODE\(\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,'
    r'\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(NULL|"[^"]*")\s*,\s*([A-Z0-9_]+)\s*\)')

source = pathlib.Path(SRC).read_text(encoding="utf-8")

entries = []
for match in PATTERN.finditer(source):
    win = int(match.group(4), 16)
    code = match.group(6)
    if win == 0 or code == "NULL":
        continue
    entries.append((win, code.strip('"')))

entries.sort()

seen = {}
for win, code in entries:
    if win in seen:
        sys.exit(f"扫描码 0x{win:04X} 重复: {seen[win]} 与 {code}")
    seen[win] = code

lines = []
lines.append("// 由 tools/gen_domcodes_win.py 生成，请勿手改。")
lines.append("//")
lines.append("// 数据来源：Chromium ui/events/keycodes/dom/dom_code_data.inc（BSD 许可）。")
lines.append("// 只保留 win 扫描码非 0 且 code 非 NULL 的条目，共 %d 条。" % len(entries))
lines.append("// 扩展键以 0xE0xx 给出，对应 Raw Input 的 RI_KEY_E0 标志。")
lines.append("")
lines.append("#pragma once")
lines.append("")
lines.append("#include <cstdint>")
lines.append("")
lines.append("namespace DomCodesWin {")
lines.append("")
lines.append("struct Entry")
lines.append("{")
lines.append("    std::uint32_t scan;")
lines.append("    const char *code;")
lines.append("};")
lines.append("")
lines.append("inline constexpr Entry kTable[] = {")
for win, code in entries:
    lines.append('    {0x%04X, "%s"},' % (win, code))
lines.append("};")
lines.append("")
lines.append("/**")
lines.append(" * @brief 按 Windows 扫描码查 DOM code。")
lines.append(" * @param scan 扫描码；扩展键需先或上 0xE000。")
lines.append(" * @return 未收录时返回 nullptr。")
lines.append(" */")
lines.append("inline const char *codeForScan(std::uint32_t scan)")
lines.append("{")
lines.append("    for (const Entry &entry : kTable) {")
lines.append("        if (entry.scan == scan) {")
lines.append("            return entry.code;")
lines.append("        }")
lines.append("    }")
lines.append("    return nullptr;")
lines.append("}")
lines.append("")
lines.append("} // namespace DomCodesWin")
lines.append("")

pathlib.Path(OUT).write_text("\n".join(lines), encoding="utf-8")
print("已生成 %s，共 %d 条映射" % (OUT, len(entries)))
