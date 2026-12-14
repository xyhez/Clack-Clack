#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>

namespace Agent {

/**
 * @brief 增量 SSE 帧解析器。
 *
 * 服务端按 `data: {json}` + 空行分帧，网络层可能把一帧拆成多次 readyRead，
 * 因此这里只负责缓冲与切帧，JSON 语义留给调用方。
 */
class SseParser
{
public:
    /**
     * @brief 追加一段原始字节。
     */
    void append(const QByteArray &chunk);

    /**
     * @brief 取出当前已完整的 JSON 事件，并从缓冲中移除。
     */
    QList<QJsonObject> takeEvents();

    /**
     * @brief 取出当前已完整的原始帧负载，供调用方先做廉价的类型预过滤。
     */
    QList<QByteArray> takePayloads();

    /**
     * @brief 丢弃缓冲，用于重连。
     */
    void clear();

private:
    QByteArray m_buffer;
};

} // namespace Agent
