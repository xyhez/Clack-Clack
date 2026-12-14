#include "agent/agentmodel.h"

#include <algorithm>

namespace Agent {

namespace {

constexpr qint64 kNoticeCooldownMs = 2000;
constexpr int kSnapshotMissLimit = 3;
constexpr int kBlockedMissLimit = 10;
constexpr int kNotifiedKeyLimit = 4096;
constexpr auto kSyntheticRequestID = "current";

QString fallbackTitle(const QString &id)
{
    return QStringLiteral("会话 %1").arg(id.right(6));
}

Status statusFromOutcome(const QString &outcome)
{
    if (outcome == QLatin1String("succeeded")) {
        return Status::Succeeded;
    }
    if (outcome == QLatin1String("failed")) {
        return Status::Failed;
    }
    if (outcome == QLatin1String("interrupted")) {
        return Status::Interrupted;
    }
    return Status::Idle;
}

QString noticeID(const QJsonObject &data)
{
    const QString formID = data.value(QStringLiteral("form")).toObject().value(QStringLiteral("id")).toString();
    if (!formID.isEmpty()) {
        return formID;
    }

    static const char *const keys[] = {"id", "requestID", "formID", "assistantMessageID"};
    for (const char *key : keys) {
        const QString value = data.value(QLatin1String(key)).toString();
        if (!value.isEmpty()) {
            return value;
        }
    }
    return QString();
}

QString requestKey(const QString &id, Status status, const QString &requestID)
{
    return id + QLatin1Char('|') + QString::number(static_cast<int>(status)) + QLatin1Char('|') + requestID;
}

} // namespace

bool isAttention(Status status)
{
    switch (status) {
    case Status::WaitingPermission:
    case Status::WaitingAnswer:
    case Status::Succeeded:
    case Status::Failed:
    case Status::Interrupted:
        return true;
    case Status::Idle:
    case Status::Running:
        return false;
    }
    return false;
}

bool isBlocked(Status status)
{
    return status == Status::WaitingPermission || status == Status::WaitingAnswer;
}

bool isTerminal(Status status)
{
    return status == Status::Succeeded || status == Status::Failed || status == Status::Interrupted;
}

void Model::applySnapshot(const QJsonArray &sessions, const QJsonObject &active, qint64 nowMs)
{
    QJsonObject activeSessions = active;
    if (activeSessions.contains(QStringLiteral("data"))) {
        activeSessions = activeSessions.value(QStringLiteral("data")).toObject();
    }

    QSet<QString> seen;
    for (const QJsonValue &value : sessions) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(QStringLiteral("id")).toString();
        if (id.isEmpty()) {
            continue;
        }
        seen.insert(id);

        Session session = ensure(id);

        const QString title = object.value(QStringLiteral("title")).toString();
        if (!title.isEmpty()) {
            session.title = title;
        }

        const QString directory =
            object.value(QStringLiteral("location")).toObject().value(QStringLiteral("directory")).toString();
        if (!directory.isEmpty()) {
            session.directory = directory;
        }

        const QJsonObject time = object.value(QStringLiteral("time")).toObject();
        session.updatedAt = static_cast<qint64>(time.value(QStringLiteral("updated")).toDouble());
        if (session.updatedAt <= 0) {
            session.updatedAt = nowMs;
        }
        if (session.startedAt <= 0) {
            const double busy = time.value(QStringLiteral("busy")).toDouble();
            if (busy > 0) {
                session.startedAt = static_cast<qint64>(busy);
            }
        }

        const bool isActive = activeSessions.contains(id);
        if (isActive) {
            // 等待权限/等待回答不会出现在快照里，运行中的等待态必须保留，
            // 由 permission.replied 或 form.replied 事件解除。
            const Status next = isBlocked(session.status) ? session.status : Status::Running;
            if (next == Status::Running && session.startedAt <= 0) {
                session.startedAt = nowMs;
            }
            session.status = next;
        } else {
            session.status = statusFromOutcome(object.value(QStringLiteral("outcome")).toString());
            session.tool.clear();
            session.startedAt = 0;
            clearPending(session);
            forgetNotices(session.id);
            session.pendingVersion = nowMs;
        }

        m_sessions.insert(id, session);
    }

