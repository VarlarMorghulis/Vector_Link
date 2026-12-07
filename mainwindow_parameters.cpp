#include "mainwindow.h"
#include "vectorlinkprotocol.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <QAbstractButton>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleValidator>
#include <QElapsedTimer>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QEventLoop>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QDebug>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr quint16 ParamMode = 0x0000;
constexpr quint16 ParamError = 0x004C;

bool valuesEqual(double lhs, double rhs)
{
    if (std::isnan(lhs) || std::isnan(rhs)) {
        return false;
    }
    return std::fabs(lhs - rhs) <= 1e-6;
}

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

class ParameterBinaryDotButton final : public QAbstractButton
{
public:
    explicit ParameterBinaryDotButton(QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setFixedSize(18, 18);
    }

    QSize sizeHint() const override
    {
        return QSize(18, 18);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal side = qMin(width(), height()) - 4.0;
        const QPointF center(width() / 2.0, height() / 2.0);
        const QRectF outer(center.x() - side / 2.0,
                           center.y() - side / 2.0,
                           side,
                           side);

        const QColor dotColor = isEnabled() ? QColor(17, 24, 39) : QColor(148, 163, 184);
        if (isChecked()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(dotColor);
            painter.drawEllipse(outer);

            const qreal innerSide = side * 0.42;
            painter.setBrush(Qt::white);
            painter.drawEllipse(QRectF(center.x() - innerSide / 2.0,
                                       center.y() - innerSide / 2.0,
                                       innerSide,
                                       innerSide));
            return;
        }

        QPen pen(dotColor);
        pen.setWidthF(1.2);
        painter.setPen(pen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(outer.adjusted(0.6, 0.6, -0.6, -0.6));
    }
};

QRect effectiveDarkBounds(const QImage &image)
{
    int minX = image.width();
    int minY = image.height();
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            if (qAlpha(pixel) < 24) {
                continue;
            }

            const int luminance = (qRed(pixel) + qGreen(pixel) + qBlue(pixel)) / 3;
            if (luminance > 96) {
                continue;
            }

            minX = qMin(minX, x);
            minY = qMin(minY, y);
            maxX = qMax(maxX, x);
            maxY = qMax(maxY, y);
        }
    }
    return maxX >= minX && maxY >= minY
               ? QRect(minX, minY, maxX - minX + 1, maxY - minY + 1)
               : QRect();
}

QPixmap makeBinaryChoicePixmap(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    static QHash<QString, QPixmap> cache;
    const QString cacheKey = QStringLiteral("%1|%2|%3x%4")
                                 .arg(iconPath)
                                 .arg(targetContentHeight)
                                 .arg(canvasSize.width())
                                 .arg(canvasSize.height());
    const auto cached = cache.constFind(cacheKey);
    if (cached != cache.constEnd()) {
        return cached.value();
    }

    QImage source(iconPath);
    if (source.isNull()) {
        return QPixmap();
    }

    constexpr int DevicePixelRatio = 4;
    const QSize rasterSize(canvasSize.width() * DevicePixelRatio,
                           canvasSize.height() * DevicePixelRatio);
    const int rasterContentHeight = targetContentHeight * DevicePixelRatio;

    source = source.convertToFormat(QImage::Format_ARGB32);
    const QRect bounds = effectiveDarkBounds(source);
    if (bounds.isNull()) {
        QPixmap pixmap = QPixmap::fromImage(source.scaled(rasterSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pixmap.setDevicePixelRatio(DevicePixelRatio);
        cache.insert(cacheKey, pixmap);
        return pixmap;
    }

    const QImage scaled = source.copy(bounds).scaledToHeight(rasterContentHeight, Qt::SmoothTransformation);
    QImage canvas(rasterSize, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(QPoint((canvas.width() - scaled.width()) / 2,
                             (canvas.height() - scaled.height()) / 2),
                      scaled);

    QPixmap pixmap = QPixmap::fromImage(canvas);
    pixmap.setDevicePixelRatio(DevicePixelRatio);
    cache.insert(cacheKey, pixmap);
    return pixmap;
}

}

void MainWindow::handleSerialReadyRead()
{
    if (m_suppressParamReadyRead || !m_serial || !m_serial->isOpen()) {
        return;
    }

    m_paramRxBuffer.append(m_serial->readAll());
    processSerialRxBuffer();
}

void MainWindow::processSerialRxBuffer()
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
            handleStreamConfigFrame(quint8(frame.at(4)),
                                    quint8(frame.at(7)),
                                    frame.mid(8, payloadLen));
            continue;
        }

        if (type == VectorLinkProtocol::FrameTypeStreamData &&
            op == VectorLinkProtocol::OpStreamData) {
            handleStreamDataFrame(frame.mid(8, payloadLen));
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
            handleSweepFrame(op,
                             quint8(frame.at(4)),
                             quint8(frame.at(7)),
                             frame.mid(8, payloadLen));
            continue;
        }
    }
}

bool MainWindow::sendParameterWrite(quint16 paramId, float value)
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    const QByteArray frame = VectorLinkProtocol::buildWriteParamFrame(paramId, value, m_paramSeq);
    const qint64 written = m_serial->write(frame);
    if (written != frame.size()) {
        return false;
    }
    ++m_paramSeq;
    return true;
}

bool MainWindow::waitForParameterResponse(quint8 seq,
                                          quint8 expectedOp,
                                          int expectedPayloadLen,
                                          bool expectParamId,
                                          quint16 paramId,
                                          float *value,
                                          quint8 *status,
                                          int timeoutMs)
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    auto tryConsumeResponse = [this,
                               seq,
                               expectedOp,
                               expectedPayloadLen,
                               expectParamId,
                               paramId,
                               value,
                               status]() -> bool {
        for (int index = 0; index < m_paramResponses.size(); ++index) {
            const ParamResponse response = m_paramResponses.at(index);
            if (response.seq != seq ||
                response.op != expectedOp ||
                response.payload.size() != expectedPayloadLen ||
                (expectParamId && (response.payload.size() < 2 || readU16(response.payload, 0) != paramId))) {
                continue;
            }

            m_paramResponses.removeAt(index);
            if (status) {
                *status = response.status;
            }
            if (value && expectedPayloadLen >= 6) {
                *value = readFloat32(response.payload, 2);
            }
            return true;
        }
        return false;
    };

    if (m_serial->bytesAvailable() > 0) {
        m_paramRxBuffer.append(m_serial->readAll());
        processSerialRxBuffer();
    }
    if (tryConsumeResponse()) {
        return true;
    }

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
        if (!m_serial || !m_serial->isOpen()) {
            qWarning() << "PARAM read failed: serial port closed"
                       << "param" << QString::number(paramId, 16)
                       << "seq" << seq;
            return false;
        }
        if (m_serial->bytesAvailable() > 0) {
            m_paramRxBuffer.append(m_serial->readAll());
            processSerialRxBuffer();
        }
        if (tryConsumeResponse()) {
            return true;
        }

        const QSerialPort::SerialPortError error = m_serial->error();
        if (error == QSerialPort::ResourceError ||
            error == QSerialPort::DeviceNotFoundError ||
            error == QSerialPort::PermissionError) {
            qWarning() << "PARAM read failed: serial disconnected"
                       << "param" << QString::number(paramId, 16)
                       << "seq" << seq
                       << "error" << m_serial->errorString();
            return false;
        }

        if (m_serial->waitForReadyRead(20)) {
            m_paramRxBuffer.append(m_serial->readAll());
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

bool MainWindow::readParameterValue(quint16 paramId, float *value)
{
    if (!m_serial || !m_serial->isOpen() || value == nullptr) {
        return false;
    }

    ParamExchangeGuard exchangeGuard(m_paramExchangeActive, [this]() {
        flushDeferredSetpointZero();
    });
    const quint8 seq = m_paramSeq++;
    const QByteArray frame = VectorLinkProtocol::buildReadParamFrame(paramId, seq);
    if (m_serial->write(frame) != frame.size()) {
        return false;
    }
    m_serial->flush();

    quint8 status = 0;
    if (!waitForParameterResponse(seq,
                                  VectorLinkProtocol::OpParamReadOneResp,
                                  6,
                                  true,
                                  paramId,
                                  value,
                                  &status,
                                  1200)) {
        return false;
    }

    return status == 0;
}

bool MainWindow::readDeviceStatusBlocking()
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    m_statusPollPending = false;

    float mode = 0.0f;
    float error = 0.0f;
    const bool modeOk = readParameterValue(ParamMode, &mode);
    const bool errorOk = readParameterValue(ParamError, &error);
    if (modeOk || errorOk) {
        applyDeviceStatus(modeOk ? int(std::lround(mode)) : m_deviceModeRaw,
                          errorOk ? int(std::lround(error)) : m_deviceErrorRaw);
    }
    return modeOk || errorOk;
}

