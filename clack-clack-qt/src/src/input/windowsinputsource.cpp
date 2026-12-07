#include "input/windowsinputsource.h"

#include "input/domcodes_win.h"

#include <QDateTime>
#include <QDebug>
#include <QMutexLocker>

#include <chrono>
#include <thread>

// windows.h 必须放在所有 Qt 头之后：其宏会污染 Qt 类型。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

// 停止线程用的自定义消息。
constexpr UINT kStopMessage = WM_APP + 1;

// 判定「正在打字」的时间窗，与前端匿名打字动画节奏一致。
constexpr qint64 kTypingWindowMs = 1500;

// 大小写状态与指针轮询间隔。
constexpr qint64 kCapsRefreshIntervalMs = 500;
constexpr qint64 kPointerIntervalMs = 8;

const wchar_t *const kWindowClass = L"ClackClackRawInputWindow";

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

// 全局窗口过程：仅处理 WM_INPUT 与停止消息，其余交给默认处理。
LRESULT CALLBACK rawInputWndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == kStopMessage) {
        PostQuitMessage(0);
        return 0;
    }

    if (message == WM_INPUT) {
        auto *source = reinterpret_cast<WindowsInputSource *>(GetPropW(window, L"source"));
        if (source) {
            UINT size = 0;
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size,
                                sizeof(RAWINPUTHEADER))
                != 0) {
                return 0;
            }

            QByteArray buffer(static_cast<int>(size), Qt::Uninitialized);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buffer.data(), &size,
                                sizeof(RAWINPUTHEADER))
                != size) {
                return 0;
            }

            source->handleRawInput(buffer.constData());
        }
        return 0;
    }

    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

WindowsInputSource::WindowsInputSource(QObject *parent)
    : InputSource(parent)
{
}

WindowsInputSource::~WindowsInputSource()
{
    stop();
}

bool WindowsInputSource::start()
{
    if (m_thread.joinable()) {
        return true;
    }

    m_stop.store(false);
    m_thread = std::thread([this]() {
        runLoop();
    });
    return true;
}

void WindowsInputSource::stop()
{
    m_stop.store(true);
    if (m_window) {
        PostMessageW(static_cast<HWND>(m_window), kStopMessage, 0, 0);
    }
    if (m_thread.joinable()) {
        m_thread.join();
    }
    m_running.store(false);
}

bool WindowsInputSource::running() const
{
    return m_running.load();
}

QString WindowsInputSource::layoutId() const
{
    QMutexLocker locker(&m_mutex);
    return m_layoutId;
}

PetInputFrame WindowsInputSource::frame() const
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

void WindowsInputSource::clearPulses()
{
    QMutexLocker locker(&m_mutex);
    m_pulses.clear();
    m_dirty = false;
}

bool WindowsInputSource::hasPendingChanges() const
{
    QMutexLocker locker(&m_mutex);
    return m_dirty || !m_pulses.isEmpty();
}

void WindowsInputSource::setWindowGeometry(const QPointF &position, double scale, bool valid)
{
    QMutexLocker locker(&m_mutex);
    m_windowPosition = position;
    m_windowScale = scale > 0 ? scale : 1.0;
    m_geometryValid = valid;
}

void WindowsInputSource::runLoop()
{
    WNDCLASSEXW windowClass;
    std::memset(&windowClass, 0, sizeof(windowClass));
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = rawInputWndProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kWindowClass;
    RegisterClassExW(&windowClass);

    HWND window = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (!window) {
        qWarning().noquote() << "[input] 无法创建消息窗口，Raw Input 不可用";
        return;
    }

    SetPropW(window, L"source", reinterpret_cast<HANDLE>(this));
    m_window = window;

    RAWINPUTDEVICE devices[2];
    std::memset(devices, 0, sizeof(devices));
    devices[0].usUsagePage = 0x01;
    devices[0].usUsage = 0x06; // 键盘
    devices[0].dwFlags = RIDEV_INPUTSINK;
    devices[0].hwndTarget = window;
    devices[1].usUsagePage = 0x01;
    devices[1].usUsage = 0x02; // 鼠标
    devices[1].dwFlags = RIDEV_INPUTSINK;
    devices[1].hwndTarget = window;

    if (!RegisterRawInputDevices(devices, 2, sizeof(RAWINPUTDEVICE))) {
        qWarning().noquote() << "[input] 注册 Raw Input 设备失败";
        DestroyWindow(window);
        m_window = nullptr;
        return;
    }

    {
        QMutexLocker locker(&m_mutex);
        m_layoutId = detectLayout();
    }
    updateCursor();
    updateCapsLock();
    m_running.store(true);
    qInfo().noquote() << "[input] Raw Input 监听已启动，布局" << layoutId();

    qint64 lastPointerMs = 0;
    qint64 lastCapsMs = QDateTime::currentMSecsSinceEpoch();

    MSG message;
    while (!m_stop.load() && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);

        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastPointerMs >= kPointerIntervalMs) {
            lastPointerMs = now;
            updateCursor();
        }
        if (now - lastCapsMs >= kCapsRefreshIntervalMs) {
            lastCapsMs = now;
            updateCapsLock();
        }
    }

    RemovePropW(window, L"source");
    DestroyWindow(window);
    m_window = nullptr;
    m_running.store(false);
}

