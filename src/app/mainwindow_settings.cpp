#include "mainwindow.h"
#include "mcpbridge.h"
#include "aipolicy.h"
#include <QTextBrowser>
#include <QDialog>
#include <QButtonGroup>
#include <QShortcut>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTextTable>
#include <QApplication>
#include <QClipboard>
#include "appupdater.h"
#include "releasenotesdialog.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEasingCurve>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QUrl>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace {
const QString RememberParametersKey = QStringLiteral("settings/rememberParameters");
const QString ParameterValuesKey = QStringLiteral("settings/parameterValues");
const QString CsvDirectoryKey = QStringLiteral("settings/csvExportDirectory");
const QString OnboardingCompletedVersionKey = QStringLiteral("onboarding/completedVersion");

QString defaultCsvDirectory()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (directory.isEmpty() || !QDir(directory).exists()) {
        directory = QDir::homePath();
    }
    return directory;
}

QString formatByteSize(qint64 bytes)
{
    if (bytes <= 0) {
        return QStringLiteral("0 B");
    }
    constexpr double kb = 1024.0;
    constexpr double mb = 1024.0 * 1024.0;
    if (bytes >= static_cast<qint64>(mb)) {
        return QStringLiteral("%1 MB").arg(bytes / mb, 0, 'f', 1);
    }
    if (bytes >= static_cast<qint64>(kb)) {
        return QStringLiteral("%1 KB").arg(bytes / kb, 0, 'f', 0);
    }
    return QStringLiteral("%1 B").arg(bytes);
}

enum class VersionCardGlyph
{
    DownloadTray,
    RefreshCw,
    GitHubMark,
    Sparkles,
    GuideCompass,
};

class VersionCardIconEngine final : public QIconEngine
{
public:
    VersionCardIconEngine(VersionCardGlyph glyph, bool lightOnDark = false)
        : m_glyph(glyph)
        , m_lightOnDark(lightOnDark)
    {
    }

    QIconEngine *clone() const override
    {
        return new VersionCardIconEngine(m_glyph, m_lightOnDark);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const qreal effectiveScale = scale > 0.0 ? scale : 1.0;
        const QSize pixelSize(qMax(1, size.width()), qMax(1, size.height()));
        QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        {
            QPainter painter(&image);
            paint(&painter, QRect(QPoint(0, 0), pixelSize), mode, state);
        }
        QPixmap pm = QPixmap::fromImage(image);
        pm.setDevicePixelRatio(effectiveScale);
        return pm;
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State) override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const qreal side = qMin(rect.width(), rect.height());
        painter->translate(rect.x() + (rect.width() - side) / 2.0,
                           rect.y() + (rect.height() - side) / 2.0);
        painter->scale(side / 16.0, side / 16.0);

        const QColor ink = m_lightOnDark
                               ? QColor(QStringLiteral("#ffffff"))
                               : (mode == QIcon::Disabled ? QColor(QStringLiteral("#94a3b8"))
                                                          : QColor(QStringLiteral("#1f2937")));

