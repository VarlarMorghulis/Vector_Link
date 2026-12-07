#include "mainwindow.h"

#include "styledmessagedialog.h"
#include "uiiconutils.h"
#include "vectorlinkprotocol.h"

#include <QDoubleValidator>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>
#include <utility>

namespace {

struct AnalysisRowSpec
{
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
QWidget *makeAnalysisRow(QWidget *parent, const AnalysisRowSpec &spec, QLineEdit **inputOut)
{
    auto *row = new QWidget(parent);
    row->setObjectName("debugParamRow");
    row->setFixedHeight(30);

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(12, 0, 8, 0);
    layout->setSpacing(10);

    auto *nameLabel = new QLabel(spec.label, row);
    nameLabel->setObjectName("debugParamLabel");
    nameLabel->setMinimumWidth(160);
    nameLabel->setMaximumWidth(160);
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

    auto *input = new QLineEdit(spec.value, frame);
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
            bool ok = false;
            const double value = input->text().trimmed().toDouble(&ok);
            if (!ok || !spec.hasRange || (value >= spec.minimum && value <= spec.maximum)) {
                return;
            }
            StyledMessageDialog::warning(input,
                                         QStringLiteral("参数超出范围"),
                                         QStringLiteral("%1\n允许范围：%2 - %3\n请输入范围内的数值。")
                                             .arg(spec.label)
                                             .arg(QString::number(spec.minimum, 'f', spec.decimals))
                                             .arg(QString::number(spec.maximum, 'f', spec.decimals)));
            input->setFocus();
        });
    }
    frameLayout->addWidget(input, 0, Qt::AlignVCenter);

    auto *unitLabel = new QLabel(spec.unit, frame);
    unitLabel->setObjectName("debugParamUnit");
    unitLabel->setVisible(!spec.unit.isEmpty());
    frameLayout->addWidget(unitLabel, 0, Qt::AlignVCenter);
    frameLayout->addStretch(1);

    layout->addWidget(frame, 1, Qt::AlignVCenter);

    auto *explain = makeAnalysisIconButton(row,
                                           QStringLiteral(":/param_explain_v3.png"),
                                           QStringLiteral("查看参数说明"),
                                           24,
                                           20);
    explain->setObjectName("debugParamExplainButton");
    explain->setIcon(UiIconUtils::icon(QStringLiteral(":/param_explain_v3.png"),
                                       QSize(20, 20),
                                       QSize(18, 18),
                                       UiIconUtils::BoundsMode::Alpha));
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

    const QList<QList<AnalysisRowSpec>> pages = {
        // Current Test
        {
            {0x0144, QStringLiteral("Iq Ref dc"), QStringLiteral("5"), QStringLiteral("A"),
             false, 1, true, true, 0.0, 25.0,
             QStringLiteral("q轴电流直流分量设定值"),
             QStringLiteral("0 - 25 A")},
            {0x0145, QStringLiteral("Iq Ref sin"), QStringLiteral("1"), QStringLiteral("A"),
             false, 1, true, true, 0.0, 5.0,
             QStringLiteral("q轴电流交流小信号设定值"),
             QStringLiteral("0 - 5 A")},
            {0x0148, QStringLiteral("Current Start Freq"), QStringLiteral("1"), QStringLiteral("Hz"),
             false, 1, true, true, 1.0, 1000.0,
             QStringLiteral("电流环扫频起始频率"),
             QStringLiteral("1 - 1000 Hz")},
            {0x0149, QStringLiteral("Current End Freq"), QStringLiteral("1000"), QStringLiteral("Hz"),
             false, 1, true, true, 1.0, 1000.0,
             QStringLiteral("电流环扫频终止频率"),
             QStringLiteral("1 - 1000 Hz")},
            {0x014A, QStringLiteral("Current Points"), QStringLiteral("30"), QString(),
             true, 0, true, true, 2.0, 64.0,
             QStringLiteral("电流环扫频取点数，对数等间隔"),
             QStringLiteral("2 - 64")},
            {0x014B, QStringLiteral("Current Settle Periods"), QStringLiteral("5"), QString(),
             true, 0, true, true, 1.0, 200.0,
             QStringLiteral("每频点积分前的稳定周期数"),
             QStringLiteral("1 - 200")},
            {0x014C, QStringLiteral("Current Integ Periods"), QStringLiteral("10"), QString(),
             true, 0, true, true, 1.0, 500.0,
             QStringLiteral("每频点锁相积分周期数"),
             QStringLiteral("1 - 500")},
            {0x0000, QStringLiteral("Current Loop fc"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("电流环闭环带宽"),
             QString()},
        },
        // Speed Test
        {
            {0x0146, QStringLiteral("Speed Ref dc"), QStringLiteral("0"), QStringLiteral("Turns/s"),
             false, 1, true, false, 0.0, 0.0,
             QStringLiteral("速度环直流分量设定值"),
             QString()},
            {0x0147, QStringLiteral("Speed Ref sin"), QStringLiteral("0"), QStringLiteral("Turns/s"),
             false, 1, true, false, 0.0, 0.0,
             QStringLiteral("速度环交流小信号设定值"),
             QString()},
            {0x014D, QStringLiteral("Speed Start Freq"), QStringLiteral("0.5"), QStringLiteral("Hz"),
             false, 1, true, true, 0.1, 1000.0,
             QStringLiteral("速度环扫频起始频率"),
             QStringLiteral("0.1 - 1000 Hz")},
            {0x014E, QStringLiteral("Speed End Freq"), QStringLiteral("200"), QStringLiteral("Hz"),
             false, 1, true, true, 0.1, 1000.0,
             QStringLiteral("速度环扫频终止频率"),
             QStringLiteral("0.1 - 1000 Hz")},
            {0x014F, QStringLiteral("Speed Points"), QStringLiteral("20"), QString(),
             true, 0, true, true, 2.0, 64.0,
             QStringLiteral("速度环扫频取点数，对数等间隔"),
             QStringLiteral("2 - 64")},
            {0x0150, QStringLiteral("Speed Settle Periods"), QStringLiteral("5"), QString(),
             true, 0, true, true, 1.0, 200.0,
             QStringLiteral("每频点积分前的稳定周期数"),
             QStringLiteral("1 - 200")},
            {0x0151, QStringLiteral("Speed Integ Periods"), QStringLiteral("10"), QString(),
             true, 0, true, true, 1.0, 500.0,
             QStringLiteral("每频点锁相积分周期数"),
             QStringLiteral("1 - 500")},
            {0x0000, QStringLiteral("Speed Loop fc"), QStringLiteral("--"), QStringLiteral("Hz"),
             false, 2, false, false, 0.0, 0.0,
             QStringLiteral("速度环闭环带宽"),
             QString()},
        },
    };

    m_analysisParams.clear();
    m_analysisCurrentFcInput = nullptr;
    m_analysisSpeedFcInput = nullptr;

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
            QLineEdit *input = nullptr;
            pageLayout->addWidget(makeAnalysisRow(page, spec, &input));
            if (!spec.editable) {
                if (pageIndex == 0) {
                    m_analysisCurrentFcInput = input;
                } else {
                    m_analysisSpeedFcInput = input;
                }
                continue;
            }
            AnalysisParamBinding binding;
            binding.paramId = spec.paramId;
            binding.input = input;
            binding.integer = spec.integer;
            binding.decimals = spec.decimals;
            binding.page = pageIndex;
            m_analysisParams.append(binding);
            // Sweep configuration is local until the user starts a sweep.
            registerParameterUiBinding(QStringLiteral("analysis/%1").arg(spec.paramId), input,
                [input, spec](double value) {
                    const QSignalBlocker blocker(input);
                    input->setText(QString::number(value, 'f', spec.decimals));
                    resizeAnalysisInputToText(input);
                },
                [input, spec](double *value) {
                    bool ok = false;
                    const double parsed = input->text().toDouble(&ok);
                    if (!ok || !std::isfinite(parsed)
                        || (spec.hasRange && (parsed < spec.minimum || parsed > spec.maximum))) return false;
                    *value = parsed;
                    return true;
                });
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

    resetSweepUi(false, QString());
    return panel;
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

void MainWindow::startSweep()
{
    if (m_sweepRunning) {
        return;
    }
    if (!m_serial || !m_serial->isOpen()) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("设备未连接"),
                                     QStringLiteral("请先连接设备后再开始扫频。"));
        return;
    }

    const int page = m_analysisPages ? m_analysisPages->currentIndex() : 0;

    readDeviceStatusBlocking();
    if (m_deviceModeRaw != 0 || m_deviceErrorRaw != 0) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("设备状态不允许"),
                                     QStringLiteral("请先停止电机并清除故障，再开始扫频。"));
        return;
    }

    // Push the parameters of the selected test to the device before arming it,
    // mirroring the debug page's "configure then run" sequence.
    for (const AnalysisParamBinding &binding : std::as_const(m_analysisParams)) {
        if (binding.page != page || !binding.input) {
            continue;
        }
        bool valueOk = false;
        const double parsed = binding.input->text().trimmed().toDouble(&valueOk);
        if (!valueOk) {
            StyledMessageDialog::warning(this,
                                         QStringLiteral("参数无效"),
                                         QStringLiteral("扫频参数中存在无法解析的数值，请检查后重试。"));
            return;
        }
        const float value = binding.integer ? float(std::lround(parsed)) : float(parsed);
        float confirmed = 0.0f;
        if (!sendParameterWriteConfirmed(binding.paramId, value, &confirmed)) {
            StyledMessageDialog::warning(this,
                                         QStringLiteral("参数写入失败"),
                                         QStringLiteral("设备未确认参数写入，扫频未开始。"));
            return;
        }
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
        StyledMessageDialog::warning(this,
                                     QStringLiteral("扫频范围无效"),
                                     QStringLiteral("起始频率必须大于 0，且终止频率必须大于起始频率。"));
        return;
    }

    if (m_bodePlot) {
        m_bodePlot->setPlan(fStart, fEnd);
        m_bodePlot->beginSweep();
    }
    if (m_analysisCurrentFcInput) {
        m_analysisCurrentFcInput->setText(QStringLiteral("--"));
    }
    if (m_analysisSpeedFcInput) {
        m_analysisSpeedFcInput->setText(QStringLiteral("--"));
    }

    const int targetMode = (page == 0) ? 1 : 2; // Current_Mode / Speed_Mode
    float confirmedMode = 0.0f;
    if (!writeModeCommand(targetMode, &confirmedMode) ||
        int(std::lround(confirmedMode)) != targetMode) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("模式切换失败"),
                                     QStringLiteral("无法进入对应的控制模式，扫频未开始。"));
        if (m_bodePlot) {
            m_bodePlot->clearData();
        }
        return;
    }

    const QByteArray frame = VectorLinkProtocol::buildSweepStartFrame(
        (page == 0) ? VectorLinkProtocol::SweepModeCurrent : VectorLinkProtocol::SweepModeSpeed,
        VectorLinkProtocol::SweepFlagPhaseCompensation,
        m_sweepSeq);
    if (m_serial->write(frame) != frame.size()) {
        StyledMessageDialog::warning(this,
                                     QStringLiteral("发送失败"),
                                     QStringLiteral("扫频启动指令发送失败。"));
        float restoreMode = 0.0f;
        writeModeCommand(0, &restoreMode);
        return;
    }
    ++m_sweepSeq;

    m_sweepMode = page;
    m_sweepPointCount = 0;
    m_sweepRunning = true;
    resetSweepUi(true, QStringLiteral("扫频进行中…"));
}

