#include "firmwareupdater.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QMap>
#include <QSerialPortInfo>
#include <QThread>

namespace {
constexpr quint8 Sof0 = 0xA5;
constexpr quint8 Sof1 = 0x5A;
constexpr quint8 HeaderField = 0x18;
constexpr quint8 TypeFwUpdate = 0x50;
constexpr quint8 FlagAckReq = 0x08;
constexpr quint8 FrameAck = 0x00;
constexpr quint8 FlagResp = 0x04;
constexpr quint8 FlagError = 0x02;

constexpr quint8 OpFwHello = 0x30;
constexpr quint8 OpFwBegin = 0x31;
constexpr quint8 OpFwData = 0x32;
constexpr quint8 OpFwEnd = 0x33;
constexpr quint8 OpFwReboot = 0x34;
constexpr quint8 OpFwAbort = 0x35;
constexpr quint8 OpFwEnterBoot = 0x36;

constexpr quint32 AppBase = 0x08005000;
constexpr quint32 AppImageEnd = 0x0801D7E0;
constexpr int DataChunkSize = 48;
constexpr quint16 Stm32VendorId = 0x0483;
constexpr quint16 Stm32CdcProductId = 0x5740;

int hexValue(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

bool parseHexByte(const QByteArray &line, int pos, quint8 *value)
{
    if (pos + 1 >= line.size()) {
        return false;
    }
    const int hi = hexValue(line.at(pos));
    const int lo = hexValue(line.at(pos + 1));
    if (hi < 0 || lo < 0) {
        return false;
    }
    *value = quint8((hi << 4) | lo);
    return true;
}

void waitWithEvents(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        QThread::msleep(20);
        QCoreApplication::processEvents();
    }
}

bool portExists(const QString &portName)
{
    if (portName.isEmpty()) {
        return false;
    }
    const auto ports = QSerialPortInfo::availablePorts();
    for (const auto &port : ports) {
        if (port.portName() == portName) {
            return true;
        }
    }
    return false;
}

bool waitForPortCycle(const QString &portName, int disappearMs, int reappearMs, bool *sawDisappear = nullptr)
{
    QElapsedTimer timer;
    bool disappeared = !portExists(portName);
    if (sawDisappear) {
        *sawDisappear = disappeared;
    }

    timer.start();
    while (!disappeared && timer.elapsed() < disappearMs) {
        waitWithEvents(50);
        disappeared = !portExists(portName);
        if (disappeared && sawDisappear) {
            *sawDisappear = true;
        }
    }

    timer.restart();
    while (disappeared && timer.elapsed() < reappearMs) {
        waitWithEvents(50);
        if (portExists(portName)) {
            waitWithEvents(900);
            return true;
        }
    }

    waitWithEvents(900);
    return !disappeared;
}

bool isDisconnectError(QSerialPort::SerialPortError error)
{
    return error == QSerialPort::ResourceError ||
           error == QSerialPort::DeviceNotFoundError ||
           error == QSerialPort::PermissionError;
}
}

FirmwareUpdater::FirmwareUpdater(QSerialPort *serial, QObject *parent)
    : QObject(parent)
    , m_serial(serial)
{
    m_presenceCheckTimer.invalidate();
}

bool FirmwareUpdater::inspectHexFile(const QString &path, FirmwareImageInfo *info, QString *errorMessage)
{
    FirmwareImage image;
    if (!parseHexFile(path, &image, errorMessage)) {
        return false;
    }
    if (info) {
        info->baseAddress = image.baseAddress;
        info->maxImageBytes = AppImageEnd - AppBase;
        info->imageBytes = quint32(image.data.size());
        info->crc32 = image.crc32;
        info->initialSp = image.initialSp;
        info->resetHandler = image.resetHandler;
    }
    return true;
}

