#include "binarychoicebutton.h"
#include "mainwindow.h"
#include "channelwidgets.h"
#include "numericinput.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

#include <QAbstractButton>
#include <QCoreApplication>
#include <QDoubleValidator>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QObject>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
constexpr int SliderResolution = 10000;

class DebugTabWheelFilter final : public QObject
{
public:
    explicit DebugTabWheelFilter(QScrollBar *scrollBar, QObject *parent = nullptr)
        : QObject(parent)
        , m_scrollBar(scrollBar)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched)
        if (event->type() != QEvent::Wheel || !m_scrollBar) {
            return false;
        }

        auto *wheel = static_cast<QWheelEvent *>(event);
        const int delta = !wheel->angleDelta().isNull() ? wheel->angleDelta().y() : wheel->pixelDelta().y();
        if (delta == 0) {
            return true;
        }

        const int direction = delta < 0 ? 1 : -1;
        m_scrollBar->setValue(m_scrollBar->value() + direction * 120);
        return true;
    }

private:
    QScrollBar *m_scrollBar = nullptr;
};

class DebugSliderDragFilter final : public QObject
{
public:
    DebugSliderDragFilter(std::shared_ptr<bool> dragAborted,
                          QSlider *slider,
                          std::function<void()> onReleaseResync,
                          QObject *parent = nullptr)
        : QObject(parent)
        , m_dragAborted(std::move(dragAborted))
        , m_slider(slider)
        , m_onReleaseResync(std::move(onReleaseResync))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched)
        if (!m_dragAborted || !event) {
            return false;
        }

        switch (event->type()) {
        case QEvent::MouseButtonPress:
            *m_dragAborted = false;
            return false;
        case QEvent::MouseMove:
            if (*m_dragAborted) {
                return true;
            }
            return false;
        case QEvent::MouseButtonRelease:
            if (*m_dragAborted) {
                QTimer::singleShot(0, m_slider, [dragAborted = m_dragAborted, resync = m_onReleaseResync]() {
                    *dragAborted = false;
                    if (resync) {
                        resync();
                    }
                });
            }
            return false;
        default:
            return false;
        }
    }

private:
    std::shared_ptr<bool> m_dragAborted;
    QSlider *m_slider = nullptr;
    std::function<void()> m_onReleaseResync;
};


struct DebugParamSpec
{
    const char *name = "";
    const char *value = "0";
    const char *unit = "";
    const char *comment = "";
    const char *syncKey = "";
    double minimum = 0.0;
    double maximum = 0.0;
    bool hasRange = false;
    int decimals = 2;
    const char *enumValues = "";
    bool editable = true;
    int paramId = -1;
    // Some editable rows (currently the position zero point) must not be pushed
    // to the device by the Run sequence; they are only written on explicit user
    // input or the dedicated zero-set command.
    bool runtimeWrite = true;
    // Shared by the editor, the Run binding and the slider across copies of this spec.
    std::shared_ptr<double> outputLimit = {};
    double lower() const { return outputLimit ? -*outputLimit : minimum; }
    double upper() const { return outputLimit ? *outputLimit : maximum; }
    bool accepts(double v) const {
        return std::isfinite(float(v)) && (!hasRange || (v >= lower() && v <= upper()));
    }
};

struct DebugModeSpec
{
    const char *title = "";
    QList<DebugParamSpec> params;
    int refIndex = -1;
    double minimum = 0.0;
    double maximum = 0.0;
    int decimals = 2;
    const char *sliderUnit = "";
};

struct DebugRuntimeBinding
{
    quint16 paramId = 0;
    std::function<bool(float *)> readValue;
};

