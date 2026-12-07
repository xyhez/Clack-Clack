#pragma once

#include <functional>
#include <string>

/**
 * @brief StatusNotifierItem 托盘封装的最小接口。
 *
 * 本文件与实现都不包含任何 Qt 头：GTK 头会与 Qt 的 signals/slots 关键字冲突，
 * 因此把 GTK 隔离在这里，由 Tray 通过回调与定时泵接入。
 */
namespace AppIndicatorTray {

/**
 * @brief 菜单项回调。
 */
struct Callbacks
{
    std::function<void()> toggle;
    std::function<void()> openSettings;
    std::function<void()> resetPosition;
    std::function<void()> quit;
};

/**
 * @brief 初始化 GTK 并注册托盘图标与菜单。
 * @param iconName 图标主题名。
 * @param tooltip  提示文本。
 * @param callbacks 菜单项回调。
 * @return 成功返回 true。
 */
bool init(const std::string &iconName, const std::string &tooltip, const Callbacks &callbacks);

/**
 * @brief 处理一轮待处理的 GTK 事件（不阻塞）。
 */
void pump();

} // namespace AppIndicatorTray
