#pragma once

#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

#include <atomic>

class QFile;
class QNetworkReply;

/**
 * @brief 更新检查与下载。
 *
 * 清单来源与验签规则与原版一致：ed25519 公钥见实现文件，签名对象是清单原始字节，
 * 签名文件为清单地址加 `.sig`。验签失败必须阻断，不得降级为不校验。
 *
 * 资产选择沿用参考实现的键顺序，优先匹配当前架构，通用键放最后。
 */
class Updater : public QObject
{
    Q_OBJECT

public:
    /**
     * @param currentVersion 当前版本号，用于与清单比较。
     * @param parent         生命周期管理者。
     */
    explicit Updater(const QString &currentVersion, QObject *parent = nullptr);

    /**
     * @brief 拉取清单并验签，异步返回结果。
     */
    void check();

    /**
     * @brief 下载清单中指定的文件，异步返回本地路径。
     * @param file 清单里登记的文件名。
     */
    void download(const QString &file);

    /**
     * @brief 取消进行中的下载。
     */
    void cancel();

signals:
    /**
     * @brief 检查完成。
     * @param info 含 current、available、version、notes、size、file。
     */
    void checkFinished(const QJsonObject &info);

    /**
     * @brief 下载完成并通过校验。
     */
    void downloadFinished(const QString &path);

    /**
     * @brief 检查或下载失败。
     */
    void failed(const QString &message);

    /**
     * @brief 下载进度。
     */
    void progress(qint64 downloaded, qint64 total);

private:
    void tryNextSource();
    void handleManifestReply();
    void handleSignatureReply();
    bool verifySignature(const QByteArray &manifest, const QByteArray &signatureBase64) const;
    void emitCheckResult(const QJsonObject &manifest);
    QJsonObject pickAsset(const QJsonObject &manifest) const;
    void startDownload(const QJsonObject &asset);

    QString m_currentVersion;
    QNetworkAccessManager m_network;
    QNetworkReply *m_manifestReply = nullptr;
    QNetworkReply *m_signatureReply = nullptr;
    QNetworkReply *m_downloadReply = nullptr;
    QFile *m_downloadFile = nullptr;
    QByteArray m_manifestBytes;
    QJsonObject m_manifest;
    QString m_currentSource;
    int m_sourceIndex = 0;
    QString m_lastError;
    bool m_signatureFailed = false;
    QString m_expectedSha256;
    qint64 m_expectedSize = 0;
    std::atomic_bool m_cancel{false};
};
