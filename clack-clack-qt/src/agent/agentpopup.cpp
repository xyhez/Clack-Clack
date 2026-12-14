#include "agent/agentpopup.h"

#ifdef Q_OS_LINUX
#include "window/x11windowops.h"
#endif

#include <QFontMetrics>
#include <QGuiApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QScreen>
#include <QStyleHints>
#include <QTextLayout>
#include <QTextOption>
#include <QVBoxLayout>

namespace Agent {

namespace {

constexpr int kBubbleWidth = 300;
constexpr int kTailWidth = 10;
constexpr int kTailHeight = 16;
constexpr int kTailGap = 6;
constexpr int kVisibleMs = 5000;
constexpr int kScreenMargin = 8;
constexpr int kMaxQueuedItems = 5;
constexpr int kContentWidth = kBubbleWidth - 24;
constexpr auto kPopupWindowType = "_NET_WM_WINDOW_TYPE_NOTIFICATION";

QString formatDuration(qint64 durationMs)
{
    if (durationMs <= 0) {
        return QString();
    }
    const qint64 seconds = durationMs / 1000;
    if (seconds < 60) {
        return QStringLiteral("%1s").arg(seconds);
    }
    const qint64 minutes = seconds / 60;
    if (minutes < 60) {
        return QStringLiteral("%1m%2s").arg(minutes).arg(seconds % 60);
    }
    return QStringLiteral("%1h%2m").arg(minutes / 60).arg(minutes % 60);
}

QRect availableFor(const QRect &anchor)
{
    if (const QScreen *screen = QGuiApplication::screenAt(anchor.center())) {
        return screen->availableGeometry();
    }
    if (const QScreen *primary = QGuiApplication::primaryScreen()) {
        return primary->availableGeometry();
    }
    return QRect();
}

QPoint bubbleAnchor(const QRect &pet)
{
    // 猫头大约在舞台宽度的 50%、高度的 42% 处，气泡贴在这里最像对话。
    return QPoint(pet.left() + qRound(pet.width() * 0.50), pet.top() + qRound(pet.height() * 0.42));
}

QString elideToLines(const QString &text, const QFont &font, int width, int maxLines)
{
    const QString source = text.simplified();
    if (source.isEmpty() || width <= 0 || maxLines <= 0) {
        return QString();
    }

    QTextLayout layout(source, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();

    QStringList lines;
    QTextLine line = layout.createLine();
    while (line.isValid()) {
        line.setLineWidth(width);
        const int start = line.textStart();
        const int length = line.textLength();
        if (lines.size() == maxLines - 1) {
            if (start + length < source.size()) {
                lines.append(QFontMetrics(font).elidedText(source.mid(start), Qt::ElideRight, width));
            } else {
                lines.append(source.mid(start, length));
            }
            break;
        }
        lines.append(source.mid(start, length));
        line = layout.createLine();
    }
    layout.endLayout();
    return lines.join(QLatin1Char('\n'));
}

bool systemIsDark()
{
    const Qt::ColorScheme scheme = QGuiApplication::styleHints()->colorScheme();
    if (scheme == Qt::ColorScheme::Dark) {
        return true;
    }
    if (scheme == Qt::ColorScheme::Light) {
        return false;
    }
    return QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
}

} // namespace

Popup::Popup(QWidget *parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setCursor(Qt::PointingHandCursor);
    setFixedWidth(kBubbleWidth + kTailWidth);

    m_title = new QLabel(this);
    m_body = new QLabel(this);
    m_detail = new QLabel(this);
    for (QLabel *label : {m_title, m_body, m_detail}) {
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setTextFormat(Qt::PlainText);
    }
    m_body->setWordWrap(false);
    m_body->setTextFormat(Qt::PlainText);
    m_body->setStyleSheet(QStringLiteral("font-size: 12px;"));

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(2);
    layout->addWidget(m_title);
    layout->addWidget(m_body);
    layout->addWidget(m_detail);
    layout->setContentsMargins(kTailWidth + 12, 10, 12, 10);

    applyTheme();

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &Popup::hideAndContinue);

    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this]() {
        applyTheme();
        if (m_showing) {
            resizeBubble();
            reposition(m_anchor);
        }
    });
}

void Popup::applyTheme()
{
    if (systemIsDark()) {
        m_fill = QColor(43, 45, 49, 245);
        m_border = QColor(255, 255, 255, 32);
        m_titleColor = QColor(242, 243, 245);
        m_bodyColor = QColor(213, 217, 223);
        m_detailColor = QColor(168, 173, 181);
        m_shadowAlpha = 70;
    } else {
        m_fill = QColor(248, 249, 251, 245);
        m_border = QColor(0, 0, 0, 30);
        m_titleColor = QColor(31, 35, 41);
        m_bodyColor = QColor(58, 63, 71);
        m_detailColor = QColor(107, 114, 128);
        m_shadowAlpha = 28;
    }

    m_title->setStyleSheet(QStringLiteral("color: %1; font-size: 13px; font-weight: 600;")
                               .arg(m_titleColor.name()));
    m_body->setStyleSheet(QStringLiteral("color: %1; font-size: 12px;").arg(m_bodyColor.name()));
    m_detail->setStyleSheet(QStringLiteral("color: %1; font-size: 11px;").arg(m_detailColor.name()));
    update();
}

