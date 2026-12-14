#pragma once

#include <QMetaType>
#include <QSet>
#include <QString>

namespace Agent {

/**
 * @brief 一个 OpenCode 会话对外呈现的状态。
 *
 * 状态由会话快照与实时事件共同收敛，只表达「用户需要知道什么」，
 * 不复制服务端的执行细节。
 */
enum class Status {
    Idle,
    Running,
    WaitingPermission,
    WaitingAnswer,
    Succeeded,
    Failed,
    Interrupted,
};

/**
 * @brief 是否需要提醒用户（弹幕触发条件）。
 */
bool isAttention(Status status);

/**
 * @brief 是否在等待用户介入（权限或回答）。
 */
bool isBlocked(Status status);

/**
 * @brief 是否为一次执行的终止状态。
 */
bool isTerminal(Status status);

/**
 * @brief 会话快照。
 */
struct Session
{
    QString id;
    QString title;
    QString directory;
    Status status = Status::Idle;
    QString tool;
    qint64 updatedAt = 0;
    qint64 startedAt = 0;
    qint64 pendingVersion = 0;
    QSet<QString> permissionRequests;
    QSet<QString> answerRequests;
};

/**
 * @brief 一次值得提醒的状态跃迁。
 */
struct Transition
{
    QString sessionID;
    QString title;
    QString tool;
    QString message;
    Status to = Status::Idle;
    qint64 durationMs = 0;
};

} // namespace Agent

Q_DECLARE_METATYPE(Agent::Transition)
