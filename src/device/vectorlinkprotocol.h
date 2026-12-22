#ifndef VECTORLINKPROTOCOL_H
#define VECTORLINKPROTOCOL_H

#include <QByteArray>
#include <QVector>
#include <QtGlobal>

namespace VectorLinkProtocol {

constexpr quint8 FrameTypeParam = 0x1;
constexpr quint8 FrameTypeStreamConfig = 0x2;
constexpr quint8 FrameTypeStreamData = 0x3;
constexpr quint8 FrameTypeEvent = 0x4;
constexpr quint8 OpParamReadOne = 0x01;
constexpr quint8 OpParamReadOneResp = 0x02;
constexpr quint8 OpParamWriteOne = 0x03;
constexpr quint8 OpParamWriteOneResp = 0x04;
constexpr quint8 OpParamSave = 0x07;
constexpr quint8 OpParamSaveResp = 0x08;
constexpr quint8 OpStreamStart = 0x10;
constexpr quint8 OpStreamStop = 0x11;
constexpr quint8 OpStreamConfigResp = 0x12;
constexpr quint8 OpStreamQuery = 0x13;
constexpr quint8 OpStreamData = 0x20;
constexpr quint8 OpStatusEvent = 0x30;

// Closed-loop bandwidth sweep. The firmware generates the excitation and runs a
// synchronous lock-in (I/Q correlation) per frequency point, so the host only
// receives the finished gain/phase pair for each point.
constexpr quint8 FrameTypeSweep = 0x6;
constexpr quint8 OpSweepStart = 0x40;
constexpr quint8 OpSweepStop = 0x41;
constexpr quint8 OpSweepConfigResp = 0x42;
constexpr quint8 OpSweepResult = 0x43;
constexpr quint8 OpSweepDone = 0x44;

constexpr quint8 SweepModeCurrent = 0;
constexpr quint8 SweepModeSpeed = 1;
constexpr quint8 SweepModeCurrentId = 2;

constexpr quint8 SweepFlagNone = 0x00;
constexpr quint8 SweepFlagPhaseCompensation = 0x01;

constexpr quint8 SweepSatNone = 0x00;
constexpr quint8 SweepSatVoltage = 0x01;
constexpr quint8 SweepSatCurrent = 0x02;

constexpr quint8 SweepDoneCompleted = 0;
constexpr quint8 SweepDoneStopped = 1;
constexpr quint8 SweepDoneFault = 2;
constexpr quint8 SweepDoneDisconnected = 3;

constexpr quint16 StreamPeriodUs = 1000;
constexpr int StreamMaxChannels = 8;

struct StreamConfig
{
    bool accepted = false;
    quint16 actualPeriodUs = StreamPeriodUs;
    quint8 encoderMask = 0;
    quint8 featureFlags = 0;
    QVector<quint16> channelIds;
};

struct StreamSample
{
    quint16 sampleId = 0;
    quint32 timestampUs = 0;
    quint8 validMask = 0;
    float temperatureC = 0.0f;
    QVector<float> values;
};

// One finished frequency point of a bandwidth sweep. The firmware already
// resolved the lock-in result, so gainDb/phaseDeg are plotted directly.
struct SweepPoint
{
    quint8 pointIndex = 0;
    quint8 mode = 0;
    quint16 totalPoints = 0;
    float freqHz = 0.0f;
    float gainDb = 0.0f;
    float phaseDeg = 0.0f;
    quint8 satFlags = 0;
};

// SWEEP_CFG_RESP byte 3, shared with foc_sweep.h. Older boards send zero.
enum class SweepRejection : quint8 {
    Unspecified = 0, Mode = 1, Active = 2, Fault = 3, ControlMode = 4, SensorlessIf = 5,
    Points = 6, Frequency = 7, Periods = 8, Amplitude = 9, Limit = 10
};

struct SweepStatus
{
    bool accepted = false;
    quint8 mode = 0;
    quint8 state = 0;
    SweepRejection rejection = SweepRejection::Unspecified;
    quint16 pointCount = 0;
    float fStartHz = 0.0f;
};

struct SweepDone
{
    quint8 reason = 0;
    quint8 pointsReported = 0;
};

quint16 crc16Ccitt(const QByteArray &data);
QByteArray buildFrame(quint8 frameType,
                      quint8 op,
                      const QByteArray &payload,
                      bool ackReq,
                      quint8 seq);
QByteArray buildWriteParamFrame(quint16 paramId, float value, quint8 seq, bool ackReq = false);
QByteArray buildReadParamFrame(quint16 paramId, quint8 seq);
QByteArray buildSaveParamFrame(quint8 seq);
QByteArray buildStreamStartFrame(const QVector<quint16> &channelIds, quint8 seq);
QByteArray buildStreamStopFrame(quint8 seq);
QByteArray buildStreamQueryFrame(quint8 seq);
bool parseStreamConfigPayload(const QByteArray &payload, StreamConfig *config);
bool parseStreamDataPayload(const QByteArray &payload, StreamSample *sample);

QByteArray buildSweepStartFrame(quint8 mode, quint8 flags, quint8 seq);
QByteArray buildSweepStopFrame(quint8 seq);
bool parseSweepConfigPayload(const QByteArray &payload, SweepStatus *status);
bool parseSweepResultPayload(const QByteArray &payload, SweepPoint *point);
bool parseSweepDonePayload(const QByteArray &payload, SweepDone *done);

} // namespace VectorLinkProtocol

#endif // VECTORLINKPROTOCOL_H