void MainWindow::stopSweep()
{
    if (!m_sweepRunning) {
        return;
    }
    if (!m_serial || !m_serial->isOpen()) {
        m_sweepRunning = false;
        resetSweepUi(false, QStringLiteral("设备未连接"));
        return;
    }

    const QByteArray frame = VectorLinkProtocol::buildSweepStopFrame(m_sweepSeq);
    ++m_sweepSeq;
    m_serial->write(frame);
    resetSweepUi(true, QStringLiteral("正在停止…"));

    // Disabling the power stage re-enters the serial pump, so defer it until the
    // current call stack has unwound.
    QTimer::singleShot(0, this, [this]() {
        if (!m_serial || !m_serial->isOpen()) {
            return;
        }
        float confirmedMode = 0.0f;
        if (writeModeCommand(0, &confirmedMode)) {
            applyDeviceStatus(int(std::lround(confirmedMode)), m_deviceErrorRaw);
        }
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

void MainWindow::handleSweepFrame(quint8 op, quint8 seq, quint8 status, const QByteArray &payload)
{
    Q_UNUSED(seq);
    using namespace VectorLinkProtocol;

    if (op == OpSweepConfigResp) {
        SweepStatus info;
        if (!parseSweepConfigPayload(payload, &info)) {
            return;
        }
        if (!info.accepted) {
            m_sweepRunning = false;
            if (m_bodePlot) {
                m_bodePlot->clearData();
            }
            resetSweepUi(false,
                         QStringLiteral("设备拒绝了扫频请求（状态码 %1）。").arg(int(status)));
            QTimer::singleShot(0, this, [this]() {
                if (!m_serial || !m_serial->isOpen()) {
                    return;
                }
                float confirmedMode = 0.0f;
                if (writeModeCommand(0, &confirmedMode)) {
                    applyDeviceStatus(int(std::lround(confirmedMode)), m_deviceErrorRaw);
                }
            });
            return;
        }
        m_sweepPointCount = int(info.pointCount);
        return;
    }

    if (op == OpSweepResult) {
        if (!m_sweepRunning) {
            return;
        }
        SweepPoint point;
        if (!parseSweepResultPayload(payload, &point)) {
            return;
        }
        if (m_bodePlot) {
            m_bodePlot->addPoint(point.freqHz, point.gainDb, point.phaseDeg);
        }
        if (m_analysisStatusLabel) {
            m_analysisStatusLabel->setText(QStringLiteral("扫频进行中… %1 / %2 点")
                                               .arg(int(point.pointIndex) + 1)
                                               .arg(int(point.totalPoints)));
        }
        return;
    }

    if (op == OpSweepDone) {
        SweepDone done;
        if (!parseSweepDonePayload(payload, &done)) {
            return;
        }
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
            double fc = 0.0;
            if (m_bodePlot->minus3dBFrequency(&fc)) {
                text += QStringLiteral("，-3dB 带宽 %1 Hz")
                            .arg(fc, 0, 'f', fc < 100.0 ? 2 : 1);
                QLineEdit *target = (m_sweepMode == 0) ? m_analysisCurrentFcInput
                                                       : m_analysisSpeedFcInput;
                if (target) {
                    target->setText(QString::number(fc, 'f', fc < 100.0 ? 2 : 1));
                }
            } else {
                text += QStringLiteral("，未找到 -3dB 点");
            }
        }
        resetSweepUi(false, text);

        // The firmware already dropped the excitation; make sure the power stage
        // is off as well.
        QTimer::singleShot(0, this, [this]() {
            if (!m_serial || !m_serial->isOpen()) {
                return;
            }
            float confirmedMode = 0.0f;
            if (writeModeCommand(0, &confirmedMode)) {
                applyDeviceStatus(int(std::lround(confirmedMode)), m_deviceErrorRaw);
            }
        });
        return;
    }
}