    // 超过列表分页上限的会话只可能通过 active 集合出现，必须补建，
    // 否则启动时看不到正在运行的长任务。
    for (auto it = activeSessions.constBegin(); it != activeSessions.constEnd(); ++it) {
        const QString id = it.key();
        if (seen.contains(id)) {
            continue;
        }
        Session session = m_sessions.value(id);
        if (session.id.isEmpty()) {
            session.id = id;
            session.title = fallbackTitle(id);
        }
        if (!isBlocked(session.status)) {
            session.status = Status::Running;
            if (session.startedAt <= 0) {
                session.startedAt = nowMs;
            }
        }
        session.updatedAt = nowMs;
        m_sessions.insert(id, session);
        seen.insert(id);
    }

    reconcileMissing(seen);
}

void Model::applyEvent(const QJsonObject &event, qint64 nowMs)
{
    const QString type = event.value(QStringLiteral("type")).toString();
    const QJsonObject data = event.value(QStringLiteral("data")).toObject();
    const QString id = data.value(QStringLiteral("sessionID")).toString();
    if (id.isEmpty()) {
        return;
    }

    if (type == QLatin1String("session.deleted")) {
        forgetNotices(id);
        m_sessions.remove(id);
        m_misses.remove(id);
        return;
    }

    Session session = ensure(id);
    const qint64 eventAt = static_cast<qint64>(event.value(QStringLiteral("created")).toDouble(nowMs));
    if (eventAt > 0) {
        session.updatedAt = eventAt;
    }

    if (type == QLatin1String("session.renamed")) {
        const QString title = data.value(QStringLiteral("title")).toString();
        if (!title.isEmpty()) {
            session.title = title;
            m_sessions.insert(id, session);
        }
        return;
    }

    if (type == QLatin1String("session.created")) {
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("session.tool.input.started")) {
        session.tool = data.value(QStringLiteral("name")).toString();
        if (!isBlocked(session.status) && session.status != Status::Running) {
            session.status = Status::Running;
            if (session.startedAt <= 0) {
                session.startedAt = nowMs;
            }
        }
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("session.execution.started")) {
        clearPending(session);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        session.tool.clear();
        applyStatus(session, Status::Running, nowMs, false, QString());
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("session.execution.succeeded")
        || type == QLatin1String("session.execution.failed")
        || type == QLatin1String("session.execution.interrupted")) {
        clearPending(session);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        const Status next = type == QLatin1String("session.execution.succeeded") ? Status::Succeeded
            : type == QLatin1String("session.execution.failed")              ? Status::Failed
                                                                             : Status::Interrupted;
        applyStatus(session, next, nowMs, true, requestKey(id, next, noticeID(data)));
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("session.idle")) {
        // 终态之后的 idle 不应把「已完成/失败」改回空闲，否则菜单与历史会丢失结果。
        if (isTerminal(session.status)) {
            m_sessions.insert(id, session);
            return;
        }
        clearPending(session);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        session.tool.clear();
        applyStatus(session, Status::Idle, nowMs, false, QString());
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("permission.asked")) {
        const QString requestID = noticeID(data);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        session.permissionRequests.insert(requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID);
        applyStatus(session, statusAfterPending(session), nowMs, true,
                    requestKey(id, Status::WaitingPermission,
                               requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID));
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("form.created")) {
        const QString requestID = noticeID(data);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        session.answerRequests.insert(requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID);
        // 权限优先于提问，但提问本身仍要单独提醒一次。
        applyStatus(session, statusAfterPending(session), nowMs, true,
                    requestKey(id, Status::WaitingAnswer,
                               requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID),
                    Status::WaitingAnswer);
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("permission.replied")) {
        const QString requestID = noticeID(data);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        m_notified.remove(requestKey(id, Status::WaitingPermission,
                                     requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID));
        if (requestID.isEmpty()) {
            session.permissionRequests.clear();
        } else {
            session.permissionRequests.remove(requestID);
        }
        applyStatus(session, statusAfterPending(session), nowMs, false, QString());
        m_sessions.insert(id, session);
        return;
    }

    if (type == QLatin1String("form.replied") || type == QLatin1String("form.cancelled")) {
        const QString requestID = noticeID(data);
        session.pendingVersion = eventAt > 0 ? eventAt : nowMs;
        m_notified.remove(requestKey(id, Status::WaitingAnswer,
                                     requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID));
        if (requestID.isEmpty()) {
            session.answerRequests.clear();
        } else {
            session.answerRequests.remove(requestID);
        }
        applyStatus(session, statusAfterPending(session), nowMs, false, QString());
        m_sessions.insert(id, session);
        return;
    }
}

