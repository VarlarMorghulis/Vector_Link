#include "devicesession.h"

#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QSerialPort>
#include <cmath>
#include <cstring>
#include <utility>

namespace {
constexpr quint16 ParamMode = 0x0000;
constexpr quint16 ParamError = 0x004C;

quint16 readU16(const QByteArray &data, int offset)
{
    return quint8(data.at(offset)) | (quint16(quint8(data.at(offset + 1))) << 8);
}

float readFloat32(const QByteArray &data, int offset)
{
    quint32 raw = quint8(data.at(offset)) |
                  (quint32(quint8(data.at(offset + 1))) << 8) |
                  (quint32(quint8(data.at(offset + 2))) << 16) |
                  (quint32(quint8(data.at(offset + 3))) << 24);
    float value = 0.0f;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

template <typename OnUnwind>
struct ParamExchangeGuard
{
    bool &flag;
    bool wasActive;
    OnUnwind onUnwind;

    ParamExchangeGuard(bool &activeFlag, OnUnwind callback)
        : flag(activeFlag)
        , wasActive(activeFlag)
        , onUnwind(std::move(callback))
    {
        flag = true;
    }

    ~ParamExchangeGuard()
    {
        flag = wasActive;
        if (!flag) {
            onUnwind();
        }
    }
};

} // namespace

DeviceSession::DeviceSession(QIODevice &transport)
    : m_transport(transport)
    , m_serial(qobject_cast<QSerialPort *>(&transport))
    , m_waveform(transport, m_firmwareTransferActive)
{
    connect(&transport, &QIODevice::readyRead, this, &DeviceSession::handleSerialReadyRead);
}

void DeviceSession::flush()
{
    if (m_serial) {
        m_serial->flush();
    }
}

void DeviceSession::resetTransport()
{
    ++m_generation;
    emit transportReset();
    m_waveform.stop(false);
    m_paramRxBuffer.clear();
    m_paramResponses.clear();
    m_statusPollPending = false;
    m_deferredSetpointZeroPending = false;
}

void DeviceSession::setFirmwareTransferActive(bool active)
{
    if (active) { ++m_generation; emit transportReset(); }
    m_firmwareTransferActive = active;
    if (active) {
        m_statusPollPending = false;
    }
}

void DeviceSession::applyDeviceStatus(int mode, int error)
{
    const int previousMode = m_deviceModeRaw;
    const int previousError = m_deviceErrorRaw;
    m_deviceModeRaw = mode;
    m_deviceErrorRaw = error;
    emit statusUpdated(mode, error, previousMode, previousError);
}

void DeviceSession::requestSetpointZero()
{
    if (!available()) {
        return;
    }
    if (m_paramExchangeActive) {
        m_deferredSetpointZeroPending = true;
        return;
    }
    sendParameterWrite(0x0135, 0.0f);
    sendParameterWrite(0x0129, 0.0f);
}

bool DeviceSession::sendSweepStart(quint8 mode, quint8 flags)
{
    const auto frame = VectorLinkProtocol::buildSweepStartFrame(mode, flags, m_sweepSeq);
    if (!available() || m_transport.write(frame) != frame.size()) {
        return false;
    }
    ++m_sweepSeq;
    return true;
}

bool DeviceSession::sendSweepStop()
{
    if (!available()) {
        return false;
    }
    const auto frame = VectorLinkProtocol::buildSweepStopFrame(m_sweepSeq++);
    return m_transport.write(frame) == frame.size();
}

void DeviceSession::handleSerialReadyRead()
{
    if (!available()) {
        return;
    }

    m_paramRxBuffer.append(m_transport.readAll());
    processSerialRxBuffer();
}

void DeviceSession::processSerialRxBuffer()
{
    while (m_paramRxBuffer.size() >= 10) {
        const int sof = m_paramRxBuffer.indexOf(QByteArray::fromRawData("\xA5\x5A", 2));
        if (sof < 0) {
            const bool keepPartialSof = !m_paramRxBuffer.isEmpty() &&
                                        quint8(m_paramRxBuffer.back()) == 0xA5;
            m_paramRxBuffer = keepPartialSof ? QByteArray(1, char(0xA5)) : QByteArray();
            return;
        }
        if (sof > 0) {
            m_paramRxBuffer.remove(0, sof);
        }
        if (m_paramRxBuffer.size() < 10) {
            return;
        }

        const int payloadLen = quint8(m_paramRxBuffer.at(5));
        if (payloadLen > 52) {
            m_paramRxBuffer.remove(0, 2);
            continue;
        }

        const int frameLen = 10 + payloadLen;
        if (m_paramRxBuffer.size() < frameLen) {
            return;
        }

        const QByteArray frame = m_paramRxBuffer.left(frameLen);
        const quint16 rxCrc = readU16(frame, frameLen - 2);
        if (quint8(frame.at(2)) != 0x18 ||
            rxCrc != VectorLinkProtocol::crc16Ccitt(frame.mid(2, 6 + payloadLen))) {
            qWarning() << "Drop Vector Link frame: invalid header or CRC" << frame.toHex(' ');
            m_paramRxBuffer.remove(0, 1);
            continue;
        }
        m_paramRxBuffer.remove(0, frameLen);

        const quint8 type = (quint8(frame.at(3)) >> 4) & 0x0F;
        const quint8 op = quint8(frame.at(6));
        if (type == VectorLinkProtocol::FrameTypeStreamConfig &&
            op == VectorLinkProtocol::OpStreamConfigResp &&
            (quint8(frame.at(3)) & 0x04) != 0) {
            m_waveform.handleConfig(quint8(frame.at(4)), quint8(frame.at(7)), frame.mid(8, payloadLen));
            continue;
        }

        if (type == VectorLinkProtocol::FrameTypeStreamData &&
            op == VectorLinkProtocol::OpStreamData) {
            m_waveform.handleData(frame.mid(8, payloadLen));
            continue;
        }

        if (type == VectorLinkProtocol::FrameTypeParam && (quint8(frame.at(3)) & 0x04) != 0) {
            ParamResponse response;
            response.seq = quint8(frame.at(4));
            response.op = op;
            response.status = quint8(frame.at(7));
            response.payload = frame.mid(8, payloadLen);
            if (consumeStatusPollResponse(response)) {
                continue;
            }
            if (m_paramExchangeActive)
                m_paramResponses.append(response);
            continue;
        }

        if (type == VectorLinkProtocol::FrameTypeEvent &&
            op == VectorLinkProtocol::OpStatusEvent &&
            payloadLen >= 2) {
            ++m_statusEventEpoch;
            applyDeviceStatus(quint8(frame.at(8)), quint8(frame.at(9)));
            continue;
        }

        if (type == VectorLinkProtocol::FrameTypeSweep &&
            (quint8(frame.at(3)) & 0x04) != 0) {
            const auto payload = frame.mid(8, payloadLen);
            using namespace VectorLinkProtocol;
            if (op == OpSweepConfigResp) {
                SweepStatus info;
                if (parseSweepConfigPayload(payload, &info)) {
                    emit sweepConfigured(quint8(frame.at(7)), info);
                }
            } else if (op == OpSweepResult) {
                SweepPoint point;
                if (parseSweepResultPayload(payload, &point)) {
                    emit sweepPointReceived(point);
                }
            } else if (op == OpSweepDone) {
                SweepDone done;
                if (parseSweepDonePayload(payload, &done)) {
                    emit sweepFinished(done);
                }
            }
            continue;
        }
    }
}

bool DeviceSession::sendParameterWrite(quint16 paramId, float value)
{
    if (!available()) {
        return false;
    }

    emit parameterWriteStarted(paramId);
    const QByteArray frame = VectorLinkProtocol::buildWriteParamFrame(paramId, value, m_paramSeq);
    const qint64 written = m_transport.write(frame);
    if (written != frame.size()) {
        return false;
    }
    ++m_paramSeq;
    return true;
}

bool DeviceSession::waitForParameterResponse(quint8 seq, quint8 expectedOp, quint16 paramId,
                                             ParamResponse &reply)
{
    if (!available()) {
        return false;
    }

    auto tryConsumeResponse = [&]() {
        for (int index = 0; index < m_paramResponses.size(); ++index) {
            const auto &response = m_paramResponses.at(index);
            if (response.seq == seq && response.op == expectedOp &&
                response.payload.size() == 6 && readU16(response.payload, 0) == paramId) {
                reply = m_paramResponses.takeAt(index);
                return true;
            }
        }
        return false;
    };

    if (m_transport.bytesAvailable() > 0) {
        m_paramRxBuffer.append(m_transport.readAll());
        processSerialRxBuffer();
    }
    if (tryConsumeResponse()) {
        return true;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1200) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
        if (!available()) {
            qWarning() << "PARAM read failed: serial port closed"
                       << "param" << QString::number(paramId, 16)
                       << "seq" << seq;
            return false;
        }
        if (m_transport.bytesAvailable() > 0) {
            m_paramRxBuffer.append(m_transport.readAll());
            processSerialRxBuffer();
        }
        if (tryConsumeResponse()) {
            return true;
        }

        const auto error = m_serial ? m_serial->error() : QSerialPort::NoError;
        if (error == QSerialPort::ResourceError ||
            error == QSerialPort::DeviceNotFoundError ||
            error == QSerialPort::PermissionError) {
            qWarning() << "PARAM read failed: serial disconnected"
                       << "param" << QString::number(paramId, 16)
                       << "seq" << seq
                       << "error" << m_serial->errorString();
            return false;
        }

        if (m_transport.waitForReadyRead(20)) {
            m_paramRxBuffer.append(m_transport.readAll());
            processSerialRxBuffer();
            if (tryConsumeResponse()) {
                return true;
            }
        }
    }

