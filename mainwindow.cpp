#include "mainwindow.h"
#include "firmwareupdater.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QSaveFile>
#include <QScreen>
#include <QSerialPortInfo>
#include <QSize>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStackedLayout>
#include <QStyle>
#include <QTableWidget>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
constexpr int MaxWaveChannels = 5;
constexpr quint16 Stm32VendorId = 0x0483;
constexpr quint16 Stm32CdcProductId = 0x5740;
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

QFrame *makeCard()
{
    auto *card = new QFrame;
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}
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

QWidget *MainWindow::createRail()
{
    auto *rail = new QFrame;
    rail->setObjectName("rail");
    rail->setFixedWidth(56);

    auto *layout = new QVBoxLayout(rail);
    layout->setContentsMargins(0, 0, 0, 12);
    layout->setSpacing(2);

    const QStringList icons = {":/nav_firmware.png", ":/nav_config.png", ":/nav_debug.png", ":/nav_setting.png"};
    const QStringList tips = {"固件", "参数", "调试", "设定"};
    for (int i = 0; i < icons.size(); ++i) {
        auto *button = makeModeButton(icons.at(i), i == 0);
        button->setToolTip(tips.at(i));
        m_modeButtons.append(button);
        layout->addWidget(button);

        connect(button, &QPushButton::clicked, this, [this, button, i]() {
            for (auto *modeButton : m_modeButtons) {
                modeButton->setProperty("active", modeButton == button);
                modeButton->style()->unpolish(modeButton);
                modeButton->style()->polish(modeButton);
            }
            setMode(i);
        });
    }

    layout->addStretch();
    return rail;
}

QWidget *MainWindow::createLeftPanel()
{
    auto *panel = new QFrame;
    panel->setObjectName("leftPanel");
    panel->setMinimumWidth(360);
    panel->setMaximumWidth(430);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    layout->addWidget(createControlCard());
    layout->addWidget(createParameterTable(), 1);

    return panel;
}

QWidget *MainWindow::createPlotPanel()
{
    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_axes.append(createAxis("CURRENT",
                             "",
                             {{"ia", "ia", QColor("#2563eb")},
                              {"ib", "ib", QColor("#16a34a")},
                              {"ic", "ic", QColor("#f97316")},
                              {"id", "id", QColor("#7c3aed")},
                              {"iq", "iq", QColor("#dc2626")},
                              {"i_set", "i_set", QColor("#0891b2")}},
                             {"ia", "ib", "ic"}));
    m_axes.append(createAxis("SPEED",
                             "",
                             {{"speed1", "speed1", QColor("#2563eb")},
                              {"speed2", "speed2", QColor("#16a34a")},
                              {"speed_set", "speed_set", QColor("#dc2626")}},
                             {"speed1"}));
    m_axes.append(createAxis("POS",
                             "",
                             {{"pos1", "pos1", QColor("#7c3aed")},
                              {"pos2", "pos2", QColor("#f97316")},
                              {"pos_set", "pos_set", QColor("#0891b2")}},
                             {"pos1"}));

    for (auto &axis : m_axes) {
        auto *wrap = new QWidget;
        auto *stack = new QGridLayout(wrap);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(0);
        stack->addWidget(axis.plot, 0, 0);

        auto *overlay = new QWidget;
        overlay->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        overlay->setStyleSheet("background: transparent;");
        auto *overlayLayout = new QVBoxLayout(overlay);
        overlayLayout->setContentsMargins(8, 3, 0, 0);
        overlayLayout->setSpacing(0);
        overlayLayout->addWidget(axis.selector, 0, Qt::AlignLeft | Qt::AlignTop);
        overlayLayout->addStretch();
        stack->addWidget(overlay, 0, 0);
        overlay->raise();

        axis.wrap = wrap;
        layout->addWidget(wrap, 1);
    }

    return panel;
}

