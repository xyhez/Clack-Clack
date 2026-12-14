#include "agent/agentservice.h"

#include "agent/agentreply.h"

#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace Agent {

namespace {

constexpr int kPollIntervalMs = 5000;
constexpr int kDiscoveryRetryMs = 5000;
constexpr int kRequestTimeoutMs = 5000;
constexpr int kMaxSseRetryMs = 10000;
constexpr int kHydrateSessionLimit = 12;

const char *const kInterestingTypes[] = {
    "session.execution.started",
    "session.execution.succeeded",
    "session.execution.failed",
    "session.execution.interrupted",
    "session.idle",
    "session.tool.input.started",
    "session.renamed",
    "session.deleted",
    "session.created",
    "permission.asked",
    "permission.replied",
    "form.created",
    "form.replied",
    "form.cancelled",
};

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

// 先按原始字节做类型预过滤，避免为 reasoning/text delta 付 JSON 解析成本。
bool isInterestingPayload(const QByteArray &payload)
{
    static const char *const tokens[] = {
        "\"session.execution.",
        "\"session.idle\"",
        "\"session.tool.input.started\"",
        "\"session.renamed\"",
        "\"session.deleted\"",
        "\"session.created\"",
        "\"permission.",
        "\"form.",
    };
    for (const char *token : tokens) {
        if (payload.contains(token)) {
            return true;
        }
    }
    return false;
}

} // namespace

Service::Service(QObject *parent)
    : QObject(parent)
{
    m_pollTimer.setInterval(kPollIntervalMs);
    connect(&m_pollTimer, &QTimer::timeout, this, &Service::poll);

    m_discoveryTimer.setInterval(kDiscoveryRetryMs);
    connect(&m_discoveryTimer, &QTimer::timeout, this, &Service::discover);

    m_sseRetryTimer.setSingleShot(true);
    connect(&m_sseRetryTimer, &QTimer::timeout, this, &Service::startSse);

    m_hydrateRetryTimer.setSingleShot(true);
    m_hydrateRetryTimer.setInterval(15000);
    connect(&m_hydrateRetryTimer, &QTimer::timeout, this, [this]() {
        m_needHydrate = true;
        hydratePending();
    });
}

void Service::start()
{
    m_pollTimer.start();
    discover();
}

void Service::stop()
{
    m_pollTimer.stop();
    m_discoveryTimer.stop();
    m_sseRetryTimer.stop();
    m_hydrateRetryTimer.stop();
    ++m_pollGeneration;
    m_polling = false;
    ++m_hydrateEpoch;
    m_hydrating = false;
    m_hydrateOutstanding = 0;
    m_hydrateAgain = false;
    stopSse();
}

const Model &Service::model() const
{
    return m_model;
}

bool Service::available() const
{
    return m_available;
}

QString Service::lastError() const
{
    return m_lastError;
}

void Service::discover()
{
    QFile file(serviceStatePath());
    if (!file.open(QIODevice::ReadOnly)) {
        markUnavailable(QStringLiteral("未找到 OpenCode service.json"));
        scheduleDiscovery();
        return;
    }

    const Endpoint endpoint = parseEndpoint(file.readAll());
    if (!endpoint.isValid()) {
        markUnavailable(QStringLiteral("service.json 缺少 url 或 password"));
        scheduleDiscovery();
        return;
    }

    const bool endpointChanged = endpoint.url != m_endpoint.url || endpoint.password != m_endpoint.password;
    m_endpoint = endpoint;

    if (endpointChanged) {
        // 服务重启会同时更换端口与口令，旧会话快照、在途轮询与补查都不再可信。
        ++m_pollGeneration;
        m_polling = false;
        m_sessionsReady = false;
        m_activeReady = false;
        ++m_hydrateEpoch;
        m_hydrating = false;
        m_hydrateOutstanding = 0;
        m_hydrateAgain = false;
        m_hydrateRetryTimer.stop();

        m_model.reset();
        m_sseParser.clear();
        stopSse();
        m_sseRetryMs = 1000;
        m_firstSnapshotDone = false;
        m_needHydrate = true;
        if (m_available) {
            markAvailable(false);
        }
    }

    m_discoveryTimer.stop();
    if (!m_pollTimer.isActive()) {
        m_pollTimer.start();
    }
    if (!m_sseReply) {
        startSse();
    }
    poll();
}