void Model::reconcilePending(const QString &id, bool permission, const QStringList &requestIDs,
                             qint64 requestedAt, qint64 nowMs)
{
    auto it = m_sessions.find(id);
    if (it == m_sessions.end() || isTerminal(it.value().status)) {
        return;
    }

    Session session = it.value();
    if (session.pendingVersion > requestedAt) {
        // 补查发出后已经收到相关的 ask/reply/执行事件，本次结果不可信。
        return;
    }

    QSet<QString> next;
    for (const QString &requestID : requestIDs) {
        next.insert(requestID.isEmpty() ? QLatin1String(kSyntheticRequestID) : requestID);
    }

    QSet<QString> &current = permission ? session.permissionRequests : session.answerRequests;
    const Status requestStatus = permission ? Status::WaitingPermission : Status::WaitingAnswer;
    for (const QString &old : current) {
        if (!next.contains(old)) {
            m_notified.remove(requestKey(id, requestStatus, old));
        }
    }
    current = next;

    const Status nextStatus = statusAfterPending(session);
    if (nextStatus != session.status) {
        const bool notify = isBlocked(nextStatus);
        const Status bannerStatus = nextStatus;
        QString bannerID;
        if (notify) {
            const QSet<QString> &source = bannerStatus == Status::WaitingPermission
                ? session.permissionRequests
                : session.answerRequests;
            if (!source.isEmpty()) {
                bannerID = *source.constBegin();
            }
        }
        applyStatus(session, nextStatus, nowMs, notify && !bannerID.isEmpty(),
                    bannerID.isEmpty() ? QString() : requestKey(id, bannerStatus, bannerID), bannerStatus);
    }
    m_sessions.insert(id, session);
}

void Model::dropSession(const QString &id)
{
    forgetNotices(id);
    m_sessions.remove(id);
    m_misses.remove(id);
}

void Model::applyStatus(Session &session, Status next, qint64 nowMs, bool notify, const QString &noticeKey,
                        Status noticeStatus)
{
    const Status previous = session.status;
    const qint64 startedAt = session.startedAt;
    const QString tool = session.tool;
    const Status bannerStatus = noticeStatus == Status::Idle ? next : noticeStatus;

    if (notify && isAttention(bannerStatus) && !noticeKey.isEmpty()) {
        const bool persistent = isBlocked(bannerStatus);
        const bool alreadyNotified = persistent && m_notified.contains(noticeKey);
        const qint64 last = m_lastNotice.value(noticeKey, 0);
        const bool cooling = last > 0 && nowMs - last < kNoticeCooldownMs;
        if (!alreadyNotified && !cooling) {
            Transition transition;
            transition.sessionID = session.id;
            transition.title = session.title;
            transition.tool = tool;
            transition.to = bannerStatus;
            if (startedAt > 0 && nowMs > startedAt) {
                transition.durationMs = nowMs - startedAt;
            }
            m_transitions.append(transition);

            if (persistent) {
                if (m_notified.size() >= kNotifiedKeyLimit) {
                    m_notified.clear();
                }
                m_notified.insert(noticeKey);
            }
            m_lastNotice.insert(noticeKey, nowMs);
        }
    }

    if (next == Status::Running && previous != Status::Running && !isBlocked(previous)) {
        session.startedAt = nowMs;
    }
    session.status = next;

    if (isTerminal(next) || next == Status::Idle) {
        session.tool.clear();
    }
    if (!isBlocked(next) && next != Status::Running) {
        session.startedAt = 0;
    }
}

