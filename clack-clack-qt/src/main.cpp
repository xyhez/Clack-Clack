#include "app/autostart.h"
#include "app/singleinstance.h"
#include "app/tray.h"
#include "assetserver/assetrequesthandler.h"
#include "contract/bridge.h"
#ifndef Q_OS_WIN
#include "input/x11inputsource.h"
#else
#include "input/windowsinputsource.h"
#endif
#include "settings/settingsstore.h"
#include "updater/updater.h"
#include "shim/shiminjector.h"
#include "window/petwindow.h"
#include "window/settingswindow.h"
#include "window/windowplugin.h"

#include <QApplication>
#include <QByteArray>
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

// 注意：QByteArrayLiteral / QStringLiteral 只能接受字面量，不能接受常量变量。
const QString kSchemeName = QStringLiteral("app");
const QString kSchemeHost = QStringLiteral("localhost");
const QString kEntryPath = QStringLiteral("/index.html");

// 验收用：设置后启动两秒推送一次指定键的按下事件。
const QString kDebugPulseEnv = QStringLiteral("CLACK_DEBUG_PULSE");

// 帧推送周期，与前端 60fps 帧时钟一致；与 Tauri 实现一样无条件推送。
constexpr int kFrameIntervalMs = 16;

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

    QWebEngineProfile *profile = QWebEngineProfile::defaultProfile();
    profile->installUrlSchemeHandler(kSchemeName.toLatin1(),
                                     new AssetRequestHandler(frontendDir, profile));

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

    auto *input = new PlatformInputSource(&app);
    input->start();

    bridge.setLabel(QStringLiteral("main"));

    Bridge settingsBridge(&settings, &autostart);
    settingsBridge.setLabel(QStringLiteral("settings"));
    settingsBridge.setUpdater(updater);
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
    QObject::connect(&instance, &SingleInstance::activationRequested, &bridge, [&bridge, &window]() {
        bridge.requestPetHidden(false);
        window.show();
    });

    auto *frameTimer = new QTimer(&app);
    frameTimer->setInterval(kFrameIntervalMs);
    QObject::connect(frameTimer, &QTimer::timeout, &app, [input, &bridge, &settingsBridge]() {
        const PetInputFrame frame = input->frame();
        bridge.setFrame(frame);
        bridge.commitFrame();
        settingsBridge.setFrame(frame);
        settingsBridge.pushPanelStatus(frame);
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