void Service::poll()
{
    if (!m_endpoint.isValid()) {
        discover();
        return;
    }
    if (m_polling) {
        return;
    }

    m_polling = true;
    m_sessionsReady = false;
    m_activeReady = false;
    m_sessionsJson = QJsonArray();
    m_activeJson = QJsonObject();

    const quint64 generation = ++m_pollGeneration;

    auto attach = [this, generation](QNetworkReply *reply, bool sessions) {
        connect(reply, &QNetworkReply::finished, this, [this, reply, sessions, generation]() {
            reply->deleteLater();
            if (!m_polling || generation != m_pollGeneration) {
                return;
            }

            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 401) {
                handleUnauthorized();
                return;
            }

            const QByteArray body = reply->readAll();
            if (reply->error() != QNetworkReply::NoError || status != 200) {
                m_polling = false;
                ++m_pollGeneration;
                markUnavailable(QStringLiteral("会话接口请求失败：%1").arg(reply->errorString()));
                // 服务可能换了端口：重新读一次 service.json，而不是一直撞旧地址。
                scheduleDiscovery();
                return;
            }

            const QJsonDocument document = QJsonDocument::fromJson(body);
            if (!document.isObject()) {
                m_polling = false;
                ++m_pollGeneration;
                markUnavailable(QStringLiteral("会话接口返回的不是 JSON 对象"));
                scheduleDiscovery();
                return;
            }

            if (sessions) {
                m_sessionsJson = document.object().value(QStringLiteral("data")).toArray();
                m_sessionsReady = true;
            } else {
                m_activeJson = document.object();
                m_activeReady = true;
            }

            if (!m_sessionsReady || !m_activeReady) {
                return;
            }

            m_polling = false;
            m_model.applySnapshot(m_sessionsJson, m_activeJson, nowMs());
            flushTransitions();
            markAvailable(true);

            if (!m_firstSnapshotDone) {
                m_firstSnapshotDone = true;
                m_needHydrate = true;
            }
            hydratePending();
        });
    };

    attach(m_network.get(makeRequest(QStringLiteral("/api/session?limit=50"))), true);
    attach(m_network.get(makeRequest(QStringLiteral("/api/session/active"))), false);
}

void Service::startSse()
{
    if (m_sseReply || !m_endpoint.isValid()) {
        return;
    }

    QNetworkRequest request = makeRequest(QStringLiteral("/api/event"));
    request.setRawHeader("Accept", "text/event-stream");
    request.setRawHeader("Cache-Control", "no-cache");
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    // 事件流是长连接，不能沿用普通请求的 5 秒传输超时。
    request.setTransferTimeout(0);

    m_sseParser.clear();
    m_needHydrate = true;
    if (m_hydrating) {
        m_hydrateAgain = true;
    } else if (m_firstSnapshotDone) {
        hydratePending();
    }
    m_sseReply = m_network.get(request);
    m_sseReply->setReadBufferSize(0);

    connect(m_sseReply, &QIODevice::readyRead, this, [this]() {
        if (!m_sseReply) {
            return;
        }
        m_sseParser.append(m_sseReply->readAll());
        const QList<QByteArray> payloads = m_sseParser.takePayloads();
        bool applied = false;
        for (const QByteArray &payload : payloads) {
            if (!isInterestingPayload(payload)) {
                continue;
            }
            const QJsonDocument document = QJsonDocument::fromJson(payload);
            if (!document.isObject()) {
                continue;
            }
            const QJsonObject event = document.object();
            if (!isInteresting(event)) {
                continue;
            }
            m_model.applyEvent(event, nowMs());
            emit eventApplied(event.value(QStringLiteral("type")).toString());
            applied = true;
        }
        if (applied) {
            flushTransitions();
            hydratePending();
        }
        m_sseRetryMs = 1000;
        markAvailable(true);
    });

    connect(m_sseReply, &QNetworkReply::finished, this, [this]() {
        if (!m_sseReply) {
            return;
        }
        const int status = m_sseReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString error = m_sseReply->errorString();
        m_sseReply->deleteLater();
        m_sseReply = nullptr;

        if (status == 401) {
            handleUnauthorized();
            return;
        }

        m_sseParser.clear();
        if (!m_available) {
            m_lastError = QStringLiteral("事件流中断：%1").arg(error);
        }
        scheduleDiscovery();
        scheduleSseRetry();
    });
}

