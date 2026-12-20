#include "mainwindow.h"
#include "channelwidgets.h"

#include "styledmessagedialog.h"

#include <QFrame>
#include <QGridLayout>
#include <QIODevice>
#include <QSignalBlocker>
#include <QSerialPortInfo>
#include <QTimer>

namespace {
constexpr quint16 Stm32VendorId = 0x0483;
constexpr quint16 Stm32CdcProductId = 0x5740;

QFrame *makeCard(QWidget *parent = nullptr)
{
    auto *card = new QFrame(parent);
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}
}
QWidget *MainWindow::createSerialPanel()
{
    auto *card = makeCard(m_topReserve);
    card->setObjectName("serialPanel");
    auto *layout = new QGridLayout(card);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setHorizontalSpacing(8);
    layout->setVerticalSpacing(8);

    m_portCombo = ChannelUi::combo("portCombo", card);
    m_portCombo->setMinimumWidth(160);
    m_portCombo->setMaximumWidth(180);
    m_portCombo->setMinimumHeight(22);
    m_portCombo->setMaximumHeight(22);
    m_connectButton = new QPushButton(card);
    m_connectButton->setProperty("iconConnect", true);
    m_connectButton->setCursor(Qt::PointingHandCursor);
    m_connectButton->setFlat(true);
    m_connectButton->setIcon(m_connectIconOff);
    m_connectButton->setIconSize(QSize(22, 22));
    m_connectButton->setMinimumSize(22, 22);
    m_connectButton->setMaximumSize(22, 22);

    layout->addWidget(m_portCombo, 0, 0, Qt::AlignVCenter);
    layout->addWidget(m_connectButton, 0, 1, Qt::AlignVCenter);

    connect(m_portCombo, &QComboBox::currentIndexChanged, this, [this]() {
        m_connectButton->setEnabled(!m_portCombo->currentData().toString().isEmpty());
    });
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::toggleSerial);

    return card;
}

bool MainWindow::checkRunConditions(quint64 generation, quint64 epoch)
{
    if (!m_sweepDisablePending && !m_serialCloseInProgress && m_serialConnectionEstablished && !m_firmwareUploadActive
        && m_device.generation() == generation && m_device.statusEpoch() == epoch
        && m_device.mode() == 0 && m_device.error() == 0 && m_device.confirmIdle()
        && (!m_runGuard || m_runGuard()))
        return true;
    if (!m_runGuard)
        StyledMessageDialog::warning(this, tr("已取消启动"),
            tr("未能确认设备已停机且无故障。请检查通信和故障状态，再重试。"));
    return false;
}

void MainWindow::refreshPorts()
{
    if (m_firmwareUploadActive || m_demo) {
        return;
    }

    const QString current = m_portCombo ? m_portCombo->currentData().toString() : QString();
    QStringList texts;
    QStringList data;

    const auto ports = QSerialPortInfo::availablePorts();
    for (const auto &port : ports) {
        if (!port.hasVendorIdentifier() || !port.hasProductIdentifier()) {
            continue;
        }
        if (port.vendorIdentifier() != Stm32VendorId || port.productIdentifier() != Stm32CdcProductId) {
            continue;
        }

        QString text = "Vector-" + port.portName().toUpper();
        texts.append(text);
        data.append(port.portName());
    }

    if (!m_serialCloseInProgress && m_serial->isOpen() && !data.contains(m_serial->portName())) {
        handleUnexpectedSerialDisconnect();
    }

    if (texts.isEmpty()) {
        texts.append("No device detected");
        data.append(QString());
    }

    texts.append(tr("离线演示"));
    data.append("demo");

    bool changed = (m_portCombo->count() != texts.size());
    if (!changed) {
        for (int i = 0; i < texts.size(); ++i) {
            if (m_portCombo->itemText(i) != texts.at(i) ||
                m_portCombo->itemData(i).toString() != data.at(i)) {
                changed = true;
                break;
            }
        }
    }

    if (changed) {
        m_portCombo->hidePopup();
        const QSignalBlocker blocker(m_portCombo);
        m_portCombo->clear();
        for (int i = 0; i < texts.size(); ++i) {
            m_portCombo->addItem(texts.at(i), data.at(i));
        }

        const int index = m_portCombo->findData(current);
        if (index >= 0) {
            m_portCombo->setCurrentIndex(index);
        }
    }

    m_connectButton->setEnabled(m_serial->isOpen() || !m_portCombo->currentData().toString().isEmpty());
}

