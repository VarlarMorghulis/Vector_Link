#include "mainwindow.h"
#include "vectorlinkprotocol.h"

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
#include <QMessageBox>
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

        if (isChecked()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(17, 24, 39));
            painter.drawEllipse(outer);

            const qreal innerSide = side * 0.42;
            painter.setBrush(Qt::white);
            painter.drawEllipse(QRectF(center.x() - innerSide / 2.0,
                                       center.y() - innerSide / 2.0,
                                       innerSide,
                                       innerSide));
            return;
        }

        QPen pen(QColor(17, 24, 39));
        pen.setWidthF(1.2);
        painter.setPen(pen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(outer.adjusted(0.6, 0.6, -0.6, -0.6));
    }
};

QRect effectiveDarkBounds(const QImage &image)
{
    QRect bounds;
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

            const QRect pointRect(x, y, 1, 1);
            bounds = bounds.isNull() ? pointRect : bounds.united(pointRect);
        }
    }
    return bounds;
}

QPixmap makeBinaryChoicePixmap(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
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
    return pixmap;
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
    m_serial->flush();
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
        while (m_paramRxBuffer.size() >= 10) {
            const int sof = m_paramRxBuffer.indexOf(QByteArray::fromRawData("\xA5\x5A", 2));
            if (sof < 0) {
                m_paramRxBuffer.clear();
                return false;
            }
            if (sof > 0) {
                m_paramRxBuffer.remove(0, sof);
            }
            if (m_paramRxBuffer.size() < 10) {
                return false;
            }

            const int payloadLen = quint8(m_paramRxBuffer.at(5));
            if (payloadLen > 52) {
                m_paramRxBuffer.remove(0, 2);
                continue;
            }

            const int frameLen = 10 + payloadLen;
            if (m_paramRxBuffer.size() < frameLen) {
                return false;
            }

            const QByteArray resp = m_paramRxBuffer.left(frameLen);
            m_paramRxBuffer.remove(0, frameLen);
            const quint16 rxCrc = readU16(resp, frameLen - 2);
            if (rxCrc != VectorLinkProtocol::crc16Ccitt(resp.mid(2, 6 + payloadLen))) {
                qWarning() << "Drop Vector Link PARAM response: CRC mismatch"
                           << "seq" << seq
                           << resp.toHex(' ');
                continue;
            }
            if ((quint8(resp.at(3)) & 0xF0) != (VectorLinkProtocol::FrameTypeParam << 4) ||
                (quint8(resp.at(3)) & 0x04) == 0 ||
                quint8(resp.at(4)) != seq ||
                quint8(resp.at(6)) != expectedOp ||
                payloadLen != expectedPayloadLen ||
                (expectParamId && readU16(resp, 8) != paramId)) {
                qWarning() << "Drop Vector Link frame while reading PARAM"
                           << "wantedParam" << QString::number(paramId, 16)
                           << "wantedSeq" << seq
                           << "type" << QString::number(quint8(resp.at(3)), 16)
                           << "seq" << quint8(resp.at(4))
                           << "op" << QString::number(quint8(resp.at(6)), 16)
                           << "status" << quint8(resp.at(7))
                           << "payloadLen" << payloadLen
                           << "frame" << resp.toHex(' ');
                continue;
            }

            if (status) {
                *status = quint8(resp.at(7));
            }
            if (value && expectedPayloadLen >= 6) {
                *value = readFloat32(resp, 10);
            }
            return true;
        }

        return false;
    };

    if (m_serial->bytesAvailable() > 0) {
        m_paramRxBuffer.append(m_serial->readAll());
        if (tryConsumeResponse()) {
            return true;
        }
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

bool MainWindow::sendParameterWriteConfirmed(quint16 paramId, float value, float *confirmedValue)
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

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

    if (status != 0) {
        return false;
    }
    if (confirmedValue) {
        *confirmedValue = responseValue;
    }
    return true;
}

