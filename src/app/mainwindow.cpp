#include "mainwindow.h"
#include "appupdater.h"
#include "firmwareupdater.h"
#include "onboardingoverlay.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"

#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QCloseEvent>
#include <QChildEvent>
#include <QDir>
#include <QFrame>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QSerialPort>
#include <QShowEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace {
constexpr int DefaultWindowWidth = 960;
constexpr int DefaultWindowHeight = 720;
constexpr int OnboardingTourVersion = 1;

QIcon makeFittedStatusIcon(const QString &resourcePath, int targetContentHeight, const QSize &canvasSize)
{
    return UiIconUtils::icon(resourcePath,
                             canvasSize,
                             QSize(canvasSize.width(), targetContentHeight));
}

QPixmap makeTintedStatusPixmap(const QString &resourcePath,
                               int targetContentHeight,
                               const QSize &canvasSize,
                               const QColor &color,
                               qreal opacity = 1.0)
{
    return UiIconUtils::pixmap(resourcePath,
                               canvasSize,
                               QSize(canvasSize.width(), targetContentHeight),
                               UiIconUtils::BoundsMode::Alpha,
                               color,
                               opacity);
}

enum class ParamAction { Restore, DownloadAll, UploadAll };

// Draw at the paint device's native DPR, including fractional Windows scaling.
// These small symbols must not pass through a resized 16/32/48 px bitmap.
class ParamActionIconEngine final : public QIconEngine
{
public:
    explicit ParamActionIconEngine(ParamAction action) : m_action(action) {}

    QIconEngine *clone() const override { return new ParamActionIconEngine(m_action); }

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
        painter->translate(rect.x() + (rect.width() - side) * 0.5,
                           rect.y() + (rect.height() - side) * 0.5);
        painter->scale(side / 16.0, side / 16.0);
        const QColor ink = mode == QIcon::Disabled
                               ? QColor(QStringLiteral("#94a3b8"))
                               : (mode == QIcon::Active ? QColor(QStringLiteral("#111827"))
                                                        : QColor(QStringLiteral("#374151")));
        painter->setPen(QPen(ink, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);

        switch (m_action) {
        case ParamAction::Restore: {
            // Counterclockwise reset arc (universal restore-defaults glyph).
            painter->drawArc(QRectF(2.8, 2.8, 10.4, 10.4), 147 * 16, -295 * 16);
            QPainterPath head;
            head.moveTo(3.64, 2.45);
            head.lineTo(3.64, 5.17);
            head.lineTo(6.36, 5.17);
            painter->drawPath(head);
            break;
        }
        case ParamAction::DownloadAll: {
            // Symmetric 2D batch-parameter list + downward arrow (write & save all).
            QPainterPath path;
            path.moveTo(2.0, 4.2);
            path.lineTo(7.4, 4.2);
            path.moveTo(2.0, 8.0);
            path.lineTo(7.4, 8.0);
            path.moveTo(2.0, 11.8);
            path.lineTo(7.4, 11.8);
            path.moveTo(11.6, 3.0);
            path.lineTo(11.6, 12.8);
            path.moveTo(9.2, 10.3);
            path.lineTo(11.6, 12.8);
            path.lineTo(14.0, 10.3);
            painter->drawPath(path);
            break;
        }
        case ParamAction::UploadAll: {
            // Symmetric 2D batch-parameter list + upward arrow (read all from device).
            QPainterPath path;
            path.moveTo(2.0, 4.2);
            path.lineTo(7.4, 4.2);
            path.moveTo(2.0, 8.0);
            path.lineTo(7.4, 8.0);
            path.moveTo(2.0, 11.8);
            path.lineTo(7.4, 11.8);
            path.moveTo(11.6, 13.0);
            path.lineTo(11.6, 3.2);
            path.moveTo(9.2, 5.7);
            path.lineTo(11.6, 3.2);
            path.lineTo(14.0, 5.7);
            painter->drawPath(path);
            break;
        }
        }
        painter->restore();
    }

private:
    ParamAction m_action;
};

class ParamActionButton final : public QAbstractButton
{
public:
    using QAbstractButton::QAbstractButton;

protected:
    void enterEvent(QEnterEvent *event) override
    {
        QAbstractButton::enterEvent(event);
        update();
    }

    void leaveEvent(QEvent *event) override
    {
        QAbstractButton::leaveEvent(event);
        update();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        // Parent background remains visible in normal, hover, pressed and disabled states.
        const QSize drawSize = iconSize();
        const QRect iconRect((width() - drawSize.width()) / 2,
                             (height() - drawSize.height()) / 2,
                             drawSize.width(),
                             drawSize.height());
        const QIcon::Mode mode = !isEnabled()
                                     ? QIcon::Disabled
                                     : (underMouse() || isDown() ? QIcon::Active : QIcon::Normal);
        icon().paint(&painter, iconRect, Qt::AlignCenter, mode);
    }
};

}

