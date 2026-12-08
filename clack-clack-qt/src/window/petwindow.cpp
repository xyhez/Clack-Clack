#include "window/petwindow.h"

#include "contract/bridge.h"
#include "window/petpage.h"
#include "window/x11windowops.h"

#include <QCloseEvent>
#include <QShowEvent>
#include <QColor>
#include <QCursor>
#include <QGuiApplication>
#include <QJsonObject>
#include <QRect>
#include <QScreen>
#include <QUrl>
#include <QVBoxLayout>
#include <QWebChannel>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineView>
#include <QWindow>

#include <QtMath>

namespace {

// 窗口配置来自前端内嵌的 Tauri 配置：564x480、不可缩放、无装饰、透明、
// 无阴影、始终置顶、不进任务栏、不接受焦点。
constexpr int kStageWidth = 564;
constexpr int kStageHeight = 480;

// 命中区上报很频繁，合并到该周期后再应用输入形状。
constexpr int kRegionIntervalMs = 80;

// 拖拽跟随、几何校准与全屏检测周期。
constexpr int kDragIntervalMs = 16;
constexpr int kGeometryIntervalMs = 1000;
constexpr int kFullscreenIntervalMs = 500;

// 重置位置时距屏幕边缘的物理像素留白。
constexpr int kResetMarginX = 32;
constexpr int kResetMarginY = 80;

const QString kBridgeObjectName = QStringLiteral("clackBridge");
const QString kShimScriptName = QStringLiteral("clack-shim");
const QString kWindowTitle = QStringLiteral("Clack Clack");
const QString kLeftButton = QStringLiteral("MouseLeft");

// 桌宠用工具栏窗口类型：它属于 KWin 的 isSpecialWindow()，multitaskviewex 会排除它，
// 因此多任务视图里看不到；同时分层判定会走 keepAbove() 分支，alwaysOnTop 关闭后
// 窗口能真正降回 NormalLayer。通知窗口类型恒定落在 NotificationLayer，置顶开关会失效。
constexpr auto kWindowTypeAtom = "_NET_WM_WINDOW_TYPE_TOOLBAR";

} // namespace

PetWindow::PetWindow(Bridge *bridge, const QString &shimScript, QWidget *parent)
    : QWidget(parent)
    , m_bridge(bridge)
{
    setWindowTitle(kWindowTitle);
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    resize(kStageWidth, kStageHeight);

    m_view = new QWebEngineView(QWebEngineProfile::defaultProfile(), this);
    m_view->setContextMenuPolicy(Qt::NoContextMenu);
    m_view->setFocusPolicy(Qt::NoFocus);
    m_view->settings()->setAttribute(QWebEngineSettings::ShowScrollBars, false);

    auto *page = new PetPage(QWebEngineProfile::defaultProfile(), m_view);
    page->setBackgroundColor(Qt::transparent);
    m_view->setPage(page);

    auto *channel = new QWebChannel(page);
    if (bridge) {
        channel->registerObject(kBridgeObjectName, bridge);
        connect(bridge, &Bridge::resetWindowBoundsRequested, this, &PetWindow::resetWindowBounds);
        connect(bridge, &Bridge::resetPositionRequested, this, &PetWindow::resetPosition);
        connect(bridge, &Bridge::dragRequested, this, &PetWindow::startDrag);
        connect(bridge, &Bridge::hitRegionsChanged, this, &PetWindow::applyHitRegions);
    }
    page->setWebChannel(channel);

    if (!shimScript.isEmpty()) {
        QWebEngineScript script;
        script.setName(kShimScriptName);
        script.setInjectionPoint(QWebEngineScript::DocumentCreation);
        script.setWorldId(QWebEngineScript::MainWorld);
        script.setRunsOnSubFrames(false);
        script.setSourceCode(shimScript);
        page->scripts().insert(script);
    } else {
        qWarning().noquote() << "[shim] 注入脚本为空，前端将进入 preview 模式";
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);

    // 先创建原生窗口并改好类型，保证窗口管理器在映射时就按工具栏窗口归类。
    applyWindowType();

    m_regionTimer = new QTimer(this);
    m_regionTimer->setInterval(kRegionIntervalMs);
    connect(m_regionTimer, &QTimer::timeout, this, &PetWindow::applyPendingRegion);

    m_dragTimer = new QTimer(this);
    m_dragTimer->setInterval(kDragIntervalMs);
    connect(m_dragTimer, &QTimer::timeout, this, &PetWindow::updateDrag);

    m_geometryTimer = new QTimer(this);
    m_geometryTimer->setInterval(kGeometryIntervalMs);
    connect(m_geometryTimer, &QTimer::timeout, this, &PetWindow::refreshGeometry);
    m_geometryTimer->start();
    QTimer::singleShot(0, this, &PetWindow::refreshGeometry);

    m_fullscreenTimer = new QTimer(this);
    m_fullscreenTimer->setInterval(kFullscreenIntervalMs);
    connect(m_fullscreenTimer, &QTimer::timeout, this, &PetWindow::updateFullscreenVisibility);
    m_fullscreenTimer->start();
}