bool MainWindow::saveParametersToFlash()
{
    if (!m_serial || !m_serial->isOpen()) {
        return false;
    }

    const quint8 seq = m_paramSeq++;
    const QByteArray frame = VectorLinkProtocol::buildSaveParamFrame(seq);
    if (m_serial->write(frame) != frame.size()) {
        return false;
    }
    m_serial->flush();

    quint8 status = 0;
    if (!waitForParameterResponse(seq,
                                  VectorLinkProtocol::OpParamSaveResp,
                                  0,
                                  false,
                                  0,
                                  nullptr,
                                  &status,
                                  1200)) {
        return false;
    }

    return status == 0;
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

void MainWindow::registerParameterUiBinding(const QString &key, QObject *owner, std::function<void(double)> writeUiValue)
{
    if (key.trimmed().isEmpty() || owner == nullptr || !writeUiValue) {
        return;
    }

    ParameterUiBinding binding;
    binding.key = key.trimmed();
    binding.owner = owner;
    binding.writeUiValue = std::move(writeUiValue);
    m_parameterUiBindings.append(binding);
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
        QMessageBox::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再更新参数。"));
        return;
    }

    setParameterActionButtonsEnabled(false);
    for (const auto &binding : std::as_const(m_parameterBindings)) {
        if (!binding.writable || !binding.readUiValue) {
            continue;
        }

        double uiValue = 0.0;
        if (!binding.readUiValue(&uiValue)) {
            setParameterActionButtonsEnabled(true);
            QMessageBox::warning(this, QString::fromUtf8("参数内容不完整"), QString::fromUtf8("请检查参数内容后重试。"));
            return;
        }

        float confirmedValue = 0.0f;
        if (!sendParameterWriteConfirmed(binding.paramId, float(uiValue), &confirmedValue)) {
            setParameterActionButtonsEnabled(true);
            QMessageBox::warning(this, QString::fromUtf8("参数更新失败"), QString::fromUtf8("参数更新失败，请检查设备连接后重试。"));
            return;
        }

        if (binding.writeUiValue) {
            binding.writeUiValue(double(confirmedValue));
        }
    }

    if (!saveParametersToFlash()) {
        setParameterActionButtonsEnabled(true);
        QMessageBox::warning(this, QString::fromUtf8("参数保存失败"), QString::fromUtf8("参数保存失败，请检查设备连接后重试。"));
        return;
    }

    setParameterActionButtonsEnabled(true);
    QMessageBox::information(this, QString::fromUtf8("参数已保存"), QString::fromUtf8("参数已更新并保存。"));
}

void MainWindow::uploadAllParameters()
{
    ensureParameterPanelCreated();

    if (!m_serial || !m_serial->isOpen()) {
        QMessageBox::warning(this, QString::fromUtf8("设备未连接"), QString::fromUtf8("请先连接设备后再读取参数。"));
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
            QMessageBox::warning(this, QString::fromUtf8("参数读取失败"), QString::fromUtf8("参数读取失败，请检查设备连接后重试。"));
            return;
        }

        binding.writeUiValue(double(readValue));
    }

    setParameterActionButtonsEnabled(true);
    QMessageBox::information(this, QString::fromUtf8("参数已读取"), QString::fromUtf8("已读取设备当前参数。"));
}

