#include "splashscreen.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>

namespace {
constexpr int SplashWidth = 430;
constexpr int SplashHeight = 270;
constexpr const char *FirmwareVersionText = "v1.3.10";
}

SplashScreen::SplashScreen(QWidget *parent)
    : QWidget(parent)
    , m_logo(QPixmap(":/motor_logo.png"))
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::SplashScreen | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFixedSize(SplashWidth, SplashHeight);

    m_opacityEffect = new QGraphicsOpacityEffect(this);
    m_opacityEffect->setOpacity(0.0);
    setGraphicsEffect(m_opacityEffect);

    if (const auto *screen = QGuiApplication::primaryScreen()) {
        const QRect area = screen->availableGeometry();
        move(area.center() - rect().center());
    }
}

void SplashScreen::start()
{
    show();
    raise();

    auto *fadeIn = new QPropertyAnimation(m_opacityEffect, "opacity");
    fadeIn->setDuration(320);
    fadeIn->setStartValue(0.0);
    fadeIn->setEndValue(1.0);
    fadeIn->setEasingCurve(QEasingCurve::OutCubic);

    fadeIn->start(QAbstractAnimation::DeleteWhenStopped);
}

void SplashScreen::finish()
{
    if (m_finishing) {
        return;
    }
    m_finishing = true;

    auto *fadeOut = new QPropertyAnimation(m_opacityEffect, "opacity");
    fadeOut->setDuration(360);
    fadeOut->setStartValue(m_opacityEffect->opacity());
    fadeOut->setEndValue(0.0);
    fadeOut->setEasingCurve(QEasingCurve::InCubic);

    connect(fadeOut, &QPropertyAnimation::finished, this, [this]() {
        hide();
        emit finished();
        deleteLater();
    });

    fadeOut->start(QAbstractAnimation::DeleteWhenStopped);
}

void SplashScreen::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF card = rect().adjusted(10, 10, -10, -10);
    QPainterPath shadowPath;
    shadowPath.addRoundedRect(card.translated(0, 8), 26, 26);
    painter.fillPath(shadowPath, QColor(15, 23, 42, 34));

    QPainterPath cardPath;
    cardPath.addRoundedRect(card, 26, 26);
    painter.fillPath(cardPath, QColor(255, 255, 255, 250));
    painter.setPen(QPen(QColor(255, 255, 255, 235), 1));
    painter.drawPath(cardPath);

    const qreal dpr = qMax<qreal>(1.0, devicePixelRatioF());
    const QSize logoSize(132, 132);
    QPixmap logo = m_logo.scaled(QSize(qRound(logoSize.width() * dpr), qRound(logoSize.height() * dpr)),
                                 Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
    logo.setDevicePixelRatio(dpr);
    const QSizeF logicalLogoSize = logo.deviceIndependentSize();
    const QPointF logoTopLeft((width() - logicalLogoSize.width()) / 2.0, 54.0);
    painter.drawPixmap(logoTopLeft, logo);

    QFont versionFont = font();
    versionFont.setPixelSize(21);
    versionFont.setWeight(QFont::DemiBold);
    painter.setFont(versionFont);
    painter.setPen(QColor("#111827"));
    painter.drawText(QRectF(0, 202, width(), 34), Qt::AlignCenter, "Vector-Link");

    QFont nameFont = font();
    nameFont.setPixelSize(12);
    painter.setFont(nameFont);
    painter.setPen(QColor("#64748b"));
    painter.drawText(QRectF(0, 232, width(), 22), Qt::AlignCenter, FirmwareVersionText);
}