void Model::reconcileMissing(const QSet<QString> &seen)
{
    for (auto it = m_sessions.begin(); it != m_sessions.end();) {
        if (seen.contains(it.key())) {
            m_misses.remove(it.key());
            ++it;
            continue;
        }
        const int misses = m_misses.value(it.key()) + 1;
        const int limit = isBlocked(it.value().status) ? kBlockedMissLimit : kSnapshotMissLimit;
        if (misses < limit) {
            m_misses.insert(it.key(), misses);
            ++it;
            continue;
        }
        forgetNotices(it.key());
        m_misses.remove(it.key());
        it = m_sessions.erase(it);
    }
}

void Model::clearPending(Session &session)
{
    for (const QString &requestID : session.permissionRequests) {
        m_notified.remove(requestKey(session.id, Status::WaitingPermission, requestID));
    }
    for (const QString &requestID : session.answerRequests) {
        m_notified.remove(requestKey(session.id, Status::WaitingAnswer, requestID));
    }
    session.permissionRequests.clear();
    session.answerRequests.clear();
}

Status Model::statusAfterPending(const Session &session) const
{
    if (!session.permissionRequests.isEmpty()) {
        return Status::WaitingPermission;
    }
    if (!session.answerRequests.isEmpty()) {
        return Status::WaitingAnswer;
    }
    if (isBlocked(session.status)) {
        return Status::Running;
    }
    return session.status;
}

void Model::forgetNotices(const QString &id)
{
    const QString prefix = id + QLatin1Char('|');
    for (auto it = m_lastNotice.begin(); it != m_lastNotice.end();) {
        if (it.key().startsWith(prefix)) {
            it = m_lastNotice.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = m_notified.begin(); it != m_notified.end();) {
        if (it->startsWith(prefix)) {
            it = m_notified.erase(it);
        } else {
            ++it;
        }
    }
}

QList<Session> Model::sessions() const
{
    QList<Session> list = m_sessions.values();
    std::sort(list.begin(), list.end(), [](const Session &left, const Session &right) {
        const int leftRank = Model::rank(left.status);
        const int rightRank = Model::rank(right.status);
        if (leftRank != rightRank) {
            return leftRank < rightRank;
        }
        if (left.updatedAt != right.updatedAt) {
            return left.updatedAt > right.updatedAt;
        }
        return left.title < right.title;
    });
    return list;
}

const Session *Model::find(const QString &id) const
{
    auto it = m_sessions.constFind(id);
    return it == m_sessions.constEnd() ? nullptr : &it.value();
}

QList<Transition> Model::takeTransitions()
{
    QList<Transition> result = m_transitions;
    m_transitions.clear();
    return result;
}

void Model::reset()
{
    m_sessions.clear();
    m_lastNotice.clear();
    m_notified.clear();
    m_misses.clear();
    m_transitions.clear();
}

Session Model::ensure(const QString &id) const
{
    Session session = m_sessions.value(id);
    session.id = id;
    if (session.title.isEmpty()) {
        session.title = fallbackTitle(id);
    }
    return session;
}

int Model::rank(Status status)
{
    switch (status) {
    case Status::WaitingPermission:
    case Status::WaitingAnswer:
        return 0;
    case Status::Running:
        return 1;
    case Status::Failed:
    case Status::Interrupted:
        return 2;
    case Status::Succeeded:
        return 3;
    case Status::Idle:
        return 4;
    }
    return 5;
}

} // namespace Agent