QWidget *MainWindow::createParameterActionPanel()
{
    auto *panel = new QWidget;
    panel->setObjectName("parameterActionPanel");
    panel->setFixedSize(84, 24);

    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    auto makeActionButton = [](const QIcon &icon, const QString &tooltip) {
        auto *button = new ParamActionButton;
        button->setObjectName("topParamActionButton");
        button->setProperty("topParamActionButton", true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(24, 24);
        button->setIcon(icon);
        button->setIconSize(QSize(18, 18));
        button->setToolTip(tooltip);
        return button;
    };

    m_paramDefaultButton = makeActionButton(QIcon(new ParamActionIconEngine(ParamAction::Restore)),
                                            QStringLiteral("\u6062\u590d\u9ed8\u8ba4\u53c2\u6570"));
    m_paramDownloadAllButton = makeActionButton(QIcon(new ParamActionIconEngine(ParamAction::DownloadAll)),
                                                QStringLiteral("\u4fdd\u5b58\u5168\u90e8\u53c2\u6570"));
    m_paramUploadAllButton = makeActionButton(QIcon(new ParamActionIconEngine(ParamAction::UploadAll)),
                                              QStringLiteral("\u8bfb\u53d6\u5168\u90e8\u53c2\u6570"));

    connect(m_paramDefaultButton, &QAbstractButton::clicked, this, &MainWindow::restoreDefaultParameters);
    connect(m_paramDownloadAllButton, &QAbstractButton::clicked, this, &MainWindow::downloadAllParameters);
    connect(m_paramUploadAllButton, &QAbstractButton::clicked, this, &MainWindow::uploadAllParameters);

    layout->addWidget(m_paramDefaultButton);
    layout->addWidget(m_paramDownloadAllButton);
    layout->addWidget(m_paramUploadAllButton);
    return panel;
}

MainWindow::MainWindow(QWidget *parent)
    : MainWindow(parent,nullptr)
{
}

MainWindow::MainWindow(QWidget *parent,QIODevice *transport)
    : QMainWindow(parent)
    , m_serial(new QSerialPort(this))
    , m_device(transport ? *transport : static_cast<QIODevice &>(*m_serial))
    , m_portScanTimer(new QTimer(this))
    , m_appUpdater(new AppUpdater(this))
{
    qApp->installEventFilter(this);
    setWindowTitle("Vector Link");
    setWindowIcon(QIcon(":/app_white.png"));
    resize(DefaultWindowWidth, DefaultWindowHeight);
    // Keep maximized Debug/Analysis pages within a 720p/768p work area,
    // including Windows scaling. Their parameter lists already scroll.
    setMinimumSize(760, 440);

    loadAppSettings();
    styleApp();

    auto *central = new QWidget(this);
    central->installEventFilter(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *topReserve = new QFrame(central);
    m_topReserve = topReserve;
    topReserve->setObjectName("topReserve");
    topReserve->setFixedHeight(38);
    topReserve->installEventFilter(this);
    auto *topReserveLayout = new QHBoxLayout(topReserve);
    topReserveLayout->setContentsMargins(0, 0, 124, 0);
    topReserveLayout->setSpacing(0);
    auto *portHint = new QLabel(QStringLiteral("\u9009\u62e9\u7aef\u53e3"));
    m_portHintLabel = portHint;
    portHint->setObjectName("portHint");
    portHint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    portHint->setFixedWidth(68);
    topReserveLayout->addWidget(portHint, 0, Qt::AlignVCenter);
    m_serialPanel = createSerialPanel();
    topReserveLayout->addWidget(m_serialPanel, 0, Qt::AlignLeft | Qt::AlignVCenter);
    topReserveLayout->addStretch(1);
    m_topStatusPanel = createTopStatusPanel();
    topReserveLayout->addWidget(m_topStatusPanel, 0, Qt::AlignCenter);
    m_topStatusBreathTimer = new QTimer(this);
    m_topStatusBreathTimer->setInterval(120);
    connect(m_topStatusBreathTimer, &QTimer::timeout, this, [this]() {
        m_topStatusBreathPhase = (m_topStatusBreathPhase + 1) % 24;
        refreshTopStatusUi();
    });
    topReserveLayout->addStretch(1);
    m_paramActionPanel = createParameterActionPanel();
    m_paramActionPanel->setParent(central);
    m_paramActionPanel->raise();
    root->addWidget(topReserve);

    auto *content = new QWidget(central);
    auto *contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    contentLayout->addWidget(createRail());

    auto *workArea = new QWidget(content);
    m_workArea = workArea;
    workArea->installEventFilter(this);
    auto *workLayout = new QHBoxLayout(workArea);
    workLayout->setContentsMargins(12, 12, 12, 12);
    workLayout->setSpacing(12);
    m_leftPanel = new QWidget(workArea);
    m_leftPanel->setObjectName("leftPanelPlaceholder");
    m_plotPanel = new QWidget(workArea);
    m_plotPanel->setObjectName("plotPanelPlaceholder");
    m_firmwarePanel = createFirmwarePanel();
    m_settingsPanel = createSettingsPanel();
    m_parameterPanel = new QWidget(workArea);
    m_parameterPanel->setObjectName("parameterPanelPlaceholder");
    m_analysisPanel = new QWidget(workArea);
    m_analysisPanel->setObjectName("analysisPanelPlaceholder");
    workLayout->addWidget(m_leftPanel, 1);
    workLayout->addWidget(m_plotPanel, 2);
    workLayout->addWidget(m_firmwarePanel, 1);
    workLayout->addWidget(m_parameterPanel, 1);
    workLayout->addWidget(m_analysisPanel, 1);
    workLayout->addWidget(m_settingsPanel, 1);
    m_firmwarePanel->hide();
    m_parameterPanel->hide();
    m_analysisPanel->hide();
    m_settingsPanel->hide();
    m_workScroll = new QScrollArea(content);
    m_workScroll->setFrameShape(QFrame::NoFrame);
    m_workScroll->setWidgetResizable(true);
    m_workScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_workScroll->setWidget(workArea);
    contentLayout->addWidget(m_workScroll,1);
    m_aiDock = new QWidget(content);
    m_aiDock->hide();
    contentLayout->addWidget(m_aiDock);
    setAiEnabled(m_aiEnabled);
    root->addWidget(content, 1);

    setCentralWidget(central);

    if (auto *screen = this->screen()) {
        const QRect area = screen->availableGeometry();
        move(area.center() - rect().center());
    }

    const QString connectIconPath = QStringLiteral(":/connect_v2.png");
    const QSize connectCanvasSize(22, 22);
    const QSize connectContentSize(15, 15);
    m_connectIconOff.addPixmap(UiIconUtils::pixmap(connectIconPath,
                                                   connectCanvasSize,
                                                   connectContentSize,
                                                   UiIconUtils::BoundsMode::Alpha,
                                                   QColor(Qt::black)),
                               QIcon::Normal,
                               QIcon::Off);
    m_connectIconOff.addPixmap(UiIconUtils::pixmap(connectIconPath,
                                                   connectCanvasSize,
                                                   connectContentSize,
                                                   UiIconUtils::BoundsMode::Alpha,
                                                   QColor(QStringLiteral("#9CA3AF"))),
                               QIcon::Disabled,
                               QIcon::Off);
    m_connectIconOn = UiIconUtils::icon(connectIconPath,
                                        connectCanvasSize,
                                        connectContentSize,
                                        UiIconUtils::BoundsMode::Alpha,
                                         QColor(QStringLiteral("#00C853")));

    connect(m_serial, &QSerialPort::errorOccurred, this, &MainWindow::handleSerialError);
    connect(&m_device, &DeviceSession::statusUpdated, this, &MainWindow::onDeviceStatus);
    connect(&m_device, &DeviceSession::sweepConfigured, this, &MainWindow::onSweepConfigured);
    connect(&m_device, &DeviceSession::sweepPointReceived, this, &MainWindow::onSweepPointReceived);
    connect(&m_device, &DeviceSession::sweepFinished, this, &MainWindow::onSweepFinished);
    auto &wave = m_device.waveform();
    connect(&wave, &WaveformStream::encoderMaskReceived, this, &MainWindow::updateChannelAvailability);
    connect(&wave, &WaveformStream::channelsChanged, this, &MainWindow::rebuildWaveChannelRoutes);
    connect(&wave, &WaveformStream::configurationReceived, this, &MainWindow::onWaveConfiguration);
    connect(&wave, &WaveformStream::batchReady, this, &MainWindow::renderWaveSamples);
    connect(&wave, &WaveformStream::batchReady, this, [this](const QVector<WaveformStream::Sample> &batch) {
        if (batch.isEmpty()) return;
        if (m_sampleSession != m_device.generation()) {
            m_sessionStart=batch.first().timeSeconds;
            m_sampleSession=m_device.generation();
        }
        m_sampleAge.restart();
    });
    m_firmwareUpdater = new FirmwareUpdater(m_serial, this);
    connect(m_firmwareUpdater, &FirmwareUpdater::progressChanged, this, &MainWindow::onFirmwareProgressChanged);
    connect(m_appUpdater, &AppUpdater::stateChanged, this, [this](AppUpdater::State) {
        refreshVersionUpdateUi();
    });
    connect(m_appUpdater, &AppUpdater::downloadProgressChanged, this, [this](qint64, qint64, int) {
        refreshVersionUpdateUi();
    });
    connect(m_appUpdater, &AppUpdater::updateDetected, this, [this](const UpdateReleaseInfo &info) {
        updateSettingsNavBadge(true, info.version);
    });
    connect(m_portScanTimer, &QTimer::timeout, this, &MainWindow::refreshPorts);
    m_portScanTimer->start(1000);
    m_statusPollTimer = new QTimer(this);
    m_statusPollTimer->setInterval(500);
    connect(m_statusPollTimer, &QTimer::timeout, &m_device, &DeviceSession::readDeviceStatus);
    refreshPorts();
    updateSerialState(false);
    updateChannelAvailability();
    setMode(0);
    positionParameterActionPanel();
}

MainWindow::~MainWindow()
{
    if (m_serial->isOpen()) {
        m_serial->close();
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_firmwareUploadActive || m_serialCloseInProgress || m_device.exchangeActive()) {
        event->ignore();
        return;
    }
    closeSerialPort(true, true);
    saveAppSettings();
    QMainWindow::closeEvent(event);
}

void MainWindow::positionParameterActionPanel()
{
    if (!m_topReserve || !m_paramActionPanel) {
        return;
    }

    QWidget *host = m_paramActionPanel->parentWidget();
    if (!host) {
        return;
    }

    const QPoint reserveTopLeft = m_topReserve->mapTo(host, QPoint(0, 0));
    const int targetRight = host->width() - 12;
    const int x = qMax(0, targetRight - m_paramActionPanel->width());
    const int y = qMax(0, reserveTopLeft.y() + (m_topReserve->height() - m_paramActionPanel->height()) / 2);
    m_paramActionPanel->move(x, y);
    m_paramActionPanel->raise();
    if (m_onboardingOverlay && m_onboardingOverlay->isVisible()) {
        m_onboardingOverlay->raise();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    positionParameterActionPanel();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    positionParameterActionPanel();
    QTimer::singleShot(0, this, &MainWindow::positionParameterActionPanel);
    if (!m_demo && !m_initialUpdateCheckScheduled && m_appUpdater) {
        m_initialUpdateCheckScheduled = true;
        bool ok = false;
        int delayMs = qEnvironmentVariableIntValue("VECTOR_LINK_INITIAL_CHECK_DELAY_MS", &ok);
        if (!ok || delayMs < 0) {
            delayMs = 2500;
        }
        QTimer::singleShot(delayMs, this, [this]() {
            if (m_appUpdater && m_appUpdater->state() == AppUpdater::State::Idle) {
                m_appUpdater->checkForUpdates(true);
            }
        });
    }
    if (!m_demo && !m_initialOnboardingScheduled) {
        m_initialOnboardingScheduled = true;
        const bool disabledByEnv = qEnvironmentVariableIsSet("VECTOR_LINK_DISABLE_ONBOARDING");
        const bool offscreenPlatform =
            QGuiApplication::platformName().compare(QStringLiteral("offscreen"), Qt::CaseInsensitive) == 0;
        if (!disabledByEnv && !offscreenPlatform && m_completedOnboardingVersion < OnboardingTourVersion) {
            bool ok = false;
            int delayMs = qEnvironmentVariableIntValue("VECTOR_LINK_ONBOARDING_DELAY_MS", &ok);
            if (!ok || delayMs < 0) {
                delayMs = 350;
            }
            QTimer::singleShot(delayMs, this, [this]() {
                if (isVisible() && m_completedOnboardingVersion < OnboardingTourVersion) {
                    startOnboardingTour(false);
                }
            });
        }
    }
}

void MainWindow::startOnboardingTour(bool manualTrigger)
{
    if (m_onboardingOverlay && m_onboardingOverlay->isTourActive()) {
        return;
    }

    if (m_firmwareUploadActive || m_sweepRunning || m_device.mode() != 0) {
        if (manualTrigger) {
            StyledMessageDialog::information(
                this,
                QStringLiteral("\u6682\u65f6\u65e0\u6cd5\u5f00\u542f\u5f15\u5bfc"),
                QStringLiteral("\u68c0\u6d4b\u5230\u7535\u673a\u6b63\u5728\u8fd0\u884c\u3001\u626b\u9891\u6216\u56fa\u4ef6\u4e0a\u4f20\u4e2d\uff0c\u8bf7\u5148\u505c\u6b62\u5f53\u524d\u64cd\u4f5c\u540e\u518d\u67e5\u770b\u65b0\u624b\u5f15\u5bfc\u3002"));
        }
        return;
    }

    QWidget *overlayParent = centralWidget();
    if (!overlayParent) {
        return;
    }

    if (!m_onboardingOverlay) {
        m_onboardingOverlay = new OnboardingOverlay(overlayParent);
        connect(m_onboardingOverlay, &OnboardingOverlay::finished, this, [this](bool) {
            if (m_completedOnboardingVersion < OnboardingTourVersion) {
                m_completedOnboardingVersion = OnboardingTourVersion;
                saveAppSettings();
            }
            selectNavigationMode(m_onboardingReturnMode);
        });
    }

    m_onboardingReturnMode = m_currentModeIndex;

    auto widgetRect = [](QWidget *target, QWidget *overlay) -> QRect {
        if (!target || !overlay || !target->isVisible()) {
            return QRect();
        }
        const QPoint topLeft = overlay->mapFromGlobal(target->mapToGlobal(QPoint(0, 0)));
        return QRect(topLeft, target->size());
    };

    QVector<OnboardingOverlay::Step> steps;
    steps.reserve(9);

    // 0. Welcome
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("\u5feb\u901f\u4e0a\u624b");
        step.title = QStringLiteral("\u6b22\u8fce\u4f7f\u7528 Vector Link");
        step.description = QStringLiteral("\u53ea\u9700\u534a\u5206\u949f\uff0c\u5feb\u901f\u4e86\u89e3\u8fde\u63a5\u3001\u56fa\u4ef6\u3001\u8c03\u53c2\u3001\u8c03\u8bd5\u4e0e\u626b\u9891\u4e94\u5927\u6838\u5fc3\u533a\u57df\u3002");
        step.nextButtonText = QStringLiteral("\u5f00\u59cb\u5f15\u5bfc");
        step.placement = OnboardingOverlay::Placement::Center;
        step.onBeforeShow = [this]() { selectNavigationMode(0); };
        steps.append(step);
    }

    // 1. Serial port & connect
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("1 / 8");
        step.title = QStringLiteral("\u8fde\u63a5\u8bbe\u5907");
        step.description = QStringLiteral("USB \u63a5\u5165\u540e\u81ea\u52a8\u8bc6\u522b\u7aef\u53e3\uff0c\u70b9\u51fb\u53f3\u4fa7\u56fe\u6807\u8fde\u63a5\uff0c\u53d8\u7eff\u5373\u5c31\u7eea\u3002");
        step.placement = OnboardingOverlay::Placement::Bottom;
        step.spotlightPadding = 5;
        step.onBeforeShow = [this]() { selectNavigationMode(0); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            QRect r = widgetRect(m_serialPanel, overlay);
            const QRect hint = widgetRect(m_portHintLabel, overlay);
            if (hint.isValid()) {
                r = r.isValid() ? r.united(hint) : hint;
            }
            return r;
        };
        steps.append(step);
    }

    // 2. Top status & fault bar
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("2 / 8");
        step.title = QStringLiteral("\u6a21\u5f0f\u4e0e\u6545\u969c\u76d1\u63a7");
        step.description = QStringLiteral("\u5b9e\u65f6\u663e\u793a\u8fd0\u884c\u6a21\u5f0f\u4e0e\u6545\u969c\u7801\uff1b\u89e6\u53d1\u4fdd\u62a4\u65f6\u70b9\u51fb\u53f3\u4fa7\u56fe\u6807\u6e05\u9664\u3002");
        step.placement = OnboardingOverlay::Placement::Bottom;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() { selectNavigationMode(0); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_topStatusPanel, overlay);
        };
        steps.append(step);
    }

    // 3. Firmware update page
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("3 / 8");
        step.title = QStringLiteral("\u56fa\u4ef6\u66f4\u65b0");
        step.description = QStringLiteral("\u70b9 Download Latest \u52a0\u8f7d\u5185\u7f6e\u56fa\u4ef6\uff0c\u9009\u4e2d\u540e\u70b9\u5e95\u90e8\u4e0b\u8f7d\u56fe\u6807\u5373\u53ef\u5237\u673a\u3002");
        step.placement = OnboardingOverlay::Placement::InsideBottom;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() { selectNavigationMode(0); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_firmwarePanel, overlay);
        };
        steps.append(step);
    }

    // 4. Parameter config & top-right global actions
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("4 / 8");
        step.title = QStringLiteral("\u53c2\u6570\u914d\u7f6e\u4e0e\u4fdd\u5b58");
        step.description = QStringLiteral("\u6309\u5206\u7ec4\u8c03\u53c2\uff0c\u70b9 ? \u53ef\u67e5\u8bf4\u660e\uff1b\u6539\u5b8c\u70b9\u53f3\u4e0a\u89d2\u300c\u66f4\u65b0\u5168\u90e8\u5e76\u4fdd\u5b58\u300d\u5199\u5165 Flash\u3002");
        step.placement = OnboardingOverlay::Placement::Bottom;
        step.spotlightPadding = 5;
        step.onBeforeShow = [this]() { selectNavigationMode(1); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_paramActionPanel, overlay);
        };
        steps.append(step);
    }

    // 5. Debug control card
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("5 / 8");
        step.title = QStringLiteral("\u8fa8\u8bc6\u3001\u6821\u51c6\u4e0e\u63a7\u5236");
        step.description = QStringLiteral("\u5207\u6362\u9876\u90e8\u6807\u7b7e\u6267\u884c\u8fa8\u8bc6\u3001\u6821\u51c6\u6216\u95ed\u73af\u8fd0\u884c\uff0c\u652f\u6301\u6ed1\u5757\u5b9e\u65f6\u8c03\u53c2\u3002");
        step.placement = OnboardingOverlay::Placement::Right;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() { selectNavigationMode(2); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_leftPanel, overlay);
        };
        steps.append(step);
    }

    // 6. Real-time waveform scope
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("6 / 8");
        step.title = QStringLiteral("1 kHz \u5b9e\u65f6\u6ce2\u5f62");
        step.description = QStringLiteral("\u652f\u6301 8 \u901a\u9053\u540c\u6b65\u91c7\u96c6\u3001\u677f\u6e29\u76d1\u63a7\u3001\u7f29\u653e\u6e38\u6807\u4e0e CSV \u5bfc\u51fa\u3002");
        step.placement = OnboardingOverlay::Placement::Left;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() { selectNavigationMode(2); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_plotPanel, overlay);
        };
        steps.append(step);
    }

    // 7. Closed-loop sweep & Bode plot
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("7 / 8");
        step.title = QStringLiteral("\u95ed\u73af\u626b\u9891\u5206\u6790");
        step.description = QStringLiteral("\u652f\u6301\u7535\u6d41\u73af\u4e0e\u901f\u5ea6\u73af\u626b\u9891\uff0c\u81ea\u52a8\u7ed8\u5236\u4f2f\u5fb7\u56fe\u5e76\u7ed9\u51fa\u5e26\u5bbd\u4e0e\u76f8\u4f4d\u88d5\u5ea6\u3002");
        step.placement = OnboardingOverlay::Placement::Left;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() { selectNavigationMode(3); };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_bodePlot ? static_cast<QWidget *>(m_bodePlot) : m_analysisPanel, overlay);
        };
        steps.append(step);
    }

    // 8. Settings & replay entry
    {
        OnboardingOverlay::Step step;
        step.badge = QStringLiteral("8 / 8");
        step.title = QStringLiteral("\u8bbe\u5b9a\u4e0e\u7248\u672c\u66f4\u65b0");
        step.description = QStringLiteral("\u53ef\u914d\u7f6e\u53c2\u6570\u8bb0\u5fc6\u3001CSV \u8def\u5f84\u4e0e\u5728\u7ebf\u66f4\u65b0\uff1b\u968f\u65f6\u53ef\u70b9\u4e0b\u65b9\u300c\u65b0\u624b\u5f15\u5bfc\u300d\u91cd\u770b\u3002");
        step.placement = OnboardingOverlay::Placement::Top;
        step.spotlightPadding = 4;
        step.onBeforeShow = [this]() {
            selectNavigationMode(4);
            if (m_settingsPanel && m_versionCard) {
                if (auto *scroll = m_settingsPanel->findChild<QScrollArea *>(QStringLiteral("settingsScroll"))) {
                    scroll->ensureWidgetVisible(m_versionCard, 0, 12);
                }
            }
        };
        step.targetRect = [this, widgetRect](QWidget *overlay) {
            return widgetRect(m_versionCard ? m_versionCard : m_settingsPanel, overlay);
        };
        steps.append(step);
    }

    m_onboardingOverlay->setSteps(std::move(steps));
    m_onboardingOverlay->start(0);
}

