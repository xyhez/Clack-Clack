#pragma once

#include "agent/agenttypes.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QSet>

namespace Agent {

/**
 * @brief OpenCode 会话状态模型。
 *
 * 纯数据层：不发起网络请求、不依赖窗口系统，所有输入都是 JSON 与时间戳，
 * 因此可以用单元测试直接驱动。快照只做状态收敛，不产生提醒；
 * 提醒只来自实时事件与阻塞态补齐，避免启动时对历史会话刷屏。
 */
class Model
{
public:
    /**
     * @brief 用会话列表与运行中集合收敛状态。
     * @param sessions `/api/session` 返回的 data 数组。
     * @param active   `/api/session/active` 返回的 data 对象。
     * @param nowMs    当前时间，毫秒时间戳。
     */
    void applySnapshot(const QJsonArray &sessions, const QJsonObject &active, qint64 nowMs);

    /**
     * @brief 应用一条服务端实时事件。
     */
    void applyEvent(const QJsonObject &event, qint64 nowMs);

    /**
     * @brief 用补查结果替换某类等待请求集合。
     * @param permission true 表示权限请求，false 表示提问。
     * @param requestIDs 服务端当前仍挂起的请求 id；空表示已全部处理。
     * @param requestedAt 发起补查的时间，期间若已有相关事件则丢弃本次结果。
     */
    void reconcilePending(const QString &id, bool permission, const QStringList &requestIDs,
                          qint64 requestedAt, qint64 nowMs);

    /**
     * @brief 删除一个已经不存在的会话。
     */
    void dropSession(const QString &id);

    /**
     * @brief 按「等待中 > 运行中 > 最近结束」排序后的会话列表。
     */
    QList<Session> sessions() const;

    /**
     * @brief 查找会话，找不到返回 nullptr。
     *
     * 返回的是哈希表内部指针，插入新会话后可能失效，只应在当次调用中使用。
     */
    const Session *find(const QString &id) const;

    /**
     * @brief 取走尚未上报的提醒，取走后清空。
     */
    QList<Transition> takeTransitions();

    /**
     * @brief 清空全部状态，用于服务重启。
     */
    void reset();

private:
    Session ensure(const QString &id) const;

    void applyStatus(Session &session, Status next, qint64 nowMs, bool notify, const QString &noticeKey,
                     Status noticeStatus = Status::Idle);

    void reconcileMissing(const QSet<QString> &seen);

    void clearPending(Session &session);

    Status statusAfterPending(const Session &session) const;

    void forgetNotices(const QString &id);

    static int rank(Status status);

    QHash<QString, Session> m_sessions;
    QHash<QString, qint64> m_lastNotice;
    QSet<QString> m_notified;
    QHash<QString, int> m_misses;
    QList<Transition> m_transitions;
};

} // namespace Agent
