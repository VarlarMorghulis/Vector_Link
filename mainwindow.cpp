#include "mainwindow.h"

#include <QApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QMessageBox>
#include <QSerialPortInfo>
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
{
    setWindowTitle("Vector Link");
    setWindowIcon(QIcon(":/app_black.png"));
    resize(1440, 900);
    setMinimumSize(1180, 740);

    styleApp();

    auto *central = new QWidget(this);
    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(12);

    root->addWidget(createRail());
    root->addWidget(createLeftPanel());
    root->addWidget(createPlotPanel(), 1);

    setCentralWidget(central);

    connect(m_serial, &QSerialPort::errorOccurred, this, &MainWindow::handleSerialError);
    refreshPorts();
    updateSerialState(false);
    updateChannelAvailability();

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
    rail->setFixedWidth(58);

    auto *layout = new QVBoxLayout(rail);
    layout->setContentsMargins(7, 10, 7, 10);
    layout->setSpacing(8);

    const QStringList modes = {"总览", "调试", "参数", "校准"};
    for (int i = 0; i < modes.size(); ++i) {
        auto *button = makeModeButton(modes.at(i), i == 0);
        m_modeButtons.append(button);
        layout->addWidget(button);

        connect(button, &QPushButton::clicked, this, [this, button]() {
            for (auto *modeButton : m_modeButtons) {
                modeButton->setProperty("active", modeButton == button);
                modeButton->style()->unpolish(modeButton);
                modeButton->style()->polish(modeButton);
            }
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

    layout->addWidget(createSerialPanel());
    layout->addWidget(createControlCard());
    layout->addWidget(createParameterTable(), 1);

    return panel;
}

QWidget *MainWindow::createPlotPanel()
{
    auto *panel = new QWidget;
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    auto *topBar = new QFrame;
    topBar->setObjectName("plotTopBar");
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(14, 10, 14, 10);
    topLayout->setSpacing(10);

    auto *title = new QLabel("波形");
    title->setObjectName("sectionTitle");
    m_totalChannelsLabel = new QLabel("5/5");
    m_totalChannelsLabel->setObjectName("limitBadge");

    topLayout->addWidget(title);
    topLayout->addStretch();
    topLayout->addWidget(m_totalChannelsLabel);
    layout->addWidget(topBar);

    m_axes.append(createAxis("Axis 0",
                             "A",
                             {{"ia", "ia", QColor("#2563eb")},
                              {"ib", "ib", QColor("#16a34a")},
                              {"ic", "ic", QColor("#f97316")},
                              {"id", "id", QColor("#7c3aed")},
                              {"iq", "iq", QColor("#dc2626")},
                              {"i_set", "i_set", QColor("#0891b2")}},
                             {"ia", "ib", "ic"}));
    m_axes.append(createAxis("Axis 1",
                             "rpm",
                             {{"speed1", "speed1", QColor("#2563eb")},
                              {"speed2", "speed2", QColor("#16a34a")},
                              {"speed_set", "speed_set", QColor("#dc2626")}},
                             {"speed1"}));
    m_axes.append(createAxis("Axis 2",
                             "rad",
                             {{"pos1", "pos1", QColor("#7c3aed")},
                              {"pos2", "pos2", QColor("#f97316")},
                              {"pos_set", "pos_set", QColor("#0891b2")}},
                             {"pos1"}));

    for (const auto &axis : std::as_const(m_axes)) {
        auto *wrap = new QWidget;
        auto *axisLayout = new QVBoxLayout(wrap);
        axisLayout->setContentsMargins(0, 0, 0, 0);
        axisLayout->setSpacing(6);
        axisLayout->addWidget(axis.selector, 0, Qt::AlignLeft);
        axisLayout->addWidget(axis.plot, 1);
        layout->addWidget(wrap, 1);
    }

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
    auto *layout = new QGridLayout(card);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);

    auto *title = new QLabel("连接");
    title->setObjectName("sectionTitle");
    m_statusLabel = new QLabel("未连接");
    m_statusLabel->setObjectName("statusLabel");
    layout->addWidget(title, 0, 0);
    layout->addWidget(m_statusLabel, 0, 1, Qt::AlignRight);

    m_portCombo = new QComboBox;
    auto *refresh = makeButton("刷新");
    m_connectButton = makeButton("连接", true);

    layout->addWidget(m_portCombo, 1, 0, 1, 2);
    layout->addWidget(refresh, 2, 0);
    layout->addWidget(m_connectButton, 2, 1);

    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshPorts);
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::toggleSerial);

    return card;
}

