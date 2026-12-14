#pragma once

#include <QObject>
#include <QString>

class Bridge;
class QMenu;
class QSystemTrayIcon;
class QTimer;

namespace Agent {
class Model;
}

/**
 * @brief 系统托盘图标与菜单。
 *
 * 本机会话没有 XEmbed 系统托盘（无 _NET_SYSTEM_TRAY_*），QSystemTrayIcon 不显示，
 * 因此托盘图标走 StatusNotifierItem：使用 libayatana-appindicator 注册。
 *
 * 菜单项与参考实现一致：显示 / 隐藏、设置…、重置位置、退出。
 * 托盘菜单用 GTK 实现（AppIndicator 要求），猫身右键弹出的菜单用 Qt 实现。
 * AI 任务子菜单只在猫身右键菜单中提供，GTK 托盘菜单保持原四项。
 */
class Tray : public QObject
{
    Q_OBJECT

public:
    /**
     * @param bridge   命令与事件桥，用于切换隐藏状态。
     * @param iconPath 托盘图标 PNG 路径。
     * @param parent   生命周期管理者。
     */
    Tray(Bridge *bridge, const QString &iconPath, QObject *parent = nullptr);

    /**
     * @brief 在当前光标位置弹出菜单（猫身右键）。
     */
    void popupAtCursor();

    /**
     * @brief 接入会话模型，菜单打开时据此生成「AI 任务」列表。
     */
    void setAgentModel(const Agent::Model *model);

    /**
     * @brief 记录监控服务是否可用，菜单会给出对应提示。
     */
    void setAgentAvailable(bool available);

signals:
    void openSettingsRequested();
    void resetPositionRequested();
    void quitRequested();

    /**
     * @brief 用户从菜单选择了一个会话。
     */
    void openSessionRequested(const QString &sessionID);

private:
    void togglePet();
    void buildQtMenu();
    void rebuildAgentMenu();
    void buildIndicator(const QString &iconPath);
    QString installIcon(const QString &iconPath) const;

    Bridge *m_bridge = nullptr;
    QMenu *m_menu = nullptr;
    QMenu *m_agentMenu = nullptr;
    const Agent::Model *m_agentModel = nullptr;
    bool m_agentAvailable = false;
    QSystemTrayIcon *m_icon = nullptr;
    QTimer *m_gtkPump = nullptr;
};