void MainWindow::startDemo()
{
    Q_ASSERT(!m_serial->isOpen() && m_device.isOpen());
    m_demo = true;
    m_portScanTimer->stop();
    setWindowTitle(tr("Vector Link · 离线演示（模拟数据）"));
    m_portCombo->clear();
    m_portCombo->addItem(tr("离线演示 · 模拟数据"), "demo");
    updateSerialState(true);
    m_connectButton->setToolTip(tr("退出离线演示"));
    m_statusPollTimer->start();
    selectNavigationMode(2);
    queryWaveCapabilities();
    m_waveSelectionOrder = {"ia", "ib", "ic", "speed external", "speed ref", "pos m external"};
    m_waveChannelLimitSpin->setValue(6);
    for (const auto &axis : std::as_const(m_axes)) {
        for (auto *action : axis.actions) {
            const QSignalBlocker guard(action);
            action->setChecked(m_waveSelectionOrder.contains(action->data().toString()));
        }
    }
    updateChannelAvailability();
    startWaveStreaming();
}

void MainWindow::toggleSerial()
{
    if (m_serialCloseInProgress || m_firmwareUploadActive || m_device.exchangeActive())
        return;
    if (m_demo || (!m_serial->isOpen() && m_portCombo->currentData().toString() == "demo")) {
        if (m_aiBusy) return;
        saveAppSettings();
        emit switchDeviceRequested();
        return;
    }
    if (m_serial->isOpen()) {
        closeSerialPort(true, true);
        m_serialDisconnectWarningShown = false;
        return;
    }

    if (m_portCombo->currentData().toString().isEmpty()) {
        StyledMessageDialog::information(this,
                                 tr("连接提示"),
                                 tr("未检测到设备，请连接设备后重试。"));
        return;
    }

    m_serial->setPortName(m_portCombo->currentData().toString());
    m_serial->setBaudRate(QSerialPort::Baud115200);
    m_serial->setDataBits(QSerialPort::Data8);
    m_serial->setParity(QSerialPort::NoParity);
    m_serial->setStopBits(QSerialPort::OneStop);
    m_serial->setFlowControl(QSerialPort::NoFlowControl);

    if (!m_serial->open(QIODevice::ReadWrite)) {
        StyledMessageDialog::warning(this,
                             tr("连接提示"),
                             tr("未能连接设备，请检查 USB 连接后重试。"));
        updateSerialState(false);
        return;
    }

    m_serial->setDataTerminalReady(true);
    m_serial->setRequestToSend(true);

    m_expectedSerialClose = false;
    m_serialDisconnectWarningShown = false;
    m_device.resetTransport();
    finishDeviceConnection();
    if (m_serialConnectionEstablished && m_debugPanelsInitialized) {
        queryWaveCapabilities();
    }
}

void MainWindow::finishDeviceConnection()
{
    updateSerialState(true);
    const auto generation = m_device.generation();
    const bool complete = readDeviceParameters(true);
    if (!m_serialConnectionEstablished || !m_device.available() || generation != m_device.generation())
        return;
    if (!complete)
        m_connectButton->setToolTip(tr("断开连接（自动读取失败，界面参数未更新，请手动读取）"));
    m_device.readDeviceStatus();
    if (m_statusPollTimer)
        m_statusPollTimer->start();
}

