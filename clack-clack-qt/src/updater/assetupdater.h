#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>

class QFile;
class QNetworkReply;

/**
 * @brief 前端资产的远程下发通道。
 *
 * 与应用更新共用同一套信任规则：清单原始字节用 ed25519 验签，签名文件是清单地址加
 * `.sig`；清单里每个文件再按 sha256 与 size 校验。验签失败必须阻断，不得降级为不校验。
 *
 * 下发的文件会覆盖用户目录下的同名文件，AssetRequestHandler 优先读取用户目录，
 * 因此下载完成后重新加载页面即可生效。
 *
 * 清单格式：
 * @code
 * {
 *   "version": "3",
 *   "notes": "可选说明",
 *   "files": [
 *     {"path": "breeds/manifest.json", "sha256": "<hex>", "size": 123}
 *   ]
 * }
 * @endcode
 *
 * 清单地址与公钥都可用环境变量覆盖，便于自建通道与本地验收：
 * - `CLACK_ASSET_MANIFEST_URL`：多个地址用 `;` 分隔，按顺序回退。
 * - `CLACK_ASSET_PUBLIC_KEY`：base64 编码的 32 字节 ed25519 公钥。
 */
class AssetUpdater : public QObject
{
    Q_OBJECT

public:
    /**
     * @param targetDir 用户目录下的前端资产根目录，下载的文件按清单相对路径写入。
     * @param parent    生命周期管理者。
     */
    explicit AssetUpdater(const QString &targetDir, QObject *parent = nullptr);

    /**
     * @brief 拉取清单并验签，异步返回结果。
     */
    void check();

    /**
     * @brief 下载清单中的全部文件，异步返回结果。
     */
    void download();

    /**
     * @brief 取消进行中的下载。
     */
    void cancel();

signals:
    /**
     * @brief 检查完成。
     * @param info 含 current、available、version、notes、files、size。
     */
    void checkFinished(const QJsonObject &info);

    /**
     * @brief 全部文件下载并校验完成。
     * @param result 含 version、files、path。
     */
    void downloadFinished(const QJsonObject &result);

    /**
     * @brief 检查或下载失败。
     */
    void failed(const QString &message);

    /**
     * @brief 下载进度，含 index、count、file、downloaded、total。
     */
    void progress(const QJsonObject &payload);

private:
    void tryNextSource();
    void handleManifestReply();
    void handleSignatureReply();
    bool verifySignature(const QByteArray &manifest, const QByteArray &signatureBase64) const;
    void emitCheckResult(const QJsonObject &manifest);
    void startNextFile();
    void handleFileReply();
    void failCurrentFile(const QString &message);
    QString resolveFileUrl(const QString &path) const;
    QString localVersion() const;
    void saveLocalVersion(const QString &version) const;

    QString m_targetDir;
    QNetworkAccessManager m_network;
    QNetworkReply *m_manifestReply = nullptr;
    QNetworkReply *m_signatureReply = nullptr;
    QNetworkReply *m_fileReply = nullptr;
    QFile *m_file = nullptr;
    QByteArray m_manifestBytes;
    QJsonObject m_manifest;
    QJsonArray m_files;
    int m_fileIndex = 0;
    qint64 m_bytesDone = 0;
    qint64 m_totalBytes = 0;
    QString m_currentSource;
    QStringList m_sources;
    int m_sourceIndex = 0;
    QString m_lastError;
    bool m_signatureFailed = false;
    QString m_expectedSha256;
    qint64 m_expectedSize = 0;
    QString m_tempPath;
    QString m_currentPath;
    std::atomic_bool m_cancel{false};
};
