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
constexpr QSize ConfirmDialogSize(340, 224);
constexpr QSize ConfirmSurfaceSize(300, 184);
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
                  bool darkTheme,
                  bool showConfirmButtons = false,
                  const QString &okText = QStringLiteral("OK"),
                  const QString &cancelText = QStringLiteral("Cancel"))
        : QDialog(parent)
    {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setModal(true);
        const QSize dialogSize = showConfirmButtons ? ConfirmDialogSize : DialogSize;
        const QSize surfaceSize = showConfirmButtons ? ConfirmSurfaceSize : SurfaceSize;
        setFixedSize(dialogSize);

        auto *surface = new QFrame(this);
        surface->setObjectName(QStringLiteral("styledMessageSurface"));
        // Match the reference panel ratio and reserve a broad transparent gutter for the shadow.
        surface->setGeometry(20, 12, surfaceSize.width(), surfaceSize.height());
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

        if (showConfirmButtons) {
            layout->addSpacing(12);
            auto *buttonRow = new QHBoxLayout;
            buttonRow->setContentsMargins(0, 0, 0, 0);
            buttonRow->setSpacing(12);
            buttonRow->addStretch(1);

            auto *okButton = new QPushButton(okText, surface);
            okButton->setObjectName(QStringLiteral("styledMessageOkButton"));
            okButton->setCursor(Qt::PointingHandCursor);
            okButton->setFocusPolicy(Qt::NoFocus);
            okButton->setAutoDefault(false);
            okButton->setDefault(false);
            okButton->setFixedSize(82, 28);
            okButton->setStyleSheet(darkTheme
                                        ? QStringLiteral(
                                              "QPushButton#styledMessageOkButton {"
                                              " background-color: #f4f4f5;"
                                              " color: #18181b;"
                                              " border: 1px solid #f4f4f5;"
                                              " border-radius: 6px;"
                                              " font: 600 12px \"Microsoft YaHei\";"
                                              " padding: 0;"
                                              "}"
                                              "QPushButton#styledMessageOkButton:hover {"
                                              " background-color: #ffffff;"
                                              " border-color: #ffffff;"
                                              "}"
                                              "QPushButton#styledMessageOkButton:pressed {"
                                              " background-color: #e4e4e7;"
                                              "}")
                                        : QStringLiteral(
                                              "QPushButton#styledMessageOkButton {"
                                              " background-color: #111827;"
                                              " color: #ffffff;"
                                              " border: 1px solid #111827;"
                                              " border-radius: 6px;"
                                              " font: 600 12px \"Microsoft YaHei\";"
                                              " padding: 0;"
                                              "}"
                                              "QPushButton#styledMessageOkButton:hover {"
                                              " background-color: #1f2937;"
                                              "}"));
            connect(okButton, &QPushButton::clicked, this, &QDialog::accept);

            auto *cancelButton = new QPushButton(cancelText, surface);
            cancelButton->setObjectName(QStringLiteral("styledMessageCancelButton"));
            cancelButton->setCursor(Qt::PointingHandCursor);
            cancelButton->setFocusPolicy(Qt::NoFocus);
            cancelButton->setAutoDefault(false);
            cancelButton->setDefault(false);
            cancelButton->setFixedSize(82, 28);
            cancelButton->setStyleSheet(darkTheme
                                            ? QStringLiteral(
                                                  "QPushButton#styledMessageCancelButton {"
                                                  " background-color: rgba(255, 255, 255, 18);"
                                                  " color: #f4f4f5;"
                                                  " border: 1px solid rgba(255, 255, 255, 70);"
                                                  " border-radius: 6px;"
                                                  " font: 12px \"Microsoft YaHei\";"
                                                  " padding: 0;"
                                                  "}"
                                                  "QPushButton#styledMessageCancelButton:hover {"
                                                  " background-color: rgba(255, 255, 255, 34);"
                                                  "}"
                                                  "QPushButton#styledMessageCancelButton:pressed {"
                                                  " background-color: rgba(255, 255, 255, 12);"
                                                  "}")
                                            : QStringLiteral(
                                                  "QPushButton#styledMessageCancelButton {"
                                                  " background-color: #ffffff;"
                                                  " color: #111827;"
                                                  " border: 1px solid #cbd5e1;"
                                                  " border-radius: 6px;"
                                                  " font: 12px \"Microsoft YaHei\";"
                                                  " padding: 0;"
                                                  "}"
                                                  "QPushButton#styledMessageCancelButton:hover {"
                                                  " background-color: #f8fafc;"
                                                  "}"));
            connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);

            buttonRow->addWidget(okButton);
            buttonRow->addWidget(cancelButton);
            buttonRow->addStretch(1);
            layout->addLayout(buttonRow);
        }
        // Keep the normal size, but leave room for every wrapped line above the buttons.
        if (darkTheme) {
            surface->ensurePolished();
            const int extra = layout->totalHeightForWidth(surface->width()) - surface->height();
            if (extra > 0) {
                surface->resize(surface->width(), surface->height() + extra);
                setFixedHeight(dialogSize.height() + extra);
            }
        }
    }
};
}

QDialog *StyledMessageDialog::createNotice(QWidget *parent, const QString &title, const QString &description)
{
    auto *dialog = new DialogSurface(parent, QStringLiteral(":/dialog_warning_grey.png"), title, description, true);
    dialog->setModal(false);
    return dialog;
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

bool StyledMessageDialog::confirm(QWidget *parent,
                                  const QString &type,
                                  const QString &description,
                                  const QString &okText,
                                  const QString &cancelText)
{
    DialogSurface dialog(parent,
                         QStringLiteral(":/dialog_warning_grey.png"),
                         QStringLiteral("\u8b66\u544a\uff1a") + type,
                         description,
                         true,
                         true,
                         okText,
                         cancelText);
    return dialog.exec() == QDialog::Accepted;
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
