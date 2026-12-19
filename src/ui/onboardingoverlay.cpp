#include "onboardingoverlay.h"

#include <QApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr int CardWidth = 316;
constexpr int CardMargin = 14;
constexpr int ArrowGap = 12;
constexpr int ArrowHalfWidth = 7;
constexpr int ArrowDepth = 7;
constexpr qreal SpotlightRadius = 8.0;

class OverlayCloseButton final : public QPushButton
{
public:
    explicit OverlayCloseButton(QWidget *parent)
        : QPushButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFixedSize(22, 22);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setStyleSheet(QStringLiteral("background: transparent; border: none; padding: 0;"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (underMouse()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#f1f5f9")));
            painter.drawRoundedRect(rect(), 5, 5);
        }
        const QColor ink = underMouse() ? QColor(QStringLiteral("#dc2626"))
                                        : QColor(QStringLiteral("#64748b"));
        painter.setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        constexpr qreal inset = 6.5;
        painter.drawLine(QPointF(inset, inset), QPointF(width() - inset, height() - inset));
        painter.drawLine(QPointF(width() - inset, inset), QPointF(inset, height() - inset));
    }
};

class StepDotButton final : public QPushButton
{
public:
    explicit StepDotButton(QWidget *parent)
        : QPushButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(5, 5);
        setStyleSheet(QStringLiteral("background: transparent; border: none; padding: 0;"));
    }

    void setActive(bool active)
    {
        if (m_active == active) {
            return;
        }
        m_active = active;
        setFixedSize(active ? 14 : 5, 5);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_active ? QColor(QStringLiteral("#111827"))
                                  : (underMouse() ? QColor(QStringLiteral("#94a3b8"))
                                                  : QColor(QStringLiteral("#cbd5e1"))));
        painter.drawRoundedRect(QRectF(rect()), 2.5, 2.5);
    }

private:
    bool m_active = false;
};
} // namespace

