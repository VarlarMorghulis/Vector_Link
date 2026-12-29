#include "mainwindow.h"

#include "numericinput.h"
#include "styledmessagedialog.h"
#include "uiiconutils.h"
#include "vectorlinkprotocol.h"

#include <QAbstractButton>
#include <QDoubleValidator>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace {

QString sweepRejectionText(quint8 status, const VectorLinkProtocol::SweepStatus &info)
{
    using namespace VectorLinkProtocol;
    const bool speed = info.mode == SweepModeSpeed;
    const QString axis = speed ? "Speed" : info.mode == SweepModeCurrentId ? "Id" : "Iq";
    switch (info.rejection) {
    case SweepRejection::Mode: return "固件不支持所选扫频模式。";
    case SweepRejection::Active: return "已有扫频任务正在运行。";
    case SweepRejection::Fault: return "设备存在故障，请检查顶部故障信息。";
    case SweepRejection::ControlMode: return speed ? "设备未进入速度模式。" : "设备未进入电流模式。";
    case SweepRejection::SensorlessIf: return "无感控制仍在 I/F 拖动阶段，速度环尚未闭环。";
    case SweepRejection::Points: return "扫频点数应在 2 至 64 之间。";
    case SweepRejection::Frequency:
        return QString("频率需满足 0 < 起始频率 < 终止频率 ≤ %1 Hz。").arg(speed ? 1000 : 4000);
    case SweepRejection::Periods: return "稳定周期数和积分周期数均需大于 0。";
    case SweepRejection::Amplitude: return axis + " Ref sin 必须大于 0。";
    case SweepRejection::Limit:
        return QString("|%1 Ref dc| + %1 Ref sin 超过%2，请减小偏置或幅值。")
            .arg(axis, speed ? "速度输出限值或最大转速" : "电流输出限值或最大相电流");
    default: break;
    }
    // Legacy boards only reported the general protocol status.
    switch (status) {
    case 1: return "请求校验失败，请检查 USB 连接。";
    case 2: case 9: return "扫频请求帧格式或长度错误。";
    case 3: case 4: case 5: return "设备不支持此扫频指令，请检查固件版本。";
    case 6: return "固件未提供具体超限项，请检查频率、周期数和激励峰值。";
    case 7: return speed ? "设备禁止启动速度环扫频。" : "旧固件不支持在 MTPA/FW 开启时进行电流环扫频，请更新固件。";
    case 8: return speed ? "请确认设备已进入速度模式且无感 I/F 拖动已结束。" : "请确认设备已进入电流模式。";
    default: return "固件未提供可识别的拒绝原因，请检查设备状态和固件版本。";
    }
}

enum class AnalysisRowRole
{
    EditableParam,
    AxisSelect,
    ReadOnlyFc,
    ReadOnlyBandwidth,
    ReadOnlyPm,
};

class AnalysisRadioDotButton final : public QAbstractButton
{
public:
    explicit AnalysisRadioDotButton(QWidget *parent = nullptr)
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
            const QRectF inner(center.x() - innerSide / 2.0,
                               center.y() - innerSide / 2.0,
                               innerSide,
                               innerSide);
            painter.setBrush(Qt::white);
            painter.drawEllipse(inner);
            return;
        }

        QPen pen(dotColor);
        pen.setWidthF(1.2);
        painter.setPen(pen);
        painter.setBrush(Qt::white);
        painter.drawEllipse(outer.adjusted(0.6, 0.6, -0.6, -0.6));
    }
};

class ClickableChoiceLabel final : public QLabel
{
public:
    explicit ClickableChoiceLabel(const QString &text, QAbstractButton *target, QWidget *parent = nullptr)
        : QLabel(text, parent)
        , m_target(target)
    {
        setObjectName(QStringLiteral("debugParamLabel"));
        setCursor(Qt::PointingHandCursor);
        setFixedHeight(20);
        setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_target && m_target->isEnabled()) {
            m_target->click();
            return;
        }
        QLabel::mousePressEvent(event);
    }

private:
    QAbstractButton *m_target = nullptr;
};

struct AnalysisRowSpec
{
    AnalysisRowRole role;
    quint16 paramId;
    QString label;
    QString value;
    QString unit;
    bool integer;
    int decimals;
    bool editable;
    bool hasRange;
    double minimum;
    double maximum;
    QString comment;
    QString allowedValues;
    std::function<double()> speedLimit = {};
    double lower() const { return speedLimit && paramId == 0x0146 ? -speedLimit() : minimum; }
    double upper() const { return speedLimit ? speedLimit() : maximum; }
    bool accepts(double value) const {
        return std::isfinite(value) && (!hasRange || (value >= lower() && value <= upper()));
    }
};

// Mirrors the debug page's auto-sizing so the value stays left aligned inside the
// frame and the unit follows it directly.
void resizeAnalysisInputToText(QLineEdit *input)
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

