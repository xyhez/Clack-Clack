#include "window/windowplugin.h"

#include <QDebug>
#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QWidget>

namespace {

QJsonValue sizeValue(int width, int height)
{
    QJsonObject size;
    size.insert(QStringLiteral("width"), width);
    size.insert(QStringLiteral("height"), height);
    return size;
}

QJsonValue pointValue(int x, int y)
{
    QJsonObject point;
    point.insert(QStringLiteral("x"), x);
    point.insert(QStringLiteral("y"), y);
    return point;
}

} // namespace

WindowPlugin::WindowPlugin(QWidget *window, QObject *parent)
    : QObject(parent)
    , m_window(window)
{
}

bool WindowPlugin::handle(const QString &command, const QJsonObject &args, QJsonValue *result)
{
    if (!m_window) {
        return false;
    }

    const QString name = command.mid(QStringLiteral("plugin:window|").size());

    // 关闭类命令统一转成信号，由窗口决定是隐藏还是退出。
    if (name == QStringLiteral("close") || name == QStringLiteral("destroy")) {
        emit closeRequested();
        *result = QJsonValue();
        return true;
    }

    if (name == QStringLiteral("hide")) {
        m_window->hide();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("show")) {
        m_window->show();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("set_focus")) {
        m_window->raise();
        m_window->activateWindow();
        *result = QJsonValue();
        return true;
    }

    if (name == QStringLiteral("is_focused")) {
        *result = m_window->isActiveWindow();
        return true;
    }
    if (name == QStringLiteral("is_visible")) {
        *result = m_window->isVisible();
        return true;
    }
    if (name == QStringLiteral("is_maximized")) {
        *result = m_window->isMaximized();
        return true;
    }
    if (name == QStringLiteral("is_minimized")) {
        *result = m_window->isMinimized();
        return true;
    }
    if (name == QStringLiteral("is_fullscreen")) {
        *result = m_window->isFullScreen();
        return true;
    }
    if (name == QStringLiteral("is_decorated") || name == QStringLiteral("is_resizable")
        || name == QStringLiteral("is_maximizable") || name == QStringLiteral("is_minimizable")
        || name == QStringLiteral("is_closable") || name == QStringLiteral("is_enabled")
        || name == QStringLiteral("is_always_on_top")) {
        *result = false;
        return true;
    }

    if (name == QStringLiteral("inner_size") || name == QStringLiteral("outer_size")) {
        *result = sizeValue(m_window->width(), m_window->height());
        return true;
    }
    if (name == QStringLiteral("inner_position") || name == QStringLiteral("outer_position")) {
        *result = pointValue(m_window->x(), m_window->y());
        return true;
    }
    if (name == QStringLiteral("scale_factor")) {
        *result = m_window->devicePixelRatioF();
        return true;
    }
    if (name == QStringLiteral("title")) {
        *result = m_window->windowTitle();
        return true;
    }

    if (name == QStringLiteral("set_title")) {
        m_window->setWindowTitle(args.value(QStringLiteral("value")).toString());
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("set_size")) {
        const QJsonObject value = args.value(QStringLiteral("value")).toObject();
        m_window->resize(value.value(QStringLiteral("width")).toInt(), value.value(QStringLiteral("height")).toInt());
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("set_position")) {
        const QJsonObject value = args.value(QStringLiteral("value")).toObject();
        m_window->move(value.value(QStringLiteral("x")).toInt(), value.value(QStringLiteral("y")).toInt());
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("minimize")) {
        m_window->showMinimized();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("unminimize")) {
        m_window->showNormal();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("maximize")) {
        m_window->showMaximized();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("unmaximize") || name == QStringLiteral("toggle_maximize")) {
        m_window->showNormal();
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("set_fullscreen")) {
        const bool fullscreen = args.value(QStringLiteral("value")).toBool();
        if (fullscreen) {
            m_window->showFullScreen();
        } else {
            m_window->showNormal();
        }
        *result = QJsonValue();
        return true;
    }
    if (name == QStringLiteral("center")) {
        if (QScreen *screen = m_window->screen()) {
            const QRect area = screen->availableGeometry();
            m_window->move(area.center() - QPoint(m_window->width() / 2, m_window->height() / 2));
        }
        *result = QJsonValue();
        return true;
    }

    // 其余 setter 与查询命令在本应用不需要，返回空值并只提示一次。
    if (name.startsWith(QStringLiteral("set_")) || name.startsWith(QStringLiteral("is_"))
        || name == QStringLiteral("theme") || name == QStringLiteral("get_all_windows")
        || name == QStringLiteral("scene_identifier") || name == QStringLiteral("activity_name")
        || name == QStringLiteral("request_user_attention")) {
        *result = QJsonValue();
        return true;
    }

    return false;
}
