#include "app/tray.h"

#include "agent/agentmodel.h"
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
const QString kAgentText = QStringLiteral("AI 任务");
const QString kQuitText = QStringLiteral("退出");
const QString kToolTip = QStringLiteral("Clack Clack");
const QString kIconName = QStringLiteral("clack-clack");

// GTK 事件泵周期。
constexpr int kGtkPumpIntervalMs = 20;

// 菜单里最多保留的已结束会话数，避免右键菜单过长。
constexpr int kMaxFinishedItems = 5;
constexpr int kMaxTitleChars = 26;

QString statusLabel(Agent::Status status)
{
    switch (status) {
    case Agent::Status::WaitingPermission:
        return QStringLiteral("▶ 等待权限");
    case Agent::Status::WaitingAnswer:
        return QStringLiteral("❓ 等待回答");
    case Agent::Status::Running:
        return QStringLiteral("▮▮ 运行中");
    case Agent::Status::Succeeded:
        return QStringLiteral("✓ 已完成");
    case Agent::Status::Failed:
        return QStringLiteral("✗ 失败");
    case Agent::Status::Interrupted:
        return QStringLiteral("⏹ 已中断");
    case Agent::Status::Idle:
        return QStringLiteral("· 空闲");
    }
    return QString();
}

QString elidedTitle(const QString &title)
{
    if (title.size() <= kMaxTitleChars) {
        return title;
    }
    return title.left(kMaxTitleChars - 1) + QStringLiteral("…");
}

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
    m_agentMenu = m_menu->addMenu(kAgentText);
    m_menu->addSeparator();
    QAction *quitAction = m_menu->addAction(kQuitText);

    connect(toggleAction, &QAction::triggered, this, &Tray::togglePet);
    connect(settingsAction, &QAction::triggered, this, &Tray::openSettingsRequested);
    connect(resetAction, &QAction::triggered, this, &Tray::resetPositionRequested);
    connect(m_agentMenu, &QMenu::aboutToShow, this, &Tray::rebuildAgentMenu);
    connect(quitAction, &QAction::triggered, this, &Tray::quitRequested);
}

void Tray::setAgentModel(const Agent::Model *model)
{
    m_agentModel = model;
}

void Tray::setAgentAvailable(bool available)
{
    m_agentAvailable = available;
}

void Tray::rebuildAgentMenu()
{
    if (!m_agentMenu) {
        return;
    }
    m_agentMenu->clear();

    if (!m_agentModel) {
        m_agentMenu->addAction(QStringLiteral("监控未启用"))->setEnabled(false);
        return;
    }

    if (!m_agentAvailable) {
        m_agentMenu->addAction(QStringLiteral("OpenCode 未连接"))->setEnabled(false);
        m_agentMenu->addSeparator();
    }

    const QList<Agent::Session> sessions = m_agentModel->sessions();
    int finished = 0;
    for (const Agent::Session &session : sessions) {
        if (session.status == Agent::Status::Idle) {
            continue;
        }
        const bool active = session.status == Agent::Status::Running
            || Agent::isBlocked(session.status);
        if (!active) {
            if (finished >= kMaxFinishedItems) {
                continue;
            }
            ++finished;
        }

        QString title = elidedTitle(session.title);
        // QAction 会把 & 当助记符，标题来自服务端，必须转义。
        title.replace(QLatin1Char('&'), QStringLiteral("&&"));
        QString text = QStringLiteral("%1  %2").arg(statusLabel(session.status), title);
        if (session.status == Agent::Status::Running && !session.tool.isEmpty()) {
            text += QStringLiteral(" · %1").arg(session.tool);
        }

        QAction *action = m_agentMenu->addAction(text);
        action->setToolTip(session.directory);
        const QString sessionID = session.id;
        connect(action, &QAction::triggered, this, [this, sessionID]() {
            emit openSessionRequested(sessionID);
        });
    }

    if (m_agentMenu->actions().isEmpty()) {
        m_agentMenu->addAction(QStringLiteral("暂无任务"))->setEnabled(false);
    }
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