QWidget *MainWindow::createFirmwarePanel()
{
    auto *panel = new QWidget;
    panel->setObjectName("firmwarePanel");

    auto *root = new QVBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(12);

    auto *body = new QFrame;
    body->setObjectName("firmwareBody");
    auto *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(16, 16, 16, 16);
    bodyLayout->setSpacing(14);

    auto *progressRow = new QHBoxLayout;
    progressRow->setSpacing(10);
    m_firmwareLoadProgress = new FirmwareProgressBar;
    m_firmwareLoadProgress->setObjectName("firmwareLoadProgress");
    m_firmwareLoadProgress->setRange(0, 100);
    m_firmwareLoadProgress->setValue(0);
    m_firmwareLoadProgress->setTextVisible(true);
    m_firmwareLoadProgress->setFormat("Host Firmware Load Status");
    progressRow->addWidget(m_firmwareLoadProgress, 1, Qt::AlignVCenter);
    m_firmwareDownloadLatestButton = makeButton("Download Latest");
    m_firmwareDownloadLatestButton->setObjectName("firmwareSecondaryButton");
    progressRow->addWidget(m_firmwareDownloadLatestButton, 0, Qt::AlignVCenter);
    connect(m_firmwareDownloadLatestButton, &QPushButton::clicked, this, &MainWindow::importLatestFirmware);
    bodyLayout->addLayout(progressRow);

    auto *listBlock = new QWidget;
    auto *listLayout = new QVBoxLayout(listBlock);
    listLayout->setContentsMargins(0, 0, 0, 0);
    listLayout->setSpacing(8);

    auto *listTitle = new QLabel("Firmware");
    listTitle->setObjectName("firmwareListTitle");
    listTitle->setAlignment(Qt::AlignCenter);
    listTitle->setMinimumHeight(34);
    listLayout->addWidget(listTitle);

    m_firmwareList = new QListWidget;
    m_firmwareList->setObjectName("firmwareList");
    listLayout->addWidget(m_firmwareList, 1);
    bodyLayout->addWidget(listBlock, 1);

    root->addWidget(body, 1);

    auto *statusRow = new QHBoxLayout;
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(8);
    m_firmwareUploadProgress = new FirmwareProgressBar;
    m_firmwareUploadProgress->setObjectName("firmwareUploadProgress");
    m_firmwareUploadProgress->setRange(0, 100);
    m_firmwareUploadProgress->setValue(0);
    m_firmwareUploadProgress->setTextVisible(true);
    m_firmwareUploadProgress->setFormat("FW Upload Status");
    statusRow->addWidget(m_firmwareUploadProgress, 1, Qt::AlignVCenter);

    auto makeFirmwareIconButton = [](const QString &iconPath) {
        auto *button = new QPushButton;
        button->setProperty("firmwareIconButton", true);
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setIcon(QIcon(iconPath));
        button->setIconSize(QSize(18, 18));
        button->setMinimumSize(30, 30);
        button->setMaximumSize(30, 30);
        return button;
    };

    m_firmwareUploadButton = makeFirmwareIconButton(":/download.png");
    m_firmwareCancelButton = makeFirmwareIconButton(":/cancel.png");
    connect(m_firmwareUploadButton, &QPushButton::clicked, this, &MainWindow::uploadSelectedFirmware);
    connect(m_firmwareCancelButton, &QPushButton::clicked, this, &MainWindow::cancelFirmwareUpload);
    statusRow->addWidget(m_firmwareUploadButton, 0, Qt::AlignVCenter);
    statusRow->addWidget(m_firmwareCancelButton, 0, Qt::AlignVCenter);
    root->addLayout(statusRow);

    return panel;
}

