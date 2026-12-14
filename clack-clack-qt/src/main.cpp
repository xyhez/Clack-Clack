#include "app/autostart.h"
#include "app/singleinstance.h"
#include "app/tray.h"
#include "agent/agentpopup.h"
#include "agent/agentservice.h"
#include "agent/sessionlauncher.h"
#include "assetserver/assetrequesthandler.h"
#include "contract/bridge.h"
#ifndef Q_OS_WIN
#include "input/x11inputsource.h"
#else
#include "input/windowsinputsource.h"
#endif
#include "settings/settingsstore.h"
#include "updater/assetupdater.h"
#include "updater/updater.h"
#include "shim/shiminjector.h"
#include "window/petwindow.h"
#include "window/settingswindow.h"
#include "window/windowplugin.h"

#include <QApplication>
#include <QByteArray>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QScreen>
#include <QStandardPaths>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QWebEngineProfile>
#include <QWebEngineUrlScheme>

#ifndef Q_OS_WIN
#include <X11/Xlib.h>
#endif

namespace {

#ifndef Q_OS_WIN
using PlatformInputSource = X11InputSource;
#else
using PlatformInputSource = WindowsInputSource;
#endif

void openAgentSession(const Agent::Model *model, const QString &sessionID)
{
    QString directory;
    if (model) {
        if (const Agent::Session *session = model->find(sessionID)) {
            directory = session->directory;
        }
    }

    if (directory.isEmpty()) {
        // 目录未知时宁可不打开，避免 opencode 在错误目录里把它当成新会话。
        qWarning().noquote() << "[agent] 会话缺少目录，取消打开：" << sessionID;
        return;
    }

    QString error;
    if (!Agent::SessionLauncher::open(sessionID, directory, &error)) {
        qWarning().noquote() << "[agent] 打开会话失败：" << error;
    }
}

// 注意：QByteArrayLiteral / QStringLiteral 只能接受字面量，不能接受常量变量。
const QString kSchemeName = QStringLiteral("app");
const QString kSchemeHost = QStringLiteral("localhost");
const QString kEntryPath = QStringLiteral("/index.html");

// 验收用：设置后启动两秒推送一次指定键的按下事件。
const QString kDebugPulseEnv = QStringLiteral("CLACK_DEBUG_PULSE");

// 帧推送周期，与前端 60fps 帧时钟一致；与 Tauri 实现一样无条件推送。
constexpr int kFrameIntervalMs = 16;

// 允许用环境变量做帧率 A/B：默认 16ms，限制在 8–200ms。
int resolveFrameIntervalMs()
{
    const int configured = qEnvironmentVariableIntValue("CLACK_FRAME_INTERVAL_MS");
    if (configured <= 0) {
        return kFrameIntervalMs;
    }
    return qBound(8, configured, 200);
}

QString envOrDefault(const char *name, const QString &fallback)
{
    const QString value = qEnvironmentVariable(name);
    return value.isEmpty() ? fallback : value;
}

// 打包安装后数据在 /usr/share/clack-clack-qt 下，优先用安装位置，找不到再回落编译期路径。
QString resolveDataDir(const QString &subdir, const QString &compileTimeDefault)
{
    const QString installed = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                     QStringLiteral("clack-clack-qt/") + subdir,
                                                     QStandardPaths::LocateDirectory);
    return installed.isEmpty() ? compileTimeDefault : installed;
}

// 远程下发的资产写在用户目录下，优先于安装目录，下载后重新加载页面即可生效。
QString resolveUserFrontendDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/clack-clack-qt/frontend");
}

QString resolveIconPath()
{
    const QString installed = QStandardPaths::locate(
        QStandardPaths::GenericDataLocation,
        QStringLiteral("icons/hicolor/64x64/apps/clack-clack.png"), QStandardPaths::LocateFile);
    return installed.isEmpty() ? QStringLiteral(CLACK_ICON_PATH) : installed;
}

void registerAppScheme()
{
    // 自定义 scheme 必须在创建 QApplication 之前注册，晚于该时机的注册会被忽略。
    // Syntax::Host 提供规范 URL 语法与同源策略，前端的 localStorage 与
    // ES module 相对导入都依赖可计算的 origin。
    QWebEngineUrlScheme scheme(kSchemeName.toLatin1());
    scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
    scheme.setDefaultPort(QWebEngineUrlScheme::PortUnspecified);
    scheme.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::CorsEnabled
                    | QWebEngineUrlScheme::FetchApiAllowed);
    QWebEngineUrlScheme::registerScheme(scheme);
}

} // namespace

