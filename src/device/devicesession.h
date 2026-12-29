#pragma once

#include "waveformstream.h"
#include "vectorlinkprotocol.h"

#include <QElapsedTimer>
#include <QObject>

class QSerialPort;

// One session per transport, used on the transport's thread. The caller owns
// the device and opens/closes it. Confirmed transactions pump Qt events.
class DeviceSession final : public QObject
{
    Q_OBJECT
public:
    explicit DeviceSession(QIODevice &transport);
    void resetTransport();
    void setFirmwareTransferActive(bool active);
    bool isOpen() const { return m_transport.isOpen(); }
    bool available() const { return isOpen() && !m_firmwareTransferActive; }
    bool exchangeActive() const { return m_paramExchangeActive; }
    int mode() const { return m_deviceModeRaw; }
    int error() const { return m_deviceErrorRaw; }
    quint64 generation() const { return m_generation; }
    quint64 statusEpoch() const { return m_statusEventEpoch; }
    const WaveformStream &waveform() const { return m_waveform; }
    WaveformStream &waveform() { return m_waveform; }

    void readDeviceStatus();
    void applyDeviceStatus(int mode, int error);
    void requestSetpointZero();
    bool sendSweepStart(quint8 mode, quint8 flags);
    bool sendSweepStop();
    bool sendParameterWrite(quint16 paramId, float value);
    // Nonnegative values are the firmware's VL_Status_TypeDef on the wire.
    enum class Reply {
        SendFailed = -2, NoResponse = -1, Ok = 0, CrcError, BadFrame, UnknownOp,
        UnknownParam, TypeError, OutOfRange, WriteDenied, Busy, PayloadTooLong
    };
    bool sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue = nullptr,
                                     Reply *reply = nullptr);
    bool readParameterValue(quint16 paramId, float *value);
    enum class StopResult { Confirmed, ModeUnknown, ReferencesUnknown };
    struct IdleCheck {
        Reply reply = Reply::SendFailed;
        int mode = 0;
        int fault = 0;
    };
    bool confirmIdle(IdleCheck *details = nullptr);
    StopResult stopForDisconnect();
    bool saveParametersToFlash();
    bool writeModeCommand(int mode, float *confirmedMode = nullptr, Reply *reply = nullptr);

signals:
    void transportReset();
    void parameterWriteStarted(quint16 id);
    void statusUpdated(int mode, int error, int previousMode, int previousError);
    void sweepConfigured(quint8 status, const VectorLinkProtocol::SweepStatus &info);
    void sweepPointReceived(const VectorLinkProtocol::SweepPoint &point);
    void sweepFinished(const VectorLinkProtocol::SweepDone &done);

private:
    struct ParamResponse
    {
        quint8 seq = 0;
        quint8 op = 0;
        quint8 status = 0;
        QByteArray payload;
    };

    void handleSerialReadyRead();
    void flushDeferredSetpointZero();
    void flush();
    bool exchangeParameter(quint16 id, const float *writeValue, float *responseValue, Reply *status = nullptr);
    bool waitForParameterResponse(quint8 seq, quint8 expectedOp, quint16 paramId, ParamResponse &reply);
    void processSerialRxBuffer();
    bool sendStatusReadRequest();
    bool consumeStatusPollResponse(const ParamResponse &response);

    QIODevice &m_transport;
    QSerialPort *const m_serial;
    bool m_firmwareTransferActive = false;
    WaveformStream m_waveform;
    quint8 m_paramSeq = 0;
    QByteArray m_paramRxBuffer;
    int m_deviceModeRaw = 0;
    int m_deviceErrorRaw = 0;
    QVector<ParamResponse> m_paramResponses;
    quint8 m_sweepSeq = 0;
    bool m_paramExchangeActive = false;
    bool m_deferredSetpointZeroPending = false;
    quint64 m_generation = 0;
    quint64 m_statusEventEpoch = 0;
    bool m_statusPollPending = false;
    quint8 m_statusModeSeq = 0;
    quint8 m_statusErrorSeq = 0;
    bool m_statusModeReceived = false;
    bool m_statusErrorReceived = false;
    int m_statusModeValue = 0;
    int m_statusErrorValue = 0;
    QElapsedTimer m_statusPollElapsed;
};
