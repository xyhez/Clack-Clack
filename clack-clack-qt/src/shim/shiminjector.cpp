#include "shim/shiminjector.h"

#include <QFile>
#include <QFileInfo>
#include <QString>

namespace {

// 顺序不可颠倒：垫片依赖 qwebchannel.js 定义的全局 QWebChannel。
const QStringList kScriptFiles = {
    QStringLiteral("qwebchannel.js"),
    QStringLiteral("clack-shim.js"),
};

QString readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    return QString::fromUtf8(file.readAll());
}

} // namespace

QString ShimInjector::loadScript(const QString &shimDir, const QString &label)
{
    // 必须先于垫片执行，垫片据此决定 metadata.currentWindow.label。
    QString combined = QStringLiteral("window.__clackWindowLabel = \"%1\";\n").arg(label);
    for (const QString &name : kScriptFiles) {
        const QString path = shimDir + QLatin1Char('/') + name;
        const QString source = readFile(path);
        if (source.isEmpty()) {
            qWarning().noquote() << "[shim] 无法读取" << path;
            return QString();
        }
        combined += source;
        combined += QLatin1Char('\n');
    }
    return combined;
}