    qWarning() << "PARAM read timeout"
               << "param" << QString::number(paramId, 16)
               << "seq" << seq
               << "buffer" << m_paramRxBuffer.toHex(' ');
    return false;
}

bool DeviceSession::exchangeParameter(quint16 id, const float *writeValue, float *responseValue, Reply *status)
{
    if (status) *status = Reply::SendFailed;
    if (!available()) {
        return false;
    }

    // A status event can arrive while waiting for the reply. Only the outermost
    // exchange may flush the deferred setpoints, including on failure.
    ParamExchangeGuard exchangeGuard(m_paramExchangeActive, [this]() {
        flushDeferredSetpointZero();
    });
    const quint8 seq = m_paramSeq++;
    m_paramResponses.removeIf([seq](const ParamResponse &item) { return item.seq == seq; });
    const auto connection = generation();
    if (writeValue) emit parameterWriteStarted(id);
    const auto frame = writeValue ? VectorLinkProtocol::buildWriteParamFrame(id, *writeValue, seq, true)
                                  : VectorLinkProtocol::buildReadParamFrame(id, seq);
    if (m_transport.write(frame) != frame.size()) {
        return false;
    }
    flush();

    ParamResponse reply;
    if (status) *status = Reply::NoResponse;
    const quint8 op = writeValue ? VectorLinkProtocol::OpParamWriteOneResp
                                 : VectorLinkProtocol::OpParamReadOneResp;
    if (!waitForParameterResponse(seq, op, id, reply) || generation() != connection || !available()) {
        return false;
    }
    // A NACK can still carry the device's current value.
    if (status) *status = static_cast<Reply>(reply.status);
    if (responseValue) {
        *responseValue = readFloat32(reply.payload, 2);
    }
    return reply.status == 0;
}

