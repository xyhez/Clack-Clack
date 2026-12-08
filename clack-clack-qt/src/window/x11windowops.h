#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QRegion>
#include <QString>
#include <QtGlobal>

/**
 * @brief X11 窗口级操作：输入形状、粘滞工作区、几何、全屏与应用枚举。
 *
 * 头文件不包含 X11 头，避免其宏污染 Qt 头；实现文件里在 Qt 头之后包含。
 * 所有接口在非 X11 平台或取不到显示连接时返回失败或空结果。
 */
class X11WindowOps
{
public:
    /**
     * @brief 是否可用（当前是否为 X11 会话且能取到显示连接）。
     */
    static bool available();

    /**
     * @brief 读取窗口的物理几何。
     * @param windowId 窗口原生 id。
     * @param x        输出：物理左上角 x。
     * @param y        输出：物理左上角 y。
     * @param width    输出：物理宽度。
     * @param height   输出：物理高度。
     */
    static bool windowGeometry(quintptr windowId, double *x, double *y, double *width, double *height);

    /**
     * @brief 把窗口的输入形状设为给定区域，区域外点击穿透到下层窗口。
     * @param windowId 窗口的原生 id。
     * @param region   设备像素坐标系下的区域；空区域表示整窗穿透。
     */
    static bool setInputRegion(quintptr windowId, const QRegion &region);

    /**
     * @brief 设置或取消「在所有工作区显示」。
     */
    static bool setSticky(quintptr windowId, bool sticky);

    /**
     * @brief 把窗口类型整体替换为单个 EWMH 类型原子。
     * @param windowId 窗口原生 id。
     * @param typeName 例如 _NET_WM_WINDOW_TYPE_TOOLBAR。
     */
    static bool setWindowType(quintptr windowId, const char *typeName);

    /**
     * @brief 读取指针在根窗口坐标系下的位置（物理像素）。
     * @param x 输出：根坐标 x。
     * @param y 输出：根坐标 y。
     */
    static bool pointerPosition(int *x, int *y);

    /**
     * @brief 把窗口移动到根窗口坐标系下的指定位置（物理像素）。
     * @param windowId 窗口原生 id。
     * @param x        目标左上角 x。
     * @param y        目标左上角 y。
     */
    static bool moveWindow(quintptr windowId, int x, int y);

    /**
     * @brief 当前活动窗口的应用信息；无活动窗口或属于本进程时返回空对象。
     */
    static QJsonObject activeApp();

    /**
     * @brief 当前活动窗口若处于全屏，返回其应用信息，否则返回空对象。
     */
    static QJsonObject activeFullscreenApp();

    /**
     * @brief 枚举可见的普通应用窗口。
     */
    static QJsonArray listRunningApps();
};
