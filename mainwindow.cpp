#include "mainwindow.h"
#include "firmwareupdater.h"

#include <QAbstractButton>
#include <QColor>
#include <QFrame>
#include <QEvent>
#include <QFontMetrics>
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
#include <QToolTip>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int DefaultWindowWidth = 960;
constexpr int DefaultWindowHeight = 720;

QRect visibleIconBounds(const QImage &image)
{
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 20) {
                continue;
            }

            const QRect pointRect(x, y, 1, 1);
            bounds = bounds.isNull() ? pointRect : bounds.united(pointRect);
        }
    }
    return bounds;
}

QIcon makeFittedStatusIcon(const QString &resourcePath, int targetContentHeight, const QSize &canvasSize)
{
    QImage source(resourcePath);
    if (source.isNull()) {
        return QIcon(resourcePath);
    }

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = visibleIconBounds(source);
    if (bounds.isNull()) {
        return QIcon(resourcePath);
    }

    const QImage cropped = source.copy(bounds);
    const QImage scaled = cropped.scaledToHeight(targetContentHeight, Qt::SmoothTransformation);
    QImage canvas(canvasSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QPoint topLeft((canvas.width() - scaled.width()) / 2,
                         (canvas.height() - scaled.height()) / 2);
    painter.drawImage(topLeft, scaled);
    return QIcon(QPixmap::fromImage(canvas));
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

#ifdef Q_OS_WIN
void applyWindowsIcons(WId windowId)
{
    auto *instance = GetModuleHandleW(nullptr);
    const auto smallSize = GetSystemMetrics(SM_CXSMICON);
    const auto bigSize = GetSystemMetrics(SM_CXICON);

    auto *smallIcon = static_cast<HICON>(LoadImageW(instance,
                                                    MAKEINTRESOURCEW(101),
                                                    IMAGE_ICON,
                                                    smallSize,
                                                    smallSize,
                                                    LR_DEFAULTCOLOR));
    auto *bigIcon = static_cast<HICON>(LoadImageW(instance,
                                                  MAKEINTRESOURCEW(102),
                                                  IMAGE_ICON,
                                                  bigSize,
                                                  bigSize,
                                                  LR_DEFAULTCOLOR));

    auto hwnd = reinterpret_cast<HWND>(windowId);
    if (smallIcon) {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
    }
    if (bigIcon) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
    }
}
#endif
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
    setWindowIcon(QIcon(":/app_black.png"));
    resize(DefaultWindowWidth, DefaultWindowHeight);
    setMinimumSize(760, 620);

    styleApp();

    auto *central = new QWidget(this);
    central->installEventFilter(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *topReserve = new QFrame;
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
    topReserveLayout->addStretch(1);
    m_paramActionPanel = createParameterActionPanel();
    m_paramActionPanel->setParent(central);
    m_paramActionPanel->raise();
    root->addWidget(topReserve);

    auto *content = new QWidget;
    auto *contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    contentLayout->addWidget(createRail());

    auto *workArea = new QWidget;
    m_workArea = workArea;
    workArea->installEventFilter(this);
    auto *workLayout = new QHBoxLayout(workArea);
    workLayout->setContentsMargins(12, 12, 12, 12);
    workLayout->setSpacing(12);
    m_leftPanel = createLeftPanel();
    m_plotPanel = createPlotPanel();
    m_firmwarePanel = createFirmwarePanel();
    m_emptyPanel = new QWidget;
    m_parameterPanel = createParameterPanel();
    workLayout->addWidget(m_leftPanel, 1);
    workLayout->addWidget(m_plotPanel, 2);
    workLayout->addWidget(m_firmwarePanel, 1);
    workLayout->addWidget(m_parameterPanel, 1);
    workLayout->addWidget(m_emptyPanel, 1);
    m_firmwarePanel->hide();
    m_parameterPanel->hide();
    m_emptyPanel->hide();
    contentLayout->addWidget(workArea, 1);
    root->addWidget(content, 1);

    setCentralWidget(central);

    if (auto *screen = this->screen()) {
        const QRect area = screen->availableGeometry();
        move(area.center() - rect().center());
    }

    QImage connectImage(":/connect.png");
    if (!connectImage.isNull()) {
        connectImage = connectImage.convertToFormat(QImage::Format_ARGB32);
        QImage black(connectImage.size(), QImage::Format_ARGB32);
        QImage blue(connectImage.size(), QImage::Format_ARGB32);
        black.fill(Qt::transparent);
        blue.fill(Qt::transparent);

        const QRgb c1 = connectImage.pixel(0, 0);
        const QRgb c2 = connectImage.pixel(connectImage.width() - 1, 0);
        const QRgb c3 = connectImage.pixel(0, connectImage.height() - 1);
        const QRgb c4 = connectImage.pixel(connectImage.width() - 1, connectImage.height() - 1);
        const int bgR = (qRed(c1) + qRed(c2) + qRed(c3) + qRed(c4)) / 4;
        const int bgG = (qGreen(c1) + qGreen(c2) + qGreen(c3) + qGreen(c4)) / 4;
        const int bgB = (qBlue(c1) + qBlue(c2) + qBlue(c3) + qBlue(c4)) / 4;

        for (int y = 0; y < connectImage.height(); ++y) {
            QRgb *blackLine = reinterpret_cast<QRgb *>(black.scanLine(y));
            QRgb *blueLine = reinterpret_cast<QRgb *>(blue.scanLine(y));
            const QRgb *srcLine = reinterpret_cast<const QRgb *>(connectImage.constScanLine(y));
            for (int x = 0; x < connectImage.width(); ++x) {
                const QRgb p = srcLine[x];
                const int a = qAlpha(p);
                if (a == 0) {
                    continue;
                }
                const int diff = (qAbs(qRed(p) - bgR) + qAbs(qGreen(p) - bgG) + qAbs(qBlue(p) - bgB)) / 3;
                if (diff < 14) {
                    continue;
                }
                const int alpha = qBound(0, diff * 3, 255);
                blackLine[x] = qRgba(0, 0, 0, alpha);
                blueLine[x] = qRgba(37, 99, 235, alpha);
            }
        }

        m_connectIconOff = QIcon(QPixmap::fromImage(black));
        m_connectIconOn = QIcon(QPixmap::fromImage(blue));
    } else {
        m_connectIconOff = QIcon(":/connect.png");
        m_connectIconOn = QIcon(":/connect.png");
    }

    connect(m_serial, &QSerialPort::errorOccurred, this, &MainWindow::handleSerialError);
    m_firmwareUpdater = new FirmwareUpdater(m_serial, this);
    connect(m_firmwareUpdater, &FirmwareUpdater::progressChanged, this, [this](int percent, const QString &status) {
        if (m_firmwareUploadProgress) {
            m_firmwareUploadProgress->setValue(percent);
            m_firmwareUploadProgress->setFormat(status);
        }
    });
    connect(m_portScanTimer, &QTimer::timeout, this, &MainWindow::refreshPorts);
    m_portScanTimer->start(1000);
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

#ifdef Q_OS_WIN
    if (!m_windowsIconsApplied) {
        m_windowsIconsApplied = true;
        applyWindowsIcons(winId());
    }
#endif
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
    case DebugFault::OverTemperature:
        return QStringLiteral("\u9ad8\u6e29");
    }
    return QString();
}

