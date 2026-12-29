#include "testport.h"
#include "devicesession.h"
#include "gainproposal.h"
#include "mathchannel.h"

#include <QCoreApplication>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace {
using namespace VectorLinkProtocol;

void check(bool ok, const char *message)
{
    if (!ok) {
        qFatal("%s", message);
    }
}

void transactions()
{
    TestPort port;
    DeviceSession device(port);
    device.readDeviceStatus();
    device.readDeviceStatus();
    check(port.sent == QVector<QByteArray>{buildReadParamFrame(0, 0), buildReadParamFrame(0x4c, 1)},
          "poll must issue one pair");
    port.receive(param(OpParamReadOneResp, 1, 0x4c, 3));
    check(device.error() == 0, "partial poll published");
    port.receive(param(OpParamReadOneResp, 0, 0, 2));
    check(device.mode() == 2 && device.error() == 3, "out-of-order status poll");

    port.respond = [&](QByteArray request) {
        check(request == buildReadParamFrame(0x012a, 2), "wrong read frame");
        port.receive(param(OpParamReadOneResp, 5, 0x012a, 10)
                     + param(OpParamReadOneResp, 2, 0x012b, 11)
                     + param(OpParamReadOneResp, 2, 0x012a, 0.25f));
    };
    float value = 0;
    check(device.readParameterValue(0x012a, &value) && value == 0.25f, "matched unrelated response");
    port.respond = [&](QByteArray request) {
        check(request == buildWriteParamFrame(0x012a, 1, 3, true), "wrong confirmed write");
        port.receive(param(OpParamWriteOneResp, 3, 0x012a, 0.25f, 1));
    };
    check(!device.sendParameterWriteConfirmed(0x012a, 1, &value) && value == 0.25f, "NACK handling");

    device.applyDeviceStatus(2, 0);
    QObject::connect(&device, &DeviceSession::statusUpdated, [&](int mode, int error, int previous, int) {
        check(mode == 0 && previous == 2 && error == 4, "fault event lost");
        check(device.exchangeActive(), "status outside transaction");
        device.requestSetpointZero();
        check(port.sent.size() == 5, "zero must wait for transaction to unwind");
    });
    port.respond = [&](QByteArray request) {
        if (request == buildWriteParamFrame(0, 2, 4, true)) {
            QTimer::singleShot(0, &port, [&]() {
                port.receive(buildFrame(FrameTypeEvent, OpStatusEvent, QByteArray::fromHex("0004"), false, 0)
                             + param(OpParamWriteOneResp, 4, 0, 2));
            });
        }
    };
    check(device.writeModeCommand(2, &value) && value == 2, "mode ACK");
    check(device.error() == 4 && device.mode() == 0, "mode ACK overwrote a newer event");
    check(!device.exchangeActive() && port.sent.size() == 7 &&
          port.sent[5] == buildWriteParamFrame(0x0135, 0, 5) &&
          port.sent[6] == buildWriteParamFrame(0x0129, 0, 6), "deferred zero frame order");
}

void safetyChecks()
{
    TestPort port;
    DeviceSession device(port);
    int nackId = -1;
    bool change = false;
    float mode = 0, fault = 0;
    port.respond = [&](QByteArray frame) {
        const int id = quint8(frame[8]) | (quint16(quint8(frame[9])) << 8);
        const bool write = quint8(frame[6]) == OpParamWriteOne;
        if (change && id == 0x4c)
            port.receive(buildFrame(FrameTypeEvent, OpStatusEvent, QByteArray::fromHex("0004"), false, 1));
        port.receive(param(write ? OpParamWriteOneResp : OpParamReadOneResp, quint8(frame[4]), id,
            write ? 0 : id == 0 ? mode : fault, id == nackId ? 1 : 0));
    };
    check(device.confirmIdle(), "healthy connection");
    nackId = 0;
    check(!device.confirmIdle(), "missing mode must block arming");
    nackId = 0x4c;
    check(!device.confirmIdle(), "stale fault must block arming");
    nackId = -1;
    mode = 2;
    check(!device.confirmIdle(), "running motor");
    mode = 0;
    fault = 1;
    DeviceSession::IdleCheck details;
    check(!device.confirmIdle(&details) && details.fault == 1 && device.error() == 0,
          "preflight fault must be reported without replacing the event cache");
    fault = 0;
    change = true;
    check(!device.confirmIdle() && device.error() == 4, "event during arming");
    change = false;
    using Stop = DeviceSession::StopResult;
    check(device.stopForDisconnect() == Stop::Confirmed, "confirmed shutdown");
    mode = 1;
    check(device.stopForDisconnect() == Stop::ModeUnknown, "stale stop ACK");
    mode = 0;
    nackId = 0x135;
    check(device.stopForDisconnect() == Stop::ReferencesUnknown, "unconfirmed reference");
    nackId = 0;
    device.applyDeviceStatus(2, 0);
    float actual = -1;
    check(!device.writeModeCommand(0, &actual) && device.mode() == 2, "failed stop changed cached mode");
    check(device.stopForDisconnect() == Stop::ModeUnknown, "stop NACK");
    port.respond = [&](QByteArray) { port.close(); };
    check(!device.confirmIdle(), "lost connection");
}