        switch (m_glyph) {
        case VersionCardGlyph::DownloadTray: {
            painter->setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(8.0, 2.2);
            path.lineTo(8.0, 10.4);
            path.moveTo(5.0, 7.6);
            path.lineTo(8.0, 10.6);
            path.lineTo(11.0, 7.6);
            path.moveTo(2.6, 10.6);
            path.lineTo(2.6, 12.8);
            path.quadTo(2.6, 13.6, 3.4, 13.6);
            path.lineTo(12.6, 13.6);
            path.quadTo(13.4, 13.6, 13.4, 12.8);
            path.lineTo(13.4, 10.6);
            painter->drawPath(path);
            break;
        }
        case VersionCardGlyph::RefreshCw: {
            painter->setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            // End at 45 degrees so the tangent runs straight into the arrow tip.
            const QRectF circle(2.4, 2.4, 11.2, 11.2);
            QPainterPath path;
            path.arcMoveTo(circle, -30);
            path.arcTo(circle, -30, -285);
            path.lineTo(14, 6);
            path.lineTo(14, 2);
            path.moveTo(14, 6);
            path.lineTo(10, 6);
            painter->drawPath(path);
            break;
        }
        case VersionCardGlyph::GitHubMark: {
            painter->setPen(QPen(ink, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            QPainterPath cat;
            // Clean recognizable GitHub Octocat outline at 16x16
            cat.moveTo(6.0, 14.0);
            cat.lineTo(6.0, 11.8);
            cat.quadTo(6.0, 10.8, 5.2, 10.3);
            cat.cubicTo(3.0, 9.8, 2.3, 8.2, 2.3, 6.4);
            cat.quadTo(2.3, 4.9, 3.2, 3.9);
            cat.quadTo(2.9, 2.6, 3.4, 1.7);
            cat.quadTo(4.4, 1.7, 5.5, 2.6);
            cat.quadTo(6.8, 2.2, 8.0, 2.2);
            cat.quadTo(9.2, 2.2, 10.5, 2.6);
            cat.quadTo(11.6, 1.7, 12.6, 1.7);
            cat.quadTo(13.1, 2.6, 12.8, 3.9);
            cat.quadTo(13.7, 4.9, 13.7, 6.4);
            cat.cubicTo(13.7, 8.2, 13.0, 9.8, 10.8, 10.3);
            cat.quadTo(10.0, 10.8, 10.0, 11.8);
            cat.lineTo(10.0, 14.0);
            cat.moveTo(6.0, 12.4);
            cat.cubicTo(4.2, 13.0, 3.8, 11.2, 2.6, 10.9);
            painter->drawPath(cat);
            break;
        }
        case VersionCardGlyph::Sparkles: {
            painter->setPen(QPen(ink, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            QPainterPath star;
            star.moveTo(6.8, 2.0);
            star.quadTo(6.8, 6.5, 11.3, 6.8);
            star.quadTo(6.8, 7.1, 6.8, 11.6);
            star.quadTo(6.8, 7.1, 2.3, 6.8);
            star.quadTo(6.8, 6.5, 6.8, 2.0);
            painter->drawPath(star);

            QPainterPath accents;
            accents.moveTo(12.6, 1.8);
            accents.lineTo(12.6, 5.0);
            accents.moveTo(11.0, 3.4);
            accents.lineTo(14.2, 3.4);

            accents.moveTo(12.2, 10.6);
            accents.lineTo(12.2, 14.2);
            accents.moveTo(10.4, 12.4);
            accents.lineTo(14.0, 12.4);
            painter->drawPath(accents);
            break;
        }
        case VersionCardGlyph::GuideCompass: {
            painter->setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(QRectF(2.0, 2.0, 12.0, 12.0));
            QPainterPath needle;
            needle.moveTo(10.6, 5.4);
            needle.lineTo(9.0, 9.0);
            needle.lineTo(5.4, 10.6);
            needle.lineTo(7.0, 7.0);
            needle.closeSubpath();
            painter->drawPath(needle);
            break;
        }
        }
        painter->restore();
    }

private:
    VersionCardGlyph m_glyph;
    bool m_lightOnDark = false;
};

class SettingsToggle final : public QAbstractButton
{
public:
    explicit SettingsToggle(bool checked, QWidget *parent) : QAbstractButton(parent)
    {
        setCheckable(true);
        setChecked(checked);
        setFixedSize(42, 24);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        m_position = checked ? 1.0 : 0.0;
        m_animation = new QVariantAnimation(this);
        m_animation->setDuration(180);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_position = value.toReal();
            update();
        });
        connect(this, &QAbstractButton::toggled, this, [this](bool enabled) {
            m_animation->stop();
            m_animation->setStartValue(m_position);
            m_animation->setEndValue(enabled ? 1.0 : 0.0);
            m_animation->start();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        if (!isEnabled())
            painter.setOpacity(0.38);
        const QColor offColor("#cccccc");
        const QColor onColor("#000000");
        const qreal position = qBound(0.0, m_position, 1.0);
        painter.setBrush(QColor::fromRgbF(
            offColor.redF() + (onColor.redF() - offColor.redF()) * position,
            offColor.greenF() + (onColor.greenF() - offColor.greenF()) * position,
            offColor.blueF() + (onColor.blueF() - offColor.blueF()) * position));
        painter.drawRoundedRect(QRectF(1, 2, 40, 20), 10, 10);
        painter.setBrush(Qt::white);
        painter.drawEllipse(QRectF(3 + 18 * position, 4, 16, 16));
    }

private:
    QVariantAnimation *m_animation = nullptr;
    qreal m_position = 0.0;
};

QIcon guideIcon(int index)
{
    QPixmap image(72, 72);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.scale(4, 4);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor("#393939"), 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (index == 0) {
        p.drawLine(9, 2, 9, 11);
        p.drawPolyline(QPolygonF{{5, 7}, {9, 11}, {13, 7}});
        p.drawPolyline(QPolygonF{{2, 11}, {2, 15}, {16, 15}, {16, 11}});
    } else if (index == 1) {
        p.drawRoundedRect(QRectF(3, 2, 12, 14), 2, 2);
        p.drawLine(6, 6, 12, 6);
        p.drawLine(6, 9, 10, 9);
        p.drawLine(3, 13, 15, 13);
    } else if (index == 2) {
        p.drawPolyline(QPolygonF{{5, 5}, {1.5, 9}, {5, 13}});
        p.drawPolyline(QPolygonF{{13, 5}, {16.5, 9}, {13, 13}});
        p.drawLine(10, 3, 8, 15);
    } else {
        p.drawPolygon(QPolygonF{{9, 1.5}, {15, 4}, {15, 10}, {13, 13.5}, {9, 16}, {5, 13.5}, {3, 10}, {3, 4}});
        p.drawPolyline(QPolygonF{{6.5, 8.5}, {8.5, 10.5}, {12, 7}});
    }
    p.end();
    image.setDevicePixelRatio(4);
    return QIcon(image);
}

// Keep the embedded guides and exported Markdown in sync. Style the parsed
// blocks instead of maintaining a second, hand-written HTML version.
void loadGuidePage(QTextBrowser *view, QString markdown)
{
    markdown.replace("\r\n", "\n");
    if (markdown.startsWith("---\n")) {
        const int end = markdown.indexOf("\n---\n", 4);
        if (end >= 0)
            markdown.remove(0, end + 5);
    }
    view->setMarkdown(markdown.trimmed());
    auto *doc = view->document();
    doc->setDocumentMargin(0);
    doc->setIndentWidth(24);
    auto frame = doc->rootFrame()->frameFormat();
    frame.setRightMargin(18);
    doc->rootFrame()->setFrameFormat(frame);
    QTextCursor edit(doc);
    edit.beginEditBlock();
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        QTextCursor cursor(block);
        auto fmt = block.blockFormat();
        const int level = fmt.headingLevel();
        auto *table = cursor.currentTable();
        fmt.setTopMargin(level == 2 ? 16 : 0);
        fmt.setBottomMargin(table ? 0 : level ? 10 : 12);
        fmt.setLineHeight(level ? 125 : table ? 138 : 155, QTextBlockFormat::ProportionalHeight);
        cursor.setBlockFormat(fmt);
        if (level) {
            QTextCharFormat type;
            type.setProperty(QTextFormat::FontPixelSize, level == 1 ? 22 : 16);
            type.setFontWeight(QFont::DemiBold);
            type.setForeground(QColor("#1c1c1c"));
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            cursor.setCharFormat(type);
        } else {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto run = it.fragment();
                if (!run.charFormat().isAnchor())
                    continue;
                cursor.setPosition(run.position());
                cursor.setPosition(run.position() + run.length(), QTextCursor::KeepAnchor);
                QTextCharFormat link;
                link.setForeground(QColor("#292929"));
                link.setFontUnderline(true);
                cursor.mergeCharFormat(link);
            }
        }
        if (table && table->firstPosition() == block.position()) {
            auto style = table->format();
            style.setWidth(QTextLength(QTextLength::PercentageLength, 100));
            style.setBorder(0);
            style.setCellPadding(8);
            style.setCellSpacing(0);
            style.setBottomMargin(14);
            table->setFormat(style);
            for (int r = 0; r < table->rows(); ++r) {
                for (int c = 0; c < table->columns(); ++c) {
                    auto cell = table->cellAt(r, c);
                    auto fill = cell.format();
                    fill.setBackground(QColor(!r ? "#eeeeee" : r % 2 ? "#ffffff" : "#f8f8f8"));
                    cell.setFormat(fill);
                }
            }
        }
    }
    edit.endEditBlock();
    view->moveCursor(QTextCursor::Start);
}

void showAiGuide(QWidget *parent)
{
    auto *dialog = new QDialog(parent);
    dialog->setObjectName("aiGuide");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Vector Link · AI 使用指南");
    dialog->setMinimumSize(640, 410);
    dialog->resize(900, 610);
    dialog->setStyleSheet(R"(
        #guideRail { background:#f7f7f7; border-right:1px solid #ececec; }
        #guideRail QLabel { background:transparent; color:#202020; font-size:15px; font-weight:600; }
        #guideRail QPushButton { background:transparent; color:#383838; border:0; border-radius:8px;
            text-align:left; padding:0 12px; font-size:13px; }
        #guideRail QPushButton:hover { background:#efefef; }
        #guideRail QPushButton:checked { background:#e7e7e7; color:#141414; font-weight:600; }
        #guideRail QLineEdit { background:white; color:#303030; border:1px solid #e3e3e3;
            border-radius:8px; padding:0 9px; font-size:12px; }
        #guideRail QLineEdit:focus { border-color:#999999; }
        #aiGuide QTextBrowser { border:0; color:#3b3b3b; font-size:14px; background:white;
            selection-background-color:#dedede; selection-color:#171717; }
        #aiGuide QScrollBar:vertical { width:7px; margin:1px; background:transparent; }
        #aiGuide QScrollBar::handle:vertical { background:#d2d2d2; border-radius:3px; min-height:34px; }
        #aiGuide QScrollBar::handle:vertical:hover { background:#a0a0a0; }
        #aiGuide QScrollBar::add-line:vertical,#aiGuide QScrollBar::sub-line:vertical { height:0; border:0; }
        #aiGuide QScrollBar::add-page:vertical,#aiGuide QScrollBar::sub-page:vertical { background:transparent; }
    )");
    auto *box = new QHBoxLayout(dialog);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    auto *rail = new QFrame;
    rail->setObjectName("guideRail");
    rail->setFixedWidth(184);
    box->addWidget(rail);
    auto *nav = new QVBoxLayout(rail);
    nav->setContentsMargins(14, 22, 14, 16);
    nav->setSpacing(5);
    auto *title = new QLabel("AI 使用指南");
    title->setContentsMargins(10, 0, 0, 13);
    nav->addWidget(title);
    auto *group = new QButtonGroup(dialog);
    auto *pages = new QStackedWidget;
    pages->setContentsMargins(30, 22, 10, 16);
    box->addWidget(pages, 1);
    const QStringList names { "INSTALL.md", "SKILL.md", "TOOLS.md", "SAFETY.md" };
    const QStringList titles { "安装与升级", "使用技能", "工具速查", "操作边界" };
    for (int i = 0; i < names.size(); ++i) {
        auto *button = new QPushButton(guideIcon(i), "  " + titles[i]);
        button->setAccessibleName(titles[i]);
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setIconSize(QSize(18, 18));
        button->setFixedHeight(36);
        button->setCursor(Qt::PointingHandCursor);
        group->addButton(button, i);
        nav->addWidget(button);
        auto *view = new QTextBrowser;
        view->setAccessibleName(titles[i]);
        view->setOpenLinks(false);
        view->setFrameShape(QFrame::NoFrame);
        view->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        QObject::connect(view, &QTextBrowser::anchorClicked, group, [group, names](const QUrl &url) {
            if (auto *target = group->button(names.indexOf(url.fileName())))
                target->click();
        });
        QFile file(":/agent/" + names[i]);
        if (file.open(QIODevice::ReadOnly))
            loadGuidePage(view, QString::fromUtf8(file.readAll()));
        else
            view->setPlainText("无法读取 " + names[i]);
        pages->addWidget(view);
    }
    QObject::connect(group, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    group->button(0)->setChecked(true);
    nav->addStretch();
    auto *find = new QLineEdit;
    find->setPlaceholderText("查找本页     Ctrl+F");
    find->setAccessibleName("查找本页");
    find->setClearButtonEnabled(true);
    find->setFixedHeight(32);
    find->setToolTip("Enter 查找下一处");
    nav->addWidget(find);
    auto *shortcut = new QShortcut(QKeySequence::Find, dialog);
    QObject::connect(shortcut, &QShortcut::activated, find, [find] { find->setFocus(); find->selectAll(); });
    auto *noMatch = new QLabel("本页无匹配结果");
    noMatch->setStyleSheet("color:#686868;font-weight:400;font-size:12px;padding-left:8px;");
    nav->insertWidget(nav->indexOf(find), noMatch);
    noMatch->hide();
    auto search = [pages, find, noMatch](bool next) {
        auto *view = qobject_cast<QTextBrowser *>(pages->currentWidget());
        const auto query = find->text();
        if (next && !query.isEmpty() && view->find(query))
            return;
        view->moveCursor(QTextCursor::Start);
        noMatch->setVisible(!query.isEmpty() && !view->find(query));
    };
    QObject::connect(find, &QLineEdit::textChanged, pages, [search] { search(false); });
    QObject::connect(find, &QLineEdit::returnPressed, pages, [search] { search(true); });
    QObject::connect(pages, &QStackedWidget::currentChanged, pages, [find, search] {
        if (!find->text().isEmpty())
            search(false);
    });
    dialog->show();
}
} // namespace

