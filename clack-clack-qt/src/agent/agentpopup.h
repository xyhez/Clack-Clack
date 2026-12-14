#pragma once

#include "agent/agenttypes.h"

#include <QColor>
#include <QQueue>
#include <QRect>
#include <QTimer>
#include <QWidget>

class QLabel;

namespace Agent {

/**
 * @brief 会话状态气泡。
 *
 * 贴在桌宠右侧的聊天气泡：无边框、半透明背景、左侧带指向小猫的小尾巴，
 * 标题下方是最多两行回复摘要，再下面是状态与耗时；显示 5 秒后自动消失。
 * 气泡深浅跟随系统配色。点击后通知调用方打开对应会话。
 */
class Popup : public QWidget
{
    Q_OBJECT

public:
    explicit Popup(QWidget *parent = nullptr);

    /**
     * @brief 追加一条提醒。
     * @param transition 状态跃迁。
     * @param anchor     桌宠窗口的全局几何，用于定位。
     */
    void enqueue(const Transition &transition, const QRect &anchor);

signals:
    /**
     * @brief 用户点击了气泡。
     */
    void activated(const QString &sessionID);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    struct Item
    {
        Transition transition;
        QRect anchor;
    };

    void showNext();
    void resizeBubble();
    void reposition(const QRect &anchor);
    void hideAndContinue();
    void applyTheme();

    static QString statusText(Status status);
    static QString detailText(const Transition &transition);

    QLabel *m_title = nullptr;
    QLabel *m_body = nullptr;
    QLabel *m_detail = nullptr;
    QTimer m_timer;
    QQueue<Item> m_queue;
    QString m_sessionID;
    Status m_status = Status::Idle;
    QRect m_anchor;
    QColor m_fill;
    QColor m_border;
    QColor m_titleColor;
    QColor m_bodyColor;
    QColor m_detailColor;
    int m_shadowAlpha = 28;
    bool m_tailOnLeft = true;
    bool m_showing = false;
};

} // namespace Agent