QString MainWindow::topDisplayModeText(DebugDisplayMode mode)
{
    switch (mode) {
    case DebugDisplayMode::MotorReleased:
        return QStringLiteral("\u7535\u673a\u91ca\u653e");
    case DebugDisplayMode::CurrentMode:
        return QStringLiteral("\u7535\u6d41\u6a21\u5f0f");
    case DebugDisplayMode::SpeedMode:
        return QStringLiteral("\u901f\u5ea6\u6a21\u5f0f");
    case DebugDisplayMode::PositionMode:
        return QStringLiteral("\u4f4d\u7f6e\u6a21\u5f0f");
    case DebugDisplayMode::MotorIdentification:
        return QStringLiteral("\u53c2\u6570\u8fa8\u8bc6");
    case DebugDisplayMode::EncoderCalibration:
        return QStringLiteral("\u7f16\u7801\u5668\u6821\u51c6");
    }
    return QString();
}

QColor MainWindow::topDisplayModeColor(DebugDisplayMode mode)
{
    switch (mode) {
    case DebugDisplayMode::CurrentMode:
        return QColor(0, 180, 0);
    case DebugDisplayMode::SpeedMode:
        return QColor(0, 180, 180);
    case DebugDisplayMode::PositionMode:
        return QColor(0, 90, 230);
    case DebugDisplayMode::MotorIdentification:
    case DebugDisplayMode::EncoderCalibration:
        return QColor(220, 0, 220);
    case DebugDisplayMode::MotorReleased:
        return QColor(17, 24, 39);
    }
    return QColor(17, 24, 39);
}