void Service::stopSse()
{
    m_sseRetryTimer.stop();
    if (!m_sseReply) {
        return;
    }
    QNetworkReply *reply = m_sseReply;
    m_sseReply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

void Service::scheduleSseRetry()
{
    if (m_sseRetryTimer.isActive() || !m_endpoint.isValid()) {
        return;
    }
    m_sseRetryTimer.start(m_sseRetryMs);
    m_sseRetryMs = qMin(m_sseRetryMs * 2, kMaxSseRetryMs);
}

void Service::scheduleDiscovery()
{
    if (!m_discoveryTimer.isActive()) {
        m_discoveryTimer.start();
    }
}

void Service::hydratePending()
{
    if (!m_endpoint.isValid() || m_hydrateRetryTimer.isActive()) {
        return;
    }
    if (m_hydrating) {
        if (m_needHydrate) {
            m_hydrateAgain = true;
        }
        return;
    }
    if (!m_needHydrate) {
        return;
    }

    QStringList ids;
    for (const Session &session : m_model.sessions()) {
        if (session.status == Status::Running || isBlocked(session.status)) {
            ids.append(session.id);
        }
        if (ids.size() >= kHydrateSessionLimit) {
            break;
        }
    }
    if (ids.isEmpty()) {
        m_needHydrate = false;
        return;
    }

    m_hydrating = true;
    m_hydrateAgain = false;
    m_hydrateFailed = false;
    m_hydrateOutstanding = ids.size() * 2;
    const quint64 epoch = ++m_hydrateEpoch;
    const qint64 requestedAt = nowMs();

    auto attach = [this, epoch, requestedAt](const QString &id, bool permission) {
        const QString path = QStringLiteral("/api/session/%1/%2")
                                 .arg(id, permission ? QStringLiteral("permission") : QStringLiteral("form"));
        QNetworkReply *reply = m_network.get(makeRequest(path));
        connect(reply, &QNetworkReply::finished, this, [this, reply, id, permission, epoch, requestedAt]() {
            reply->deleteLater();
            if (epoch != m_hydrateEpoch) {
                return;
            }

            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status == 404) {
                // 会话已经被删除或归档，清掉它避免菜单里留下幽灵任务。
                m_model.dropSession(id);
            } else if (reply->error() != QNetworkReply::NoError || status != 200) {
                m_hydrateFailed = true;
            } else {
                const QJsonDocument document = QJsonDocument::fromJson(reply->readAll());
                if (!document.isObject()
                    || !document.object().value(QStringLiteral("data")).isArray()) {
                    m_hydrateFailed = true;
                } else {
                    QStringList requestIDs;
                    for (const QJsonValue &value : document.object().value(QStringLiteral("data")).toArray()) {
                        const QJsonObject item = value.toObject();
                        QString requestID = item.value(QStringLiteral("id")).toString();
                        if (requestID.isEmpty()) {
                            requestID = item.value(QStringLiteral("requestID")).toString();
                        }
                        if (requestID.isEmpty()) {
                            requestID = item.value(QStringLiteral("formID")).toString();
                        }
                        requestIDs.append(requestID);
                    }
                    m_model.reconcilePending(id, permission, requestIDs, requestedAt, nowMs());
                }
            }

            if (--m_hydrateOutstanding > 0) {
                return;
            }

            m_hydrating = false;
            if (m_hydrateFailed) {
                m_hydrateFailed = false;
                m_needHydrate = true;
                m_hydrateRetryTimer.start();
            } else if (m_hydrateAgain) {
                m_hydrateAgain = false;
                m_needHydrate = true;
                hydratePending();
            } else {
                m_needHydrate = false;
            }
            flushTransitions();
        });
    };

    for (const QString &id : ids) {
        attach(id, true);
        attach(id, false);
    }
}

void Service::flushTransitions()
{
    const QList<Transition> transitions = m_model.takeTransitions();
    for (const Transition &transition : transitions) {
        dispatchTransition(transition);
    }
}

void Service::dispatchTransition(const Transition &transition)
{
    if (transition.to != Status::Succeeded && transition.to != Status::Failed) {
        emit transitioned(transition);
        return;
    }

    // 完成/失败时补一条最终回复，供气泡展示；取不到就照常弹，不阻塞提醒。
    QNetworkRequest request = makeRequest(
        QStringLiteral("/api/session/%1/message?limit=5&order=desc").arg(transition.sessionID));
    request.setTransferTimeout(1500);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, transition]() {
        reply->deleteLater();
        Transition enriched = transition;
        if (reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200) {
            enriched.message = lastAssistantText(reply->readAll());
        }
        emit transitioned(enriched);
    });
}

void Service::handleUnauthorized()
{
    m_lastError = QStringLiteral("OpenCode 服务鉴权失败");
    m_polling = false;
    ++m_pollGeneration;
    ++m_hydrateEpoch;
    m_hydrating = false;
    m_hydrateOutstanding = 0;
    m_hydrateAgain = false;
    m_hydrateRetryTimer.stop();
    m_needHydrate = true;
    m_endpoint = Endpoint();
    stopSse();
    m_model.reset();
    m_firstSnapshotDone = false;
    markAvailable(false);
    scheduleDiscovery();
}

void Service::markAvailable(bool available)
{
    if (m_available == available) {
        return;
    }
    m_available = available;
    if (available) {
        m_lastError.clear();
    }
    emit availabilityChanged(available);
}

void Service::markUnavailable(const QString &reason)
{
    m_lastError = reason;
    markAvailable(false);
}

QNetworkRequest Service::makeRequest(const QString &path) const
{
    QNetworkRequest request(QUrl(m_endpoint.url + path));
    const QByteArray credentials = QByteArrayLiteral("opencode:") + m_endpoint.password.toUtf8();
    request.setRawHeader("Authorization", QByteArrayLiteral("Basic ") + credentials.toBase64());
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(kRequestTimeoutMs);
    return request;
}

bool Service::isInteresting(const QJsonObject &event) const
{
    const QString type = event.value(QStringLiteral("type")).toString();
    for (const char *candidate : kInterestingTypes) {
        if (type == QLatin1String(candidate)) {
            return true;
        }
    }
    return false;
}

} // namespace Agent