QWidget *MainWindow::createTopStatusPanel()
{
    auto *panel = new QWidget;
    panel->setObjectName("topStatusPanel");
    panel->setAttribute(Qt::WA_StyledBackground, true);
    panel->setFixedHeight(30);

    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(4, 0, 4, 0);
    layout->setSpacing(4);

    auto makeCaptionIcon = [](const QString &iconPath, const QString &tooltip) {
        auto *label = new QLabel;
        label->setObjectName("topStatusIconCaption");
        label->setAlignment(Qt::AlignCenter);
        label->setFixedSize(20, 24);
        label->setPixmap(makeFittedStatusIcon(iconPath, 16, QSize(18, 18)).pixmap(QSize(18, 18)));
        label->setToolTip(tooltip);
        return label;
    };

    auto makeValue = [](int width) {
        auto *label = new QLabel;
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
    m_topClearFaultButton->setIcon(makeFittedStatusIcon(QStringLiteral(":/top_clear.png"), 18, QSize(20, 20)));
    m_topClearFaultButton->setIconSize(QSize(20, 20));
    m_topClearFaultButton->setToolTip(QStringLiteral("\u6e05\u9664\u9519\u8bef"));
    connect(m_topClearFaultButton, &QPushButton::clicked, this, [this]() {
        m_topDisplayMode = DebugDisplayMode::MotorReleased;
        setTopFault(DebugFault::None);
    });

    layout->addWidget(makeCaptionIcon(QStringLiteral(":/top_mode_black.png"),
                      QStringLiteral("\u5f53\u524d\u6a21\u5f0f")),
                      0,
                      Qt::AlignVCenter);
    layout->addWidget(m_topModeValue, 0, Qt::AlignVCenter);
    layout->addSpacing(20);
    layout->addWidget(makeCaptionIcon(QStringLiteral(":/top_error.png"),
                                      QStringLiteral("\u5f53\u524d\u6545\u969c")),
                      0,
                      Qt::AlignVCenter);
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

void MainWindow::refreshTopStatusUi()
{
    const DebugDisplayMode visibleMode = (m_topFault == DebugFault::None)
                                             ? m_topDisplayMode
                                             : DebugDisplayMode::MotorReleased;

    if (m_topModeValue) {
        m_topModeValue->setText(topDisplayModeText(visibleMode));
    }
    if (m_topFaultValue) {
        m_topFaultValue->setText(topFaultText(m_topFault));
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