QString MainWindow::topFaultText(DebugFault fault)
{
    switch (fault) {
    case DebugFault::None:
        return QStringLiteral("\u65e0\u6545\u969c");
    case DebugFault::CurrentOffsetError:
        return QStringLiteral("\u7535\u6d41\u504f\u7f6e\u9519\u8bef");
    case DebugFault::EncoderError:
        return QStringLiteral("\u7f16\u7801\u5668\u9519\u8bef");
    case DebugFault::PolePairsError:
        return QStringLiteral("\u6781\u5bf9\u6570\u9519\u8bef");
    case DebugFault::CanTimeout:
        return QStringLiteral("CAN\u8d85\u65f6");
    case DebugFault::ResistanceTooHigh:
        return QStringLiteral("\u7535\u963b\u8fc7\u5927");
    case DebugFault::InductanceTooHigh:
        return QStringLiteral("\u7535\u611f\u8fc7\u5927");
    case DebugFault::FluxTooHigh:
        return QStringLiteral("\u78c1\u94fe\u8fc7\u5927");
    case DebugFault::OverCurrent:
        return QStringLiteral("\u8fc7\u6d41");
    case DebugFault::OverVoltage:
        return QStringLiteral("\u8fc7\u538b");
    case DebugFault::UnderVoltage:
        return QStringLiteral("\u6b20\u538b");
    case DebugFault::OverSpeed:
        return QStringLiteral("\u8d85\u901f");
    case DebugFault::OverTemperature:
        return QStringLiteral("\u9ad8\u6e29");
    }
    return QString();
}

