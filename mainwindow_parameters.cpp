#include "mainwindow.h"
#include "vectorlinkprotocol.h"

#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleValidator>
#include <QElapsedTimer>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QEventLoop>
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

bool MainWindow::readParameterValue(quint16 paramId, float *value)
{
    if (!m_serial || !m_serial->isOpen() || value == nullptr) {
        return false;
    }

    const quint8 seq = m_paramSeq++;
    const QByteArray frame = VectorLinkProtocol::buildReadParamFrame(paramId, seq);

    auto tryConsumeResponse = [this, seq, paramId, value]() -> bool {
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
                           << "param" << QString::number(paramId, 16)
                           << "seq" << seq
                           << resp.toHex(' ');
                continue;
            }
            if ((quint8(resp.at(3)) & 0xF0) != (VectorLinkProtocol::FrameTypeParam << 4) ||
                (quint8(resp.at(3)) & 0x04) == 0 ||
                quint8(resp.at(4)) != seq ||
                quint8(resp.at(6)) != VectorLinkProtocol::OpParamReadOneResp ||
                quint8(resp.at(7)) != 0 ||
                payloadLen != 6 ||
                readU16(resp, 8) != paramId) {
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

            *value = readFloat32(resp, 10);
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

    if (m_serial->write(frame) != frame.size()) {
        return false;
    }
    m_serial->flush();

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1200) {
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

QWidget *MainWindow::createParameterPanel()
{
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
    };
    constexpr int ParamControlWidth = 820;
    constexpr int ParamControlMinWidth = 180;
    constexpr int ParamActionGap = 4;
    constexpr int ParamActionButtonSize = 24;
    constexpr int ParamEditorWidth = ParamControlWidth + ParamActionGap + ParamActionButtonSize;
    constexpr int ParamEditorMinWidth = ParamControlMinWidth + ParamActionGap + ParamActionButtonSize;

    auto *panel = new QWidget;
    panel->setObjectName("parameterPanel");
    panel->setFocusPolicy(Qt::ClickFocus);

    auto *root = new QHBoxLayout(panel);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *menuPanel = new QFrame;
    menuPanel->setObjectName("parameterMenuPanel");
    menuPanel->setMinimumWidth(260);
    menuPanel->setMaximumWidth(360);

    auto *menuLayout = new QVBoxLayout(menuPanel);
    menuLayout->setContentsMargins(16, 16, 16, 16);
    menuLayout->setSpacing(12);

    const QList<QPair<QString, QString>> items = {
        {"M", "Motor"},
        {"E", "Encoder"},
        {"C", "Calibration"},
        {"I", "Current"},
        {"V", "Voltage"},
        {"S", "Speed"},
        {"T", "Temperature"},
        {"CAN", "CAN"},
    };

    QList<QPushButton *> menuButtons;
    for (const auto &item : items) {
        auto *button = new QPushButton(QString("%1   %2").arg(item.first, item.second));
        button->setObjectName("parameterMenuItem");
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumHeight(66);
        button->setFlat(true);
        button->setProperty("active", menuButtons.isEmpty());
        menuLayout->addWidget(button);
        menuButtons.append(button);
    }

    menuLayout->addStretch();
    root->addWidget(menuPanel);

    auto *pages = new QStackedWidget;
    pages->setObjectName("parameterEditor");
    pages->setFocusPolicy(Qt::ClickFocus);
    pages->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto formatValue = [](double value, int decimals) {
        QString text = QString::number(value, 'f', decimals);
        if (decimals > 0) {
            while (text.contains('.') && text.endsWith('0')) {
                text.chop(1);
            }
            if (text.endsWith('.')) {
                text.chop(1);
            }
        }
        return text;
    };

    auto makeUploadButton = []() {
        auto *button = new QPushButton;
        button->setObjectName("paramUploadButton");
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(ParamActionButtonSize, ParamActionButtonSize);
        button->setIcon(QIcon(QStringLiteral(":/upload.png")));
        button->setIconSize(QSize(20, 20));
        return button;
    };

    auto makeNumericEditor = [this, formatValue, makeUploadButton](const NumericRow &spec) {
        auto *editor = new QWidget;
        editor->setObjectName("paramNumericEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *inputFrame = new QWidget;
        inputFrame->setObjectName("paramInputFrame");
        inputFrame->setFixedHeight(24);
        inputFrame->setMinimumWidth(ParamControlMinWidth);
        inputFrame->setMaximumWidth(ParamControlWidth);
        inputFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *inputLayout = new QHBoxLayout(inputFrame);
        inputLayout->setContentsMargins(6, 0, 0, 0);
        inputLayout->setSpacing(0);

        auto *input = new QLineEdit(spec.value);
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

        bool initialOk = false;
        const double initialValue = spec.value.toDouble(&initialOk);
        auto committedValue = std::make_shared<double>(initialOk ? initialValue : std::numeric_limits<double>::quiet_NaN());

        inputLayout->addWidget(input, 0, Qt::AlignVCenter);

        auto *unitLabel = new QLabel(spec.unit);
        unitLabel->setObjectName("paramInputUnit");
        unitLabel->setVisible(!spec.unit.isEmpty());
        inputLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
        inputLayout->addStretch(1);

        auto *buttonColumn = new QWidget;
        buttonColumn->setObjectName("paramStepButtons");
        buttonColumn->setFixedSize(24, 22);
        auto *buttonLayout = new QVBoxLayout(buttonColumn);
        buttonLayout->setContentsMargins(5, 0, 7, 0);
        buttonLayout->setSpacing(0);

        auto makeStepButton = [](const QString &text) {
            auto *button = new QPushButton(text);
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

        auto normalizeAndCommit = [this, input, spec, formatValue, committedValue, setInputTextAndResize]() {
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
            }

            bool normalizedOk = false;
            const double normalizedValue = input->text().toDouble(&normalizedOk);
            if (!normalizedOk || spec.paramId < 0 || valuesEqual(*committedValue, normalizedValue)) {
                return;
            }

            if (sendParameterWrite(quint16(spec.paramId), float(normalizedValue))) {
                *committedValue = normalizedValue;
            }
        };
        QObject::connect(input, &QLineEdit::editingFinished, editor, normalizeAndCommit);

        auto *uploadButton = makeUploadButton();
        if (spec.paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, input, spec, formatValue, committedValue, setInputTextAndResize]() {
                                 float readValue = 0.0f;
                                 if (!readParameterValue(quint16(spec.paramId), &readValue)) {
                                     return;
                                 }
                                 const QString text = formatValue(double(readValue), spec.decimals);
                                 const QSignalBlocker blocker(input);
                                 setInputTextAndResize(text);
                                 bool ok = false;
                                 const double committed = text.toDouble(&ok);
                                 if (ok) {
                                     *committedValue = committed;
                                 }
                                 input->clearFocus();
                             });
        }

        layout->addWidget(inputFrame, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);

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

    auto makeCombo = [this, makeUploadButton](const QStringList &items,
                                              int paramId = -1,
                                              const QList<double> &values = {}) {
        auto *editor = new QWidget;
        editor->setObjectName("paramComboEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *combo = new QComboBox;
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
        if (paramId >= 0) {
            QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), editor,
                             [this, combo, paramId, committedValue](int index) {
                                 if (index < 0) {
                                     return;
                                 }
                                 const double value = combo->itemData(index).toDouble();
                                 if (valuesEqual(*committedValue, value)) {
                                     return;
                                 }
                                 if (sendParameterWrite(quint16(paramId), float(value))) {
                                     *committedValue = value;
                                 }
                             });
        }
        auto *uploadButton = makeUploadButton();
        if (paramId >= 0) {
            QObject::connect(uploadButton, &QPushButton::clicked, editor,
                             [this, combo, paramId, committedValue]() {
                                 float readValue = 0.0f;
                                 if (!readParameterValue(quint16(paramId), &readValue)) {
                                     return;
                                 }
                                 for (int index = 0; index < combo->count(); ++index) {
                                     const double itemValue = combo->itemData(index).toDouble();
                                     if (valuesEqual(itemValue, double(readValue))) {
                                         const QSignalBlocker blocker(combo);
                                         combo->setCurrentIndex(index);
                                         *committedValue = itemValue;
                                         break;
                                     }
                                 }
                             });
        }

        layout->addWidget(combo, 1, Qt::AlignVCenter);
        layout->addSpacing(ParamActionGap);
        layout->addWidget(uploadButton, 0, Qt::AlignVCenter);
        return editor;
    };

    auto makeFixedValue = [this, makeUploadButton](const QString &value, int paramId = -1) {
        auto *editor = new QWidget;
        editor->setObjectName("paramFixedEditor");
        editor->setFixedHeight(24);
        editor->setMinimumWidth(ParamEditorMinWidth);
        editor->setMaximumWidth(ParamEditorWidth);
        editor->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto *layout = new QHBoxLayout(editor);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);

        auto *label = new QLabel(value);
        label->setObjectName("paramFixedValue");
        label->setFixedHeight(24);
        label->setMinimumWidth(ParamControlMinWidth);
        label->setMaximumWidth(ParamControlWidth);
        label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        auto *uploadButton = makeUploadButton();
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
        return editor;
    };

    auto makeEditorPage = [makeNumericEditor](const QList<NumericRow> &rows, int baseParamId) {
        auto *editor = new QWidget;
        editor->setFocusPolicy(Qt::ClickFocus);
        auto *editorLayout = new QGridLayout(editor);
        editorLayout->setContentsMargins(28, 22, 28, 22);
        editorLayout->setHorizontalSpacing(10);
        editorLayout->setVerticalSpacing(6);

        for (int row = 0; row < rows.size(); ++row) {
            auto *name = new QLabel(rows.at(row).name);
            name->setObjectName("paramEditLabel");
            name->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);

            NumericRow rowSpec = rows.at(row);
            rowSpec.paramId = baseParamId >= 0 ? baseParamId + row : -1;
            editorLayout->addWidget(name, row, 0, Qt::AlignVCenter);
            editorLayout->addWidget(makeNumericEditor(rowSpec), row, 1, Qt::AlignVCenter);
        }

        editorLayout->setColumnMinimumWidth(0, 70);
        editorLayout->setColumnStretch(1, 1);
        editorLayout->setRowStretch(rows.size(), 1);
        return editor;
    };

    pages->addWidget(makeEditorPage({
        {"极对数", "", "7"},
        {"相电阻", "mΩ", ""},
        {"d轴电感", "μH", ""},
        {"q轴电感", "μH", ""},
        {"磁链", "mWb", ""},
    }, 0x0100));

    auto makeEncoderGroup = [&](const QString &title, bool onBoard) {
        auto *section = new QWidget;
        section->setObjectName("parameterGroupSection");
        section->setFocusPolicy(Qt::ClickFocus);
        auto *sectionLayout = new QVBoxLayout(section);
        sectionLayout->setContentsMargins(0, 0, 0, 0);
        sectionLayout->setSpacing(2);

        auto *titleLabel = new QLabel(title);
        titleLabel->setObjectName("parameterGroupTitle");
        titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        titleLabel->setFixedHeight(20);
        sectionLayout->addWidget(titleLabel);

        auto *group = new QFrame;
        group->setObjectName("parameterGroupBox");
        group->setFocusPolicy(Qt::ClickFocus);

        auto *groupLayout = new QVBoxLayout(group);
        groupLayout->setContentsMargins(16, 10, 16, 12);
        groupLayout->setSpacing(0);

        auto *grid = new QGridLayout;
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);

        auto addLabel = [grid](const QString &text, int row) {
            auto *label = new QLabel(text);
            label->setObjectName("paramEditLabel");
            label->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
            grid->addWidget(label, row, 0, Qt::AlignVCenter);
        };

        addLabel("型号", 0);
        if (onBoard) {
            grid->addWidget(makeFixedValue("TLE5012B 15bit", 0x0200), 0, 1, Qt::AlignVCenter);
        } else {
            grid->addWidget(makeCombo({"TLE5012B 15bit", "MT6816 14bit", "MT6701 14bit"}, 0x0210, {0.0, 1.0, 2.0}), 0, 1, Qt::AlignVCenter);
        }

        addLabel("方向", 1);
        grid->addWidget(makeCombo({"1", "-1"}, onBoard ? 0x0201 : 0x0211, {1.0, -1.0}), 1, 1, Qt::AlignVCenter);

        addLabel("偏移", 2);
        grid->addWidget(makeNumericEditor({"偏移", "", "0", 0.0, 0.0, 0.0, 0, false, false, onBoard ? 0x0202 : 0x0212}), 2, 1, Qt::AlignVCenter);

        grid->setColumnStretch(1, 1);
        groupLayout->addLayout(grid);
        sectionLayout->addWidget(group);
        return section;
    };

    auto *encoderEditor = new QWidget;
    encoderEditor->setFocusPolicy(Qt::ClickFocus);
    auto *encoderLayout = new QVBoxLayout(encoderEditor);
    encoderLayout->setContentsMargins(12, 22, 12, 22);
    encoderLayout->setSpacing(16);
    encoderLayout->addWidget(makeEncoderGroup("On Board", true));
    encoderLayout->addWidget(makeEncoderGroup("External", false));
    encoderLayout->addStretch(1);
    pages->addWidget(encoderEditor);

    pages->addWidget(makeEditorPage({
        {"校准电流", "A", "5", 1.0, 30.0, 1.0, 0, true, false},
        {"最大相电阻容限", "mΩ", "500", 200.0, 5000.0, 10.0, 0, true, false},
        {"最大相电感容限", "mH", "2", 1.0, 10.0, 0.1, 1, true, false},
    }, 0x0300));

    pages->addWidget(makeEditorPage({
        {"A相偏移", "", ""},
        {"B相偏移", "", ""},
        {"C相偏移", "", ""},
        {"输出电流限制", "A", "5", 0.5, 50.0, 0.1, 1, true, false},
        {"最大相电流", "A", "10", 5.0, 75.0, 1.0, 0, true, false},
    }, 0x0400));
    pages->addWidget(makeEditorPage({
        {"最小供电电压", "V", "13", 10.0, 16.0, 0.1, 1, true, false},
        {"最大供电电压", "V", "30", 28.0, 32.0, 0.1, 1, true, false},
    }, 0x0500));
    pages->addWidget(makeEditorPage({
        {"转速限制", "Turns/s", "50", 0.0, 400.0, 1.0, 0, true, false},
        {"最大转速", "Turns/s", "300", 200.0, 400.0, 1.0, 0, true, false},
    }, 0x0600));
    pages->addWidget(makeEditorPage({
        {"最高允许温度", "℃", "90", 60.0, 120.0, 1.0, 0, true, false},
    }, 0x0700));

    auto *canEditor = new QWidget;
    canEditor->setFocusPolicy(Qt::ClickFocus);
    auto *canLayout = new QGridLayout(canEditor);
    canLayout->setContentsMargins(28, 22, 28, 22);
    canLayout->setHorizontalSpacing(10);
    canLayout->setVerticalSpacing(6);

    auto *nodeIdLabel = new QLabel("节点ID");
    nodeIdLabel->setObjectName("paramEditLabel");
    nodeIdLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(nodeIdLabel, 0, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeNumericEditor({"节点ID", "", "0", 0.0, 7.0, 1.0, 0, true, false, 0x0800}), 0, 1, Qt::AlignVCenter);

    auto *baudLabel = new QLabel("波特率");
    baudLabel->setObjectName("paramEditLabel");
    baudLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(baudLabel, 1, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeCombo({"100kbps", "125kbps", "200kbps", "250kbps", "500kbps", "1000kbps", "2000kbps", "2500kbps", "5000kbps"},
                                   0x0801,
                                   {100.0, 125.0, 200.0, 250.0, 500.0, 1000.0, 2000.0, 2500.0, 5000.0}),
                         1, 1, Qt::AlignVCenter);

    auto *timeoutLabel = new QLabel("超时保护");
    timeoutLabel->setObjectName("paramEditLabel");
    timeoutLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    canLayout->addWidget(timeoutLabel, 2, 0, Qt::AlignVCenter);
    canLayout->addWidget(makeNumericEditor({"超时保护", "ms", "0", 50.0, 1000.0, 1.0, 0, true, true, 0x0802}), 2, 1, Qt::AlignVCenter);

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