void PetWindow::setFrontendUrl(const QUrl &url)
{
    m_frontendUrl = url;
    if (!m_view) {
        return;
    }
    m_view->load(url);
}

QUrl PetWindow::frontendUrl() const
{
    return m_frontendUrl;
}

void PetWindow::closeEvent(QCloseEvent *event)
{
    // 主窗口关闭应转为隐藏，退出走托盘菜单。
    event->ignore();
    emit closeRequested();
}

void PetWindow::applyWindowType()
{
    X11WindowOps::setWindowType(winId(), kWindowTypeAtom);
}

void PetWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    // Qt 在窗口映射时会重写 _NET_WM_WINDOW_TYPE，showEvent 里设置得太早会被覆盖，
    // 因此再延后两次收敛：下一轮事件循环与窗口稳定映射之后。
    applyWindowType();
    QTimer::singleShot(0, this, &PetWindow::applyWindowType);
    QTimer::singleShot(200, this, &PetWindow::applyWindowType);
}

void PetWindow::refreshGeometry()
{
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
    if (!X11WindowOps::windowGeometry(winId(), &x, &y, &width, &height)) {
        m_geometryValid = false;
        emit geometryChanged(m_windowPosition, m_windowScale, false);
        return;
    }

    // 系统上报的设备像素比在分数缩放下可能不准，用物理宽度 / 舞台宽度校准。
    const double scale = width > 0 ? width / kStageWidth : 1.0;
    m_windowPosition = QPointF(x, y);
    m_windowScale = scale > 0 ? scale : 1.0;
    m_geometryValid = true;
    emit geometryChanged(m_windowPosition, m_windowScale, true);
}

void PetWindow::applyHitRegions(const QJsonArray &regions)
{
    m_pendingRegions = regions;
    m_regionDirty = true;
    if (!m_regionTimer->isActive()) {
        m_regionTimer->start();
    }
}

QRegion PetWindow::buildRegion(const QJsonArray &regions, double scale) const
{
    // 前端给的是逻辑像素场景坐标，输入形状需要物理像素；用向下取整与向上取整
    // 保证可点击区域不小于前端声明的范围。
    const double ratio = scale > 0 ? scale : 1.0;
    QRegion region;

    for (const QJsonValue &value : regions) {
        const QJsonObject item = value.toObject();
        const double x = item.value(QStringLiteral("x")).toDouble() * ratio;
        const double y = item.value(QStringLiteral("y")).toDouble() * ratio;
        const double width = item.value(QStringLiteral("width")).toDouble() * ratio;
        const double height = item.value(QStringLiteral("height")).toDouble() * ratio;
        if (width <= 0 || height <= 0) {
            continue;
        }

        const int left = qFloor(x);
        const int top = qFloor(y);
        const int right = qCeil(x + width);
        const int bottom = qCeil(y + height);
        const QRect rect(left, top, qMax(1, right - left), qMax(1, bottom - top));

        const bool ellipse = item.value(QStringLiteral("kind")).toString() == QStringLiteral("ellipse");
        region += QRegion(rect, ellipse ? QRegion::Ellipse : QRegion::Rectangle);
    }

    return region;
}

void PetWindow::applyPendingRegion()
{
    if (!m_regionDirty) {
        m_regionTimer->stop();
        return;
    }
    m_regionDirty = false;

    if (m_settings.value(QStringLiteral("clickThrough")).toBool()) {
        // 整窗穿透：输入形状置空。
        X11WindowOps::setInputRegion(winId(), QRegion());
        return;
    }

    X11WindowOps::setInputRegion(winId(), buildRegion(m_pendingRegions, m_windowScale));
}