QPushButton *makeAnalysisIconButton(QWidget *parent,
                                    const QString &iconPath,
                                    const QString &tooltip,
                                    int canvasSize = 34,
                                    int contentSize = 28)
{
    auto *button = new QPushButton(parent);
    button->setObjectName("debugRunStopButton");
    button->setCursor(Qt::PointingHandCursor);
    button->setFlat(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIcon(UiIconUtils::icon(iconPath,
                                      QSize(canvasSize, canvasSize),
                                      QSize(contentSize, contentSize)));
    button->setIconSize(QSize(contentSize, contentSize));
    button->setFixedSize(canvasSize, canvasSize);
    button->setToolTip(tooltip);
    return button;
}

// One parameter row: name, left aligned value with its unit, then the "comment"
// button that opens the same detail dialog the debug page uses.
QWidget *makeAnalysisRow(QWidget *parent, const AnalysisRowSpec &spec, NumericInput::Editor **inputOut)
{
    auto *row = new QWidget(parent);
    row->setObjectName("debugParamRow");
    row->setFixedHeight(30);

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(12, 0, 8, 0);
    layout->setSpacing(10);

    auto *nameLabel = new QLabel(spec.label, row);
    nameLabel->setObjectName("debugParamLabel");
    nameLabel->setMinimumWidth(180);
    nameLabel->setMaximumWidth(180);
    nameLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    layout->addWidget(nameLabel, 0, Qt::AlignVCenter);

    auto *frame = new QWidget(row);
    frame->setObjectName("debugParamInputFrame");
    frame->setFixedHeight(24);
    frame->setMinimumWidth(78);
    frame->setMaximumWidth(240);
    frame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *frameLayout = new QHBoxLayout(frame);
    frameLayout->setContentsMargins(6, 0, 6, 0);
    frameLayout->setSpacing(4);

    auto *input = new NumericInput::Editor(spec.value, frame);
    input->setObjectName("debugParamInput");
    input->setFrame(false);
    input->setFixedHeight(22);
    input->setTextMargins(0, 0, 0, 0);
    input->setProperty("editable", spec.editable);
    input->setReadOnly(!spec.editable);
    input->setFocusPolicy(spec.editable ? Qt::StrongFocus : Qt::NoFocus);
    input->setCursor(spec.editable ? Qt::IBeamCursor : Qt::ArrowCursor);
    if (spec.hasRange) {
        auto *validator = new QDoubleValidator(input);
        validator->setDecimals(spec.decimals);
        validator->setNotation(QDoubleValidator::StandardNotation);
        input->setValidator(validator);
    }
    resizeAnalysisInputToText(input);
    QObject::connect(input, &QLineEdit::textChanged, input, [input]() {
        resizeAnalysisInputToText(input);
    });
    if (spec.editable) {
        QObject::connect(input, &QLineEdit::editingFinished, row, [input, spec]() {
            if (input->isReadOnly() || !input->isEnabled()) {
                return;
            }
            bool ok = false;
            const double value = input->text().trimmed().toDouble(&ok);
            if (ok && input->hasAcceptableInput() && spec.accepts(value)) {
                input->acceptText(input->text());
                return;
            }
            input->restore();
            StyledMessageDialog::warning(input,
                                         QStringLiteral("参数超出范围"),
                                         QStringLiteral("%1\n允许范围：%2 - %3\n已恢复上一次有效值。")
                                             .arg(spec.label)
                                             .arg(QString::number(spec.lower(), 'f', spec.decimals))
                                             .arg(QString::number(spec.upper(), 'f', spec.decimals)));
        });
    }
    frameLayout->addWidget(input, 0, Qt::AlignVCenter);

    auto *unitLabel = new QLabel(spec.unit, frame);
    unitLabel->setObjectName("debugParamUnit");
    unitLabel->setVisible(!spec.unit.isEmpty());
    frameLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
    NumericInput::bindClickFocus(input, unitLabel);
    frameLayout->addStretch(1);

    layout->addWidget(frame, 1, Qt::AlignVCenter);

    auto *explain = new QPushButton(row);
    explain->setObjectName("debugParamExplainButton");
    explain->setCursor(Qt::PointingHandCursor);
    explain->setFlat(true);
    explain->setFocusPolicy(Qt::NoFocus);
    explain->setFixedSize(24, 24);
    UiIconUtils::applyRowActionIcon(explain, UiIconUtils::RowActionGlyph::Explain);
    explain->setToolTip(QStringLiteral("参数说明"));
    explain->setIconSize(QSize(20, 20));
    QObject::connect(explain, &QPushButton::clicked, explain, [explain, spec]() {
        QString detail = spec.comment;
        if (!spec.allowedValues.isEmpty()) {
            detail += QStringLiteral("\n允许取值：") + spec.allowedValues;
        }
        StyledMessageDialog::detail(explain, spec.label, detail);
    });
    layout->addWidget(explain, 0, Qt::AlignVCenter);

    if (inputOut) {
        *inputOut = input;
    }
    return row;
}

} // namespace