void MainWindow::loadAppSettings()
{
    QSettings settings;
    m_aiEnabled = settings.value("ai/enabled",false).toBool();
    m_rememberParameters = settings.value(RememberParametersKey, false).toBool();
    if (m_rememberParameters) {
        m_savedParameterValues = settings.value(ParameterValuesKey).toMap();
    }
    m_csvExportDirectory = settings.value(CsvDirectoryKey, defaultCsvDirectory()).toString();
    if (m_csvExportDirectory.isEmpty() || !QDir(m_csvExportDirectory).exists()) {
        m_csvExportDirectory = defaultCsvDirectory();
    }
    m_completedOnboardingVersion = settings.value(OnboardingCompletedVersionKey, 0).toInt();
}

void MainWindow::saveAppSettings()
{
    QSettings settings;
    settings.setValue(RememberParametersKey, m_rememberParameters);
    settings.setValue(CsvDirectoryKey, m_csvExportDirectory);
    settings.setValue(OnboardingCompletedVersionKey, m_completedOnboardingVersion);
    if (m_rememberParameters) {
        // Read the editors as well as committed values, including a field that
        // still has focus when the window closes. Never write to the device.
        QVariantMap values;
        for (const auto &binding : std::as_const(m_parameterUiBindings)) {
            double value = 0.0;
            if (binding.readUiValue && binding.readUiValue(&value) && std::isfinite(value)) {
                values.insert(binding.key, value);
            }
        }
        settings.setValue(ParameterValuesKey, values);
    } else {
        settings.remove(ParameterValuesKey);
    }
    settings.sync();
}