QWidget *MainWindow::createTopStatusPanel()
{
    auto *panel = new QWidget(m_topReserve);
    panel->setObjectName("topStatusPanel");
    panel->setAttribute(Qt::WA_StyledBackground, true);
    panel->setFixedHeight(30);

    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(4, 0, 4, 0);
    layout->setSpacing(4);

    auto makeCaptionIcon = [panel](const QString &iconPath, const QString &tooltip) {
        auto *label = new QLabel(panel);
        label->setObjectName("topStatusIconCaption");
        label->setAlignment(Qt::AlignCenter);
        label->setFixedSize(20, 24);
        label->setPixmap(UiIconUtils::pixmap(iconPath, QSize(18, 18), QSize(18, 16)));
        label->setToolTip(tooltip);
        return label;
    };

    auto makeValue = [panel](int width) {
        auto *label = new QLabel(panel);
        label->setObjectName("topStatusValue");
        label->setAttribute(Qt::WA_StyledBackground, true);
        label->setAlignment(Qt::AlignCenter);
        label->setFocusPolicy(Qt::NoFocus);
        label->setFixedSize(width, 24);
        return label;
    };

    m_topModeValue = makeValue(96);
    m_topFaultValue = makeValue(96);

    m_topClearFaultButton = new QPushButton(panel);
    m_topClearFaultButton->setObjectName("topClearFaultButton");
    m_topClearFaultButton->setCursor(Qt::PointingHandCursor);
    m_topClearFaultButton->setFocusPolicy(Qt::NoFocus);
    m_topClearFaultButton->setFlat(true);
    m_topClearFaultButton->setFixedSize(24, 24);
    m_topClearFaultButton->setIcon(makeFittedStatusIcon(QStringLiteral(":/top_clear.png"), 16, QSize(20, 20)));
    m_topClearFaultButton->setIconSize(QSize(20, 20));
    m_topClearFaultButton->setToolTip(QStringLiteral("\u6e05\u9664\u9519\u8bef"));
    connect(m_topClearFaultButton, &QPushButton::clicked, this, [this]() {
        if (!m_device.isOpen()) {
            return;
        }
        float confirmedMode = 0.0f;
        if (m_device.writeModeCommand(10, &confirmedMode)) {
            m_device.readDeviceStatus();
        }
    });

    m_topModeIcon = makeCaptionIcon(QStringLiteral(":/top_mode_black.png"),
                                    QStringLiteral("\u5f53\u524d\u6a21\u5f0f"));
    layout->addWidget(m_topModeIcon, 0, Qt::AlignVCenter);
    layout->addWidget(m_topModeValue, 0, Qt::AlignVCenter);
    layout->addSpacing(20);
    m_topFaultIcon = makeCaptionIcon(QStringLiteral(":/top_error.png"),
                                     QStringLiteral("\u5f53\u524d\u6545\u969c"));
    layout->addWidget(m_topFaultIcon, 0, Qt::AlignVCenter);
    layout->addWidget(m_topFaultValue, 0, Qt::AlignVCenter);
    layout->addWidget(m_topClearFaultButton, 0, Qt::AlignVCenter);

    refreshTopStatusUi();
    return panel;
}