bool MainWindow::sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue)
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    ParamExchangeGuard exchangeGuard(m_paramExchangeActive, [this]() {
        flushDeferredSetpointZero();
    });
    const quint8 seq = m_paramSeq++;
    const QByteArray frame = VectorLinkProtocol::buildWriteParamFrame(paramId, value, seq, true);
    if (m_serial->write(frame) != frame.size()) {
        return false;
    }
    m_serial->flush();

    float responseValue = 0.0f;
    quint8 status = 0;
    if (!waitForParameterResponse(seq,
                                  VectorLinkProtocol::OpParamWriteOneResp,
                                  6,
                                  true,
                                  paramId,
                                  &responseValue,
                                  &status,
                                  1200)) {
        return false;
    }

    if (confirmedValue) {
        *confirmedValue = responseValue;
    }
    if (status != 0) {
        return false;
    }
    return true;
}

bool MainWindow::saveParametersToFlash()
{
	if (!m_serial || !m_serial->isOpen()) {
		return false;
	}

	float confirmedMode = 0.0f;
	if (!writeModeCommand(9, &confirmedMode)) {
		return false;
	}

	QElapsedTimer timer;
	timer.start();
	while (timer.elapsed() < 1500) {
		if (!m_serial || !m_serial->isOpen()) {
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

bool MainWindow::writeModeCommand(int mode, float *confirmedMode)
{
    float responseValue = 0.0f;
    const quint64 eventEpochBefore = m_statusEventEpoch;
    const bool ok = sendParameterWriteConfirmed(ParamMode, float(mode), &responseValue);
    if (confirmedMode) {
        *confirmedMode = responseValue;
    }
    if (m_statusEventEpoch == eventEpochBefore) {
        if (ok) {
            applyDeviceStatus(int(std::lround(responseValue)), m_deviceErrorRaw);
        } else if (confirmedMode) {
            applyDeviceStatus(int(std::lround(responseValue)), m_deviceErrorRaw);
        }
    }
    return ok;
}

void MainWindow::readDeviceStatus()
{
    if (!m_serial || !m_serial->isOpen() || m_paramExchangeActive || m_suppressParamReadyRead) {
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

bool MainWindow::sendStatusReadRequest()
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    const quint8 modeSeq = m_paramSeq++;
    const quint8 errorSeq = m_paramSeq++;
    const QByteArray modeFrame = VectorLinkProtocol::buildReadParamFrame(ParamMode, modeSeq);
    const QByteArray errorFrame = VectorLinkProtocol::buildReadParamFrame(ParamError, errorSeq);
    if (m_serial->write(modeFrame) != modeFrame.size()) {
        return false;
    }
    if (m_serial->write(errorFrame) != errorFrame.size()) {
        return false;
    }
    m_serial->flush();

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

bool MainWindow::consumeStatusPollResponse(const ParamResponse &response)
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

void MainWindow::syncParameterUiValueByKey(const QString &key, double value)
{
    if (key.trimmed().isEmpty()) {
        return;
    }

    m_syncingParameterUi = true;
    const QString normalizedKey = key.trimmed();
    for (const auto &binding : std::as_const(m_parameterUiBindings)) {
        if (binding.key == normalizedKey && binding.writeUiValue) {
            binding.writeUiValue(value);
        }
    }
    m_syncingParameterUi = false;
}

void MainWindow::syncParameterFromDevice(quint16 paramId, const QString &syncKey)
{
    if (!m_serial || !m_serial->isOpen()) {
        return;
    }

    float readValue = 0.0f;
    if (readParameterValue(paramId, &readValue)) {
        syncParameterUiValueByKey(syncKey, double(readValue));
    }
}

void MainWindow::syncCalibrationResultsForMode(int completedMode)
{
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();

    if (completedMode == 4) {
        // R / L / flux identification also rewrites the current-loop gains, so
        // the readback has to cover the motor model and the gains.
        syncParameterFromDevice(0x0100, QStringLiteral("pole pairs"));
        syncParameterFromDevice(0x0101, QStringLiteral("phase resistance"));
        syncParameterFromDevice(0x0102, QStringLiteral("d axis inductance"));
        syncParameterFromDevice(0x0103, QStringLiteral("q axis inductance"));
        syncParameterFromDevice(0x0104, QStringLiteral("flux"));
        syncParameterFromDevice(0x0124, QStringLiteral("id kp"));
        syncParameterFromDevice(0x0125, QStringLiteral("id ki"));
        syncParameterFromDevice(0x0126, QStringLiteral("iq kp"));
        syncParameterFromDevice(0x0127, QStringLiteral("iq ki"));
        syncParameterFromDevice(0x0128, QStringLiteral("current bandwidth"));
    } else if (completedMode == 5) {
        const ActiveEncoderTarget target = activeCalibrationEncoder();
        if (target == ActiveEncoderTarget::OnBoard) {
            syncParameterFromDevice(0x0108, QStringLiteral("On Board direction"));
            syncParameterFromDevice(0x0109, QStringLiteral("On Board offset"));
        } else if (target == ActiveEncoderTarget::External) {
            syncParameterFromDevice(0x010D, QStringLiteral("External direction"));
            syncParameterFromDevice(0x010E, QStringLiteral("External offset"));
        }
    }
}

void MainWindow::setParameterActionButtonsEnabled(bool enabled)
{
    if (m_paramDefaultButton) {
        m_paramDefaultButton->setEnabled(enabled);
    }
    if (m_paramDownloadAllButton) {
        m_paramDownloadAllButton->setEnabled(enabled);
    }
    if (m_paramUploadAllButton) {
        m_paramUploadAllButton->setEnabled(enabled);
    }
}

void MainWindow::registerParameterUiBinding(const QString &key, QObject *owner, std::function<void(double)> writeUiValue,
                                            std::function<bool(double *)> readUiValue)
{
    if (key.trimmed().isEmpty() || owner == nullptr || !writeUiValue) {
        return;
    }

    ParameterUiBinding binding;
    binding.key = key.trimmed();
    binding.owner = owner;
    binding.writeUiValue = std::move(writeUiValue);
    binding.readUiValue = std::move(readUiValue);
    m_parameterUiBindings.append(binding);
}

bool MainWindow::readParameterUiValueByKey(const QString &key, double *value) const
{
    if (value == nullptr || key.trimmed().isEmpty()) {
        return false;
    }

    const QString normalizedKey = key.trimmed();
    for (const auto &binding : m_parameterUiBindings) {
        if (binding.key == normalizedKey && binding.readUiValue) {
            double current = 0.0;
            if (binding.readUiValue(&current) && std::isfinite(current)) {
                *value = current;
                return true;
            }
        }
    }
    return false;
}

MainWindow::ActiveEncoderTarget MainWindow::activeCalibrationEncoder() const
{
    double onBoardVal = 0.0;
    double externalVal = 1.0;
    const bool hasOnBoard = readParameterUiValueByKey(QStringLiteral("On Board encoder enable"), &onBoardVal);
    const bool hasExternal = readParameterUiValueByKey(QStringLiteral("External encoder enable"), &externalVal);
    if (hasOnBoard && onBoardVal >= 0.5) {
        return ActiveEncoderTarget::OnBoard;
    }
    if ((!hasExternal && !hasOnBoard) || (hasExternal && externalVal >= 0.5)) {
        return ActiveEncoderTarget::External;
    }
    return ActiveEncoderTarget::None;
}

bool MainWindow::checkAndHandleSensorlessMtpaConflict(const QString &changedKey,
                                                      double requestedValue,
                                                      QWidget *dialogParent)
{
    const QString normalized = changedKey.trimmed();
    const QString sensorlessKey = QStringLiteral("Sensorless enable");
    const QString mtpaKey = QStringLiteral("MTPA/Field Weakening enable");
    if (requestedValue < 0.5 || (normalized != sensorlessKey && normalized != mtpaKey)) {
        return false;
    }

    ensureParameterPanelCreated();
    const QString otherKey = (normalized == sensorlessKey) ? mtpaKey : sensorlessKey;
    double otherValue = 0.0;
    if (!readParameterUiValueByKey(otherKey, &otherValue) || otherValue < 0.5) {
        return false;
    }

    syncParameterUiValueByKey(normalized, 0.0);
    const QString revertedLabel = (normalized == sensorlessKey)
                                      ? QStringLiteral("Sensorless Enable")
                                      : QStringLiteral("MTPA/FW Enable");
    StyledMessageDialog::warning(
        dialogParent ? dialogParent : this,
        QStringLiteral("\u53c2\u6570\u51b2\u7a81"),
        QStringLiteral("MTPA/FW Enable \u4e0e Sensorless Enable \u65e0\u6cd5\u540c\u65f6\u4f7f\u80fd\uff0c\u5df2\u5c06 %1 \u5f3a\u5236\u8bbe\u4e3a\u5931\u80fd\u72b6\u6001\u3002")
            .arg(revertedLabel));
    return true;
}

void MainWindow::enforceSensorlessMtpaExclusivityAfterLoad(QWidget *dialogParent)
{
    const QString sensorlessKey = QStringLiteral("Sensorless enable");
    const QString mtpaKey = QStringLiteral("MTPA/Field Weakening enable");
    double sensorlessVal = 0.0;
    double mtpaVal = 0.0;
    if (!readParameterUiValueByKey(sensorlessKey, &sensorlessVal) ||
        !readParameterUiValueByKey(mtpaKey, &mtpaVal) ||
        sensorlessVal < 0.5 ||
        mtpaVal < 0.5) {
        return;
    }

    syncParameterUiValueByKey(mtpaKey, 0.0);
    if (m_serial && m_serial->isOpen() && !m_paramExchangeActive) {
        sendParameterWrite(0x0122, 0.0f);
    }
    if (isVisible()) {
        StyledMessageDialog::warning(
            dialogParent ? dialogParent : this,
            QStringLiteral("\u53c2\u6570\u51b2\u7a81"),
            QStringLiteral("MTPA/FW Enable \u4e0e Sensorless Enable \u65e0\u6cd5\u540c\u65f6\u4f7f\u80fd\uff0c\u5df2\u5c06 MTPA/FW Enable \u5f3a\u5236\u8bbe\u4e3a\u5931\u80fd\u72b6\u6001\u3002"));
    }
}

void MainWindow::syncParameterUiValue(const QString &key, QObject *source, double value)
{
    if (m_syncingParameterUi || key.trimmed().isEmpty()) {
        return;
    }

    m_syncingParameterUi = true;
    const QString normalizedKey = key.trimmed();
    for (const auto &binding : std::as_const(m_parameterUiBindings)) {
        if (binding.key == normalizedKey && binding.owner != source && binding.writeUiValue) {
            binding.writeUiValue(value);
        }
    }
    m_syncingParameterUi = false;
}

void MainWindow::restoreDefaultParameters()
{
    ensureParameterPanelCreated();

    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (binding.writable && binding.restoreDefault) {
            binding.restoreDefault();
        }
    }
}

void MainWindow::downloadAllParameters()
{
    ensureParameterPanelCreated();

    if (!m_serial || !m_serial->isOpen()) {
        StyledMessageDialog::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再更新参数。"));
        return;
    }

    setParameterActionButtonsEnabled(false);
    {
        double sensorlessVal = 0.0;
        double mtpaVal = 0.0;
        readParameterUiValueByKey(QStringLiteral("Sensorless enable"), &sensorlessVal);
        readParameterUiValueByKey(QStringLiteral("MTPA/Field Weakening enable"), &mtpaVal);
        float confirmed = 0.0f;
        if (sensorlessVal < 0.5) {
            sendParameterWriteConfirmed(0x010F, 0.0f, &confirmed);
        }
        if (mtpaVal < 0.5) {
            sendParameterWriteConfirmed(0x0122, 0.0f, &confirmed);
        }
    }
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (!binding.writable || !binding.readUiValue) {
            continue;
        }

        double uiValue = 0.0;
        if (!binding.readUiValue(&uiValue)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QString::fromUtf8("参数内容不完整"), QString::fromUtf8("请检查参数内容后重试。"));
            return;
        }

        float confirmedValue = 0.0f;
        if (!sendParameterWriteConfirmed(binding.paramId, float(uiValue), &confirmedValue)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QString::fromUtf8("参数更新失败"), QString::fromUtf8("参数更新失败，请检查设备连接后重试。"));
            return;
        }

        if (binding.writeUiValue) {
            binding.writeUiValue(double(confirmedValue));
        }
    }

    if (!saveParametersToFlash()) {
        setParameterActionButtonsEnabled(true);
        StyledMessageDialog::warning(this, QString::fromUtf8("参数保存失败"), QString::fromUtf8("参数保存失败，请检查设备连接后重试。"));
        return;
    }

    setParameterActionButtonsEnabled(true);
    StyledMessageDialog::information(this, QString::fromUtf8("参数已保存"), QString::fromUtf8("参数已更新并保存。"));
}

void MainWindow::uploadAllParameters()
{
    ensureParameterPanelCreated();
    ensureDebugPanelsCreated();

    if (!m_serial || !m_serial->isOpen()) {
        StyledMessageDialog::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再读取参数。"));
        return;
    }

    setParameterActionButtonsEnabled(false);
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (!binding.readable || !binding.writeUiValue) {
            continue;
        }

        float readValue = 0.0f;
        if (!readParameterValue(binding.paramId, &readValue)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QString::fromUtf8("参数读取失败"), QString::fromUtf8("参数读取失败，请检查设备连接后重试。"));
            return;
        }

        binding.writeUiValue(double(readValue));
    }

    // The debug page owns the current-loop gains and bandwidth. Keep those
    // read-only values synchronized when the user requests a full readback.
    const QList<QPair<quint16, QString>> currentLoopReadback = {
        {0x0124, QStringLiteral("id kp")},
        {0x0125, QStringLiteral("id ki")},
        {0x0126, QStringLiteral("iq kp")},
        {0x0127, QStringLiteral("iq ki")},
        {0x0128, QStringLiteral("current bandwidth")},
    };
    for (const auto &entry : currentLoopReadback) {
        float value = 0.0f;
        if (!readParameterValue(entry.first, &value)) {
            setParameterActionButtonsEnabled(true);
            StyledMessageDialog::warning(this, QStringLiteral("参数读取失败"), QStringLiteral("电流环参数读取失败，请检查设备连接后重试。"));
            return;
        }
        syncParameterUiValueByKey(entry.second, double(value));
    }

    enforceSensorlessMtpaExclusivityAfterLoad(this);
    setParameterActionButtonsEnabled(true);
    StyledMessageDialog::information(this, QString::fromUtf8("参数已读取"), QString::fromUtf8("已读取设备当前参数。"));
}