QWidget *MainWindow::createAnalysisPanel()
{
    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("analysisPanel");
    auto *layout = new QHBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    auto *card = new QFrame(panel);
    card->setObjectName("card");
    card->setMinimumWidth(360);
    card->setMaximumWidth(430);
    card->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);

    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 6, 10, 10);
    cardLayout->setSpacing(8);

    auto *tabBar = new QWidget(card);
    tabBar->setObjectName("debugModeTabBar");
    auto *tabLayout = new QHBoxLayout(tabBar);
    tabLayout->setContentsMargins(0, 0, 0, 0);
    tabLayout->setSpacing(4);

    m_analysisTabs.clear();
    const QStringList tabTitles = {QStringLiteral("Current Test"),
                                   QStringLiteral("Speed Test")};
    for (int i = 0; i < tabTitles.size(); ++i) {
        auto *tab = makeModeTab(tabTitles.at(i), tabBar, i == 0);
        tabLayout->addWidget(tab);
        m_analysisTabs.append(tab);

        connect(tab, &QPushButton::clicked, this, [this, i]() {
            for (int t = 0; t < m_analysisTabs.size(); ++t) {
                QPushButton *button = m_analysisTabs.at(t);
                button->setProperty("active", t == i);
                button->style()->unpolish(button);
                button->style()->polish(button);
            }
            if (m_analysisPages) {
                m_analysisPages->setCurrentIndex(i);
            }
        });
    }
    tabLayout->addStretch(1);
    cardLayout->addWidget(tabBar);

    m_analysisPages = new QStackedWidget(card);
    m_analysisPages->setObjectName("debugModePages");
    cardLayout->addWidget(m_analysisPages, 1);

    const auto maxSpeed = [this] {
        double limit;
        return readParameterUiValueByKey(QStringLiteral("max speed"), &limit) ? limit : 200.0;
    };
    const QList<QList<AnalysisRowSpec>> pages = {
        // Current Test
        {
            {AnalysisRowRole::AxisSelect, 0x0000, QStringLiteral("Id/Iq Select"), QStringLiteral("Id"), QString(),
             true, 0, true, false, 0.0, 1.0,
             QStringLiteral("电流环扫频激励轴选择（Id轴无转矩无需堵转，Iq轴需堵转或带载）"),
             QStringLiteral("Id；Iq")},
            {AnalysisRowRole::EditableParam, 0x0153, QStringLiteral("Id Ref dc"), QStringLiteral("0"), QStringLiteral("A"),
             false, 1, true, true, -25.0, 25.0,
             QStringLiteral("d轴电流直流分量设定值"),
             QStringLiteral("-25 - 25 A")},
            {AnalysisRowRole::EditableParam, 0x0154, QStringLiteral("Id Ref sin"), QStringLiteral("1"), QStringLiteral("A"),
             false, 1, true, true, 0.0, 5.0,
             QStringLiteral("d轴电流交流小信号设定值"),
             QStringLiteral("0 - 5 A")},
            {AnalysisRowRole::EditableParam, 0x0144, QStringLiteral("Iq Ref dc"), QStringLiteral("0"), QStringLiteral("A"),
             false, 1, true, true, 0.0, 25.0,
             QStringLiteral("q轴电流直流分量设定值"),
             QStringLiteral("0 - 25 A")},
            {AnalysisRowRole::EditableParam, 0x0145, QStringLiteral("Iq Ref sin"), QStringLiteral("1"), QStringLiteral("A"),
             false, 1, true, true, 0.0, 5.0,
             QStringLiteral("q轴电流交流小信号设定值"),
             QStringLiteral("0 - 5 A")},
            {AnalysisRowRole::EditableParam, 0x0148, QStringLiteral("Current Start Freq"), QStringLiteral("1"), QStringLiteral("Hz"),
             false, 1, true, true, 1.0, 4000.0,
             QStringLiteral("电流环扫频起始频率"),
             QStringLiteral("1 - 4000 Hz")},
            {AnalysisRowRole::EditableParam, 0x0149, QStringLiteral("Current End Freq"), QStringLiteral("1000"), QStringLiteral("Hz"),
             false, 1, true, true, 1.0, 4000.0,
             QStringLiteral("电流环扫频终止频率"),
             QStringLiteral("1 - 4000 Hz")},
            {AnalysisRowRole::EditableParam, 0x014A, QStringLiteral("Current Points"), QStringLiteral("30"), QString(),
             true, 0, true, true, 2.0, 64.0,
             QStringLiteral("电流环扫频取点数，对数等间隔"),
             QStringLiteral("2 - 64")},
            {AnalysisRowRole::EditableParam, 0x014B, QStringLiteral("Current Settle Periods"), QStringLiteral("5"), QString(),
             true, 0, true, true, 1.0, 200.0,
             QStringLiteral("每频点积分前的稳定周期数"),
             QStringLiteral("1 - 200")},
            {AnalysisRowRole::EditableParam, 0x014C, QStringLiteral("Current Integ Periods"), QStringLiteral("10"), QString(),
             true, 0, true, true, 1.0, 500.0,
             QStringLiteral("每频点锁相积分周期数"),
             QStringLiteral("1 - 500")},
            {AnalysisRowRole::ReadOnlyFc, 0x0000, QStringLiteral("Current Loop fc"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("电流环开环增益首次向下穿过 0 dB 的频率"),
             QString()},
            {AnalysisRowRole::ReadOnlyBandwidth, 0x0000, QStringLiteral("Current Loop Bandwidth"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("电流环闭环幅值相对首个频点首次下降 3 dB 的频率"),
             QString()},
            {AnalysisRowRole::ReadOnlyPm, 0x0000, QStringLiteral("Current Phase Margin"), QStringLiteral("--"), QStringLiteral("deg"),
             false, 1, false, false, 0.0, 0.0,
             QStringLiteral("电流环开环相位裕度（由闭环扫频反推）"),
             QString()},
        },
        // Speed Test
        {
            {AnalysisRowRole::EditableParam, 0x0146, QStringLiteral("Speed Ref dc"), QStringLiteral("0"), QStringLiteral("Turns/s"),
             false, 1, true, true, 0.0, 0.0,
             QStringLiteral("速度环直流分量设定值（建议大于交流幅值以避免过零静摩擦非线性）"),
             QStringLiteral("-Max Speed ~ Max Speed"), maxSpeed},
            {AnalysisRowRole::EditableParam, 0x0147, QStringLiteral("Speed Ref sin"), QStringLiteral("0"), QStringLiteral("Turns/s"),
             false, 1, true, true, 0.0, 0.0,
             QStringLiteral("速度环交流小信号设定值"),
             QStringLiteral("0 ~ Max Speed"), maxSpeed},
            {AnalysisRowRole::EditableParam, 0x014D, QStringLiteral("Speed Start Freq"), QStringLiteral("0.5"), QStringLiteral("Hz"),
             false, 1, true, true, 0.1, 1000.0,
             QStringLiteral("速度环扫频起始频率"),
             QStringLiteral("0.1 - 1000 Hz")},
            {AnalysisRowRole::EditableParam, 0x014E, QStringLiteral("Speed End Freq"), QStringLiteral("200"), QStringLiteral("Hz"),
             false, 1, true, true, 0.1, 1000.0,
             QStringLiteral("速度环扫频终止频率"),
             QStringLiteral("0.1 - 1000 Hz")},
            {AnalysisRowRole::EditableParam, 0x014F, QStringLiteral("Speed Points"), QStringLiteral("20"), QString(),
             true, 0, true, true, 2.0, 64.0,
             QStringLiteral("速度环扫频取点数，对数等间隔"),
             QStringLiteral("2 - 64")},
            {AnalysisRowRole::EditableParam, 0x0150, QStringLiteral("Speed Settle Periods"), QStringLiteral("5"), QString(),
             true, 0, true, true, 1.0, 200.0,
             QStringLiteral("每频点积分前的稳定周期数"),
             QStringLiteral("1 - 200")},
            {AnalysisRowRole::EditableParam, 0x0151, QStringLiteral("Speed Integ Periods"), QStringLiteral("10"), QString(),
             true, 0, true, true, 1.0, 500.0,
             QStringLiteral("每频点锁相积分周期数"),
             QStringLiteral("1 - 500")},
            {AnalysisRowRole::ReadOnlyFc, 0x0000, QStringLiteral("Speed Loop fc"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("速度环开环增益首次向下穿过 0 dB 的频率"),
             QString()},
            {AnalysisRowRole::ReadOnlyBandwidth, 0x0000, QStringLiteral("Speed Loop Bandwidth"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("速度环闭环幅值相对首个频点首次下降 3 dB 的频率"),
             QString()},
            {AnalysisRowRole::ReadOnlyPm, 0x0000, QStringLiteral("Speed Phase Margin"), QStringLiteral("--"), QStringLiteral("deg"),
             false, 1, false, false, 0.0, 0.0,
             QStringLiteral("速度环开环相位裕度（由闭环扫频反推）"),
             QString()},
        },
    };

    m_analysisParams.clear();
    m_analysisCurrentAxisId = true;

    for (int pageIndex = 0; pageIndex < pages.size(); ++pageIndex) {
        auto *scroll = new QScrollArea(m_analysisPages);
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

        for (const AnalysisRowSpec &spec : pages.at(pageIndex)) {
            if (spec.role == AnalysisRowRole::AxisSelect) {
                auto *row = new QWidget(page);
                row->setObjectName("debugParamRow");
                row->setFixedHeight(30);

                auto *rowLayout = new QHBoxLayout(row);
                rowLayout->setContentsMargins(12, 0, 8, 0);
                rowLayout->setSpacing(10);

                auto *nameLabel = new QLabel(spec.label, row);
                nameLabel->setObjectName("debugParamLabel");
                nameLabel->setMinimumWidth(180);
                nameLabel->setMaximumWidth(180);
                nameLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
                rowLayout->addWidget(nameLabel, 0, Qt::AlignVCenter);

                auto *choicePanel = new QWidget(row);
                choicePanel->setObjectName("debugParamChoicePanel");
                choicePanel->setFixedHeight(24);
                choicePanel->setMinimumWidth(78);
                choicePanel->setMaximumWidth(240);
                choicePanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                auto *choiceLayout = new QHBoxLayout(choicePanel);
                choiceLayout->setContentsMargins(0, 0, 0, 0);
                choiceLayout->setSpacing(0);

                auto *idButton = new AnalysisRadioDotButton(choicePanel);
                idButton->setToolTip(QStringLiteral("Id"));
                auto *iqButton = new AnalysisRadioDotButton(choicePanel);
                iqButton->setToolTip(QStringLiteral("Iq"));
                auto *idLabel = new ClickableChoiceLabel(QStringLiteral("Id"), idButton, choicePanel);
                auto *iqLabel = new ClickableChoiceLabel(QStringLiteral("Iq"), iqButton, choicePanel);
                idLabel->setFixedWidth(20);
                iqLabel->setFixedWidth(20);

                auto applyAxisChoice = [this, idButton, iqButton](double value) {
                    const bool useId = value >= 0.5;
                    m_analysisCurrentAxisId = useId;
                    const QSignalBlocker blockId(idButton);
                    const QSignalBlocker blockIq(iqButton);
                    idButton->setChecked(useId);
                    iqButton->setChecked(!useId);
                    updateAnalysisCurrentAxisState();
                };
                applyAxisChoice(1.0);

                choiceLayout->addWidget(idButton, 0, Qt::AlignVCenter);
                choiceLayout->addSpacing(4);
                choiceLayout->addWidget(idLabel, 0, Qt::AlignVCenter);
                choiceLayout->addSpacing(24);
                choiceLayout->addWidget(iqButton, 0, Qt::AlignVCenter);
                choiceLayout->addSpacing(4);
                choiceLayout->addWidget(iqLabel, 0, Qt::AlignVCenter);
                choiceLayout->addStretch(1);
                rowLayout->addWidget(choicePanel, 1, Qt::AlignVCenter);

                auto *explain = new QPushButton(row);
                explain->setObjectName("debugParamExplainButton");
                explain->setCursor(Qt::PointingHandCursor);
                explain->setFlat(true);
                explain->setFocusPolicy(Qt::NoFocus);
                explain->setFixedSize(24, 24);
                UiIconUtils::applyRowActionIcon(explain, UiIconUtils::RowActionGlyph::Explain);
                explain->setToolTip(QStringLiteral("参数说明"));
                QObject::connect(explain, &QPushButton::clicked, explain, [explain, spec]() {
                    QString detail = spec.comment;
                    if (!spec.allowedValues.isEmpty()) {
                        detail += QStringLiteral("\n允许取值：") + spec.allowedValues;
                    }
                    StyledMessageDialog::detail(explain, spec.label, detail);
                });
                rowLayout->addWidget(explain, 0, Qt::AlignVCenter);

                connect(idButton, &QAbstractButton::clicked, row, [applyAxisChoice]() {
                    applyAxisChoice(1.0);
                });
                connect(iqButton, &QAbstractButton::clicked, row, [applyAxisChoice]() {
                    applyAxisChoice(0.0);
                });
                registerParameterUiBinding(QStringLiteral("analysis/axis_select"), row,
                    [applyAxisChoice](double value) {
                        applyAxisChoice(value);
                    },
                    [this](double *value) {
                        *value = m_analysisCurrentAxisId ? 1.0 : 0.0;
                        return true;
                    });

                pageLayout->addWidget(row);
                continue;
            }

            NumericInput::Editor *input = nullptr;
            pageLayout->addWidget(makeAnalysisRow(page, spec, &input));
            auto &results = m_analysisResults[pageIndex];
            if (spec.role == AnalysisRowRole::ReadOnlyFc) {
                results.fc = input;
                continue;
            }
            if (spec.role == AnalysisRowRole::ReadOnlyBandwidth) {
                results.bandwidth = input;
                continue;
            }
            if (spec.role == AnalysisRowRole::ReadOnlyPm) {
                results.pm = input;
                continue;
            }
            AnalysisParamBinding binding;
            input->setProperty("gainParamId",spec.paramId);
            binding.paramId = spec.paramId;
            binding.input = input;
            binding.integer = spec.integer;
            binding.decimals = spec.decimals;
            binding.page = pageIndex;
            m_analysisParams.append(binding);
            // Sweep settings stay local until a sweep starts or restored defaults are saved.
            const QString key = QStringLiteral("analysis/%1").arg(spec.paramId);
            registerParameterUiBinding(key, input,
                [input, spec](double value) {
                    const QSignalBlocker blocker(input);
                    input->acceptText(QString::number(value, 'f', spec.decimals));
                    resizeAnalysisInputToText(input);
                },
                [input, spec](double *value) {
                    bool ok = false;
                    const double parsed = input->text().toDouble(&ok);
                    if (!ok || !input->hasAcceptableInput() || !spec.accepts(parsed)) return false;
                    *value = parsed;
                    return true;
                });
            registerExtraDefault(spec.paramId, key);
        }
        pageLayout->addStretch(1);
        scroll->setWidget(page);
        m_analysisPages->addWidget(scroll);
    }

    // Kept hidden while there is nothing to report, so no placeholder text sits
    // on the page when the sweep is idle.
    m_analysisStatusLabel = new QLabel(QString(), card);
    m_analysisStatusLabel->setObjectName("muted");
    m_analysisStatusLabel->setWordWrap(true);
    m_analysisStatusLabel->setVisible(false);
    cardLayout->addWidget(m_analysisStatusLabel);

    auto *buttonRow = new QWidget(card);
    auto *buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(10);

    m_analysisRunButton = makeAnalysisIconButton(buttonRow,
                                                 QStringLiteral(":/debug_run.png"),
                                                 QStringLiteral("开始扫频"));
    m_analysisStopButton = makeAnalysisIconButton(buttonRow,
                                                  QStringLiteral(":/debug_stop.png"),
                                                  QStringLiteral("停止扫频"));

    buttonLayout->addWidget(m_analysisRunButton, 0, Qt::AlignCenter);
    buttonLayout->addWidget(m_analysisStopButton, 0, Qt::AlignCenter);
    buttonLayout->addStretch(1);
    cardLayout->addWidget(buttonRow);

    connect(m_analysisRunButton, &QPushButton::clicked, this, [this]() { startSweep(); });
    connect(m_analysisStopButton, &QPushButton::clicked, this, [this]() { stopSweep(); });

    m_bodePlot = new BodePlotWidget(panel);
    connect(m_bodePlot, &BodePlotWidget::exportRequested, this, &MainWindow::exportSweepCsv);

    layout->addWidget(card, 0);
    layout->addWidget(m_bodePlot, 1);

    updateAnalysisCurrentAxisState();
    resetSweepUi(false, QString());
    return panel;
}

void MainWindow::updateAnalysisCurrentAxisState()
{
    auto setInputEditable = [](QLineEdit *input, bool editable) {
        if (!input) {
            return;
        }
        input->setProperty("editable", editable);
        input->setReadOnly(!editable);
        input->setEnabled(editable);
        input->setFocusPolicy(editable ? Qt::StrongFocus : Qt::NoFocus);
        input->setCursor(editable ? Qt::IBeamCursor : Qt::ArrowCursor);
        if (!editable && input->hasFocus()) {
            input->clearFocus();
        }
        input->style()->unpolish(input);
        input->style()->polish(input);
        input->update();
    };

    for (const AnalysisParamBinding &binding : std::as_const(m_analysisParams)) {
        if (binding.page != 0 || !binding.input) {
            continue;
        }
        if (binding.paramId == 0x0153 || binding.paramId == 0x0154) {
            setInputEditable(binding.input, m_analysisCurrentAxisId);
        } else if (binding.paramId == 0x0144 || binding.paramId == 0x0145) {
            setInputEditable(binding.input, !m_analysisCurrentAxisId);
        }
    }
}

void MainWindow::ensureAnalysisPanelCreated()
{
    if (m_analysisPanelInitialized) {
        return;
    }

    QWidget *oldPanel = m_analysisPanel;
    QWidget *newPanel = createAnalysisPanel();
    newPanel->setVisible(oldPanel ? oldPanel->isVisible() : false);

    if (m_workArea && m_workArea->layout() && oldPanel) {
        auto *layout = qobject_cast<QBoxLayout *>(m_workArea->layout());
        const int index = layout ? layout->indexOf(oldPanel) : -1;
        int stretch = 1;
        if (layout && index >= 0) {
            stretch = layout->stretch(index);
            layout->removeWidget(oldPanel);
            layout->insertWidget(index, newPanel, stretch);
        } else {
            m_workArea->layout()->replaceWidget(oldPanel, newPanel);
        }
        oldPanel->deleteLater();
    }

    m_analysisPanel = newPanel;
    m_analysisPanelInitialized = true;
}

void MainWindow::resetSweepUi(bool running, const QString &statusText)
{
    if (m_analysisStatusLabel) {
        m_analysisStatusLabel->setText(statusText);
        m_analysisStatusLabel->setVisible(!statusText.isEmpty());
    }
    if (m_analysisRunButton) {
        m_analysisRunButton->setEnabled(!running);
    }
    if (m_analysisStopButton) {
        m_analysisStopButton->setEnabled(running);
    }
    if (m_bodePlot) {
        m_bodePlot->setExportEnabled(m_bodePlot->hasData());
    }
}

QString MainWindow::sweepStartConfirmPrompt(int page) const
{
    if (page == 0) {
        return m_analysisCurrentAxisId
                   ? QString()
                   : QStringLiteral("启用q轴扫频，请确保电机已锁轴");
    }
    if (page == 1) {
        return QStringLiteral("电机将启动，请注意安全");
    }
    return QString();
}

void MainWindow::startSweep(bool confirmedByOperator)
{
    m_sweepStartError.clear();
    if (m_sweepRunning || m_sweepDisablePending) {
        return;
    }
    if (!m_device.isOpen()) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("设备未连接"),
                                     QStringLiteral("请先连接设备后再开始扫频。"));
        return;
    }

    const int page = m_analysisPages ? m_analysisPages->currentIndex() : 0;

    auto reject = [this](const QString &reason) {
        m_sweepStartError = reason;
        resetSweepUi(false, reason);
    };
    const auto connection = m_device.generation();
    const auto epoch = m_device.statusEpoch();

    QVector<QPair<quint16, float>> pendingWrites;
    for (const AnalysisParamBinding &binding : std::as_const(m_analysisParams)) {
        if (binding.page != page || !binding.input) {
            continue;
        }
        double parsed;
        if (!readParameterUiValueByKey(QStringLiteral("analysis/%1").arg(binding.paramId), &parsed)) {
            reject(startFieldName(binding.paramId) + " 数值无效，请检查输入范围。");
            return;
        }
        const float value = binding.integer ? float(std::lround(parsed)) : float(parsed);
        pendingWrites.append({binding.paramId, value});
    }

    auto valueFor = [this](quint16 paramId, double *out) {
        for (const AnalysisParamBinding &binding : std::as_const(m_analysisParams)) {
            if (binding.paramId == paramId && binding.input) {
                bool ok = false;
                const double value = binding.input->text().trimmed().toDouble(&ok);
                if (ok) {
                    *out = value;
                    return true;
                }
            }
        }
        return false;
    };

    double fStart = 0.0;
    double fEnd = 0.0;
    const quint16 startId = (page == 0) ? 0x0148 : 0x014D;
    const quint16 endId = (page == 0) ? 0x0149 : 0x014E;
    if (!valueFor(startId, &fStart) || !valueFor(endId, &fEnd) || fStart <= 0.0 || fEnd <= fStart) {
        reject("起始频率必须大于 0，且终止频率必须大于起始频率。");
        return;
    }
    const quint16 amplitudeId = page == 1 ? 0x0147 : m_analysisCurrentAxisId ? 0x0154 : 0x0145;
    double amplitude = 0;
    if (!valueFor(amplitudeId, &amplitude) || !(amplitude > 0)) {
        reject(startFieldName(amplitudeId) + " 必须大于 0。");
        return;
    }

    const QString confirmPrompt = sweepStartConfirmPrompt(page);
    if (!m_demo && !confirmedByOperator && !confirmPrompt.isEmpty()) {
        if (!StyledMessageDialog::confirm(this,
                                          QStringLiteral("安全提示"),
                                          confirmPrompt,
                                          QStringLiteral("OK"),
                                          QStringLiteral("Cancel"))) {
            return;
        }
        if (!m_device.isOpen()) {
            return;
        }
    }

    if (!checkRunConditions(connection, epoch)) return;
    // Push the parameters of the selected test to the device before arming it,
    // mirroring the debug page's "configure then run" sequence.
    for (const auto &entry : std::as_const(pendingWrites)) {
        if (connection != m_device.generation() || epoch != m_device.statusEpoch()
            || (m_runGuard && !m_runGuard())) return;
        float confirmed = 0.0f;
        DeviceSession::Reply reply;
        if (!m_device.sendParameterWriteConfirmed(entry.first, entry.second, &confirmed, &reply)) {
            const auto reason = startStateError(connection, epoch);
            reject(reason.isEmpty() ? tr("写入 %1 失败。%2").arg(startFieldName(entry.first), startReplyText(reply))
                                    : reason);
            return;
        }
    }

    if (!checkRunConditions(connection, epoch)) return;
    if (m_bodePlot) {
        m_bodePlot->setPlan(fStart, fEnd);
        m_bodePlot->beginSweep();
    }
    for (const auto &results : m_analysisResults) {
        for (auto *field : {results.fc, results.bandwidth, results.pm})
            field->setText(QStringLiteral("--"));
    }

    const int targetMode = (page == 0) ? 1 : 2; // Current_Mode / Speed_Mode
    const auto failure = startMotorMode(targetMode, connection, true);
    if (!failure.isEmpty()) {
        reject(failure);
        if (!m_runGuard)
            StyledMessageDialog::warning(this, tr("扫频启动失败"), failure);
        if (m_bodePlot) {
            m_bodePlot->clearData();
        }
        return;
    }

    const quint8 sweepMode = (page == 0)
                                 ? (m_analysisCurrentAxisId ? VectorLinkProtocol::SweepModeCurrentId
                                                            : VectorLinkProtocol::SweepModeCurrent)
                                 : VectorLinkProtocol::SweepModeSpeed;
    // A transport can deliver its response synchronously inside sendSweepStart.
    m_sweepMode = page;
    m_sweepPointCount = 0;
    m_sweepRunning = true;
    resetSweepUi(true, QStringLiteral("正在请求扫频…"));
    if (!m_device.sendSweepStart(sweepMode, VectorLinkProtocol::SweepFlagNone)) {
        m_sweepRunning = false;
        const bool stopped = m_device.writeModeCommand(0) && m_device.mode() == 0;
        reject(stopped ? tr("扫频指令发送失败，已确认停机。") : tr("扫频指令发送失败，未确认停机，请立即检查设备状态。"));
        if (!m_runGuard)
            StyledMessageDialog::warning(this, tr("发送失败"), m_sweepStartError);
    }
}

void MainWindow::stopSweep()
{
    if (!m_sweepRunning) {
        return;
    }
    if (!m_device.isOpen()) {
        m_sweepRunning = false;
        resetSweepUi(false, QStringLiteral("设备未连接"));
        return;
    }

    m_device.sendSweepStop();
    resetSweepUi(true, QStringLiteral("正在停止…"));

    // Disabling the power stage re-enters the serial pump, so defer it until the
    // current call stack has unwound.
    scheduleSweepDisable();
}

void MainWindow::scheduleSweepDisable()
{
    if (m_sweepDisablePending || m_serialCloseInProgress)
        return;
    m_sweepDisablePending = true;
    const auto connection = m_device.generation();
    QTimer::singleShot(0, this, [this, connection]() {
        m_sweepDisablePending = false;
        if (m_serialCloseInProgress || connection != m_device.generation() || !m_device.available())
            return;
        if (!m_device.writeModeCommand(0) || m_device.mode() != 0)
            StyledMessageDialog::warning(this, tr("未确认停机"), tr("扫频结束后未确认停机，请立即检查设备。"));
    });
}

void MainWindow::exportSweepCsv()
{
    if (!m_bodePlot || !m_bodePlot->hasData()) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("没有可导出的数据"),
                                     QStringLiteral("请先完成一次扫频。"));
        return;
    }

    const QString path = QFileDialog::getSaveFileName(this,
                                                      QStringLiteral("导出扫频结果"),
                                                      csvExportPath(QStringLiteral("sweep.csv")),
                                                      QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    if (!m_bodePlot->exportCsv(path)) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("导出失败"),
                                     QStringLiteral("无法写入所选文件。"));
    }
}