QWidget *MainWindow::createParameterPanel()
{
    auto *panel = new QWidget;
    panel->setObjectName("parameterPanel");

    auto *root = new QHBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *menuPanel = new QFrame;
    menuPanel->setObjectName("parameterMenuPanel");
    menuPanel->setMinimumWidth(260);
    menuPanel->setMaximumWidth(360);

    auto *menuLayout = new QVBoxLayout(menuPanel);
    menuLayout->setContentsMargins(16, 16, 16, 16);
    menuLayout->setSpacing(12);

    const QList<QPair<QString, QString>> items = {
        {"⚙", "Motor"},
        {"◎", "Encoder"},
        {"∿", "Current"},
        {"V", "Voltage"},
        {"⟳", "Speed"},
        {"℃", "Temperature"},
    };

    QList<QPushButton *> menuButtons;
    for (const auto &item : items) {
        auto *button = new QPushButton(QString("%1   %2").arg(item.first, item.second));
        button->setObjectName("parameterMenuItem");
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumHeight(66);
        button->setFlat(true);
        menuLayout->addWidget(button);
        menuButtons.append(button);
    }

    menuLayout->addStretch();
    root->addWidget(menuPanel);

    auto *pages = new QStackedWidget;
    pages->setObjectName("parameterEditor");

    auto makeEditorPage = [](const QList<QStringList> &rows) {
        auto *editor = new QWidget;
        auto *editorLayout = new QGridLayout(editor);
        editorLayout->setContentsMargins(28, 26, 28, 26);
        editorLayout->setHorizontalSpacing(10);
        editorLayout->setVerticalSpacing(12);

        for (int row = 0; row < rows.size(); ++row) {
            auto *name = new QLabel(rows.at(row).at(0));
            name->setObjectName("paramEditLabel");
            auto *input = new QLineEdit(rows.at(row).at(2));
            input->setObjectName("paramEditInput");
            auto *unit = new QLabel(rows.at(row).at(1));
            unit->setObjectName("muted");
            unit->setMinimumWidth(40);

            editorLayout->addWidget(name, row, 0);
            editorLayout->addWidget(input, row, 1);
            editorLayout->addWidget(unit, row, 2);
        }

        editorLayout->setColumnStretch(1, 1);
        editorLayout->setRowStretch(rows.size(), 1);
        return editor;
    };

    pages->addWidget(makeEditorPage({
        {"极对数", "", "7"},
        {"相电阻", "mΩ", ""},
        {"d轴电感", "μH", ""},
        {"q轴电感", "μH", ""},
        {"磁链", "mWb", ""},
    }));

    auto *encoderEditor = new QWidget;
    auto *encoderLayout = new QGridLayout(encoderEditor);
    encoderLayout->setContentsMargins(28, 26, 28, 26);
    encoderLayout->setHorizontalSpacing(10);
    encoderLayout->setVerticalSpacing(12);

    auto *modelLabel = new QLabel("型号");
    modelLabel->setObjectName("paramEditLabel");
    auto *modelCombo = new QComboBox;
    modelCombo->setObjectName("paramEditCombo");
    modelCombo->addItems({"TLE5012B 15bit", "MT6816 14bit", "MT6701 14bit"});
    encoderLayout->addWidget(modelLabel, 0, 0);
    encoderLayout->addWidget(modelCombo, 0, 1);
    encoderLayout->addWidget(new QLabel, 0, 2);

    auto *directionLabel = new QLabel("方向");
    directionLabel->setObjectName("paramEditLabel");
    auto *directionCombo = new QComboBox;
    directionCombo->setObjectName("paramEditCombo");
    directionCombo->addItems({"1", "-1"});
    encoderLayout->addWidget(directionLabel, 1, 0);
    encoderLayout->addWidget(directionCombo, 1, 1);
    encoderLayout->addWidget(new QLabel, 1, 2);

    auto *offsetLabel = new QLabel("偏移");
    offsetLabel->setObjectName("paramEditLabel");
    auto *offsetInput = new QLineEdit;
    offsetInput->setObjectName("paramEditInput");
    auto *offsetUnit = new QLabel;
    offsetUnit->setMinimumWidth(40);
    encoderLayout->addWidget(offsetLabel, 2, 0);
    encoderLayout->addWidget(offsetInput, 2, 1);
    encoderLayout->addWidget(offsetUnit, 2, 2);

    encoderLayout->setColumnStretch(1, 1);
    encoderLayout->setRowStretch(3, 1);
    pages->addWidget(encoderEditor);

    pages->addWidget(makeEditorPage({
        {"A相偏移", "", ""},
        {"B相偏移", "", ""},
        {"C相偏移", "", ""},
        {"输出电流限制", "A", ""},
        {"最大相电流", "A", ""},
    }));
    pages->addWidget(makeEditorPage({
        {"最小供电电压", "V", ""},
        {"最大供电电压", "V", ""},
    }));
    pages->addWidget(makeEditorPage({
        {"转速限制", "Turns/s", ""},
        {"最大转速", "Turns/s", ""},
    }));
    pages->addWidget(makeEditorPage({
        {"最高允许温度", "℃", ""},
    }));

    for (int index = 0; index < menuButtons.size(); ++index) {
        connect(menuButtons.at(index), &QPushButton::clicked, pages, [pages, index]() {
            pages->setCurrentIndex(index);
        });
    }

    root->addWidget(pages, 3);

    return panel;
}

