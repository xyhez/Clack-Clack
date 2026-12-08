#include "updater/assetupdater.h"

#include "updater/ed25519.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace {

// 资产通道专用 ed25519 公钥（32 字节，base64）。与上游应用更新公钥相互独立：
// 下发的是会被前端执行的脚本，必须用自有密钥签名，不能复用上游密钥。
const QByteArray kDefaultPublicKeyBase64 = QByteArrayLiteral("3Ocxhz+posFFKcPiyYvgfscx6scvxrqrAt9I2kScfYA=");

// 默认清单地址：与本仓库 qt-linux 分支同名，便于自建通道。
const QString kDefaultManifestSource =
    QStringLiteral("https://raw.githubusercontent.com/xyhez/Clack-Clack/qt-linux/assets-manifest.json");

constexpr int kTimeoutMs = 8000;
const QByteArray kUserAgent = QByteArrayLiteral("Clack-Clack-Linux/0.2.41 assets");

QByteArray decodeBase64(const QByteArray &text)
{
    return QByteArray::fromBase64(text.trimmed());
}

// 比较形如 0.2.41 的版本号，返回负数、0 或正数。
int compareVersions(const QString &left, const QString &right)
{
    const QStringList leftParts = left.split(QLatin1Char('.'));
    const QStringList rightParts = right.split(QLatin1Char('.'));
    const int count = qMax(leftParts.size(), rightParts.size());

    for (int index = 0; index < count; ++index) {
        const int leftValue = index < leftParts.size() ? leftParts.at(index).toInt() : 0;
        const int rightValue = index < rightParts.size() ? rightParts.at(index).toInt() : 0;
        if (leftValue != rightValue) {
            return leftValue < rightValue ? -1 : 1;
        }
    }
    return 0;
}

// 清单里的路径会被写到用户目录并被前端加载，必须是根目录下的相对路径。
bool isSafeRelativePath(const QString &path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\'))) {
        return false;
    }
    if (path.contains(QStringLiteral("..")) || path.contains(QLatin1Char(':'))) {
        return false;
    }

    const QStringList segments = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (segments.isEmpty()) {
        return false;
    }
    for (const QString &segment : segments) {
        if (segment == QStringLiteral(".") || segment == QStringLiteral("..")) {
            return false;
        }
    }
    return !QFileInfo(path).isAbsolute();
}

} // namespace

AssetUpdater::AssetUpdater(const QString &targetDir, QObject *parent)
    : QObject(parent)
    , m_targetDir(targetDir)
{
    const QString overrideUrl = qEnvironmentVariable("CLACK_ASSET_MANIFEST_URL");
    if (overrideUrl.isEmpty()) {
        m_sources << kDefaultManifestSource;
    } else {
        m_sources = overrideUrl.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    }
}

void AssetUpdater::check()
{
    m_lastError.clear();
    m_signatureFailed = false;
    m_sourceIndex = 0;
    tryNextSource();
}

void AssetUpdater::tryNextSource()
{
    if (m_sourceIndex >= m_sources.size()) {
        emit failed(m_signatureFailed ? QStringLiteral("资产清单签名校验失败") : m_lastError);
        return;
    }

    m_currentSource = m_sources.at(m_sourceIndex);
    QNetworkRequest request{QUrl(m_currentSource)};
    request.setTransferTimeout(kTimeoutMs);
    request.setRawHeader("User-Agent", kUserAgent);

    m_manifestReply = m_network.get(request);
    connect(m_manifestReply, &QNetworkReply::finished, this, &AssetUpdater::handleManifestReply);
}

void AssetUpdater::handleManifestReply()
{
    QNetworkReply *reply = m_manifestReply;
    m_manifestReply = nullptr;
    if (!reply) {
        return;
    }
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = QStringLiteral("%1: %2").arg(m_currentSource, reply->errorString());
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    m_manifestBytes = reply->readAll();

    QNetworkRequest request{QUrl(m_currentSource + QStringLiteral(".sig"))};
    request.setTransferTimeout(kTimeoutMs);
    request.setRawHeader("User-Agent", kUserAgent);
    m_signatureReply = m_network.get(request);
    connect(m_signatureReply, &QNetworkReply::finished, this, &AssetUpdater::handleSignatureReply);
}

