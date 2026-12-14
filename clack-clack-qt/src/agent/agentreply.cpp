#include "agent/agentreply.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Agent {

QString lastAssistantText(const QByteArray &messagesJson)
{
    const QJsonDocument document = QJsonDocument::fromJson(messagesJson);
    if (!document.isObject()) {
        return QString();
    }

    const QJsonArray messages = document.object().value(QStringLiteral("data")).toArray();
    for (const QJsonValue &value : messages) {
        const QJsonObject message = value.toObject();
        if (message.value(QStringLiteral("type")).toString() != QLatin1String("assistant")) {
            continue;
        }

        QString text;
        for (const QJsonValue &partValue : message.value(QStringLiteral("content")).toArray()) {
            const QJsonObject part = partValue.toObject();
            if (part.value(QStringLiteral("type")).toString() == QLatin1String("text")) {
                text = part.value(QStringLiteral("text")).toString();
            }
        }
        if (!text.trimmed().isEmpty()) {
            return text.trimmed();
        }
    }
    return QString();
}

} // namespace Agent