QWidget *MainWindow::createControlCard()
{
    auto *card = makeCard();
    auto *layout = new QGridLayout(card);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);

    auto *title = new QLabel("控制");
    title->setObjectName("sectionTitle");
    layout->addWidget(title, 0, 0, 1, 3);

    layout->addWidget(makeButton("使能", true), 1, 0);
    layout->addWidget(makeButton("停止"), 1, 1);
    layout->addWidget(makeButton("清零"), 1, 2);

    const QStringList labels = {"模式", "电流", "速度", "位置"};
    const QStringList values = {"电流环", "+0.00 A", "0 rpm", "0.00 rad"};
    for (int i = 0; i < labels.size(); ++i) {
        auto *name = new QLabel(labels.at(i));
        name->setObjectName("muted");
        auto *value = new QLabel(values.at(i));
        value->setObjectName("cellValue");
        layout->addWidget(name, i + 2, 0);
        layout->addWidget(value, i + 2, 1, 1, 2);
    }

    return card;
}

QWidget *MainWindow::createParameterTable()
{
    auto *card = makeCard();
    auto *layout = new QVBoxLayout(card);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel("参数");
    title->setObjectName("sectionTitle");
    header->addWidget(title);
    header->addStretch();
    header->addWidget(makeButton("读取"));
    header->addWidget(makeButton("写入", true));
    layout->addLayout(header);

    auto *table = new QTableWidget(6, 3);
    table->setHorizontalHeaderLabels({"名称", "值", "单位"});
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);

    const QList<QStringList> rows = {
        {"i_lim", "30.0", "A"},
        {"spd_lim", "3000", "rpm"},
        {"spd_kp", "0.020", ""},
        {"spd_ki", "0.004", ""},
        {"pos_kp", "0.80", ""},
        {"can_id", "3", ""},
    };

    for (int r = 0; r < rows.size(); ++r) {
        for (int c = 0; c < rows.at(r).size(); ++c) {
            table->setItem(r, c, new QTableWidgetItem(rows.at(r).at(c)));
        }
    }

    layout->addWidget(table, 1);
    return card;
}

QWidget *MainWindow::createSerialPanel()
{
    auto *card = makeCard();
    card->setObjectName("serialPanel");
    auto *layout = new QGridLayout(card);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);

    m_portCombo = new QComboBox;
    m_portCombo->setMinimumWidth(160);
    m_portCombo->setMaximumWidth(180);
    m_portCombo->setMinimumHeight(22);
    m_portCombo->setMaximumHeight(22);
    m_connectButton = new QPushButton;
    m_connectButton->setProperty("iconConnect", true);
    m_connectButton->setCursor(Qt::PointingHandCursor);
    m_connectButton->setFlat(true);
    m_connectButton->setIcon(m_connectIconOff);
    m_connectButton->setIconSize(QSize(22, 22));
    m_connectButton->setMinimumSize(22, 22);
    m_connectButton->setMaximumSize(22, 22);

    layout->addWidget(m_portCombo, 0, 0, Qt::AlignVCenter);
    layout->addWidget(m_connectButton, 0, 1, Qt::AlignVCenter);

    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::toggleSerial);

    return card;
}

QPushButton *MainWindow::makeModeButton(const QString &iconPath, bool active)
{
    auto *button = new QPushButton;
    button->setIcon(QIcon(iconPath));
    button->setIconSize(iconPath.contains("nav_debug") || iconPath.contains("nav_setting")
                            ? QSize(24, 24)
                            : QSize(28, 28));
    button->setProperty("modeButton", true);
    button->setProperty("active", active);
    button->setCursor(Qt::PointingHandCursor);
    button->setFlat(true);
    button->setMinimumSize(55, 48);
    button->setMaximumSize(55, 48);
    return button;
}

QPushButton *MainWindow::makeButton(const QString &text, bool primary)
{
    auto *button = new QPushButton(text);
    button->setProperty("primary", primary);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(30);
    return button;
}