OnboardingOverlay::OnboardingOverlay(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("onboardingOverlay"));
    setAttribute(Qt::WA_StyledBackground, false);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setFocusPolicy(Qt::StrongFocus);
    hide();

    if (parent) {
        parent->installEventFilter(this);
        if (QWidget *topWindow = parent->window()) {
            topWindow->installEventFilter(this);
        }
    }

    m_card = new QFrame(this);
    m_card->setObjectName(QStringLiteral("onboardingCard"));
    m_card->setFixedWidth(CardWidth);
    m_card->setStyleSheet(QStringLiteral(
        "QFrame#onboardingCard {"
        "  background-color: #ffffff;"
        "  border: 1px solid #d1d5db;"
        "  border-radius: 10px;"
        "}"
        "QLabel#onboardingBadge {"
        "  background-color: #f4f7fb;"
        "  border: 1px solid #dce5f1;"
        "  border-radius: 4px;"
        "  color: #111827;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 11px;"
        "  font-weight: 600;"
        "  padding: 2px 7px;"
        "}"
        "QLabel#onboardingTitle {"
        "  background: transparent;"
        "  border: none;"
        "  color: #111827;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 14px;"
        "  font-weight: 700;"
        "}"
        "QLabel#onboardingDesc {"
        "  background: transparent;"
        "  border: none;"
        "  color: #475569;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 12px;"
        "}"
        "QFrame#onboardingDivider {"
        "  background-color: #eef2f6;"
        "  border: none;"
        "  min-height: 1px;"
        "  max-height: 1px;"
        "}"
        "QPushButton#onboardingSkipBtn {"
        "  background: transparent;"
        "  border: none;"
        "  color: #64748b;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 12px;"
        "  padding: 4px 6px;"
        "}"
        "QPushButton#onboardingSkipBtn:hover {"
        "  color: #111827;"
        "}"
        "QPushButton#onboardingPrevBtn {"
        "  background-color: #ffffff;"
        "  border: 1px solid #d1d5db;"
        "  border-radius: 6px;"
        "  color: #1f2937;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 12px;"
        "  padding: 4px 10px;"
        "  min-height: 18px;"
        "}"
        "QPushButton#onboardingPrevBtn:hover {"
        "  background-color: #f8fafc;"
        "  border-color: #94a3b8;"
        "}"
        "QPushButton#onboardingNextBtn {"
        "  background-color: #111827;"
        "  border: 1px solid #111827;"
        "  border-radius: 6px;"
        "  color: #ffffff;"
        "  font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
        "  font-size: 12px;"
        "  font-weight: 600;"
        "  padding: 4px 12px;"
        "  min-height: 18px;"
        "}"
        "QPushButton#onboardingNextBtn:hover {"
        "  background-color: #1f2937;"
        "  border-color: #1f2937;"
        "}"));

    auto *shadow = new QGraphicsDropShadowEffect(m_card);
    shadow->setBlurRadius(24.0);
    shadow->setOffset(0.0, 6.0);
    shadow->setColor(QColor(15, 23, 42, 58));
    m_card->setGraphicsEffect(shadow);

    auto *cardLayout = new QVBoxLayout(m_card);
    cardLayout->setContentsMargins(16, 13, 14, 13);
    cardLayout->setSpacing(0);

    auto *headerRow = new QHBoxLayout;
    headerRow->setContentsMargins(0, 0, 0, 0);
    headerRow->setSpacing(8);

    m_badgeLabel = new QLabel(m_card);
    m_badgeLabel->setObjectName(QStringLiteral("onboardingBadge"));
    m_badgeLabel->setCursor(Qt::ArrowCursor);
    m_badgeLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    headerRow->addWidget(m_badgeLabel, 0, Qt::AlignVCenter);
    headerRow->addStretch(1);

    m_closeButton = new OverlayCloseButton(m_card);
    m_closeButton->setObjectName(QStringLiteral("onboardingCloseBtn"));
    m_closeButton->setToolTip(QStringLiteral("\u9000\u51fa\u5f15\u5bfc"));
    connect(m_closeButton, &QPushButton::clicked, this, [this]() {
        finish(false);
    });
    headerRow->addWidget(m_closeButton, 0, Qt::AlignVCenter);
    cardLayout->addLayout(headerRow);

    cardLayout->addSpacing(10);

    m_titleLabel = new QLabel(m_card);
    m_titleLabel->setObjectName(QStringLiteral("onboardingTitle"));
    m_titleLabel->setWordWrap(true);
    m_titleLabel->setCursor(Qt::ArrowCursor);
    m_titleLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    cardLayout->addWidget(m_titleLabel);

    cardLayout->addSpacing(6);

    m_descLabel = new QLabel(m_card);
    m_descLabel->setObjectName(QStringLiteral("onboardingDesc"));
    m_descLabel->setWordWrap(true);
    m_descLabel->setCursor(Qt::ArrowCursor);
    m_descLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    cardLayout->addWidget(m_descLabel);

    cardLayout->addSpacing(13);

    auto *divider = new QFrame(m_card);
    divider->setObjectName(QStringLiteral("onboardingDivider"));
    divider->setFrameShape(QFrame::NoFrame);
    cardLayout->addWidget(divider);

    cardLayout->addSpacing(10);

    auto *footerRow = new QHBoxLayout;
    footerRow->setContentsMargins(0, 0, 0, 0);
    footerRow->setSpacing(6);

    m_dotsContainer = new QWidget(m_card);
    m_dotsContainer->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_dotsLayout = new QHBoxLayout(m_dotsContainer);
    m_dotsLayout->setContentsMargins(0, 0, 0, 0);
    m_dotsLayout->setSpacing(4);
    footerRow->addWidget(m_dotsContainer, 0, Qt::AlignVCenter);
    footerRow->addStretch(1);

    m_skipButton = new QPushButton(QStringLiteral("\u8df3\u8fc7"), m_card);
    m_skipButton->setObjectName(QStringLiteral("onboardingSkipBtn"));
    m_skipButton->setCursor(Qt::PointingHandCursor);
    m_skipButton->setFocusPolicy(Qt::NoFocus);
    connect(m_skipButton, &QPushButton::clicked, this, [this]() {
        finish(false);
    });
    footerRow->addWidget(m_skipButton, 0, Qt::AlignVCenter);

    m_prevButton = new QPushButton(QStringLiteral("\u4e0a\u4e00\u6b65"), m_card);
    m_prevButton->setObjectName(QStringLiteral("onboardingPrevBtn"));
    m_prevButton->setCursor(Qt::PointingHandCursor);
    m_prevButton->setFocusPolicy(Qt::NoFocus);
    connect(m_prevButton, &QPushButton::clicked, this, [this]() {
        if (m_currentStep > 0) {
            showStep(m_currentStep - 1);
        }
    });
    footerRow->addWidget(m_prevButton, 0, Qt::AlignVCenter);

    m_nextButton = new QPushButton(QStringLiteral("\u4e0b\u4e00\u6b65"), m_card);
    m_nextButton->setObjectName(QStringLiteral("onboardingNextBtn"));
    m_nextButton->setCursor(Qt::PointingHandCursor);
    m_nextButton->setFocusPolicy(Qt::NoFocus);
    connect(m_nextButton, &QPushButton::clicked, this, [this]() {
        if (m_currentStep + 1 < m_steps.size()) {
            showStep(m_currentStep + 1);
        } else {
            finish(true);
        }
    });
    footerRow->addWidget(m_nextButton, 0, Qt::AlignVCenter);

    cardLayout->addLayout(footerRow);

    m_fadeAnim = new QPropertyAnimation(this, "backdropOpacity", this);
    m_fadeAnim->setDuration(180);
    m_fadeAnim->setEasingCurve(QEasingCurve::OutCubic);
}

