#pragma once

#include "contract/petinputframe.h"

#include <QObject>
#include <QPointF>
#include <QString>

/**
 * @brief 全局键鼠输入源抽象。
 *
 * 实现方负责采集全局输入并维护当前状态；帧的 privacy、paused 与 typingActive
 * 会在推送前由 Bridge 按设置覆盖。
 *
 * 前端期望的 cursor 是窗口内 CSS 坐标（stage-local），因此实现方需要用
 * setWindowGeometry() 提供的窗口几何把根窗口坐标换算过去。
 */
class InputSource : public QObject
{
    Q_OBJECT

public:
    explicit InputSource(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

    ~InputSource() override = default;

    /**
     * @brief 启动采集。
     * @return 成功返回 true。
     */
    virtual bool start() = 0;

    /**
     * @brief 停止采集并回收线程。
     */
    virtual void stop() = 0;

    /**
     * @brief 采集是否正在运行。
     */
    virtual bool running() const = 0;

    /**
     * @brief 当前键盘布局标识，取值为 us/gb/fr/de/ja/ko/ru/es/uk。
     */
    virtual QString layoutId() const = 0;

    /**
     * @brief 当前状态帧，含尚未推送的 pulses。
     */
    virtual PetInputFrame frame() const = 0;

    /**
     * @brief 清空已推送的 pulses 与脏标记。
     */
    virtual void clearPulses() = 0;

    /**
     * @brief 自上次清空以来状态是否变化。
     */
    virtual bool hasPendingChanges() const = 0;

    /**
     * @brief 记录窗口几何，用于把根窗口坐标换算成窗口内 CSS 坐标。
     * @param position 窗口物理左上角。
     * @param scale    物理像素与 CSS 像素的比值。
     * @param valid    几何是否已校准。
     */
    virtual void setWindowGeometry(const QPointF &position, double scale, bool valid) = 0;

signals:
    /**
     * @brief 状态发生变化，调用方应尽快推送一帧。
     */
    void stateChanged();
};
