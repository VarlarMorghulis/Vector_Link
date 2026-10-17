#include "mainwindow.h"
#include "firmwareupdater.h"
#include "uiiconutils.h"

#include <QAbstractButton>
#include <QColor>
#include <QCloseEvent>
#include <QFrame>
#include <QEvent>
#include <QFontMetrics>
#include <QHash>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QSerialPort>
#include <QShowEvent>
#include <QStyle>
#include <QToolTip>
#include <QTimer>
#include <QVBoxLayout>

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

class ParamActionButton final : public QAbstractButton
{
public:
    explicit ParamActionButton(QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover, true);
    }

protected:
    bool event(QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::Enter:
        case QEvent::HoverEnter:
            m_hovered = true;
            update();
            break;
        case QEvent::Leave:
        case QEvent::HoverLeave:
            m_hovered = false;
            update();
            break;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
            update();
            break;
        default:
            break;
        }
        return QAbstractButton::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, false);

        const bool hovered = isEnabled() && m_hovered;
        if (hovered) {
            painter.fillRect(rect(), QColor(238, 244, 255));
        } else if (!isEnabled()) {
            painter.fillRect(rect(), QColor(248, 250, 252));
        }

        const QSize drawSize = iconSize();
        const QRect iconRect((width() - drawSize.width()) / 2,
                             (height() - drawSize.height()) / 2,
                             drawSize.width(),
                             drawSize.height());
        icon().paint(&painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
    }

private:
    bool m_hovered = false;
};

QIcon makeParamActionResourceIcon(const QString &stem)
{
    QIcon icon;
    icon.addFile(QStringLiteral(":/%1_16.png").arg(stem), QSize(16, 16));
    icon.addFile(QStringLiteral(":/%1_32.png").arg(stem), QSize(32, 32));
    icon.addFile(QStringLiteral(":/%1_48.png").arg(stem), QSize(48, 48));
    return icon;
}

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

    m_paramDefaultButton = makeActionButton(makeParamActionResourceIcon(QStringLiteral("param_default_ui")),
                                            QStringLiteral("\u6062\u590d\u4e0a\u4f4d\u673a\u9ed8\u8ba4\u53c2\u6570"));
    m_paramDownloadAllButton = makeActionButton(makeParamActionResourceIcon(QStringLiteral("param_download_all_ui")),
                                                QStringLiteral("\u66f4\u65b0\u5168\u90e8\u53c2\u6570\u5e76\u4fdd\u5b58"));
    m_paramUploadAllButton = makeActionButton(makeParamActionResourceIcon(QStringLiteral("param_upload_all_ui")),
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
{
    setWindowTitle("Vector Link");
    setWindowIcon(QIcon(":/app_white.png"));
    resize(DefaultWindowWidth, DefaultWindowHeight);
    // Keep maximized Debug/Analysis pages within a 720p/768p work area,
    // including Windows scaling. Their parameter lists already scroll.
    setMinimumSize(760, 440);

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
    m_emptyPanel = new QWidget(workArea);
    m_parameterPanel = new QWidget(workArea);
    m_parameterPanel->setObjectName("parameterPanelPlaceholder");
    m_analysisPanel = new QWidget(workArea);
    m_analysisPanel->setObjectName("analysisPanelPlaceholder");
    workLayout->addWidget(m_leftPanel, 1);
    workLayout->addWidget(m_plotPanel, 2);
    workLayout->addWidget(m_firmwarePanel, 1);
    workLayout->addWidget(m_parameterPanel, 1);
    workLayout->addWidget(m_analysisPanel, 1);
    workLayout->addWidget(m_emptyPanel, 1);
    m_firmwarePanel->hide();
    m_parameterPanel->hide();
    m_analysisPanel->hide();
    m_emptyPanel->hide();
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
        label->setPixmap(makeFittedStatusIcon(iconPath, 16, QSize(18, 18)).pixmap(QSize(18, 18)));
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

void MainWindow::applyDeviceStatus(int mode, int error)
{
    const int previousMode = m_deviceModeRaw;
    m_deviceModeRaw = mode;
    m_deviceErrorRaw = error;

    DebugFault fault = DebugFault::None;
    if (error >= int(DebugFault::CurrentOffsetError) &&
        error <= int(DebugFault::OverTemperature)) {
        fault = static_cast<DebugFault>(error);
    }
    setTopFault(fault);

    if (fault == DebugFault::None) {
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
    }

    if (fault != DebugFault::None) {
        // A fault invalidates any calibration that was in progress.
        m_lastCalibrationMode = 0;
    } else if (mode == 4 || mode == 5) {
        m_lastCalibrationMode = mode;
    }

    if (mode == 0 || fault != DebugFault::None) {
        m_debugRunLocked = false;
        if (m_sweepRunning) {
            // The firmware drops the excitation on its own; this only realigns
            // the page so the operator sees the sweep has ended.
            m_sweepRunning = false;
            resetSweepUi(false, QStringLiteral("扫频已中止"));
        }
        if (previousMode == 1) {
            syncParameterUiValueByKey(QStringLiteral("current ref"), 0.0);
            if (m_serial && m_serial->isOpen() && !m_paramExchangeActive) {
                sendParameterWrite(0x0135, 0.0f);
            }
        } else if (previousMode == 2) {
            syncParameterUiValueByKey(QStringLiteral("speed ref"), 0.0);
            if (m_serial && m_serial->isOpen() && !m_paramExchangeActive) {
                sendParameterWrite(0x0129, 0.0f);
            }
        }
        if (m_lastCalibrationMode != 0 && fault == DebugFault::None) {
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