bool FirmwareUpdater::uploadHexFile(const QString &path, QString *errorMessage)
{
    FirmwareImage image;
    m_cancelled = false;
    if (!parseHexFile(path, &image, errorMessage)) {
        return false;
    }
    if (!m_serial || !m_serial->isOpen()) {
        if (errorMessage) {
            *errorMessage = "Serial port is not connected.";
        }
        return false;
    }

    const QString originalPort = m_serial->portName();
    emit progressChanged(1, "Entering bootloader, USB reconnect is normal");
    const bool enterAcked = requestBootloaderEntry();
    m_serial->flush();
    waitWithEvents(200);
    m_serial->close();
    Q_UNUSED(enterAcked);
    bool sawBootDisconnect = false;
    if (!waitForPortCycle(originalPort, 2500, 6500, &sawBootDisconnect)) {
        if (errorMessage) {
            *errorMessage = sawBootDisconnect ? "USB device disconnected while entering bootloader."
                                              : "Device did not re-enumerate as bootloader.";
        }
        return false;
    }

    emit progressChanged(3, "Waiting for bootloader USB");
    if (!reconnectDevice(originalPort, errorMessage)) {
        return false;
    }
    m_rxBuffer.clear();
    if (!sendCommand(OpFwHello, QByteArray(), errorMessage, 1500, 8)) {
        return false;
    }

    QByteArray begin;
    appendU32(&begin, quint32(image.data.size()));
    appendU32(&begin, image.crc32);
    appendU32(&begin, image.baseAddress);
    emit progressChanged(5, "Erasing application");
    if (!sendCommand(OpFwBegin, begin, errorMessage, 5000, 1)) {
        return false;
    }

    const int total = image.data.size();
    for (int offset = 0; offset < total; offset += DataChunkSize) {
        if (m_cancelled) {
            sendCommand(OpFwAbort, QByteArray(), nullptr, 500, 1);
            if (errorMessage) {
                *errorMessage = "Firmware upload cancelled.";
            }
            return false;
        }

        QByteArray payload;
        appendU32(&payload, quint32(offset));
        QByteArray chunk = image.data.mid(offset, DataChunkSize);
        while ((chunk.size() % 8) != 0) {
            chunk.append(char(0xFF));
        }
        payload.append(chunk);

        if (!deviceStillPresent()) {
            if (errorMessage) {
                *errorMessage = "USB device disconnected during firmware upload.";
            }
            if (m_serial && m_serial->isOpen()) {
                m_serial->close();
            }
            return false;
        }

        if (!sendCommand(OpFwData, payload, errorMessage, 1500, 3)) {
            return false;
        }

        const int percent = 5 + int((qint64(qMin(offset + DataChunkSize, total)) * 90) / qMax(total, 1));
        emit progressChanged(percent, "Uploading firmware");
    }

    emit progressChanged(96, "Verifying firmware");
    if (!sendCommand(OpFwEnd, QByteArray(), errorMessage, 5000, 1)) {
        return false;
    }

    emit progressChanged(98, "Rebooting device");
    sendCommand(OpFwReboot, QByteArray(), nullptr, 500, 1);
    m_serial->flush();
    waitWithEvents(200);
    m_serial->close();

    emit progressChanged(99, "Reconnecting device");
    if (!waitForPortCycle(originalPort, 2500, 6500)) {
        if (errorMessage) {
            *errorMessage = "Firmware upload completed, but the application device did not reconnect.";
        }
        return false;
    }
    if (!reconnectDevice(originalPort, errorMessage)) {
        if (errorMessage) {
            *errorMessage = "Firmware upload completed, but the application device did not reconnect.";
        }
        return false;
    }

    emit progressChanged(100, "Upload done");
    return true;
}

void FirmwareUpdater::cancel()
{
    m_cancelled = true;
}

