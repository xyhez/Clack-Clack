#include "app/singleinstance.h"

#include <QLocalServer>
#include <QLocalSocket>

namespace {

// 残留套接字可能来自异常退出的旧实例，连接失败时允许清理后重试。
constexpr int kConnectTimeoutMs = 500;

} // namespace

SingleInstance::SingleInstance(const QString &key, QObject *parent)
    : QObject(parent)
    , m_key(key)
{
    m_server = new QLocalServer(this);
    connect(m_server, &QLocalServer::newConnection, this, [this]() {
        while (QLocalSocket *socket = m_server->nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QLocalSocket::deleteLater);
            emit activationRequested();
        }
    });

    if (m_server->listen(m_key)) {
        m_primary = true;
        return;
    }

    QLocalSocket probe;
    probe.connectToServer(m_key);
    if (probe.waitForConnected(kConnectTimeoutMs)) {
        m_primary = false;
        return;
    }

    // 没有实例在监听，说明是残留套接字，清理后重试。
    QLocalServer::removeServer(m_key);
    if (m_server->listen(m_key)) {
        m_primary = true;
    }
}

SingleInstance::~SingleInstance()
{
    if (m_primary && m_server && m_server->isListening()) {
        m_server->close();
        QLocalServer::removeServer(m_key);
    }
}

bool SingleInstance::isPrimary() const
{
    return m_primary;
}

void SingleInstance::notifyPrimary()
{
    if (m_primary) {
        return;
    }

    QLocalSocket socket;
    socket.connectToServer(m_key);
    if (socket.waitForConnected(kConnectTimeoutMs)) {
        socket.write(QByteArrayLiteral("activate"));
        socket.flush();
        socket.waitForBytesWritten(kConnectTimeoutMs);
        socket.disconnectFromServer();
    }
}
