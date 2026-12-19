#include "releasenotesdialog.h"

#include <QDesktopServices>
#include <QDialog>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPoint>
#include <QPushButton>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

namespace {
constexpr QSize DialogOuterSize(540, 440);
constexpr int ShadowMargin = 18;

QString defaultLocalReleaseNotes(const QString &currentVersion)
{
    return QStringLiteral(
               "### Vector Link v%1\n\n"
               "- **\u8054\u7f51\u66f4\u65b0\u4e0e\u7248\u672c\u7ba1\u7406**\uff1a"
               "\u65b0\u589e\u201c\u8bbe\u5b9a \u2192 \u7248\u672c\u201d\u5728\u7ebf\u68c0\u6d4b\u3001"
               "SHA-256 \u5b8c\u6574\u6027\u6821\u9a8c\u4e0e\u5355\u6587\u4ef6\u4e00\u952e\u70ed\u66f4\u65b0\u91cd\u542f\u3002\n"
               "- **\u5b9e\u65f6\u6ce2\u5f62\u4e0e\u4ea4\u4e92**\uff1a"
               "\u652f\u6301 1 kHz 8 \u901a\u9053\u540c\u6b65\u91c7\u6837\u3001\u6e29\u5ea6\u72ec\u7acb\u76d1\u63a7\u3001"
               "\u6e38\u6807\u6d4b\u91cf\u4e0e CSV \u6570\u636e\u5bfc\u51fa\u3002\n"
               "- **\u95ed\u73af\u626b\u9891\u4f2f\u5fb7\u56fe**\uff1a"
               "\u652f\u6301\u7535\u6d41\u73af\u4e0e\u901f\u5ea6\u73af\u9891\u57df\u7279\u6027\u6d4b\u8bd5\u53ca\u5e26\u5bbd\u5206\u6790\u3002\n"
               "- **\u56fa\u4ef6\u5347\u7ea7\u4e0e\u8bbe\u5907\u4fdd\u62a4**\uff1a"
               "USB CDC Bootloader \u65ad\u8fde\u5b89\u5168\u6062\u590d\u3001\u6821\u9a8c\u6807\u8bb0\u4fdd\u62a4\u4e0e\u53c2\u6570\u8bb0\u5fc6\u3002\n")
        .arg(currentVersion);
}

class NotesCloseButton final : public QPushButton
{
public:
    explicit NotesCloseButton(QWidget *parent)
        : QPushButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFixedSize(24, 24);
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
            painter.drawRoundedRect(rect(), 6, 6);
        }
        const QColor ink = underMouse() ? QColor(QStringLiteral("#dc2626"))
                                        : QColor(QStringLiteral("#64748b"));
        painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        constexpr qreal inset = 7.0;
        painter.drawLine(QPointF(inset, inset), QPointF(width() - inset, height() - inset));
        painter.drawLine(QPointF(width() - inset, inset), QPointF(inset, height() - inset));
    }
};

class SparkleHeaderIcon final : public QWidget
{
public:
    explicit SparkleHeaderIcon(QWidget *parent)
        : QWidget(parent)
    {
        setFixedSize(20, 20);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.scale(width() / 16.0, height() / 16.0);
        painter.setPen(QPen(QColor(QStringLiteral("#ea580c")), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);

        QPainterPath star;
        star.moveTo(7.0, 1.5);
        star.quadTo(7.0, 6.2, 12.0, 6.5);
        star.quadTo(7.0, 6.8, 7.0, 11.5);
        star.quadTo(7.0, 6.8, 2.0, 6.5);
        star.quadTo(7.0, 6.2, 7.0, 1.5);
        painter.drawPath(star);

        QPainterPath mini;
        mini.moveTo(12.5, 9.5);
        mini.lineTo(12.5, 14.5);
        mini.moveTo(10.0, 12.0);
        mini.lineTo(15.0, 12.0);
        painter.drawPath(mini);
    }
};

class ReleaseNotesSurface final : public QDialog
{
public:
    ReleaseNotesSurface(QWidget *parent,
                        const QString &currentVersion,
                        const UpdateReleaseInfo &latestRelease)
        : QDialog(parent)
    {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setModal(true);
        setFixedSize(DialogOuterSize);

        auto *surface = new QFrame(this);
        surface->setObjectName(QStringLiteral("releaseNotesSurface"));
        surface->setGeometry(ShadowMargin,
                             ShadowMargin - 4,
                             DialogOuterSize.width() - ShadowMargin * 2,
                             DialogOuterSize.height() - ShadowMargin * 2);
        surface->setStyleSheet(QStringLiteral(
            "QFrame#releaseNotesSurface {"
            " background-color: #ffffff;"
            " border: 1px solid #d1d5db;"
            " border-radius: 12px;"
            "}"));

        auto *shadow = new QGraphicsDropShadowEffect(surface);
        shadow->setBlurRadius(28.0);
        shadow->setOffset(0.0, 6.0);
        shadow->setColor(QColor(15, 23, 42, 68));
        surface->setGraphicsEffect(shadow);

        auto *root = new QVBoxLayout(surface);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);

