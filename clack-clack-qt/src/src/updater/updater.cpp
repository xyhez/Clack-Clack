#include "updater/updater.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>

#include <openssl/evp.h>

namespace {

// ed25519 公钥：二进制中紧邻更新地址的 32 字节，注意其前导 `R` 属于前一个字符串。
const QByteArray kPublicKeyBase64 = QByteArrayLiteral("khDm1TiyNrxVZXTKAB2t4OpQctDpG0W/xs9xMAMDRog=");

const QStringList kManifestSources = {
    QStringLiteral("https://raw.githubusercontent.com/Chingyim/Clack-Clack/main/latest.json"),
    QStringLiteral("https://gitee.com/chingyim/clack-clack/raw/master/latest.json"),
};

const QString kReleaseBase = QStringLiteral("https://github.com/Chingyim/Clack-Clack/releases/download");

// 请求超时与 User-Agent。
constexpr int kTimeoutMs = 8000;
const QByteArray kUserAgent = QByteArrayLiteral("Clack-Clack-Linux/0.2.41");

QByteArray decodeBase64(const QByteArray &text)
{
    return QByteArray::fromBase64(text.trimmed());
}

bool verifyEd25519(const QByteArray &message, const QByteArray &signature, const QByteArray &publicKey)
{
    if (signature.size() != 64 || publicKey.size() != 32) {
        return false;
    }

    EVP_PKEY *key = EVP_PKEY_new_raw_public_key(
        EVP_PKEY_ED25519, nullptr, reinterpret_cast<const unsigned char *>(publicKey.constData()),
        static_cast<size_t>(publicKey.size()));
    if (!key) {
        return false;
    }

    EVP_MD_CTX *context = EVP_MD_CTX_new();
    bool verified = false;
    if (context && EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key) == 1) {
        verified = EVP_DigestVerify(context, reinterpret_cast<const unsigned char *>(signature.constData()),
                                    static_cast<size_t>(signature.size()),
                                    reinterpret_cast<const unsigned char *>(message.constData()),
                                    static_cast<size_t>(message.size()))
            == 1;
    }

    if (context) {
        EVP_MD_CTX_free(context);
    }
    EVP_PKEY_free(key);
    return verified;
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

} // namespace

Updater::Updater(const QString &currentVersion, QObject *parent)
    : QObject(parent)
    , m_currentVersion(currentVersion)
{
}

void Updater::check()
{
    m_lastError.clear();
    m_signatureFailed = false;
    m_sourceIndex = 0;
    tryNextSource();
}

void Updater::tryNextSource()
{
    if (m_sourceIndex >= kManifestSources.size()) {
        emit failed(m_signatureFailed ? QStringLiteral("更新清单签名校验失败") : m_lastError);
        return;
    }

    m_currentSource = kManifestSources.at(m_sourceIndex);
    QNetworkRequest request{QUrl(m_currentSource)};
    request.setTransferTimeout(kTimeoutMs);
    request.setRawHeader("User-Agent", kUserAgent);

    m_manifestReply = m_network.get(request);
    connect(m_manifestReply, &QNetworkReply::finished, this, &Updater::handleManifestReply);
}

void Updater::handleManifestReply()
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
    connect(m_signatureReply, &QNetworkReply::finished, this, &Updater::handleSignatureReply);
}

void Updater::handleSignatureReply()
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
        m_lastError = QStringLiteral("更新清单签名校验失败");
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(m_manifestBytes);
    if (!document.isObject()) {
        m_lastError = QStringLiteral("更新清单解析失败");
        ++m_sourceIndex;
        tryNextSource();
        return;
    }

    m_manifest = document.object();
    emitCheckResult(m_manifest);
}

bool Updater::verifySignature(const QByteArray &manifest, const QByteArray &signatureBase64) const
{
    return verifyEd25519(manifest, decodeBase64(signatureBase64), decodeBase64(kPublicKeyBase64));
}

QJsonObject Updater::pickAsset(const QJsonObject &manifest) const
{
    const QJsonObject assets = manifest.value(QStringLiteral("assets")).toObject();

    QStringList keys;
#if defined(Q_PROCESSOR_X86_64)
    keys << QStringLiteral("linux-x64") << QStringLiteral("linux-amd64") << QStringLiteral("linux-x86_64")
         << QStringLiteral("appimage-x64") << QStringLiteral("deb-x64") << QStringLiteral("linux-x86_64");
#elif defined(Q_PROCESSOR_ARM_64)
    keys << QStringLiteral("linux-arm64") << QStringLiteral("linux-aarch64")
         << QStringLiteral("linux-aarch64");
#endif
    // 通用键放最后，避免在 arm64 上误选 x64 资产。
    keys << QStringLiteral("linux");

    for (const QString &key : keys) {
        if (assets.contains(key)) {
            return assets.value(key).toObject();
        }
    }
    return QJsonObject();
}

