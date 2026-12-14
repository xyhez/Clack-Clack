#pragma once

#include "agent/agentmodel.h"
#include "agent/agenttypes.h"
#include "agent/opencodeconfig.h"
#include "agent/sseparser.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QTimer>

class QNetworkReply;

namespace Agent {

/**
 * @brief 连接本地 OpenCode 共享服务，维护会话状态。
 *
 * 数据来源有三个：
 * - 每 2 秒拉取 `/api/session` 与 `/api/session/active`，收敛标题、目录与运行状态；
 * - 订阅 `/api/event` 的 SSE，实时接收完成、失败、权限、提问与工具切换；
 * - 冷启动或事件流重连时，逐会话补查未处理的权限与提问，避免漏掉已经阻塞的任务。
 *
 * 服务地址与口令来自 `~/.local/state/opencode/service.json`。该文件属于
 * OpenCode 的内部契约，读到无效内容或遇到 401 时只降级为「不可用」，
 * 不影响桌宠其他功能。
 */
class Service : public QObject
{
    Q_OBJECT

public:
    explicit Service(QObject *parent = nullptr);

    /**
     * @brief 开始发现服务并拉取数据。
     */
    void start();

    /**
     * @brief 停止全部网络活动。
     */
    void stop();

    /**
     * @brief 当前状态模型。
     */
    const Model &model() const;

    /**
     * @brief 服务是否可用（最近一次请求成功）。
     */
    bool available() const;

    /**
     * @brief 最近一次失败原因，供日志与菜单提示。
     */
    QString lastError() const;

signals:
    /**
     * @brief 出现需要提醒用户的跃迁。
     */
    void transitioned(const Agent::Transition &transition);

    /**
     * @brief 可用性变化。
     */
    void availabilityChanged(bool available);

    /**
     * @brief 收到一条已应用的服务端事件，用于诊断。
     */
    void eventApplied(const QString &type);

private:
    void discover();
    void poll();
    void startSse();
    void stopSse();
    void scheduleSseRetry();
    void scheduleDiscovery();
    void hydratePending();

    void handleUnauthorized();
    void markAvailable(bool available);
    void markUnavailable(const QString &reason);
    void flushTransitions();
    void dispatchTransition(const Transition &transition);

    QNetworkRequest makeRequest(const QString &path) const;
    bool isInteresting(const QJsonObject &event) const;

    QNetworkAccessManager m_network;
    QTimer m_pollTimer;
    QTimer m_discoveryTimer;
    QTimer m_sseRetryTimer;
    QTimer m_hydrateRetryTimer;
    SseParser m_sseParser;
    Model m_model;

    Endpoint m_endpoint;
    QNetworkReply *m_sseReply = nullptr;
    QJsonArray m_sessionsJson;
    QJsonObject m_activeJson;
    quint64 m_pollGeneration = 0;
    quint64 m_hydrateEpoch = 0;
    bool m_polling = false;
    bool m_sessionsReady = false;
    bool m_activeReady = false;
    bool m_available = false;
    bool m_firstSnapshotDone = false;
    bool m_hydrating = false;
    bool m_needHydrate = true;
    bool m_hydrateAgain = false;
    bool m_hydrateFailed = false;
    int m_hydrateOutstanding = 0;
    int m_sseRetryMs = 1000;
    QString m_lastError;
};

} // namespace Agent