MainWindow::AxisUi MainWindow::createAxis(const QString &title,
                                          const QString &unit,
                                          const QList<PlotChannel> &channels,
                                          const QStringList &defaults)
{
    AxisUi axis;
    axis.channels = channels;
    axis.plot = new AxisPlotWidget;
    axis.plot->setAxisInfo(title, unit);
    axis.plot->setAvailableChannels(channels);
    axis.plot->setEnabledChannels(defaults);

    axis.selector = new QToolButton;
    axis.selector->setPopupMode(QToolButton::InstantPopup);
    axis.selector->setToolButtonStyle(Qt::ToolButtonTextOnly);
    axis.selector->setObjectName("axisSelector");
    axis.selector->setCursor(Qt::PointingHandCursor);
    axis.selector->setMinimumSize(48, 24);
    axis.selector->setMaximumSize(54, 24);

    axis.menu = new QMenu(axis.selector);
    axis.menu->setStyleSheet(R"(
        QMenu {
            background: #ffffff;
            color: #111827;
            border: 1px solid #d7e0ec;
            padding: 4px;
        }
        QMenu::item {
            background: transparent;
            color: #111827;
            padding: 5px 24px 5px 20px;
        }
        QMenu::item:selected {
            background: #eef4ff;
            color: #111827;
        }
        QMenu::item:disabled {
            color: #94a3b8;
        }
    )");
    for (const auto &channel : channels) {
        auto *action = axis.menu->addAction(channel.label);
        action->setCheckable(true);
        action->setChecked(defaults.contains(channel.name));
        action->setData(channel.name);
        axis.actions.append(action);

        connect(action, &QAction::toggled, this, [this, menu = axis.menu, plot = axis.plot](bool checked) {
            if (checked && enabledChannelCount() > MaxWaveChannels) {
                auto *action = qobject_cast<QAction *>(sender());
                if (action) {
                    action->blockSignals(true);
                    action->setChecked(false);
                    action->blockSignals(false);
                }
                return;
            }

            QStringList enabled;
            for (auto *item : menu->actions()) {
                if (item->isChecked()) {
                    enabled.append(item->data().toString());
                }
            }
            plot->setEnabledChannels(enabled);
            updateChannelAvailability();
        });
    }
    axis.selector->setMenu(axis.menu);

    return axis;
}

int MainWindow::enabledChannelCount() const
{
    int count = 0;
    for (const auto &axis : m_axes) {
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++count;
            }
        }
    }
    return count;
}

void MainWindow::refreshPorts()
{
    const QString current = m_portCombo ? m_portCombo->currentData().toString() : QString();
    m_portCombo->clear();

    const auto ports = QSerialPortInfo::availablePorts();
    for (const auto &port : ports) {
        if (!port.hasVendorIdentifier() || !port.hasProductIdentifier()) {
            continue;
        }
        if (port.vendorIdentifier() != Stm32VendorId || port.productIdentifier() != Stm32CdcProductId) {
            continue;
        }

        QString text = "Vector-" + port.portName().toUpper();
        m_portCombo->addItem(text, port.portName());
    }

    if (m_portCombo->count() == 0) {
        if (m_serial->isOpen()) {
            m_serial->close();
            updateSerialState(false);
        }
        m_portCombo->addItem("No device detected", QString());
    }

    const int index = m_portCombo->findData(current);
    if (index >= 0) {
        m_portCombo->setCurrentIndex(index);
    }

    m_connectButton->setEnabled(!m_serial->isOpen() && !m_portCombo->currentData().toString().isEmpty());
    if (m_serial->isOpen()) {
        m_connectButton->setEnabled(true);
    }
}

void MainWindow::toggleSerial()
{
    if (m_serial->isOpen()) {
        m_serial->close();
        updateSerialState(false);
        return;
    }

    if (m_portCombo->currentData().toString().isEmpty()) {
        QMessageBox::information(this, "Connect", "No available port.");
        return;
    }

    m_serial->setPortName(m_portCombo->currentData().toString());
    m_serial->setBaudRate(QSerialPort::Baud115200);
    m_serial->setDataBits(QSerialPort::Data8);
    m_serial->setParity(QSerialPort::NoParity);
    m_serial->setStopBits(QSerialPort::OneStop);
    m_serial->setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serial->open(QIODevice::ReadWrite)) {
        QMessageBox::warning(this, "Connect", m_serial->errorString());
        updateSerialState(false);
        return;
    }

    updateSerialState(true);
}

