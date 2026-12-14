#include "input/x11inputsource.h"

#include "input/domcodes.h"

#include <QDateTime>
#include <QDebug>
#include <QMutexLocker>

#include <chrono>
#include <cstring>
#include <thread>

// X11 头必须放在所有 Qt 头之后：其宏会污染后续包含的 Qt 头。
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>

namespace {

// X keycode 与 evdev 键码的固定偏移，Xorg evdev 驱动下恒为 8。
constexpr int kKeycodeOffset = 8;

// 判定「正在打字」的时间窗，与前端匿名打字动画节奏一致。
constexpr qint64 kTypingWindowMs = 1500;

// 轮询 X 事件队列的间隔，以及重连等待。
constexpr int kPollIntervalMs = 2;
constexpr int kReconnectDelayMs = 2000;

// 指针查询与大小写状态刷新的最小间隔。
constexpr qint64 kPointerQueryIntervalMs = 16;
constexpr qint64 kCapsRefreshIntervalMs = 500;

QString buttonCode(int detail)
{
    switch (detail) {
    case 1:
        return QStringLiteral("MouseLeft");
    case 2:
        return QStringLiteral("MouseMiddle");
    case 3:
        return QStringLiteral("MouseRight");
    case 8:
        return QStringLiteral("MouseBack");
    case 9:
        return QStringLiteral("MouseForward");
    default:
        return QString();
    }
}

QString wheelCode(int detail)
{
    switch (detail) {
    case 4:
        return QStringLiteral("WheelUp");
    case 5:
        return QStringLiteral("WheelDown");
    default:
        return QString();
    }
}

QString mapLayoutName(const QString &name)
{
    const QString lower = name.trimmed().toLower();

    // XKB 布局名与前端支持的标识之间的别名。
    if (lower == QStringLiteral("jp")) {
        return QStringLiteral("ja");
    }
    if (lower == QStringLiteral("kr")) {
        return QStringLiteral("ko");
    }
    if (lower == QStringLiteral("ua")) {
        return QStringLiteral("uk");
    }

    static const QStringList supported = {
        QStringLiteral("us"), QStringLiteral("gb"), QStringLiteral("fr"), QStringLiteral("de"),
        QStringLiteral("ja"), QStringLiteral("ko"), QStringLiteral("ru"), QStringLiteral("es"),
        QStringLiteral("uk"),
    };
    for (const QString &id : supported) {
        if (lower == id || lower.startsWith(id + QLatin1Char('-'))) {
            return id;
        }
    }
    // 中文等布局与 us 物理键位一致，回落到 us。
    return QStringLiteral("us");
}

} // namespace

X11InputSource::X11InputSource(QObject *parent)
    : InputSource(parent)
{
}

X11InputSource::~X11InputSource()
{
    stop();
}

bool X11InputSource::start()
{
    if (m_thread.joinable()) {
        return true;
    }

    m_stop.store(false);
    m_thread = std::thread([this]() {
        while (!m_stop.load()) {
            if (!runLoop()) {
                m_running.store(false);
                qWarning().noquote() << "[input] 监听中断，2 秒后重连";
                std::this_thread::sleep_for(std::chrono::milliseconds(kReconnectDelayMs));
            }
        }
    });
    return true;
}

void X11InputSource::stop()
{
    m_stop.store(true);
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_running.store(false);
}

bool X11InputSource::running() const
{
    return m_running.load();
}

QString X11InputSource::layoutId() const
{
    QMutexLocker locker(&m_mutex);
    return m_layoutId;
}