void MainWindow::restoreRememberedParameters()
{
    if (!m_rememberParameters) return;
    for (auto it = m_savedParameterValues.cbegin(); it != m_savedParameterValues.cend(); ++it) {
        bool ok = false;
        const double value = it.value().toDouble(&ok);
        if (ok && std::isfinite(value)) {
            syncParameterUiValueByKey(it.key(), value);
        }
    }
    m_savedParameterValues.clear();
    enforceSensorlessMtpaExclusivityAfterLoad(this);
}

QString MainWindow::csvExportPath(const QString &fileName) const
{
    const QString directory = QDir(m_csvExportDirectory).exists()
        ? m_csvExportDirectory : defaultCsvDirectory();
    return QDir(directory).filePath(fileName);
}

QWidget *MainWindow::createSettingsPanel()
{
    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("settingsPanel");
    auto *root = new QVBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *scroll = new QScrollArea(panel);
    scroll->setObjectName("settingsScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(scroll);
    auto *center = new QHBoxLayout(body);
    center->setContentsMargins(16, 8, 16, 18);
    auto *content = new QWidget;
    content->setMaximumWidth(920);
    center->addStretch();
    center->addWidget(content, 1);
    center->addStretch();
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(18);

    auto makeGroup = [layout](const QString &title) {
        auto *section = new QVBoxLayout;
        section->setSpacing(7);
        auto *heading = new QLabel(title);
        heading->setObjectName("settingsGroupTitle");
        section->addWidget(heading);
        auto *card = new QFrame;
        card->setObjectName("settingsGroupBox");
        auto *rows = new QVBoxLayout(card);
        rows->setContentsMargins(18, 4, 18, 4);
        rows->setSpacing(0);
        section->addWidget(card);
        layout->addLayout(section);
        return rows;
    };
    auto line = [](QVBoxLayout *group, const QString &title) {
        if (group->count()) {
            auto *divider = new QFrame;
            divider->setObjectName("settingsDivider");
            divider->setFixedHeight(1);
            group->addWidget(divider);
        }
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        row->setContentsMargins(0, 6, 0, 6);
        auto *label = new QLabel(title);
        label->setMinimumHeight(30);
        label->setObjectName("settingsItemLabel");
        row->addWidget(label, 1);
        group->addLayout(row);
        return row;
    };
    auto *general = makeGroup("通用");
    const QString remember = "记住上次设置的参数";
    auto *parameterRow = line(general, remember);
    auto *rememberToggle = new SettingsToggle(m_rememberParameters, body);
    rememberToggle->setObjectName("rememberParametersToggle");
    rememberToggle->setAccessibleName(remember);
    rememberToggle->setChecked(m_rememberParameters);
    connect(rememberToggle, &QAbstractButton::toggled, this, [this](bool enabled) {
        m_rememberParameters = enabled;
        saveAppSettings();
    });
    parameterRow->addWidget(rememberToggle, 0, Qt::AlignVCenter);

    const QString directoryTitle = "CSV 默认导出位置";
    auto *directoryRow = line(general, directoryTitle);
    auto *directoryInput = new QLineEdit(QDir::toNativeSeparators(m_csvExportDirectory), body);
    directoryInput->setObjectName("settingsDirectoryInput");
    directoryInput->setReadOnly(true);
    directoryInput->setMinimumWidth(100);
    directoryInput->setMinimumHeight(30);
    directoryInput->setAccessibleName(directoryTitle);
    directoryInput->setToolTip(directoryInput->text());
    directoryRow->addWidget(directoryInput, 2);
    auto *browseButton = makeButton(QStringLiteral("\u6d4f\u89c8\u2026"));
    browseButton->setObjectName("settingsBrowseButton");
    browseButton->setMinimumWidth(76);
    connect(browseButton, &QPushButton::clicked, this, [this, directoryInput]() {
        const QString directory = QFileDialog::getExistingDirectory(this,
            QStringLiteral("\u9009\u62e9 CSV \u5bfc\u51fa\u6587\u4ef6\u9ed8\u8ba4\u4f4d\u7f6e"), m_csvExportDirectory);
        if (directory.isEmpty()) return;
        const QFileInfo info(directory);
        if (!info.isDir() || !info.isWritable()) {
            StyledMessageDialog::warning(this, QStringLiteral("\u65e0\u6cd5\u4f7f\u7528\u6b64\u6587\u4ef6\u5939"),
                QStringLiteral("\u8bf7\u9009\u62e9\u53ef\u5199\u5165\u7684\u6587\u4ef6\u5939\u3002"));
            return;
        }
        m_csvExportDirectory = QDir::cleanPath(directory);
        directoryInput->setText(QDir::toNativeSeparators(m_csvExportDirectory));
        directoryInput->setToolTip(directoryInput->text());
        saveAppSettings();
    });
    directoryRow->addWidget(browseButton);

    auto action = [](QHBoxLayout *row, const QString &label) {
        auto *button = new QPushButton(label);
        button->setObjectName("settingsBrowseButton");
        button->setMinimumSize(88, 30);
        button->setCursor(Qt::PointingHandCursor);
        row->addWidget(button);
        return button;
    };
    auto option = [this, line, body](QVBoxLayout *group, QString label, QString key, bool initial = true) {
        auto *sw = new SettingsToggle(QSettings().value(key, initial).toBool(), body);
        sw->setObjectName(key.section('/', -1));
        sw->setAccessibleName(label);
        connect(sw, &QAbstractButton::toggled, this, [key](bool enabled) {
            QSettings().setValue(key, enabled);
        });
        line(group, label)->addWidget(sw);
        return sw;
    };

    auto *ai = makeGroup("外部 AI 接入（MCP）");
    m_aiSettingsCard = ai->parentWidget();
    auto *toggle = option(ai, "启用 AI 接入", "ai/enabled", false);
    toggle->setObjectName("aiAccessToggle");
    connect(toggle, &QAbstractButton::toggled, this, &MainWindow::setAiEnabled);
    auto *access = option(ai, "允许本机 Agent 访问 · stdio", "ai/mcpEnabled");
    access->setEnabled(m_aiEnabled);
    connect(toggle, &QAbstractButton::toggled, access, &QWidget::setEnabled);
    connect(access, &QAbstractButton::toggled, this, [this](bool on) {
        if (m_mcp)
            m_mcp->enable(m_aiEnabled && on);
    });
    auto *service = line(ai, "MCP 服务状态");
    m_aiStatus = new QLabel("未启用");
    m_aiStatus->setTextFormat(Qt::PlainText);
    m_aiStatus->setWordWrap(true);
    m_aiStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_aiStatus->setMaximumWidth(380);
    m_aiStatus->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    service->addWidget(m_aiStatus);
    m_aiDisconnect = createDisconnectAction();
    service->addWidget(m_aiDisconnect);
    auto *config = line(ai, "客户端配置");
    auto copy = [this, config, action](QString label, bool prompt) {
        auto *button = action(config, label);
        if (prompt)
            button->setObjectName("installPrompt");
        button->setMinimumWidth(prompt ? 130 : 96);
        button->setAccessibleName(label);
        button->setToolTip(prompt ? QStringLiteral("复制安装指令") : QStringLiteral("复制 MCP 配置"));
        connect(button, &QPushButton::clicked, this, [button, label, prompt] {
            QApplication::clipboard()->setText(prompt ? McpServer::installPrompt() : McpServer::configuration());
            button->setText("已复制");
            QTimer::singleShot(1400, button, [button, label] { button->setText(label); });
        });
    };
    copy("复制配置", false);
    copy("复制 AI 安装指令", true);
    auto *guide = line(ai, "AI 使用指南");
    auto *kit = action(guide, "导出 AI Kit");
    connect(kit, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getSaveFileName(this, "导出 AI Kit", "Vector_Link_AI_Kit.zip", "ZIP (*.zip)");
        if (!path.isEmpty() && !McpServer::exportKit(path))
            StyledMessageDialog::warning(this, "导出失败", "请检查目标文件及目录写入权限。");
    });
    auto *openGuide = action(guide, "查看文档");
    openGuide->setAccessibleName("打开 AI 使用指南");
    connect(openGuide, &QPushButton::clicked, this, [this] { showAiGuide(this); });

    m_settingsPermission = createPermissionSelector("settingsPermission");
    line(ai, "操作权限")->addWidget(m_settingsPermission);
    auto *hint = new QLabel;
    hint->setWordWrap(true);
    hint->setContentsMargins(0, 0, 0, 10);
    ai->addWidget(hint);
    auto updateHint = [hint](int level) {
        hint->setStyleSheet(level == AiPolicy::Run ? "color:#be510d;" : "color:#737373;");
        hint->setText(QStringList { "可读取状态、参数和已有数据。实时采集需要 L1。",
            "允许操作界面、采集波形和提交建议。采纳建议后才写入设备。",
            "可直接写入参数、启动电机和扫频，无逐次确认。重启后仍保留，降级不会停机。" }.value(level));
    };
    updateHint(m_settingsPermission->currentIndex());
    connect(m_settingsPermission, qOverload<int>(&QComboBox::currentIndexChanged), this, updateHint);

    auto *versionSection = new QWidget(body);
    auto *versionSectionLayout = new QVBoxLayout(versionSection);
    versionSectionLayout->setContentsMargins(0, 0, 0, 0);
    versionSectionLayout->setSpacing(6);

    auto *versionHeading = new QLabel(QStringLiteral("关于"), versionSection);
    versionHeading->setObjectName("settingsGroupTitle");
    versionSectionLayout->addWidget(versionHeading);

    auto *versionCard = new QFrame(versionSection);
    m_versionCard = versionCard;
    versionCard->setObjectName("versionUpdateCard");
    auto *cardLayout = new QVBoxLayout(versionCard);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);

    // Tier 1: App Icon + Title/Version + Primary Action CTA Button
    auto *topWidget = new QWidget(versionCard);
    auto *topLayout = new QHBoxLayout(topWidget);
    topLayout->setContentsMargins(18, 12, 18, 12);
    topLayout->setSpacing(14);

    auto *logoLabel = new QLabel(topWidget);
    logoLabel->setFixedSize(40, 40);
    logoLabel->setAlignment(Qt::AlignCenter);
    logoLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    logoLabel->setCursor(Qt::ArrowCursor);
    logoLabel->setStyleSheet(QStringLiteral("background: transparent; border: none; padding: 0;"));
    logoLabel->setPixmap(UiIconUtils::pixmap(QStringLiteral(":/motor_logo.png"),
                                             QSize(40, 40),
                                             QSize(36, 36)));
    topLayout->addWidget(logoLabel, 0, Qt::AlignVCenter);

    auto *titleStack = new QVBoxLayout;
    titleStack->setContentsMargins(0, 0, 0, 0);
    titleStack->setSpacing(3);
    auto *appTitleLabel = new QLabel(QStringLiteral("Vector Link"), topWidget);
    appTitleLabel->setObjectName("versionAppTitle");
    const QString localVer = m_appUpdater
                                 ? m_appUpdater->currentVersion()
                                 : AppUpdater::formatDisplayVersion(QApplication::applicationVersion());
    auto *currentVerLabel = new QLabel(
        QStringLiteral("\u7248\u672c v%1").arg(localVer), topWidget);
    currentVerLabel->setObjectName("versionCurrentSubtitle");
    titleStack->addWidget(appTitleLabel);
    titleStack->addWidget(currentVerLabel);
    topLayout->addLayout(titleStack);
    topLayout->addStretch(1);

    m_versionPrimaryButton = new QPushButton(topWidget);
    m_versionPrimaryButton->setObjectName("versionPrimaryActionBtn");
    m_versionPrimaryButton->setCursor(Qt::PointingHandCursor);
    m_versionPrimaryButton->setFocusPolicy(Qt::NoFocus);
    m_versionPrimaryButton->setIconSize(QSize(16, 16));
    connect(m_versionPrimaryButton, &QPushButton::clicked, this, &MainWindow::handlePrimaryVersionAction);
    topLayout->addWidget(m_versionPrimaryButton, 0, Qt::AlignVCenter);

    cardLayout->addWidget(topWidget);

    // Tier 2: Dynamic Status / New Version Banner / Download Progress
    m_versionMiddleSection = new QWidget(versionCard);
    auto *middleOuterLayout = new QVBoxLayout(m_versionMiddleSection);
    middleOuterLayout->setContentsMargins(0, 0, 0, 0);
    middleOuterLayout->setSpacing(0);

    auto *midDivider = new QFrame(m_versionMiddleSection);
    midDivider->setObjectName("versionCardDivider");
    midDivider->setFrameShape(QFrame::NoFrame);
    middleOuterLayout->addWidget(midDivider);

    auto *middleBody = new QWidget(m_versionMiddleSection);
    auto *middleBodyLayout = new QVBoxLayout(middleBody);
    middleBodyLayout->setContentsMargins(20, 12, 20, 12);
    middleBodyLayout->setSpacing(8);

    m_versionStatusLabel = new QLabel(middleBody);
    m_versionStatusLabel->setObjectName("versionStatusLabel");
    m_versionStatusLabel->setWordWrap(true);
    middleBodyLayout->addWidget(m_versionStatusLabel);

    m_versionDownloadProgress = new QProgressBar(middleBody);
    m_versionDownloadProgress->setObjectName("versionDownloadProgress");
    m_versionDownloadProgress->setRange(0, 100);
    m_versionDownloadProgress->setValue(0);
    m_versionDownloadProgress->setTextVisible(false);
    m_versionDownloadProgress->hide();
    middleBodyLayout->addWidget(m_versionDownloadProgress);

    middleOuterLayout->addWidget(middleBody);
    cardLayout->addWidget(m_versionMiddleSection);

    // Tier 3: Bottom Quick-Link Pill Buttons (GitHub & Recent Updates)
    auto *bottomDivider = new QFrame(versionCard);
    bottomDivider->setObjectName("versionCardDivider");
    bottomDivider->setFrameShape(QFrame::NoFrame);
    cardLayout->addWidget(bottomDivider);

    auto *bottomWidget = new QWidget(versionCard);
    auto *bottomLayout = new QHBoxLayout(bottomWidget);
    bottomLayout->setContentsMargins(12, 7, 12, 7);
    bottomLayout->setSpacing(10);

    auto makePillBtn = [bottomWidget](VersionCardGlyph glyph, const QString &text) {
        auto *btn = new QPushButton(QIcon(new VersionCardIconEngine(glyph, false)),
                                    QStringLiteral(" ") + text,
                                    bottomWidget);
        btn->setObjectName("versionLinkPillBtn");
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setIconSize(QSize(14, 14));
        return btn;
    };

    auto *githubBtn = makePillBtn(VersionCardGlyph::GitHubMark, QStringLiteral("GitHub"));
    githubBtn->setToolTip(QStringLiteral("打开 GitHub"));
    connect(githubBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(AppUpdater::repositoryUrl()));
    });

    auto *recentUpdatesBtn = makePillBtn(
        VersionCardGlyph::Sparkles, QStringLiteral("\u8fd1\u671f\u66f4\u65b0"));
    recentUpdatesBtn->setToolTip(QStringLiteral("\u66f4\u65b0\u8bf4\u660e"));
    connect(recentUpdatesBtn, &QPushButton::clicked, this, [this]() {
        const QString curVer = m_appUpdater
                                   ? m_appUpdater->currentVersion()
                                   : AppUpdater::formatDisplayVersion(QApplication::applicationVersion());
        const UpdateReleaseInfo rel = m_appUpdater ? m_appUpdater->releaseInfo() : UpdateReleaseInfo{};
        ReleaseNotesDialog::show(this, curVer, rel);
    });

    auto *guideBtn = makePillBtn(
        VersionCardGlyph::GuideCompass, QStringLiteral("\u65b0\u624b\u5f15\u5bfc"));
    guideBtn->setObjectName("versionLinkPillBtn");
    guideBtn->setToolTip(QStringLiteral("\u65b0\u624b\u5f15\u5bfc"));
    connect(guideBtn, &QPushButton::clicked, this, [this]() {
        startOnboardingTour(true);
    });

    bottomLayout->addWidget(githubBtn, 0, Qt::AlignVCenter);
    bottomLayout->addWidget(recentUpdatesBtn, 0, Qt::AlignVCenter);
    bottomLayout->addWidget(guideBtn, 0, Qt::AlignVCenter);
    bottomLayout->addStretch(1);
    cardLayout->addWidget(bottomWidget);

    // Only the row backgrounds must be transparent. Styling their children
    // would also erase the CTA and the progress indicator backgrounds.
    for (auto *part : {topWidget, m_versionMiddleSection, middleBody, bottomWidget}) {
        part->setObjectName("versionCardRow");
        part->setStyleSheet("QWidget#versionCardRow { background: transparent; }");
    }
    versionSectionLayout->addWidget(versionCard);
    layout->addWidget(versionSection);

    layout->addStretch(1);
    scroll->setWidget(body);
    root->addWidget(scroll);

    refreshVersionUpdateUi();
    return panel;
}