bool FirmwareUpdater::parseHexFile(const QString &path, FirmwareImage *image, QString *errorMessage)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorMessage) {
            *errorMessage = "Could not open firmware file.";
        }
        return false;
    }

    QMap<quint32, quint8> bytes;
    quint32 upper = 0;
    int lineNumber = 0;

    while (!file.atEnd()) {
        QByteArray line = file.readLine().trimmed();
        ++lineNumber;
        if (line.isEmpty()) {
            continue;
        }
        if (!line.startsWith(':') || line.size() < 11) {
            if (errorMessage) {
                *errorMessage = QString("Invalid HEX line %1.").arg(lineNumber);
            }
            return false;
        }

        quint8 count = 0;
        quint8 addrHi = 0;
        quint8 addrLo = 0;
        quint8 type = 0;
        if (!parseHexByte(line, 1, &count) ||
            !parseHexByte(line, 3, &addrHi) ||
            !parseHexByte(line, 5, &addrLo) ||
            !parseHexByte(line, 7, &type)) {
            if (errorMessage) {
                *errorMessage = QString("Invalid HEX line %1.").arg(lineNumber);
            }
            return false;
        }

        quint8 sum = count + addrHi + addrLo + type;
        QList<quint8> record;
        for (int i = 0; i < count; ++i) {
            quint8 value = 0;
            if (!parseHexByte(line, 9 + i * 2, &value)) {
                if (errorMessage) {
                    *errorMessage = QString("Invalid HEX data on line %1.").arg(lineNumber);
                }
                return false;
            }
            record.append(value);
            sum += value;
        }
        quint8 checksum = 0;
        if (!parseHexByte(line, 9 + count * 2, &checksum) || quint8(sum + checksum) != 0) {
            if (errorMessage) {
                *errorMessage = QString("HEX checksum failed on line %1.").arg(lineNumber);
            }
            return false;
        }

        const quint16 address = quint16((addrHi << 8) | addrLo);
        if (type == 0x00) {
            const quint32 absolute = upper + address;
            for (int i = 0; i < record.size(); ++i) {
                const quint32 addr = absolute + quint32(i);
                if (addr < AppBase || addr >= AppImageEnd) {
                    if (errorMessage) {
                        *errorMessage = QString("HEX address 0x%1 is outside app region.")
                                            .arg(addr, 8, 16, QLatin1Char('0'));
                    }
                    return false;
                }
                bytes.insert(addr, record.at(i));
            }
        } else if (type == 0x01) {
            break;
        } else if (type == 0x04 && record.size() == 2) {
            upper = quint32((record.at(0) << 8) | record.at(1)) << 16;
        }
    }

    if (bytes.isEmpty() || !bytes.contains(AppBase) || !bytes.contains(AppBase + 4)) {
        if (errorMessage) {
            *errorMessage = "Firmware HEX does not contain the relocated app vector table.";
        }
        return false;
    }

    const quint32 minAddr = bytes.firstKey();
    const quint32 maxAddr = bytes.lastKey();
    if (minAddr != AppBase) {
        if (errorMessage) {
            *errorMessage = "Firmware HEX must start at 0x08005000.";
        }
        return false;
    }

    QByteArray data;
    data.fill(char(0xFF), int(maxAddr - AppBase + 1));
    for (auto it = bytes.cbegin(); it != bytes.cend(); ++it) {
        data[int(it.key() - AppBase)] = char(it.value());
    }
    while ((data.size() % 8) != 0) {
        data.append(char(0xFF));
    }

    const quint32 msp = quint8(data[0]) | (quint32(quint8(data[1])) << 8) |
                        (quint32(quint8(data[2])) << 16) | (quint32(quint8(data[3])) << 24);
    const quint32 reset = quint8(data[4]) | (quint32(quint8(data[5])) << 8) |
                          (quint32(quint8(data[6])) << 16) | (quint32(quint8(data[7])) << 24);
    if (msp < 0x20000000U || msp >= 0x20008000U || reset < AppBase || reset >= AppImageEnd) {
        if (errorMessage) {
            *errorMessage = "Firmware vector table is invalid.";
        }
        return false;
    }

    image->baseAddress = AppBase;
    image->data = data;
    image->crc32 = crc32(data);
    image->initialSp = msp;
    image->resetHandler = reset;
    return true;
}