void MainWindow::setTopDisplayMode(DebugDisplayMode mode)
{
    m_topDisplayMode = (m_topFault == DebugFault::None) ? mode : DebugDisplayMode::MotorReleased;
    refreshTopStatusUi();
}

void MainWindow::setTopFault(DebugFault fault)
{
    m_topFault = fault;
    if (m_topFault != DebugFault::None) {
        m_topDisplayMode = DebugDisplayMode::MotorReleased;
    }
    refreshTopStatusUi();
}

void MainWindow::resetCurrentSpeedSetpoints(bool sendToDevice)
{
    ++m_runtimeSetpointResetEpoch;
    if (m_resetDebugSliderState) {
        m_resetDebugSliderState();
    }
    syncParameterUiValueByKey(QStringLiteral("current ref"), 0.0);
    syncParameterUiValueByKey(QStringLiteral("speed ref"), 0.0);

    if (sendToDevice) {
        m_device.requestSetpointZero();
    }
}

void MainWindow::onDeviceStatus(int mode, int error, int previousMode, int previousError)
{
    const bool hasFault = (error != 0);
    DebugFault fault = DebugFault::None;
    if (error >= int(DebugFault::CurrentOffsetError) &&
        error <= int(DebugFault::OverTemperature)) {
        fault = static_cast<DebugFault>(error);
    }
    setTopFault(fault);

    if (!hasFault) {
        switch (mode) {
        case 1:
            setTopDisplayMode(DebugDisplayMode::CurrentMode);
            break;
        case 2:
            setTopDisplayMode(DebugDisplayMode::SpeedMode);
            break;
        case 3:
            setTopDisplayMode(DebugDisplayMode::PositionMode);
            break;
        case 4:
            setTopDisplayMode(DebugDisplayMode::MotorIdentification);
            break;
        case 5:
            setTopDisplayMode(DebugDisplayMode::EncoderCalibration);
            break;
        default:
            setTopDisplayMode(DebugDisplayMode::MotorReleased);
            break;
        }
    } else {
        setTopDisplayMode(DebugDisplayMode::MotorReleased);
    }

    if (hasFault) {
        // A fault invalidates any calibration that was in progress.
        m_lastCalibrationMode = 0;
    } else if (mode == 4 || mode == 5) {
        m_lastCalibrationMode = mode;
    }

    if (mode == 0 || hasFault) {
        m_debugRunLocked = false;
        if (m_sweepRunning) {
            // The firmware drops the excitation on its own; this only realigns
            // the page so the operator sees the sweep has ended.
            m_sweepRunning = false;
            resetSweepUi(false, QStringLiteral("扫频已中止"));
        }
        auto hasNonZeroCurrentOrSpeedRef = [this]() {
            double val = 0.0;
            if (readParameterUiValueByKey(QStringLiteral("current ref"), &val) && std::abs(val) > 1e-6) {
                return true;
            }
            if (readParameterUiValueByKey(QStringLiteral("speed ref"), &val) && std::abs(val) > 1e-6) {
                return true;
            }
            return false;
        };
        const bool leftRunningMode = (previousMode != 0 && mode == 0);
        const bool faultEntered = (previousError == 0 && error != 0);
        const bool faultJustCleared = (previousError != 0 && error == 0);
        if (leftRunningMode || faultEntered || faultJustCleared || (hasFault && hasNonZeroCurrentOrSpeedRef())) {
            resetCurrentSpeedSetpoints(true);
        }
        if (m_lastCalibrationMode != 0 && !hasFault) {
            const int completedMode = m_lastCalibrationMode;
            m_lastCalibrationMode = 0;
            syncCalibrationResultsForMode(completedMode);
        }
    } else if (mode >= 1 && mode <= 5) {
        m_debugRunLocked = true;
    }

    updateDebugRunStopState();
}