bool DeviceSession::readParameterValue(quint16 paramId, float *value)
{
    return value && exchangeParameter(paramId, nullptr, value);
}

bool DeviceSession::sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue, Reply *reply)
{
    return exchangeParameter(paramId, &value, confirmedValue, reply);
}

// A cached or partial poll is suitable for display only. Arming requires two
// fresh replies from one connection, with no intervening status event.
bool DeviceSession::confirmIdle(IdleCheck *details)
{
    if (details) *details = {};
    if (!available() || exchangeActive())
        return false;
    m_statusPollPending = false;
    const auto connection = generation();
    const auto epoch = statusEpoch();
    auto unchanged = [&] {
        return available() && generation() == connection && statusEpoch() == epoch;
    };
    float mode = -1, fault = -1;
    auto *reply = details ? &details->reply : nullptr;
    if (!exchangeParameter(ParamMode, nullptr, &mode, reply) || !unchanged()
        || !exchangeParameter(ParamError, nullptr, &fault, reply) || !unchanged())
        return false;
    if (mode != 0 || fault != 0) {
        // Report the blocking pair to this caller only. An arming check is not a status event.
        auto valid = [](float v) { return v >= 0 && v <= 255 && std::trunc(v) == v; };
        if (details && valid(mode) && valid(fault)) {
            details->mode = int(mode);
            details->fault = int(fault);
        }
        return false;
    }
    return m_deviceModeRaw == 0 && m_deviceErrorRaw == 0;
}

DeviceSession::StopResult DeviceSession::stopForDisconnect()
{
    if (!available() || exchangeActive())
        return StopResult::ModeUnknown;
    m_statusPollPending = false;
    const auto connection = generation();
    auto sameDevice = [&] { return available() && generation() == connection; };
    auto zero = [&](quint16 id) {
        float actual = -1;
        return sameDevice() && sendParameterWriteConfirmed(id, 0, &actual) && actual == 0;
    };
    const bool disabled = zero(ParamMode);
    // Try both references even after a NACK, but never write across a reconnect.
    const bool current = zero(0x0135);
    const bool speed = zero(0x0129);
    float mode = -1;
    const auto epoch = statusEpoch();
    if (!disabled || !sameDevice() || !readParameterValue(ParamMode, &mode)
        || mode != 0 || !sameDevice() || statusEpoch() != epoch)
        return StopResult::ModeUnknown;
    return current && speed ? StopResult::Confirmed : StopResult::ReferencesUnknown;
}

