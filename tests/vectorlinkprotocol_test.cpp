#include "vectorlinkprotocol.h"

#include <QByteArray>
#include <QtMath>

#include <cstring>

namespace {
void appendU16(QByteArray *data, quint16 value)
{
    data->append(char(value & 0xFF));
    data->append(char((value >> 8) & 0xFF));
}

void appendU32(QByteArray *data, quint32 value)
{
    data->append(char(value & 0xFF));
    data->append(char((value >> 8) & 0xFF));
    data->append(char((value >> 16) & 0xFF));
    data->append(char((value >> 24) & 0xFF));
}

void appendFloat(QByteArray *data, float value)
{
    quint32 raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    appendU32(data, raw);
}

bool fuzzy(float actual, float expected)
{
    return qAbs(actual - expected) < 0.0001f;
}
}

int main()
{
    using namespace VectorLinkProtocol;

    if (crc16Ccitt(QByteArray("123456789")) != 0x29B1) {
        return 1;
    }

    const QVector<quint16> ids = {
        0x0030, 0x0032, 0x0034, 0x0036, 0x0038, 0x002C, 0x003E, 0x0040
    };
    for (const int count : {1, 3, 5, 8}) {
        const QVector<quint16> selected = ids.mid(0, count);
        const QByteArray start = buildStreamStartFrame(selected, quint8(count));
        if (start.size() != 14 + count * 2 ||
            quint8(start.at(5)) != 4 + count * 2 ||
            quint8(start.at(6)) != OpStreamStart ||
            quint8(start.at(10)) != count) {
            return 2;
        }
        const quint16 startCrc = quint16(quint8(start.at(start.size() - 2))) |
                                 (quint16(quint8(start.at(start.size() - 1))) << 8);
        if (startCrc != crc16Ccitt(start.mid(2, start.size() - 4))) {
            return 3;
        }
    }
    if (!buildStreamStartFrame({}, 0).isEmpty() ||
        !buildStreamStartFrame(ids + QVector<quint16>{0x003A}, 0).isEmpty() ||
        !buildStreamStartFrame({0x0030, 0x0030}, 0).isEmpty()) {
        return 4;
    }
    if (quint8(buildStreamStopFrame(9).at(6)) != OpStreamStop ||
        quint8(buildStreamQueryFrame(10).at(6)) != OpStreamQuery) {
        return 5;
    }

    QByteArray configPayload;
    configPayload.append(char(1));
    configPayload.append(char(ids.size()));
    appendU16(&configPayload, StreamPeriodUs);
    configPayload.append(char(0x02));
    configPayload.append(char(0x01));
    appendU16(&configPayload, 0);
    for (const quint16 id : ids) {
        appendU16(&configPayload, id);
    }

    StreamConfig config;
    if (!parseStreamConfigPayload(configPayload, &config) ||
        !config.accepted ||
        config.encoderMask != 0x02 ||
        config.channelIds != ids) {
        return 6;
    }
    QByteArray malformedConfig = configPayload;
    malformedConfig[1] = char(StreamMaxChannels + 1);
    if (parseStreamConfigPayload(malformedConfig, &config)) {
        return 7;
    }

    QByteArray samplePayload;
    appendU16(&samplePayload, 0xFFFE);
    appendU32(&samplePayload, 0xFFFFFF00U);
    samplePayload.append(char(0xFF));
    samplePayload.append(char(ids.size()));
    appendFloat(&samplePayload, 42.5f);
    for (int i = 0; i < ids.size(); ++i) {
        appendFloat(&samplePayload, float(i) - 3.5f);
    }

    StreamSample sample;
    if (!parseStreamDataPayload(samplePayload, &sample) ||
        sample.sampleId != 0xFFFE ||
        sample.timestampUs != 0xFFFFFF00U ||
        sample.validMask != 0xFF ||
        !fuzzy(sample.temperatureC, 42.5f) ||
        sample.values.size() != 8 ||
        !fuzzy(sample.values.first(), -3.5f) ||
        !fuzzy(sample.values.last(), 3.5f)) {
        return 8;
    }

    const QByteArray maxDataFrame = buildFrame(FrameTypeStreamData,
                                                OpStreamData,
                                                samplePayload,
                                                false,
                                                0);
    if (maxDataFrame.size() != 54 || maxDataFrame.size() > 64) {
        return 9;
    }

    QByteArray malformed = samplePayload;
    malformed.chop(1);
    if (parseStreamDataPayload(malformed, &sample)) {
        return 10;
    }

    const float twoPi = float(2.0 * M_PI);
    if (!fuzzy(0.0f / twoPi, 0.0f) ||
        !fuzzy(twoPi / twoPi, 1.0f) ||
        !fuzzy((-twoPi) / twoPi, -1.0f) ||
        !fuzzy((2.0f * twoPi) / twoPi, 2.0f) ||
        !fuzzy((-2.0f * twoPi) / twoPi, -2.0f) ||
        !fuzzy(float(M_PI) / twoPi, 0.5f)) {
        return 11;
    }

    const QVector<quint16> sensorlessIds = {0x0036, 0x0038, 0x0060, 0x0062};
    const QByteArray sensorlessStart = buildStreamStartFrame(sensorlessIds, 42);
    if (sensorlessStart.size() != 14 + sensorlessIds.size() * 2 ||
        quint8(sensorlessStart.at(10)) != sensorlessIds.size()) {
        return 22;
    }
    QByteArray sensorlessCfgPayload;
    sensorlessCfgPayload.append(char(1));
    sensorlessCfgPayload.append(char(sensorlessIds.size()));
    appendU16(&sensorlessCfgPayload, StreamPeriodUs);
    sensorlessCfgPayload.append(char(0x00)); // both encoders disabled in sensorless mode
    sensorlessCfgPayload.append(char(0x01));
    appendU16(&sensorlessCfgPayload, 0);
    for (const quint16 id : sensorlessIds) {
        appendU16(&sensorlessCfgPayload, id);
    }
    StreamConfig sensorlessCfg;
    if (!parseStreamConfigPayload(sensorlessCfgPayload, &sensorlessCfg) ||
        !sensorlessCfg.accepted ||
        sensorlessCfg.encoderMask != 0x00 ||
        sensorlessCfg.channelIds != sensorlessIds) {
        return 23;
    }

    const quint32 timestampBase = 0xFFFFFF00U;
    const quint32 timestampNow = 0x000002E8U;
    if (quint32(timestampNow - timestampBase) != 1000U ||
        quint16(quint16(0U) - quint16(0xFFFFU)) != 1U) {
        return 12;
    }

    const QByteArray sweepStart = buildSweepStartFrame(SweepModeSpeed,
                                                       SweepFlagNone,
                                                       7);
    if (sweepStart.size() != 12 ||
        (quint8(sweepStart.at(3)) >> 4) != FrameTypeSweep ||
        quint8(sweepStart.at(4)) != 7 ||
        quint8(sweepStart.at(5)) != 2 ||
        quint8(sweepStart.at(6)) != OpSweepStart ||
        quint8(sweepStart.at(8)) != SweepModeSpeed ||
        quint8(sweepStart.at(9)) != SweepFlagNone) {
        return 13;
    }
    const QByteArray sweepStartId = buildSweepStartFrame(SweepModeCurrentId,
                                                         SweepFlagNone,
                                                         8);
    if (sweepStartId.size() != 12 ||
        quint8(sweepStartId.at(8)) != SweepModeCurrentId ||
        quint8(sweepStartId.at(9)) != SweepFlagNone) {
        return 24;
    }
    const quint16 sweepCrc = quint16(quint8(sweepStart.at(sweepStart.size() - 2))) |
                             (quint16(quint8(sweepStart.at(sweepStart.size() - 1))) << 8);
    if (sweepCrc != crc16Ccitt(sweepStart.mid(2, sweepStart.size() - 4))) {
        return 14;
    }
    const QByteArray sweepStop = buildSweepStopFrame(3);
    if (sweepStop.size() != 10 ||
        (quint8(sweepStop.at(3)) >> 4) != FrameTypeSweep ||
        quint8(sweepStop.at(6)) != OpSweepStop) {
        return 15;
    }

    QByteArray configResp;
    configResp.append(char(1));
    configResp.append(char(SweepModeCurrent));
    configResp.append(char(1));
    configResp.append(char(0));
    appendU16(&configResp, 30);
    appendFloat(&configResp, 1.0f);
    SweepStatus sweepStatus;
    if (!parseSweepConfigPayload(configResp, &sweepStatus) ||
        !sweepStatus.accepted ||
        sweepStatus.mode != SweepModeCurrent ||
        sweepStatus.state != 1 ||
        sweepStatus.rejection != SweepRejection::Unspecified ||
        sweepStatus.pointCount != 30 ||
        !fuzzy(sweepStatus.fStartHz, 1.0f)) {
        return 16;
    }
    configResp[0] = 0;
    configResp[3] = 10;
    if (!parseSweepConfigPayload(configResp, &sweepStatus) || sweepStatus.accepted ||
        sweepStatus.rejection != SweepRejection::Limit)
        return 31;
    configResp.chop(1);
    if (parseSweepConfigPayload(configResp, &sweepStatus)) {
        return 17;
    }

    QByteArray resultPayload;
    resultPayload.append(char(11));
    resultPayload.append(char(SweepModeCurrent));
    appendU16(&resultPayload, 30);
    appendFloat(&resultPayload, 251.19f);
    appendFloat(&resultPayload, -4.25f);
    appendFloat(&resultPayload, -47.5f);
    SweepPoint sweepPoint;
    if (!parseSweepResultPayload(resultPayload, &sweepPoint) ||
        sweepPoint.pointIndex != 11 ||
        sweepPoint.mode != SweepModeCurrent ||
        sweepPoint.totalPoints != 30 ||
        !fuzzy(sweepPoint.freqHz, 251.19f) ||
        !fuzzy(sweepPoint.gainDb, -4.25f) ||
        !fuzzy(sweepPoint.phaseDeg, -47.5f) ||
        sweepPoint.satFlags != 0) {
        return 18;
    }
    QByteArray satResultPayload = resultPayload;
    satResultPayload.append(char(SweepSatVoltage | SweepSatCurrent));
    SweepPoint satSweepPoint;
    if (!parseSweepResultPayload(satResultPayload, &satSweepPoint) ||
        satSweepPoint.satFlags != (SweepSatVoltage | SweepSatCurrent) ||
        !fuzzy(satSweepPoint.freqHz, 251.19f)) {
        return 25;
    }
    resultPayload.chop(4);
    if (parseSweepResultPayload(resultPayload, &sweepPoint)) {
        return 19;
    }

    QByteArray donePayload;
    donePayload.append(char(SweepDoneFault));
    donePayload.append(char(9));
    appendU16(&donePayload, 0);
    SweepDone sweepDone;
    if (!parseSweepDonePayload(donePayload, &sweepDone) ||
        sweepDone.reason != SweepDoneFault ||
        sweepDone.pointsReported != 9) {
        return 20;
    }
    if (parseSweepDonePayload(donePayload.left(3), &sweepDone)) {
        return 21;
    }

    return 0;
}