void AssetUpdater::handleSignatureReply()
{
    QNetworkReply *reply = m_signatureReply;
    m_signatureReply = nullptr;
    if (!reply) {
        return;
    }
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        m_lastError = QStringLiteral("%1.sig: %2").arg(m_currentSource, reply->errorString());
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    if (!verifySignature(m_manifestBytes, reply->readAll())) {
        m_signatureFailed = true;
        m_lastError = QStringLiteral("资产清单签名校验失败");
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(m_manifestBytes);
    if (!document.isObject()) {
        m_lastError = QStringLiteral("资产清单解析失败");
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    m_manifest = document.object();
    emitCheckResult(m_manifest);
}

bool AssetUpdater::verifySignature(const QByteArray &manifest, const QByteArray &signatureBase64) const
{
    const QByteArray keyBase64 = qEnvironmentVariable("CLACK_ASSET_PUBLIC_KEY").isEmpty()
        ? kDefaultPublicKeyBase64
        : qEnvironmentVariable("CLACK_ASSET_PUBLIC_KEY").toUtf8();
    return Ed25519::verify(manifest, decodeBase64(signatureBase64), decodeBase64(keyBase64));
}

QString AssetUpdater::localVersion() const
{
    const QString statePath = QDir::cleanPath(m_targetDir + QStringLiteral("/../assets-state.json"));
    QFile file(statePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QStringLiteral("0");
    }
    const QJsonObject state = QJsonDocument::fromJson(file.readAll()).object();
    return state.value(QStringLiteral("version")).toString(QStringLiteral("0"));
}

void AssetUpdater::saveLocalVersion(const QString &version) const
{
    const QString statePath = QDir::cleanPath(m_targetDir + QStringLiteral("/../assets-state.json"));
    QDir().mkpath(QFileInfo(statePath).absolutePath());

    QJsonObject state;
    state.insert(QStringLiteral("version"), version);
    QFile file(statePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning().noquote() << "[assets] 无法写入资产版本状态" << statePath;
        return;
    }
    file.write(QJsonDocument(state).toJson(QJsonDocument::Compact));
}

void AssetUpdater::emitCheckResult(const QJsonObject &manifest)
{
    const QString latest = manifest.value(QStringLiteral("version")).toString();
    const QJsonArray files = manifest.value(QStringLiteral("files")).toArray();

    qint64 total = 0;
    bool pathsSafe = true;
    for (const QJsonValue &value : files) {
        const QJsonObject entry = value.toObject();
        if (!isSafeRelativePath(entry.value(QStringLiteral("path")).toString())) {
            pathsSafe = false;
            break;
        }
        total += static_cast<qint64>(entry.value(QStringLiteral("size")).toDouble());
    }

    const QString current = localVersion();
    const bool available = pathsSafe && !files.isEmpty() && compareVersions(latest, current) > 0;

    QJsonObject info;
    info.insert(QStringLiteral("current"), current);
    info.insert(QStringLiteral("available"), available);
    info.insert(QStringLiteral("version"), latest);
    info.insert(QStringLiteral("notes"), manifest.value(QStringLiteral("notes")));
    info.insert(QStringLiteral("files"), files.size());
    info.insert(QStringLiteral("size"), available ? QJsonValue(total) : QJsonValue());

    if (!pathsSafe) {
        qWarning().noquote() << "[assets] 资产清单包含非法路径，已忽略本次更新";
    }

    emit checkFinished(info);
}

QString AssetUpdater::resolveFileUrl(const QString &path) const
{
    if (path.startsWith(QStringLiteral("http://")) || path.startsWith(QStringLiteral("https://"))) {
        return path;
    }

    // 相对路径按清单地址所在目录解析，这样清单与文件可以放在任意静态服务上。
    QUrl base(m_currentSource);
    const QString directory = base.adjusted(QUrl::RemoveFilename).toString();
    return directory + path;
}

void AssetUpdater::download()
{
    if (m_manifest.isEmpty()) {
        emit failed(QStringLiteral("请先检查资产更新"));
        return;
    }

    const QJsonArray files = m_manifest.value(QStringLiteral("files")).toArray();
    if (files.isEmpty()) {
        emit failed(QStringLiteral("资产清单中没有文件"));
        return;
    }
    for (const QJsonValue &value : files) {
        if (!isSafeRelativePath(value.toObject().value(QStringLiteral("path")).toString())) {
            emit failed(QStringLiteral("资产清单包含非法路径"));
            return;
        }
    }

    m_files = files;
    m_fileIndex = 0;
    m_bytesDone = 0;
    m_totalBytes = 0;
    for (const QJsonValue &value : m_files) {
        m_totalBytes += static_cast<qint64>(value.toObject().value(QStringLiteral("size")).toDouble());
    }

    m_cancel.store(false);
    QDir().mkpath(m_targetDir);
    startNextFile();
}

void AssetUpdater::startNextFile()
{
    if (m_fileIndex >= m_files.size()) {
        const QString version = m_manifest.value(QStringLiteral("version")).toString();
        saveLocalVersion(version);

        QJsonObject result;
        result.insert(QStringLiteral("version"), version);
        result.insert(QStringLiteral("files"), m_files.size());
        result.insert(QStringLiteral("path"), m_targetDir);
        emit downloadFinished(result);
        return;
    }

    const QJsonObject entry = m_files.at(m_fileIndex).toObject();
    m_currentPath = entry.value(QStringLiteral("path")).toString();
    m_expectedSha256 = entry.value(QStringLiteral("sha256")).toString().toLower();
    m_expectedSize = static_cast<qint64>(entry.value(QStringLiteral("size")).toDouble());

    m_tempPath = m_targetDir + QStringLiteral("/.clack-asset-tmp-") + QFileInfo(m_currentPath).fileName();
    m_file = new QFile(m_tempPath, this);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_file;
        m_file = nullptr;
        emit failed(QStringLiteral("无法写入 %1").arg(m_tempPath));
        return;
    }

    QNetworkRequest request{QUrl(resolveFileUrl(m_currentPath))};
    request.setTransferTimeout(kTimeoutMs);
    request.setRawHeader("User-Agent", kUserAgent);
    m_fileReply = m_network.get(request);

    connect(m_fileReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_fileReply || !m_file) {
            return;
        }
        m_file->write(m_fileReply->readAll());

        QJsonObject payload;
        payload.insert(QStringLiteral("index"), m_fileIndex);
        payload.insert(QStringLiteral("count"), m_files.size());
        payload.insert(QStringLiteral("file"), m_currentPath);
        payload.insert(QStringLiteral("downloaded"), m_bytesDone + m_file->size());
        payload.insert(QStringLiteral("total"), m_totalBytes);
        emit progress(payload);
    });

    connect(m_fileReply, &QNetworkReply::finished, this, &AssetUpdater::handleFileReply);
}

