#include "agent/agentmodel.h"
#include "agent/agentreply.h"
#include "agent/opencodeconfig.h"
#include "agent/sseparser.h"

#include <QtTest>

using namespace Agent;

namespace {

QJsonObject makeSession(const QString &id, const QString &title, const QString &outcome, double updated)
{
    QJsonObject time{{QStringLiteral("created"), 1.0}, {QStringLiteral("updated"), updated}};
    QJsonObject location{{QStringLiteral("directory"), QStringLiteral("/tmp/project")}};
    QJsonObject session{
        {QStringLiteral("id"), id},
        {QStringLiteral("title"), title},
        {QStringLiteral("time"), time},
        {QStringLiteral("location"), location},
    };
    if (!outcome.isEmpty()) {
        session.insert(QStringLiteral("outcome"), outcome);
    }
    return session;
}

QJsonObject makeActive(const QStringList &ids)
{
    QJsonObject active;
    for (const QString &id : ids) {
        active.insert(id, QJsonObject{{QStringLiteral("type"), QStringLiteral("running")}});
    }
    return active;
}

QJsonObject makeEvent(const QString &type, const QString &sessionID, qint64 created = 0,
                      const QJsonObject &extra = QJsonObject())
{
    QJsonObject data = extra;
    data.insert(QStringLiteral("sessionID"), sessionID);
    QJsonObject event{{QStringLiteral("type"), type}, {QStringLiteral("data"), data}};
    if (created > 0) {
        event.insert(QStringLiteral("created"), static_cast<double>(created));
    }
    return event;
}

} // namespace

class AgentModelTest : public QObject
{
    Q_OBJECT

private slots:
    void snapshotMapsStatus();
    void activeWinsOverOutcome();
    void snapshotKeepsWaitingWhileActive();
    void snapshotDoesNotNotify();
    void completionNotifiesWithDuration();
    void duplicateCompletionIsCooldownLimited();
    void permissionFlow();
    void formFlow();
    void pendingHydration();
    void hydrationRealIDThenReply();
    void hydrationEmptyClearsEventRequest();
    void hydrationStaleResponseIgnored();
    void hydrationClearsPermissionWhileAnswerPending();
    void activeSessionOutsideList();
    void blockedGhostRemovedAfterLimit();
    void repeatedPermissionRequestNotifiesAgain();
    void twoPermissionsOneReplyKeepsWaiting();
    void parallelPermissionAndAnswer();
    void duplicateFormRequestNotifiesOnce();
    void toolNameTrackedAndCleared();
    void completionKeepsToolInTransition();
    void idleAfterTerminalIgnored();
    void orderingPutsBlockedFirst();
    void deletedSessionRemoved();
    void snapshotDropsVanishedSession();
    void sseParserIgnoresHeartbeat();
    void sseParserHandlesSplitFrames();
    void sseParserHandlesCrlfAndMultipleFrames();
    void endpointParsing();
    void endpointRejectsIncomplete();
    void statePathHonoursXdg();
    void assistantReplyExtraction();
};

void AgentModelTest::snapshotMapsStatus()
{
    Model model;
    const QJsonArray sessions{
        makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QString(), 1000),
        makeSession(QStringLiteral("b"), QStringLiteral("Beta"), QStringLiteral("succeeded"), 900),
        makeSession(QStringLiteral("c"), QStringLiteral("Gamma"), QStringLiteral("failed"), 800),
    };
    model.applySnapshot(sessions, makeActive({QStringLiteral("a")}), 5000);

    QVERIFY(model.find(QStringLiteral("a")) != nullptr);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
    QCOMPARE(model.find(QStringLiteral("b"))->status, Status::Succeeded);
    QCOMPARE(model.find(QStringLiteral("c"))->status, Status::Failed);
    QCOMPARE(model.find(QStringLiteral("a"))->title, QStringLiteral("Alpha"));
}

void AgentModelTest::activeWinsOverOutcome()
{
    Model model;
    const QJsonArray sessions{
        makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QStringLiteral("succeeded"), 1000),
    };
    model.applySnapshot(sessions, makeActive({QStringLiteral("a")}), 2000);

    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::snapshotKeepsWaitingWhileActive()
{
    Model model;
    QJsonArray sessions{makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QString(), 1000)};
    model.applySnapshot(sessions, makeActive({QStringLiteral("a")}), 1000);
    model.applyEvent(makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1100), 1100);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    model.applySnapshot(sessions, makeActive({QStringLiteral("a")}), 2000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    model.applySnapshot(sessions, QJsonObject(), 3000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Idle);
}