void OnboardingOverlay::setSteps(QVector<Step> steps)
{
    m_steps = std::move(steps);
    rebuildDots();
}

void OnboardingOverlay::start(int startIndex)
{
    if (m_steps.isEmpty()) {
        return;
    }

    m_active = true;
    syncToParentGeometry();
    show();
    raise();
    setFocus(Qt::OtherFocusReason);

    m_fadeAnim->stop();
    setBackdropOpacity(0.0);
    m_fadeAnim->setStartValue(0.0);
    m_fadeAnim->setEndValue(1.0);
    m_fadeAnim->start();

    showStep(qBound(0, startIndex, m_steps.size() - 1));
}

void OnboardingOverlay::finish(bool completed)
{
    if (!m_active) {
        return;
    }
    m_active = false;
    m_fadeAnim->stop();
    hide();
    emit finished(completed);
}

QRect OnboardingOverlay::currentCardRect() const
{
    return m_card ? m_card->geometry() : QRect();
}

void OnboardingOverlay::setBackdropOpacity(qreal opacity)
{
    m_backdropOpacity = qBound(0.0, opacity, 1.0);
    update();
}

void OnboardingOverlay::rebuildDots()
{
    for (auto *dot : m_dotButtons) {
        if (m_dotsLayout) {
            m_dotsLayout->removeWidget(dot);
        }
        dot->deleteLater();
    }
    m_dotButtons.clear();

    for (int i = 0; i < m_steps.size(); ++i) {
        auto *dot = new StepDotButton(m_dotsContainer);
        dot->setToolTip(m_steps.at(i).title);
        connect(dot, &QPushButton::clicked, this, [this, i]() {
            if (m_active && i != m_currentStep) {
                showStep(i);
            }
        });
        m_dotsLayout->addWidget(dot, 0, Qt::AlignVCenter);
        m_dotButtons.append(dot);
    }
}

void OnboardingOverlay::updateDotStates()
{
    for (int i = 0; i < m_dotButtons.size(); ++i) {
        static_cast<StepDotButton *>(m_dotButtons.at(i))->setActive(i == m_currentStep);
    }
}