QWidget *MainWindow::createParameterPanel()
{
    m_parameterBindings.clear();

    struct NumericRow {
        QString name;
        QString unit;
        QString value;
        double minimum = 0.0;
        double maximum = 0.0;
        double step = 0.0;
        int decimals = 0;
        bool hasRange = false;
        bool allowZero = false;
        int paramId = -1;
        QString comment;
        QString syncKey;
        bool editable = true;
    };
    constexpr int ParamControlWidth = 560;
    constexpr int ParamControlMinWidth = 140;
    constexpr int ParamActionGap = 4;
    constexpr int ParamActionButtonSize = 24;
    constexpr int ParamEditorWidth = ParamControlWidth + 2 * ParamActionGap + 2 * ParamActionButtonSize;
    constexpr int ParamEditorMinWidth = ParamControlMinWidth + 2 * ParamActionGap + 2 * ParamActionButtonSize;

    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("parameterPanel");
    panel->setFocusPolicy(Qt::ClickFocus);

    auto *root = new QHBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto *menuPanel = new QFrame(panel);
    menuPanel->setObjectName("parameterMenuPanel");
    menuPanel->setMinimumWidth(190);
    menuPanel->setMaximumWidth(240);

    auto *menuLayout = new QVBoxLayout(menuPanel);
    menuLayout->setContentsMargins(12, 0, 12, 12);
    menuLayout->setSpacing(8);

    const QStringList items = {
        "Motor",
        "Encoder",
        "Sensorless",
        "Calibration",
        "Current",
        "Voltage",
        "Speed",
        "Temperature",
        "CAN",
        "Advanced",
    };

    QList<QPushButton *> menuButtons;
    const QIcon menuIcon = UiIconUtils::icon(QStringLiteral(":/parameter_setting_green.png"),
                                             QSize(27, 21),
                                             QSize(21, 21),
                                             UiIconUtils::BoundsMode::Alpha,
                                             QColor(Qt::black));
    for (const auto &item : items) {
        auto *button = new QPushButton(QStringLiteral("    ") + item, menuPanel);
        button->setObjectName("parameterMenuItem");
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumHeight(56);
        button->setFlat(true);
        button->setIcon(menuIcon);
        button->setIconSize(QSize(27, 21));
        button->setProperty("active", menuButtons.isEmpty());
        menuLayout->addWidget(button);
        menuButtons.append(button);
    }

    menuLayout->addStretch();
    root->addWidget(menuPanel);

    auto *editorFrame = new QFrame(panel);
    editorFrame->setObjectName("parameterEditorFrame");
    editorFrame->setFrameShape(QFrame::NoFrame);
    editorFrame->setAttribute(Qt::WA_StyledBackground, true);
    editorFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto *editorFrameLayout = new QVBoxLayout(editorFrame);
    editorFrameLayout->setContentsMargins(2, 2, 2, 2);
    editorFrameLayout->setSpacing(0);

    auto *pages = new QStackedWidget(editorFrame);
    pages->setObjectName("parameterEditor");
    pages->setAttribute(Qt::WA_StyledBackground, true);
    pages->setFocusPolicy(Qt::ClickFocus);
    pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    editorFrameLayout->addWidget(pages);

    auto formatValue = [](double value, int decimals) {
        return QString::number(value, 'f', decimals);
    };

    auto rangeDescription = [formatValue](const NumericRow &spec) {
        if (!spec.hasRange) {
            return QString();
        }
        const QString minimum = formatValue(spec.minimum, spec.decimals);
        const QString maximum = formatValue(spec.maximum, spec.decimals);
        const QString unit = spec.unit.isEmpty() ? QString() : QStringLiteral(" ") + spec.unit;
        if (spec.allowZero) {
            return QStringLiteral("0 \u6216 ") + minimum + QStringLiteral(" - ") + maximum + unit;
        }
        return minimum + QStringLiteral(" - ") + maximum + unit;
    };

    auto makeUploadButton = [](QWidget *parent) {
        static const QIcon icon = UiIconUtils::icon(QStringLiteral(":/upload.png"),
                                                    QSize(20, 20),
                                                    QSize(16, 16),
                                                    UiIconUtils::BoundsMode::Alpha,
                                                    QColor(Qt::black));
        auto *button = new QPushButton(parent);
        button->setObjectName("paramUploadButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        button->setIcon(icon);
        button->setIconSize(QSize(20, 20));
        return button;
    };

    auto makeExplainButton = [](QWidget *parent,
                                const QString &parameter,
                                const QString &comment,
                                const QString &allowedValues = {}) {
        static const QIcon icon = UiIconUtils::icon(QStringLiteral(":/param_explain_v3.png"),
                                                    QSize(20, 20),
                                                    QSize(18, 18),
                                                    UiIconUtils::BoundsMode::Alpha);
        auto *button = new QPushButton(parent);
        button->setObjectName("paramExplainButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        button->setIcon(icon);
        button->setIconSize(QSize(20, 20));
        button->setToolTip(QStringLiteral("\u67e5\u770b\u53c2\u6570\u8bf4\u660e"));
        QObject::connect(button, &QPushButton::clicked, button, [button, parameter, comment, allowedValues]() {
            QString detail = comment;
            if (!allowedValues.isEmpty()) {
                detail += QStringLiteral("\n\u5141\u8bb8\u53d6\u503c\uff1a") + allowedValues;
            }
            StyledMessageDialog::detail(button, parameter, detail);
        });
        return button;
    };

    auto makeBinaryChoiceEditor = [this, makeUploadButton, makeExplainButton](bool defaultEnabled,
                                                                              const QString &comment,
                                                                              const QString &parameter,
                                                                              const QString &syncKey,
                                                                              int paramId = -1,
                                                                              QWidget *parent = nullptr,
                                                                              bool editable = true) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramBinaryChoiceEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *choicePanel = new QWidget(editor);
        choicePanel->setObjectName("paramBinaryChoicePanel");
        choicePanel->setFixedHeight(24);
        choicePanel->setMinimumWidth(ParamControlMinWidth);
        choicePanel->setMaximumWidth(ParamControlWidth);
        choicePanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *choiceLayout = new QHBoxLayout(choicePanel);
        choiceLayout->setContentsMargins(0, 0, 6, 0);
        choiceLayout->setSpacing(0);

        auto makeChoiceButton = [choicePanel](const QString &tooltip) {
            auto *button = new ParameterBinaryDotButton(choicePanel);
            button->setToolTip(tooltip);
            return button;
        };
        auto makeDecorIcon = [choicePanel](const QString &iconPath) {
            auto *icon = new QLabel(choicePanel);
            icon->setObjectName("paramBinaryChoiceIcon");
            icon->setFixedSize(20, 20);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(makeBinaryChoicePixmap(iconPath, 14, QSize(20, 20)));
            icon->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            return icon;
        };

        auto *enableButton = makeChoiceButton(QStringLiteral("enable"));
        auto *disableButton = makeChoiceButton(QStringLiteral("disable"));
        auto *enableIcon = makeDecorIcon(QStringLiteral(":/debug_correct.png"));
        auto *disableIcon = makeDecorIcon(QStringLiteral(":/debug_wrong.png"));
        auto applyChoice = [enableButton, disableButton](double value) {
            const bool enabled = value >= 0.5;
            const QSignalBlocker blockEnable(enableButton);
            const QSignalBlocker blockDisable(disableButton);
            enableButton->setChecked(enabled);
            disableButton->setChecked(!enabled);
            enableButton->clearFocus();
            disableButton->clearFocus();
        };
        applyChoice(defaultEnabled ? 1.0 : 0.0);
        enableButton->setEnabled(editable);
        disableButton->setEnabled(editable);
        enableButton->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        disableButton->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);

        choiceLayout->addWidget(enableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(enableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(230);
        choiceLayout->addWidget(disableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(disableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addStretch(1);

        registerParameterUiBinding(syncKey, editor, applyChoice, [enableButton](double *value) {
            *value = enableButton->isChecked() ? 1.0 : 0.0;
            return true;
        });
        auto commitChoice = [this, syncKey, editor, applyChoice, paramId, editable](double value) {
            if (!editable) {
                return;
            }
            if (checkAndHandleSensorlessMtpaConflict(syncKey, value, editor)) {
                return;
            }
            applyChoice(value);
            syncParameterUiValue(syncKey, editor, value);
            if (paramId >= 0) {
                sendParameterWrite(quint16(paramId), float(value));
            }
        };
        QObject::connect(enableButton, &QAbstractButton::clicked, editor, [commitChoice]() { commitChoice(1.0); });
        QObject::connect(disableButton, &QAbstractButton::clicked, editor, [commitChoice]() { commitChoice(0.0); });

        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, QStringLiteral("enable / disable"));
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor, [this, paramId, syncKey, editor, applyChoice]() {
                float value = 0.0f;
                if (readParameterValue(quint16(paramId), &value)) {
                    applyChoice(value);
                    syncParameterUiValue(syncKey, editor, value);
                    enforceSensorlessMtpaExclusivityAfterLoad(editor);
                }
            });
            ParameterBinding binding;
            binding.paramId = quint16(paramId);
            binding.writable = editable;
            binding.readable = true;
            binding.readUiValue = [enableButton](double *value) { if (!value) return false; *value = enableButton->isChecked() ? 1.0 : 0.0; return true; };
            binding.writeUiValue = [this, syncKey, editor, applyChoice](double value) { applyChoice(value); syncParameterUiValue(syncKey, editor, value); };
            binding.restoreDefault = [this, syncKey, editor, applyChoice, defaultEnabled]() { const double value = defaultEnabled ? 1.0 : 0.0; applyChoice(value); syncParameterUiValue(syncKey, editor, value); };
            m_parameterBindings.append(binding);
        }
        layout->addWidget(choicePanel, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeNumericEditor = [this, formatValue, rangeDescription, makeUploadButton, makeExplainButton](const NumericRow &spec,
                                                                                      QWidget *parent = nullptr) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramNumericEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *inputFrame = new QWidget(editor);
        inputFrame->setObjectName("paramInputFrame");
        inputFrame->setFixedHeight(24);
        inputFrame->setMinimumWidth(ParamControlMinWidth);
        inputFrame->setMaximumWidth(ParamControlWidth);
        inputFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *inputLayout = new QHBoxLayout(inputFrame);
        inputLayout->setContentsMargins(6, 1, 2, 1);
        inputLayout->setSpacing(0);

        bool initialOk = false;
        const double initialValue = spec.value.toDouble(&initialOk);
        const QString initialText = initialOk ? formatValue(initialValue, spec.decimals) : spec.value;
        auto *input = new QLineEdit(initialText, inputFrame);
        input->setObjectName("paramEditInput");
        input->setProperty("editable", spec.editable);
        input->setFrame(false);
        input->setFixedHeight(22);
        input->setTextMargins(0, 0, 0, 0);
        input->setReadOnly(!spec.editable);
        input->setFocusPolicy(spec.editable ? Qt::StrongFocus : Qt::NoFocus);
        input->setCursor(spec.editable ? Qt::IBeamCursor : Qt::ArrowCursor);
        if (spec.hasRange) {
            auto *validator = new QDoubleValidator(input);
            validator->setDecimals(spec.decimals);
            validator->setNotation(QDoubleValidator::StandardNotation);
            input->setValidator(validator);
        } else {
            auto *validator = new QDoubleValidator(input);
            validator->setNotation(QDoubleValidator::StandardNotation);
            input->setValidator(validator);
        }

        auto resizeInputToText = [input]() {
            const QString sample = input->text().isEmpty() ? QStringLiteral("0") : input->text();
            const int minimumWidth = input->fontMetrics().horizontalAdvance(QStringLiteral("0")) + 8;
            const int width = input->fontMetrics().horizontalAdvance(sample) + 8;
            input->setFixedWidth(qBound(minimumWidth, width, 140));
        };
        auto setInputTextAndResize = [input, resizeInputToText](const QString &text) {
            input->setText(text);
            resizeInputToText();
        };
        QObject::connect(input, &QLineEdit::textChanged, input, [resizeInputToText]() { resizeInputToText(); });
        QObject::connect(input, &QLineEdit::returnPressed, input, [input]() { input->clearFocus(); });
        resizeInputToText();

        auto committedValue = std::make_shared<double>(initialOk ? initialValue : std::numeric_limits<double>::quiet_NaN());
        auto applyValueToUi = [input, spec, formatValue, committedValue, setInputTextAndResize](double value) {
            const QSignalBlocker blocker(input);
            if (std::isnan(value)) {
                setInputTextAndResize(QString());
                *committedValue = std::numeric_limits<double>::quiet_NaN();
            } else {
                setInputTextAndResize(formatValue(value, spec.decimals));
                *committedValue = value;
            }
            input->clearFocus();
        };
        auto readCurrentUiValue = [input, spec](double *value) {
            if (value == nullptr) {
                return false;
            }

            bool ok = false;
            double parsedValue = input->text().toDouble(&ok);
            if (!ok) {
                return false;
            }

            if (spec.hasRange) {
                if (spec.allowZero && parsedValue == 0.0) {
                    *value = 0.0;
                    return true;
                }
                parsedValue = qBound(spec.minimum, parsedValue, spec.maximum);
            }

            *value = parsedValue;
            return true;
        };

        inputLayout->addWidget(input, 0, Qt::AlignVCenter);

        auto *unitLabel = new QLabel(spec.unit, inputFrame);
        unitLabel->setObjectName("paramInputUnit");
        unitLabel->setVisible(!spec.unit.isEmpty());
        inputLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
        inputLayout->addStretch(1);

        auto *buttonColumn = new QWidget(inputFrame);
        buttonColumn->setObjectName("paramStepButtons");
        buttonColumn->setFixedSize(20, 20);
        auto *buttonLayout = new QVBoxLayout(buttonColumn);
        buttonLayout->setContentsMargins(4, 0, 4, 0);
        buttonLayout->setSpacing(0);

        auto makeStepButton = [buttonColumn](const QString &text) {
            auto *button = new QPushButton(text, buttonColumn);
            button->setObjectName("paramStepButton");
            button->setCursor(Qt::PointingHandCursor);
            button->setFlat(true);
            button->setFocusPolicy(Qt::NoFocus);
            button->setFixedSize(12, 11);
            return button;
        };

        auto *upButton = makeStepButton(QString::fromUtf8("\xE2\x96\xB2"));
        auto *downButton = makeStepButton(QString::fromUtf8("\xE2\x96\xBC"));
        upButton->setEnabled(spec.editable);
        downButton->setEnabled(spec.editable);
        upButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        downButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        buttonLayout->addWidget(upButton);
        buttonLayout->addWidget(downButton);
        inputLayout->addWidget(buttonColumn, 0, Qt::AlignVCenter);

        auto normalizeAndCommit = [this, input, editor, spec, formatValue, committedValue, setInputTextAndResize]() {
            bool ok = false;
            double value = input->text().toDouble(&ok);
            if (!ok) {
                return;
            }

            if (spec.hasRange) {
                if (spec.allowZero && value == 0.0) {
                    setInputTextAndResize(QStringLiteral("0"));
                    value = 0.0;
                } else if (value < spec.minimum || value > spec.maximum) {
                    const QString detail = QStringLiteral("允许范围：%1 - %2%3")
                                                .arg(formatValue(spec.minimum, spec.decimals))
                                                .arg(formatValue(spec.maximum, spec.decimals))
                                                .arg(spec.unit.isEmpty() ? QString() : QStringLiteral(" ") + spec.unit);
                    StyledMessageDialog::warning(input,
                                                 QStringLiteral("参数超出范围"),
                                                 QStringLiteral("%1\n请输入范围内的数值。\n%2").arg(spec.name, detail));
                    if (!std::isnan(*committedValue)) {
                        setInputTextAndResize(formatValue(*committedValue, spec.decimals));
                    }
                    input->setFocus();
                    return;
                } else {
                    setInputTextAndResize(formatValue(value, spec.decimals));
                }
            } else {
                setInputTextAndResize(formatValue(value, spec.decimals));
            }

            bool normalizedOk = false;
            const double normalizedValue = input->text().toDouble(&normalizedOk);
            if (!normalizedOk || spec.paramId < 0 || valuesEqual(*committedValue, normalizedValue)) {
                if (normalizedOk) {
                    syncParameterUiValue(spec.syncKey, editor, normalizedValue);
                }
                return;
            }

            syncParameterUiValue(spec.syncKey, editor, normalizedValue);
            if (sendParameterWrite(quint16(spec.paramId), float(normalizedValue))) {
                *committedValue = normalizedValue;
            }
        };
        QObject::connect(input, &QLineEdit::editingFinished, editor, normalizeAndCommit);

        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, spec.name, spec.comment, rangeDescription(spec));
        registerParameterUiBinding(spec.syncKey, editor, applyValueToUi, readCurrentUiValue);
        if (spec.paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, spec, editor, applyValueToUi]() {
                                 float readValue = 0.0f;
                                 if (!readParameterValue(quint16(spec.paramId), &readValue)) {
                                     return;
                                 }
                                 applyValueToUi(double(readValue));
                                 syncParameterUiValue(spec.syncKey, editor, double(readValue));
                             });

            ParameterBinding binding;
            binding.paramId = quint16(spec.paramId);
            binding.writable = spec.editable;
            binding.readable = true;
            binding.readUiValue = readCurrentUiValue;
            binding.writeUiValue = [this, spec, editor, applyValueToUi](double value) {
                applyValueToUi(value);
                syncParameterUiValue(spec.syncKey, editor, value);
            };
            binding.restoreDefault = [this, spec, editor, applyValueToUi, initialOk, initialValue]() {
                const double value = initialOk ? initialValue : std::numeric_limits<double>::quiet_NaN();
                applyValueToUi(value);
                if (initialOk) {
                    syncParameterUiValue(spec.syncKey, editor, value);
                }
            };
            m_parameterBindings.append(binding);
        }

        layout->addWidget(inputFrame, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);

        if (spec.editable && spec.step > 0.0) {
            auto adjustValue = [input, spec, formatValue, setInputTextAndResize](int direction) {
                bool ok = false;
                double value = input->text().toDouble(&ok);
                if (!ok) {
                    value = spec.hasRange ? (spec.allowZero ? 0.0 : spec.minimum) : 0.0;
                }

                double next = value + direction * spec.step;
                if (!spec.hasRange) {
                    setInputTextAndResize(formatValue(next, spec.decimals));
                    return;
                }
                if (spec.allowZero) {
                    if (next <= 0.0) {
                        next = 0.0;
                    } else if (next < spec.minimum) {
                        next = spec.minimum;
                    } else if (next > spec.maximum) {
                        next = spec.maximum;
                    }
                } else {
                    next = qBound(spec.minimum, next, spec.maximum);
                }
                setInputTextAndResize(formatValue(next, spec.decimals));
            };

            QObject::connect(upButton, &QPushButton::clicked, editor, [adjustValue, normalizeAndCommit]() {
                adjustValue(1);
                normalizeAndCommit();
            });
            QObject::connect(downButton, &QPushButton::clicked, editor, [adjustValue, normalizeAndCommit]() {
                adjustValue(-1);
                normalizeAndCommit();
            });
        }

        return editor;
    };

    auto makeCombo = [this, makeUploadButton, makeExplainButton](const QStringList &items,
                                              int paramId = -1,
                                              const QList<double> &values = {},
                                              const QString &comment = {},
                                              const QString &parameter = {},
                                              const QString &syncKey = {},
                                              QWidget *parent = nullptr,
                                              bool editable = true,
                                              int defaultIndex = 0) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramComboEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *combo = new QComboBox(editor);
        combo->setObjectName("paramEditCombo");
        combo->setProperty("editable", editable);
        combo->setFixedHeight(24);
        combo->setEnabled(editable);
        combo->setCursor(editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        combo->setMinimumWidth(ParamControlMinWidth);
        combo->setMaximumWidth(ParamControlWidth);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (int index = 0; index < items.size(); ++index) {
            const double value = index < values.size() ? values.at(index) : double(index);
            combo->addItem(items.at(index), value);
        }
        if (combo->count() > 0) {
            combo->setCurrentIndex(qBound(0, defaultIndex, combo->count() - 1));
        }
        auto committedValue = std::make_shared<double>(
            combo->count() > 0 ? combo->currentData().toDouble() : std::numeric_limits<double>::quiet_NaN());
        const double defaultValue = *committedValue;
        auto applyComboValue = [combo, committedValue](double value) {
            for (int index = 0; index < combo->count(); ++index) {
                const double itemValue = combo->itemData(index).toDouble();
                if (valuesEqual(itemValue, value)) {
                    const QSignalBlocker blocker(combo);
                    combo->setCurrentIndex(index);
                    *committedValue = itemValue;
                    break;
                }
            }
            combo->clearFocus();
        };
        auto readComboValue = [combo](double *value) {
            if (value == nullptr || combo->currentIndex() < 0) {
                return false;
            }
            *value = combo->currentData().toDouble();
            return true;
        };
        if (editable && paramId >= 0) {
            QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), editor,
                             [this, combo, paramId, syncKey, editor, committedValue](int index) {
                                 if (index < 0) {
                                     return;
                                 }
                                 const double value = combo->itemData(index).toDouble();
                                 if (valuesEqual(*committedValue, value)) {
                                     syncParameterUiValue(syncKey, editor, value);
                                     return;
                                 }
                                 syncParameterUiValue(syncKey, editor, value);
                                 if (sendParameterWrite(quint16(paramId), float(value))) {
                                     *committedValue = value;
                                 }
                             });
        }
        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, items.join(QStringLiteral(" / ")));
        registerParameterUiBinding(syncKey, editor, applyComboValue, readComboValue);
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, paramId, syncKey, editor, applyComboValue]() {
                                 float readValue = 0.0f;
                                 if (!readParameterValue(quint16(paramId), &readValue)) {
                                     return;
                                 }
                                 applyComboValue(double(readValue));
                                 syncParameterUiValue(syncKey, editor, double(readValue));
                             });

            ParameterBinding binding;
            binding.paramId = quint16(paramId);
            binding.writable = editable;
            binding.readable = true;
            binding.readUiValue = readComboValue;
            binding.writeUiValue = [this, syncKey, editor, applyComboValue](double value) {
                applyComboValue(value);
                syncParameterUiValue(syncKey, editor, value);
            };
            binding.restoreDefault = [this, syncKey, editor, applyComboValue, defaultValue]() {
                applyComboValue(defaultValue);
                syncParameterUiValue(syncKey, editor, defaultValue);
            };
            m_parameterBindings.append(binding);
        }

        layout->addWidget(combo, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeFixedValue = [this, makeUploadButton, makeExplainButton](const QString &value,
                                                                      const QString &comment = {},
                                                                      const QString &parameter = {},
                                                                      int paramId = -1,
                                                                      QWidget *parent = nullptr) {
        auto *editor = new QWidget(parent);
        editor->setObjectName("paramFixedEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *label = new QLabel(value, editor);
        label->setObjectName("paramFixedValue");
        label->setProperty("editable", false);
        label->setFixedHeight(24);
        label->setMinimumWidth(ParamControlMinWidth);
        label->setMaximumWidth(ParamControlWidth);
        label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, parameter, comment, value);
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, label, value, paramId]() {
                                 float readValue = 0.0f;
                                 if (!readParameterValue(quint16(paramId), &readValue)) {
                                     return;
                                 }
                                 Q_UNUSED(readValue);
                                 label->setText(value);
                             });
        }

        layout->addWidget(label, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeEditorPage = [makeNumericEditor, pages](const QList<NumericRow> &rows, int baseParamId) {
        auto *editor = new QWidget(pages);
        editor->setObjectName("parameterEditorPage");
        editor->setAttribute(Qt::WA_StyledBackground, true);
        editor->setFocusPolicy(Qt::ClickFocus);
        auto *editorLayout = new QGridLayout(editor);
        editorLayout->setContentsMargins(18, 22, 18, 22);
        editorLayout->setHorizontalSpacing(10);
        editorLayout->setVerticalSpacing(6);

        for (int row = 0; row < rows.size(); ++row) {
            auto *name = new QLabel(rows.at(row).name, editor);
            name->setObjectName("paramEditLabel");
            name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);

            NumericRow rowSpec = rows.at(row);
            if (baseParamId >= 0) rowSpec.paramId = baseParamId + row;
            editorLayout->addWidget(name, row, 0, Qt::AlignVCenter);
            editorLayout->addWidget(makeNumericEditor(rowSpec, editor), row, 1, Qt::AlignVCenter);
        }

        editorLayout->setColumnMinimumWidth(0, 70);
        editorLayout->setColumnStretch(1, 1);
        editorLayout->setRowStretch(rows.size(), 1);
        return editor;
    };

    auto numericRow = [](const QString &name, const QString &unit, const QString &value, const QString &comment, int decimals = 0) {
        NumericRow row;
        row.name = name;
        row.unit = unit;
        row.value = value;
        row.comment = comment;
        row.decimals = decimals;
        row.syncKey = name.toLower();
        return row;
    };

    auto rangedRow = [](const QString &name,
                        const QString &unit,
                        const QString &value,
                        double minimum,
                        double maximum,
                        double step,
                        int decimals,
                        bool allowZero,
                        const QString &comment) {
        NumericRow row;
        row.name = name;
        row.unit = unit;
        row.value = value;
        row.minimum = minimum;
        row.maximum = maximum;
        row.step = step;
        row.decimals = decimals;
        row.hasRange = true;
        row.allowZero = allowZero;
        row.comment = comment;
        row.syncKey = name.toLower();
        return row;
    };

    pages->addWidget(makeEditorPage({
        rangedRow("Pole Pairs", "", "7", 2.0, 21.0, 1.0, 0, false, QStringLiteral("电机极对数")),
        numericRow("Phase Resistance", "mΩ", "0", QStringLiteral("电机相电阻"), 1),
        numericRow("D Axis Inductance", "μH", "0", QStringLiteral("电机d轴电感"), 1),
        numericRow("Q Axis Inductance", "μH", "0", QStringLiteral("电机q轴电感"), 1),
        numericRow("Flux", "mWb", "0", QStringLiteral("电机永磁体磁链"), 2),
    }, 0x0100));

    auto makeEncoderGroup = [&](const QString &title, bool onBoard, QWidget *parent) {
        auto *section = new QWidget(parent);
        section->setObjectName("parameterGroupSection");
        section->setFocusPolicy(Qt::ClickFocus);
        auto *sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(2);

        auto *titleLabel = new QLabel(title, section);
        titleLabel->setObjectName("parameterGroupTitle");
        titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        titleLabel->setFixedHeight(20);
        sectionLayout->addWidget(titleLabel);

        auto *group = new QFrame(section);
        group->setObjectName("parameterGroupBox");
        group->setFocusPolicy(Qt::ClickFocus);

        auto *groupLayout = new QVBoxLayout(group);
        groupLayout->setContentsMargins(16, 10, 16, 12);
        groupLayout->setSpacing(0);

        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);

        auto addLabel = [grid, group](const QString &text, int row) {
            auto *label = new QLabel(text, group);
            label->setObjectName("paramEditLabel");
            label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
            grid->addWidget(label, row, 0, Qt::AlignVCenter);
        };

        addLabel("Encoder Enable", 0);
        grid->addWidget(makeBinaryChoiceEditor(!onBoard,
                                               onBoard ? QStringLiteral("板载编码器使能") : QStringLiteral("外置编码器使能"),
                                               QStringLiteral("Encoder Enable"),
                                               onBoard ? QStringLiteral("On Board encoder enable") : QStringLiteral("External encoder enable"),
                                               onBoard ? 0x0105 : 0x010A,
                                               group),
                        0,
                        1,
                        Qt::AlignVCenter);

        addLabel("Type", 1);
        if (onBoard) {
            grid->addWidget(makeFixedValue("TLE5012B 15bit", QStringLiteral("板载编码器型号"), QStringLiteral("Type"), 0x0106, group), 1, 1, Qt::AlignVCenter);
        } else {
            grid->addWidget(makeCombo({"TLE5012B 15bit", "MT6816 14bit", "MT6701 14bit"},
                                      0x010B,
                                      {0.0, 1.0, 2.0},
                                      QStringLiteral("外置编码器型号"),
                                      QStringLiteral("Type"),
                                      QStringLiteral("External type"),
                                      group),
                            1,
                            1,
                            Qt::AlignVCenter);
        }

        addLabel("SPI Baudrate", 2);
        grid->addWidget(makeCombo({"10.63 Mbps", "5.31 Mbps", "2.66 Mbps"},
                                  onBoard ? 0x0107 : 0x010C,
                                  {0.0, 1.0, 2.0},
                                  onBoard ? QStringLiteral("板载编码器SPI波特率") : QStringLiteral("外置编码器SPI波特率"),
                                  QStringLiteral("SPI Baudrate"),
                                  onBoard ? QStringLiteral("On Board SPI Baudrate") : QStringLiteral("External SPI Baudrate"),
                                  group,
                                  true,
                                  1),
                        2, 1, Qt::AlignVCenter);

        addLabel("Direction", 3);
        grid->addWidget(makeCombo({"1", "-1"},
                                  onBoard ? 0x0108 : 0x010D,
                                  {1.0, -1.0},
                                  onBoard ? QStringLiteral("板载编码器方向") : QStringLiteral("外置编码器方向"),
                                  QStringLiteral("Direction"),
                                  onBoard ? QStringLiteral("On Board direction") : QStringLiteral("External direction"),
                                  group),
                        3,
                        1,
                        Qt::AlignVCenter);

        addLabel("Offset", 4);
        NumericRow offsetRow = numericRow("Offset",
                                          "",
                                          "0",
                                          onBoard ? QStringLiteral("板载编码器偏移") : QStringLiteral("外置编码器偏移"));
        offsetRow.paramId = onBoard ? 0x0109 : 0x010E;
        offsetRow.syncKey = onBoard ? QStringLiteral("On Board offset") : QStringLiteral("External offset");
        grid->addWidget(makeNumericEditor(offsetRow, group), 4, 1, Qt::AlignVCenter);

        grid->setColumnStretch(1, 1);
        groupLayout->addLayout(grid);
        sectionLayout->addWidget(group);
        return section;
    };

    auto *encoderEditor = new QWidget(pages);
    encoderEditor->setObjectName("parameterEditorPage");
    encoderEditor->setAttribute(Qt::WA_StyledBackground, true);
    encoderEditor->setFocusPolicy(Qt::ClickFocus);
    auto *encoderLayout = new QVBoxLayout(encoderEditor);
    encoderLayout->setContentsMargins(12, 22, 12, 22);
    encoderLayout->setSpacing(16);
    encoderLayout->addWidget(makeEncoderGroup("On Board", true, encoderEditor));
    encoderLayout->addWidget(makeEncoderGroup("External", false, encoderEditor));
    encoderLayout->addStretch(1);
    pages->addWidget(encoderEditor);

    auto *sensorlessEditor = new QWidget(pages);
    sensorlessEditor->setObjectName("parameterEditorPage");
    sensorlessEditor->setAttribute(Qt::WA_StyledBackground, true);
    sensorlessEditor->setFocusPolicy(Qt::ClickFocus);
    auto *sensorlessLayout = new QGridLayout(sensorlessEditor);
    sensorlessLayout->setContentsMargins(18, 22, 18, 22);
    sensorlessLayout->setHorizontalSpacing(10);
    sensorlessLayout->setVerticalSpacing(6);

    auto addSensorlessLabel = [sensorlessLayout, sensorlessEditor](const QString &text, int row) {
        auto *label = new QLabel(text, sensorlessEditor);
        label->setObjectName("paramEditLabel");
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        sensorlessLayout->addWidget(label, row, 0, Qt::AlignVCenter);
    };

    addSensorlessLabel(QStringLiteral("Sensorless Enable"), 0);
    sensorlessLayout->addWidget(makeBinaryChoiceEditor(false,
                                                      QStringLiteral("无感控制使能"),
                                                      QStringLiteral("Sensorless Enable"),
                                                      QStringLiteral("Sensorless enable"),
                                                      0x010F,
                                                      sensorlessEditor),
                                0, 1, Qt::AlignVCenter);

    // IF Speed crosses the wire as mechanical Turns/s, the same convention as
    // the other speed parameters; the firmware converts it to its internal
    // electrical rad/s with 2*pi*pole_pairs. The three times are seconds on both
    // sides, so the host applies no conversion to any of them.
    NumericRow ifSpeedRow = rangedRow("IF Speed", "Turns/s", "10", 0.5, 30.0, 0.5, 1, false,
                                      QStringLiteral("磁链观测器切入速度"));
    ifSpeedRow.paramId = 0x013D;
    addSensorlessLabel(ifSpeedRow.name, 1);
    sensorlessLayout->addWidget(makeNumericEditor(ifSpeedRow, sensorlessEditor), 1, 1, Qt::AlignVCenter);

    NumericRow ifLockRow = rangedRow("IF Lock Time", "s", "0.05", 0.01, 0.1, 0.01, 2, false,
                                     QStringLiteral("零速对齐保持时间"));
    ifLockRow.paramId = 0x013E;
    addSensorlessLabel(ifLockRow.name, 2);
    sensorlessLayout->addWidget(makeNumericEditor(ifLockRow, sensorlessEditor), 2, 1, Qt::AlignVCenter);

    NumericRow ifRampRow = numericRow("IF Ramp Time", "s", "0.5", QStringLiteral("升速斜坡时间"), 1);
    ifRampRow.step = 0.1;
    ifRampRow.paramId = 0x013F;
    addSensorlessLabel(ifRampRow.name, 3);
    sensorlessLayout->addWidget(makeNumericEditor(ifRampRow, sensorlessEditor), 3, 1, Qt::AlignVCenter);

    NumericRow ifRedragRow = rangedRow("IF Redrag Hyst", "s", "0.1", 0.01, 0.5, 0.01, 2, false,
                                       QStringLiteral("重拖迟滞时间"));
    ifRedragRow.paramId = 0x0143;
    addSensorlessLabel(ifRedragRow.name, 4);
    sensorlessLayout->addWidget(makeNumericEditor(ifRedragRow, sensorlessEditor), 4, 1, Qt::AlignVCenter);

    sensorlessLayout->setColumnStretch(1, 1);
    sensorlessLayout->setRowStretch(5, 1);
    pages->addWidget(sensorlessEditor);

    pages->addWidget(makeEditorPage({
        rangedRow("Calib Current", "A", "5", 1.0, 30.0, 1.0, 1, false, QStringLiteral("辨识和校准模式下的电流")),
        rangedRow("Max Phase Resistance", "mΩ", "500", 200.0, 5000.0, 10.0, 1, false, QStringLiteral("最大相电阻容限")),
        rangedRow("Max Phase Inductance", "μH", "2000", 1000.0, 10000.0, 0.1, 1, false, QStringLiteral("最大相电感容限")),
        rangedRow("Max Calib Duty", "", "0.30", 0.1, 0.5, 0.01, 2, false, QStringLiteral("磁链校准中IF强拖最大占空比")),
    }, 0x0110));

    pages->addWidget(makeEditorPage({
        rangedRow("Current Output Limit", "A", "5", 0.1, 40.0, 0.0, 2, false, QStringLiteral("电流输出限制")),
        rangedRow("Max Phase Current", "A", "10", 5.0, 75.0, 1.0, 1, false, QStringLiteral("最大相电流容限")),
    }, 0x0117));
    pages->addWidget(makeEditorPage({
        rangedRow("Min DC Input", "V", "13", 10.0, 16.0, 0.1, 1, false, QStringLiteral("最小母线电压容限")),
        rangedRow("Max DC Input", "V", "45", 40.0, 50.0, 0.1, 1, false, QStringLiteral("最大母线电压容限")),
    }, 0x0119));
    pages->addWidget(makeEditorPage({
        rangedRow("Speed Output Limit", "Turns/s", "10", 0.0, 400.0, 1.0, 1, false, QStringLiteral("转速输出限制")),
        rangedRow("Max Speed", "Turns/s", "300", 200.0, 400.0, 1.0, 1, false, QStringLiteral("最大转速容限")),
    }, 0x011B));
    pages->addWidget(makeEditorPage({
        rangedRow("Max Temperature", "℃", "90", 60.0, 120.0, 1.0, 1, false, QStringLiteral("最大温度容限")),
    }, 0x011D));

    auto *canEditor = new QWidget(pages);
    canEditor->setObjectName("parameterEditorPage");
    canEditor->setAttribute(Qt::WA_StyledBackground, true);
    canEditor->setFocusPolicy(Qt::ClickFocus);
    auto *canLayout = new QGridLayout(canEditor);
    canLayout->setContentsMargins(28, 22, 28, 22);
    canLayout->setHorizontalSpacing(10);
    canLayout->setVerticalSpacing(6);

    auto *nodeIdLabel = new QLabel("Node ID", canEditor);
    nodeIdLabel->setObjectName("paramEditLabel");
    nodeIdLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(nodeIdLabel, 0, 0, Qt::AlignVCenter);
    NumericRow nodeIdRow = rangedRow("Node ID", "", "0", 0.0, 7.0, 1.0, 0, false, QStringLiteral("CAN节点ID"));
    nodeIdRow.paramId = 0x011E;
    canLayout->addWidget(makeNumericEditor(nodeIdRow, canEditor), 0, 1, Qt::AlignVCenter);

    auto *baudLabel = new QLabel("Baudrate", canEditor);
    baudLabel->setObjectName("paramEditLabel");
    baudLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(baudLabel, 1, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeCombo({"100kbps", "125kbps", "200kbps", "250kbps", "500kbps", "1000kbps", "2000kbps", "2500kbps", "5000kbps"},
                                   0x011F,
                                   {100.0, 125.0, 200.0, 250.0, 500.0, 1000.0, 2000.0, 2500.0, 5000.0},
                                   QStringLiteral("CAN波特率"),
                                   QStringLiteral("Baudrate"),
                                   QStringLiteral("Baudrate"),
                                   canEditor,
                                   true,
                                   5),
                         1, 1, Qt::AlignVCenter);

    auto *timeoutLabel = new QLabel("Timeout", canEditor);
    timeoutLabel->setObjectName("paramEditLabel");
    timeoutLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(timeoutLabel, 2, 0, Qt::AlignVCenter);
    NumericRow timeoutRow = rangedRow("Timeout", "ms", "0", 50.0, 1000.0, 1.0, 0, true, QStringLiteral("CAN通信超时保护时间"));
    timeoutRow.paramId = 0x0120;
    canLayout->addWidget(makeNumericEditor(timeoutRow, canEditor), 2, 1, Qt::AlignVCenter);

    canLayout->setColumnStretch(1, 1);
    canLayout->setRowStretch(3, 1);
    pages->addWidget(canEditor);

    auto *advancedEditor = new QWidget(pages);
    advancedEditor->setObjectName("parameterEditorPage");
    advancedEditor->setAttribute(Qt::WA_StyledBackground, true);
    advancedEditor->setFocusPolicy(Qt::ClickFocus);
    auto *advancedLayout = new QVBoxLayout(advancedEditor);
    advancedLayout->setContentsMargins(12, 22, 12, 22);
    advancedLayout->setSpacing(16);

    auto *topGrid = new QGridLayout;
    topGrid->setContentsMargins(17, 0, 17, 0);
    topGrid->setHorizontalSpacing(10);
    topGrid->setVerticalSpacing(6);
    {
        auto *name = new QLabel(QStringLiteral("DQ Decoupling Enable"), advancedEditor);
        name->setObjectName("paramEditLabel");
        name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        topGrid->addWidget(name, 0, 0, Qt::AlignVCenter);
        topGrid->addWidget(makeBinaryChoiceEditor(false,
                                                  QStringLiteral("dq轴前馈解耦使能"),
                                                  QStringLiteral("DQ Decoupling Enable"),
                                                  QStringLiteral("DQ decoupling enable"),
                                                  0x0121,
                                                  advancedEditor),
                           0, 1, Qt::AlignVCenter);
    }
    topGrid->setColumnStretch(1, 1);
    advancedLayout->addLayout(topGrid);

    auto *mtpaSection = new QWidget(advancedEditor);
    mtpaSection->setObjectName("parameterGroupSection");
    mtpaSection->setFocusPolicy(Qt::ClickFocus);
    auto *mtpaSectionLayout = new QVBoxLayout(mtpaSection);
    mtpaSectionLayout->setContentsMargins(0, 0, 0, 0);
    mtpaSectionLayout->setSpacing(2);

    auto *mtpaTitle = new QLabel(QStringLiteral("MTPA/FW"), mtpaSection);
    mtpaTitle->setObjectName("parameterGroupTitle");
    mtpaTitle->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    mtpaTitle->setFixedHeight(20);
    mtpaSectionLayout->addWidget(mtpaTitle);

    auto *mtpaGroup = new QFrame(mtpaSection);
    mtpaGroup->setObjectName("parameterGroupBox");
    mtpaGroup->setFocusPolicy(Qt::ClickFocus);

    auto *mtpaGroupLayout = new QVBoxLayout(mtpaGroup);
    mtpaGroupLayout->setContentsMargins(16, 10, 16, 12);
    mtpaGroupLayout->setSpacing(0);

    auto *mtpaGrid = new QGridLayout;
    mtpaGrid->setContentsMargins(0, 0, 0, 0);
    mtpaGrid->setHorizontalSpacing(10);
    mtpaGrid->setVerticalSpacing(6);

    auto addMtpaLabel = [mtpaGrid, mtpaGroup](const QString &text, int row) {
        auto *label = new QLabel(text, mtpaGroup);
        label->setObjectName("paramEditLabel");
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        mtpaGrid->addWidget(label, row, 0, Qt::AlignVCenter);
    };

    addMtpaLabel(QStringLiteral("MTPA/Field Weakening Enable"), 0);
    mtpaGrid->addWidget(makeBinaryChoiceEditor(false,
                                               QStringLiteral("MTPA/弱磁控制使能"),
                                               QStringLiteral("MTPA/Field Weakening Enable"),
                                               QStringLiteral("MTPA/Field Weakening enable"),
                                               0x0122,
                                               mtpaGroup),
                        0, 1, Qt::AlignVCenter);

    NumericRow fwMaxCurrentRow = rangedRow("FW Max Current", "A", "5", 0.0, 40.0, 0.5, 1, false,
                                           QStringLiteral("最大弱磁电流（设0则仅启用MTPA不弱磁）"));
    fwMaxCurrentRow.paramId = 0x0152;
    addMtpaLabel(fwMaxCurrentRow.name, 1);
    mtpaGrid->addWidget(makeNumericEditor(fwMaxCurrentRow, mtpaGroup), 1, 1, Qt::AlignVCenter);

    NumericRow fwMarginRow = rangedRow("FW Voltage Margin", "", "0.90", 0.80, 0.93, 0.01, 2, false,
                                       QStringLiteral("弱磁电压利用率阈值"));
    fwMarginRow.paramId = 0x0136;
    addMtpaLabel(fwMarginRow.name, 2);
    mtpaGrid->addWidget(makeNumericEditor(fwMarginRow, mtpaGroup), 2, 1, Qt::AlignVCenter);

    NumericRow fwBwRow = rangedRow("FW Bandwidth", "rad/s", "20", 1.0, 100.0, 1.0, 1, false,
                                   QStringLiteral("弱磁电压环响应带宽"));
    fwBwRow.paramId = 0x0138;
    addMtpaLabel(fwBwRow.name, 3);
    mtpaGrid->addWidget(makeNumericEditor(fwBwRow, mtpaGroup), 3, 1, Qt::AlignVCenter);

    mtpaGrid->setColumnStretch(1, 1);
    mtpaGroupLayout->addLayout(mtpaGrid);
    mtpaSectionLayout->addWidget(mtpaGroup);
    advancedLayout->addWidget(mtpaSection);
    advancedLayout->addStretch(1);
    pages->addWidget(advancedEditor);

    auto updateMenuState = [menuButtons](QPushButton *activeButton) {
        for (auto *button : menuButtons) {
            button->setProperty("active", button == activeButton);
            button->style()->unpolish(button);
            button->style()->polish(button);
        }
    };

    for (int index = 0; index < menuButtons.size(); ++index) {
        connect(menuButtons.at(index), &QPushButton::clicked, pages, [pages, menuButtons, updateMenuState, index]() {
            pages->setCurrentIndex(index);
            updateMenuState(menuButtons.at(index));
        });
    }

    root->addWidget(editorFrame, 3);

    return panel;
}