void MainWindow::handlePrimaryVersionAction()
{
    if (!m_appUpdater) {
        return;
    }
    switch (m_appUpdater->state()) {
    case AppUpdater::State::Idle:
    case AppUpdater::State::UpToDate:
    case AppUpdater::State::Error:
        if (m_appUpdater->releaseInfo().isValid() &&
            AppUpdater::isNewerVersion(m_appUpdater->releaseInfo().version,
                                       m_appUpdater->currentVersion())) {
            m_appUpdater->startDownload();
        } else {
            m_appUpdater->checkForUpdates(false);
        }
        break;
    case AppUpdater::State::Checking:
        break;
    case AppUpdater::State::UpdateAvailable:
        m_appUpdater->startDownload();
        break;
    case AppUpdater::State::Downloading:
        m_appUpdater->cancelDownload();
        break;
    case AppUpdater::State::ReadyToInstall:
        applyDownloadedAppUpdate();
        break;
    }
}

void MainWindow::applyDownloadedAppUpdate()
{
    if (!m_appUpdater) {
        return;
    }
    if (m_firmwareUploadActive) {
        StyledMessageDialog::warning(
            this,
            QStringLiteral("\u56fa\u4ef6\u4e0a\u4f20\u8fdb\u884c\u4e2d"),
            QStringLiteral("\u6b63\u5728\u5411\u4e0b\u4f4d\u673a\u4e0a\u4f20\u56fa\u4ef6\uff0c\u8bf7\u7b49\u5f85\u56fa\u4ef6\u4e0a\u4f20\u5b8c\u6210\u540e\u518d\u91cd\u542f\u66f4\u65b0\u3002"));
        return;
    }
    if (m_sweepRunning || m_device.mode() != 0) {
        StyledMessageDialog::warning(
            this,
            QStringLiteral("\u8bbe\u5907\u6b63\u5728\u8fd0\u884c"),
            QStringLiteral("\u68c0\u6d4b\u5230\u7535\u673a\u6b63\u5904\u4e8e\u8fd0\u884c\u3001\u6821\u51c6\u6216\u626b\u9891\u72b6\u6001\uff0c\u8bf7\u5148\u505c\u6b62\u7535\u673a\u540e\u518d\u91cd\u542f\u66f4\u65b0\u3002"));
        return;
    }

    saveAppSettings();

    QString error;
    const AppUpdater::InstallResult result = m_appUpdater->launchUpdateInstaller(&error);
    if (result == AppUpdater::InstallResult::DevBuildProtected) {
        const QString pkg = QDir::toNativeSeparators(m_appUpdater->downloadedFilePath());
        QProcess::startDetached(QStringLiteral("explorer.exe"),
                                {QStringLiteral("/select,%1").arg(pkg)});
        StyledMessageDialog::information(
            this,
            QStringLiteral("\u66f4\u65b0\u5305\u5df2\u6821\u9a8c\u5c31\u7eea"),
            QStringLiteral("\u68c0\u6d4b\u5230\u5f53\u524d\u8fd0\u884c\u5728 CMake \u5f00\u53d1\u6784\u5efa\u76ee\u5f55\uff0c"
                           "\u5df2\u4fdd\u62a4\u8c03\u8bd5\u7a0b\u5e8f\u5e76\u5728\u8d44\u6e90\u7ba1\u7406\u5668\u4e2d\u5b9a\u4f4d\u5b89\u88c5\u5305\u3002"));
        return;
    }
    if (result == AppUpdater::InstallResult::Failed) {
        StyledMessageDialog::warning(
            this,
            QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u66f4\u65b0"),
            error.isEmpty()
                ? QStringLiteral("\u542f\u52a8\u66f4\u65b0\u7a0b\u5e8f\u5931\u8d25\uff0c\u8bf7\u7a0d\u540e\u91cd\u8bd5\u3002")
                : error);
        return;
    }

    closeSerialPort(true, true);
    qApp->quit();
}

