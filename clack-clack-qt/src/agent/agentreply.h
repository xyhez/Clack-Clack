#pragma once

#include <QByteArray>
#include <QString>

namespace Agent {

/**
 * @brief 从 `/api/session/{id}/message?order=desc` 的响应里取最后一条回复。
 *
 * 返回最新一条带文本的 assistant 消息的最后一段 text；找不到时返回空串。
 */
QString lastAssistantText(const QByteArray &messagesJson);

} // namespace Agent