QPushButton *MainWindow::makeModeButton(const QString &text, bool active)
{
    auto *button = new QPushButton(text);
    button->setProperty("modeButton", true);
    button->setProperty("active", active);
    button->setCursor(Qt::PointingHandCursor);
    button->setMinimumHeight(44);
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

    axis.menu = new QMenu(axis.selector);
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

        QString text = port.portName();
        if (!port.description().isEmpty()) {
            text += "  " + port.description();
        }
        text += QString("  [%1:%2]")
                    .arg(port.vendorIdentifier(), 4, 16, QLatin1Char('0'))
                    .arg(port.productIdentifier(), 4, 16, QLatin1Char('0'))
                    .toUpper();
        m_portCombo->addItem(text, port.portName());
    }

    if (m_portCombo->count() == 0) {
        m_portCombo->addItem("未检测到 STM32 CDC 设备  [0483:5740]", QString());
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
        QMessageBox::information(this, "连接", "没有可用串口。");
        return;
    }

    m_serial->setPortName(m_portCombo->currentData().toString());
    m_serial->setBaudRate(QSerialPort::Baud115200);
    m_serial->setDataBits(QSerialPort::Data8);
    m_serial->setParity(QSerialPort::NoParity);
    m_serial->setStopBits(QSerialPort::OneStop);
    m_serial->setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serial->open(QIODevice::ReadWrite)) {
        QMessageBox::warning(this, "连接", m_serial->errorString());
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
    if (m_totalChannelsLabel) {
        m_totalChannelsLabel->setText(QString("%1/%2").arg(total).arg(MaxWaveChannels));
        m_totalChannelsLabel->setProperty("full", total >= MaxWaveChannels);
        m_totalChannelsLabel->style()->unpolish(m_totalChannelsLabel);
        m_totalChannelsLabel->style()->polish(m_totalChannelsLabel);
    }

    for (const auto &axis : m_axes) {
        int axisCount = 0;
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++axisCount;
            }
            action->setEnabled(action->isChecked() || total < MaxWaveChannels);
        }

        if (axis.selector && axis.plot) {
            axis.selector->setText(QString("%1  %2/%3  ·  Total %4/%5")
                                       .arg(axis.plot->windowTitle())
                                       .arg(axisCount)
                                       .arg(axis.actions.size())
                                       .arg(total)
                                       .arg(MaxWaveChannels));
        }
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
        #rail, #leftPanel, #plotTopBar, #card {
            background: #ffffff;
            border: 1px solid #dce5f1;
            border-radius: 8px;
        }
        #sectionTitle {
            font-size: 14px;
            font-weight: 700;
            color: #111827;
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
            border-radius: 8px;
            background: transparent;
            padding: 4px;
            font-size: 11px;
        }
        QPushButton[modeButton="true"][active="true"] {
            background: #eaf2ff;
            color: #1d4ed8;
            font-weight: 700;
        }
        QToolButton#axisSelector {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 5px 10px;
            color: #334155;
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
        QLabel#statusLabel {
            color: #64748b;
            font-weight: 600;
        }
        QLabel#statusLabel[connected="true"] {
            color: #16a34a;
        }
        QComboBox, QTableWidget {
            border: 1px solid #d7e0ec;
            border-radius: 7px;
            background: #ffffff;
            padding: 4px;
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
    m_statusLabel->setText(connected ? "已连接" : "未连接");
    m_statusLabel->setProperty("connected", connected);
    m_statusLabel->style()->unpolish(m_statusLabel);
    m_statusLabel->style()->polish(m_statusLabel);

    m_connectButton->setText(connected ? "断开" : "连接");
    m_connectButton->setEnabled(connected || m_portCombo->count() > 0);
    m_portCombo->setEnabled(!connected);
}