void AgentModelTest::snapshotDoesNotNotify()
{
    Model model;
    const QJsonArray sessions{
        makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QStringLiteral("succeeded"), 1000),
    };
    model.applySnapshot(sessions, QJsonObject(), 2000);
    QVERIFY(model.takeTransitions().isEmpty());
}

void AgentModelTest::completionNotifiesWithDuration()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 1000), 1000);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 4000), 4000);

    const QList<Transition> transitions = model.takeTransitions();
    QCOMPARE(transitions.size(), 1);
    QCOMPARE(transitions.first().to, Status::Succeeded);
    QCOMPARE(transitions.first().durationMs, static_cast<qint64>(3000));
}

void AgentModelTest::duplicateCompletionIsCooldownLimited()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 1000), 1000);
    QCOMPARE(model.takeTransitions().size(), 1);

    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 1500), 1500);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 2500), 2500);
    QVERIFY(model.takeTransitions().isEmpty());

    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 3000), 3000);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 5000), 5000);
    QCOMPARE(model.takeTransitions().size(), 1);
}

void AgentModelTest::permissionFlow()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1000), 1000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);
    QCOMPARE(model.takeTransitions().size(), 1);

    model.applyEvent(makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 2000), 2000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
    QVERIFY(model.takeTransitions().isEmpty());
}

void AgentModelTest::formFlow()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1000), 1000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingAnswer);
    QCOMPARE(model.takeTransitions().size(), 1);

    model.applyEvent(makeEvent(QStringLiteral("form.replied"), QStringLiteral("a"), 2000), 2000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);

    // 已经解除等待后再收到回复事件，不应该把空闲会话拉回运行中。
    model.applyEvent(makeEvent(QStringLiteral("session.idle"), QStringLiteral("a"), 3000), 3000);
    model.applyEvent(makeEvent(QStringLiteral("form.replied"), QStringLiteral("a"), 4000), 4000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Idle);
}

void AgentModelTest::toolNameTrackedAndCleared()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(
        makeEvent(QStringLiteral("session.tool.input.started"), QStringLiteral("a"), 1000,
                  QJsonObject{{QStringLiteral("name"), QStringLiteral("edit")}}),
        1000);
    QCOMPARE(model.find(QStringLiteral("a"))->tool, QStringLiteral("edit"));

    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 2000), 2000);
    QVERIFY(model.find(QStringLiteral("a"))->tool.isEmpty());
}

void AgentModelTest::completionKeepsToolInTransition()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(
        makeEvent(QStringLiteral("session.tool.input.started"), QStringLiteral("a"), 500,
                  QJsonObject{{QStringLiteral("name"), QStringLiteral("bash")}}),
        500);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 1000), 1000);

    const QList<Transition> transitions = model.takeTransitions();
    QCOMPARE(transitions.size(), 1);
    QCOMPARE(transitions.first().tool, QStringLiteral("bash"));
}

void AgentModelTest::idleAfterTerminalIgnored()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(makeEvent(QStringLiteral("session.execution.succeeded"), QStringLiteral("a"), 1000), 1000);
    model.applyEvent(makeEvent(QStringLiteral("session.idle"), QStringLiteral("a"), 2000), 2000);

    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Succeeded);
}

void AgentModelTest::pendingHydration()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.takeTransitions();

    model.reconcilePending(QStringLiteral("a"), true, {QStringLiteral("per1")}, 900, 1000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);
    QCOMPARE(model.takeTransitions().size(), 1);

    model.reconcilePending(QStringLiteral("a"), true, QStringList(), 1500, 2000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);

    model.reconcilePending(QStringLiteral("a"), false, {QStringLiteral("f1")}, 2500, 3000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingAnswer);
    QCOMPARE(model.takeTransitions().size(), 1);

    model.reconcilePending(QStringLiteral("a"), false, QStringList(), 3500, 4000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::hydrationRealIDThenReply()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.reconcilePending(QStringLiteral("a"), true, {QStringLiteral("per1")}, 900, 1000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("per1")}}),
        1100);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::hydrationEmptyClearsEventRequest()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 1000), 1000);
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 2000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        2000);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    // 补查结果为空，说明期间已经在别处回复；应清掉事件写入的请求。
    model.reconcilePending(QStringLiteral("a"), true, QStringList(), 2100, 2200);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::hydrationStaleResponseIgnored()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 1000), 1000);
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 2000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        2000);

    // 补查是在 1500 发出的，之后已经有新事件，空结果不可信。
    model.reconcilePending(QStringLiteral("a"), true, QStringList(), 1500, 2200);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);
}