bool FirmwareUpdater::sendCommand(quint8 op,
                                  const QByteArray &payload,
                                  QString *errorMessage,
                                  int timeoutMs,
                                  int retries,
                                  bool ackReq)
{
    QString lastError;
    quint8 lastStatus = 0;

    auto trySend = [&](bool useAckReq, QString *attemptError, quint8 *attemptStatus) {
        if (!m_serial || !m_serial->isOpen() || isDisconnectError(m_serial->error()) || !deviceStillPresent()) {
            if (attemptError) {
                *attemptError = "USB device disconnected.";
            }
            return AckResult::Disconnected;
        }
        const quint8 seq = ++m_seq;
        const QByteArray frame = buildFrame(op, payload, useAckReq);
        const qint64 written = m_serial->write(frame);
        if (written != frame.size()) {
            if (attemptError) {
                *attemptError = "USB write failed.";
            }
            return deviceStillPresent() ? AckResult::Timeout : AckResult::Disconnected;
        }

        QElapsedTimer writeTimer;
        writeTimer.start();
        QElapsedTimer disconnectTimer;
        disconnectTimer.start();
        while (m_serial->bytesToWrite() > 0 && writeTimer.elapsed() < 150 && !m_cancelled) {
            const bool shouldCheckPhysicalPort = disconnectTimer.elapsed() >= 50;
            if (!m_serial->isOpen() ||
                isDisconnectError(m_serial->error()) ||
                (shouldCheckPhysicalPort && !deviceStillPresent())) {
                if (attemptError) {
                    *attemptError = "USB device disconnected.";
                }
                return AckResult::Disconnected;
            }
            if (shouldCheckPhysicalPort) {
                disconnectTimer.restart();
            }
            m_serial->flush();
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            QThread::msleep(1);
        }
        if (m_serial->bytesToWrite() > 0) {
            return AckResult::Timeout;
        }
        return waitForAck(seq, op, attemptError, timeoutMs, attemptStatus);
    };

    for (int attempt = 0; attempt < retries; ++attempt) {
        QString attemptError;
        quint8 attemptStatus = 0;
        AckResult result = trySend(ackReq, &attemptError, &attemptStatus);
        if (result == AckResult::Ok) {
            return true;
        }
        if (result == AckResult::Disconnected) {
            if (errorMessage) {
                *errorMessage = attemptError.isEmpty() ? QStringLiteral("USB device disconnected.") : attemptError;
            }
            if (m_serial && m_serial->isOpen()) {
                m_serial->close();
            }
            return false;
        }
        lastError = attemptError;
        lastStatus = attemptStatus;

        if (result == AckResult::ErrorStatus && attemptStatus == 0x02U) {
            attemptError.clear();
            attemptStatus = 0;
            result = trySend(!ackReq, &attemptError, &attemptStatus);
            if (result == AckResult::Ok) {
                return true;
            }
            if (!attemptError.isEmpty()) {
                lastError = attemptError;
            }
            if (attemptStatus != 0) {
                lastStatus = attemptStatus;
            }
        }
    }

    if (errorMessage) {
        *errorMessage = lastError.isEmpty()
                            ? QStringLiteral("Firmware command timed out.")
                            : lastError;
    }
    Q_UNUSED(lastStatus);
    return false;
}

QByteArray FirmwareUpdater::buildFrame(quint8 op, const QByteArray &payload, bool ackReq)
{
    QByteArray frame;
    frame.reserve(10 + payload.size());
    frame.append(char(Sof0));
    frame.append(char(Sof1));
    frame.append(char(HeaderField));
    frame.append(char(TypeFwUpdate | (ackReq ? FlagAckReq : 0)));
    frame.append(char(m_seq));
    frame.append(char(payload.size()));
    frame.append(char(op));
    frame.append(char(0));
    frame.append(payload);

    const quint16 crc = crc16Ccitt(frame.mid(2));
    frame.append(char(crc & 0xFF));
    frame.append(char(crc >> 8));
    return frame;
}

FirmwareUpdater::AckResult FirmwareUpdater::waitForAck(quint8 seq,
                                                       quint8 op,
                                                       QString *errorMessage,
                                                       int timeoutMs,
                                                       quint8 *statusCode)
{
    QElapsedTimer timer;
    timer.start();
    QElapsedTimer disconnectTimer;
    disconnectTimer.start();

    while (timer.elapsed() < timeoutMs && !m_cancelled) {
        const bool shouldCheckPhysicalPort = disconnectTimer.elapsed() >= 100;
        if (!m_serial ||
            !m_serial->isOpen() ||
            isDisconnectError(m_serial->error()) ||
            (shouldCheckPhysicalPort && !deviceStillPresent())) {
            if (errorMessage) {
                *errorMessage = "USB device disconnected.";
            }
            return AckResult::Disconnected;
        }
        if (shouldCheckPhysicalPort) {
            disconnectTimer.restart();
        }

        if (m_serial->bytesAvailable() > 0) {
            m_rxBuffer.append(m_serial->readAll());
        } else if (m_serial->waitForReadyRead(1)) {
            m_rxBuffer.append(m_serial->readAll());
        } else {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
        }

        while (m_rxBuffer.size() >= 10) {
            const int sof = m_rxBuffer.indexOf(QByteArray::fromRawData("\xA5\x5A", 2));
            if (sof < 0) {
                m_rxBuffer.clear();
                break;
            }
            if (sof > 0) {
                m_rxBuffer.remove(0, sof);
            }
            if (m_rxBuffer.size() < 10) {
                break;
            }

            const quint8 payloadLen = quint8(m_rxBuffer.at(5));
            const int frameLen = 10 + payloadLen;
            if (m_rxBuffer.size() < frameLen) {
                break;
            }

            const QByteArray frame = m_rxBuffer.left(frameLen);
            m_rxBuffer.remove(0, frameLen);
            const quint16 rxCrc = quint8(frame.at(frameLen - 2)) | (quint16(quint8(frame.at(frameLen - 1))) << 8);
            if (rxCrc != crc16Ccitt(frame.mid(2, 6 + payloadLen))) {
                continue;
            }
            if ((quint8(frame.at(3)) & 0xF0) != FrameAck ||
                (quint8(frame.at(3)) & FlagResp) == 0 ||
                quint8(frame.at(4)) != seq ||
                quint8(frame.at(6)) != op) {
                continue;
            }
            const quint8 status = quint8(frame.at(7));
            if (statusCode) {
                *statusCode = status;
            }
            if ((quint8(frame.at(3)) & FlagError) || status != 0) {
                if (errorMessage) {
                    *errorMessage = QString("Firmware command 0x%1 failed with status 0x%2.")
                                        .arg(op, 2, 16, QLatin1Char('0'))
                                        .arg(status, 2, 16, QLatin1Char('0'));
                }
                return AckResult::ErrorStatus;
            }
            return AckResult::Ok;
        }
    }
    return AckResult::Timeout;
}

