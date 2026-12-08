#include "assetserver/assetrequesthandler.h"

#include <QBuffer>
#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QMimeType>
#include <QString>
#include <QWebEngineUrlRequestJob>

namespace {

// 前端只用这四类扩展名，显式给出 MIME 以免 QMimeDatabase 在个别系统上
// 把 js 识别成 text/plain（ES module 要求 JS MIME）。
QByteArray mimeTypeForSuffix(const QString &suffix)
{
    static const QMimeDatabase database;
    const QByteArray suffixLower = suffix.toLower().toUtf8();

    if (suffixLower == "html") {
        return QByteArrayLiteral("text/html; charset=utf-8");
    }
    if (suffixLower == "js" || suffixLower == "mjs") {
        return QByteArrayLiteral("text/javascript; charset=utf-8");
    }
    if (suffixLower == "css") {
        return QByteArrayLiteral("text/css; charset=utf-8");
    }
    if (suffixLower == "wav") {
        return QByteArrayLiteral("audio/wav");
    }
    if (suffixLower == "json") {
        return QByteArrayLiteral("application/json; charset=utf-8");
    }

    const QMimeType type = database.mimeTypeForFile(QStringLiteral("file.") + suffix);
    return type.isValid() ? type.name().toUtf8() : QByteArrayLiteral("application/octet-stream");
}

} // namespace

AssetRequestHandler::AssetRequestHandler(const QStringList &rootDirs, QObject *parent)
    : QWebEngineUrlSchemeHandler(parent)
    , m_rootDirs(rootDirs)
{
}

void AssetRequestHandler::requestStarted(QWebEngineUrlRequestJob *job)
{
    if (!job) {
        return;
    }

    QString path = job->requestUrl().path();
    if (path.isEmpty() || path == QStringLiteral("/")) {
        path = QStringLiteral("/index.html");
    }

    // 拒绝路径穿越：只允许根目录下的相对路径。
    if (path.contains(QStringLiteral(".."))) {
        job->fail(QWebEngineUrlRequestJob::UrlInvalid);
        return;
    }

    // 按根目录优先级依次查找，远程下发的用户目录优先于内置目录。
    QString absolutePath;
    for (const QString &rootDir : m_rootDirs) {
        if (rootDir.isEmpty()) {
            continue;
        }
        const QString candidate = rootDir + path;
        if (QFileInfo(candidate).isFile()) {
            absolutePath = candidate;
            break;
        }
    }

    if (absolutePath.isEmpty()) {
        job->fail(QWebEngineUrlRequestJob::UrlNotFound);
        return;
    }

    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) {
        job->fail(QWebEngineUrlRequestJob::RequestFailed);
        return;
    }

    const QByteArray data = file.readAll();
    file.close();

    // 设备不归 WebEngine 所有，且会在另一线程被读取，因此挂在 job 下随其销毁。
    auto *buffer = new QBuffer(job);
    buffer->setData(data);
    buffer->open(QIODevice::ReadOnly);

    job->reply(mimeTypeForSuffix(QFileInfo(absolutePath).suffix()), buffer);
}