void AssetUpdater::failCurrentFile(const QString &message)
{
    if (m_file) {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    if (!m_tempPath.isEmpty()) {
        QFile::remove(m_tempPath);
        m_tempPath.clear();
    }
    emit failed(message);
}

void AssetUpdater::handleFileReply()
{
    QNetworkReply *reply = m_fileReply;
    m_fileReply = nullptr;
    if (!reply) {
        return;
    }
    reply->deleteLater();

    if (!m_file) {
        return;
    }
    m_file->write(reply->readAll());
    m_file->close();

    const bool cancelled = m_cancel.load();
    const qint64 size = m_file->size();
    delete m_file;
    m_file = nullptr;

    if (cancelled) {
        failCurrentFile(QStringLiteral("资产下载已取消"));
        return;
    }
    if (reply->error() != QNetworkReply::NoError) {
        failCurrentFile(QStringLiteral("%1: %2").arg(m_currentPath, reply->errorString()));
        return;
    }
    if (m_expectedSize > 0 && size != m_expectedSize) {
        failCurrentFile(QStringLiteral("%1 大小校验失败").arg(m_currentPath));
        return;
    }

    QFile file(m_tempPath);
    if (!file.open(QIODevice::ReadOnly)) {
        failCurrentFile(QStringLiteral("无法读取 %1").arg(m_currentPath));
        return;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    const bool hashed = hash.addData(&file);
    file.close();
    if (!hashed) {
        failCurrentFile(QStringLiteral("%1 校验失败").arg(m_currentPath));
        return;
    }
    if (QString::fromLatin1(hash.result().toHex()).compare(m_expectedSha256, Qt::CaseInsensitive) != 0) {
        failCurrentFile(QStringLiteral("%1 sha256 校验失败").arg(m_currentPath));
        return;
    }

    // 校验全部通过后才覆盖目标文件，避免半成品被前端加载。
    const QString target = m_targetDir + QLatin1Char('/') + m_currentPath;
    QDir().mkpath(QFileInfo(target).absolutePath());
    QFile::remove(target);
    if (!QFile::rename(m_tempPath, target)) {
        failCurrentFile(QStringLiteral("无法写入 %1").arg(target));
        return;
    }
    m_tempPath.clear();

    m_bytesDone += size;
    ++m_fileIndex;
    startNextFile();
}

void AssetUpdater::cancel()
{
    m_cancel.store(true);
    if (m_fileReply) {
        m_fileReply->abort();
    }
}
