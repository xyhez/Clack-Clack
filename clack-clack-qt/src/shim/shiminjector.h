#pragma once

#include <QString>

/**
 * @brief 读取并拼接注入脚本。
 *
 * 注入内容为 Qt 的 qwebchannel.js 加本项目的 clack-shim.js，两者都以
 * DocumentCreation 阶段注入，保证早于前端自身脚本执行。
 */
class ShimInjector
{
public:
    /**
     * @brief 从指定目录读取两个脚本并拼接。
     * @param shimDir 含 qwebchannel.js 与 clack-shim.js 的目录。
     * @param label   注入给前端的窗口 label，主窗口为 main，设置窗口为 settings。
     * @return 拼接后的脚本源码；任一文件缺失或为空时返回空字符串。
     */
    static QString loadScript(const QString &shimDir, const QString &label);
};