void transportLifecycle()
{
    TestPort port;
    DeviceSession device(port);
    const auto event = buildFrame(FrameTypeEvent, OpStatusEvent, QByteArray::fromHex("0200"), false, 9);
    auto bad = event;
    bad[8] = char(1);
    port.receive(bad + QByteArray(12, 'x') + event.left(1));
    check(device.mode() == 0, "bad CRC accepted");
    port.receive(event.mid(1));
    check(device.mode() == 2, "split frame not recovered");

    device.setFirmwareTransferActive(true);
    port.receive(event);
    device.readDeviceStatus();
    device.waveform().query();
    check(!device.sendParameterWrite(0x012a, 1) && !device.sendSweepStop() &&
          port.sent.isEmpty() && port.readAll() == event, "firmware transport not isolated");
    device.setFirmwareTransferActive(false);
    port.respond = [&](QByteArray) { QTimer::singleShot(0, &port, &QIODevice::close); };
    float value = 0;
    check(!device.readParameterValue(0x012a, &value) && !device.exchangeActive(), "disconnect while waiting");
    check(!device.sendParameterWrite(0x012a, 0), "write while closed");
    port.respond = {};
    port.open(QIODevice::ReadWrite | QIODevice::Unbuffered);
    port.receive(event.left(9));
    device.resetTransport();
    device.applyDeviceStatus(0, 0);
    port.receive(event.mid(9));
    check(device.mode() == 0, "partial frame leaked across reconnect");
    port.receive(event);
    check(device.mode() == 2, "reconnect failed");
}

void streams()
{
    TestPort port;
    DeviceSession device(port);
    auto &wave = device.waveform();
    int batches = 0;
    QObject::connect(&wave, &WaveformStream::batchReady,
                     [&](const QVector<WaveformStream::Sample> &samples, const QVector<quint16> &ids) {
        if (++batches == 1) {
            check(ids == QVector<quint16>{0x3a} && samples.size() == 2, "old routes not drained");
            check(samples[0].temperatureC == 32 && samples[0].values[0] == 1 &&
                  samples[1].validMask == 0 && std::abs(samples[1].timeSeconds - 0.002) < 1e-9,
                  "sample fields or timestamp rollover");
        } else {
            check(ids == QVector<quint16>{0x38} && samples.size() == 1 &&
                  std::abs(samples.first().timeSeconds - 0.002) < 1e-9, "segment time continuity");
        }
    });
    wave.start({0x3a});
    check(wave.startPending() && port.sent.last() == buildStreamStartFrame({0x3a}, 1), "stream start");
    const auto config = QByteArray::fromHex("0101e803030000003a00");
    port.receive(reply(FrameTypeStreamConfig, OpStreamConfigResp, 0, config));
    check(!wave.running(), "stale config applied");
    port.receive(reply(FrameTypeStreamConfig, OpStreamConfigResp, 1, config));
    check(wave.running() && wave.encoderMask() == 3, "config not applied");
    const auto sample = [](const char *hex) {
        return buildFrame(FrameTypeStreamData, OpStreamData, QByteArray::fromHex(hex), false, 0);
    };
    const auto first = sample("ffff 18fcffff 01 01 00000042 0000803f");
    port.receive(first + sample("0100 e8030000 00 01 00000042 0000803f"));
    check(wave.droppedSamples() == 1, "sequence rollover and missing sample");
    wave.reconfigure({0x38});
    port.receive(reply(FrameTypeStreamConfig, OpStreamConfigResp, 2,
                       QByteArray::fromHex("0101e803030000003800")));
    check(batches == 1, "pending samples should flush before changing routes");
    port.receive(first);
    wave.publishPending();
    wave.clear();
    check(wave.lastTime() == 0, "clear time");
    port.receive(first);
    wave.stop(true);
    port.receive(first);
    wave.publishPending();
    check(batches == 2 && !wave.running() && port.sent.last() == buildStreamStopFrame(3), "stop discards pending");

    int points = 0;
    bool configured = false;
    bool finished = false;
    QObject::connect(&device, &DeviceSession::sweepConfigured, [&](quint8 status, const SweepStatus &info) {
        configured = status == 0 && info.accepted && info.pointCount == 1;
    });
    QObject::connect(&device, &DeviceSession::sweepPointReceived, [&](const SweepPoint &point) {
        check(point.freqHz == 10 && point.satFlags == 2, "sweep point decode");
        ++points;
    });
    QObject::connect(&device, &DeviceSession::sweepFinished, [&](const SweepDone &done) {
        finished = done.reason == SweepDoneCompleted && done.pointsReported == 1;
    });
    check(device.sendSweepStart(SweepModeSpeed, 0) &&
          port.sent.last() == buildSweepStartFrame(SweepModeSpeed, 0, 0), "sweep start");
    port.receive(reply(FrameTypeSweep, OpSweepConfigResp, 0, QByteArray::fromHex("01010100010000002041"))
                 + reply(FrameTypeSweep, OpSweepResult, 0, {})
                 + reply(FrameTypeSweep, OpSweepResult, 0, QByteArray::fromHex("0001010000002041000000000000000002"))
                 + reply(FrameTypeSweep, OpSweepDone, 0, QByteArray::fromHex("00010000")));
    check(configured && points == 1 && finished, "sweep routing");
    check(device.sendSweepStop() && port.sent.last() == buildSweepStopFrame(1), "sweep stop");
}
void formulas()
{
    MathExpression p;
    QHash<QString,quint16> vars{{"id",1},{"iq",2},{"speed ref",3}};
    QString why;
    check(p.compile("sqrt(id^2+iq^2)+[speed ref]-max(1,abs(-2))",vars,&why),"compile formula");
    const auto route = p.route({2,3,1});
    check(p.evaluate({4,7,3},7,route)==10, "cross axis or precedence");
    check(!std::isfinite(p.evaluate({4,7,3},3,route)), "mask ignored");
    WaveSelection selection;
    MathChannel item;
    item.program=p;
    for (int i=3; i<=8; ++i) selection.addSource(i);
    check(selection.addFormula(item,{1,2,3},8) && selection.ids.size()==8,"union of sources");
    check(selection.addFormula(item,{1,2,3},8) && selection.ids.size()==8,"duplicate subscriptions");
    WaveSelection over;
    for (int i=3; i<=9; ++i) over.addSource(i);
    check(!over.addFormula(item,{1,2,3},8) && over.ids.size()==7,"rollback on limit");
    check(!over.addFormula(item,{1,3},8) && over.ids.size()==7,"missing encoder");
    for (const auto *bad : {"", "id+", "foo(iq)", "id;quit", "min(id)", "id**iq", "id + (3", "id 1"})
        check(!p.compile(bad,vars,&why),"invalid syntax");
    check(p.compile("id/(iq-iq)",vars,&why) && std::isnan(p.evaluate({1,2},3,p.route({1,2}))),"divide by zero");
    check(p.compile("-id^2 + sin(pi/2) + 2^3^2",vars,&why) && p.evaluate({3},1,p.route({1}))==504,"operator priority");
}

