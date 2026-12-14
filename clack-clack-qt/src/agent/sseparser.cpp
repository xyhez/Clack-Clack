#include "agent/sseparser.h"

#include <QJsonDocument>

namespace Agent {

namespace {

constexpr int kMaxPendingBytes = 4 * 1024 * 1024;

} // namespace

void SseParser::append(const QByteArray &chunk)
{
    m_buffer.append(chunk);
    // 统一换行，后续只处理 \n\n 分帧。
    m_buffer.replace("\r\n", "\n");

    if (m_buffer.size() > kMaxPendingBytes) {
        const int lastFrame = m_buffer.lastIndexOf("\n\n");
        if (lastFrame >= 0) {
            m_buffer = m_buffer.mid(lastFrame + 2);
        } else {
            m_buffer.clear();
        }
    }
}

QList<QJsonObject> SseParser::takeEvents()
{
    QList<QJsonObject> events;
    for (const QByteArray &payload : takePayloads()) {
        const QJsonDocument document = QJsonDocument::fromJson(payload);
        if (document.isObject()) {
            events.append(document.object());
        }
    }
    return events;
}

QList<QByteArray> SseParser::takePayloads()
{
    QList<QByteArray> payloads;

    int separator = m_buffer.indexOf("\n\n");
    while (separator >= 0) {
        const QByteArray frame = m_buffer.left(separator);
        m_buffer.remove(0, separator + 2);

        QByteArray payload;
        const QList<QByteArray> lines = frame.split('\n');
        for (const QByteArray &line : lines) {
            if (!line.startsWith("data:")) {
                continue;
            }
            QByteArray value = line.mid(5);
            if (value.startsWith(' ')) {
                value.remove(0, 1);
            }
            if (!payload.isEmpty()) {
                payload.append('\n');
            }
            payload.append(value);
        }

        if (!payload.isEmpty()) {
            payloads.append(payload);
        }

        separator = m_buffer.indexOf("\n\n");
    }

    return payloads;
}

void SseParser::clear()
{
    m_buffer.clear();
}

} // namespace Agent
