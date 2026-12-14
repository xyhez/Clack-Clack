#include "agent/agentservice.h"

#include <QCoreApplication>
#include <QDebug>
#include <QTimer>

/**
 * @brief 手工冒烟：连接本机 OpenCode 服务，打印会话与事件。
 *
 * 不属于 ctest（依赖本机是否有 OpenCode 服务在跑），只用于联调取证。
 */
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    Agent::Service service;
    int appliedEvents = 0;
    QObject::connect(&service, &Agent::Service::availabilityChanged, [](bool available) {
        qInfo().noquote() << "[smoke] availability" << available;
    });
    QObject::connect(&service, &Agent::Service::eventApplied, [&appliedEvents](const QString &type) {
        ++appliedEvents;
        if (appliedEvents <= 5) {
            qInfo().noquote() << "[smoke] event" << type;
        }
    });
    QObject::connect(&service, &Agent::Service::transitioned, [](const Agent::Transition &transition) {
        qInfo().noquote() << "[smoke] transition" << transition.title
                          << "to" << static_cast<int>(transition.to)
                          << "duration" << transition.durationMs;
    });
    service.start();

    int durationMs = qEnvironmentVariableIntValue("CLACK_SMOKE_MS");
    if (durationMs <= 0) {
        durationMs = 6000;
    }

    QTimer::singleShot(durationMs, &app, [&service, &app, &appliedEvents]() {
        const QList<Agent::Session> sessions = service.model().sessions();
        qInfo().noquote() << "[smoke] available" << service.available()
                          << "error" << service.lastError()
                          << "events" << appliedEvents
                          << "sessions" << sessions.size();
        for (int index = 0; index < qMin(5, static_cast<int>(sessions.size())); ++index) {
            const Agent::Session &session = sessions.at(index);
            qInfo().noquote() << QStringLiteral(" - [%1] %2 (%3) tool=%4")
                                     .arg(static_cast<int>(session.status))
                                     .arg(session.title, session.directory, session.tool);
        }
        app.exit(service.available() && !sessions.isEmpty() ? 0 : 1);
    });

    return app.exec();
}