void Updater::emitCheckResult(const QJsonObject &manifest)
{
    const QString latest = manifest.value(QStringLiteral("version")).toString();
    const QJsonObject asset = pickAsset(manifest);
    const bool newer = compareVersions(latest, m_currentVersion) > 0;
    const bool available = newer && !asset.isEmpty();

    QJsonObject info;
    info.insert(QStringLiteral("current"), m_currentVersion);
    info.insert(QStringLiteral("available"), available);
    info.insert(QStringLiteral("version"), latest);
    info.insert(QStringLiteral("notes"), manifest.value(QStringLiteral("notes")));
    info.insert(QStringLiteral("size"), available ? asset.value(QStringLiteral("size")) : QJsonValue());
    info.insert(QStringLiteral("file"), available ? asset.value(QStringLiteral("file")) : QJsonValue());

    emit checkFinished(info);
}

void Updater::download(const QString &file)
{
    if (m_manifest.isEmpty()) {
        emit failed(QStringLiteral("请先检查更新"));
        return;
    }

    const QJsonObject assets = m_manifest.value(QStringLiteral("assets")).toObject();
    QJsonObject asset;
    for (auto it = assets.constBegin(); it != assets.constEnd(); ++it) {
        if (it.value().toObject().value(QStringLiteral("file")).toString() == file) {
            asset = it.value().toObject();
            break;
        }
    }
    if (asset.isEmpty()) {
        emit failed(QStringLiteral("更新清单中不存在该文件"));
        return;
    }

    startDownload(asset);
}

void Updater::startDownload(const QJsonObject &asset)
{
    const QString file = asset.value(QStringLiteral("file")).toString();
    const QString version = m_manifest.value(QStringLiteral("version")).toString();

    const QString url = file.startsWith(QStringLiteral("http://")) || file.startsWith(QStringLiteral("https://"))
        ? file
        : QStringLiteral("%1/v%2/%3").arg(kReleaseBase, version, file);

    const QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QLatin1Char('/') + QStringLiteral("updates");
    QDir().mkpath(directory);

    const QString target = directory + QLatin1Char('/') + QFileInfo(file).fileName();

    m_cancel.store(false);
    m_expectedSha256 = asset.value(QStringLiteral("sha256")).toString();
    m_expectedSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());

    m_downloadFile = new QFile(target, this);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        delete m_downloadFile;
        m_downloadFile = nullptr;
        emit failed(QStringLiteral("无法写入 %1").arg(target));
        return;
    }

    QNetworkRequest request{QUrl(url)};
    request.setTransferTimeout(kTimeoutMs);
    request.setRawHeader("User-Agent", kUserAgent);
    m_downloadReply = m_network.get(request);

    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_downloadReply || !m_downloadFile) {
            return;
        }
        m_downloadFile->write(m_downloadReply->readAll());
        emit progress(m_downloadFile->size(), m_expectedSize);
    });

    connect(m_downloadReply, &QNetworkReply::finished, this, [this, target]() {
        QNetworkReply *reply = m_downloadReply;
        m_downloadReply = nullptr;
        if (!reply) {
            return;
        }
        reply->deleteLater();

        if (!m_downloadFile) {
            return;
        }
        m_downloadFile->write(reply->readAll());
        m_downloadFile->close();

        const bool cancelled = m_cancel.load();
        const QString path = m_downloadFile->fileName();
        const qint64 size = QFileInfo(path).size();
        delete m_downloadFile;
        m_downloadFile = nullptr;

        if (cancelled) {
            QFile::remove(path);
            emit failed(QStringLiteral("更新已取消"));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            QFile::remove(path);
            emit failed(reply->errorString());
            return;
        }
        if (m_expectedSize > 0 && size != m_expectedSize) {
            QFile::remove(path);
            emit failed(QStringLiteral("更新包大小校验失败"));
            return;
        }

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            emit failed(QStringLiteral("无法读取下载文件"));
            return;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!hash.addData(&file)) {
            emit failed(QStringLiteral("更新包校验失败"));
            return;
        }
        if (QString::fromLatin1(hash.result().toHex()).compare(m_expectedSha256, Qt::CaseInsensitive) != 0) {
            QFile::remove(path);
            emit failed(QStringLiteral("更新包 sha256 校验失败"));
            return;
        }

        emit downloadFinished(path);
    });
}

void Updater::cancel()
{
    m_cancel.store(true);
    if (m_downloadReply) {
        m_downloadReply->abort();
    }
}