void PetWindow::startDrag()
{
    if (m_dragging) {
        return;
    }

    // 优先交给窗口管理器做交互式移动：这条路径由 KWin 自己驱动，不经过
    // configureRequest 里的 keepInArea / keepInRectsArea 钳制，猫才能拖到屏幕边缘。
    // 手动跟随会走 configureRequest，toolbar 窗口会被钳到工作区（去掉 Dock）。
    if (QWindow *handle = windowHandle()) {
        if (handle->startSystemMove()) {
            return;
        }
    }

    m_dragOffset = QCursor::pos() - pos();
    m_dragging = true;
    m_dragTimer->start();
}

void PetWindow::updateDrag()
{
    if (!m_bridge) {
        m_dragging = false;
        m_dragTimer->stop();
        return;
    }

    const PetInputFrame frame = m_bridge->currentFrame();
    if (!frame.buttons.contains(kLeftButton)) {
        m_dragging = false;
        m_dragTimer->stop();
        return;
    }

    move(QCursor::pos() - m_dragOffset);
}

void PetWindow::resetPosition()
{
    QScreen *screen = QGuiApplication::screenAt(pos());
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    if (!screen) {
        return;
    }

    const QRect area = screen->availableGeometry();
    const int marginX = qRound(kResetMarginX / m_windowScale);
    const int marginY = qRound(kResetMarginY / m_windowScale);
    move(area.right() - width() - marginX, area.bottom() - height() - marginY);
}

void PetWindow::resetWindowBounds(int width, int height)
{
    if (width <= 0 || height <= 0) {
        return;
    }
    // 前端按物理像素请求尺寸，需要按校准比例换算回逻辑尺寸。
    resize(qRound(width / m_windowScale), qRound(height / m_windowScale));
}

void PetWindow::applySettings(const QJsonObject &settings)
{
    m_settings = settings;

    const bool alwaysOnTop = settings.value(QStringLiteral("alwaysOnTop")).toBool(true);
    const bool showOnAllSpaces = settings.value(QStringLiteral("showOnAllSpaces")).toBool(true);

    const bool hasTopHint = windowFlags().testFlag(Qt::WindowStaysOnTopHint);
    if (hasTopHint != alwaysOnTop) {
        setWindowFlag(Qt::WindowStaysOnTopHint, alwaysOnTop);
        if (isVisible()) {
            show();
        }
        // setWindowFlag 会重建原生窗口，Qt 会把窗口类型写回默认值，
        // 必须在这里重新收敛，否则关闭置顶后窗口类型退回 utility/normal。
        X11WindowOps::setWindowType(winId(), kWindowTypeAtom);
    }

    X11WindowOps::setSticky(winId(), showOnAllSpaces);

    // hidden 表示用户主动隐藏桌宠，窗口可见性必须与前端一致：
    // 前端在 hidden 为真时不渲染，若窗口仍映射就会留下一个空的透明窗口。
    setPetHidden(settings.value(QStringLiteral("hidden")).toBool());

    // 命中区与整窗穿透都依赖设置，标记为待应用。
    m_regionDirty = true;
    if (!m_regionTimer->isActive()) {
        m_regionTimer->start();
    }

    updateFullscreenVisibility();
}

void PetWindow::setPetHidden(bool hidden)
{
    m_petHidden = hidden;
    updateVisibility();
}

void PetWindow::updateFullscreenVisibility()
{
    const bool hideInFullscreen = m_settings.value(QStringLiteral("hideInFullscreen")).toBool(true);
    const QJsonObject active = X11WindowOps::activeFullscreenApp();

    bool shouldHide = false;
    if (hideInFullscreen && !active.isEmpty()) {
        const QJsonArray targets = m_settings.value(QStringLiteral("fullscreenTargets")).toArray();
        if (targets.isEmpty()) {
            shouldHide = true;
        } else {
            const QString id = active.value(QStringLiteral("id")).toString();
            const QString name = active.value(QStringLiteral("name")).toString();
            for (const QJsonValue &value : targets) {
                const QJsonObject target = value.toObject();
                if (target.value(QStringLiteral("id")).toString() == id
                    || target.value(QStringLiteral("name")).toString() == name) {
                    shouldHide = true;
                    break;
                }
            }
        }
    }

    if (shouldHide == m_hiddenByFullscreen) {
        return;
    }
    m_hiddenByFullscreen = shouldHide;

    if (m_bridge) {
        m_bridge->pushPetAction(shouldHide ? QStringLiteral("hide") : QStringLiteral("show"));
    }
    updateVisibility();
}

void PetWindow::updateVisibility()
{
    const bool visible = !m_petHidden && !m_hiddenByFullscreen;
    if (isVisible() != visible) {
        setVisible(visible);
    }
}
