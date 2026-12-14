#include "agent/opencodeconfig.h"

#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>

namespace Agent {

bool Endpoint::isValid() const
{
    return !url.isEmpty() && !password.isEmpty();
}

Endpoint parseEndpoint(const QByteArray &json)
{
    Endpoint endpoint;
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) {
        return endpoint;
    }

    const QJsonObject object = document.object();
    endpoint.url = object.value(QStringLiteral("url")).toString();
    while (endpoint.url.endsWith(QLatin1Char('/'))) {
        endpoint.url.chop(1);
    }
    endpoint.password = object.value(QStringLiteral("password")).toString();
    return endpoint;
}

QString serviceStatePath()
{
    QString stateHome = QProcessEnvironment::systemEnvironment().value(QStringLiteral("XDG_STATE_HOME"));
    if (stateHome.isEmpty()) {
        stateHome = QDir::homePath() + QStringLiteral("/.local/state");
    }
    return stateHome + QStringLiteral("/opencode/service.json");
}

} // namespace Agent