void MainWindow::handleSerialError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError || error == QSerialPort::TimeoutError) {
        return;
    }

    if (m_serial->isOpen()) {
        m_serial->close();
    }
    updateSerialState(false);
}

void MainWindow::updateChannelAvailability()
{
    const int total = enabledChannelCount();
    for (const auto &axis : m_axes) {
        int axisCount = 0;
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++axisCount;
            }
            action->setEnabled(action->isChecked() || total < MaxWaveChannels);
        }

        if (axis.selector && axis.plot) {
            axis.selector->setText(QString("%1/%2")
                                       .arg(axisCount)
                                       .arg(axis.actions.size()));
        }
    }
}

void MainWindow::importLatestFirmware()
{
    constexpr const char *EmbeddedFirmwarePath = ":/firmwares/Vector Mini G431.hex";
    constexpr const char *CachedFirmwareName = "Vector Mini G431.hex";

    QFile embeddedFirmware(QString::fromUtf8(EmbeddedFirmwarePath));
    if (!embeddedFirmware.exists() || !embeddedFirmware.open(QIODevice::ReadOnly)) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Built-in firmware missing");
        }
        QMessageBox::warning(this, "Firmware", "Built-in firmware resource was not found.");
        return;
    }
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(25);
        m_firmwareLoadProgress->setFormat("Reading built-in firmware");
    }
    const QByteArray firmwareData = embeddedFirmware.readAll();
    embeddedFirmware.close();
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(55);
        m_firmwareLoadProgress->setFormat("Preparing host cache");
    }

    QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (cacheRoot.isEmpty()) {
        cacheRoot = QDir::currentPath();
    }
    QDir cacheDir(cacheRoot);
    if (!cacheDir.exists("firmwares") && !cacheDir.mkpath("firmwares")) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Cache create failed");
        }
        QMessageBox::warning(this, "Firmware", "Could not create firmware cache directory.");
        return;
    }

    const QString destination = cacheDir.filePath(QStringLiteral("firmwares/") +
                                                  QString::fromUtf8(CachedFirmwareName));
    QFile oldFirmware(destination);
    if (oldFirmware.exists()) {
        oldFirmware.setPermissions(QFileDevice::ReadOwner |
                                   QFileDevice::WriteOwner |
                                   QFileDevice::ReadUser |
                                   QFileDevice::WriteUser);
        oldFirmware.remove();
    }

    QSaveFile firmwareFile(destination);
    if (!firmwareFile.open(QIODevice::WriteOnly) ||
        firmwareFile.write(firmwareData) != firmwareData.size() ||
        !firmwareFile.commit()) {
        if (m_firmwareLoadProgress) {
            m_firmwareLoadProgress->setValue(0);
            m_firmwareLoadProgress->setFormat("Host load failed");
        }
        QMessageBox::warning(this, "Firmware", "Could not write firmware into the host cache:\n" + destination);
        return;
    }

    if (m_firmwareList) {
        m_firmwareList->clear();
        auto *item = new QListWidgetItem(QString::fromUtf8(CachedFirmwareName));
        item->setData(Qt::UserRole, destination);
        m_firmwareList->addItem(item);
        m_firmwareList->setCurrentRow(0);
    }
    if (m_firmwareLoadProgress) {
        m_firmwareLoadProgress->setValue(100);
        m_firmwareLoadProgress->setFormat("Host Load Done");
    }
}

