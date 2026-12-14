#include "window/settingswindow.h"

#include "contract/bridge.h"
#include "window/petpage.h"

#include <QCloseEvent>
#include <QGuiApplication>
#include <QHideEvent>
#include <QRect>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWebChannel>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWebEngineScriptCollection>
#include <QWebEngineSettings>
#include <QWebEngineView>

namespace {

// 与参考实现的窗口配置一致：900x680、可缩放、带装饰、初始隐藏。
constexpr int kSettingsWidth = 900;
constexpr int kSettingsHeight = 680;
// 隐藏超过该时长后丢弃页面，释放渲染进程持有的内存。
constexpr int kDiscardAfterMs = 60000;

const QString kBridgeObjectName = QStringLiteral("clackBridge");
const QString kShimScriptName = QStringLiteral("clack-shim");
const QString kWindowTitle = QStringLiteral("Clack Clack 设置");

} // namespace

SettingsWindow::SettingsWindow(Bridge *bridge, const QString &shimScript, QWidget *parent)
    : QWidget(parent)
{
    setWindowTitle(kWindowTitle);
    resize(kSettingsWidth, kSettingsHeight);

    m_view = new QWebEngineView(QWebEngineProfile::defaultProfile(), this);
    m_view->settings()->setAttribute(QWebEngineSettings::ShowScrollBars, true);

    m_page = new PetPage(QWebEngineProfile::defaultProfile(), m_view);
    m_view->setPage(m_page);

    auto *channel = new QWebChannel(m_page);
    if (bridge) {
        channel->registerObject(kBridgeObjectName, bridge);
    }
    m_page->setWebChannel(channel);

    if (!shimScript.isEmpty()) {
        QWebEngineScript script;
        script.setName(kShimScriptName);
        script.setInjectionPoint(QWebEngineScript::DocumentCreation);
        script.setWorldId(QWebEngineScript::MainWorld);
        script.setRunsOnSubFrames(false);
        script.setSourceCode(shimScript);
        m_page->scripts().insert(script);
    } else {
        qWarning().noquote() << "[shim] 设置窗口注入脚本为空";
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);

    // 初始居中。
    if (QScreen *screen = QGuiApplication::primaryScreen()) {
        const QRect area = screen->availableGeometry();
        move(area.center() - QPoint(width() / 2, height() / 2));
    }

    m_discardTimer = new QTimer(this);
    m_discardTimer->setSingleShot(true);
    m_discardTimer->setInterval(kDiscardAfterMs);
    connect(m_discardTimer, &QTimer::timeout, this, [this]() {
        if (!isVisible() && m_loaded) {
            m_page->setLifecycleState(QWebEnginePage::LifecycleState::Discarded);
        }
    });
}

void SettingsWindow::setPageUrl(const QUrl &url)
{
    m_pageUrl = url;
    if (m_loaded) {
        m_view->load(url);
    }
}

void SettingsWindow::open()
{
    ensureLoaded();
    show();
    raise();
    activateWindow();
}

void SettingsWindow::ensureLoaded()
{
    if (m_loaded || m_pageUrl.isEmpty()) {
        return;
    }
    m_loaded = true;
    m_view->load(m_pageUrl);
}

void SettingsWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_discardTimer->stop();
    if (m_loaded) {
        // 从 Frozen/Discarded 恢复；Discarded 会自动重新加载页面。
        m_page->setLifecycleState(QWebEnginePage::LifecycleState::Active);
    }
}

void SettingsWindow::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (m_loaded) {
        m_page->setLifecycleState(QWebEnginePage::LifecycleState::Frozen);
        m_discardTimer->start();
    }
}

void SettingsWindow::closeEvent(QCloseEvent *event)
{
    // 关闭只隐藏，退出走托盘菜单。
    event->ignore();
    hide();
}
