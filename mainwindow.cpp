#include "mainwindow.h"
#include "firmwareupdater.h"

#include <QFrame>
#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QScreen>
#include <QSerialPort>
#include <QToolTip>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int DefaultWindowWidth = 1180;
constexpr int DefaultWindowHeight = 720;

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

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_serial(new QSerialPort(this))
    , m_portScanTimer(new QTimer(this))
{
    setWindowTitle("Vector Link");
    setWindowIcon(QIcon(":/app_black.png"));
    resize(DefaultWindowWidth, DefaultWindowHeight);
    setMinimumSize(980, 620);

    styleApp();

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *topReserve = new QFrame;
    topReserve->setObjectName("topReserve");
    topReserve->setFixedHeight(38);
    auto *topReserveLayout = new QHBoxLayout(topReserve);
    topReserveLayout->setContentsMargins(0, 0, 12, 0);
    topReserveLayout->setSpacing(0);
    auto *portHint = new QLabel("选择端口");
    portHint->setObjectName("portHint");
    portHint->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    portHint->setFixedWidth(68);
    topReserveLayout->addWidget(portHint, 0, Qt::AlignVCenter);
    topReserveLayout->addWidget(createSerialPanel(), 0, Qt::AlignLeft | Qt::AlignVCenter);
    topReserveLayout->addStretch();
    root->addWidget(topReserve);

    auto *content = new QWidget;
    auto *contentLayout = new QHBoxLayout(content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    contentLayout->addWidget(createRail());

    auto *workArea = new QWidget;
    auto *workLayout = new QHBoxLayout(workArea);
    workLayout->setContentsMargins(12, 12, 12, 12);
    workLayout->setSpacing(12);
    m_leftPanel = createLeftPanel();
    m_plotPanel = createPlotPanel();
    m_firmwarePanel = createFirmwarePanel();
    m_emptyPanel = new QWidget;
    m_parameterPanel = createParameterPanel();
    workLayout->addWidget(m_leftPanel);
    workLayout->addWidget(m_plotPanel, 1);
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

#ifdef Q_OS_WIN
    applyWindowsIcons(winId());
#endif
}

MainWindow::~MainWindow()
{
    if (m_serial->isOpen()) {
        m_serial->close();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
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
