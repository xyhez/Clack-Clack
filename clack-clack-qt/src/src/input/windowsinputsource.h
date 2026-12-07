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
 * @brief 基于 Win32 Raw Input 的全局键鼠采集。
 *
 * 在独立线程里创建消息专用窗口并注册 Raw Input 设备（INPUTSINK，不依赖焦点），
 * 通过 WM_INPUT 读取原始键鼠事件。
 *
 * 键码换算：Raw Input 扫描码按 E0 标志扩展后查 DomCodesWin 表得到 DOM code。
 *
 * 自动重复：Raw Input 对按住不放的键只产生重复的 make 事件，本实现每次 make
 * 都产生 pulse，与 X11 实现的「重复产生 pulse」保持一致。
 *
 * 本文件仅在 Windows 上编译；头文件不包含 windows.h，避免其宏污染 Qt 头。
 */
class WindowsInputSource : public InputSource
{
    Q_OBJECT

public:
    explicit WindowsInputSource(QObject *parent = nullptr);
    ~WindowsInputSource() override;

    bool start() override;
    void stop() override;
    bool running() const override;
    QString layoutId() const override;
    PetInputFrame frame() const override;
    void clearPulses() override;
    bool hasPendingChanges() const override;
    void setWindowGeometry(const QPointF &position, double scale, bool valid) override;

private:
    void runLoop();
    void handleRawInput(void *rawInput);
    void handleKey(std::uint32_t scan, bool pressed);
    void handleButton(int detail, bool pressed);
    void handleWheel(bool up);
    void updateCursor();
    void updateCapsLock();
    QString detectLayout() const;

    std::thread m_thread;
    std::atomic_bool m_stop{false};
    std::atomic_bool m_running{false};
    void *m_window = nullptr;

    mutable QMutex m_mutex;
    PetInputFrame m_frame;
    QPoint m_rootCursor = QPoint(-10000, -10000);
    QPointF m_windowPosition;
    double m_windowScale = 1.0;
    bool m_geometryValid = false;

    QList<PetPulse> m_pulses;
    QSet<std::uint32_t> m_downScans;
    QSet<QString> m_downButtons;
    qint64 m_nextPulseId = 1;
    qint64 m_lastKeyPressMs = 0;
    bool m_dirty = false;
    bool m_warnedUnmapped = false;
    int m_debugKeyCount = 0;
    int m_debugButtonCount = 0;
    QString m_layoutId = QStringLiteral("us");
};
