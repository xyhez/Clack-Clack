#include "window/x11windowops.h"

#include <QtGlobal>

#ifndef Q_OS_WIN


#include <QCoreApplication>
#include <QGuiApplication>
#include <QJsonValue>
#include <QRect>
#include <QStringList>

#include <QtGui/qguiapplication_platform.h>

#include <cstring>

// X11 头必须放在所有 Qt 头之后：其宏会污染后续包含的 Qt 头。
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/shape.h>
#include <X11/extensions/shapeconst.h>

namespace {

Display *x11Display()
{
    if (!qGuiApp) {
        return nullptr;
    }
    auto *native = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    return native ? native->display() : nullptr;
}

Atom internAtom(Display *display, const char *name)
{
    return XInternAtom(display, name, False);
}

// 读取属性为 32 位数组，失败时返回空列表。
QList<quint32> propertyU32(Display *display, Window window, Atom property, Atom type)
{
    QList<quint32> values;
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long items = 0;
    unsigned long bytesAfter = 0;
    unsigned char *data = nullptr;

    if (XGetWindowProperty(display, window, property, 0, 4096, False, type, &actualType, &actualFormat,
                           &items, &bytesAfter, &data)
        != Success) {
        return values;
    }
    if (!data) {
        return values;
    }

    const quint32 *raw = reinterpret_cast<const quint32 *>(data);
    for (unsigned long index = 0; index < items; ++index) {
        values.append(raw[index]);
    }
    XFree(data);
    return values;
}

QString propertyText(Display *display, Window window, Atom property)
{
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long items = 0;
    unsigned long bytesAfter = 0;
    unsigned char *data = nullptr;

    if (XGetWindowProperty(display, window, property, 0, 4096, False, AnyPropertyType, &actualType,
                           &actualFormat, &items, &bytesAfter, &data)
        != Success) {
        return QString();
    }
    if (!data) {
        return QString();
    }

    const QString text = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<int>(items));
    XFree(data);
    return text;
}

QString windowTitle(Display *display, Window window)
{
    const QString netName = propertyText(display, window, internAtom(display, "_NET_WM_NAME"));
    if (!netName.trimmed().isEmpty()) {
        return netName;
    }
    return propertyText(display, window, XA_WM_NAME);
}

QString windowClass(Display *display, Window window)
{
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long items = 0;
    unsigned long bytesAfter = 0;
    unsigned char *data = nullptr;

    if (XGetWindowProperty(display, window, XA_WM_CLASS, 0, 1024, False, XA_STRING, &actualType,
                           &actualFormat, &items, &bytesAfter, &data)
        != Success) {
        return QString();
    }
    if (!data) {
        return QString();
    }

    const QByteArray raw(reinterpret_cast<const char *>(data), static_cast<int>(items));
    XFree(data);

    const QList<QByteArray> parts = raw.split('\0');
    QString instance;
    QString className;
    for (const QByteArray &part : parts) {
        const QString value = QString::fromUtf8(part).trimmed();
        if (value.isEmpty()) {
            continue;
        }
        if (instance.isEmpty()) {
            instance = value;
        } else {
            className = value;
            break;
        }
    }
    return className.isEmpty() ? instance : className;
}

bool isOwnWindow(Display *display, Window window)
{
    const QList<quint32> pids = propertyU32(display, window, internAtom(display, "_NET_WM_PID"), XA_CARDINAL);
    if (pids.isEmpty()) {
        return false;
    }
    return pids.first() == static_cast<quint32>(QCoreApplication::applicationPid());
}

bool isUserWindow(Display *display, Window window)
{
    const QList<quint32> states =
        propertyU32(display, window, internAtom(display, "_NET_WM_STATE"), XA_ATOM);
    if (states.contains(static_cast<quint32>(internAtom(display, "_NET_WM_STATE_HIDDEN")))) {
        return false;
    }

    const QList<quint32> types =
        propertyU32(display, window, internAtom(display, "_NET_WM_WINDOW_TYPE"), XA_ATOM);
    if (types.contains(static_cast<quint32>(internAtom(display, "_NET_WM_WINDOW_TYPE_DOCK")))
        || types.contains(static_cast<quint32>(internAtom(display, "_NET_WM_WINDOW_TYPE_DESKTOP")))) {
        return false;
    }
    return true;
}