void proposals()
{
    check(std::abs(GainProposal::ceiling(0x124,100,50,60)-0.4712389)<1e-6,"Ld unit");
    check(std::abs(GainProposal::ceiling(0x126,100,50,60)-0.5654867)<1e-6,"Lq unit");
    check(std::abs(GainProposal::ceiling(0x127,100,50,60)-942.477796)<1e-5,"R unit");
    check(GainProposal::ceiling(0x125,0,50,60)<0,"bad resistance");
    check(!GainProposal::descriptor(0x128),"bandwidth should not be writable");
    TestPort port;
    DeviceSession dev(port);
    GainProposal p{0x12a,0.5f,0.76,"test",dev.generation()};
    int writes=0;
    bool mismatch=false;
    float mode=0, fault=0, actual=p.before;
    port.respond=[&](QByteArray frame) {
        const auto id=quint8(frame[8])|(quint16(quint8(frame[9]))<<8);
        const auto seq=quint8(frame[4]);
        if (frame[6]==OpParamWriteOne) {
            check(frame==buildWriteParamFrame(p.id,float(p.value),seq,true),"unexpected write");
            ++writes;
            if (!mismatch) actual=float(p.value);
            port.receive(param(OpParamWriteOneResp,seq,p.id,float(p.value)));
        } else {
            port.receive(param(OpParamReadOneResp,seq,id,id==0?mode:id==0x4c?fault:actual));
        }
    };
    float value=0;
    auto apply=[&] { return p.apply(dev,[] {return true;},value).isEmpty(); };
    mode=1; check(!apply(),"running");
    mode=0; fault=2; check(!apply(),"fault");
    fault=0; p.value=0.7654; check(!apply(),"precision");
    p.value=0; check(!apply(),"speed Kp below minimum");
    p.value=80.001; check(!apply(),"speed Kp above maximum");
    for (auto id : {0x12a, 0x12b}) {
        GainProposal gain=p;
        gain.id=id;
        const double maxGain=GainProposal::ceiling(id,0,0,0);
        gain.value=id==0x12a ? 0.001 : 0.0;
        check(gain.valid(maxGain),"speed PI minimum");
        gain.value=80;
        check(maxGain==80 && gain.valid(maxGain),"speed PI maximum");
    }
    p.value=0.76; actual=0.55f; check(!apply() && !writes,"stale");
    actual=p.before;
    mismatch=true; check(!apply() && writes==1,"mismatch or retry");
    mismatch=false; check(apply() && writes==2 && value==0.76f,"RAM readback");
    dev.resetTransport();
    actual=p.before;
    check(!apply() && writes==2,"reconnected device");
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    formulas();
    proposals();
    transactions();
    safetyChecks();
    transportLifecycle();
    streams();
    return 0;
}
