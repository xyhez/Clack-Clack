#include "window/petpage.h"

#include <QDebug>
#include <QString>

PetPage::PetPage(QWebEngineProfile *profile, QObject *parent)
    : QWebEnginePage(profile, parent)
{
}

void PetPage::javaScriptConsoleMessage(QWebEnginePage::JavaScriptConsoleMessageLevel level,
                                       const QString &message,
                                       int lineNumber,
                                       const QString &sourceID)
{
    const QString text = QStringLiteral("%1:%2 %3").arg(sourceID, QString::number(lineNumber), message);

    switch (level) {
    case QWebEnginePage::ErrorMessageLevel:
        qCritical().noquote() << "[web]" << text;
        break;
    case QWebEnginePage::WarningMessageLevel:
        qWarning().noquote() << "[web]" << text;
        break;
    case QWebEnginePage::InfoMessageLevel:
        qDebug().noquote() << "[web]" << text;
        break;
    }

    // 不调用基类实现：基类会再打印一次 js: 前缀的同一消息。
}