        // Header
        auto *header = new QWidget(surface);
        auto *headerLayout = new QHBoxLayout(header);
        headerLayout->setContentsMargins(20, 15, 16, 13);
        headerLayout->setSpacing(8);

        headerLayout->addWidget(new SparkleHeaderIcon(header), 0, Qt::AlignVCenter);

        auto *title = new QLabel(QStringLiteral("\u8fd1\u671f\u66f4\u65b0"), header);
        title->setTextInteractionFlags(Qt::NoTextInteraction);
        title->setStyleSheet(QStringLiteral(
            "background: transparent; border: none; color: #111827;"
            " font: 700 15px \"Microsoft YaHei UI\";"));
        headerLayout->addWidget(title, 0, Qt::AlignVCenter);

        const bool hasRemoteNew =
            latestRelease.isValid() && AppUpdater::isNewerVersion(latestRelease.version, currentVersion);
        const QString badgeText = hasRemoteNew
                                      ? QStringLiteral("v%1 \u6700\u65b0\u7248\u672c").arg(latestRelease.version)
                                      : QStringLiteral("v%1 \u5f53\u524d\u7248\u672c").arg(currentVersion);
        auto *badge = new QLabel(badgeText, header);
        badge->setTextInteractionFlags(Qt::NoTextInteraction);
        badge->setStyleSheet(hasRemoteNew
                                 ? QStringLiteral(
                                       "background: #fff7ed; color: #ea580c; border: 1px solid #fed7aa;"
                                       " border-radius: 9px; padding: 2px 8px; font: 600 11px \"Segoe UI\", \"Microsoft YaHei UI\";")
                                 : QStringLiteral(
                                       "background: #f1f5f9; color: #475569; border: 1px solid #e2e8f0;"
                                       " border-radius: 9px; padding: 2px 8px; font: 600 11px \"Segoe UI\", \"Microsoft YaHei UI\";"));
        headerLayout->addWidget(badge, 0, Qt::AlignVCenter);
        headerLayout->addStretch(1);

        auto *closeBtn = new NotesCloseButton(header);
        connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);
        headerLayout->addWidget(closeBtn, 0, Qt::AlignVCenter);
        root->addWidget(header);

        auto *topDivider = new QFrame(surface);
        topDivider->setFixedHeight(1);
        topDivider->setStyleSheet(QStringLiteral("background: #eef2f6; border: none;"));
        root->addWidget(topDivider);