void OnboardingOverlay::showStep(int index)
{
    if (index < 0 || index >= m_steps.size()) {
        return;
    }

    m_currentStep = index;
    const Step &step = m_steps.at(index);

    if (step.onBeforeShow) {
        step.onBeforeShow();
        if (QWidget *p = parentWidget()) {
            if (QLayout *lay = p->layout()) {
                lay->activate();
            }
        }
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 30);
    }

    if (!m_active) {
        return;
    }

    m_badgeLabel->setText(step.badge);
    m_titleLabel->setText(step.title);
    m_descLabel->setText(step.description);

    const bool isFirst = (index == 0);
    const bool isLast = (index == m_steps.size() - 1);
    m_prevButton->setVisible(!isFirst);
    m_skipButton->setVisible(!isLast);
    if (!step.nextButtonText.isEmpty()) {
        m_nextButton->setText(step.nextButtonText);
    } else {
        m_nextButton->setText(isLast ? QStringLiteral("\u5f00\u59cb\u4f7f\u7528")
                                     : QStringLiteral("\u4e0b\u4e00\u6b65"));
    }

    updateDotStates();
    syncToParentGeometry();
    raise();
    updateGeometryAndLayout();
    QTimer::singleShot(0, this, [this]() {
        if (m_active) {
            raise();
            updateGeometryAndLayout();
        }
    });
}

void OnboardingOverlay::syncToParentGeometry()
{
    if (QWidget *p = parentWidget()) {
        if (geometry() != p->rect()) {
            setGeometry(p->rect());
        }
    }
}

