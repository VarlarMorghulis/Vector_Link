#include "splashscreen.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QPainter>
#include <QPainterPath>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QScreen>
#include <QSequentialAnimationGroup>
#include <QTimer>

namespace {
constexpr int SplashWidth = 430;
constexpr int SplashHeight = 270;
constexpr const char *FirmwareVersionText = "Firmware v1.3.10";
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

    auto *fadeIn = new QPropertyAnimation(m_opacityEffect, "opacity");
    fadeIn->setDuration(320);
    fadeIn->setStartValue(0.0);
    fadeIn->setEndValue(1.0);
    fadeIn->setEasingCurve(QEasingCurve::OutCubic);

    auto *hold = new QPropertyAnimation(m_opacityEffect, "opacity");
    hold->setDuration(1050);
    hold->setStartValue(1.0);
    hold->setEndValue(1.0);

    auto *fadeOut = new QPropertyAnimation(m_opacityEffect, "opacity");
    fadeOut->setDuration(360);
    fadeOut->setStartValue(1.0);
    fadeOut->setEndValue(0.0);
    fadeOut->setEasingCurve(QEasingCurve::InCubic);

    auto *sequence = new QSequentialAnimationGroup(this);
    sequence->addAnimation(fadeIn);
    sequence->addAnimation(hold);
    sequence->addAnimation(fadeOut);

    connect(sequence, &QSequentialAnimationGroup::finished, this, [this]() {
        hide();
        emit finished();
        deleteLater();
    });

    sequence->start(QAbstractAnimation::DeleteWhenStopped);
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
    painter.fillPath(shadowPath, QColor(15, 23, 42, 28));

    QPainterPath cardPath;
    cardPath.addRoundedRect(card, 26, 26);
    painter.fillPath(cardPath, QColor(255, 255, 255, 226));
    painter.setPen(QPen(QColor(255, 255, 255, 190), 1));
    painter.drawPath(cardPath);

    const QSize logoSize(132, 132);
    const QPixmap logo = m_logo.scaled(logoSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    const QPoint logoTopLeft((width() - logo.width()) / 2, 54);
    painter.drawPixmap(logoTopLeft, logo);

    QFont versionFont = font();
    versionFont.setPointSize(16);
    versionFont.setWeight(QFont::DemiBold);
    painter.setFont(versionFont);
    painter.setPen(QColor("#111827"));
    painter.drawText(QRectF(0, 202, width(), 34), Qt::AlignCenter, FirmwareVersionText);

    QFont nameFont = font();
    nameFont.setPointSize(9);
    painter.setFont(nameFont);
    painter.setPen(QColor("#64748b"));
    painter.drawText(QRectF(0, 232, width(), 22), Qt::AlignCenter, "Vector Link");
}
