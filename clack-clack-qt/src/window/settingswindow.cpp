#include "window/settingswindow.h"

#include "contract/bridge.h"
#include "window/petpage.h"

#include <QCloseEvent>
#include <QGuiApplication>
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

namespace {

// 与参考实现的窗口配置一致：900x680、可缩放、带装饰、初始隐藏。
constexpr int kSettingsWidth = 900;
constexpr int kSettingsHeight = 680;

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

    auto *page = new PetPage(QWebEngineProfile::defaultProfile(), m_view);
    m_view->setPage(page);

    auto *channel = new QWebChannel(page);
    if (bridge) {
        channel->registerObject(kBridgeObjectName, bridge);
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
}

void SettingsWindow::setPageUrl(const QUrl &url)
{
    m_pageUrl = url;
    if (m_view) {
        m_view->load(url);
    }
}

void SettingsWindow::open()
{
    show();
    raise();
    activateWindow();
}

void SettingsWindow::closeEvent(QCloseEvent *event)
{
    // 关闭只隐藏，退出走托盘菜单。
    event->ignore();
    hide();
}
