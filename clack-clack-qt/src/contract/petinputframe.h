#pragma once

#include <QJsonObject>
#include <QPoint>
#include <QString>
#include <QStringList>

/**
 * @brief 一次按键或鼠标键的离散按下事件。
 *
 * atMs 必须是 epoch 毫秒（与前端 Date.now() 同源），否则前端的
 * 「o - atMs < 1000」气泡判定会失效。
 */
struct PetPulse
{
    qint64 id = 0;
    QString code;
    qint64 atMs = 0;
};

/**
 * @brief pet-input 帧，字段与前端 receive() 读取的一致。
 *
 * 帧结构来源：前端 preview 桥 At::frame() 与 index 侧 receive()。
 * mouseDelta 为可选项，前端在缺少绝对坐标时才使用，本实现不发送。
 */
struct PetInputFrame
{
    qint64 seq = 0;
    QString inputLayout = QStringLiteral("us");
    bool privacy = false;
    bool systemPrivacy = false;
    bool paused = false;
    bool capsLock = false;
    bool typingActive = false;

    bool listenerSupported = true;
    bool listenerRunning = false;
    bool inputMonitoring = false;
    bool accessibility = false;

    QStringList keys;
    QStringList buttons;
    QList<PetPulse> pulses;

    // -10000 表示坐标未知，前端据此跳过鼠标跟随。
    QPoint cursor = QPoint(-10000, -10000);

    /**
     * @brief 序列化为前端期望的 JSON 帧。
     */
    QJsonObject toJson() const;
};
