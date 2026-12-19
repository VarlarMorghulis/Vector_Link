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

    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::toggleSerial);

    return card;
}

void MainWindow::refreshPorts()
{
    if (m_firmwareUploadActive) {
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

    if (m_serial->isOpen() && !data.contains(m_serial->portName())) {
        handleUnexpectedSerialDisconnect();
    }

    if (texts.isEmpty()) {
        texts.append("No device detected");
        data.append(QString());
    }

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

    m_connectButton->setEnabled(!m_serial->isOpen() && !m_portCombo->currentData().toString().isEmpty());
    if (m_serial->isOpen()) {
        m_connectButton->setEnabled(true);
    }
}

void MainWindow::toggleSerial()
{
    if (m_serial->isOpen()) {
        closeSerialPort(true, true);
        m_serialDisconnectWarningShown = false;
        return;
    }

    if (m_portCombo->currentData().toString().isEmpty()) {
        StyledMessageDialog::information(this,
                                 QString::fromUtf8("\xE8\xBF\x9E\xE6\x8E\xA5\xE6\x8F\x90\xE7\xA4\xBA"),
                                 QString::fromUtf8("\xE6\x9C\xAA\xE6\xA3\x80\xE6\xB5\x8B\xE5\x88\xB0\xE8\xAE\xBE\xE5\xA4\x87\xEF\xBC\x8C\xE8\xAF\xB7\xE8\xBF\x9E\xE6\x8E\xA5\xE8\xAE\xBE\xE5\xA4\x87\xE5\x90\x8E\xE9\x87\x8D\xE8\xAF\x95\xE3\x80\x82"));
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
                             QString::fromUtf8("\xE8\xBF\x9E\xE6\x8E\xA5\xE6\x8F\x90\xE7\xA4\xBA"),
                             QString::fromUtf8("\xE6\x9C\xAA\xE8\x83\xBD\xE8\xBF\x9E\xE6\x8E\xA5\xE8\xAE\xBE\xE5\xA4\x87\xEF\xBC\x8C\xE8\xAF\xB7\xE6\xA3\x80\xE6\x9F\xA5 USB \xE8\xBF\x9E\xE6\x8E\xA5\xE5\x90\x8E\xE9\x87\x8D\xE8\xAF\x95\xE3\x80\x82"));
        updateSerialState(false);
        return;
    }

    m_serial->setDataTerminalReady(true);
    m_serial->setRequestToSend(true);

    m_expectedSerialClose = false;
    m_serialDisconnectWarningShown = false;
    m_device.resetTransport();
    updateSerialState(true);
    syncParameterFromDevice(0x0117, QStringLiteral("current output limit"));
    syncParameterFromDevice(0x011B, QStringLiteral("speed output limit"));
    m_device.readDeviceStatus();
    if (m_statusPollTimer) {
        m_statusPollTimer->start();
    }
    if (m_debugPanelsInitialized) {
        queryWaveCapabilities();
    }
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

    if (error == QSerialPort::ResourceError ||
        error == QSerialPort::DeviceNotFoundError ||
        error == QSerialPort::PermissionError) {
        QTimer::singleShot(0, this, [this]() {
            handleUnexpectedSerialDisconnect();
        });
        return;
    }

    QTimer::singleShot(0, this, [this]() {
        handleUnexpectedSerialDisconnect();
    });
}

void MainWindow::updateSerialState(bool connected)
{
    m_serialConnectionEstablished = connected;
    m_connectButton->setIcon(connected ? m_connectIconOn : m_connectIconOff);
    m_connectButton->setEnabled(connected || !m_portCombo->currentData().toString().isEmpty());
    m_portCombo->setEnabled(!connected);
    updateDebugRunStopState();
    updateWaveControlStates();
    refreshFirmwareUiState();
}

void MainWindow::closeSerialPort(bool expectedClose, bool requestMotorDisable)
{
    if (m_serialCloseInProgress) {
        return;
    }
    m_serialCloseInProgress = true;
    const bool wasConnected = m_serialConnectionEstablished || (m_serial && m_serial->isOpen());
    m_expectedSerialClose = expectedClose;
    if (requestMotorDisable &&
        m_serialConnectionEstablished &&
        m_serial &&
        m_serial->isOpen() &&
        !m_firmwareUploadActive) {
        float confirmedMode = 0.0f;
        (void)m_device.sendParameterWriteConfirmed(0x0000, 0.0f, &confirmedMode);
        if (m_serial->isOpen()) {
            m_device.sendParameterWrite(0x0135, 0.0f);
            m_device.sendParameterWrite(0x0129, 0.0f);
            m_serial->flush();
        }
    }
    stopWaveStreaming(m_serial && m_serial->isOpen());
    if (m_serial->isOpen()) {
        m_serial->setDataTerminalReady(false);
        m_serial->setRequestToSend(false);
        m_serial->clear();
        m_serial->close();
    }
    if (m_statusPollTimer) {
        m_statusPollTimer->stop();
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
                             QString::fromUtf8("\xE8\xAE\xBE\xE5\xA4\x87\xE8\xBF\x9E\xE6\x8E\xA5\xE5\xB7\xB2\xE6\x96\xAD\xE5\xBC\x80"),
                             QString::fromUtf8("\xE6\xA3\x80\xE6\xB5\x8B\xE5\x88\xB0\xE8\xAE\xBE\xE5\xA4\x87\xE6\x96\xAD\xE5\xBC\x80\xEF\xBC\x8C\xE8\xAF\xB7\xE6\xA3\x80\xE6\x9F\xA5 USB \xE8\xBF\x9E\xE6\x8E\xA5\xE5\x90\x8E\xE9\x87\x8D\xE6\x96\xB0\xE8\xBF\x9E\xE6\x8E\xA5\xE3\x80\x82"));
    });
}