void Popup::enqueue(const Transition &transition, const QRect &anchor)
{
    m_queue.enqueue(Item{transition, anchor});
    while (m_queue.size() > kMaxQueuedItems) {
        m_queue.dequeue();
    }
    if (!m_showing) {
        showNext();
    }
}

void Popup::showNext()
{
    if (m_showing || m_queue.isEmpty()) {
        return;
    }

    const Item item = m_queue.dequeue();
    m_sessionID = item.transition.sessionID;
    m_status = item.transition.to;
    m_anchor = item.anchor;

    const QFontMetrics titleMetrics(m_title->font());
    m_title->setText(titleMetrics.elidedText(item.transition.title, Qt::ElideRight, kContentWidth));

    const QString body = elideToLines(item.transition.message, m_body->font(), kContentWidth, 2);
    m_body->setText(body);
    m_body->setVisible(!body.isEmpty());

    m_detail->setText(detailText(item.transition));

    const QRect available = availableFor(item.anchor);
    const QPoint tip = bubbleAnchor(item.anchor);
    const int rightEdge = tip.x() + kTailGap + kBubbleWidth + kTailWidth;
    m_tailOnLeft = !available.isValid() || rightEdge <= available.right() - kScreenMargin;

    resizeBubble();
    reposition(item.anchor);

    m_showing = true;
    show();
    raise();
    m_timer.start(kVisibleMs);
}

void Popup::resizeBubble()
{
    QLayout *bubbleLayout = layout();
    bubbleLayout->setContentsMargins(m_tailOnLeft ? kTailWidth + 12 : 12, 10,
                                     m_tailOnLeft ? 12 : kTailWidth + 12, 10);
    bubbleLayout->activate();
    setFixedHeight(bubbleLayout->sizeHint().height());
}

void Popup::reposition(const QRect &anchor)
{
    const QRect available = availableFor(anchor);
    const QPoint tip = bubbleAnchor(anchor);

    int x = m_tailOnLeft ? tip.x() + kTailGap : tip.x() - kBubbleWidth - kTailWidth - kTailGap;
    int y = tip.y() - height() / 2;
    if (available.isValid()) {
        x = qBound(available.left() + kScreenMargin, x,
                   available.right() - width() - kScreenMargin);
        y = qBound(available.top() + kScreenMargin, y,
                   available.bottom() - height() - kScreenMargin);
    }
    move(x, y);
}

void Popup::hideAndContinue()
{
    m_timer.stop();
    hide();
    m_showing = false;
    if (!m_queue.isEmpty()) {
        QTimer::singleShot(150, this, &Popup::showNext);
    }
}

void Popup::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int cardLeft = m_tailOnLeft ? kTailWidth : 0;
    const int cardWidth = width() - kTailWidth;
    const QRectF card(cardLeft + 0.5, 0.5, cardWidth - 1.0, height() - 1.0);

    QPainterPath shape;
    shape.addRoundedRect(card, 12, 12);

    QPainterPath tail;
    const qreal midY = height() / 2.0;
    const qreal half = kTailHeight / 2.0;
    if (m_tailOnLeft) {
        tail.moveTo(kTailWidth, midY - half);
        tail.lineTo(0, midY);
        tail.lineTo(kTailWidth, midY + half);
    } else {
        tail.moveTo(width() - kTailWidth, midY - half);
        tail.lineTo(width(), midY);
        tail.lineTo(width() - kTailWidth, midY + half);
    }
    tail.closeSubpath();
    shape = shape.united(tail);

    painter.fillPath(shape.translated(0, 2), QColor(0, 0, 0, m_shadowAlpha));
    painter.fillPath(shape, m_fill);
    painter.strokePath(shape, QPen(m_border, 1));
}

void Popup::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const QString sessionID = m_sessionID;
    hideAndContinue();
    if (!sessionID.isEmpty()) {
        emit activated(sessionID);
    }
}

void Popup::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
#ifdef Q_OS_LINUX
    // Qt 在映射窗口时会重写窗口类型，和 PetWindow 一样需要延迟收敛。
    X11WindowOps::setWindowType(winId(), kPopupWindowType);
    QTimer::singleShot(0, this, [this]() {
        X11WindowOps::setWindowType(winId(), kPopupWindowType);
    });
    QTimer::singleShot(200, this, [this]() {
        X11WindowOps::setWindowType(winId(), kPopupWindowType);
    });
#endif
}

QString Popup::statusText(Status status)
{
    switch (status) {
    case Status::WaitingPermission:
        return QStringLiteral("等待权限");
    case Status::WaitingAnswer:
        return QStringLiteral("等待回答");
    case Status::Succeeded:
        return QStringLiteral("已完成");
    case Status::Failed:
        return QStringLiteral("执行失败");
    case Status::Interrupted:
        return QStringLiteral("已中断");
    case Status::Running:
        return QStringLiteral("运行中");
    case Status::Idle:
        return QStringLiteral("空闲");
    }
    return QStringLiteral("未知");
}

QString Popup::detailText(const Transition &transition)
{
    QString detail = statusText(transition.to);
    const QString duration = formatDuration(transition.durationMs);
    if (!duration.isEmpty()) {
        detail += QStringLiteral(" · %1").arg(duration);
    }
    if (!transition.tool.isEmpty()) {
        detail += QStringLiteral(" · %1").arg(transition.tool);
    }
    return detail;
}

} // namespace Agent
