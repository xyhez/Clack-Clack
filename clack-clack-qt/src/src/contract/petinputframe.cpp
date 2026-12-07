#include "contract/petinputframe.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>

QJsonObject PetInputFrame::toJson() const
{
    QJsonArray keysArray;
    for (const QString &key : keys) {
        keysArray.append(key);
    }

    QJsonArray buttonsArray;
    for (const QString &button : buttons) {
        buttonsArray.append(button);
    }

    QJsonArray pulsesArray;
    for (const PetPulse &pulse : pulses) {
        QJsonObject item;
        item.insert(QStringLiteral("id"), pulse.id);
        item.insert(QStringLiteral("code"), pulse.code);
        item.insert(QStringLiteral("atMs"), pulse.atMs);
        pulsesArray.append(item);
    }

    QJsonObject permissions;
    permissions.insert(QStringLiteral("supported"), listenerSupported);
    permissions.insert(QStringLiteral("listenerRunning"), listenerRunning);
    permissions.insert(QStringLiteral("inputMonitoring"), inputMonitoring);
    permissions.insert(QStringLiteral("accessibility"), accessibility);

    QJsonObject cursorObject;
    cursorObject.insert(QStringLiteral("x"), cursor.x());
    cursorObject.insert(QStringLiteral("y"), cursor.y());

    QJsonObject frame;
    frame.insert(QStringLiteral("seq"), seq);
    frame.insert(QStringLiteral("inputLayout"), inputLayout);
    frame.insert(QStringLiteral("privacy"), privacy);
    frame.insert(QStringLiteral("systemPrivacy"), systemPrivacy);
    frame.insert(QStringLiteral("paused"), paused);
    frame.insert(QStringLiteral("capsLock"), capsLock);
    frame.insert(QStringLiteral("typingActive"), typingActive);
    frame.insert(QStringLiteral("permissions"), permissions);
    frame.insert(QStringLiteral("keys"), keysArray);
    frame.insert(QStringLiteral("buttons"), buttonsArray);
    frame.insert(QStringLiteral("pulses"), pulsesArray);
    frame.insert(QStringLiteral("cursor"), cursorObject);
    // 前端在缺少绝对坐标时才使用 mouseDelta，本实现始终给绝对坐标。
    frame.insert(QStringLiteral("mouseDelta"), QJsonValue());

    return frame;
}
