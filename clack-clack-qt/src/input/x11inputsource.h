#pragma once

#include "input/inputsource.h"

#include <QHash>
#include <QMutex>
#include <QPoint>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <thread>

/**
 * @brief 基于 XInput2 原始事件的全局键鼠采集。
 *
 * 在独立线程里用独立的 Xlib 连接监听根窗口的 RawKey/RawButton/RawMotion 事件，
 * 不依赖 Qt 的事件循环，也不注入任何输入。连接断开后会自动重连。
 *
 * 键码换算：X keycode 减 8 得到 evdev 键码，再查 DomCodes 表得到 DOM code。
 *
 * 自动重复：X 服务器对按住不放的键会成对产生释放与按下，本实现不做特殊处理，
 * 因此每次重复都会产生一次 pulse，与原版「按住会持续敲键」的表现一致。
 *
 * 头文件不包含 X11 头：X11 的宏（None、Status、Bool 等）会污染后续包含的 Qt 头。
 * 因此涉及 X11 类型的参数一律用 void 指针，在实现文件里转换。
 */
class X11InputSource : public InputSource
{
    Q_OBJECT

public:
    explicit X11InputSource(QObject *parent = nullptr);
    ~X11InputSource() override;

    bool start() override;
    void stop() override;
    bool running() const override;
    QString layoutId() const override;
    PetInputFrame frame() const override;
    void clearPulses() override;
    bool hasPendingChanges() const override;
    void setWindowGeometry(const QPointF &position, double scale, bool valid) override;

private:
    bool runLoop();
    void handleRawEvent(void *display, const void *rawEvent);
    void handleKey(int keycode, bool pressed);
    void handleButton(int detail, bool pressed);
    void updateCursor(void *display);
    void updateCapsLock(void *display);
    QString readLayoutName(void *display);

    std::thread m_thread;
    std::atomic_bool m_stop{false};
    std::atomic_bool m_running{false};

    mutable QMutex m_mutex;
    PetInputFrame m_frame;
    QPoint m_rootCursor = QPoint(-10000, -10000);
    QPointF m_windowPosition;
    double m_windowScale = 1.0;
    bool m_geometryValid = false;

    QList<PetPulse> m_pulses;
    QSet<int> m_downKeycodes;
    QSet<QString> m_downButtons;
    qint64 m_nextPulseId = 1;
    qint64 m_lastKeyPressMs = 0;
    bool m_dirty = false;
    bool m_warnedUnmapped = false;
    int m_debugKeyCount = 0;
    int m_debugButtonCount = 0;
    QString m_layoutId = QStringLiteral("us");
};
