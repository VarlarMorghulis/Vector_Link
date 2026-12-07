#include "mainwindow.h"
#include "appupdater.h"
#include "firmwareupdater.h"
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
#include <QSerialPort>
#include <QShowEvent>
#include <QStyle>
#include <QToolTip>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace {
constexpr int DefaultWindowWidth = 960;
constexpr int DefaultWindowHeight = 720;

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
        painter->setRenderHint(QPainter::Antialiasing);
        const qreal side = qMin(rect.width(), rect.height());
        painter->translate(rect.x() + (rect.width() - side) / 2,
                           rect.y() + (rect.height() - side) / 2);
        painter->scale(side / 16.0, side / 16.0);
        const QColor ink = mode == QIcon::Disabled ? QColor("#94a3b8") : QColor("#111827");
        painter->setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);

        QPainterPath path;
        switch (m_action) {
        case ParamAction::Restore:
            path.moveTo(5, 14);
            path.lineTo(2.5, 14);
            path.quadTo(1.5, 14, 1.5, 13);
            path.lineTo(1.5, 3);
            path.quadTo(1.5, 2, 2.5, 2);
            path.lineTo(13, 2);
            path.quadTo(14, 2, 14, 3);
            path.lineTo(14, 6);
            path.moveTo(5, 5);
            path.lineTo(10, 5);
            path.moveTo(13.5, 9);
            path.cubicTo(7, 7.5, 6, 14.5, 11, 14.5);
            path.quadTo(12.5, 14.5, 13.5, 13.5);
            path.moveTo(12, 7.5);
            path.lineTo(14, 9);
            path.lineTo(12, 10.5);
            painter->drawPath(path);
            break;
        case ParamAction::DownloadAll:
            path.moveTo(2, 4.5);
            path.lineTo(8, 1.5);
            path.lineTo(14, 4.5);
            path.lineTo(8, 7.5);
            path.closeSubpath();
            path.moveTo(2, 8);
            path.lineTo(7, 10.5);
            path.moveTo(2, 11.5);
            path.lineTo(7, 14);
            path.moveTo(12, 8.5);
            path.lineTo(12, 14.5);
            path.moveTo(9.5, 12);
            path.lineTo(12, 14.5);
            path.lineTo(14.5, 12);
            painter->drawPath(path);
            break;
        case ParamAction::UploadAll: {
            path.moveTo(1.5, 5);
            path.lineTo(3.5, 1.5);
            path.lineTo(12.5, 1.5);
            path.lineTo(14.5, 5);
            path.closeSubpath();
            painter->drawPath(path);
            QPainterPath box;
            box.addRoundedRect(QRectF(1.5, 5, 13, 9.5), 0.8, 0.8);
            QPainterPath arrow;
            arrow.moveTo(8, 7);
            arrow.lineTo(12, 11);
            arrow.lineTo(9.5, 11);
            arrow.lineTo(9.5, 14);
            arrow.lineTo(6.5, 14);
            arrow.lineTo(6.5, 11);
            arrow.lineTo(4, 11);
            arrow.closeSubpath();
            painter->setPen(Qt::NoPen);
            // Subtract the arrow so its interior also keeps the parent's background.
            painter->fillPath(box.subtracted(arrow), ink);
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
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        // Parent background remains visible in normal, hover, pressed and disabled states.
        const QSize drawSize = iconSize();
        const QRect iconRect((width() - drawSize.width()) / 2,
                             (height() - drawSize.height()) / 2,
                             drawSize.width(),
                             drawSize.height());
        icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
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
        button->setIconSize(QSize(16, 16));
        button->setToolTip(tooltip);
        return button;
    };

    m_paramDefaultButton = makeActionButton(QIcon(new ParamActionIconEngine(ParamAction::Restore)),
                                            QStringLiteral("\u6062\u590d\u4e0a\u4f4d\u673a\u9ed8\u8ba4\u53c2\u6570"));
    m_paramDownloadAllButton = makeActionButton(QIcon(new ParamActionIconEngine(ParamAction::DownloadAll)),
                                                QStringLiteral("\u66f4\u65b0\u5168\u90e8\u53c2\u6570\u5e76\u4fdd\u5b58"));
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
    : QMainWindow(parent)
    , m_serial(new QSerialPort(this))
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
    portHint->setObjectName("portHint");
    portHint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    portHint->setFixedWidth(68);
    topReserveLayout->addWidget(portHint, 0, Qt::AlignVCenter);
    topReserveLayout->addWidget(createSerialPanel(), 0, Qt::AlignLeft | Qt::AlignVCenter);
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
    contentLayout->addWidget(workArea, 1);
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
    connect(m_serial, &QSerialPort::readyRead, this, &MainWindow::handleSerialReadyRead);
    m_firmwareUpdater = new FirmwareUpdater(m_serial, this);
    connect(m_firmwareUpdater, &FirmwareUpdater::progressChanged, this, [this](int percent, const QString &status) {
        if (m_firmwareUploadProgress) {
            m_firmwareUploadProgress->setValue(percent);
            m_firmwareUploadProgress->setFormat(status);
        }
    });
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
    connect(m_statusPollTimer, &QTimer::timeout, this, &MainWindow::readDeviceStatus);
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
    if (!m_firmwareUploadActive) {
        closeSerialPort(true, true);
    }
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
    int targetRight = host->width() - 12;
    if (m_workArea && m_workArea->width() > 0) {
        targetRight = m_workArea->mapTo(host, QPoint(m_workArea->width() - 12, 0)).x();
    }

    const int x = qMax(0, targetRight - m_paramActionPanel->width());
    const int y = qMax(0, reserveTopLeft.y() + (m_topReserve->height() - m_paramActionPanel->height()) / 2);
    m_paramActionPanel->move(x, y);
    m_paramActionPanel->raise();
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
    if (!m_initialUpdateCheckScheduled && m_appUpdater) {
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
        if (!m_serial || !m_serial->isOpen()) {
            return;
        }
        float confirmedMode = 0.0f;
        if (writeModeCommand(10, &confirmedMode)) {
            readDeviceStatus();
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

    if (sendToDevice && m_serial && m_serial->isOpen()) {
        if (!m_paramExchangeActive) {
            sendParameterWrite(0x0135, 0.0f);
            sendParameterWrite(0x0129, 0.0f);
        } else {
            m_deferredSetpointZeroPending = true;
        }
    }
}

void MainWindow::flushDeferredSetpointZero()
{
    if (!m_deferredSetpointZeroPending || m_paramExchangeActive) {
        return;
    }
    m_deferredSetpointZeroPending = false;
    if (m_serial && m_serial->isOpen() && (m_deviceModeRaw == 0 || m_deviceErrorRaw != 0)) {
        sendParameterWrite(0x0135, 0.0f);
        sendParameterWrite(0x0129, 0.0f);
    }
}

void MainWindow::applyDeviceStatus(int mode, int error)
{
    const int previousMode = m_deviceModeRaw;
    const int previousError = m_deviceErrorRaw;
    m_deviceModeRaw = mode;
    m_deviceErrorRaw = error;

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
        m_debugRunButton->setEnabled(!m_debugRunLocked && m_deviceModeRaw == 0 && m_deviceErrorRaw == 0);
        m_debugRunButton->setProperty("locked", m_debugRunLocked);
        m_debugRunButton->style()->unpolish(m_debugRunButton);
        m_debugRunButton->style()->polish(m_debugRunButton);
    }
    if (m_debugStopButton) {
        m_debugStopButton->setEnabled(m_serial && m_serial->isOpen() && m_deviceModeRaw != 0);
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

    if ((watched == m_firmwareUploadButton || watched == m_firmwareCancelButton) &&
        event->type() == QEvent::ToolTip) {
        auto *button = qobject_cast<QPushButton *>(watched);
        if (button && !button->toolTip().isEmpty()) {
            const QFontMetrics metrics(QToolTip::font());
            const QSize textSize = metrics.size(Qt::TextSingleLine, button->toolTip());
            const int tooltipHeight = textSize.height() + 8;
            const QPoint buttonTopLeft = button->mapToGlobal(QPoint(0, 0));
            const QPoint tooltipTopLeft(buttonTopLeft.x(),
                                        buttonTopLeft.y() - tooltipHeight - 6);
            QToolTip::showText(tooltipTopLeft, button->toolTip(), button);
        }
        return true;
    }

    return QMainWindow::eventFilter(watched, event);
}
