#include "styledmessagedialog.h"

#include "uiiconutils.h"

#include <QDialog>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
constexpr QSize DialogSize(340, 200);
constexpr QSize SurfaceSize(300, 160);
constexpr int IconCanvasSize = 16;
constexpr int IconContentSize = 14;

class CloseButton final : public QPushButton
{
public:
    CloseButton(QWidget *parent, bool darkTheme)
        : QPushButton(parent)
        , m_darkTheme(darkTheme)
    {
        setCursor(Qt::PointingHandCursor);
        setFixedSize(IconContentSize, IconContentSize);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setStyleSheet(QStringLiteral("background: transparent; border: none; padding: 0;"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor color = m_darkTheme
                                 ? (underMouse() ? QColor(QStringLiteral("#f4f4f5"))
                                                 : QColor(QStringLiteral("#aeb0b2")))
                                 : (underMouse() ? QColor(QStringLiteral("#e11d48"))
                                                 : QColor(QStringLiteral("#1f2937")));
        QPen pen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        constexpr qreal inset = 1.75;
        painter.drawLine(QPointF(inset, inset), QPointF(width() - inset, height() - inset));
        painter.drawLine(QPointF(width() - inset, inset), QPointF(inset, height() - inset));
    }

private:
    const bool m_darkTheme;
};

class DialogSurface final : public QDialog
{
public:
    DialogSurface(QWidget *parent,
                  const QString &iconPath,
                  const QString &heading,
                  const QString &body,
                  bool darkTheme)
        : QDialog(parent)
    {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setModal(true);
        setFixedSize(DialogSize);

        auto *surface = new QFrame(this);
        surface->setObjectName(QStringLiteral("styledMessageSurface"));
        // Match the reference panel ratio and reserve a broad transparent gutter for the shadow.
        surface->setGeometry(20, 12, SurfaceSize.width(), SurfaceSize.height());
        surface->setStyleSheet(darkTheme
                                   ? QStringLiteral(
                                         "QFrame#styledMessageSurface {"
                                         " background-color: rgba(52, 52, 54, 248);"
                                         " border: 1px solid rgba(255, 255, 255, 55);"
                                         " border-radius: 10px;"
                                         "}")
                                   : QStringLiteral(
                                         "QFrame#styledMessageSurface {"
                                         " background-color: rgba(238, 240, 242, 245);"
                                         " border: 1px solid rgba(30, 41, 59, 110);"
                                         " border-radius: 10px;"
                                         "}"));

        auto *shadow = new QGraphicsDropShadowEffect(surface);
        shadow->setBlurRadius(24.0);
        shadow->setOffset(0.0, 5.0);
        shadow->setColor(QColor(0, 0, 0, 145));
        surface->setGraphicsEffect(shadow);

        auto *layout = new QVBoxLayout(surface);
        layout->setContentsMargins(17, 13, 17, 16);
        layout->setSpacing(0);

        auto *topRow = new QHBoxLayout;
        topRow->setContentsMargins(0, 0, 0, 0);
        auto *icon = new QLabel(surface);
        icon->setFixedSize(IconCanvasSize, IconCanvasSize);
        icon->setAlignment(Qt::AlignCenter);
        icon->setStyleSheet(QStringLiteral("background: transparent; border: none; padding: 0;"));
        icon->setPixmap(UiIconUtils::pixmap(iconPath,
                                            QSize(IconCanvasSize, IconCanvasSize),
                                            QSize(IconContentSize, IconContentSize),
                                            UiIconUtils::BoundsMode::Alpha,
                                            {},
                                            1.0,
                                            4.0));
        topRow->addWidget(icon, 0, Qt::AlignVCenter);
        topRow->addStretch(1);

        auto *close = new CloseButton(surface, darkTheme);
        close->setObjectName(QStringLiteral("styledMessageClose"));
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        topRow->addWidget(close, 0, Qt::AlignVCenter);
        layout->addLayout(topRow);
        layout->addSpacing(16);

        auto *headingLabel = new QLabel(heading, surface);
        headingLabel->setWordWrap(true);
        headingLabel->setStyleSheet((darkTheme ? QStringLiteral("#f4f4f5")
                                               : QStringLiteral("#111827"))
                                        .prepend(QStringLiteral(
                                            "background: transparent; border: none; color: "))
                                        .append(QStringLiteral(
                                            "; font: 600 16px \"Microsoft YaHei\";")));
        layout->addWidget(headingLabel);
        layout->addSpacing(9);

        auto *bodyLabel = new QLabel(body, surface);
        bodyLabel->setWordWrap(true);
        bodyLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        bodyLabel->setStyleSheet((darkTheme ? QStringLiteral("#dedee0")
                                            : QStringLiteral("#334155"))
                                     .prepend(QStringLiteral(
                                         "background: transparent; border: none; color: "))
                                     .append(QStringLiteral(
                                         "; font: 12px \"Microsoft YaHei\"; line-height: 1.35;")));
        layout->addWidget(bodyLabel, 1);
    }
};
}

void StyledMessageDialog::warning(QWidget *parent, const QString &type, const QString &description)
{
    show(parent, Kind::Warning, type, description);
}

void StyledMessageDialog::information(QWidget *parent, const QString &type, const QString &description)
{
    show(parent, Kind::Information, type, description);
}

void StyledMessageDialog::detail(QWidget *parent, const QString &parameter, const QString &description)
{
    show(parent, Kind::Detail, parameter, description);
}

void StyledMessageDialog::show(QWidget *parent, Kind kind, const QString &title, const QString &description)
{
    const bool isWarning = kind == Kind::Warning;
    const QString icon = isWarning ? QStringLiteral(":/dialog_warning_grey.png")
                                   : QStringLiteral(":/dialog_info.png");
    const QString prefix = isWarning ? QStringLiteral("\u8b66\u544a\uff1a")
                                     : kind == Kind::Detail ? QStringLiteral("\u89e3\u91ca\uff1a")
                                                            : QStringLiteral("\u63d0\u793a\uff1a");
    DialogSurface dialog(parent, icon, prefix + title, description, isWarning);
    dialog.exec();
}