int main(int argc, char **argv)
{
#ifndef Q_OS_WIN
    // 输入采集线程与主线程都会使用 Xlib，必须在建立任何连接前启用线程支持。
    XInitThreads();
#endif

    registerAppScheme();

    // Chromium 默认禁止无用户手势的音频播放，桌宠需要按键即发声，故放开该策略。
    const QByteArray existingFlags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    const QByteArray autoplayFlag = QByteArrayLiteral("--autoplay-policy=no-user-gesture-required");
    if (!existingFlags.contains(autoplayFlag)) {
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS",
                existingFlags.isEmpty() ? autoplayFlag : existingFlags + ' ' + autoplayFlag);
    }

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("clack-clack-qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.2.41"));

    const QString frontendDir = envOrDefault(
        "CLACK_FRONTEND_DIR", resolveDataDir(QStringLiteral("frontend"), QStringLiteral(CLACK_FRONTEND_DIR)));
    const QString shimDir = envOrDefault(
        "CLACK_SHIM_DIR", resolveDataDir(QStringLiteral("shim"), QStringLiteral(CLACK_SHIM_DIR)));

    const QString userFrontendDir = envOrDefault("CLACK_USER_FRONTEND_DIR", resolveUserFrontendDir());

    QWebEngineProfile *profile = QWebEngineProfile::defaultProfile();
    profile->installUrlSchemeHandler(
        kSchemeName.toLatin1(), new AssetRequestHandler({userFrontendDir, frontendDir}, profile));

    SingleInstance instance(envOrDefault("CLACK_DEBUG_INSTANCE_KEY", QStringLiteral("clack-clack-qt")));
    if (!instance.isPrimary()) {
        instance.notifyPrimary();
        return 0;
    }

    SettingsStore settings;
    Autostart autostart;
    Bridge bridge(&settings, &autostart);
    auto *updater = new Updater(QCoreApplication::applicationVersion(), &app);
    bridge.setUpdater(updater);

    // 验收用：设置后启动两秒真实检查一次更新。
    if (!qEnvironmentVariable("CLACK_DEBUG_CHECK_UPDATE").isEmpty()) {
        QObject::connect(updater, &Updater::checkFinished, [](const QJsonObject &info) {
            qInfo().noquote() << "[update] 检查完成"
                              << QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact));
        });
        QObject::connect(updater, &Updater::failed, [](const QString &message) {
            qWarning().noquote() << "[update] 失败:" << message;
        });
        QTimer::singleShot(2000, updater, &Updater::check);
    }

    auto *assetUpdater = new AssetUpdater(userFrontendDir, &app);
    bridge.setAssetUpdater(assetUpdater);

    // 验收用：设置后启动两秒真实检查一次资产更新。
    if (!qEnvironmentVariable("CLACK_DEBUG_CHECK_ASSETS").isEmpty()) {
        QObject::connect(assetUpdater, &AssetUpdater::checkFinished, [](const QJsonObject &info) {
            qInfo().noquote() << "[assets] 检查完成"
                              << QString::fromUtf8(QJsonDocument(info).toJson(QJsonDocument::Compact));
        });
        QObject::connect(assetUpdater, &AssetUpdater::failed, [](const QString &message) {
            qWarning().noquote() << "[assets] 失败:" << message;
        });
        QObject::connect(assetUpdater, &AssetUpdater::downloadFinished, [](const QJsonObject &result) {
            qInfo().noquote() << "[assets] 下载完成"
                              << QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
        });
        // 验收用：设置后检查到可用更新就接着下载，用于跑通「验签 → 校验 → 落盘」全链路。
        if (!qEnvironmentVariable("CLACK_DEBUG_DOWNLOAD_ASSETS").isEmpty()) {
            QObject::connect(assetUpdater, &AssetUpdater::checkFinished, assetUpdater,
                             [assetUpdater](const QJsonObject &info) {
                                 if (info.value(QStringLiteral("available")).toBool()) {
                                     assetUpdater->download();
                                 }
                             });
        }
        QTimer::singleShot(2000, assetUpdater, &AssetUpdater::check);
    }

    auto *input = new PlatformInputSource(&app);
    input->start();

    bridge.setLabel(QStringLiteral("main"));

    Bridge settingsBridge(&settings, &autostart);
    settingsBridge.setLabel(QStringLiteral("settings"));
    settingsBridge.setUpdater(updater);
    settingsBridge.setAssetUpdater(assetUpdater);
    bridge.setPeer(&settingsBridge);
    settingsBridge.setPeer(&bridge);

    PetWindow window(&bridge, ShimInjector::loadScript(shimDir, QStringLiteral("main")));
    auto *mainPlugin = new WindowPlugin(&window, &app);
    bridge.setWindowPlugin(mainPlugin);
    QObject::connect(mainPlugin, &WindowPlugin::closeRequested, &bridge, [&bridge]() {
        bridge.requestPetHidden(true);
    });

    SettingsWindow settingsWindow(&settingsBridge,
                                  ShimInjector::loadScript(shimDir, QStringLiteral("settings")));
    settingsWindow.setPageUrl(QUrl(kSchemeName + QStringLiteral("://") + kSchemeHost
                                  + QStringLiteral("/settings.html")));
    auto *settingsPlugin = new WindowPlugin(&settingsWindow, &app);
    settingsBridge.setWindowPlugin(settingsPlugin);
    QObject::connect(settingsPlugin, &WindowPlugin::closeRequested, &settingsWindow, &SettingsWindow::hide);
    settingsWindow.hide();
    window.setFrontendUrl(QUrl(kSchemeName + QStringLiteral("://") + kSchemeHost + kEntryPath));

    QObject::connect(&bridge, &Bridge::settingsChanged, &window, &PetWindow::applySettings);
    // 设置面板走的是设置桥，它自己的 settingsChanged 不会转发到主桥，
    // 必须单独接上，否则在设置里改置顶/穿透都不会作用到主窗口。
    QObject::connect(&settingsBridge, &Bridge::settingsChanged, &window, &PetWindow::applySettings);
    QObject::connect(&bridge, &Bridge::openSettingsRequested, &settingsWindow, &SettingsWindow::open);
    QObject::connect(&bridge, &Bridge::petHiddenChanged, &window, &PetWindow::setPetHidden);
    QObject::connect(&window, &PetWindow::geometryChanged, input, &PlatformInputSource::setWindowGeometry);
    QObject::connect(&window, &PetWindow::closeRequested, &bridge, [&bridge]() {
        bridge.requestPetHidden(true);
    });

    QObject::connect(&bridge, &Bridge::openLinkRequested, [](const QString &url) {
        QDesktopServices::openUrl(QUrl(url));
    });
    QObject::connect(&bridge, &Bridge::revealPathRequested, [](const QString &path) {
        const QFileInfo info(path);
        const QString target = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
        QDesktopServices::openUrl(QUrl::fromLocalFile(target));
    });
    QObject::connect(&bridge, &Bridge::quitRequested, &app, &QApplication::quit);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &bridge, &Bridge::dumpCommandStats);

    window.applySettings(settings.settings());
    window.show();
    // 启动即显示：若持久化状态是隐藏，则复位为显示。
    // requestPetHidden 会写回设置并通知前端，保证窗口可见性与前端渲染一致。
    if (settings.settings().value(QStringLiteral("hidden")).toBool()) {
        bridge.requestPetHidden(false);
    }
    window.setPetHidden(false);
    window.resetPosition();

    auto *tray = new Tray(&bridge, resolveIconPath(), &app);
    QObject::connect(tray, &Tray::resetPositionRequested, &window, &PetWindow::resetPosition);
    QObject::connect(tray, &Tray::openSettingsRequested, &settingsWindow, &SettingsWindow::open);
    QObject::connect(tray, &Tray::quitRequested, &app, &QApplication::quit);
    QObject::connect(&bridge, &Bridge::showPetMenuRequested, tray, &Tray::popupAtCursor);

    auto *agentService = new Agent::Service(&app);
    auto *agentPopup = new Agent::Popup();
    tray->setAgentModel(&agentService->model());
    QObject::connect(agentService, &Agent::Service::transitioned, agentPopup,
                     [agentPopup, &window](const Agent::Transition &transition) {
                         agentPopup->enqueue(transition, window.frameGeometry());
                     });
    QObject::connect(agentPopup, &Agent::Popup::activated, &app, [agentService](const QString &sessionID) {
        openAgentSession(&agentService->model(), sessionID);
    });
    QObject::connect(tray, &Tray::openSessionRequested, &app, [agentService](const QString &sessionID) {
        openAgentSession(&agentService->model(), sessionID);
    });
    QObject::connect(agentService, &Agent::Service::availabilityChanged, tray, &Tray::setAgentAvailable);
    QObject::connect(agentService, &Agent::Service::availabilityChanged, &app, [](bool available) {
        qInfo().noquote() << "[agent] OpenCode 监控" << (available ? "已连接" : "不可用");
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, agentService, &Agent::Service::stop);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, agentPopup, &QObject::deleteLater);
    agentService->start();

    QObject::connect(&instance, &SingleInstance::activationRequested, &bridge, [&bridge, &window]() {
        bridge.requestPetHidden(false);
        window.show();
    });

    auto *frameTimer = new QTimer(&app);
    const int frameIntervalMs = resolveFrameIntervalMs();
    frameTimer->setInterval(frameIntervalMs);
    qInfo().noquote() << "[frame] interval" << frameIntervalMs << "ms";
    QObject::connect(frameTimer, &QTimer::timeout, &app,
                     [input, &bridge, &settingsBridge, &settingsWindow]() {
                         const PetInputFrame frame = input->frame();
                         bridge.setFrame(frame);
                         bridge.commitFrame();
                         // 设置窗口隐藏时不推 60Hz 事件，避免白养一个渲染进程的 CPU。
                         settingsBridge.setFrame(frame);
                         if (settingsWindow.isVisible()) {
                             settingsBridge.pushPanelStatus(frame);
                         }
                         input->clearPulses();
                     });
    frameTimer->start();

    // 验收用：设置后启动两秒打开设置窗口。
    if (!qEnvironmentVariable("CLACK_DEBUG_OPEN_SETTINGS").isEmpty()) {
        QTimer::singleShot(2000, &settingsWindow, &SettingsWindow::open);
    }

    const QString debugPulse = qEnvironmentVariable(kDebugPulseEnv.toLatin1().constData());
    if (!debugPulse.isEmpty()) {
        QTimer::singleShot(2000, &bridge, [&bridge, debugPulse]() {
            bridge.debugPulse(debugPulse);
        });
    }

    return app.exec();
}
