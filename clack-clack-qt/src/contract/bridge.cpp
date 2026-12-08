#include "contract/bridge.h"

#include "app/autostart.h"
#include "settings/settingsstore.h"
#include "updater/assetupdater.h"
#include "updater/updater.h"
#include "window/windowplugin.h"
#include "window/x11windowops.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonDocument>

namespace {

QString jsonText(const QJsonValue &value)
{
    if (value.isObject()) {
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    }
    if (value.isArray()) {
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    }
    // 基本类型包一层数组再剥掉方括号，省去手写转义。
    QJsonArray wrapper;
    wrapper.append(value);
    const QString text = QString::fromUtf8(QJsonDocument(wrapper).toJson(QJsonDocument::Compact));
    return text.mid(1, text.size() - 2);
}

} // namespace

Bridge::Bridge(SettingsStore *settings, Autostart *autostart, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_autostart(autostart)
{
}

PetInputFrame Bridge::currentFrame() const
{
    return m_frame;
}

void Bridge::setFrame(const PetInputFrame &frame)
{
    m_frame = frame;
    m_recentTyping = frame.typingActive;
}

void Bridge::commitFrame()
{
    // privacy、paused 与 typingActive 由设置决定，推送前统一覆盖。
    const QJsonObject settings = m_settings->settings();
    const bool privacy = settings.value(QStringLiteral("privacyMode")).toBool();
    const bool paused = settings.value(QStringLiteral("paused")).toBool();
    m_frame.privacy = privacy;
    m_frame.paused = paused;
    m_frame.typingActive = m_recentTyping && privacy && !paused;

    // seq 必须由 Bridge 自己递增：setFrame() 会用输入源的帧覆盖 m_frame，
    // 而输入源不维护 seq，若沿用帧内的值会导致 seq 恒为 1，前端会丢弃后续所有帧。
    m_frame.seq = ++m_seq;

    if (m_debugCommitCount < 3) {
        ++m_debugCommitCount;
        qInfo().noquote() << "[frame] seq" << m_frame.seq << "keys" << m_frame.keys.size()
                          << "buttons" << m_frame.buttons.size() << "pulses" << m_frame.pulses.size()
                          << "cursor" << m_frame.cursor.x() << m_frame.cursor.y();
    }

    deliverTo(QStringLiteral("pet-input"), m_frame.toJson());
}

void Bridge::pushPetInput(const PetInputFrame &frame)
{
    m_frame = frame;
    m_recentTyping = frame.typingActive;
    commitFrame();
}

void Bridge::pushPetSettings(const QJsonObject &settings)
{
    deliverEvent(QStringLiteral("pet-settings"), settings);
}

void Bridge::pushPetAction(const QString &action)
{
    deliverEvent(QStringLiteral("pet-action"), action);
}

void Bridge::pushUpdateProgress(const QJsonObject &progress)
{
    deliverEvent(QStringLiteral("update-progress"), progress);
}

void Bridge::pushAssetProgress(const QJsonObject &progress)
{
    deliverEvent(QStringLiteral("asset-progress"), progress);
}

void Bridge::pushPanelStatus(const PetInputFrame &frame)
{
    deliverTo(QStringLiteral("panel-status"), frame.toJson());
}

void Bridge::setWindowPlugin(WindowPlugin *plugin)
{
    m_windowPlugin = plugin;
}

void Bridge::setLabel(const QString &label)
{
    m_label = label;
}

void Bridge::setPeer(Bridge *peer)
{
    m_peer = peer;
}

void Bridge::debugPulse(const QString &code)
{
    PetPulse pulse;
    pulse.id = m_nextPulseId++;
    pulse.code = code;
    pulse.atMs = QDateTime::currentMSecsSinceEpoch();

    m_frame.pulses.append(pulse);
    if (!m_frame.keys.contains(code)) {
        m_frame.keys.append(code);
    }
    commitFrame();
}

void Bridge::requestPetHidden(bool hidden)
{
    applyPetHidden(hidden);
}

bool Bridge::petHidden() const
{
    return m_settings->settings().value(QStringLiteral("hidden")).toBool();
}

void Bridge::setUpdater(Updater *updater)
{
    m_updater = updater;
    if (!updater) {
        return;
    }

    connect(updater, &Updater::checkFinished, this, [this](const QJsonObject &info) {
        if (m_checkRequestId < 0) {
            return;
        }
        const int requestId = m_checkRequestId;
        m_checkRequestId = -1;
        sendResult(requestId, info);
    });

    connect(updater, &Updater::downloadFinished, this, [this](const QString &path) {
        if (m_downloadRequestId < 0) {
            return;
        }
        const int requestId = m_downloadRequestId;
        m_downloadRequestId = -1;
        QJsonObject result;
        result.insert(QStringLiteral("path"), path);
        sendResult(requestId, result);
    });

    connect(updater, &Updater::failed, this, [this](const QString &message) {
        if (m_checkRequestId >= 0) {
            const int requestId = m_checkRequestId;
            m_checkRequestId = -1;
            sendError(requestId, message);
            return;
        }
        if (m_downloadRequestId >= 0) {
            const int requestId = m_downloadRequestId;
            m_downloadRequestId = -1;
            sendError(requestId, message);
        }
    });

    connect(updater, &Updater::progress, this, [this](qint64 downloaded, qint64 total) {
        QJsonObject payload;
        payload.insert(QStringLiteral("downloaded"), downloaded);
        payload.insert(QStringLiteral("total"), total);
        pushUpdateProgress(payload);
    });
}

void Bridge::setAssetUpdater(AssetUpdater *assetUpdater)
{
    m_assetUpdater = assetUpdater;
    if (!assetUpdater) {
        return;
    }

    connect(assetUpdater, &AssetUpdater::checkFinished, this, [this](const QJsonObject &info) {
        if (m_assetCheckRequestId < 0) {
            return;
        }
        const int requestId = m_assetCheckRequestId;
        m_assetCheckRequestId = -1;
        sendResult(requestId, info);
    });

    connect(assetUpdater, &AssetUpdater::downloadFinished, this, [this](const QJsonObject &result) {
        if (m_assetDownloadRequestId < 0) {
            return;
        }
        const int requestId = m_assetDownloadRequestId;
        m_assetDownloadRequestId = -1;
        sendResult(requestId, result);
    });

    connect(assetUpdater, &AssetUpdater::failed, this, [this](const QString &message) {
        if (m_assetCheckRequestId >= 0) {
            const int requestId = m_assetCheckRequestId;
            m_assetCheckRequestId = -1;
            sendError(requestId, message);
            return;
        }
        if (m_assetDownloadRequestId >= 0) {
            const int requestId = m_assetDownloadRequestId;
            m_assetDownloadRequestId = -1;
            sendError(requestId, message);
        }
    });

    connect(assetUpdater, &AssetUpdater::progress, this, &Bridge::pushAssetProgress);
}

void Bridge::dumpCommandStats() const
{
    QStringList lines;
    for (auto it = m_commandCounts.constBegin(); it != m_commandCounts.constEnd(); ++it) {
        lines.append(QStringLiteral("%1 x%2").arg(it.key(), QString::number(it.value())));
    }
    lines.sort();
    qInfo().noquote() << "[ipc:" << m_label << "] 调用统计:" << lines.join(QStringLiteral(", "));
}

void Bridge::invoke(const QString &command, const QString &argsJson, int requestId)
{
    // 命中区等命令每帧都会调用，只在首次出现时记录参数，避免日志刷屏。
    const int seen = ++m_commandCounts[command];
    if (seen == 1) {
        qInfo().noquote() << "[ipc:" << m_label << "]" << command << argsJson;
    }

    m_lastArgsJson = argsJson;
    const QJsonDocument document = QJsonDocument::fromJson(argsJson.toUtf8());
    const QJsonObject args = document.isObject() ? document.object() : QJsonObject();

    if (command.startsWith(QStringLiteral("plugin:event|"))) {
        handleEventCommand(command, args, requestId);
        return;
    }
    if (command.startsWith(QStringLiteral("plugin:"))) {
        handlePluginCommand(command, requestId);
        return;
    }
    handleAppCommand(command, args, requestId);
}

void Bridge::handleEventCommand(const QString &command, const QJsonObject &args, int requestId)
{
    if (command == QStringLiteral("plugin:event|listen")) {
        const QString event = args.value(QStringLiteral("event")).toString();
        const int handler = args.value(QStringLiteral("handler")).toInt();
        const int eventId = m_nextEventId++;

        Listener listener;
        listener.event = event;
        listener.handler = handler;
        m_listeners.insert(eventId, listener);
        m_eventListeners[event].append(eventId);

        sendResult(requestId, QJsonValue(eventId));
        return;
    }

    if (command == QStringLiteral("plugin:event|unlisten")) {
        const int eventId = args.value(QStringLiteral("eventId")).toInt();
        const Listener listener = m_listeners.take(eventId);
        if (!listener.event.isEmpty()) {
            QList<int> &ids = m_eventListeners[listener.event];
            ids.removeAll(eventId);
        }
        sendResult(requestId, QJsonValue());
        return;
    }

    // emit / emit_to 本应用不依赖，记录后返回成功。
    sendResult(requestId, QJsonValue());
}

void Bridge::handlePluginCommand(const QString &command, int requestId)
{
    if (m_windowPlugin && command.startsWith(QStringLiteral("plugin:window|"))) {
        const QJsonDocument document = QJsonDocument::fromJson(m_lastArgsJson.toUtf8());
        const QJsonObject args = document.isObject() ? document.object() : QJsonObject();
        QJsonValue result;
        if (m_windowPlugin->handle(command, args, &result)) {
            sendResult(requestId, result);
            return;
        }
    }

    qWarning().noquote() << "[ipc:" << m_label << "] 未实现的插件命令:" << command;
    sendResult(requestId, QJsonValue());
}

void Bridge::handleAppCommand(const QString &command, const QJsonObject &args, int requestId)
{
    if (command == QStringLiteral("get_state")) {
        sendResult(requestId, buildState());
        return;
    }

    if (command == QStringLiteral("get_settings_state")) {
        QJsonObject result;
        result.insert(QStringLiteral("settings"), m_settings->settings());
        result.insert(QStringLiteral("status"), m_frame.toJson());
        sendResult(requestId, result);
        return;
    }

    if (command == QStringLiteral("update_settings")) {
        const QJsonObject updated = m_settings->applyPatch(args.value(QStringLiteral("patch")).toObject());
        pushPetSettings(updated);
        emit settingsChanged(updated);
        commitFrame();
        sendResult(requestId, updated);
        return;
    }

    if (command == QStringLiteral("set_hit_regions")) {
        emit hitRegionsChanged(args.value(QStringLiteral("regions")).toArray());
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("request_permission")) {
        sendResult(requestId, permissionsObject());
        return;
    }

    if (command == QStringLiteral("begin_drag")) {
        emit dragRequested();
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("reset_position")) {
        emit resetPositionRequested();
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("reset_window_bounds")) {
        emit resetWindowBoundsRequested(args.value(QStringLiteral("width")).toInt(),
                                        args.value(QStringLiteral("height")).toInt());
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("pet_hidden")) {
        sendResult(requestId, m_settings->settings().value(QStringLiteral("hidden")).toBool());
        return;
    }

    if (command == QStringLiteral("set_pet_hidden")) {
        applyPetHidden(args.value(QStringLiteral("hidden")).toBool());
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("open_link")) {
        const QString url = args.value(QStringLiteral("url")).toString();
        if (!url.startsWith(QStringLiteral("https://")) && !url.startsWith(QStringLiteral("http://"))) {
            sendError(requestId, QStringLiteral("仅允许打开 http/https 链接"));
            return;
        }
        emit openLinkRequested(url);
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("reveal_download")) {
        emit revealPathRequested(args.value(QStringLiteral("path")).toString());
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("autostart_enabled") || command == QStringLiteral("set_autostart")) {
        if (command == QStringLiteral("set_autostart") && m_autostart) {
            m_autostart->setEnabled(args.value(QStringLiteral("enabled")).toBool());
        }
        QJsonObject status;
        status.insert(QStringLiteral("enabled"), m_autostart && m_autostart->isEnabled());
        status.insert(QStringLiteral("requiresApproval"), false);
        sendResult(requestId, status);
        return;
    }

    if (command == QStringLiteral("list_running_apps")) {
        sendResult(requestId, X11WindowOps::listRunningApps());
        return;
    }

    if (command == QStringLiteral("pick_fullscreen_app")) {
        sendResult(requestId, X11WindowOps::activeApp());
        return;
    }

    if (command == QStringLiteral("show_pet_menu")) {
        emit showPetMenuRequested();
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("diag_note")) {
        qInfo().noquote() << "[diag]" << args.value(QStringLiteral("note")).toString();
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("quit_app")) {
        emit quitRequested();
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("present_win7_frame")) {
        sendError(requestId, QStringLiteral("present_win7_frame 仅支持 Windows 7"));
        return;
    }

    if (command == QStringLiteral("check_update")) {
        if (!m_updater) {
            sendResult(requestId, QJsonValue());
            return;
        }
        if (m_checkRequestId >= 0) {
            sendError(requestId, QStringLiteral("正在检查更新"));
            return;
        }
        m_checkRequestId = requestId;
        m_updater->check();
        return;
    }

    if (command == QStringLiteral("download_update")) {
        if (!m_updater) {
            sendResult(requestId, QJsonValue());
            return;
        }
        if (m_downloadRequestId >= 0) {
            sendError(requestId, QStringLiteral("正在下载更新"));
            return;
        }
        m_downloadRequestId = requestId;
        m_updater->download(args.value(QStringLiteral("file")).toString());
        return;
    }

    if (command == QStringLiteral("cancel_update")) {
        if (m_updater) {
            m_updater->cancel();
        }
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("check_assets")) {
        if (!m_assetUpdater) {
            sendResult(requestId, QJsonValue());
            return;
        }
        if (m_assetCheckRequestId >= 0) {
            sendError(requestId, QStringLiteral("正在检查资产更新"));
            return;
        }
        m_assetCheckRequestId = requestId;
        m_assetUpdater->check();
        return;
    }

    if (command == QStringLiteral("download_assets")) {
        if (!m_assetUpdater) {
            sendResult(requestId, QJsonValue());
            return;
        }
        if (m_assetDownloadRequestId >= 0) {
            sendError(requestId, QStringLiteral("正在下载资产"));
            return;
        }
        m_assetDownloadRequestId = requestId;
        m_assetUpdater->download();
        return;
    }

    if (command == QStringLiteral("cancel_assets")) {
        if (m_assetUpdater) {
            m_assetUpdater->cancel();
        }
        sendResult(requestId, QJsonValue());
        return;
    }

    if (command == QStringLiteral("open_privacy_settings")) {
        sendResult(requestId, QJsonValue());
        return;
    }

    qWarning().noquote() << "[ipc:" << m_label << "] 未知命令:" << command;
    sendResult(requestId, QJsonValue());
}

void Bridge::applyPetHidden(bool hidden)
{
    QJsonObject patch;
    patch.insert(QStringLiteral("hidden"), hidden);
    const QJsonObject updated = m_settings->applyPatch(patch);

    pushPetSettings(updated);
    emit settingsChanged(updated);
    emit petHiddenChanged(hidden);
    pushPetAction(hidden ? QStringLiteral("hide") : QStringLiteral("show"));
}

QJsonObject Bridge::permissionsObject() const
{
    QJsonObject permissions;
    permissions.insert(QStringLiteral("supported"), m_frame.listenerSupported);
    permissions.insert(QStringLiteral("listenerRunning"), m_frame.listenerRunning);
    permissions.insert(QStringLiteral("inputMonitoring"), m_frame.inputMonitoring);
    permissions.insert(QStringLiteral("accessibility"), m_frame.accessibility);
    return permissions;
}

QJsonObject Bridge::buildState() const
{
    const QJsonObject settings = m_settings->settings();

    QJsonObject state;
    state.insert(QStringLiteral("settings"), settings);
    state.insert(QStringLiteral("permissions"), permissionsObject());
    state.insert(QStringLiteral("platform"), QStringLiteral("linux"));
    state.insert(QStringLiteral("hidden"), settings.value(QStringLiteral("hidden")).toBool());
    state.insert(QStringLiteral("exposed"), true);
    state.insert(QStringLiteral("win7Layered"), false);

    PetInputFrame frame = m_frame;
    frame.seq = m_seq;
    state.insert(QStringLiteral("input"), frame.toJson());
    return state;
}

void Bridge::sendResult(int requestId, const QJsonValue &value)
{
    emit reply(requestId, jsonText(value), QString());
}

void Bridge::sendError(int requestId, const QString &message)
{
    emit reply(requestId, QString(), message);
}

void Bridge::deliverEvent(const QString &event, const QJsonValue &payload)
{
    deliverTo(event, payload);
    if (m_peer && m_peer != this) {
        m_peer->deliverTo(event, payload);
    }
}

void Bridge::deliverTo(const QString &event, const QJsonValue &payload)
{
    const QList<int> ids = m_eventListeners.value(event);
    const QString text = jsonText(payload);
    for (int eventId : ids) {
        const Listener listener = m_listeners.value(eventId);
        if (listener.handler != 0) {
            emit deliver(listener.handler, event, text);
        }
    }
}
