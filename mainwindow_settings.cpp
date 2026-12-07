#include "mainwindow.h"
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
            painter->setPen(QPen(ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawArc(QRectF(2.5, 2.5, 11.0, 11.0), 35 * 16, 290 * 16);
            QPainterPath head;
            head.moveTo(10.6, 2.2);
            head.lineTo(13.6, 2.8);
            head.lineTo(12.9, 5.8);
            painter->drawPath(head);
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
        const QColor offColor("#cbd5e1");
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
} // namespace

void MainWindow::loadAppSettings()
{
    QSettings settings;
    m_rememberParameters = settings.value(RememberParametersKey, false).toBool();
    if (m_rememberParameters) {
        m_savedParameterValues = settings.value(ParameterValuesKey).toMap();
    }
    m_csvExportDirectory = settings.value(CsvDirectoryKey, defaultCsvDirectory()).toString();
    if (m_csvExportDirectory.isEmpty() || !QDir(m_csvExportDirectory).exists()) {
        m_csvExportDirectory = defaultCsvDirectory();
    }
}

void MainWindow::saveAppSettings()
{
    QSettings settings;
    settings.setValue(RememberParametersKey, m_rememberParameters);
    settings.setValue(CsvDirectoryKey, m_csvExportDirectory);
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
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto makeGroup = [body, layout](const QString &title) {
        auto *section = new QWidget(body);
        auto *sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(6);
        auto *heading = new QLabel(title, section);
        heading->setObjectName("settingsGroupTitle");
        sectionLayout->addWidget(heading);
        auto *card = new QFrame(body);
        card->setObjectName("settingsGroupBox");
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(16, 12, 16, 12);
        sectionLayout->addWidget(card);
        layout->addWidget(section);
        return qMakePair(section, cardLayout);
    };

    const auto parametersGroup = makeGroup(QStringLiteral("\u53c2\u6570"));
    auto *parameters = parametersGroup.second;
    auto *parameterRow = new QHBoxLayout;
    parameterRow->setSpacing(16);
    auto *parameterText = new QVBoxLayout;
    parameterText->setSpacing(5);
    auto *parameterLabel = new QLabel(QStringLiteral("\u8bb0\u4f4f\u4e0a\u6b21\u8bbe\u7f6e\u7684\u53c2\u6570"), body);
    parameterLabel->setObjectName("settingsItemLabel");
    parameterText->addWidget(parameterLabel);
    parameterRow->addLayout(parameterText, 1);
    auto *rememberToggle = new SettingsToggle(m_rememberParameters, body);
    rememberToggle->setObjectName("rememberParametersToggle");
    rememberToggle->setAccessibleName(parameterLabel->text());
    rememberToggle->setToolTip(parameterLabel->text());
    rememberToggle->setChecked(m_rememberParameters);
    connect(rememberToggle, &QAbstractButton::toggled, this, [this](bool enabled) {
        m_rememberParameters = enabled;
        saveAppSettings();
    });
    parameterRow->addWidget(rememberToggle, 0, Qt::AlignVCenter);
    parameters->addLayout(parameterRow);

    const auto dataGroup = makeGroup(QStringLiteral("\u6570\u636e"));
    auto *data = dataGroup.second;
    auto *directoryLabel = new QLabel(QStringLiteral("CSV \u5bfc\u51fa\u6587\u4ef6\u9ed8\u8ba4\u4f4d\u7f6e"), body);
    directoryLabel->setObjectName("settingsItemLabel");
    data->addWidget(directoryLabel);
    auto *directoryRow = new QHBoxLayout;
    directoryRow->setSpacing(8);
    auto *directoryInput = new QLineEdit(QDir::toNativeSeparators(m_csvExportDirectory), body);
    directoryInput->setObjectName("settingsDirectoryInput");
    directoryInput->setReadOnly(true);
    directoryInput->setMinimumWidth(100);
    directoryInput->setMinimumHeight(30);
    directoryInput->setAccessibleName(directoryLabel->text());
    directoryInput->setToolTip(directoryInput->text());
    directoryRow->addWidget(directoryInput, 1);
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
    data->addLayout(directoryRow);

    // Three-tier Version & Online Update Card (modeled after CC Switch reference card)
    auto *versionSection = new QWidget(body);
    auto *versionSectionLayout = new QVBoxLayout(versionSection);
    versionSectionLayout->setContentsMargins(0, 0, 0, 0);
    versionSectionLayout->setSpacing(6);

    auto *versionHeading = new QLabel(QStringLiteral("\u7248\u672c"), versionSection);
    versionHeading->setObjectName("settingsGroupTitle");
    versionSectionLayout->addWidget(versionHeading);

    auto *versionCard = new QFrame(versionSection);
    versionCard->setObjectName("versionUpdateCard");
    auto *cardLayout = new QVBoxLayout(versionCard);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);

    // Tier 1: App Icon + Title/Version + Primary Action CTA Button
    auto *topWidget = new QWidget(versionCard);
    auto *topLayout = new QHBoxLayout(topWidget);
    topLayout->setContentsMargins(20, 16, 20, 16);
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
    m_versionPrimaryButton->setIconSize(QSize(15, 15));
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
    bottomLayout->setContentsMargins(20, 12, 20, 14);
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
    githubBtn->setToolTip(AppUpdater::repositoryUrl());
    connect(githubBtn, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(AppUpdater::repositoryUrl()));
    });

    auto *recentUpdatesBtn = makePillBtn(
        VersionCardGlyph::Sparkles, QStringLiteral("\u8fd1\u671f\u66f4\u65b0"));
    recentUpdatesBtn->setToolTip(QStringLiteral("\u67e5\u770b\u7248\u672c\u66f4\u65b0\u8bf4\u660e"));
    connect(recentUpdatesBtn, &QPushButton::clicked, this, [this]() {
        const QString curVer = m_appUpdater
                                   ? m_appUpdater->currentVersion()
                                   : AppUpdater::formatDisplayVersion(QApplication::applicationVersion());
        const UpdateReleaseInfo rel = m_appUpdater ? m_appUpdater->releaseInfo() : UpdateReleaseInfo{};
        ReleaseNotesDialog::show(this, curVer, rel);
    });

    bottomLayout->addWidget(githubBtn, 0, Qt::AlignVCenter);
    bottomLayout->addWidget(recentUpdatesBtn, 0, Qt::AlignVCenter);
    bottomLayout->addStretch(1);
    cardLayout->addWidget(bottomWidget);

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
    if (m_sweepRunning || m_deviceModeRaw != 0) {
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