QFrame *makeCard(QWidget *parent = nullptr)
{
    auto *card = new QFrame(parent);
    card->setObjectName("card");
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QString formatDebugValue(double value, int decimals)
{
    return QString::number(value, 'f', decimals);
}

QString debugAllowedValues(const DebugParamSpec &spec)
{
    const QString enumerated = QString::fromLatin1(spec.enumValues);
    if (!enumerated.isEmpty()) {
        return enumerated.split(QLatin1Char(';'), Qt::SkipEmptyParts).join(QStringLiteral(" / "));
    }
    if (!spec.hasRange) {
        return QString();
    }
    const QString unit = spec.unit[0] == '\0' ? QString() : QStringLiteral(" ") + QString::fromUtf8(spec.unit);
    return formatDebugValue(spec.lower(), spec.decimals) + QStringLiteral(" - ") +
           formatDebugValue(spec.upper(), spec.decimals) + unit;
}

bool valuesEqual(double lhs, double rhs)
{
    return std::abs(lhs - rhs) < 1e-6;
}

double sliderToValue(int sliderValue, double minimum, double maximum)
{
    if (maximum <= minimum) {
        return minimum;
    }
    const double ratio = double(sliderValue) / double(SliderResolution);
    return minimum + ratio * (maximum - minimum);
}

int valueToSlider(double value, double minimum, double maximum)
{
    if (maximum <= minimum) {
        return 0;
    }
    const double clamped = std::clamp(value, minimum, maximum);
    const double ratio = (clamped - minimum) / (maximum - minimum);
    return int(std::lround(ratio * SliderResolution));
}

QPushButton *makeIconButton(QWidget *parent,
                            const QString &objectName,
                            const QString &iconPath,
                            const QSize &buttonSize,
                            const QSize &iconSize)
{
    auto *button = new QPushButton(parent);
    button->setObjectName(objectName);
    button->setCursor(Qt::PointingHandCursor);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFlat(true);
    button->setFixedSize(buttonSize);
    button->setIcon(UiIconUtils::icon(iconPath,
                                      iconSize,
                                      iconSize,
                                      UiIconUtils::BoundsMode::DarkPixels));
    button->setIconSize(iconSize);
    return button;
}

QIcon makeBalancedDebugIcon(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    return UiIconUtils::icon(iconPath,
                             canvasSize,
                             QSize(canvasSize.width(), targetContentHeight),
                             UiIconUtils::BoundsMode::DarkPixels);
}

QIcon makeCrispDarkIcon(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    return UiIconUtils::icon(iconPath,
                             canvasSize,
                             QSize(canvasSize.width(), targetContentHeight),
                             UiIconUtils::BoundsMode::DarkPixels,
                             QColor(17, 24, 39));
}

QPixmap makeDebugChoicePixmap(const QString &iconPath, int targetContentHeight, const QSize &canvasSize)
{
    return UiIconUtils::pixmap(iconPath,
                               canvasSize,
                               QSize(canvasSize.width(), targetContentHeight),
                               UiIconUtils::BoundsMode::DarkPixels);
}

void resizeDebugInputToText(QLineEdit *input)
{
    if (!input) {
        return;
    }

    const QString sample = input->text().isEmpty() ? QStringLiteral("0") : input->text();
    const int minimumWidth = input->fontMetrics().horizontalAdvance(QStringLiteral("0")) + 8;
    const int width = input->fontMetrics().horizontalAdvance(sample) + 8;
    const int boundedWidth = qBound(minimumWidth, width, 150);
    if (input->width() != boundedWidth) {
        input->setFixedWidth(boundedWidth);
    }
}

NumericInput::Editor *makeDebugLineEdit(QWidget *parent, const QString &value, int decimals = 2)
{
    auto *input = new NumericInput::Editor(value, parent);
    input->setObjectName("debugParamInput");
    input->setFrame(false);
    input->setFixedHeight(22);
    input->setTextMargins(0, 0, 0, 0);
    auto *validator = new QDoubleValidator(input);
    validator->setDecimals(decimals);
    validator->setNotation(QDoubleValidator::StandardNotation);
    input->setValidator(validator);
    resizeDebugInputToText(input);
    return input;
}

QWidget *makeDebugParamRow(const DebugParamSpec &spec,
                           QWidget *parent,
                           NumericInput::Editor **inputOut,
                           const std::function<void(const QString &, QObject *, std::function<void(double)>, std::function<bool(float *)>)> &registerSync,
                           const std::function<void(const QString &, QObject *, double)> &syncValue,
                           const std::function<bool(const QString &, double, QWidget *)> &checkConflict,
                           const std::function<bool(quint16, float)> &sendParam,
                           const std::function<bool(quint16, float, float *)> &sendParamConfirmed,
                           const std::function<void(quint16, const QString &)> &readBack,
                           const std::function<void()> &zeroPositionCommand,
                           DebugRuntimeBinding *bindingOut,
                           const std::function<void()> &customUploadAction = {},
                           const std::function<void(QWidget *)> &customExplainAction = {},
                           const std::function<quint64()> &resetEpoch = {})
{
    auto *row = new QWidget(parent);
    row->setObjectName("debugParamRow");
    row->setFixedHeight(30);

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(12, 0, 8, 0);
    layout->setSpacing(0);

    auto *label = new QLabel(QString::fromLatin1(spec.name), row);
    label->setObjectName("debugParamLabel");
    label->setMinimumWidth(130);
    label->setMaximumWidth(130);
    label->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    layout->addWidget(label, 0, Qt::AlignVCenter);
    layout->addSpacing(10);

    NumericInput::Editor *input = nullptr;
    QComboBox *combo = nullptr;
    QPushButton *zeroButton = nullptr;
    QWidget *editorWidget = nullptr;
    QHBoxLayout *inputLayout = nullptr;
    const QString syncKey = QString::fromLatin1(spec.syncKey[0] ? spec.syncKey : spec.name);
    const QString enumValues = QString::fromLatin1(spec.enumValues);

    if (syncKey == QStringLiteral("pos zero point")) {
        zeroButton = makeIconButton(row,
                                    QStringLiteral("debugParamZeroButton"),
                                    QStringLiteral(":/debug_zero.png"),
                                    QSize(24, 24),
                                    QSize(20, 20));
        zeroButton->setToolTip(QStringLiteral("设为零点"));
        zeroButton->move(122, (30 - zeroButton->height()) / 2);
        zeroButton->raise();
    }

    auto createInputFrame = [row, &editorWidget, &inputLayout]() {
        auto *inputFrame = new QWidget(row);
        inputFrame->setObjectName("debugParamInputFrame");
        inputFrame->setFixedHeight(24);
        inputFrame->setMinimumWidth(78);
        inputFrame->setMaximumWidth(240);
        inputFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        inputLayout = new QHBoxLayout(inputFrame);
        inputLayout->setContentsMargins(6, 0, 6, 0);
        inputLayout->setSpacing(4);
        editorWidget = inputFrame;
    };

    if (enumValues == QStringLiteral("enable;disable")) {
        auto *choicePanel = new QWidget(row);
        choicePanel->setObjectName("debugParamChoicePanel");
        choicePanel->setFixedHeight(24);
        choicePanel->setMinimumWidth(78);
        choicePanel->setMaximumWidth(240);
        choicePanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *choiceLayout = new QHBoxLayout(choicePanel);
        choiceLayout->setContentsMargins(0, 0, 0, 0);
        choiceLayout->setSpacing(0);
        editorWidget = choicePanel;

        auto makeChoiceButton = [choicePanel](const QString &tooltip) {
            auto *button = new BinaryChoiceButton(choicePanel);
            button->setToolTip(tooltip);
            return button;
        };
        auto makeDecorIcon = [choicePanel](const QString &iconPath) {
            auto *icon = new QLabel(choicePanel);
            icon->setObjectName("debugParamChoiceIcon");
            icon->setFixedSize(20, 20);
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(makeDebugChoicePixmap(iconPath, 14, QSize(20, 20)));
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
        const bool defaultEnabled = QString::fromLatin1(spec.value) == QStringLiteral("enable");
        applyChoice(defaultEnabled ? 1.0 : 0.0);
        auto readChoice = [enableButton](float *value) {
            if (value == nullptr) {
                return false;
            }
            *value = enableButton->isChecked() ? 1.0f : 0.0f;
            return true;
        };
        enableButton->setEnabled(spec.editable);
        disableButton->setEnabled(spec.editable);
        enableButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        disableButton->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        choiceLayout->addWidget(enableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(4);
        choiceLayout->addWidget(enableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(24);
        choiceLayout->addWidget(disableButton, 0, Qt::AlignVCenter);
        choiceLayout->addSpacing(4);
        choiceLayout->addWidget(disableIcon, 0, Qt::AlignVCenter);
        choiceLayout->addStretch(1);

        registerSync(syncKey, row, applyChoice, readChoice);
        QObject::connect(enableButton, &QAbstractButton::clicked, row, [syncKey, row, syncValue, checkConflict, applyChoice, spec, sendParam]() {
            if (checkConflict && checkConflict(syncKey, 1.0, row)) {
                return;
            }
            applyChoice(1.0);
            syncValue(syncKey, row, 1.0);
            if (spec.editable && spec.paramId >= 0) {
                sendParam(quint16(spec.paramId), 1.0f);
            }
        });
        QObject::connect(disableButton, &QAbstractButton::clicked, row, [syncKey, row, syncValue, applyChoice, spec, sendParam]() {
            applyChoice(0.0);
            syncValue(syncKey, row, 0.0);
            if (spec.editable && spec.paramId >= 0) {
                sendParam(quint16(spec.paramId), 0.0f);
            }
        });
        if (bindingOut && spec.editable && spec.runtimeWrite && spec.paramId >= 0) {
            bindingOut->paramId = quint16(spec.paramId);
            bindingOut->readValue = readChoice;
        }
    } else if (!enumValues.isEmpty()) {
        createInputFrame();
        combo = ChannelUi::combo("debugParamCombo", row);
        combo->setProperty("editable", spec.editable);
        combo->setFixedHeight(22);
        combo->setFocusPolicy(Qt::ClickFocus);
        combo->setEnabled(spec.editable);
        combo->setCursor(spec.editable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        const QStringList items = enumValues.split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (int index = 0; index < items.size(); ++index) {
            const QString itemText = items.at(index).trimmed();
            bool valueOk = false;
            const double itemValue = itemText.toDouble(&valueOk);
            combo->addItem(itemText, valueOk ? itemValue : double(index));
        }
        const int defaultIndex = qMax(0, items.indexOf(QString::fromLatin1(spec.value)));
        combo->setCurrentIndex(defaultIndex);
        inputLayout->addWidget(combo, 1, Qt::AlignVCenter);
        auto readCombo = [combo](float *value) {
            if (value == nullptr || combo->currentIndex() < 0) {
                return false;
            }
            *value = float(combo->itemData(combo->currentIndex()).toDouble());
            return true;
        };
        registerSync(syncKey, row, [combo](double value) {
            int targetIndex = -1;
            for (int index = 0; index < combo->count(); ++index) {
                if (valuesEqual(combo->itemData(index).toDouble(), value)) {
                    targetIndex = index;
                    break;
                }
            }
            if (targetIndex < 0) {
                targetIndex = qBound(0, int(std::lround(value)), combo->count() - 1);
            }
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(targetIndex);
            combo->clearFocus();
        }, readCombo);
        QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), row, [combo, row, syncKey, syncValue, spec, sendParam](int index) {
            if (index >= 0) {
                const double value = combo->itemData(index).toDouble();
                syncValue(syncKey, row, value);
                if (spec.editable && spec.paramId >= 0) {
                    sendParam(quint16(spec.paramId), float(value));
                }
            }
        });
        if (bindingOut && spec.editable && spec.runtimeWrite && spec.paramId >= 0) {
            bindingOut->paramId = quint16(spec.paramId);
            bindingOut->readValue = readCombo;
        }
    } else {
        createInputFrame();
        bool initialOk = false;
        const double initialValue = QString::fromLatin1(spec.value).toDouble(&initialOk);
        input = makeDebugLineEdit(row,
                                  initialOk ? formatDebugValue(initialValue, spec.decimals) : QString::fromLatin1(spec.value),
                                  spec.decimals);
        input->setProperty("editable", spec.editable);
        input->setReadOnly(!spec.editable);
        input->setFocusPolicy(spec.editable ? Qt::StrongFocus : Qt::NoFocus);
        input->setCursor(spec.editable ? Qt::IBeamCursor : Qt::ArrowCursor);
        QObject::connect(input, &QLineEdit::textChanged, input, [input]() {
            resizeDebugInputToText(input);
        });
        auto readInput = [input, spec](float *out) {
            if (out == nullptr) {
                return false;
            }
            bool ok = false;
            double value = input->text().toDouble(&ok);
            if (!ok || !input->hasAcceptableInput() || !spec.accepts(value)) {
                return false;
            }
            *out = float(value);
            return true;
        };
        if (spec.editable) {
            QObject::connect(input, &QLineEdit::editingFinished, row,
                [input, row, spec, syncKey, syncValue, sendParamConfirmed, readBack, resetEpoch]() {
                bool ok = false;
                double value = input->text().toDouble(&ok);
                if (!ok || !input->hasAcceptableInput() || !spec.accepts(value)) {
                    input->restore();
                    StyledMessageDialog::warning(input, QStringLiteral("参数超出范围"),
                        QStringLiteral("%1\n允许范围：%2 - %3\n已恢复上一次有效值。")
                            .arg(QString::fromLatin1(spec.name))
                            .arg(formatDebugValue(spec.lower(), spec.decimals))
                            .arg(formatDebugValue(spec.upper(), spec.decimals)));
                    return;
                }

                const QSignalBlocker blocker(input);
                if (spec.paramId >= 0) {
                    const quint64 epochBefore = resetEpoch ? resetEpoch() : 0;
                    float confirmed = 0.0f;
                    const bool sentOk = sendParamConfirmed(quint16(spec.paramId), float(value), &confirmed);
                    if ((spec.paramId == 0x0135 || spec.paramId == 0x0129) &&
                        resetEpoch && resetEpoch() != epochBefore)
                        return;
                    // Compare at display precision, e.g. float(0.01) is just below 0.01.
                    if (!sentOk || !std::isfinite(confirmed)
                        || !spec.accepts(formatDebugValue(confirmed, spec.decimals).toDouble())) {
                        input->restore();
                        resizeDebugInputToText(input);
                        StyledMessageDialog::warning(input, QStringLiteral("参数更新失败"),
                            QStringLiteral("设备未接受该参数，请检查范围和设备状态。"));
                        return;
                    }
                    value = confirmed;
                }
                input->acceptText(formatDebugValue(value, spec.decimals));
                resizeDebugInputToText(input);
                syncValue(syncKey, row, value);
                if (syncKey == QStringLiteral("current bandwidth")) {
                    readBack(0x0124, QStringLiteral("id kp"));
                    readBack(0x0125, QStringLiteral("id ki"));
                    readBack(0x0126, QStringLiteral("iq kp"));
                    readBack(0x0127, QStringLiteral("iq ki"));
                }
            });
        }
        input->setProperty("gainParamId",spec.paramId);
        inputLayout->addWidget(input, 0, Qt::AlignVCenter);

        auto *unit = new QLabel(QString::fromUtf8(spec.unit), editorWidget);
        unit->setObjectName("debugParamUnit");
        unit->setVisible(spec.unit[0] != '\0');
        inputLayout->addWidget(unit, 0, Qt::AlignVCenter);
        NumericInput::bindClickFocus(input, unit);
        inputLayout->addStretch(1);
        registerSync(syncKey, row, [input, spec](double value) {
            const QSignalBlocker blocker(input);
            if (spec.outputLimit) value = std::clamp(value, spec.lower(), spec.upper());
            input->acceptText(formatDebugValue(value, spec.decimals));
            resizeDebugInputToText(input);
            input->clearFocus();
        }, readInput);
        if (bindingOut && spec.editable && spec.runtimeWrite && spec.paramId >= 0) {
            bindingOut->paramId = quint16(spec.paramId);
            bindingOut->readValue = readInput;
        }
    }
    if (zeroButton && input) {
        QObject::connect(zeroButton, &QPushButton::clicked, row, [zeroPositionCommand]() {
            zeroPositionCommand();
        });
    }
    layout->addWidget(editorWidget, 1, Qt::AlignVCenter);
    layout->addSpacing(6);

    auto *upload = new QPushButton(row);
    upload->setObjectName(QStringLiteral("debugParamUploadButton"));
    upload->setCursor(Qt::PointingHandCursor);
    upload->setFlat(true);
    upload->setFocusPolicy(Qt::NoFocus);
    upload->setFixedSize(24, 24);
    UiIconUtils::applyRowActionIcon(upload, UiIconUtils::RowActionGlyph::Upload);
    upload->setToolTip(QStringLiteral("\u8bfb\u53d6\u53c2\u6570"));
    if (customUploadAction) {
        QObject::connect(upload, &QPushButton::clicked, row, customUploadAction);
    } else if (spec.paramId >= 0 && readBack) {
        QObject::connect(upload, &QPushButton::clicked, row, [readBack, spec, syncKey]() {
            readBack(quint16(spec.paramId), syncKey);
        });
    }
    layout->addWidget(upload, 0, Qt::AlignVCenter);
    layout->addSpacing(4);

    auto *explain = new QPushButton(row);
    explain->setObjectName(QStringLiteral("debugParamExplainButton"));
    explain->setCursor(Qt::PointingHandCursor);
    explain->setFlat(true);
    explain->setFocusPolicy(Qt::NoFocus);
    explain->setFixedSize(24, 24);
    UiIconUtils::applyRowActionIcon(explain, UiIconUtils::RowActionGlyph::Explain);
    explain->setToolTip(QStringLiteral("\u53c2\u6570\u8bf4\u660e"));
    if (customExplainAction) {
        QObject::connect(explain, &QPushButton::clicked, explain, [explain, customExplainAction]() {
            customExplainAction(explain);
        });
    } else {
        QObject::connect(explain, &QPushButton::clicked, explain, [explain, spec]() {
            QString detail = QString::fromUtf8(spec.comment);
            const QString allowedValues = debugAllowedValues(spec);
            if (!allowedValues.isEmpty()) {
                detail += QStringLiteral("\n\u5141\u8bb8\u53d6\u503c\uff1a") + allowedValues;
            }
            StyledMessageDialog::detail(explain, QString::fromLatin1(spec.name), detail);
        });
    }
    layout->addWidget(explain, 0, Qt::AlignVCenter);

    if (inputOut) {
        *inputOut = input;
    }
    return row;
}

NumericInput::Editor *makeRangeEdit(QWidget *parent, const QString &text)
{
    auto *input = makeDebugLineEdit(parent, text);
    input->setObjectName("debugSliderRangeInput");
    input->setFixedSize(58, 24);
    input->setAlignment(Qt::AlignCenter);
    return input;
}
}

QWidget *MainWindow::createLeftPanel()
{
    auto *panel = new QFrame(m_workArea);
    m_leftPanel = panel;
    panel->setObjectName("leftPanel");
    panel->setMinimumWidth(360);
    panel->setMaximumWidth(420);
    panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    layout->addWidget(createControlCard(), 1);

    return panel;
}

QWidget *MainWindow::createControlCard()
{
    auto currentLimit = std::make_shared<double>(5.0);
    auto speedLimit = std::make_shared<double>(10.0);
    const QList<DebugModeSpec> modes = {
        {"Current Mode",
          {{"Current Ref", "0", "A", "电流设定值及滑条范围受 Current Output Limit 限制", "current ref", 0, 0, true, 2, "", true, 0x0135, true, currentLimit},
          {"Id Kp", "0", "", "电流环d轴比例系数", "id kp", 0.0, 0.0, false, 3, "", true, 0x0124},
          {"Id Ki", "0", "", "电流环d轴积分系数", "id ki", 0.0, 0.0, false, 3, "", true, 0x0125},
          {"Iq Kp", "0", "", "电流环q轴比例系数", "iq kp", 0.0, 0.0, false, 3, "", true, 0x0126},
          {"Iq Ki", "0", "", "电流环q轴积分系数", "iq ki", 0.0, 0.0, false, 3, "", true, 0x0127},
           {"Current Bandwidth", "100", "Hz", "电流环设定带宽，用于计算 d、q 轴 PI 增益", "current bandwidth", 10.0, 1500.0, true, 0, "", true, 0x0128}},
         0,
         -3.0,
         3.0,
         2,
         "A"},
        {"Speed Mode",
         {{"Speed Ref", "0", "Turns/s", "速度设定值及滑条范围受 Speed Output Limit 限制", "speed ref", 0, 0, true, 2, "", true, 0x0129, true, speedLimit},
          {"Speed Kp", "0.25", "", "速度环比例系数", "speed kp", 0.001, 80.0, true, 3, "", true, 0x012A},
          {"Speed Ki", "2.5", "", "速度环积分系数", "speed ki", 0.0, 80.0, true, 3, "", true, 0x012B},
          {"Ramp Enable", "enable", "", "速度爬升使能", "ramp enable", 0.0, 0.0, false, 0, "enable;disable", true, 0x012C},
          {"Speed Acc", "50", "Turns/s", "速度环加速度", "speed acc", 0.0, 1000.0, true, 2, "", true, 0x012D},
          {"Speed Dec", "50", "Turns/s", "速度环减速度", "speed dec", 0.0, 1000.0, true, 2, "", true, 0x012E},
          {"Current Output Limit", "5", "A", "限制电流设定值和速度环输出", "current output limit", 0.1, 40.0, true, 2, "", true, 0x0117}},
         0,
         -10.0,
         10.0,
         2,
         "Turns/s"},
        {"Position Mode",
         {{"Pos Ref", "0", "Turns", "位置设定值", "pos ref", 0.0, 0.0, false, 3, "", true, 0x012F},
          {"Pos Zero Point", "0", "Turns", "位置环零点", "pos zero point", 0.0, 0.0, false, 3, "", true, 0x0130, false},
          {"Speed Kp", "0.25", "", "速度环比例系数", "speed kp", 0.001, 80.0, true, 3, "", true, 0x012A},
          {"Speed Ki", "2.5", "", "速度环积分系数", "speed ki", 0.0, 80.0, true, 3, "", true, 0x012B},
          {"Pos Kp", "0.1", "", "位置环比例系数", "pos kp", 0.01, 100.0, true, 3, "", true, 0x0131},
          {"Pos Kd", "0", "", "位置环微分系数", "pos kd", 0.0, 5.0, true, 2, "", true, 0x0132},
          {"Pos Acc", "10", "Turns/s", "位置环加速度", "pos acc", 0.0, 200.0, true, 2, "", true, 0x0133},
          {"Pos Dec", "10", "Turns/s", "位置环减速度", "pos dec", 0.0, 200.0, true, 2, "", true, 0x0134},
          {"Current Output Limit", "5", "A", "限制电流设定值和速度环输出", "current output limit", 0.1, 40.0, true, 2, "", true, 0x0117},
          {"Speed Output Limit", "10", "Turns/s", "限制速度设定值和位置环输出", "speed output limit", 0.0, 400.0, true, 2, "", true, 0x011B}},
         0,
         -50.0,
         50.0,
         3,
         "Turns"},
        {"Motor Identification",
         {{"Calib Current", "5", "A", "辨识和校准模式下的电流", "calib current", 1.0, 30.0, true, 1, "", true, 0x0110},
          {"Max Calib Duty", "0.30", "", "磁链校准中IF强拖最大占空比", "max calib duty", 0.1, 0.5, true, 2, "", true, 0x0113},
          {"Pole Pairs", "7", "", "电机极对数", "pole pairs", 2.0, 21.0, true, 0, "", false, 0x0100},
          {"Phase Resistance", "0", "mΩ", "电机相电阻", "phase resistance", 0.0, 0.0, false, 1, "", false, 0x0101},
          {"D Axis Inductance", "0", "μH", "电机d轴电感", "d axis inductance", 0.0, 0.0, false, 1, "", false, 0x0102},
          {"Q Axis Inductance", "0", "μH", "电机q轴电感", "q axis inductance", 0.0, 0.0, false, 1, "", false, 0x0103},
          {"Flux", "0", "mWb", "电机永磁体磁链", "flux", 0.0, 0.0, false, 2, "", false, 0x0104}},
         -1,
         0.0,
         0.0,
         2,
         ""},
        {"Encoder Calibration",
         {{"Calib Current", "5", "A", "辨识和校准模式下的电流", "calib current", 1.0, 30.0, true, 1, "", true, 0x0110},
          {"Direction", "1", "", "编码器方向", "debug calib direction", 0.0, 0.0, false, 0, "1;-1", false, -1},
          {"Offset", "0", "", "编码器偏移", "debug calib offset", 0.0, 0.0, false, 0, "", false, -1}},
         -1,
         0.0,
         0.0,
         2,
         ""},
        {"Anticogging Calibration",
         {{"Calib Current", "5", "A", "抗齿槽校准时速度环的电流上限，独立于 Current Output Limit", "calib current", 1.0, 30.0, true, 1, "", true, 0x0110},
          {"Speed Kp", "0.25", "", "速度环比例系数", "speed kp", 0.001, 80.0, true, 3, "", true, 0x012A},
          {"Speed Ki", "2.5", "", "速度环积分系数", "speed ki", 0.0, 80.0, true, 3, "", true, 0x012B},
          {"Map Valid", "invalid", "", "当前主编码器的补偿表是否有效。显示 valid 后，仍需在 Advanced 中开启 Anticogging Enable。", "anticogging map valid", 0.0, 0.0, false, 0, "invalid;valid", false, 0x0156}},
         -1,
         0.0,
         0.0,
         2,
         ""},
    };

    auto *card = makeCard(m_leftPanel);
    card->setMinimumHeight(320);

    auto *root = new QVBoxLayout(card);
    root->setContentsMargins(10, 6, 10, 10);
    root->setSpacing(8);

    auto *tabBar = new QWidget(card);
    tabBar->setObjectName("debugModeTabBar");
    auto *tabBarLayout = new QHBoxLayout(tabBar);
    tabBarLayout->setContentsMargins(0, 0, 0, 0);
    tabBarLayout->setSpacing(4);

    auto *leftButton = makeIconButton(tabBar,
                                      QStringLiteral("debugModeTabScrollButton"),
                                      QStringLiteral(":/debug_left.png"),
                                      QSize(18, 16),
                                      QSize(10, 10));
    auto *rightButton = makeIconButton(tabBar,
                                       QStringLiteral("debugModeTabScrollButton"),
                                       QStringLiteral(":/debug_right.png"),
                                       QSize(18, 16),
                                       QSize(10, 10));

    auto *tabScroll = new QScrollArea(tabBar);
    tabScroll->setObjectName("debugModeTabScroll");
    tabScroll->setWidgetResizable(true);
    tabScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tabScroll->setFrameShape(QFrame::NoFrame);
    tabScroll->setFixedHeight(24);

    auto *tabContent = new QWidget(tabScroll);
    auto *tabsLayout = new QHBoxLayout(tabContent);
    tabsLayout->setContentsMargins(0, 0, 0, 0);
    tabsLayout->setSpacing(4);

    QList<QPushButton *> tabButtons;
    for (int i = 0; i < modes.size(); ++i) {
        const QString title = QString::fromLatin1(modes.at(i).title);
        auto *tab = makeModeTab(title, tabContent, i == 0);
        tab->setProperty("debugTab",i);
        tabButtons.append(tab);
        tabsLayout->addWidget(tab);
    }
    tabsLayout->addStretch(1);
    tabScroll->setWidget(tabContent);

    tabBarLayout->addWidget(leftButton, 0, Qt::AlignVCenter);
    tabBarLayout->addWidget(tabScroll, 1);
    tabBarLayout->addWidget(rightButton, 0, Qt::AlignVCenter);
    root->addWidget(tabBar);

    auto *tabWheelFilter = new DebugTabWheelFilter(tabScroll->horizontalScrollBar(), card);
    tabScroll->installEventFilter(tabWheelFilter);
    tabScroll->viewport()->installEventFilter(tabWheelFilter);
    tabContent->installEventFilter(tabWheelFilter);
    leftButton->installEventFilter(tabWheelFilter);
    rightButton->installEventFilter(tabWheelFilter);
    for (auto *tab : std::as_const(tabButtons)) {
        tab->installEventFilter(tabWheelFilter);
    }

    auto *pages = new QStackedWidget(card);
    pages->setObjectName("debugModePages");
    auto registerDebugSync = [this](const QString &key, QObject *owner, std::function<void(double)> writeUiValue,
                                    std::function<bool(float *)> readValue = {}) {
        std::function<bool(double *)> readUiValue;
        if (readValue) {
            readUiValue = [readValue](double *value) {
                float result = 0.0f;
                if (!readValue(&result)) return false;
                *value = result;
                return true;
            };
        }
        registerParameterUiBinding(key, owner, std::move(writeUiValue), std::move(readUiValue));
    };
    auto syncDebugValue = [this](const QString &key, QObject *source, double value) {
        syncParameterUiValue(key, source, value);
    };
    auto checkDebugConflict = [this](const QString &key, double value, QWidget *dialogParent) {
        return checkAndHandleSensorlessMtpaConflict(key, value, dialogParent);
    };
    auto sendDebugParam = [this](quint16 paramId, float value) {
        return m_device.sendParameterWrite(paramId, value);
    };
    auto sendDebugParamConfirmed = [this](quint16 paramId, float value, float *confirmed) {
        if (!m_device.isOpen()) {
            *confirmed = value; // Keep local edits until the next device readback.
            return true;
        }
        return m_device.sendParameterWriteConfirmed(paramId, value, confirmed);
    };
    auto readDebugParam = [this](quint16 paramId, const QString &key) {
        syncParameterFromDevice(paramId, key);
        if (key == QStringLiteral("Sensorless enable") ||
            key == QStringLiteral("MTPA/Field Weakening enable") ||
            key == QStringLiteral("Anticogging enable")) {
            enforceSensorlessMtpaExclusivityAfterLoad(this);
        } else if (key == QStringLiteral("current bandwidth")) {
            syncParameterFromDevice(0x0124, QStringLiteral("id kp"));
            syncParameterFromDevice(0x0125, QStringLiteral("id ki"));
            syncParameterFromDevice(0x0126, QStringLiteral("iq kp"));
            syncParameterFromDevice(0x0127, QStringLiteral("iq ki"));
        }
    };
    auto readResetEpoch = [this]() {
        return m_runtimeSetpointResetEpoch;
    };
	auto zeroPositionCommand = [this]() {
		if (!m_device.isOpen()) {
			return;
		}
		float confirmedMode = 0.0f;
		if (m_device.writeModeCommand(7, &confirmedMode)) {
			QElapsedTimer timer;
			timer.start();
			while (timer.elapsed() < 1500) {
				if (!m_device.isOpen()) {
					return;
				}
				if (m_device.mode() == 0) {
					break;
				}
				QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
				m_device.readDeviceStatus();
			}
			syncParameterFromDevice(0x0130, QStringLiteral("pos zero point"));
			m_device.readDeviceStatus();
		}
	};
    QList<NumericInput::Editor *> refInputs;
    QList<QList<DebugRuntimeBinding>> modeBindings;
    QList<QLabel *> calibOnBoardLabels;
    QList<QLabel *> calibExternalLabels;
    QWidget *encoderCalibPage = nullptr;
    for (int modeIdx = 0; modeIdx < modes.size(); ++modeIdx) {
        const auto &mode = modes.at(modeIdx);
        auto *scroll = new QScrollArea(pages);
        scroll->setObjectName("debugParamScroll");
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

        auto *page = new QWidget(scroll);
        page->setObjectName("debugParamPage");
        auto *pageLayout = new QVBoxLayout(page);
        pageLayout->setContentsMargins(0, 0, 4, 0);
        pageLayout->setSpacing(6);

        NumericInput::Editor *refInput = nullptr;
        QList<DebugRuntimeBinding> pageBindings;
        for (int row = 0; row < mode.params.size(); ++row) {
            const DebugParamSpec &paramSpec = mode.params.at(row);
            NumericInput::Editor **targetInput = row == mode.refIndex ? &refInput : nullptr;
            DebugRuntimeBinding binding;
            std::function<void()> customUpload;
            std::function<void(QWidget *)> customExplain;
            if (modeIdx == 4 && row == 1) {
                customUpload = [this]() {
                    const ActiveEncoderTarget target = activeCalibrationEncoder();
                    if (target == ActiveEncoderTarget::OnBoard) {
                        syncParameterFromDevice(0x0108, QStringLiteral("On Board direction"));
                    } else if (target == ActiveEncoderTarget::External) {
                        syncParameterFromDevice(0x010D, QStringLiteral("External direction"));
                    }
                };
                customExplain = [this](QWidget *anchor) {
                    const ActiveEncoderTarget target = activeCalibrationEncoder();
                    const QString desc = (target == ActiveEncoderTarget::OnBoard)
                                             ? QStringLiteral("\u677f\u8f7d\u7f16\u7801\u5668\u65b9\u5411\n\u5141\u8bb8\u53d6\u503c\uff1a1 / -1")
                                             : (target == ActiveEncoderTarget::External)
                                                   ? QStringLiteral("\u5916\u7f6e\u7f16\u7801\u5668\u65b9\u5411\n\u5141\u8bb8\u53d6\u503c\uff1a1 / -1")
                                                   : QStringLiteral("\u7f16\u7801\u5668\u65b9\u5411\uff08\u5f53\u524d\u672a\u4f7f\u80fd\u7f16\u7801\u5668\uff09\n\u5141\u8bb8\u53d6\u503c\uff1a1 / -1");
                    StyledMessageDialog::detail(anchor, QStringLiteral("Direction"), desc);
                };
            } else if (modeIdx == 4 && row == 2) {
                customUpload = [this]() {
                    const ActiveEncoderTarget target = activeCalibrationEncoder();
                    if (target == ActiveEncoderTarget::OnBoard) {
                        syncParameterFromDevice(0x0109, QStringLiteral("On Board offset"));
                    } else if (target == ActiveEncoderTarget::External) {
                        syncParameterFromDevice(0x010E, QStringLiteral("External offset"));
                    }
                };
                customExplain = [this](QWidget *anchor) {
                    const ActiveEncoderTarget target = activeCalibrationEncoder();
                    const QString desc = (target == ActiveEncoderTarget::OnBoard)
                                             ? QStringLiteral("\u677f\u8f7d\u7f16\u7801\u5668\u504f\u79fb")
                                             : (target == ActiveEncoderTarget::External)
                                                   ? QStringLiteral("\u5916\u7f6e\u7f16\u7801\u5668\u504f\u79fb")
                                                   : QStringLiteral("\u7f16\u7801\u5668\u504f\u79fb\uff08\u5f53\u524d\u672a\u4f7f\u80fd\u7f16\u7801\u5668\uff09");
                    StyledMessageDialog::detail(anchor, QStringLiteral("Offset"), desc);
                };
            }
            pageLayout->addWidget(makeDebugParamRow(paramSpec,
                                                    page,
                                                    targetInput,
                                                    registerDebugSync,
                                                    syncDebugValue,
                                                    checkDebugConflict,
                                                    sendDebugParam,
                                                    sendDebugParamConfirmed,
                                                    readDebugParam,
                                                    zeroPositionCommand,
                                                    &binding,
                                                    customUpload,
                                                    customExplain,
                                                    readResetEpoch));
            if (paramSpec.editable && paramSpec.paramId >= 0)
                registerExtraDefault(quint16(paramSpec.paramId), QString::fromLatin1(paramSpec.syncKey));
            if (binding.readValue) {
                pageBindings.append(std::move(binding));
            }
        }
        if (modeIdx == 4 || modeIdx == 5) {
            if (modeIdx == 4) {
                encoderCalibPage = page;
            }
            pageLayout->addSpacing(10);
            auto *sourceRow = new QWidget(page);
            sourceRow->setObjectName("debugParamRow");
            sourceRow->setFixedHeight(28);
            auto *sourceLayout = new QHBoxLayout(sourceRow);
            sourceLayout->setContentsMargins(12, 0, 8, 0);
            sourceLayout->setSpacing(0);
            auto *onBoardLabel = new QLabel(QStringLiteral("On Board"), sourceRow);
            onBoardLabel->setObjectName("debugEncoderSourceLabel");
            onBoardLabel->setAlignment(Qt::AlignCenter);
            auto *externalLabel = new QLabel(QStringLiteral("External"), sourceRow);
            externalLabel->setObjectName("debugEncoderSourceLabel");
            externalLabel->setAlignment(Qt::AlignCenter);
            calibOnBoardLabels.append(onBoardLabel);
            calibExternalLabels.append(externalLabel);
            sourceLayout->addStretch(1);
            sourceLayout->addWidget(onBoardLabel, 0, Qt::AlignVCenter);
            sourceLayout->addStretch(1);
            sourceLayout->addWidget(externalLabel, 0, Qt::AlignVCenter);
            sourceLayout->addStretch(1);
            pageLayout->addWidget(sourceRow);
        }
        pageLayout->addStretch(1);
        scroll->setWidget(page);
        pages->addWidget(scroll);
        refInputs.append(refInput);
        modeBindings.append(pageBindings);
    }
    auto *paramBox = new QWidget(card);
    paramBox->setObjectName("debugParamBox");
    auto *paramBoxLayout = new QVBoxLayout(paramBox);
    paramBoxLayout->setContentsMargins(1, 8, 1, 8);
    paramBoxLayout->setSpacing(8);
    paramBoxLayout->addWidget(pages, 1);

    auto *sensorlessWrap = new QWidget(paramBox);
    sensorlessWrap->setObjectName("debugParamPage");
    auto *sensorlessWrapLayout = new QVBoxLayout(sensorlessWrap);
    sensorlessWrapLayout->setContentsMargins(0, 0, 4, 14);
    sensorlessWrapLayout->setSpacing(0);
    const DebugParamSpec sensorlessSpec{
        "Sensorless Enable",
        "disable",
        "",
        "\xe6\x97\xa0\xe6\x84\x9f\xe6\x8e\xa7\xe5\x88\xb6\xe4\xbd\xbf\xe8\x83\xbd",
        "Sensorless enable",
        0.0,
        0.0,
        false,
        0,
        "enable;disable",
        true,
        0x010F,
    };
    DebugRuntimeBinding sensorlessBinding;
    sensorlessWrapLayout->addWidget(makeDebugParamRow(sensorlessSpec,
                                                      sensorlessWrap,
                                                      nullptr,
                                                      registerDebugSync,
                                                      syncDebugValue,
                                                      checkDebugConflict,
                                                      sendDebugParam,
                                                      sendDebugParamConfirmed,
                                                      readDebugParam,
                                                      zeroPositionCommand,
                                                      &sensorlessBinding));
    paramBoxLayout->addWidget(sensorlessWrap);
    if (sensorlessBinding.readValue) {
        modeBindings[0].append(sensorlessBinding);
        modeBindings[1].append(sensorlessBinding);
    }
    {
        double initialSensorless = 0.0;
        if (readParameterUiValueByKey(QStringLiteral("Sensorless enable"), &initialSensorless)) {
            syncParameterUiValueByKey(QStringLiteral("Sensorless enable"), initialSensorless);
        }
    }

    auto refreshEncoderCalibrationUi = [this, calibOnBoardLabels, calibExternalLabels]() {
        const ActiveEncoderTarget target = activeCalibrationEncoder();
        for (auto *label : calibOnBoardLabels) {
            if (label) {
                label->setProperty("active", target == ActiveEncoderTarget::OnBoard);
                label->style()->unpolish(label);
                label->style()->polish(label);
            }
        }
        for (auto *label : calibExternalLabels) {
            if (label) {
                label->setProperty("active", target == ActiveEncoderTarget::External);
                label->style()->unpolish(label);
                label->style()->polish(label);
            }
        }

        double dirValue = 1.0;
        double offsetValue = 0.0;
        if (target == ActiveEncoderTarget::OnBoard) {
            readParameterUiValueByKey(QStringLiteral("On Board direction"), &dirValue);
            readParameterUiValueByKey(QStringLiteral("On Board offset"), &offsetValue);
        } else if (target == ActiveEncoderTarget::External) {
            readParameterUiValueByKey(QStringLiteral("External direction"), &dirValue);
            readParameterUiValueByKey(QStringLiteral("External offset"), &offsetValue);
        }
        syncParameterUiValueByKey(QStringLiteral("debug calib direction"), dirValue);
        syncParameterUiValueByKey(QStringLiteral("debug calib offset"), offsetValue);
    };
    if (encoderCalibPage) {
        const QStringList watchedKeys = {
            QStringLiteral("On Board encoder enable"),
            QStringLiteral("External encoder enable"),
            QStringLiteral("On Board direction"),
            QStringLiteral("On Board offset"),
            QStringLiteral("External direction"),
            QStringLiteral("External offset"),
        };
        for (const QString &watchedKey : watchedKeys) {
            registerParameterUiBinding(watchedKey, encoderCalibPage, [refreshEncoderCalibrationUi](double) {
                refreshEncoderCalibrationUi();
            });
        }
        refreshEncoderCalibrationUi();
    }

    auto *sliderPanel = new QWidget(paramBox);
    sliderPanel->setObjectName("debugSetpointPanel");
    sliderPanel->setAttribute(Qt::WA_StyledBackground, true);
    auto *sliderLayout = new QVBoxLayout(sliderPanel);
    sliderLayout->setContentsMargins(10, 0, 10, 0);
    sliderLayout->setSpacing(4);

    auto *rangeLayout = new QHBoxLayout;
    rangeLayout->setContentsMargins(0, 0, 0, 0);
    rangeLayout->setSpacing(6);
    auto *minimumInput = makeRangeEdit(sliderPanel, formatDebugValue(modes.at(0).minimum, modes.at(0).decimals));
    auto *unitLabel = new QLabel(QString::fromUtf8(modes.at(0).sliderUnit), sliderPanel);
    unitLabel->setObjectName("debugSliderUnit");
    auto *maximumInput = makeRangeEdit(sliderPanel, formatDebugValue(modes.at(0).maximum, modes.at(0).decimals));
    rangeLayout->addWidget(minimumInput, 0, Qt::AlignVCenter);
    rangeLayout->addStretch(1);
    rangeLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
    rangeLayout->addStretch(1);
    rangeLayout->addWidget(maximumInput, 0, Qt::AlignVCenter);
    sliderLayout->addLayout(rangeLayout);

    auto *slider = new QSlider(Qt::Horizontal, sliderPanel);
    slider->setObjectName("debugSetpointSlider");
    slider->setRange(0, SliderResolution);
    slider->setValue(valueToSlider(0.0, modes.at(0).minimum, modes.at(0).maximum));
    slider->setFixedHeight(34);
    sliderLayout->addWidget(slider);
    paramBoxLayout->addWidget(sliderPanel);
    root->addWidget(paramBox, 1);

    auto *runStopPanel = new QWidget(card);
    runStopPanel->setObjectName("debugRunStopPanel");
    auto *runStopLayout = new QHBoxLayout(runStopPanel);
    runStopLayout->setContentsMargins(0, 0, 0, 0);
    runStopLayout->setSpacing(34);
    runStopLayout->addStretch(1);
    auto currentModeIndex = std::make_shared<int>(-1);
    struct SliderRange {
        double lower;
        double upper;
    };
    QVector<SliderRange> defaultRanges;
    for (const auto &mode : modes)
        defaultRanges.append(SliderRange{mode.minimum, mode.maximum});
    auto sliderRanges = std::make_shared<QVector<SliderRange>>(defaultRanges);
    auto *runButton = makeIconButton(runStopPanel,
                                     QStringLiteral("debugRunStopButton"),
                                     QStringLiteral(":/debug_run.png"),
                                     QSize(34, 34),
                                     QSize(28, 28));
    auto *stopButton = makeIconButton(runStopPanel,
                                      QStringLiteral("debugRunStopButton"),
                                      QStringLiteral(":/debug_stop.png"),
                                      QSize(34, 34),
                                      QSize(28, 28));
    runButton->setIcon(makeBalancedDebugIcon(QStringLiteral(":/debug_run.png"), 20, QSize(28, 28)));
    stopButton->setIcon(makeBalancedDebugIcon(QStringLiteral(":/debug_stop.png"), 20, QSize(28, 28)));
    runButton->setToolTip(QStringLiteral("\u542f\u52a8"));
    stopButton->setToolTip(QStringLiteral("\u505c\u6b62"));
    m_debugRunButton = runButton;
    m_debugStopButton = stopButton;
    QObject::connect(runButton, &QPushButton::clicked, card, [this, currentModeIndex, modeBindings]() {
        const int index = *currentModeIndex;
        if (index < 0 || index >= modeBindings.size()) {
            return;
        }

        double sensorlessVal = 0.0;
        readParameterUiValueByKey(QStringLiteral("Sensorless enable"), &sensorlessVal);
        const bool sensorlessEnabled = (sensorlessVal >= 0.5);

        if (index == 4 && sensorlessEnabled) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u7f16\u7801\u5668\u6821\u51c6"),
                QStringLiteral("\u542f\u7528 Encoder Calibration \u524d\uff0c\u8bf7\u5148\u5c06 Sensorless Enable \u8bbe\u4e3a\u5931\u80fd\uff08disable\uff09\u72b6\u6001\u3002"));
            return;
        }
        if (index == 5 && sensorlessEnabled) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u6297\u9f7f\u69fd\u6821\u51c6"),
                QStringLiteral("\u542f\u7528 Anticogging Calibration \u524d\uff0c\u8bf7\u5148\u5c06 Sensorless Enable \u8bbe\u4e3a\u5931\u80fd\uff08disable\uff09\u72b6\u6001\u3002"));
            return;
        }
        if (index == 2 && sensorlessEnabled) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u4f4d\u7f6e\u6a21\u5f0f"),
                QStringLiteral("\u65e0\u611f\u63a7\u5236\uff08Sensorless\uff09\u4e0d\u652f\u6301 Position Mode\uff0c\u8bf7\u5148\u5c06 Sensorless Enable \u8bbe\u4e3a\u5931\u80fd\uff08disable\uff09\u72b6\u6001\u3002"));
            return;
        }

        const ActiveEncoderTarget encTarget = activeCalibrationEncoder();
        if (index == 4 && encTarget == ActiveEncoderTarget::None) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u7f16\u7801\u5668\u6821\u51c6"),
                QStringLiteral("\u5f53\u524d\u672a\u4f7f\u80fd\u4efb\u4f55\u7f16\u7801\u5668\uff0c\u8bf7\u5148\u5728\u53c2\u6570\u9875\u4f7f\u80fd On Board \u6216 External \u7f16\u7801\u5668\u3002"));
            return;
        }
        if (index == 5 && encTarget == ActiveEncoderTarget::None) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u6297\u9f7f\u69fd\u6821\u51c6"),
                QStringLiteral("\u5f53\u524d\u672a\u4f7f\u80fd\u4efb\u4f55\u7f16\u7801\u5668\uff0c\u8bf7\u5148\u5728\u53c2\u6570\u9875\u4f7f\u80fd On Board \u6216 External \u7f16\u7801\u5668\u3002"));
            return;
        }
        if ((index == 0 || index == 1 || index == 2) && !sensorlessEnabled && encTarget == ActiveEncoderTarget::None) {
            StyledMessageDialog::warning(
                this,
                QStringLiteral("\u65e0\u6cd5\u542f\u52a8\u7535\u673a"),
                QStringLiteral("\u5f53\u524d\u672a\u4f7f\u80fd\u7f16\u7801\u5668\u4e14\u672a\u5f00\u542f\u65e0\u611f\u63a7\u5236\uff0c\u8bf7\u5148\u4f7f\u80fd\u7f16\u7801\u5668\u6216\u5f00\u542f Sensorless Enable\u3002"));
            return;
        }

        if (!m_device.isOpen()) {
            StyledMessageDialog::warning(this, QStringLiteral("\u8bbe\u5907\u672a\u8fde\u63a5"), QStringLiteral("\u8bf7\u5148\u8fde\u63a5\u8bbe\u5907\u540e\u518d\u542f\u52a8\u7535\u673a\u3002"));
            return;
        }

        const QString confirmPrompt = calibrationStartConfirmPrompt(index);
        if (!m_runGuard && !confirmPrompt.isEmpty()) {
            if (!StyledMessageDialog::confirm(this,
                                              QStringLiteral("\u5b89\u5168\u63d0\u793a"),
                                              confirmPrompt,
                                              QStringLiteral("OK"),
                                              QStringLiteral("Cancel"))) {
                return;
            }
            if (!m_device.isOpen()) {
                return;
            }
        }

        const auto connection = m_device.generation();
        const auto epoch = m_device.statusEpoch();
        if (!checkRunConditions(connection, epoch)) return;
        // Sync encoder enable and sensorless/MTPA/anticogging flags (disabling 0-valued flags first)
        double onBoardVal = 0.0;
        double externalVal = 1.0;
        double mtpaVal = 0.0;
        double anticogVal = 0.0;
        readParameterUiValueByKey(QStringLiteral("On Board encoder enable"), &onBoardVal);
        readParameterUiValueByKey(QStringLiteral("External encoder enable"), &externalVal);
        readParameterUiValueByKey(QStringLiteral("MTPA/Field Weakening enable"), &mtpaVal);
        readParameterUiValueByKey(QStringLiteral("Anticogging enable"), &anticogVal);
        const auto writeSetting = [&](quint16 id, float target, bool flag) {
            if (m_runGuard && !m_runGuard()) return false;
            auto reason = startStateError(connection, epoch);
            float actual = -1;
            if (reason.isEmpty()) {
                DeviceSession::Reply reply;
                if (m_device.sendParameterWriteConfirmed(id, target, &actual, &reply)
                    && (!flag || actual == target))
                    return true;
                reason = startStateError(connection, epoch);
                if (reason.isEmpty())
                    reason = tr("写入 %1 失败。%2").arg(startFieldName(id), startReplyText(reply));
            }
            if (!m_runGuard && !m_serialDisconnectWarningShown)
                StyledMessageDialog::warning(this, tr("启动已取消"), reason);
            return false;
        };
        const auto writeFlag = [&](quint16 id, bool enabled) {
            return writeSetting(id, enabled ? 1.f : 0.f, true);
        };
        const bool flagsOk = writeFlag(0x0105, onBoardVal >= 0.5)
            && writeFlag(0x010A, externalVal >= 0.5)
            && (sensorlessEnabled
                    ? (writeFlag(0x0122, false) && writeFlag(0x0155, false) && writeFlag(0x010F, true))
                    : (writeFlag(0x010F, false) && writeFlag(0x0122, mtpaVal >= 0.5) && writeFlag(0x0155, anticogVal >= 0.5)));
        if (!flagsOk) return;

        for (const auto &binding : modeBindings.at(index)) {
            if (binding.paramId == 0x010F) {
                continue;
            }
            float value = 0.0f;
            if (!binding.readValue || !binding.readValue(&value)) {
                if (!m_runGuard)
                    StyledMessageDialog::warning(this, tr("参数无效"),
                        tr("%1 的设定值无效，请检查输入范围。").arg(startFieldName(binding.paramId)));
                return;
            }
            if (!writeSetting(binding.paramId, value, false)) return;
        }
        if (index == 0) {
            syncParameterFromDevice(0x0124, QStringLiteral("id kp"));
            syncParameterFromDevice(0x0125, QStringLiteral("id ki"));
            syncParameterFromDevice(0x0126, QStringLiteral("iq kp"));
            syncParameterFromDevice(0x0127, QStringLiteral("iq ki"));
        }

        if (!checkRunConditions(connection, epoch)) return;
        const auto failure = startMotorMode(index + 1, connection, false);
        if (failure.isEmpty()) {
            m_debugRunLocked = true;
            updateDebugRunStopState();
        } else if (!m_runGuard) {
            StyledMessageDialog::warning(this, tr("%1启动失败").arg(topDisplayModeText(
                static_cast<DebugDisplayMode>(index + 1))), failure);
        }
    });
    QObject::connect(stopButton, &QPushButton::clicked, card, [this]() {
        if (!m_device.isOpen()) {
            return;
        }
        float confirmedMode = 0.0f;
        if (!m_device.writeModeCommand(0, &confirmedMode) || m_device.mode() != 0)
            StyledMessageDialog::warning(this, tr("未确认停机"), tr("请立即检查通信与电机状态。"));
    });
    runStopLayout->addWidget(runButton, 0, Qt::AlignCenter);
    runStopLayout->addWidget(stopButton, 0, Qt::AlignCenter);
    runStopLayout->addStretch(1);
    root->addWidget(runStopPanel);

    auto syncSliderFromRef = [slider, refInputs, minimumInput, maximumInput, currentModeIndex, modes]() {
        const int index = *currentModeIndex;
        if (index < 0 || index >= refInputs.size() || !refInputs.at(index)) {
            return;
        }

        bool valueOk = false;
        bool minOk = false;
        bool maxOk = false;
        double value = refInputs.at(index)->text().toDouble(&valueOk);
        double minimum = minimumInput->text().toDouble(&minOk);
        double maximum = maximumInput->text().toDouble(&maxOk);
        const auto &mode = modes.at(index);
        const auto &ref = mode.params.at(mode.refIndex);
        if (!valueOk || !minOk || !maxOk || !ref.accepts(value)) return;
        // A typed reference can exceed the initial slider span, but not the output limit.
        if (ref.outputLimit) {
            if (value < minimum) {
                minimum = value;
                minimumInput->acceptText(formatDebugValue(minimum, mode.decimals));
            }
            if (value > maximum) {
                maximum = value;
                maximumInput->acceptText(formatDebugValue(maximum, mode.decimals));
            }
        }
        if (maximum <= minimum) return;

        const QSignalBlocker blocker(slider);
        slider->setValue(valueToSlider(value, minimum, maximum));
    };

    auto lastSentSetpoints = std::make_shared<QVector<double>>(QVector<double>{
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
        std::numeric_limits<double>::quiet_NaN(),
    });
    auto sliderDragAborted = std::make_shared<bool>(false);
    auto *setpointFlushTimer = new QTimer(card);
    setpointFlushTimer->setObjectName(QStringLiteral("debugSetpointFlushTimer"));
    setpointFlushTimer->setSingleShot(true);
    m_resetDebugSliderState = [slider, minimumInput, maximumInput, modes, currentModeIndex, sliderRanges, lastSentSetpoints, sliderDragAborted, setpointFlushTimer]() {
        setpointFlushTimer->stop();
        for (double &entry : *lastSentSetpoints) {
            entry = std::numeric_limits<double>::quiet_NaN();
        }
        if (slider && slider->isSliderDown()) {
            *sliderDragAborted = true;
        }
        // A stop also zeros references for modes whose slider is currently hidden.
        for (int i : {0, 1}) {
            auto &range = (*sliderRanges)[i];
            range.lower = std::min(range.lower, 0.0);
            range.upper = std::max(range.upper, 0.0);
        }
        const int index = *currentModeIndex;
        if ((index == 0 || index == 1) && minimumInput && maximumInput) {
            bool minOk = false;
            bool maxOk = false;
            const double minimum = minimumInput->text().toDouble(&minOk);
            const double maximum = maximumInput->text().toDouble(&maxOk);
            const int decimals = modes.at(index).decimals;
            if (minOk && minimum > 0.0) {
                const QSignalBlocker blocker(minimumInput);
                minimumInput->acceptText(formatDebugValue(0.0, decimals));
            }
            if (maxOk && maximum < 0.0) {
                const QSignalBlocker blocker(maximumInput);
                maximumInput->acceptText(formatDebugValue(0.0, decimals));
            }
        }
    };
    auto setpointSendTimer = std::make_shared<QElapsedTimer>();
    setpointSendTimer->start();
    auto registerRefSliderSync = [&](int index) {
        if (index < 0 || index >= modes.size() || modes.at(index).refIndex < 0) {
            return;
        }
        const QString key = QString::fromLatin1(modes.at(index).params.at(modes.at(index).refIndex).syncKey);
        registerDebugSync(key, slider, [slider, minimumInput, maximumInput, currentModeIndex, lastSentSetpoints, setpointFlushTimer, index](double value) {
            (*lastSentSetpoints)[index] = std::numeric_limits<double>::quiet_NaN();
            if (*currentModeIndex != index) {
                return;
            }
            setpointFlushTimer->stop();
            bool minOk = false;
            bool maxOk = false;
            const double minimum = minimumInput->text().toDouble(&minOk);
            const double maximum = maximumInput->text().toDouble(&maxOk);
            if (!minOk || !maxOk || maximum <= minimum) {
                return;
            }
            const QSignalBlocker blocker(slider);
            slider->setValue(valueToSlider(value, minimum, maximum));
        });
    };
    registerRefSliderSync(0);
    registerRefSliderSync(1);
    registerRefSliderSync(2);

    constexpr qint64 SliderSendIntervalMs = 33;
    auto sendSetpointFromSlider = [this, slider, minimumInput, maximumInput, modes, currentModeIndex, lastSentSetpoints, setpointSendTimer, setpointFlushTimer, sliderDragAborted](bool force) {
        if (*sliderDragAborted) {
            setpointFlushTimer->stop();
            return;
        }
        const int index = *currentModeIndex;
        if (index < 0 || index >= 3 || index >= modes.size()) {
            setpointFlushTimer->stop();
            return;
        }
        if (m_device.mode() != index + 1 || m_device.error() != 0) {
            setpointFlushTimer->stop();
            return;
        }

        bool minOk = false;
        bool maxOk = false;
        const double minimum = minimumInput->text().toDouble(&minOk);
        const double maximum = maximumInput->text().toDouble(&maxOk);
        if (!minOk || !maxOk || maximum <= minimum) {
            setpointFlushTimer->stop();
            return;
        }

        const auto &mode = modes.at(index);
        const auto &reference = mode.params.at(mode.refIndex);
        if (!reference.accepts(minimum) || !reference.accepts(maximum)) {
            setpointFlushTimer->stop();
            return;
        }
        const int paramId = reference.paramId;
        if (paramId < 0) {
            setpointFlushTimer->stop();
            return;
        }

        const double value = sliderToValue(slider->value(), minimum, maximum);
        const double threshold = force ? 1e-6 : (std::pow(10.0, -mode.decimals) * 0.5);
        const double lastValue = lastSentSetpoints->at(index);
        if (!std::isnan(lastValue) && std::fabs(lastValue - value) < threshold) {
            setpointFlushTimer->stop();
            return;
        }
        if (!force && setpointSendTimer->isValid()) {
            const qint64 elapsed = setpointSendTimer->elapsed();
            if (elapsed < SliderSendIntervalMs) {
                const int remaining = int(SliderSendIntervalMs - elapsed);
                if (!setpointFlushTimer->isActive() || setpointFlushTimer->remainingTime() > remaining) {
                    setpointFlushTimer->start(qMax(1, remaining));
                }
                return;
            }
        }

        setpointFlushTimer->stop();
        if (m_device.sendParameterWrite(quint16(paramId), float(value))) {
            (*lastSentSetpoints)[index] = value;
            setpointSendTimer->restart();
        }
    };
    QObject::connect(setpointFlushTimer, &QTimer::timeout, card, [sendSetpointFromSlider]() {
        sendSetpointFromSlider(true);
    });

    auto syncRefFromSlider = [slider, refInputs, minimumInput, maximumInput, modes, currentModeIndex, sendSetpointFromSlider, sliderDragAborted]() {
        if (*sliderDragAborted) {
            return;
        }
        const int index = *currentModeIndex;
        if (index < 0 || index >= refInputs.size() || index >= modes.size() || !refInputs.at(index)) {
            return;
        }

        bool minOk = false;
        bool maxOk = false;
        double minimum = minimumInput->text().toDouble(&minOk);
        double maximum = maximumInput->text().toDouble(&maxOk);
        if (!minOk || !maxOk || maximum <= minimum) {
            return;
        }

        auto *input = refInputs.at(index);
        const auto &mode = modes.at(index);
        const double value = sliderToValue(slider->value(), minimum, maximum);
        const auto &ref = mode.params.at(mode.refIndex);
        if (!ref.accepts(minimum) || !ref.accepts(maximum)) return;
        const QString displayText = formatDebugValue(value, mode.decimals);
        if (input->text() != displayText) {
            const QSignalBlocker blocker(input);
            input->acceptText(displayText);
            resizeDebugInputToText(input);
        }
        sendSetpointFromSlider(false);
    };

    auto rememberRange = [minimumInput, maximumInput, currentModeIndex, modes, sliderRanges] {
        const int index = *currentModeIndex;
        if (index < 0 || index >= modes.size() || modes.at(index).refIndex < 0) return;
        bool okLo = false, okHi = false;
        const double lo = minimumInput->text().toDouble(&okLo);
        const double hi = maximumInput->text().toDouble(&okHi);
        const auto &ref = modes.at(index).params.at(modes.at(index).refIndex);
        if (okLo && okHi && lo < hi && ref.accepts(lo) && ref.accepts(hi))
            (*sliderRanges)[index] = {lo, hi};
    };

    // Recheck output limits because they may have changed on another page.
    auto showRange = [slider, minimumInput, maximumInput, currentModeIndex, modes, refInputs, setpointFlushTimer, sliderRanges] {
        const int index = *currentModeIndex;
        if (index < 0 || index >= modes.size() || modes.at(index).refIndex < 0) return;
        const auto &mode = modes.at(index);
        const auto &ref = mode.params.at(mode.refIndex);
        setpointFlushTimer->stop();
        auto &[lo, hi] = (*sliderRanges)[index];
        if (ref.outputLimit) {
            lo = std::clamp(lo, ref.lower(), ref.upper());
            hi = std::clamp(hi, ref.lower(), ref.upper());
        }
        if (lo >= hi) {
            lo = ref.outputLimit ? std::max(mode.minimum, ref.lower()) : mode.minimum;
            hi = ref.outputLimit ? std::min(mode.maximum, ref.upper()) : mode.maximum;
        }
        if (lo == hi) lo = hi = 0.0; // Speed Output Limit = 0, avoid displaying -0.00.
        minimumInput->acceptText(formatDebugValue(lo, mode.decimals));
        maximumInput->acceptText(formatDebugValue(hi, mode.decimals));
        slider->setEnabled(hi > lo);
        const QSignalBlocker blocker(slider);
        slider->setValue(valueToSlider(refInputs.at(index)->text().toDouble(), lo, hi));
    };
    auto commitRange = [rememberRange, showRange] {
        rememberRange();
        showRange();
    };
    m_restoreDebugRange = [showRange, sliderRanges, defaultRanges] {
        *sliderRanges = defaultRanges;
        showRange();
    };
    auto bindLimit = [&](int i, const QString &key, std::shared_ptr<double> limit) {
        registerDebugSync(key, slider, [=](double raw) {
            if (!std::isfinite(raw) || raw < 0.0 || raw > (i == 0 ? 40.0 : 400.0)) return;
            *limit = std::round(raw * 100.0) / 100.0;
            auto *input = refInputs.at(i);
            const double value = input->text().toDouble();
            if (std::abs(value) > *limit) {
                const QSignalBlocker blocker(input);
                input->acceptText(formatDebugValue(std::clamp(value, -*limit, *limit), 2));
                resizeDebugInputToText(input);
            }
            (*lastSentSetpoints)[i] = std::numeric_limits<double>::quiet_NaN();
            if (*currentModeIndex == i) {
                if (slider->isSliderDown()) *sliderDragAborted = true;
                commitRange();
            }
        });
    };
    bindLimit(0, QStringLiteral("current output limit"), currentLimit);
    bindLimit(1, QStringLiteral("speed output limit"), speedLimit);

    auto applyMode = [=](int index) {
        setpointFlushTimer->stop();
        // Tabs have NoFocus, so a direct click can precede editingFinished.
        rememberRange();
        *currentModeIndex = index;
        pages->setCurrentIndex(index);

        for (int i = 0; i < tabButtons.size(); ++i) {
            tabButtons.at(i)->setProperty("active", i == index);
            tabButtons.at(i)->style()->unpolish(tabButtons.at(i));
            tabButtons.at(i)->style()->polish(tabButtons.at(i));
        }

        const bool showSensorless = (index == 0 || index == 1);
        sensorlessWrap->setVisible(showSensorless);
        const bool hasSlider = index >= 0 && index < modes.size() && modes.at(index).refIndex >= 0;
        sliderPanel->setVisible(hasSlider);
        if (!hasSlider) {
            return;
        }

        unitLabel->setText(QString::fromUtf8(modes.at(index).sliderUnit));
        showRange();
    };

    for (int i = 0; i < tabButtons.size(); ++i) {
        QObject::connect(tabButtons.at(i), &QPushButton::clicked, card, [applyMode, i]() {
            applyMode(i);
        });
    }

    QObject::connect(leftButton, &QPushButton::clicked, card, [tabScroll]() {
        auto *bar = tabScroll->horizontalScrollBar();
        bar->setValue(bar->value() - 120);
    });
    QObject::connect(rightButton, &QPushButton::clicked, card, [tabScroll]() {
        auto *bar = tabScroll->horizontalScrollBar();
        bar->setValue(bar->value() + 120);
    });
    slider->installEventFilter(new DebugSliderDragFilter(sliderDragAborted, slider, syncSliderFromRef, card));
    QObject::connect(slider, &QSlider::valueChanged, card, syncRefFromSlider);
    QObject::connect(slider, &QSlider::sliderReleased, card, [slider, minimumInput, maximumInput, modes, currentModeIndex, syncDebugValue, sendSetpointFromSlider, syncSliderFromRef, sliderDragAborted]() {
        if (*sliderDragAborted) {
            *sliderDragAborted = false;
            syncSliderFromRef();
            return;
        }
        const int index = *currentModeIndex;
        if (index >= 0 && index < modes.size() && modes.at(index).refIndex >= 0) {
            bool minOk = false;
            bool maxOk = false;
            const double minimum = minimumInput->text().toDouble(&minOk);
            const double maximum = maximumInput->text().toDouble(&maxOk);
            const auto &ref = modes.at(index).params.at(modes.at(index).refIndex);
            if (minOk && maxOk && maximum > minimum && ref.accepts(minimum) && ref.accepts(maximum)) {
                const double value = sliderToValue(slider->value(), minimum, maximum);
                const char *syncKey = modes.at(index).params.at(modes.at(index).refIndex).syncKey;
                if (syncKey[0] != '\0') {
                    syncDebugValue(QString::fromLatin1(syncKey), slider, value);
                }
            }
        }
        sendSetpointFromSlider(true);
    });
    QObject::connect(minimumInput, &QLineEdit::editingFinished, card, commitRange);
    QObject::connect(maximumInput, &QLineEdit::editingFinished, card, commitRange);
    for (auto *input : refInputs) {
        if (input) {
            QObject::connect(input, &QLineEdit::editingFinished, card, syncSliderFromRef);
        }
    }

    applyMode(0);
    updateDebugRunStopState();
    return card;
}

QString MainWindow::calibrationStartConfirmPrompt(int debugTabIndex) const
{
    if (debugTabIndex == 3) {
        return QStringLiteral("开始参数辨识前，请确保电机处于空载状态且转轴可自由旋转。");
    }
    if (debugTabIndex == 4) {
        return QStringLiteral("开始编码器校准前，请确保已正确设置电机极对数，电机空载或轻载且转轴可双向自由旋转。");
    }
    if (debugTabIndex == 5) {
        return QStringLiteral("请先完成参数辨识和编码器校准。\n"
                              "确保电机空载，有感正反转均能持续稳定运行。\n"
                              "校准仅按 Calib Current 限流，请核对。");
    }
    return QString();
}

QWidget *MainWindow::createParameterTable()
{
    return makeCard();
}
