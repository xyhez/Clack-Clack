#pragma once

#include <QWebEnginePage>

/**
 * @brief 承载前端页面，并把页面控制台消息转发到应用日志。
 *
 * QWebEnginePage::javaScriptConsoleMessage() 是 protected virtual 且没有对应信号，
 * 因此只能通过派生类重写来观察控制台输出。
 *
 * T1 阶段该转发是验收手段：用于确认 ES module 与 Web Worker 没有加载错误。
 */
class PetPage : public QWebEnginePage
{
    Q_OBJECT

public:
    /**
     * @param profile 页面使用的配置档，通常是 QWebEngineProfile::defaultProfile()。
     * @param parent  生命周期管理者。
     */
    explicit PetPage(QWebEngineProfile *profile, QObject *parent = nullptr);

protected:
    /**
     * @brief 把页面控制台消息按级别打到 qDebug / qWarning / qCritical。
     */
    void javaScriptConsoleMessage(QWebEnginePage::JavaScriptConsoleMessageLevel level,
                                  const QString &message,
                                  int lineNumber,
                                  const QString &sourceID) override;
};