void AgentModelTest::hydrationClearsPermissionWhileAnswerPending()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1000);
    model.applyEvent(
        makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("form"), QJsonObject{{QStringLiteral("id"), QStringLiteral("f1")}}}}),
        1100);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);
    model.takeTransitions();

    // 权限已在别处回复，补查为空；剩下的提问应成为新的等待态。
    model.reconcilePending(QStringLiteral("a"), true, QStringList(), 1200, 1300);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingAnswer);
}

void AgentModelTest::activeSessionOutsideList()
{
    Model model;
    model.applySnapshot({makeSession(QStringLiteral("listed"), QStringLiteral("Listed"), QString(), 1000)},
                        makeActive({QStringLiteral("outside")}), 2000);

    QVERIFY(model.find(QStringLiteral("outside")) != nullptr);
    QCOMPARE(model.find(QStringLiteral("outside"))->status, Status::Running);
}

void AgentModelTest::blockedGhostRemovedAfterLimit()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 1000), 1000);
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1100);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    for (int index = 0; index < 9; ++index) {
        model.applySnapshot(QJsonArray(), QJsonObject(), 2000 + index);
    }
    QVERIFY(model.find(QStringLiteral("a")) != nullptr);

    model.applySnapshot(QJsonArray(), QJsonObject(), 3000);
    QVERIFY(model.find(QStringLiteral("a")) == nullptr);
}

void AgentModelTest::twoPermissionsOneReplyKeepsWaiting()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1000);
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req2")}}),
        1100);
    QCOMPARE(model.takeTransitions().size(), 2);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 1200,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1200);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 1300,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req2")}}),
        1300);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::parallelPermissionAndAnswer()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1000);
    model.applyEvent(
        makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("form"), QJsonObject{{QStringLiteral("id"), QStringLiteral("f1")}}}}),
        1100);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);
    QCOMPARE(model.takeTransitions().size(), 2);

    // 先回复低优先级的提问，状态仍应停留在权限等待。
    model.applyEvent(
        makeEvent(QStringLiteral("form.replied"), QStringLiteral("a"), 1200,
                  QJsonObject{{QStringLiteral("form"), QJsonObject{{QStringLiteral("id"), QStringLiteral("f1")}}}}),
        1200);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::WaitingPermission);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 1300,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1300);
    QCOMPARE(model.find(QStringLiteral("a"))->status, Status::Running);
}

void AgentModelTest::duplicateFormRequestNotifiesOnce()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);

    const QJsonObject formID{{QStringLiteral("form"), QJsonObject{{QStringLiteral("id"), QStringLiteral("f1")}}}};
    model.applyEvent(makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1000, formID), 1000);
    model.applyEvent(makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1100, formID), 1100);
    QCOMPARE(model.takeTransitions().size(), 1);

    const QJsonObject otherForm{{QStringLiteral("form"), QJsonObject{{QStringLiteral("id"), QStringLiteral("f2")}}}};
    model.applyEvent(makeEvent(QStringLiteral("form.created"), QStringLiteral("a"), 1200, otherForm), 1200);
    QCOMPARE(model.takeTransitions().size(), 1);
}

void AgentModelTest::repeatedPermissionRequestNotifiesAgain()
{
    Model model;
    model.applyEvent(makeEvent(QStringLiteral("session.execution.started"), QStringLiteral("a"), 0), 0);

    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1000,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1000);
    QCOMPARE(model.takeTransitions().size(), 1);

    // 同一个请求重复上报不应重复提醒。
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1100,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1100);
    QVERIFY(model.takeTransitions().isEmpty());

    model.applyEvent(
        makeEvent(QStringLiteral("permission.replied"), QStringLiteral("a"), 1200,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req1")}}),
        1200);

    // 解除后很快又来一个新的请求，必须再提醒一次。
    model.applyEvent(
        makeEvent(QStringLiteral("permission.asked"), QStringLiteral("a"), 1400,
                  QJsonObject{{QStringLiteral("id"), QStringLiteral("req2")}}),
        1400);
    QCOMPARE(model.takeTransitions().size(), 1);
}

void AgentModelTest::orderingPutsBlockedFirst()
{
    Model model;
    const QJsonArray sessions{
        makeSession(QStringLiteral("run"), QStringLiteral("Running"), QString(), 1000),
        makeSession(QStringLiteral("done"), QStringLiteral("Done"), QStringLiteral("succeeded"), 2000),
        makeSession(QStringLiteral("wait"), QStringLiteral("Waiting"), QString(), 500),
    };
    model.applySnapshot(sessions, makeActive({QStringLiteral("run"), QStringLiteral("wait")}), 3000);
    model.applyEvent(makeEvent(QStringLiteral("permission.asked"), QStringLiteral("wait"), 3100), 3100);

    const QList<Session> ordered = model.sessions();
    QCOMPARE(ordered.size(), 3);
    QCOMPARE(ordered.at(0).id, QStringLiteral("wait"));
    QCOMPARE(ordered.at(1).id, QStringLiteral("run"));
    QCOMPARE(ordered.at(2).id, QStringLiteral("done"));
}