QWidget *MainWindow::createParameterPanel()
{
    m_parameterBindings.clear();
    m_parameterUiBindings.clear();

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
    root->setSpacing(0);

    auto *menuPanel = new QFrame(panel);
    menuPanel->setObjectName("parameterMenuPanel");
    menuPanel->setMinimumWidth(190);
    menuPanel->setMaximumWidth(240);

    auto *menuLayout = new QVBoxLayout(menuPanel);
    menuLayout->setContentsMargins(12, 12, 12, 12);
    menuLayout->setSpacing(8);

    const QStringList items = {
        "Motor",
        "Encoder",
        "Calibration",
        "Current",
        "Voltage",
        "Speed",
        "Temperature",
        "CAN",
    };

    QList<QPushButton *> menuButtons;
    const QIcon menuIcon(QStringLiteral(":/param_menu_gear.png"));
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

    auto *pages = new QStackedWidget(panel);
    pages->setObjectName("parameterEditor");
    pages->setFocusPolicy(Qt::ClickFocus);
    pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto formatValue = [](double value, int decimals) {
        return QString::number(value, 'f', decimals);
    };

    auto makeUploadButton = [](QWidget *parent) {
        auto *button = new QPushButton(parent);
        button->setObjectName("paramUploadButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        button->setIcon(QIcon(QStringLiteral(":/upload.png")));
        button->setIconSize(QSize(20, 20));
        return button;
    };

    auto makeExplainButton = [](QWidget *parent, const QString &comment) {
        auto *button = new QPushButton(parent);
        button->setObjectName("paramExplainButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        button->setIcon(QIcon(QStringLiteral(":/param_explain.png")));
        button->setIconSize(QSize(20, 20));
        button->setToolTip(comment);
        return button;
    };

    auto makeBinaryChoiceEditor = [this, makeUploadButton, makeExplainButton](bool defaultEnabled,
                                                                              const QString &comment,
                                                                              const QString &syncKey,
                                                                              QWidget *parent = nullptr) {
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

        choiceLayout->addWidget(enableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(enableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(230);
        choiceLayout->addWidget(disableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(6);
        choiceLayout->addWidget(disableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addStretch(1);

        registerParameterUiBinding(syncKey, editor, applyChoice);
        QObject::connect(enableButton, &QAbstractButton::clicked, editor, [this, syncKey, editor, applyChoice]() {
            applyChoice(1.0);
            syncParameterUiValue(syncKey, editor, 1.0);
        });
        QObject::connect(disableButton, &QAbstractButton::clicked, editor, [this, syncKey, editor, applyChoice]() {
            applyChoice(0.0);
            syncParameterUiValue(syncKey, editor, 0.0);
        });

        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, comment);
        layout->addWidget(choicePanel, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(explainButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeNumericEditor = [this, formatValue, makeUploadButton, makeExplainButton](const NumericRow &spec,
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
        inputLayout->setContentsMargins(6, 0, 0, 0);
        inputLayout->setSpacing(0);

        bool initialOk = false;
        const double initialValue = spec.value.toDouble(&initialOk);
        const QString initialText = initialOk ? formatValue(initialValue, spec.decimals) : spec.value;
        auto *input = new QLineEdit(initialText, inputFrame);
        input->setObjectName("paramEditInput");
        input->setFrame(false);
        input->setFixedHeight(22);
        input->setTextMargins(0, 0, 0, 0);
        if (spec.hasRange) {
            auto *validator = new QDoubleValidator(spec.allowZero ? 0.0 : spec.minimum,
                                                   spec.maximum,
                                                   spec.decimals,
                                                   input);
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
        buttonColumn->setFixedSize(24, 22);
        auto *buttonLayout = new QVBoxLayout(buttonColumn);
        buttonLayout->setContentsMargins(5, 0, 7, 0);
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
                } else {
                    value = qBound(spec.minimum, value, spec.maximum);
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
        auto *explainButton = makeExplainButton(editor, spec.comment);
        registerParameterUiBinding(spec.syncKey, editor, applyValueToUi);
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
            binding.writable = true;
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

        if (spec.hasRange && spec.step > 0.0) {
            auto adjustValue = [input, spec, formatValue, setInputTextAndResize](int direction) {
                bool ok = false;
                double value = input->text().toDouble(&ok);
                if (!ok) {
                    value = spec.allowZero ? 0.0 : spec.minimum;
                }

                double next = value + direction * spec.step;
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
                                              const QString &syncKey = {},
                                              QWidget *parent = nullptr) {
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
        combo->setFixedHeight(24);
        combo->setMinimumWidth(ParamControlMinWidth);
        combo->setMaximumWidth(ParamControlWidth);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        for (int index = 0; index < items.size(); ++index) {
            const double value = index < values.size() ? values.at(index) : double(index);
            combo->addItem(items.at(index), value);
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
        if (paramId >= 0) {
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
        auto *explainButton = makeExplainButton(editor, comment);
        registerParameterUiBinding(syncKey, editor, applyComboValue);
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
            binding.writable = true;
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
        label->setFixedHeight(24);
        label->setMinimumWidth(ParamControlMinWidth);
        label->setMaximumWidth(ParamControlWidth);
        label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        auto *uploadButton = makeUploadButton(editor);
        auto *explainButton = makeExplainButton(editor, comment);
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
            rowSpec.paramId = baseParamId >= 0 ? baseParamId + row : -1;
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
        row.syncKey = name;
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
        row.syncKey = name;
        return row;
    };

    pages->addWidget(makeEditorPage({
        numericRow("pole pairs", "", "7", QStringLiteral("电机极对数")),
        numericRow("phase resistance", "mΩ", "0", QStringLiteral("电机相电阻"), 1),
        numericRow("d axis inductance", "μH", "0", QStringLiteral("电机d轴电感"), 1),
        numericRow("q axis inductance", "μH", "0", QStringLiteral("电机q轴电感"), 1),
        numericRow("flux", "mWb", "0", QStringLiteral("电机永磁体磁链"), 1),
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

        addLabel("encoder enable", 0);
        grid->addWidget(makeBinaryChoiceEditor(!onBoard,
                                               onBoard ? QStringLiteral("板载编码器使能") : QStringLiteral("外置编码器使能"),
                                               onBoard ? QStringLiteral("On Board encoder enable") : QStringLiteral("External encoder enable"),
                                               group),
                        0,
                        1,
                        Qt::AlignVCenter);

        addLabel("type", 1);
        if (onBoard) {
            grid->addWidget(makeFixedValue("TLE5012B 15bit", QStringLiteral("板载编码器型号"), -1, group), 1, 1, Qt::AlignVCenter);
        } else {
            grid->addWidget(makeCombo({"TLE5012B 15bit", "MT6816 14bit", "MT6701 14bit"},
                                      0x0210,
                                      {0.0, 1.0, 2.0},
                                      QStringLiteral("外置编码器型号"),
                                      QStringLiteral("External type"),
                                      group),
                            1,
                            1,
                            Qt::AlignVCenter);
        }

        addLabel("direction", 2);
        grid->addWidget(makeCombo({"1", "-1"},
                                  onBoard ? 0x0201 : 0x0211,
                                  {1.0, -1.0},
                                  onBoard ? QStringLiteral("板载编码器方向") : QStringLiteral("外置编码器方向"),
                                  onBoard ? QStringLiteral("On Board direction") : QStringLiteral("External direction"),
                                  group),
                        2,
                        1,
                        Qt::AlignVCenter);

        addLabel("offset", 3);
        NumericRow offsetRow = numericRow("offset",
                                          "",
                                          "0",
                                          onBoard ? QStringLiteral("板载编码器偏移") : QStringLiteral("外置编码器偏移"));
        offsetRow.paramId = onBoard ? 0x0202 : 0x0212;
        offsetRow.syncKey = onBoard ? QStringLiteral("On Board offset") : QStringLiteral("External offset");
        grid->addWidget(makeNumericEditor(offsetRow, group), 3, 1, Qt::AlignVCenter);

        grid->setColumnStretch(1, 1);
        groupLayout->addLayout(grid);
        sectionLayout->addWidget(group);
        return section;
    };

    auto *encoderEditor = new QWidget(pages);
    encoderEditor->setFocusPolicy(Qt::ClickFocus);
    auto *encoderLayout = new QVBoxLayout(encoderEditor);
    encoderLayout->setContentsMargins(12, 22, 12, 22);
    encoderLayout->setSpacing(16);
    encoderLayout->addWidget(makeEncoderGroup("On Board", true, encoderEditor));
    encoderLayout->addWidget(makeEncoderGroup("External", false, encoderEditor));
    encoderLayout->addStretch(1);
    pages->addWidget(encoderEditor);

    pages->addWidget(makeEditorPage({
        rangedRow("calib current", "A", "5", 1.0, 30.0, 1.0, 1, false, QStringLiteral("辨识和校准模式下的电流")),
        rangedRow("max phase resistance", "mΩ", "500", 200.0, 5000.0, 10.0, 1, false, QStringLiteral("最大相电阻容限")),
        rangedRow("max phase inductance", "mH", "2", 1.0, 10.0, 0.1, 1, false, QStringLiteral("最大相电感容限")),
    }, 0x0300));

    pages->addWidget(makeEditorPage({
        numericRow("current offset A", "", "2048", QStringLiteral("A相电流采样零偏")),
        numericRow("current offset B", "", "2048", QStringLiteral("B相电流采样零偏")),
        numericRow("current offset C", "", "2048", QStringLiteral("C相电流采样零偏")),
        rangedRow("current output limit", "A", "5", 0.5, 50.0, 0.1, 1, false, QStringLiteral("电流输出限制")),
        rangedRow("max phase current", "A", "10", 5.0, 75.0, 1.0, 1, false, QStringLiteral("最大相电流容限")),
    }, 0x0400));
    pages->addWidget(makeEditorPage({
        rangedRow("min dc input", "V", "13", 10.0, 16.0, 0.1, 1, false, QStringLiteral("最小母线电压容限")),
        rangedRow("max dc input", "V", "30", 28.0, 32.0, 0.1, 1, false, QStringLiteral("最大母线电压容限")),
    }, 0x0500));
    pages->addWidget(makeEditorPage({
        rangedRow("speed output limit", "Turns/s", "10", 0.0, 400.0, 1.0, 1, false, QStringLiteral("转速输出限制")),
        rangedRow("max speed", "Turns/s", "300", 200.0, 400.0, 1.0, 1, false, QStringLiteral("最大转速容限")),
    }, 0x0600));
    pages->addWidget(makeEditorPage({
        rangedRow("max temperature", "℃", "90", 60.0, 120.0, 1.0, 1, false, QStringLiteral("最大温度容限")),
    }, 0x0700));

    auto *canEditor = new QWidget(pages);
    canEditor->setFocusPolicy(Qt::ClickFocus);
    auto *canLayout = new QGridLayout(canEditor);
    canLayout->setContentsMargins(28, 22, 28, 22);
    canLayout->setHorizontalSpacing(10);
    canLayout->setVerticalSpacing(6);

    auto *nodeIdLabel = new QLabel("node ID", canEditor);
    nodeIdLabel->setObjectName("paramEditLabel");
    nodeIdLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(nodeIdLabel, 0, 0, Qt::AlignVCenter);
    NumericRow nodeIdRow = rangedRow("node ID", "", "0", 0.0, 7.0, 1.0, 0, false, QStringLiteral("CAN节点ID"));
    nodeIdRow.paramId = 0x0800;
    canLayout->addWidget(makeNumericEditor(nodeIdRow, canEditor), 0, 1, Qt::AlignVCenter);

    auto *baudLabel = new QLabel("baudrate", canEditor);
    baudLabel->setObjectName("paramEditLabel");
    baudLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(baudLabel, 1, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeCombo({"100kbps", "125kbps", "200kbps", "250kbps", "500kbps", "1000kbps", "2000kbps", "2500kbps", "5000kbps"},
                                   0x0801,
                                   {100.0, 125.0, 200.0, 250.0, 500.0, 1000.0, 2000.0, 2500.0, 5000.0},
                                   QStringLiteral("CAN波特率"),
                                   QStringLiteral("baudrate"),
                                   canEditor),
                         1, 1, Qt::AlignVCenter);

    auto *timeoutLabel = new QLabel("timeout", canEditor);
    timeoutLabel->setObjectName("paramEditLabel");
    timeoutLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(timeoutLabel, 2, 0, Qt::AlignVCenter);
    NumericRow timeoutRow = rangedRow("timeout", "ms", "0", 50.0, 1000.0, 1.0, 0, true, QStringLiteral("CAN通信超时保护时间"));
    timeoutRow.paramId = 0x0802;
    canLayout->addWidget(makeNumericEditor(timeoutRow, canEditor), 2, 1, Qt::AlignVCenter);

    canLayout->setColumnStretch(1, 1);
    canLayout->setRowStretch(3, 1);
    pages->addWidget(canEditor);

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

    root->addWidget(pages, 3);

    return panel;
}