void MainWindow::uploadSelectedFirmware()
{
    if (!m_firmwareList || !m_firmwareList->currentItem()) {
        QMessageBox::information(this, "Firmware", "Please click Download Latest first.");
        return;
    }
    if (!m_serial->isOpen()) {
        QMessageBox::information(this, "Firmware", "Please connect the device first.");
        return;
    }

    const QString path = m_firmwareList->currentItem()->data(Qt::UserRole).toString();
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(false);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(false);
    }
    if (m_firmwareCancelButton) {
        m_firmwareCancelButton->setEnabled(true);
    }
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(0);
        m_firmwareUploadProgress->setFormat("Starting upload");
    }
    QString error;
    if (!m_firmwareUpdater->uploadHexFile(path, &error)) {
        updateSerialState(m_serial->isOpen());
        if (m_firmwareUploadProgress) {
            m_firmwareUploadProgress->setValue(0);
            m_firmwareUploadProgress->setFormat(error.isEmpty() ? "Upload failed" : error);
        }
        if (m_firmwareDownloadLatestButton) {
            m_firmwareDownloadLatestButton->setEnabled(true);
        }
        if (m_firmwareUploadButton) {
            m_firmwareUploadButton->setEnabled(true);
        }
        QMessageBox::warning(this, "Firmware", error.isEmpty() ? "Firmware upload failed." : error);
        return;
    }

    updateSerialState(true);
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setValue(100);
        m_firmwareUploadProgress->setFormat("Upload done");
    }
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(true);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(true);
    }
}

void MainWindow::cancelFirmwareUpload()
{
    if (m_firmwareUpdater) {
        m_firmwareUpdater->cancel();
    }
    if (m_firmwareUploadProgress) {
        m_firmwareUploadProgress->setFormat("Upload cancelled");
    }
    if (m_firmwareDownloadLatestButton) {
        m_firmwareDownloadLatestButton->setEnabled(true);
    }
    if (m_firmwareUploadButton) {
        m_firmwareUploadButton->setEnabled(true);
    }
}