        // Markdown Body
        auto *browser = new QTextBrowser(surface);
        browser->setOpenExternalLinks(true);
        browser->setFrameShape(QFrame::NoFrame);
        browser->setStyleSheet(QStringLiteral(
            "QTextBrowser {"
            " background: #ffffff;"
            " color: #1f2937;"
            " border: none;"
            " padding: 14px 20px;"
            " font-family: \"Microsoft YaHei UI\", \"Segoe UI\", sans-serif;"
            " font-size: 13px;"
            "}"
            "QScrollBar:vertical {"
            " background: transparent; width: 8px; margin: 4px 2px;"
            "}"
            "QScrollBar::handle:vertical {"
            " background: #cbd5e1; border-radius: 4px; min-height: 24px;"
            "}"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"));
        browser->document()->setDefaultStyleSheet(QStringLiteral(
            "h1, h2, h3 { color: #111827; margin-top: 8px; margin-bottom: 6px; }"
            "p, li { color: #334155; line-height: 1.5; }"
            "code { background-color: #f1f5f9; padding: 1px 4px; border-radius: 3px; }"
            "hr { border: none; border-top: 1px solid #e2e8f0; margin: 12px 0; }"));

        QString markdown;
        if (latestRelease.isValid() && !latestRelease.releaseNotes.trimmed().isEmpty()) {
            const QString dateSuffix = !latestRelease.publishedAt.isEmpty()
                                           ? QStringLiteral(" (%1)").arg(latestRelease.publishedAt.left(10))
                                           : QString();
            markdown = QStringLiteral("### v%1%2\n\n%3")
                           .arg(latestRelease.version, dateSuffix, latestRelease.releaseNotes.trimmed());
            if (latestRelease.version != currentVersion) {
                markdown += QStringLiteral("\n\n") + defaultLocalReleaseNotes(currentVersion);
            }
        } else {
            markdown = defaultLocalReleaseNotes(currentVersion);
        }
        browser->setMarkdown(markdown);
        root->addWidget(browser, 1);

        auto *bottomDivider = new QFrame(surface);
        bottomDivider->setFixedHeight(1);
        bottomDivider->setStyleSheet(QStringLiteral("background: #eef2f6; border: none;"));
        root->addWidget(bottomDivider);

        // Footer
        auto *footer = new QWidget(surface);
        auto *footerLayout = new QHBoxLayout(footer);
        footerLayout->setContentsMargins(20, 10, 20, 12);
        footerLayout->setSpacing(10);

        auto *allReleasesBtn = new QPushButton(
            QStringLiteral("\u5728 GitHub \u67e5\u770b\u5168\u90e8\u53d1\u7248\u8bb0\u5f55 \u2197"), footer);
        allReleasesBtn->setCursor(Qt::PointingHandCursor);
        allReleasesBtn->setFocusPolicy(Qt::NoFocus);
        allReleasesBtn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            " background: transparent; border: none; color: #64748b;"
            " padding: 4px 2px; font-size: 12px;"
            "}"
            "QPushButton:hover { color: #111827; background: transparent; }"));
        const QString targetUrl = latestRelease.isValid() && !latestRelease.htmlUrl.isEmpty()
                                      ? latestRelease.htmlUrl
                                      : AppUpdater::releasesPageUrl();
        connect(allReleasesBtn, &QPushButton::clicked, this, [targetUrl]() {
            QDesktopServices::openUrl(QUrl(targetUrl));
        });
        footerLayout->addWidget(allReleasesBtn, 0, Qt::AlignVCenter);
        footerLayout->addStretch(1);

        auto *okBtn = new QPushButton(QStringLiteral("\u77e5\u9053\u4e86"), footer);
        okBtn->setCursor(Qt::PointingHandCursor);
        okBtn->setFocusPolicy(Qt::NoFocus);
        okBtn->setMinimumSize(78, 30);
        okBtn->setStyleSheet(QStringLiteral(
            "QPushButton {"
            " background: #111827; color: #ffffff; border: 1px solid #111827;"
            " border-radius: 6px; padding: 5px 14px; font-weight: 600; font-size: 12px;"
            "}"
            "QPushButton:hover { background: #1f2937; border-color: #1f2937; }"));
        connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
        footerLayout->addWidget(okBtn, 0, Qt::AlignVCenter);

        root->addWidget(footer);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && event->position().y() <= 64.0) {
            m_dragging = true;
            m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
            event->accept();
            return;
        }
        QDialog::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_dragging && (event->buttons() & Qt::LeftButton)) {
            move(event->globalPosition().toPoint() - m_dragOffset);
            event->accept();
            return;
        }
        QDialog::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        m_dragging = false;
        QDialog::mouseReleaseEvent(event);
    }

private:
    bool m_dragging = false;
    QPoint m_dragOffset;
};
} // namespace

void ReleaseNotesDialog::show(QWidget *parent,
                              const QString &currentVersion,
                              const UpdateReleaseInfo &latestRelease)
{
    ReleaseNotesSurface dialog(parent, currentVersion, latestRelease);
    dialog.exec();
}