void OnboardingOverlay::updateGeometryAndLayout()
{
    if (!m_active || m_currentStep < 0 || m_currentStep >= m_steps.size() || !m_card) {
        return;
    }

    const Step &step = m_steps.at(m_currentStep);

    m_card->setFixedWidth(qMin(CardWidth, qMax(240, width() - CardMargin * 2)));
    m_card->adjustSize();
    const QSize cardSize = m_card->sizeHint().expandedTo(m_card->size());
    m_card->resize(m_card->width(), cardSize.height());

    m_hasSpotlight = false;
    m_spotlightRect = QRect();
    m_arrowSide = ArrowSide::None;

    if (step.targetRect) {
        QRect raw = step.targetRect(this);
        if (raw.isValid() && raw.width() > 2 && raw.height() > 2) {
            const int pad = qMax(0, step.spotlightPadding);
            raw = raw.adjusted(-pad, -pad, pad, pad);
            raw = raw.intersected(rect().adjusted(2, 2, -2, -2));
            if (raw.isValid() && raw.width() > 4 && raw.height() > 4) {
                m_spotlightRect = raw;
                m_hasSpotlight = true;
            }
        }
    }

    const int w = width();
    const int h = height();
    const int cw = m_card->width();
    const int ch = m_card->height();

    if (!m_hasSpotlight || step.placement == Placement::Center) {
        const int x = qMax(CardMargin, (w - cw) / 2);
        const int y = qMax(CardMargin, (h - ch) / 2);
        m_card->move(x, y);
        update();
        return;
    }

    if (step.placement == Placement::InsideBottom) {
        const int x = qBound(CardMargin, m_spotlightRect.center().x() - cw / 2, qMax(CardMargin, w - cw - CardMargin));
        const int y = qBound(CardMargin, m_spotlightRect.bottom() - ch - 52, qMax(CardMargin, h - ch - CardMargin));
        m_card->move(x, y);
        m_arrowSide = ArrowSide::None;
        update();
        return;
    }

    struct Candidate
    {
        Placement placement;
        bool fits = false;
        QPoint pos;
        ArrowSide arrow = ArrowSide::None;
    };

    auto evalPlacement = [&](Placement p) -> Candidate {
        Candidate c;
        c.placement = p;
        const int cx = m_spotlightRect.center().x();
        const int cy = m_spotlightRect.center().y();
        switch (p) {
        case Placement::Bottom: {
            const int y = m_spotlightRect.bottom() + ArrowGap;
            const int x = qBound(CardMargin, cx - cw / 2, qMax(CardMargin, w - cw - CardMargin));
            c.pos = QPoint(x, y);
            c.fits = (y + ch <= h - CardMargin);
            c.arrow = ArrowSide::Top;
            break;
        }
        case Placement::Top: {
            const int y = m_spotlightRect.top() - ArrowGap - ch;
            const int x = qBound(CardMargin, cx - cw / 2, qMax(CardMargin, w - cw - CardMargin));
            c.pos = QPoint(x, y);
            c.fits = (y >= CardMargin);
            c.arrow = ArrowSide::Bottom;
            break;
        }
        case Placement::Right: {
            const int x = m_spotlightRect.right() + ArrowGap;
            const int y = qBound(CardMargin, cy - ch / 2, qMax(CardMargin, h - ch - CardMargin));
            c.pos = QPoint(x, y);
            c.fits = (x + cw <= w - CardMargin);
            c.arrow = ArrowSide::Left;
            break;
        }
        case Placement::Left: {
            const int x = m_spotlightRect.left() - ArrowGap - cw;
            const int y = qBound(CardMargin, cy - ch / 2, qMax(CardMargin, h - ch - CardMargin));
            c.pos = QPoint(x, y);
            c.fits = (x >= CardMargin);
            c.arrow = ArrowSide::Right;
            break;
        }
        default:
            break;
        }
        return c;
    };

    QVector<Placement> order;
    order.append(step.placement);
    for (Placement fallback : {Placement::Bottom, Placement::Right, Placement::Left, Placement::Top}) {
        if (!order.contains(fallback)) {
            order.append(fallback);
        }
    }

    Candidate chosen;
    bool foundFit = false;
    for (Placement p : order) {
        const Candidate c = evalPlacement(p);
        if (c.fits) {
            chosen = c;
            foundFit = true;
            break;
        }
    }

    if (foundFit) {
        m_card->move(chosen.pos);
        m_arrowSide = chosen.arrow;
        const QRect cardRect = m_card->geometry();
        switch (m_arrowSide) {
        case ArrowSide::Top:
            m_arrowTip = QPoint(qBound(cardRect.left() + 20, m_spotlightRect.center().x(), cardRect.right() - 20),
                                cardRect.top() - ArrowDepth);
            break;
        case ArrowSide::Bottom:
            m_arrowTip = QPoint(qBound(cardRect.left() + 20, m_spotlightRect.center().x(), cardRect.right() - 20),
                                cardRect.bottom() + ArrowDepth);
            break;
        case ArrowSide::Left:
            m_arrowTip = QPoint(cardRect.left() - ArrowDepth,
                                qBound(cardRect.top() + 20, m_spotlightRect.center().y(), cardRect.bottom() - 20));
            break;
        case ArrowSide::Right:
            m_arrowTip = QPoint(cardRect.right() + ArrowDepth,
                                qBound(cardRect.top() + 20, m_spotlightRect.center().y(), cardRect.bottom() - 20));
            break;
        case ArrowSide::None:
            break;
        }
    } else {
        const int x = qBound(CardMargin, (w - cw) / 2, qMax(CardMargin, w - cw - CardMargin));
        const int y = qBound(CardMargin, (h - ch) / 2, qMax(CardMargin, h - ch - CardMargin));
        m_card->move(x, y);
        m_arrowSide = ArrowSide::None;
    }

    update();
}