void MainWindow::handleSerialError(QSerialPort::SerialPortError error)
{
    if (error == QSerialPort::NoError ||
        error == QSerialPort::TimeoutError ||
        error == QSerialPort::NotOpenError ||
        m_firmwareUploadActive ||
        m_expectedSerialClose) {
        return;
    }

    const auto generation = m_device.generation();
    QTimer::singleShot(0, this, [this, generation]() {
        if (generation == m_device.generation() && !m_serialCloseInProgress && m_serialConnectionEstablished)
            handleUnexpectedSerialDisconnect();
    });
}

void MainWindow::updateSerialState(bool connected)
{
    if (!connected)
        m_defaultsPendingSave = false;
    m_serialConnectionEstablished = connected;
    m_connectButton->setToolTip(connected ? tr("断开连接") : tr("连接设备"));
    m_connectButton->setIcon(connected ? m_connectIconOn : m_connectIconOff);
    m_connectButton->setEnabled(connected || !m_portCombo->currentData().toString().isEmpty());
    m_portCombo->setEnabled(!connected);
    updateDebugRunStopState();
    updateWaveControlStates();
    refreshFirmwareUiState();
}

void MainWindow::closeSerialPort(bool expectedClose, bool requestMotorDisable)
{
    if (m_serialCloseInProgress || m_demo) {
        return;
    }
    m_serialCloseInProgress = true;
    const bool wasConnected = m_serialConnectionEstablished || (m_serial && m_serial->isOpen());
    m_expectedSerialClose = expectedClose;
    if (m_statusPollTimer)
        m_statusPollTimer->stop();
    using Stop = DeviceSession::StopResult;
    const bool verifyStop = requestMotorDisable && wasConnected && !m_firmwareUploadActive;
    const auto result = verifyStop ? m_device.stopForDisconnect() : Stop::ModeUnknown;
    stopWaveStreaming(m_serial && m_serial->isOpen());
    if (m_serial->isOpen()) {
        m_serial->setDataTerminalReady(false);
        m_serial->setRequestToSend(false);
        m_serial->clear();
        m_serial->close();
    }
    m_device.resetTransport();
    m_device.applyDeviceStatus(0, 0);
    if (wasConnected || !expectedClose) {
        resetCurrentSpeedSetpoints(false);
    }
    if (m_sweepRunning) {
        m_sweepRunning = false;
        resetSweepUi(false, QStringLiteral("设备连接已断开，扫频中止"));
    }
    updateSerialState(false);
    if (m_waveTemperatureBar) {
        m_waveTemperatureBar->setAvailable(false);
    }

    if (expectedClose) {
        QTimer::singleShot(0, this, [this]() {
            m_expectedSerialClose = false;
        });
    } else {
        m_expectedSerialClose = false;
    }
    m_serialCloseInProgress = false;
    if (verifyStop && result != Stop::Confirmed) {
        StyledMessageDialog::warning(this, tr("连接已断开"),
            result == Stop::ModeUnknown
                ? tr("未收到可靠的停机确认，电机可能仍在运行。请立即检查设备状态。")
                : tr("设备已确认停机，但未确认电流和速度给定已清零。再次启动前请检查给定值。"));
    } else if (verifyStop) {
        m_connectButton->setToolTip(tr("已确认停机并断开连接"));
    }
}

void MainWindow::handleUnexpectedSerialDisconnect()
{
    if (!m_serial->isOpen() && m_serialDisconnectWarningShown) {
        return;
    }

    closeSerialPort(false);

    if (m_serialDisconnectWarningShown) {
        return;
    }

    m_serialDisconnectWarningShown = true;
    QTimer::singleShot(0, this, [this]() {
        StyledMessageDialog::warning(this,
                             tr("设备连接已断开"),
                             tr("USB 连接意外中断，无法确认电机已停机。请检查设备状态和 USB 连接。"));
    });
}