void AgentModelTest::deletedSessionRemoved()
{
    Model model;
    model.applySnapshot({makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QString(), 1)},
                        makeActive({QStringLiteral("a")}), 1000);
    QVERIFY(model.find(QStringLiteral("a")) != nullptr);

    model.applyEvent(makeEvent(QStringLiteral("session.deleted"), QStringLiteral("a"), 2000), 2000);
    QVERIFY(model.find(QStringLiteral("a")) == nullptr);
}

void AgentModelTest::snapshotDropsVanishedSession()
{
    Model model;
    model.applySnapshot({makeSession(QStringLiteral("a"), QStringLiteral("Alpha"), QString(), 1)}, QJsonObject(),
                        1000);
    QVERIFY(model.find(QStringLiteral("a")) != nullptr);

    model.applySnapshot(QJsonArray(), QJsonObject(), 2000);
    model.applySnapshot(QJsonArray(), QJsonObject(), 3000);
    QVERIFY(model.find(QStringLiteral("a")) != nullptr);

    model.applySnapshot(QJsonArray(), QJsonObject(), 4000);
    QVERIFY(model.find(QStringLiteral("a")) == nullptr);
}

void AgentModelTest::sseParserIgnoresHeartbeat()
{
    SseParser parser;
    parser.append(": heartbeat\n\n");
    QVERIFY(parser.takeEvents().isEmpty());
}

void AgentModelTest::sseParserHandlesSplitFrames()
{
    SseParser parser;
    parser.append("data: {\"type\":\"a\"");
    QVERIFY(parser.takeEvents().isEmpty());

    parser.append("}\n\n");
    const QList<QJsonObject> events = parser.takeEvents();
    QCOMPARE(events.size(), 1);
    QCOMPARE(events.first().value(QStringLiteral("type")).toString(), QStringLiteral("a"));
}

void AgentModelTest::sseParserHandlesCrlfAndMultipleFrames()
{
    SseParser parser;
    parser.append("data: {\"type\":\"a\"}\r\n\r\ndata: {\"type\":\"b\"}\r\n\r\n");
    const QList<QJsonObject> events = parser.takeEvents();
    QCOMPARE(events.size(), 2);
    QCOMPARE(events.at(0).value(QStringLiteral("type")).toString(), QStringLiteral("a"));
    QCOMPARE(events.at(1).value(QStringLiteral("type")).toString(), QStringLiteral("b"));
}

void AgentModelTest::endpointParsing()
{
    const Endpoint endpoint =
        parseEndpoint("{\"url\":\"http://127.0.0.1:4096/\",\"password\":\"secret\"}");
    QVERIFY(endpoint.isValid());
    QCOMPARE(endpoint.url, QStringLiteral("http://127.0.0.1:4096"));
    QCOMPARE(endpoint.password, QStringLiteral("secret"));
}

void AgentModelTest::endpointRejectsIncomplete()
{
    QVERIFY(!parseEndpoint("{\"url\":\"http://127.0.0.1:4096\"}").isValid());
    QVERIFY(!parseEndpoint("{\"password\":\"secret\"}").isValid());
    QVERIFY(!parseEndpoint("not json").isValid());
}

void AgentModelTest::statePathHonoursXdg()
{
    const QByteArray previous = qgetenv("XDG_STATE_HOME");
    qputenv("XDG_STATE_HOME", QByteArrayLiteral("/tmp/clack-state-test"));
    QCOMPARE(serviceStatePath(), QStringLiteral("/tmp/clack-state-test/opencode/service.json"));
    if (previous.isEmpty()) {
        qunsetenv("XDG_STATE_HOME");
    } else {
        qputenv("XDG_STATE_HOME", previous);
    }
}

void AgentModelTest::assistantReplyExtraction()
{
    const QByteArray json = R"({"data":[
        {"type":"idle","content":[]},
        {"type":"assistant","content":[
            {"type":"reasoning","text":"think"},
            {"type":"text","text":"第一段"},
            {"type":"text","text":"最终回复"}
        ]},
        {"type":"assistant","content":[{"type":"text","text":"更早的回复"}]}
    ]})";
    QCOMPARE(lastAssistantText(json), QStringLiteral("最终回复"));
    QCOMPARE(lastAssistantText(QByteArrayLiteral("{\"data\":[]}")), QString());
    QCOMPARE(lastAssistantText(QByteArrayLiteral("not json")), QString());
}

QTEST_GUILESS_MAIN(AgentModelTest)

#include "agentmodel_test.moc"
