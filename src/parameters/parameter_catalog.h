#ifndef VECTORLINK_PARAMETER_CATALOG_H
#define VECTORLINK_PARAMETER_CATALOG_H

#include <QVector>
#include <QString>
#include <QtGlobal>

namespace VectorLinkParameters {

struct Descriptor
{
    quint16 id;
    const char *name;
    const char *field;
    const char *section;
    const char *defaultValue;
    const char *unit;
    const char *format;
    double minimum;
    double maximum;
    bool hasRange;
    int decimals;
    bool editable;
    int canId; // Even base ID, -1 if CAN is unavailable
    const char *uartId;
    quint16 outputLimitId = 0; // For references with a dynamic symmetric range
};

constexpr quint16 Mode = 0x0000;
constexpr quint16 Error = 0x004C;

constexpr quint16 MotorControlMotorPolePairs = 0x0100;
constexpr quint16 MotorControlMotorPhaseResistance = 0x0101;
constexpr quint16 MotorControlMotorDInductance = 0x0102;
constexpr quint16 MotorControlMotorQInductance = 0x0103;
constexpr quint16 MotorControlMotorFlux = 0x0104;
constexpr quint16 OnBoardEncoderEnable = 0x0105;
constexpr quint16 OnBoardEncoderType = 0x0106;
constexpr quint16 OnBoardEncoderSpiBaudrate = 0x0107;
constexpr quint16 OnBoardEncoderDir = 0x0108;
constexpr quint16 OnBoardEncoderOffset = 0x0109;
constexpr quint16 ExternalEncoderEnable = 0x010A;
constexpr quint16 ExternalEncoderType = 0x010B;
constexpr quint16 ExternalEncoderSpiBaudrate = 0x010C;
constexpr quint16 ExternalEncoderDir = 0x010D;
constexpr quint16 ExternalEncoderOffset = 0x010E;
constexpr quint16 MotorControlIsUseSensorless = 0x010F;
constexpr quint16 MotorControlSlIfSpeed = 0x013D;
constexpr quint16 MotorControlSlIfLock = 0x013E;
constexpr quint16 MotorControlSlIfRamp = 0x013F;
constexpr quint16 MotorControlSlRedragHyst = 0x0143;
constexpr quint16 MotorControlCalibCurrent = 0x0110;
constexpr quint16 MotorLimitMaxPhaseResistance = 0x0111;
constexpr quint16 MotorLimitMaxPhaseInductance = 0x0112;
constexpr quint16 MotorLimitMaxCalibDuty = 0x0113;
constexpr quint16 MotorControlCurrentOutputLimit = 0x0117;
constexpr quint16 MotorLimitMaxPhaseCurrent = 0x0118;
constexpr quint16 MotorLimitMinVbus = 0x0119;
constexpr quint16 MotorLimitMaxVbus = 0x011A;
constexpr quint16 MotorControlSpeedOutputLimit = 0x011B;
constexpr quint16 MotorLimitMaxSpeed = 0x011C;
constexpr quint16 MotorLimitMaxTemp = 0x011D;
constexpr quint16 CanmsgNodeId = 0x011E;
constexpr quint16 CanmsgBaudrate = 0x011F;
constexpr quint16 MotorLimitCanHbTimeout = 0x0120;
constexpr quint16 MotorControlIsUseCurrentDecoupling = 0x0121;
constexpr quint16 MotorControlIsUseAnticogging = 0x0155;
constexpr quint16 MotorControlIsUseMtpaFw = 0x0122;
constexpr quint16 MotorControlFwMaxCurrent = 0x0152;
constexpr quint16 MotorControlFwMargin = 0x0136;
constexpr quint16 MotorControlFwBw = 0x0138;
constexpr quint16 MotorControlIsRef = 0x0135;
constexpr quint16 MotorControlIdKp = 0x0124;
constexpr quint16 MotorControlIdKi = 0x0125;
constexpr quint16 MotorControlIqKp = 0x0126;
constexpr quint16 MotorControlIqKi = 0x0127;
constexpr quint16 MotorControlCurrentBandwidth = 0x0128;
constexpr quint16 MotorControlSpeedRef = 0x0129;
constexpr quint16 MotorControlSpeedKp = 0x012A;
constexpr quint16 MotorControlSpeedKi = 0x012B;
constexpr quint16 MotorControlIsUseSpeedRamp = 0x012C;
constexpr quint16 MotorControlSpeedAcc = 0x012D;
constexpr quint16 MotorControlSpeedDec = 0x012E;
constexpr quint16 MotorControlPosRef = 0x012F;
constexpr quint16 ExternalEncoderZeroCount = 0x0130;
constexpr quint16 MotorControlPosKp = 0x0131;
constexpr quint16 MotorControlPosKd = 0x0132;
constexpr quint16 MotorControlPosAcc = 0x0133;
constexpr quint16 MotorControlPosDec = 0x0134;
constexpr quint16 AntiCoggingValid = 0x0156;
constexpr quint16 SweepModeCurrentIdSweepModeCurrent = 0x803D;
constexpr quint16 SweepIdDc0X0153 = 0x0153;
constexpr quint16 SweepIdAmp0X0154 = 0x0154;
constexpr quint16 SweepIqDc0X0144 = 0x0144;
constexpr quint16 SweepIqAmp0X0145 = 0x0145;
constexpr quint16 SweepCurFStart0X0148 = 0x0148;
constexpr quint16 SweepCurFEnd0X0149 = 0x0149;
constexpr quint16 SweepCurPoints0X014A = 0x014A;
constexpr quint16 SweepCurSettle0X014B = 0x014B;
constexpr quint16 SweepCurInteg0X014C = 0x014C;
constexpr quint16 CurrentFc = 0x803C;
constexpr quint16 CurrentLoopBandwidth = 0x8041;
constexpr quint16 CurrentPm = 0x803E;
constexpr quint16 SweepSpdDc0X0146 = 0x0146;
constexpr quint16 SweepSpdAmp0X0147 = 0x0147;
constexpr quint16 SweepSpdFStart0X014D = 0x014D;
constexpr quint16 SweepSpdFEnd0X014E = 0x014E;
constexpr quint16 SweepSpdPoints0X014F = 0x014F;
constexpr quint16 SweepSpdSettle0X0150 = 0x0150;
constexpr quint16 SweepSpdInteg0X0151 = 0x0151;
constexpr quint16 SpeedFc = 0x8040;
constexpr quint16 SpeedLoopBandwidth = 0x8042;
constexpr quint16 SpeedPm = 0x803F;

const QVector<Descriptor> &all();

} // namespace VectorLinkParameters

#endif
