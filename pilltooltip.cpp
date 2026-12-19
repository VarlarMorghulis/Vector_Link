#include "pilltooltip.h"

#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QTextDocument>
#include <QTimer>
#include <QToolTip>
#include <QWidget>

#include <cmath>

namespace PillToolTip
{
namespace
{
constexpr int PadX = 12;
constexpr int PadY = 5;
constexpr int MinHeight = 28;
constexpr int MaxTextWidth = 320;
constexpr int AnchorGap = 6;
constexpr int AutoHideMs = 6000;

QString normalizeToolTipText(const QString &raw)
{
    QString text = raw.trimmed();
    if (text.isEmpty())
        return {};
    if (Qt::mightBeRichText(text)) {
        QTextDocument doc;
        doc.setHtml(text);
        text = doc.toPlainText().trimmed();
    }
    return text;
}

class PillTipPopup final : public QWidget
{
public:
    PillTipPopup()
        : QWidget(nullptr,
              Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint
                  | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput)
    {
        setObjectName(QStringLiteral("pillToolTip"));
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_ShowWithoutActivating, true);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAutoFillBackground(false);

        m_font = QFont(QStringLiteral("Microsoft YaHei UI"));
        m_font.setPixelSize(12);
        m_font.setWeight(QFont::DemiBold);
        m_font.setStyleStrategy(
            QFont::StyleStrategy(QFont::PreferAntialias | QFont::NoSubpixelAntialias));

        m_hideTimer.setSingleShot(true);
        connect(&m_hideTimer, &QTimer::timeout, this, &QWidget::hide);
    }

    void showTip(const QPoint &globalPos, const QString &text, QWidget *anchor)
    {
        const QString clean = normalizeToolTipText(text);
        if (clean.isEmpty()) {
            hideTip();
            return;
        }

        m_text = clean;
        m_anchor = anchor;

        const QFontMetrics metrics(m_font);
        const bool hasNewline = m_text.contains(QLatin1Char('\n'));
        const int singleWidth = metrics.horizontalAdvance(m_text);
        m_singleLine = !hasNewline && singleWidth <= MaxTextWidth;

        QSize textSize;
        if (m_singleLine) {
            textSize = QSize(singleWidth, metrics.height());
        } else {
            const QRect bounded = metrics.boundingRect(
                QRect(0, 0, MaxTextWidth, 2000), Qt::AlignLeft | Qt::TextWordWrap, m_text);
            textSize = bounded.size();
        }

        const int width = textSize.width() + PadX * 2 + 2;
        const int height = qMax(MinHeight, textSize.height() + PadY * 2 + 2);
        resize(width, height);

        QScreen *screen = QGuiApplication::screenAt(globalPos);
        if (!screen && anchor)
            screen = anchor->screen();
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        const QRect bounds = screen ? screen->availableGeometry().adjusted(6, 6, -6, -6)
                                    : QRect(0, 0, 1920, 1080);

        int x = globalPos.x() - width / 2;
        int y = globalPos.y() - height - 12;

        if (anchor && anchor->isVisible()) {
            const QRect anchorRect(anchor->mapToGlobal(QPoint(0, 0)), anchor->size());
            const int centerX = anchor->width() <= 180 ? anchorRect.center().x() : globalPos.x();
            x = centerX - width / 2;
            y = anchorRect.top() - height - AnchorGap;
            if (y < bounds.top())
                y = anchorRect.bottom() + AnchorGap;
        } else if (y < bounds.top()) {
            y = globalPos.y() + 18;
        }

        x = qBound(bounds.left(), x, qMax(bounds.left(), bounds.right() - width + 1));
        y = qBound(bounds.top(), y, qMax(bounds.top(), bounds.bottom() - height + 1));

        move(x, y);
        show();
        raise();
        update();
        m_hideTimer.start(AutoHideMs);
    }

    void hideTip()
    {
        m_hideTimer.stop();
        m_anchor.clear();
        if (isVisible())
            hide();
    }

    QWidget *anchorWidget() const { return m_anchor.data(); }
    QString text() const { return m_text; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);

        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const qreal radius = m_singleLine ? (bounds.height() * 0.5) : qMin(14.0, bounds.height() * 0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(QStringLiteral("#1a1c1f")));
        p.drawRoundedRect(bounds, radius, radius);