void OnboardingOverlay::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int alpha = qRound(112.0 * m_backdropOpacity);
    QPainterPath backdropPath;
    backdropPath.addRect(QRectF(rect()));

    if (m_hasSpotlight && m_spotlightRect.isValid()) {
        QPainterPath holePath;
        holePath.addRoundedRect(QRectF(m_spotlightRect), SpotlightRadius, SpotlightRadius);
        backdropPath = backdropPath.subtracted(holePath);
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(15, 23, 42, alpha));
    painter.drawPath(backdropPath);

    if (m_hasSpotlight && m_spotlightRect.isValid()) {
        const QRectF ringRect = QRectF(m_spotlightRect).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(255, 255, 255, qRound(215.0 * m_backdropOpacity)), 2.5));
        painter.drawRoundedRect(ringRect, SpotlightRadius, SpotlightRadius);
        painter.setPen(QPen(QColor(17, 24, 39, qRound(235.0 * m_backdropOpacity)), 1.5));
        painter.drawRoundedRect(ringRect, SpotlightRadius, SpotlightRadius);
    }

    if (m_arrowSide != ArrowSide::None && m_card && m_card->isVisible()) {
        const QRect r = m_card->geometry();
        QPolygonF tri;
        QPointF baseA;
        QPointF baseB;
        switch (m_arrowSide) {
        case ArrowSide::Top:
            baseA = QPointF(m_arrowTip.x() - ArrowHalfWidth, r.top() + 1.0);
            baseB = QPointF(m_arrowTip.x() + ArrowHalfWidth, r.top() + 1.0);
            tri << baseA << QPointF(m_arrowTip.x(), r.top() - ArrowDepth) << baseB;
            break;
        case ArrowSide::Bottom:
            baseA = QPointF(m_arrowTip.x() - ArrowHalfWidth, r.bottom() - 1.0);
            baseB = QPointF(m_arrowTip.x() + ArrowHalfWidth, r.bottom() - 1.0);
            tri << baseA << QPointF(m_arrowTip.x(), r.bottom() + ArrowDepth) << baseB;
            break;
        case ArrowSide::Left:
            baseA = QPointF(r.left() + 1.0, m_arrowTip.y() - ArrowHalfWidth);
            baseB = QPointF(r.left() + 1.0, m_arrowTip.y() + ArrowHalfWidth);
            tri << baseA << QPointF(r.left() - ArrowDepth, m_arrowTip.y()) << baseB;
            break;
        case ArrowSide::Right:
            baseA = QPointF(r.right() - 1.0, m_arrowTip.y() - ArrowHalfWidth);
            baseB = QPointF(r.right() - 1.0, m_arrowTip.y() + ArrowHalfWidth);
            tri << baseA << QPointF(r.right() + ArrowDepth, m_arrowTip.y()) << baseB;
            break;
        case ArrowSide::None:
            break;
        }

        if (tri.size() == 3) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#ffffff")));
            painter.drawPolygon(tri);

            painter.setPen(QPen(QColor(QStringLiteral("#d1d5db")), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawLine(tri.at(0), tri.at(1));
            painter.drawLine(tri.at(1), tri.at(2));
        }
    }
}

void OnboardingOverlay::mousePressEvent(QMouseEvent *event)
{
    event->accept();
}

void OnboardingOverlay::keyPressEvent(QKeyEvent *event)
{
    if (!m_active) {
        QWidget::keyPressEvent(event);
        return;
    }

    switch (event->key()) {
    case Qt::Key_Escape:
        finish(false);
        event->accept();
        return;
    case Qt::Key_Right:
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (m_currentStep + 1 < m_steps.size()) {
            showStep(m_currentStep + 1);
        } else {
            finish(true);
        }
        event->accept();
        return;
    case Qt::Key_Left:
        if (m_currentStep > 0) {
            showStep(m_currentStep - 1);
        }
        event->accept();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

bool OnboardingOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_active) {
        return QWidget::eventFilter(watched, event);
    }

    if (watched == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)) {
        syncToParentGeometry();
        raise();
        updateGeometryAndLayout();
        return false;
    }

    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Escape ||
            keyEvent->key() == Qt::Key_Left ||
            keyEvent->key() == Qt::Key_Right ||
            keyEvent->key() == Qt::Key_Return ||
            keyEvent->key() == Qt::Key_Enter) {
            keyPressEvent(keyEvent);
            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}
