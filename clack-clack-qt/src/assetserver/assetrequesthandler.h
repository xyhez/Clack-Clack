#pragma once

#include <QString>
#include <QStringList>
#include <QWebEngineUrlSchemeHandler>

/**
 * @brief 把自定义 scheme 的请求映射到磁盘上的前端资产目录。
 *
 * 前端使用 ES module、Web Worker 与 /assets/ 绝对路径，因此必须由本处理器
 * 按原始相对路径提供文件，不能改写路径。
 *
 * 支持多个根目录并按顺序查找：远程下发的用户目录优先，找不到再回落内置目录。
 * 这样下发单个文件也能生效，不必整包替换。
 *
 * 线程约定：QWebEngineUrlRequestJob::reply() 的设备会在另一线程被读取，
 * 因此每个应答的 QBuffer 都挂在 job 之下，随 job 一起销毁。
 */
class AssetRequestHandler : public QWebEngineUrlSchemeHandler
{
    Q_OBJECT

public:
    /**
     * @param rootDirs 前端资产根目录，按优先级从高到低；每个都需包含 index.html 与 assets/。
     * @param parent   生命周期管理者，通常是安装本处理器的 QWebEngineProfile。
     */
    explicit AssetRequestHandler(const QStringList &rootDirs, QObject *parent = nullptr);

    /**
     * @brief 处理一次自定义 scheme 请求。
     *
     * 路径为空时回落到 /index.html；路径含 .. 或所有根目录都没有该文件时按 UrlNotFound 失败。
     */
    void requestStarted(QWebEngineUrlRequestJob *job) override;

private:
    QStringList m_rootDirs;
};