void WindowsInputSource::handleRawInput(void *rawInput)
{
    const RAWINPUT *raw = static_cast<const RAWINPUT *>(rawInput);
    if (!raw) {
        return;
    }

    if (raw->header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD &keyboard = raw->data.keyboard;
        const bool pressed = (keyboard.Flags & RI_KEY_BREAK) == 0;

        std::uint32_t scan = keyboard.MakeCode;
        if (keyboard.Flags & RI_KEY_E0) {
            scan |= 0xE000;
        }
        if (keyboard.Flags & RI_KEY_E1) {
            // E1 序列（如 Pause）无法用单个扫描码表示，交给未收录分支处理。
            scan |= 0xE100;
        }

        handleKey(scan, pressed);
        updateCapsLock();
        return;
    }

    if (raw->header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE &mouse = raw->data.mouse;
        const USHORT flags = mouse.usButtonFlags;

        if (flags & RI_MOUSE_LEFT_BUTTON_DOWN) {
            handleButton(1, true);
        }
        if (flags & RI_MOUSE_LEFT_BUTTON_UP) {
            handleButton(1, false);
        }
        if (flags & RI_MOUSE_MIDDLE_BUTTON_DOWN) {
            handleButton(2, true);
        }
        if (flags & RI_MOUSE_MIDDLE_BUTTON_UP) {
            handleButton(2, false);
        }
        if (flags & RI_MOUSE_RIGHT_BUTTON_DOWN) {
            handleButton(3, true);
        }
        if (flags & RI_MOUSE_RIGHT_BUTTON_UP) {
            handleButton(3, false);
        }
        if (flags & RI_MOUSE_BUTTON_4_DOWN) {
            handleButton(8, true);
        }
        if (flags & RI_MOUSE_BUTTON_4_UP) {
            handleButton(8, false);
        }
        if (flags & RI_MOUSE_BUTTON_5_DOWN) {
            handleButton(9, true);
        }
        if (flags & RI_MOUSE_BUTTON_5_UP) {
            handleButton(9, false);
        }
        if (flags & RI_MOUSE_WHEEL) {
            const short delta = static_cast<short>(mouse.usButtonData);
            handleWheel(delta > 0);
        }

        updateCursor();
    }
}

void WindowsInputSource::handleKey(std::uint32_t scan, bool pressed)
{
    const char *raw = DomCodesWin::codeForScan(scan);
    if (!raw) {
        QMutexLocker locker(&m_mutex);
        if (!m_warnedUnmapped) {
            m_warnedUnmapped = true;
            qWarning().noquote() << "[input] 未收录的扫描码" << Qt::hex << scan
                                 << "，后续同类扫描码不再提示";
        }
        return;
    }

    const QString code = QString::fromLatin1(raw);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_debugKeyCount < 20) {
        ++m_debugKeyCount;
        qInfo().noquote() << "[input] 键" << code << (pressed ? QStringLiteral("按下") : QStringLiteral("释放"))
                          << "scan" << Qt::hex << scan;
    }

    QMutexLocker locker(&m_mutex);

    if (pressed) {
        if (!m_downScans.contains(scan)) {
            m_downScans.insert(scan);
            if (!m_frame.keys.contains(code)) {
                m_frame.keys.append(code);
            }
        }

        // Raw Input 的自动重复只有 make 事件，这里每次 make 都产生 pulse。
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

    if (!m_downScans.contains(scan)) {
        return;
    }
    m_downScans.remove(scan);
    m_frame.keys.removeAll(code);
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void WindowsInputSource::handleButton(int detail, bool pressed)
{
    const QString code = buttonCode(detail);
    if (code.isEmpty()) {
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (m_debugButtonCount < 20) {
        ++m_debugButtonCount;
        qInfo().noquote() << "[input] 鼠标键" << detail
                          << (pressed ? QStringLiteral("按下") : QStringLiteral("释放"));
    }

    QMutexLocker locker(&m_mutex);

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

void WindowsInputSource::handleWheel(bool up)
{
    const QString code = up ? QStringLiteral("WheelUp") : QStringLiteral("WheelDown");
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    QMutexLocker locker(&m_mutex);
    PetPulse pulse;
    pulse.id = m_nextPulseId++;
    pulse.code = code;
    pulse.atMs = now;
    m_pulses.append(pulse);
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void WindowsInputSource::updateCursor()
{
    POINT point;
    if (!GetCursorPos(&point)) {
        return;
    }

    QMutexLocker locker(&m_mutex);
    const QPoint position(point.x, point.y);
    if (m_rootCursor == position) {
        return;
    }
    m_rootCursor = position;
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

void WindowsInputSource::updateCapsLock()
{
    const bool capsLock = (GetKeyState(VK_CAPITAL) & 1) != 0;

    QMutexLocker locker(&m_mutex);
    if (m_frame.capsLock == capsLock) {
        return;
    }
    m_frame.capsLock = capsLock;
    m_dirty = true;
    locker.unlock();
    emit stateChanged();
}

QString WindowsInputSource::detectLayout() const
{
    const HKL layout = GetKeyboardLayout(0);
    const LANGID language = LOWORD(static_cast<DWORD>(reinterpret_cast<quintptr>(layout)));
    const WORD primary = PRIMARYLANGID(language);
    const WORD sub = SUBLANGID(language);

    switch (primary) {
    case LANG_ENGLISH:
        return sub == SUBLANG_ENGLISH_UK ? QStringLiteral("gb") : QStringLiteral("us");
    case LANG_FRENCH:
        return QStringLiteral("fr");
    case LANG_GERMAN:
        return QStringLiteral("de");
    case LANG_JAPANESE:
        return QStringLiteral("ja");
    case LANG_KOREAN:
        return QStringLiteral("ko");
    case LANG_RUSSIAN:
        return QStringLiteral("ru");
    case LANG_SPANISH:
        return QStringLiteral("es");
    case LANG_UKRAINIAN:
        return QStringLiteral("uk");
    default:
        return QStringLiteral("us");
    }
}