void MainWindow::onSweepConfigured(quint8 status, const VectorLinkProtocol::SweepStatus &info)
{
    if (!info.accepted || status != 0) {
        m_sweepRunning = false;
        if (m_bodePlot) {
            m_bodePlot->clearData();
        }
        m_sweepStartError = QStringLiteral("扫频被拒绝，") + sweepRejectionText(status, info);
        resetSweepUi(false, m_sweepStartError);
        scheduleSweepDisable();
        return;
    }
    if (m_sweepRunning && info.state != 0) {
        m_sweepPointCount = int(info.pointCount);
        resetSweepUi(true, QStringLiteral("扫频进行中…"));
    }
}

void MainWindow::onSweepPointReceived(const VectorLinkProtocol::SweepPoint &point)
{
    if (!m_sweepRunning) {
        return;
    }
    if (m_bodePlot) {
        m_bodePlot->addPoint(point.freqHz, point.gainDb, point.phaseDeg, point.satFlags);
    }
    if (m_analysisStatusLabel) {
        m_analysisStatusLabel->setText(QStringLiteral("扫频进行中… %1 / %2 点")
                                           .arg(int(point.pointIndex) + 1)
                                           .arg(int(point.totalPoints)));
    }
}

void MainWindow::onSweepFinished(const VectorLinkProtocol::SweepDone &done)
{
    using namespace VectorLinkProtocol;
    m_sweepRunning = false;

    QString text;
    switch (done.reason) {
    case SweepDoneCompleted:
        text = QStringLiteral("扫频完成");
        break;
    case SweepDoneStopped:
        text = QStringLiteral("扫频已停止");
        break;
    case SweepDoneFault:
        text = QStringLiteral("设备故障，扫频中止");
        break;
    case SweepDoneDisconnected:
        text = QStringLiteral("设备已断开，扫频中止");
        break;
    default:
        text = QStringLiteral("扫频结束");
        break;
    }

    if (m_bodePlot) {
        m_bodePlot->finishSweep();
        const auto &results = m_analysisResults[m_sweepMode];
        const auto hz = [](double value) {
            return QString::number(value, 'f', value < 100.0 ? 2 : 1);
        };
        double fc, pm, bandwidth;
        if (m_bodePlot->phaseMarginDeg(&pm, &fc)) {
            results.fc->setText(hz(fc));
            results.pm->setText(QString::number(pm, 'f', 1));
            text += QStringLiteral("，开环 fc %1 Hz，相位裕度 %2°").arg(hz(fc)).arg(pm, 0, 'f', 1);
        } else {
            text += QStringLiteral("，未找到开环 0 dB 点");
        }
        if (m_bodePlot->minus3dBFrequency(&bandwidth)) {
            results.bandwidth->setText(hz(bandwidth));
            text += QStringLiteral("，闭环带宽 %1 Hz").arg(hz(bandwidth));
        } else {
            text += QStringLiteral("，未找到闭环 -3 dB 点");
        }
        const int satCount = m_bodePlot->saturatedPointCount();
        if (satCount > 0) {
            text += QStringLiteral("（注意：%1 个频点发生饱和）").arg(satCount);
        }
    }
    resetSweepUi(false, text);

    // The firmware already dropped the excitation; make sure the power stage
    // is off as well.
    scheduleSweepDisable();
}
