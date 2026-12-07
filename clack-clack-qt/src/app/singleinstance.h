#pragma once

#include <QObject>
#include <QString>

class QLocalServer;

/**
 * @brief 单实例守卫。
 *
 * 首个进程持有本地套接字；后续进程连接成功后通知首进程并自行退出。
 */
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    /**
     * @param key    本地套接字名，通常用应用标识。
     * @param parent 生命周期管理者。
     */
    explicit SingleInstance(const QString &key, QObject *parent = nullptr);
    ~SingleInstance() override;

    /**
     * @brief 当前进程是否为首个实例。
     */
    bool isPrimary() const;

    /**
     * @brief 通知已在运行的实例（仅非首实例调用有效）。
     */
    void notifyPrimary();

signals:
    /**
     * @brief 收到其他实例的启动请求。
     */
    void activationRequested();

private:
    QString m_key;
    QLocalServer *m_server = nullptr;
    bool m_primary = false;
};
