#include "mainwindow.h"
#include "channelwidgets.h"
#include "parameter_catalog.h"

#include "styledmessagedialog.h"

#include <QFrame>
#include <QGridLayout>
#include <QIODevice>
#include <QSignalBlocker>
#include <QSerialPortInfo>
#include <QTimer>
#include <cmath>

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

QString MainWindow::startFaultText(int fault)
{
    const auto name = topFaultText(static_cast<DebugFault>(fault));
    return name.isEmpty() ? tr("设备报告未知故障（代码 %1）。").arg(fault)
                          : tr("设备报告%1（故障码 %2）。").arg(name).arg(fault);
}

QString MainWindow::startReplyText(DeviceSession::Reply reply)
{
    using Reply = DeviceSession::Reply;
    switch (reply) {
    case Reply::SendFailed: return tr("指令发送失败，请检查 USB 连接。");
    case Reply::NoResponse: return tr("未收到有效应答，请检查 USB 连接。");
    case Reply::CrcError: return tr("设备校验指令失败。");
    case Reply::BadFrame: return tr("设备收到的指令格式有误。");
    case Reply::UnknownOp: return tr("当前固件不支持此指令。");
    case Reply::UnknownParam: return tr("当前固件不支持此参数。");
    case Reply::TypeError: return tr("参数类型错误。");
    case Reply::OutOfRange: return tr("设定值超出固件允许范围。");
    case Reply::WriteDenied: return tr("当前设备状态不允许写入。");
    case Reply::Busy: return tr("设备忙，未接受本次指令。");
    case Reply::PayloadTooLong: return tr("指令数据过长。");
    case Reply::Ok: return tr("设备回读值与设定值不一致。");
    }
    return tr("设备拒绝指令（状态码 %1）。").arg(int(reply));
}

QString MainWindow::startFieldName(quint16 id)
{
    if (id == VectorLinkParameters::OnBoardEncoderEnable) return tr("板载编码器开关");
    if (id == VectorLinkParameters::ExternalEncoderEnable) return tr("外接编码器开关");
    for (const auto &d : VectorLinkParameters::all())
        if (d.id == id) return QString::fromUtf8(d.name);
    return tr("参数 0x%1").arg(id, 4, 16, QLatin1Char('0'));
}

QString MainWindow::startStateError(quint64 connection, quint64 epoch) const
{
    if (m_firmwareUploadActive) return tr("正在刷写固件，请等待刷写完成。");
    if (m_serialCloseInProgress || !m_serialConnectionEstablished || !m_device.isOpen()
        || m_device.generation() != connection)
        return tr("设备连接已断开或切换，请重新确认连接。");
    if (m_device.error()) return startFaultText(m_device.error());
    if (m_sweepDisablePending) return tr("扫频正在停止，请等待电机释放。");
    if (m_device.mode() != 0) {
        const auto name = topDisplayModeText(static_cast<DebugDisplayMode>(m_device.mode()));
        return tr("设备仍处于%1，请先停机。").arg(name.isEmpty() ? tr("模式 %1").arg(m_device.mode()) : name);
    }
    if (m_device.statusEpoch() != epoch) return tr("启动准备期间设备状态发生变化，请核对后再启动。");
    return {};
}

bool MainWindow::checkRunConditions(quint64 generation, quint64 epoch)
{
    DeviceSession::IdleCheck check;
    if (startStateError(generation, epoch).isEmpty() && m_device.confirmIdle(&check) && (!m_runGuard || m_runGuard()))
        return true;
    if (!m_runGuard && !m_serialDisconnectWarningShown) {
        auto reason = startStateError(generation, epoch);
        if (reason.isEmpty()) {
            if (check.fault) reason = startFaultText(check.fault);
            else if (check.mode) reason = tr("设备仍处于模式 %1，请先停机。").arg(check.mode);
            else if (check.reply != DeviceSession::Reply::Ok)
                reason = tr("读取设备状态失败。%1").arg(startReplyText(check.reply));
            else reason = tr("设备返回的模式或故障码无效。");
        }
        StyledMessageDialog::warning(this, tr("启动已取消"), reason);
    }
    return false;
}

QString MainWindow::startMotorMode(int targetMode, quint64 connection, bool forSweep)
{
    using Reply = DeviceSession::Reply;
    Reply reply;
    float confirmed = 0;
    const bool accepted = m_device.writeModeCommand(targetMode, &confirmed, &reply);
    if (accepted && confirmed == targetMode && !m_device.error() && m_device.mode() == targetMode)
        return {};

    // Stop immediately. A stop ACK can replace the mode and a later event can clear the fault.
    const int mode = m_device.mode();
    int fault = m_device.error();
    const auto sameDevice = [&] { return m_device.generation() == connection && m_device.isOpen(); };
    const bool stopped = sameDevice() && m_device.writeModeCommand(0) && m_device.mode() == 0;
    if (!forSweep && (targetMode == 1 || targetMode == 2))
        resetCurrentSpeedSetpoints(sameDevice());
    if (!fault && sameDevice()) fault = m_device.error();
    // A mode NACK may arrive before the fault event. Never delay a stop to read diagnostics.
    if (!fault && stopped && sameDevice() && reply != Reply::NoResponse && reply != Reply::SendFailed) {
        float code = 0;
        if (m_device.readParameterValue(VectorLinkParameters::Error, &code) && sameDevice()
            && code > 0 && code <= 255 && std::trunc(code) == code)
            fault = int(code);
        if (!fault && sameDevice()) fault = m_device.error();
    }

    QString cause;
    if (fault)
        cause = startFaultText(fault);
    else if (!sameDevice())
        cause = tr("启动时设备连接已断开或切换。");
    else if (reply == Reply::WriteDenied && (targetMode == 1 || targetMode == 2))
        cause = tr("有感控制未检测到已启用的主编码器。");
    else if (reply == Reply::WriteDenied && targetMode != 4)
        cause = tr("此模式需要启用主编码器并关闭无感控制。");
    else if (reply == Reply::OutOfRange)
        cause = tr("固件不支持所选模式（模式 %1）。").arg(targetMode);
    else if (reply == Reply::Ok) {
        const auto reported = confirmed != targetMode ? confirmed : mode;
        cause = reported == 0 ? tr("设备返回失能状态，未上报故障码。")
                              : tr("设备返回模式 %1，与所选模式 %2 不符。").arg(reported).arg(targetMode);
    } else
        cause = startReplyText(reply);
    return cause + (stopped && sameDevice() && m_device.mode() == 0 ? tr("\n已确认停机。")
                       : tr("\n未确认停机，请立即检查设备状态。"));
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