void MainWindow::styleApp()
{
    qApp->setStyleSheet(R"(
        QMainWindow, QWidget {
            background: #f4f7fb;
            color: #111827;
            font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
            font-size: 12px;
        }
        #rail {
            background: #ffffff;
            border: none;
            border-right: 1px solid #dce5f1;
            border-radius: 0;
        }
        #topReserve {
            background: #f4f7fb;
            border: none;
            border-bottom: 1px solid #dce5f1;
            border-radius: 0;
        }
        #leftPanel, #card {
            background: #ffffff;
            border: 1px solid #dce5f1;
            border-radius: 8px;
        }
        #parameterPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #firmwarePanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #firmwareBody {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
        }
        #firmwareLoadProgress, #firmwareUploadProgress {
            border: none;
            border-radius: 4px;
            background: #ffffff;
            color: #111827;
            min-height: 26px;
            text-align: center;
            font-weight: 600;
        }
        #firmwareLoadProgress::chunk, #firmwareUploadProgress::chunk {
            background: #111827;
            border-radius: 4px;
        }
        #firmwareListTitle {
            color: #111827;
            font-size: 15px;
            font-weight: 700;
            min-height: 34px;
            padding: 0;
        }
        QListWidget#firmwareList {
            background: #ffffff;
            border: 1px solid #d1d5db;
            border-radius: 7px;
            padding: 4px;
            outline: none;
        }
        QListWidget#firmwareList::item {
            min-height: 28px;
            margin: 3px 2px;
            padding: 4px 10px 4px 14px;
            border: 1px solid transparent;
            border-radius: 0;
            background: #ffffff;
            color: #111827;
        }
        QListWidget#firmwareList::item:selected {
            background: #ffffff;
            color: #111827;
            border: 1px solid #111827;
            border-left: 7px solid #111827;
            border-radius: 0;
        }
        QPushButton[firmwareIconButton="true"] {
            border: 1px solid #d1d5db;
            border-radius: 4px;
            background: #f3f4f6;
            padding: 0;
        }
        QPushButton[firmwareIconButton="true"]:hover {
            background: #e5e7eb;
        }
        #parameterMenuPanel {
            background: transparent;
            border: none;
            border-right: 1px solid #dce5f1;
            border-radius: 0;
        }
        QPushButton#parameterMenuItem {
            border: 1px solid #d1d5db;
            border-radius: 7px;
            background: #f3f4f6;
            padding: 10px 12px;
            text-align: left;
            color: #111827;
            font-size: 15px;
        }
        QPushButton#parameterMenuItem:hover {
            background: #eef4ff;
            border-color: #bfdbfe;
        }
        #parameterEditor {
            background: transparent;
        }
        #paramEditLabel {
            color: #111827;
            font-size: 13px;
        }
        QLineEdit#paramEditInput {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 5px 8px;
            min-height: 26px;
        }
        QComboBox#paramEditCombo {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 3px 28px 3px 8px;
            min-height: 28px;
        }
        #serialPanel {
            background: transparent;
            border: none;
            border-radius: 0;
        }
        #sectionTitle {
            font-size: 14px;
            font-weight: 700;
            color: #111827;
        }
        #portHint {
            font-size: 12px;
            font-weight: 400;
            color: #111827;
            padding-right: 6px;
        }
        #muted {
            color: #64748b;
        }
        #cellValue {
            color: #111827;
            font-weight: 600;
        }
        QPushButton {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #f8fafc;
            padding: 5px 10px;
            color: #1f2937;
        }
        QPushButton:hover {
            background: #eef4ff;
            border-color: #bfdbfe;
        }
        QPushButton[primary="true"] {
            background: #2563eb;
            color: #ffffff;
            border-color: #2563eb;
            font-weight: 600;
        }
        QPushButton[modeButton="true"] {
            border: 0;
            border-left: 3px solid transparent;
            border-radius: 0;
            background: transparent;
            padding: 0;
            color: #64748b;
        }
        QPushButton[modeButton="true"]:hover {
            background: #f1f5f9;
            border-left-color: #cbd5e1;
            color: #111827;
        }
        QPushButton[modeButton="true"][active="true"] {
            background: transparent;
            border-left-color: #111827;
        }
        QPushButton[iconConnect="true"] {
            border: none;
            border-radius: 0;
            background: transparent;
            padding: 0;
        }
        QPushButton[iconConnect="true"]:hover {
            background: transparent;
        }
        QPushButton[iconConnect="true"]:disabled {
            background: transparent;
        }
        QToolButton#axisSelector {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 3px 8px;
            color: #334155;
        }
        QMenu {
            background: #ffffff;
            color: #111827;
            border: 1px solid #d7e0ec;
            padding: 4px;
        }
        QMenu::item {
            background: transparent;
            color: #111827;
            padding: 5px 24px 5px 20px;
        }
        QMenu::item:selected {
            background: #eef4ff;
            color: #111827;
        }
        QMenu::item:disabled {
            color: #94a3b8;
        }
        QLabel#limitBadge {
            border-radius: 8px;
            background: #eaf2ff;
            color: #1d4ed8;
            padding: 4px 10px;
            font-weight: 700;
        }
        QLabel#limitBadge[full="true"] {
            background: #fff7ed;
            color: #c2410c;
        }
        QComboBox, QTableWidget {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 4px;
        }
        QComboBox {
            padding: 0 24px 0 6px;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 22px;
            border: none;
            background: transparent;
            padding-right: 1px;
        }
        QComboBox::down-arrow {
            image: url(:/combo_arrow.svg);
            width: 18px;
            height: 18px;
        }
        QHeaderView::section {
            background: #f8fafc;
            border: 0;
            border-bottom: 1px solid #e5edf6;
            padding: 5px;
            color: #64748b;
            font-weight: 600;
        }
        QTableWidget {
            gridline-color: #edf2f7;
            alternate-background-color: #fbfdff;
        }
    )");
}

void MainWindow::updateSerialState(bool connected)
{
    m_connectButton->setIcon(connected ? m_connectIconOn : m_connectIconOff);
    m_connectButton->setEnabled(connected || m_portCombo->count() > 0);
    m_portCombo->setEnabled(!connected);
}

void MainWindow::setMode(int index)
{
    const bool firmwareMode = (index == 0);
    const bool debugMode = (index == 2);
    const bool parameterMode = (index == 1);
    if (m_leftPanel) {
        m_leftPanel->setVisible(debugMode);
    }
    if (m_plotPanel) {
        m_plotPanel->setVisible(debugMode);
    }
    if (m_firmwarePanel) {
        m_firmwarePanel->setVisible(firmwareMode);
    }
    if (m_parameterPanel) {
        m_parameterPanel->setVisible(parameterMode);
    }
    if (m_emptyPanel) {
        m_emptyPanel->setVisible(!firmwareMode && !parameterMode && !debugMode);
    }
}
