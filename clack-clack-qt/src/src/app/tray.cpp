#include "app/tray.h"

#include "app/appindicator.h"
#include "contract/bridge.h"

#include <QAction>
#include <QCursor>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTimer>

namespace {

const QString kToggleText = QStringLiteral("显示 / 隐藏");
const QString kSettingsText = QStringLiteral("设置…");
const QString kResetText = QStringLiteral("重置位置");
const QString kQuitText = QStringLiteral("退出");
const QString kToolTip = QStringLiteral("Clack Clack");
const QString kIconName = QStringLiteral("clack-clack");

// GTK 事件泵周期。
constexpr int kGtkPumpIntervalMs = 20;

} // namespace

Tray::Tray(Bridge *bridge, const QString &iconPath, QObject *parent)
    : QObject(parent)
    , m_bridge(bridge)
{
    buildQtMenu();
    buildIndicator(iconPath);
}

void Tray::buildQtMenu()
{
    m_menu = new QMenu();

    QAction *toggleAction = m_menu->addAction(kToggleText);
    QAction *settingsAction = m_menu->addAction(kSettingsText);
    QAction *resetAction = m_menu->addAction(kResetText);
    m_menu->addSeparator();
    QAction *quitAction = m_menu->addAction(kQuitText);

    connect(toggleAction, &QAction::triggered, this, &Tray::togglePet);
    connect(settingsAction, &QAction::triggered, this, &Tray::openSettingsRequested);
    connect(resetAction, &QAction::triggered, this, &Tray::resetPositionRequested);
    connect(quitAction, &QAction::triggered, this, &Tray::quitRequested);
}

QString Tray::installIcon(const QString &iconPath) const
{
    // 宿主可能只查系统主题或按主题名解析，因此同时把图标装进用户图标主题的多个尺寸。
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QLatin1String("/icons/hicolor");
    const QFileInfo source(iconPath);

    static const QStringList sizes = {
        QStringLiteral("16x16"), QStringLiteral("24x24"), QStringLiteral("32x32"),
        QStringLiteral("48x48"), QStringLiteral("64x64"),
    };

    for (const QString &size : sizes) {
        const QString directory = root + QLatin1Char('/') + size + QLatin1String("/apps");
        QDir().mkpath(directory);
        const QString target = directory + QLatin1Char('/') + kIconName + QLatin1String(".png");
        if (!QFileInfo::exists(target)) {
            QFile::copy(iconPath, target);
        }
    }

    return source.absoluteFilePath();
}

void Tray::buildIndicator(const QString &iconPath)
{
#ifndef Q_OS_LINUX
    // 非 Linux 平台没有 StatusNotifierItem，退回 Qt 托盘。
    m_icon = new QSystemTrayIcon(this);
    m_icon->setIcon(QIcon(iconPath));
    m_icon->setToolTip(kToolTip);
    m_icon->setContextMenu(m_menu);
    connect(m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            togglePet();
        }
    });
    m_icon->show();
    qInfo().noquote() << "[tray] 使用 QSystemTrayIcon";
    return;
#else
    const QString iconName = installIcon(iconPath);

    AppIndicatorTray::Callbacks callbacks;
    callbacks.toggle = [this]() {
        togglePet();
    };
    callbacks.openSettings = [this]() {
        emit openSettingsRequested();
    };
    callbacks.resetPosition = [this]() {
        emit resetPositionRequested();
    };
    callbacks.quit = [this]() {
        emit quitRequested();
    };

    if (!AppIndicatorTray::init(iconName.toStdString(), kToolTip.toStdString(), callbacks)) {
        qWarning().noquote() << "[tray] StatusNotifierItem 注册失败，托盘图标不可用";
        return;
    }

    // Qt 的事件分发器通常已迭代默认 GLib 主上下文，这里再补一个泵确保 GTK 事件被处理。
    m_gtkPump = new QTimer(this);
    m_gtkPump->setInterval(kGtkPumpIntervalMs);
    connect(m_gtkPump, &QTimer::timeout, this, []() {
        AppIndicatorTray::pump();
    });
    m_gtkPump->start();

    qInfo().noquote() << "[tray] StatusNotifierItem 已注册，图标" << iconName;
#endif
}

void Tray::popupAtCursor()
{
    if (!m_menu) {
        return;
    }
    m_menu->exec(QCursor::pos());
}

void Tray::togglePet()
{
    if (!m_bridge) {
        return;
    }
    m_bridge->requestPetHidden(!m_bridge->petHidden());
}