void MainWindow::updateDebugRunStopState()
{
    if (m_debugRunButton) {
        m_debugRunButton->setEnabled(!m_debugRunLocked && m_device.mode() == 0 && m_device.error() == 0);
        m_debugRunButton->setProperty("locked", m_debugRunLocked);
        m_debugRunButton->style()->unpolish(m_debugRunButton);
        m_debugRunButton->style()->polish(m_debugRunButton);
    }
    if (m_debugStopButton) {
        m_debugStopButton->setEnabled(m_device.isOpen() && m_device.mode() != 0);
    }
}

void MainWindow::refreshTopStatusUi()
{
    const DebugDisplayMode visibleMode = (m_topFault == DebugFault::None)
                                             ? m_topDisplayMode
                                             : DebugDisplayMode::MotorReleased;
    const bool breathing = (visibleMode != DebugDisplayMode::MotorReleased);
    if (m_topStatusBreathTimer) {
        if (breathing && !m_topStatusBreathTimer->isActive()) {
            m_topStatusBreathTimer->start();
        } else if (!breathing && m_topStatusBreathTimer->isActive()) {
            m_topStatusBreathTimer->stop();
            m_topStatusBreathPhase = 0;
        }
    }

    if (m_topModeValue) {
        const QString text = topDisplayModeText(visibleMode);
        if (m_topModeValue->text() != text) {
            m_topModeValue->setText(text);
        }
    }
    if (m_topFaultValue) {
        const QString text = topFaultText(m_topFault);
        if (m_topFaultValue->text() != text) {
            m_topFaultValue->setText(text);
        }
    }
    if (m_topModeIcon) {
        qreal opacity = 1.0;
        if (breathing) {
            const int mirroredPhase = m_topStatusBreathPhase <= 12
                                          ? m_topStatusBreathPhase
                                          : 24 - m_topStatusBreathPhase;
            opacity = 0.05 + qreal(mirroredPhase) / 12.0 * 0.95;
        }
        const QColor modeColor = topDisplayModeColor(visibleMode);
        const QString key = QStringLiteral("mode:%1:%2,%3,%4")
                                .arg(int(opacity * 1000.0))
                                .arg(modeColor.red())
                                .arg(modeColor.green())
                                .arg(modeColor.blue());
        if (m_topModeIcon->property("pixmapKey").toString() != key) {
            m_topModeIcon->setPixmap(makeTintedStatusPixmap(QStringLiteral(":/top_mode_black.png"),
                                                            16,
                                                            QSize(18, 18),
                                                            modeColor,
                                                            opacity));
            m_topModeIcon->setProperty("pixmapKey", key);
        }
    }
    if (m_topFaultIcon) {
        const QColor color = (m_topFault == DebugFault::None)
                                 ? QColor(17, 24, 39)
                                 : QColor(220, 38, 38);
        const QString key = QStringLiteral("fault:%1,%2,%3").arg(color.red()).arg(color.green()).arg(color.blue());
        if (m_topFaultIcon->property("pixmapKey").toString() != key) {
            m_topFaultIcon->setPixmap(makeTintedStatusPixmap(QStringLiteral(":/top_error.png"),
                                                             16,
                                                             QSize(18, 18),
                                                             color));
            m_topFaultIcon->setProperty("pixmapKey", key);
        }
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ChildPolished) {
        auto *childEvent = static_cast<QChildEvent *>(event);
        if (auto *label = qobject_cast<QLabel *>(childEvent->child())) {
            label->setTextInteractionFlags(label->textInteractionFlags() | Qt::TextSelectableByMouse);
        }
    }

    const bool watchedLayoutAnchor = watched == m_topReserve ||
                                     watched == m_workArea ||
                                     (m_paramActionPanel && watched == m_paramActionPanel->parentWidget());
    if (watchedLayoutAnchor &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show)) {
        positionParameterActionPanel();
        return false;
    }

    return QMainWindow::eventFilter(watched, event);
}
