#pragma once

#include "contract/petinputframe.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QRegion>
#include <QTimer>
#include <QUrl>
#include <QWidget>

class Bridge;
class QWebEngineView;

/**
 * @brief 桌宠主窗口：无边框、透明背景、始终置顶，内部承载前端页面。
 *
 * 页面加载前必须完成两件事：把 Bridge 通过 QWebChannel 暴露给页面，
 * 以及把垫片脚本以 DocumentCreation 阶段注入，否则前端会进入 preview 模式。
 *
 * 缩放校准：系统上报的设备像素比在分数缩放下可能不准，因此统一用
 * 「窗口物理宽度 / 舞台逻辑宽度」作为 scale，用于命中区换算、窗口尺寸校准
 * 与光标换算。
 */
class PetWindow : public QWidget
{
    Q_OBJECT

public:
    /**
     * @param bridge     命令与事件桥，生命周期由调用方管理。
     * @param shimScript 拼接后的注入脚本，为空时前端会进入 preview 模式。
     * @param parent     父窗口。
     */
    PetWindow(Bridge *bridge, const QString &shimScript, QWidget *parent = nullptr);

    /**
     * @brief 设置要装载的前端页面地址，并立即装载。
     */
    void setFrontendUrl(const QUrl &url);

    /**
     * @brief 当前装载的前端页面地址。
     */
    QUrl frontendUrl() const;

    /**
     * @brief 记录前端上报的命中区，合并后应用到输入形状。
     */
    void applyHitRegions(const QJsonArray &regions);

    /**
     * @brief 开始拖拽窗口，优先交给窗口管理器。
     */
    void startDrag();

    /**
     * @brief 把窗口移回默认位置（当前屏幕右下角）。
     */
    void resetPosition();

    /**
     * @brief 按物理像素尺寸校准窗口大小。
     */
    void resetWindowBounds(int width, int height);

    /**
     * @brief 应用与窗口相关的设置项。
     */
    void applySettings(const QJsonObject &settings);

    /**
     * @brief 设置宠物是否被主动隐藏。
     */
    void setPetHidden(bool hidden);

signals:
    /**
     * @brief 窗口几何已校准，供输入源换算窗口内坐标。
     */
    void geometryChanged(const QPointF &position, double scale, bool valid);

    /**
     * @brief 用户请求关闭窗口，主窗口应转为隐藏而不是退出。
     */
    void closeRequested();

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    /**
     * @brief 把窗口类型收敛为 kWindowTypeAtom。
     */
    void applyWindowType();

private:
    void refreshGeometry();
    void applyPendingRegion();
    void updateDrag();
    void updateFullscreenVisibility();
    void updateVisibility();
    QRegion buildRegion(const QJsonArray &regions, double scale) const;

    QWebEngineView *m_view = nullptr;
    Bridge *m_bridge = nullptr;
    QUrl m_frontendUrl;

    QTimer *m_regionTimer = nullptr;
    QJsonArray m_pendingRegions;
    bool m_regionDirty = false;

    QTimer *m_geometryTimer = nullptr;
    QPointF m_windowPosition;
    double m_windowScale = 1.0;
    bool m_geometryValid = false;

    QTimer *m_dragTimer = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;

    QTimer *m_fullscreenTimer = nullptr;
    QJsonObject m_settings;
    bool m_hiddenByFullscreen = false;
    bool m_petHidden = false;
};