bool DeviceSession::saveParametersToFlash()
{
    if (!available()) {
        return false;
    }

    float confirmedMode = 0.0f;
    if (!writeModeCommand(9, &confirmedMode)) {
        return false;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1500) {
        if (!available()) {
            return false;
        }
        if (m_deviceModeRaw == 0) {
            return true;
        }
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
        readDeviceStatus();
        if (m_deviceModeRaw == 0) {
            return true;
        }
    }

    return false;
}

bool DeviceSession::writeModeCommand(int mode, float *confirmedMode, Reply *reply)
{
    if (m_firmwareTransferActive) {
        if (reply) *reply = Reply::SendFailed;
        return false;
    }
    float responseValue = 0.0f;
    const quint64 eventEpochBefore = m_statusEventEpoch;
    const bool ok = sendParameterWriteConfirmed(ParamMode, float(mode), &responseValue, reply);
    if (confirmedMode) {
        *confirmedMode = responseValue;
    }
    if (m_statusEventEpoch == eventEpochBefore && ok && std::isfinite(responseValue)
        && responseValue >= 0 && responseValue <= 255 && std::trunc(responseValue) == responseValue) {
        applyDeviceStatus(int(std::lround(responseValue)), m_deviceErrorRaw);
    }
    // Save, clear-fault and zero-position commands may return the resulting idle mode.
    return ok && (mode > 6 || responseValue == float(mode));
}

void DeviceSession::readDeviceStatus()
{
    if (!available() || m_paramExchangeActive) {
        return;
    }

    if (m_statusPollPending) {
        if (m_statusPollElapsed.isValid() && m_statusPollElapsed.elapsed() < 300) {
            return;
        }
        m_statusPollPending = false;
    }

    sendStatusReadRequest();
}

bool DeviceSession::sendStatusReadRequest()
{
    if (!available()) {
        return false;
    }

    const quint8 modeSeq = m_paramSeq++;
    const quint8 errorSeq = m_paramSeq++;
    const QByteArray modeFrame = VectorLinkProtocol::buildReadParamFrame(ParamMode, modeSeq);
    const QByteArray errorFrame = VectorLinkProtocol::buildReadParamFrame(ParamError, errorSeq);
    if (m_transport.write(modeFrame) != modeFrame.size()) {
        return false;
    }
    if (m_transport.write(errorFrame) != errorFrame.size()) {
        return false;
    }
    flush();

    m_statusPollPending = true;
    m_statusModeSeq = modeSeq;
    m_statusErrorSeq = errorSeq;
    m_statusModeReceived = false;
    m_statusErrorReceived = false;
    m_statusModeValue = m_deviceModeRaw;
    m_statusErrorValue = m_deviceErrorRaw;
    m_statusPollElapsed.restart();
    return true;
}

bool DeviceSession::consumeStatusPollResponse(const ParamResponse &response)
{
    if (response.op != VectorLinkProtocol::OpParamReadOneResp ||
        response.payload.size() != 6) {
        return false;
    }

    const quint16 paramId = readU16(response.payload, 0);
    if (!m_statusPollPending) {
        if (!m_paramExchangeActive && response.status == 0 && paramId == ParamMode) {
            applyDeviceStatus(int(std::lround(readFloat32(response.payload, 2))), m_deviceErrorRaw);
            return true;
        }
        if (!m_paramExchangeActive && response.status == 0 && paramId == ParamError) {
            applyDeviceStatus(m_deviceModeRaw, int(std::lround(readFloat32(response.payload, 2))));
            return true;
        }
        return false;
    }

    bool consumed = false;
    if (response.seq == m_statusModeSeq && paramId == ParamMode) {
        if (response.status == 0) {
            m_statusModeValue = int(std::lround(readFloat32(response.payload, 2)));
        }
        m_statusModeReceived = true;
        consumed = true;
    } else if (response.seq == m_statusErrorSeq && paramId == ParamError) {
        if (response.status == 0) {
            m_statusErrorValue = int(std::lround(readFloat32(response.payload, 2)));
        }
        m_statusErrorReceived = true;
        consumed = true;
    }

    if (consumed && m_statusModeReceived && m_statusErrorReceived) {
        m_statusPollPending = false;
        applyDeviceStatus(m_statusModeValue, m_statusErrorValue);
    }
    return consumed;
}

void DeviceSession::flushDeferredSetpointZero()
{
    if (!m_deferredSetpointZeroPending || m_paramExchangeActive) {
        return;
    }
    m_deferredSetpointZeroPending = false;
    if (available() && (m_deviceModeRaw == 0 || m_deviceErrorRaw != 0)) {
        sendParameterWrite(0x0135, 0.0f);
        sendParameterWrite(0x0129, 0.0f);
    }
}