PetInputFrame X11InputSource::frame() const
{
    QMutexLocker locker(&m_mutex);

    PetInputFrame frame = m_frame;
    frame.inputLayout = m_layoutId;
    frame.keys = QStringList(m_frame.keys);
    frame.buttons = QStringList(m_frame.buttons);
    frame.pulses = m_pulses;
    frame.listenerSupported = true;
    frame.listenerRunning = m_running.load();

    // 前端期望窗口内 CSS 坐标（stage-local），不是屏幕绝对坐标。
    if (m_geometryValid && m_windowScale > 0) {
        frame.cursor = QPoint(qRound((m_rootCursor.x() - m_windowPosition.x()) / m_windowScale),
                              qRound((m_rootCursor.y() - m_windowPosition.y()) / m_windowScale));
    } else {
        frame.cursor = m_rootCursor;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    frame.typingActive = (now - m_lastKeyPressMs) < kTypingWindowMs;

    return frame;
}

void X11InputSource::clearPulses()
{
    QMutexLocker locker(&m_mutex);
    m_pulses.clear();
    m_dirty = false;
}

bool X11InputSource::hasPendingChanges() const
{
    QMutexLocker locker(&m_mutex);
    return m_dirty || !m_pulses.isEmpty();
}

void X11InputSource::setWindowGeometry(const QPointF &position, double scale, bool valid)
{
    QMutexLocker locker(&m_mutex);
    m_windowPosition = position;
    m_windowScale = scale > 0 ? scale : 1.0;
    m_geometryValid = valid;
}

bool X11InputSource::runLoop()
{
    Display *display = XOpenDisplay(nullptr);
    if (!display) {
        qWarning().noquote() << "[input] 无法打开 X 显示";
        return false;
    }

    const Window root = DefaultRootWindow(display);

    unsigned char mask[XIMaskLen(XI_LASTEVENT)];
    std::memset(mask, 0, sizeof(mask));
    XISetMask(mask, XI_RawKeyPress);
    XISetMask(mask, XI_RawKeyRelease);
    XISetMask(mask, XI_RawButtonPress);
    XISetMask(mask, XI_RawButtonRelease);
    XISetMask(mask, XI_RawMotion);

    XIEventMask eventMask;
    eventMask.deviceid = XIAllMasterDevices;
    eventMask.mask_len = sizeof(mask);
    eventMask.mask = mask;

    XISelectEvents(display, root, &eventMask, 1);
    XFlush(display);

    {
        QMutexLocker locker(&m_mutex);
        m_layoutId = readLayoutName(display);
    }
    updateCursor(display);
    updateCapsLock(display);
    m_running.store(true);
    qInfo().noquote() << "[input] XInput2 监听已启动，布局" << layoutId();

    qint64 lastPointerQueryMs = 0;
    qint64 lastCapsRefreshMs = QDateTime::currentMSecsSinceEpoch();

    while (!m_stop.load()) {
        bool handled = false;
        while (XPending(display) > 0 && !m_stop.load()) {
            XEvent event;
            XNextEvent(display, &event);
            if (event.type != GenericEvent) {
                continue;
            }
            if (!XGetEventData(display, &event.xcookie)) {
                continue;
            }
            if (event.xcookie.evtype >= XI_RawKeyPress && event.xcookie.evtype <= XI_RawMotion) {
                handleRawEvent(display, event.xcookie.data);
                handled = true;
            }
            XFreeEventData(display, &event.xcookie);
        }

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastPointerQueryMs >= kPointerQueryIntervalMs) {
            lastPointerQueryMs = now;
            updateCursor(display);
        }
        if (now - lastCapsRefreshMs >= kCapsRefreshIntervalMs) {
            lastCapsRefreshMs = now;
            updateCapsLock(display);
        }

        if (!handled) {
            std::this_thread::sleep_for(std::chrono::milliseconds(kPollIntervalMs));
        }
    }

    XCloseDisplay(display);
    m_running.store(false);
    return true;
}

void X11InputSource::handleRawEvent(void *display, const void *rawEvent)
{
    if (!display || !rawEvent) {
        return;
    }

    Display *xDisplay = static_cast<Display *>(display);
    const XIRawEvent *event = static_cast<const XIRawEvent *>(rawEvent);

    switch (event->evtype) {
    case XI_RawKeyPress:
        handleKey(event->detail, true);
        updateCapsLock(xDisplay);
        break;
    case XI_RawKeyRelease:
        handleKey(event->detail, false);
        break;
    case XI_RawButtonPress:
        handleButton(event->detail, true);
        break;
    case XI_RawButtonRelease:
        handleButton(event->detail, false);
        break;
    case XI_RawMotion:
        break;
    default:
        break;
    }
}

