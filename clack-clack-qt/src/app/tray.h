#pragma once

#include <QObject>
#include <QString>

class Bridge;
class QMenu;
class QSystemTrayIcon;
class QTimer;

/**
 * @brief 系统托盘图标与菜单。
 *
 * 本机会话没有 XEmbed 系统托盘（无 _NET_SYSTEM_TRAY_*），QSystemTrayIcon 不显示，
 * 因此托盘图标走 StatusNotifierItem：使用 libayatana-appindicator 注册。
 *
 * 菜单项与参考实现一致：显示 / 隐藏、设置…、重置位置、退出。
 * 托盘菜单用 GTK 实现（AppIndicator 要求），猫身右键弹出的菜单用 Qt 实现，
 * 两者条目完全相同。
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

signals:
    void openSettingsRequested();
    void resetPositionRequested();
    void quitRequested();

private:
    void togglePet();
    void buildQtMenu();
    void buildIndicator(const QString &iconPath);
    QString installIcon(const QString &iconPath) const;

    Bridge *m_bridge = nullptr;
    QMenu *m_menu = nullptr;
    QSystemTrayIcon *m_icon = nullptr;
    QTimer *m_gtkPump = nullptr;
};
