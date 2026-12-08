#pragma once

#include "contract/petinputframe.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QObject>
#include <QString>

class AssetUpdater;
class Autostart;
class SettingsStore;
class Updater;
class WindowPlugin;

/**
 * @brief 前端与 C++ 之间的命令与事件桥。
 *
 * 通过 QWebChannel 以对象名 clackBridge 暴露给页面：
 * 前端调用 invoke(command, argsJson, requestId)，结果经 reply 信号异步返回；
 * 事件经 deliver 信号按 handler id 推送。
 *
 * 契约与 Tauri 实现保持一致：get_state 返回 platform 与 permissions，
 * get_settings_state 额外返回 status 帧，pet_hidden 持久化在设置里。
 */
class Bridge : public QObject
{
    Q_OBJECT

public:
    Bridge(SettingsStore *settings, Autostart *autostart, QObject *parent = nullptr);

    /**
     * @brief 当前帧内容，get_state 会把它作为 input 返回。
     */
    PetInputFrame currentFrame() const;

    /**
     * @brief 覆盖当前帧内容。
     */
    void setFrame(const PetInputFrame &frame);

    /**
     * @brief 递增 seq 并把当前帧推给前端。
     */
    void commitFrame();

    /**
     * @brief 推送一帧（先递增 seq）。
     */
    void pushPetInput(const PetInputFrame &frame);

    /**
     * @brief 推送设置变更。
     */
    void pushPetSettings(const QJsonObject &settings);

    /**
     * @brief 推送动作指令，取值为 hide / show / exposed / occluded。
     */
    void pushPetAction(const QString &action);

    /**
     * @brief 推送更新进度。
     */
    void pushUpdateProgress(const QJsonObject &progress);

    /**
     * @brief 推送资产下载进度。
     */
    void pushAssetProgress(const QJsonObject &progress);

    /**
     * @brief 追加一次离散按下事件并推送一帧，用于验收事件链路。
     */
    void debugPulse(const QString &code);

    /**
     * @brief 由窗口层调用，等价于前端的 set_pet_hidden。
     */
    void requestPetHidden(bool hidden);

    /**
     * @brief 当前是否处于主动隐藏状态。
     */
    bool petHidden() const;

    /**
     * @brief 接入更新器；check_update 与 download_update 的结果将异步回传。
     */
    void setUpdater(Updater *updater);

    /**
     * @brief 接入资产更新器；check_assets 与 download_assets 的结果将异步回传。
     */
    void setAssetUpdater(AssetUpdater *assetUpdater);

    /**
     * @brief 接入窗口插件命令处理器。
     */
    void setWindowPlugin(WindowPlugin *plugin);

    /**
     * @brief 设置日志标识，用于区分主窗口与设置窗口的调用。
     */
    void setLabel(const QString &label);

    /**
     * @brief 绑定对端窗口的桥，使设置、动作与进度事件同时送达两个窗口。
     */
    void setPeer(Bridge *peer);

    /**
     * @brief 把一帧作为 panel-status 推给设置窗口。
     */
    void pushPanelStatus(const PetInputFrame &frame);

    /**
     * @brief 输出各命令的累计调用次数，用于采集前端实际使用的命令子集。
     */
    void dumpCommandStats() const;

public slots:
    /**
     * @brief 前端调用入口。
     * @param command  命令名，含 plugin:* 前缀的走插件分支。
     * @param argsJson 参数 JSON 对象文本。
     * @param requestId 前端生成的请求号，结果按此号回传。
     */
    void invoke(const QString &command, const QString &argsJson, int requestId);

signals:
    void reply(int requestId, const QString &resultJson, const QString &errorJson);
    void deliver(int callbackId, const QString &event, const QString &payloadJson);

    void hitRegionsChanged(const QJsonArray &regions);
    void settingsChanged(const QJsonObject &settings);
    void dragRequested();
    void resetPositionRequested();
    void resetWindowBoundsRequested(int width, int height);
    void petHiddenChanged(bool hidden);
    void openLinkRequested(const QString &url);
    void revealPathRequested(const QString &path);
    void showPetMenuRequested();
    void openSettingsRequested();
    void quitRequested();

private:
    struct Listener
    {
        QString event;
        int handler = 0;
    };

    void handleEventCommand(const QString &command, const QJsonObject &args, int requestId);
    void handlePluginCommand(const QString &command, int requestId);
    void handleAppCommand(const QString &command, const QJsonObject &args, int requestId);

    void sendResult(int requestId, const QJsonValue &value);
    void sendError(int requestId, const QString &message);
    void deliverTo(const QString &event, const QJsonValue &payload);
    void deliverEvent(const QString &event, const QJsonValue &payload);
    QJsonObject buildState() const;
    QJsonObject permissionsObject() const;
    void applyPetHidden(bool hidden);

    SettingsStore *m_settings = nullptr;
    Autostart *m_autostart = nullptr;
    PetInputFrame m_frame;
    qint64 m_seq = 0;
    bool m_recentTyping = false;
    int m_debugCommitCount = 0;
    QHash<int, Listener> m_listeners;
    QHash<QString, QList<int>> m_eventListeners;
    QHash<QString, int> m_commandCounts;
    Updater *m_updater = nullptr;
    AssetUpdater *m_assetUpdater = nullptr;
    WindowPlugin *m_windowPlugin = nullptr;
    Bridge *m_peer = nullptr;
    int m_checkRequestId = -1;
    int m_downloadRequestId = -1;
    int m_assetCheckRequestId = -1;
    int m_assetDownloadRequestId = -1;
    QString m_lastArgsJson;
    QString m_label = QStringLiteral("main");
    int m_nextEventId = 1;
    qint64 m_nextPulseId = 1;
};