void X11InputSource::handleKey(int keycode, bool pressed)
{
    const int evdev = keycode - kKeycodeOffset;
    const char *raw = evdev > 0 ? DomCodes::codeForEvdev(static_cast<std::uint16_t>(evdev)) : nullptr;
    if (!raw) {
        QMutexLocker locker(&m_mutex);
        if (!m_warnedUnmapped) {
            m_warnedUnmapped = true;
            qWarning().noquote() << "[input] 未收录的键码" << keycode << "，后续同类键码不再提示";
        }
        return;
    }

    const QString code = QString::fromLatin1(raw);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_debugKeyCount < 20) {
        ++m_debugKeyCount;
        qInfo().noquote() << "[input] 键" << code << (pressed ? QStringLiteral("按下") : QStringLiteral("释放"))
                          << "keycode" << keycode;
    }

    QMutexLocker locker(&m_mutex);

    if (pressed) {
        if (m_downKeycodes.contains(keycode)) {
            return;
        }
        m_downKeycodes.insert(keycode);
        if (!m_frame.keys.contains(code)) {
            m_frame.keys.append(code);
        }

        PetPulse pulse;
        pulse.id = m_nextPulseId++;
        pulse.code = code;
        pulse.atMs = now;
        m_pulses.append(pulse);
        m_lastKeyPressMs = now;
        m_dirty = true;
        locker.unlock();
        emit stateChanged();
        return;
    }

    if (!m_downKeycodes.contains(keycode)) {
        return;
    }
    m_downKeycodes.remove(keycode);
    m_frame.keys.removeAll(code);
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void X11InputSource::handleButton(int detail, bool pressed)
{
    const QString wheel = wheelCode(detail);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_debugButtonCount < 20) {
        ++m_debugButtonCount;
        qInfo().noquote() << "[input] 鼠标键" << detail
                          << (pressed ? QStringLiteral("按下") : QStringLiteral("释放"));
    }

    QMutexLocker locker(&m_mutex);

    if (!wheel.isEmpty()) {
        if (!pressed) {
            return;
        }
        PetPulse pulse;
        pulse.id = m_nextPulseId++;
        pulse.code = wheel;
        pulse.atMs = now;
        m_pulses.append(pulse);
        m_dirty = true;
        locker.unlock();
        emit stateChanged();
        return;
    }

    const QString code = buttonCode(detail);
    if (code.isEmpty()) {
        return;
    }

    if (pressed) {
        if (m_downButtons.contains(code)) {
            return;
        }
        m_downButtons.insert(code);
        if (!m_frame.buttons.contains(code)) {
            m_frame.buttons.append(code);
        }
        PetPulse pulse;
        pulse.id = m_nextPulseId++;
        pulse.code = code;
        pulse.atMs = now;
        m_pulses.append(pulse);
        m_dirty = true;
        locker.unlock();
        emit stateChanged();
        return;
    }

    if (!m_downButtons.contains(code)) {
        return;
    }
    m_downButtons.remove(code);
    m_frame.buttons.removeAll(code);
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void X11InputSource::updateCursor(void *display)
{
    Display *xDisplay = static_cast<Display *>(display);

    Window rootReturn = 0;
    Window childReturn = 0;
    int rootX = 0;
    int rootY = 0;
    int windowX = 0;
    int windowY = 0;
    unsigned int mask = 0;

    if (!XQueryPointer(xDisplay, DefaultRootWindow(xDisplay), &rootReturn, &childReturn, &rootX, &rootY,
                      &windowX, &windowY, &mask)) {
        return;
    }

    QMutexLocker locker(&m_mutex);
    const QPoint position(rootX, rootY);
    if (m_rootCursor == position) {
        return;
    }
    m_rootCursor = position;
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void X11InputSource::updateCapsLock(void *display)
{
    Display *xDisplay = static_cast<Display *>(display);

    XkbStateRec state;
    std::memset(&state, 0, sizeof(state));
    if (XkbGetState(xDisplay, XkbUseCoreKbd, &state) != Success) {
        return;
    }

    const bool capsLock = (state.mods & LockMask) != 0;

    QMutexLocker locker(&m_mutex);
    if (m_frame.capsLock == capsLock) {
        return;
    }
    m_frame.capsLock = capsLock;
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

QString X11InputSource::readLayoutName(void *display)
{
    Display *xDisplay = static_cast<Display *>(display);

    XkbDescPtr keyboard = XkbAllocKeyboard();
    if (!keyboard) {
        return QStringLiteral("us");
    }

    QString name;
    if (XkbGetNames(xDisplay, XkbGroupNamesMask, keyboard) == Success && keyboard->names
        && keyboard->names->groups[0] != None) {
        char *atomName = XGetAtomName(xDisplay, keyboard->names->groups[0]);
        if (atomName) {
            name = QString::fromLatin1(atomName);
            XFree(atomName);
        }
    }

    XkbFreeKeyboard(keyboard, 0, True);
    return mapLayoutName(name);
}