QJsonObject appRef(Display *display, Window window)
{
    const QString title = windowTitle(display, window);
    if (title.trimmed().isEmpty()) {
        return QJsonObject();
    }

    QString name = windowClass(display, window);
    if (name.isEmpty()) {
        name = title;
    }

    QJsonObject ref;
    ref.insert(QStringLiteral("id"), QStringLiteral("0x%1").arg(window, 0, 16));
    ref.insert(QStringLiteral("name"), name);
    ref.insert(QStringLiteral("dir"), QJsonValue());
    return ref;
}

Window activeWindow(Display *display)
{
    const QList<quint32> windows =
        propertyU32(display, DefaultRootWindow(display), internAtom(display, "_NET_ACTIVE_WINDOW"), XA_WINDOW);
    if (windows.isEmpty() || windows.first() == 0) {
        return 0;
    }
    return static_cast<Window>(windows.first());
}

} // namespace

bool X11WindowOps::available()
{
    return x11Display() != nullptr;
}

bool X11WindowOps::windowGeometry(quintptr windowId, double *x, double *y, double *width, double *height)
{
    Display *display = x11Display();
    if (!display || windowId == 0) {
        return false;
    }

    Window root = 0;
    int left = 0;
    int top = 0;
    unsigned int w = 0;
    unsigned int h = 0;
    unsigned int border = 0;
    unsigned int depth = 0;
    if (!XGetGeometry(display, static_cast<Window>(windowId), &root, &left, &top, &w, &h, &border, &depth)) {
        return false;
    }

    // 窗口可能被窗口管理器重新定位，需要换算到根窗口坐标。
    Window child = 0;
    int rootX = 0;
    int rootY = 0;
    if (XTranslateCoordinates(display, static_cast<Window>(windowId), root, 0, 0, &rootX, &rootY, &child)) {
        left = rootX;
        top = rootY;
    }

    if (x) {
        *x = left;
    }
    if (y) {
        *y = top;
    }
    if (width) {
        *width = w;
    }
    if (height) {
        *height = h;
    }
    return true;
}

bool X11WindowOps::setInputRegion(quintptr windowId, const QRegion &region)
{
    Display *display = x11Display();
    if (!display || windowId == 0) {
        return false;
    }

    Region shape = XCreateRegion();
    for (auto it = region.begin(); it != region.end(); ++it) {
        const QRect &rect = *it;
        XRectangle xrect;
        xrect.x = static_cast<short>(rect.x());
        xrect.y = static_cast<short>(rect.y());
        xrect.width = static_cast<unsigned short>(rect.width());
        xrect.height = static_cast<unsigned short>(rect.height());
        XUnionRectWithRegion(&xrect, shape, shape);
    }

    XShapeCombineRegion(display, static_cast<Window>(windowId), ShapeInput, 0, 0, shape, ShapeSet);
    XDestroyRegion(shape);
    XFlush(display);
    return true;
}

bool X11WindowOps::setWindowType(quintptr windowId, const char *typeName)
{
    Display *display = x11Display();
    if (!display || windowId == 0 || !typeName) {
        return false;
    }

    const Atom typeAtom = XInternAtom(display, "_NET_WM_WINDOW_TYPE", False);
    const Atom value = XInternAtom(display, typeName, False);
    XChangeProperty(display, static_cast<Window>(windowId), typeAtom, XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&value), 1);
    XFlush(display);
    return true;
}

bool X11WindowOps::pointerPosition(int *x, int *y)
{
    Display *display = x11Display();
    if (!display) {
        return false;
    }

    Window root = 0;
    Window child = 0;
    int rootX = 0;
    int rootY = 0;
    int windowX = 0;
    int windowY = 0;
    unsigned int mask = 0;
    if (!XQueryPointer(display, DefaultRootWindow(display), &root, &child, &rootX, &rootY,
                       &windowX, &windowY, &mask)) {
        return false;
    }

    if (x) {
        *x = rootX;
    }
    if (y) {
        *y = rootY;
    }
    return true;
}