void MainWindow::refreshVersionUpdateUi()
{
    if (!m_versionPrimaryButton || !m_versionMiddleSection || !m_versionStatusLabel || !m_versionDownloadProgress) {
        return;
    }

    const AppUpdater::State state = m_appUpdater ? m_appUpdater->state() : AppUpdater::State::Idle;
    const UpdateReleaseInfo rel = m_appUpdater ? m_appUpdater->releaseInfo() : UpdateReleaseInfo{};
    const QString curVer = m_appUpdater
                               ? m_appUpdater->currentVersion()
                               : AppUpdater::formatDisplayVersion(QApplication::applicationVersion());

    QString ctaStyle = QStringLiteral("outline");
    QString statusTone = QStringLiteral("normal");
    bool showMiddle = false;
    bool showProgress = false;
    bool buttonEnabled = true;

    switch (state) {
    case AppUpdater::State::Idle:
        m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::RefreshCw, false)));
        m_versionPrimaryButton->setText(QStringLiteral(" \u68c0\u67e5\u66f4\u65b0"));
        showMiddle = false;
        break;

    case AppUpdater::State::Checking:
        m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::RefreshCw, false)));
        m_versionPrimaryButton->setText(QStringLiteral(" \u6b63\u5728\u68c0\u67e5\u2026"));
        buttonEnabled = false;
        if (!m_appUpdater->lastCheckWasSilent()) {
            showMiddle = true;
            statusTone = QStringLiteral("muted");
            m_versionStatusLabel->setTextFormat(Qt::PlainText);
            m_versionStatusLabel->setText(
                QStringLiteral("\u6b63\u5728\u8fde\u63a5\u66f4\u65b0\u6e90\u68c0\u67e5\u6700\u65b0\u7248\u672c\u2026"));
        }
        break;

    case AppUpdater::State::UpToDate:
        m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::RefreshCw, false)));
        m_versionPrimaryButton->setText(QStringLiteral(" \u68c0\u67e5\u66f4\u65b0"));
        showMiddle = true;
        statusTone = QStringLiteral("success");
        m_versionStatusLabel->setTextFormat(Qt::PlainText);
        m_versionStatusLabel->setText(
            QStringLiteral("\u5f53\u524d\u5df2\u662f\u6700\u65b0\u7248\u672c (v%1)").arg(curVer));
        updateSettingsNavBadge(false);
        break;

    case AppUpdater::State::UpdateAvailable:
        ctaStyle = QStringLiteral("orange");
        m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::DownloadTray, true)));
        m_versionPrimaryButton->setText(
            QStringLiteral(" \u66f4\u65b0\u5230 v%1").arg(rel.version));
        showMiddle = true;
        m_versionStatusLabel->setTextFormat(Qt::RichText);
        m_versionStatusLabel->setText(
            QStringLiteral("\u68c0\u6d4b\u5230\u65b0\u7248\u672c: &nbsp;<span style=\"font-weight:700; color:#111827;\">%1</span>")
                .arg(rel.version.toHtmlEscaped()));
        break;

    case AppUpdater::State::Downloading: {
        m_versionPrimaryButton->setIcon(QIcon());
        m_versionPrimaryButton->setText(QStringLiteral("\u53d6\u6d88\u4e0b\u8f7d"));
        showMiddle = true;
        showProgress = true;
        const int pct = m_appUpdater->downloadPercent();
        const qint64 rx = m_appUpdater->bytesReceived();
        const qint64 total = m_appUpdater->bytesTotal();
        m_versionDownloadProgress->setValue(pct);
        m_versionStatusLabel->setTextFormat(Qt::PlainText);
        if (total > 0) {
            m_versionStatusLabel->setText(
                QStringLiteral("\u6b63\u5728\u4e0b\u8f7d v%1\uff1a%2 / %3 (%4%)")
                    .arg(rel.version, formatByteSize(rx), formatByteSize(total))
                    .arg(pct));
        } else {
            m_versionStatusLabel->setText(
                QStringLiteral("\u6b63\u5728\u4e0b\u8f7d v%1\uff1a\u5df2\u63a5\u6536 %2")
                    .arg(rel.version, formatByteSize(rx)));
        }
        break;
    }

    case AppUpdater::State::ReadyToInstall:
        ctaStyle = QStringLiteral("orange");
        m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::RefreshCw, true)));
        m_versionPrimaryButton->setText(
            QStringLiteral(" \u7acb\u5373\u91cd\u542f\u66f4\u65b0"));
        showMiddle = true;
        statusTone = QStringLiteral("success");
        m_versionStatusLabel->setTextFormat(Qt::PlainText);
        m_versionStatusLabel->setText(
            QStringLiteral("v%1 \u4e0b\u8f7d\u5b8c\u6210\u4e14 SHA-256 \u6821\u9a8c\u901a\u8fc7\uff0c\u70b9\u51fb\u53f3\u4e0a\u89d2\u6309\u94ae\u91cd\u542f\u5b8c\u6210\u5347\u7ea7\u3002")
                .arg(rel.version));
        break;

    case AppUpdater::State::Error: {
        const bool hasCachedNewRel =
            rel.isValid() && AppUpdater::isNewerVersion(rel.version, curVer);
        if (hasCachedNewRel) {
            ctaStyle = QStringLiteral("orange");
            m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::DownloadTray, true)));
            m_versionPrimaryButton->setText(
                QStringLiteral(" \u91cd\u8bd5\u66f4\u65b0 v%1").arg(rel.version));
        } else {
            m_versionPrimaryButton->setIcon(QIcon(new VersionCardIconEngine(VersionCardGlyph::RefreshCw, false)));
            m_versionPrimaryButton->setText(QStringLiteral(" \u91cd\u8bd5\u68c0\u67e5"));
        }
        showMiddle = true;
        statusTone = QStringLiteral("error");
        m_versionStatusLabel->setTextFormat(Qt::PlainText);
        m_versionStatusLabel->setText(m_appUpdater->errorMessage());
        break;
    }
    }

    m_versionPrimaryButton->setEnabled(buttonEnabled);
    if (m_versionPrimaryButton->property("cta").toString() != ctaStyle) {
        m_versionPrimaryButton->setProperty("cta", ctaStyle);
        m_versionPrimaryButton->style()->unpolish(m_versionPrimaryButton);
        m_versionPrimaryButton->style()->polish(m_versionPrimaryButton);
    }

    if (m_versionStatusLabel->property("statusTone").toString() != statusTone) {
        m_versionStatusLabel->setProperty("statusTone", statusTone);
        m_versionStatusLabel->style()->unpolish(m_versionStatusLabel);
        m_versionStatusLabel->style()->polish(m_versionStatusLabel);
    }

    m_versionDownloadProgress->setVisible(showProgress);
    m_versionMiddleSection->setVisible(showMiddle);
}