        p.setFont(m_font);
        p.setPen(Qt::white);
        const QRectF textRect = bounds.adjusted(PadX, PadY, -PadX, -PadY);
        if (m_singleLine) {
            p.drawText(textRect, Qt::AlignCenter | Qt::TextSingleLine, m_text);
        } else {
            p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, m_text);
        }
    }

private:
    QFont m_font;
    QString m_text;
    QPointer<QWidget> m_anchor;
    QTimer m_hideTimer;
    bool m_singleLine = true;
};

class PillTipFilter final : public QObject
{
public:
    explicit PillTipFilter(QObject *parent)
        : QObject(parent)
    {
    }

    ~PillTipFilter() override
    {
        if (m_popup)
            delete m_popup.data();
    }

    PillTipPopup *ensurePopup()
    {
        if (!m_popup)
            m_popup = new PillTipPopup;
        return m_popup.data();
    }

    PillTipPopup *popup() const { return m_popup.data(); }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        const QEvent::Type type = event->type();

        if (type == QEvent::ToolTip) {
            auto *widget = qobject_cast<QWidget *>(watched);
            if (!widget)
                return false;

            QWidget *target = widget;
            while (target && target->toolTip().isEmpty()) {
                if (target->isWindow()) {
                    target = nullptr;
                    break;
                }
                target = target->parentWidget();
            }
            if (!target) {
                hideText();
                return false;
            }
            if (!target->isEnabled() && !target->testAttribute(Qt::WA_AlwaysShowToolTips)) {
                hideText();
                return true;
            }

            const QString text = normalizeToolTipText(target->toolTip());
            if (text.isEmpty()) {
                hideText();
                return true;
            }

            auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::hideText();
            ensurePopup()->showTip(help->globalPos(), text, target);
            return true;
        }

        if (!m_popup || !m_popup->isVisible())
            return false;

        QWidget *anchor = m_popup->anchorWidget();
        switch (type) {
        case QEvent::Leave:
        case QEvent::Hide:
        case QEvent::Destroy:
            if (watched == anchor)
                m_popup->hideTip();
            break;
        case QEvent::ToolTipChange:
            if (watched == anchor) {
                const QString updated = normalizeToolTipText(anchor->toolTip());
                if (updated.isEmpty())
                    m_popup->hideTip();
                else
                    m_popup->showTip(QCursor::pos(), updated, anchor);
            }
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::KeyPress:
        case QEvent::WindowDeactivate:
        case QEvent::ApplicationDeactivate:
            m_popup->hideTip();
            break;
        case QEvent::MouseMove:
            if (anchor) {
                auto *mouse = static_cast<QMouseEvent *>(event);
                const QRect anchorRect(anchor->mapToGlobal(QPoint(0, 0)), anchor->size());
                if (!anchorRect.contains(mouse->globalPosition().toPoint()))
                    m_popup->hideTip();
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    QPointer<PillTipPopup> m_popup;
};

QPointer<PillTipFilter> g_filter;
} // namespace

void install(QApplication *app)
{
    QApplication *target = app ? app : qobject_cast<QApplication *>(QCoreApplication::instance());
    if (!target || g_filter)
        return;
    g_filter = new PillTipFilter(target);
    target->installEventFilter(g_filter);
    QObject::connect(target, &QCoreApplication::aboutToQuit, target, [] {
        if (g_filter)
            g_filter->deleteLater();
    });
}

void showText(const QPoint &globalPos, const QString &text, QWidget *anchor)
{
    install();
    if (!g_filter)
        return;
    QToolTip::hideText();
    g_filter->ensurePopup()->showTip(globalPos, text, anchor);
}

void hideText()
{
    if (g_filter && g_filter->popup())
        g_filter->popup()->hideTip();
    QToolTip::hideText();
}

bool isVisible()
{
    return g_filter && g_filter->popup() && g_filter->popup()->isVisible();
}

QWidget *popupWidget()
{
    return g_filter ? g_filter->popup() : nullptr;
}

QString currentText()
{
    return (g_filter && g_filter->popup()) ? g_filter->popup()->text() : QString();
}
} // namespace PillToolTip