bool X11WindowOps::moveWindow(quintptr windowId, int x, int y)
{
    Display *display = x11Display();
    if (!display || windowId == 0) {
        return false;
    }

    XMoveWindow(display, static_cast<Window>(windowId), x, y);
    XFlush(display);
    return true;
}

bool X11WindowOps::setSticky(quintptr windowId, bool sticky)
{
    Display *display = x11Display();
    if (!display || windowId == 0) {
        return false;
    }

    XEvent event;
    std::memset(&event, 0, sizeof(event));
    event.xclient.type = ClientMessage;
    event.xclient.window = static_cast<Window>(windowId);
    event.xclient.message_type = internAtom(display, "_NET_WM_STATE");
    event.xclient.format = 32;
    event.xclient.data.l[0] = sticky ? 1 : 0;
    event.xclient.data.l[1] = static_cast<long>(internAtom(display, "_NET_WM_STATE_STICKY"));
    event.xclient.data.l[2] = 0;
    event.xclient.data.l[3] = 1;

    XSendEvent(display, DefaultRootWindow(display), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(display);
    return true;
}

QJsonObject X11WindowOps::activeApp()
{
    Display *display = x11Display();
    if (!display) {
        return QJsonObject();
    }

    const Window window = activeWindow(display);
    if (window == 0 || isOwnWindow(display, window)) {
        return QJsonObject();
    }
    return appRef(display, window);
}

QJsonObject X11WindowOps::activeFullscreenApp()
{
    Display *display = x11Display();
    if (!display) {
        return QJsonObject();
    }

    const Window window = activeWindow(display);
    if (window == 0 || isOwnWindow(display, window)) {
        return QJsonObject();
    }

    const QList<quint32> states =
        propertyU32(display, window, internAtom(display, "_NET_WM_STATE"), XA_ATOM);
    if (!states.contains(static_cast<quint32>(internAtom(display, "_NET_WM_STATE_FULLSCREEN")))) {
        return QJsonObject();
    }
    return appRef(display, window);
}

QJsonArray X11WindowOps::listRunningApps()
{
    QJsonArray apps;
    Display *display = x11Display();
    if (!display) {
        return apps;
    }

    const QList<quint32> windows = propertyU32(display, DefaultRootWindow(display),
                                               internAtom(display, "_NET_CLIENT_LIST"), XA_WINDOW);
    for (quint32 raw : windows) {
        const Window window = static_cast<Window>(raw);
        if (isOwnWindow(display, window) || !isUserWindow(display, window)) {
            continue;
        }

        const QJsonObject ref = appRef(display, window);
        if (ref.isEmpty()) {
            continue;
        }

        QJsonObject app;
        app.insert(QStringLiteral("id"), ref.value(QStringLiteral("id")));
        app.insert(QStringLiteral("appName"), ref.value(QStringLiteral("name")));
        app.insert(QStringLiteral("title"), windowTitle(display, window));
        app.insert(QStringLiteral("dir"), QJsonValue());
        apps.append(app);
    }

    return apps;
}

#else

// 非 X11 平台：窗口级操作暂未实现，统一返回失败或空结果，保证可编译。
bool X11WindowOps::available()
{
    return false;
}

bool X11WindowOps::windowGeometry(quintptr, double *, double *, double *, double *)
{
    return false;
}

bool X11WindowOps::setInputRegion(quintptr, const QRegion &)
{
    return false;
}

bool X11WindowOps::pointerPosition(int *, int *)
{
    return false;
}

bool X11WindowOps::moveWindow(quintptr, int, int)
{
    return false;
}

bool X11WindowOps::setSticky(quintptr, bool)
{
    return false;
}

QJsonObject X11WindowOps::activeApp()
{
    return QJsonObject();
}

QJsonObject X11WindowOps::activeFullscreenApp()
{
    return QJsonObject();
}

QJsonArray X11WindowOps::listRunningApps()
{
    return QJsonArray();
}

#endif