bool FirmwareUpdater::requestBootloaderEntry()
{
    m_rxBuffer.clear();
    if (sendCommand(OpFwEnterBoot, QByteArray(), nullptr, 700, 1, true)) {
        return true;
    }

    m_rxBuffer.clear();
    if (sendCommand(OpFwEnterBoot, QByteArray(), nullptr, 700, 1, false)) {
        return true;
    }

    m_serial->write(buildFrame(OpFwEnterBoot, QByteArray(), true));
    m_serial->flush();
    waitWithEvents(80);
    QThread::msleep(80);
    m_serial->write(buildFrame(OpFwEnterBoot, QByteArray(), false));
    m_serial->flush();
    waitWithEvents(80);
    return false;
}

bool FirmwareUpdater::reconnectDevice(const QString &preferredPort, QString *errorMessage)
{
    QElapsedTimer timer;
    timer.start();

    while (timer.elapsed() < 6000 && !m_cancelled) {
        const auto ports = QSerialPortInfo::availablePorts();
        QString candidate;
        for (const auto &port : ports) {
            if (!port.hasVendorIdentifier() || !port.hasProductIdentifier()) {
                continue;
            }
            if (port.vendorIdentifier() != Stm32VendorId || port.productIdentifier() != Stm32CdcProductId) {
                continue;
            }
            if (port.portName() == preferredPort) {
                candidate = port.portName();
                break;
            }
            if (candidate.isEmpty()) {
                candidate = port.portName();
            }
        }

        if (!candidate.isEmpty()) {
            m_serial->setPortName(candidate);
            m_serial->setBaudRate(QSerialPort::Baud115200);
            m_serial->setDataBits(QSerialPort::Data8);
            m_serial->setParity(QSerialPort::NoParity);
            m_serial->setStopBits(QSerialPort::OneStop);
            m_serial->setFlowControl(QSerialPort::NoFlowControl);
            if (m_serial->open(QIODevice::ReadWrite)) {
                m_serial->setDataTerminalReady(true);
                m_serial->setRequestToSend(true);
                return true;
            }
        }

        QThread::msleep(100);
        QCoreApplication::processEvents();
    }

    if (errorMessage) {
        *errorMessage = "Bootloader CDC device was not found.";
    }
    return false;
}

bool FirmwareUpdater::deviceStillPresent() const
{
    if (!m_serial) {
        return false;
    }

    const QString currentPort = m_serial->portName();
    if (currentPort.isEmpty()) {
        return false;
    }

    if (m_presenceCheckTimer.isValid() && m_presenceCheckTimer.elapsed() < 100) {
        return m_lastPresence;
    }

    const auto ports = QSerialPortInfo::availablePorts();
    m_lastPresence = false;
    for (const auto &port : ports) {
        if (port.portName() == currentPort) {
            m_lastPresence = true;
            break;
        }
    }
    m_presenceCheckTimer.restart();
    return m_lastPresence;
}

quint16 FirmwareUpdater::crc16Ccitt(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (unsigned char byte : data) {
        crc ^= quint16(byte) << 8;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x8000) ? quint16((crc << 1) ^ 0x1021) : quint16(crc << 1);
        }
    }
    return crc;
}

quint32 FirmwareUpdater::crc32(const QByteArray &data)
{
    quint32 crc = 0xFFFFFFFFU;
    for (unsigned char byte : data) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

void FirmwareUpdater::appendU32(QByteArray *data, quint32 value)
{
    data->append(char(value & 0xFF));
    data->append(char((value >> 8) & 0xFF));
    data->append(char((value >> 16) & 0xFF));
    data->append(char((value >> 24) & 0xFF));
}
