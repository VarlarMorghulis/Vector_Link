#include "mainwindow.h"

#include "vectorlinkprotocol.h"
#include "waveforminteraction.h"
#include "waveformuistyle.h"
#include "styledmessagedialog.h"
#include <QDateTime>
#include <QFileDialog>

#include <QAction>
#include <QColor>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <utility>

namespace {
constexpr int WaveButtonSize = WaveformUi::ButtonSize;
constexpr int WaveIconSize = WaveformUi::IconSize;
constexpr double WaveHistorySeconds = 60.0;
constexpr qint64 WaveAutoScaleIntervalMs = 3000;

class WaveChannelSpinBox final : public QSpinBox
{
public:
    explicit WaveChannelSpinBox(QWidget *parent = nullptr)
        : QSpinBox(parent)
    {
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        lineEdit()->setReadOnly(true);
        lineEdit()->setFocusPolicy(Qt::NoFocus);
        lineEdit()->setCursor(Qt::ArrowCursor);
        lineEdit()->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QSpinBox::paintEvent(event);

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(isEnabled() ? QColor(QStringLiteral("#596579"))
                                     : QColor(QStringLiteral("#b8c0cc")));

        const qreal centerX = width() - 10.0;
        painter.drawPolygon(QPolygonF({QPointF(centerX, 5.0),
                                      QPointF(centerX - 3.5, 9.0),
                                      QPointF(centerX + 3.5, 9.0)}));
        painter.drawPolygon(QPolygonF({QPointF(centerX - 3.5, height() - 9.0),
                                      QPointF(centerX + 3.5, height() - 9.0),
                                      QPointF(centerX, height() - 5.0)}));
    }
};

constexpr const char *AxisMenuStyle = R"(
    QMenu {
        background: #ffffff;
        color: #111827;
        border: 1px solid #d7e0ec;
        padding: 4px;
    }
    QMenu::item {
        background: transparent;
        color: #111827;
        padding: 5px 24px 5px 8px;
    }
    QMenu::item:selected {
        background: #eef4ff;
        color: #111827;
    }
    QMenu::item:disabled {
        color: #aeb8c6;
    }
)";

QPixmap wavePixmap(const QString &path, const QColor &color, int logicalSize = WaveIconSize)
{
    return WaveformUi::iconPixmap(path, color, logicalSize);
}

QIcon waveIcon(const QString &path, const QColor &normal = QColor("#2d2d2d"))
{
    return WaveformUi::icon(path, normal);
}

QToolButton *makeWaveButton(QWidget *parent, const QString &path, const QString &tooltip, bool checkable = false)
{
    return WaveformUi::makeButton(parent, path, tooltip, checkable);
}

}

QWidget *MainWindow::createPlotPanel()
{
    m_axes.clear();
    m_waveSelectionOrder.clear();

    auto *panel = new QWidget(m_workArea);
    panel->setObjectName("wavePanel");
    panel->setMinimumSize(0, 0);
    panel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto *grid = new QGridLayout(panel);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(0);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(0, 1);
    grid->setRowStretch(1, 1);

    auto *toolbar = new QWidget(panel);
    toolbar->setObjectName("waveToolbar");
    toolbar->setFixedHeight(26);
    auto *toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(0, 1, 0, 1);
    toolbarLayout->setSpacing(6);

    m_waveRunButton = makeWaveButton(toolbar,
                                     QStringLiteral(":/wave_run.png"),
                                     QStringLiteral("\u542f\u52a8\u6ce2\u5f62\u663e\u793a"),
                                     true);
    m_waveClearButton = makeWaveButton(toolbar,
                                       QStringLiteral(":/wave_clear.png"),
                                       QStringLiteral("\u6e05\u9664\u6240\u6709\u6ce2\u5f62"));
    toolbarLayout->addWidget(m_waveRunButton);
    toolbarLayout->addWidget(m_waveClearButton);
    m_waveSaveButton = WaveformUi::makeButton(toolbar, QStringLiteral(":/save.png"),
                                             QStringLiteral("数据保存（CSV）"));
    m_waveSaveButton->setObjectName(QStringLiteral("waveSaveButton"));
    m_waveSaveButton->setEnabled(false);
    connect(m_waveSaveButton, &QAbstractButton::clicked, this, &MainWindow::exportWaveCsv);
    toolbarLayout->addWidget(m_waveSaveButton);
    toolbarLayout->addStretch(1);

    m_waveAutoScaleButton = makeWaveButton(toolbar,
                                           QStringLiteral(":/wave_auto_scale.png"),
                                           QStringLiteral("\u5750\u6807\u533a\u81ea\u9002\u5e94\u8c03\u8282"),
                                           true);
    m_waveVerticalZoomButton = makeWaveButton(toolbar,
                                              QStringLiteral(":/wave_zoom_vertical.png"),
                                              QStringLiteral("\u4f7f\u80fd\u7eb5\u8f74\u7f29\u653e"),
                                              true);
    m_waveHorizontalZoomButton = makeWaveButton(toolbar,
                                                QStringLiteral(":/wave_zoom_horizontal.png"),
                                                QStringLiteral("\u4f7f\u80fd\u6a2a\u8f74\u7f29\u653e"),
                                                true);
    m_waveAutoScaleButton->setChecked(true);
    m_waveVerticalZoomButton->setChecked(true);
    m_waveHorizontalZoomButton->setChecked(true);
    toolbarLayout->addWidget(m_waveAutoScaleButton);
    toolbarLayout->addWidget(m_waveVerticalZoomButton);
    toolbarLayout->addWidget(m_waveHorizontalZoomButton);
    toolbarLayout->addSpacing(4);

    auto *limitLabel = new QLabel(QStringLiteral("channel num"), toolbar);
    limitLabel->setObjectName("waveChannelLimitLabel");
    m_waveChannelLimitSpin = new WaveChannelSpinBox(toolbar);
    m_waveChannelLimitSpin->setRange(3, VectorLinkProtocol::StreamMaxChannels);
    m_waveChannelLimitSpin->setSingleStep(1);
    m_waveChannelLimitSpin->setValue(5);
    m_waveChannelLimitSpin->setFixedSize(58, 24);
    m_waveChannelLimitSpin->setAlignment(Qt::AlignCenter);
    m_waveChannelLimitSpin->setStyleSheet(QStringLiteral(
        "QSpinBox {"
        " background:#ffffff; border:1px solid #d7e0ec; border-radius:4px;"
        " padding:1px 20px 1px 6px; selection-background-color:transparent; selection-color:#111827;"
        "}"
        "QSpinBox:focus { border-color:#8aaef5; }"
        "QSpinBox::up-button, QSpinBox::down-button {"
        " subcontrol-origin:border; width:20px; background:transparent; border:none;"
        "}"
        "QSpinBox::up-button { subcontrol-position:top right; }"
        "QSpinBox::down-button { subcontrol-position:bottom right; }"
        "QSpinBox::up-button:pressed, QSpinBox::down-button:pressed { background:transparent; }"));
    toolbarLayout->addWidget(limitLabel);
    toolbarLayout->addWidget(m_waveChannelLimitSpin);
    grid->addWidget(toolbar, 0, 0);

    auto *plotColumn = new QWidget(panel);
    plotColumn->setObjectName("wavePlotColumn");
    plotColumn->setMinimumSize(0, 0);
    plotColumn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    auto *plotLayout = new QVBoxLayout(plotColumn);
    plotLayout->setContentsMargins(0, 0, 0, 0);
    plotLayout->setSpacing(6);

    const QList<QColor> palette = {
        QColor("#FF0080"), QColor("#00963C"), QColor("#0000FF"), QColor("#F5BE32"),
        QColor("#CD2D9B"), QColor("#00C8FF"), QColor("#FF6A00")
    };

    m_axes.append(createAxis(QStringLiteral("current"),
                             QStringLiteral("A"),
                             {{QStringLiteral("ia"), QStringLiteral("ia"), palette[0], 0x0030, false, PlotEncoderRequirement::None},
                              {QStringLiteral("ib"), QStringLiteral("ib"), palette[1], 0x0032, false, PlotEncoderRequirement::None},
                              {QStringLiteral("ic"), QStringLiteral("ic"), palette[2], 0x0034, false, PlotEncoderRequirement::None},
                              {QStringLiteral("id"), QStringLiteral("id"), palette[3], 0x0036, false, PlotEncoderRequirement::None},
                              {QStringLiteral("iq"), QStringLiteral("iq"), palette[4], 0x0038, false, PlotEncoderRequirement::None},
                              {QStringLiteral("i ref"), QStringLiteral("i ref"), palette[5], 0x0002, false, PlotEncoderRequirement::None},
                              {QStringLiteral("vbus"), QStringLiteral("vbus"), palette[6], 0x002C, true, PlotEncoderRequirement::None}},
                             {QStringLiteral("ia"), QStringLiteral("ib"), QStringLiteral("ic")},
                             plotColumn));
    m_axes.last().plot->setAxisInfo(QStringLiteral("current"),
                                    QStringLiteral("A"),
                                    QStringLiteral("voltage"),
                                    QStringLiteral("V"));
    m_axes.last().plot->setDefaultRanges(-5.0, 5.0, 2.5, 0.0, 20.0, 5.0);

    m_axes.append(createAxis(QStringLiteral("speed"),
                             QStringLiteral("Turn/s"),
                             {{QStringLiteral("speed onboard"), QStringLiteral("speed onboard"), palette[0], 0x003A, false, PlotEncoderRequirement::OnBoard},
                              {QStringLiteral("speed external"), QStringLiteral("speed external"), palette[1], 0x003E, false, PlotEncoderRequirement::External},
                              {QStringLiteral("speed_sensorless"), QStringLiteral("speed_sensorless"), palette[2], 0x0060, false, PlotEncoderRequirement::None},
                              {QStringLiteral("speed ref"), QStringLiteral("speed ref"), palette[3], 0x0004, false, PlotEncoderRequirement::None}},
                             {QStringLiteral("speed external")},
                             plotColumn));
    m_axes.last().plot->setDefaultRanges(0.0, 20.0, 5.0);

    m_axes.append(createAxis(QStringLiteral("pos"),
                             QStringLiteral("Turns"),
                             {{QStringLiteral("pos m on board"), QStringLiteral("pos m on board"), palette[0], 0x003C, false, PlotEncoderRequirement::OnBoard},
                              {QStringLiteral("pos e on board"), QStringLiteral("pos e on board"), palette[1], 0x005C, false, PlotEncoderRequirement::OnBoard},
                              {QStringLiteral("pos m external"), QStringLiteral("pos m external"), palette[2], 0x0040, false, PlotEncoderRequirement::External},
                              {QStringLiteral("pos e external"), QStringLiteral("pos e external"), palette[3], 0x005E, false, PlotEncoderRequirement::External},
                              {QStringLiteral("pos_e_sensorless"), QStringLiteral("pos_e_sensorless"), palette[4], 0x0062, false, PlotEncoderRequirement::None},
                              {QStringLiteral("pos ref"), QStringLiteral("pos ref"), palette[5], 0x0006, false, PlotEncoderRequirement::None}},
                             {QStringLiteral("pos m external")},
                             plotColumn));
    m_axes.last().plot->setDefaultRanges(0.0, 100.0, 25.0);
    m_axes.last().plot->setAutoScaleMinimumTickScale(0.0001);

    for (AxisUi &axis : m_axes) {
        plotLayout->addWidget(axis.wrap, 1);
        for (QAction *action : axis.actions) {
            if (action->isChecked()) {
                m_waveSelectionOrder.append(action->data().toString());
            }
        }
        connect(axis.plot, &AxisPlotWidget::userInteractionStarted, this, [this]() {
            m_waveInteractionActive = true;
            if (!m_waveAutoScaleElapsed.isValid()) {
                m_waveAutoScaleElapsed.start();
            }
            m_waveNextAutoScaleMs = m_waveAutoScaleElapsed.elapsed() + WaveAutoScaleIntervalMs;
        });
        connect(axis.plot,
                &AxisPlotWidget::userInteractionFinished,
                this,
                [this](double timeSpan) {
            m_waveInteractionActive = false;
            if (timeSpan > 0.0) {
                m_waveTimeSpan = timeSpan;
            }
            if (!m_waveAutoScaleElapsed.isValid()) {
                m_waveAutoScaleElapsed.start();
            }
            m_waveNextAutoScaleMs = m_waveAutoScaleElapsed.elapsed() + WaveAutoScaleIntervalMs;
            m_waveAutoScaleDue = false;
            if (m_waveRunning) {
                for (AxisUi &item : m_axes) {
                    item.plot->setLatestTime(m_waveLastTime);
                    item.plot->followLatest(m_waveTimeSpan, false);
                    item.plot->queueReplot();
                }
            }
        });
        connect(axis.plot,
                &AxisPlotWidget::timeRangeChanged,
                this,
                [this, source = axis.plot](double lower, double upper) {
            if (m_waveSyncingTimeRange) {
                return;
            }
            m_waveSyncingTimeRange = true;
            const double span = upper - lower;
            if (m_waveInteractionActive && span > 0.0) {
                m_waveTimeSpan = span;
            }
            for (AxisUi &other : m_axes) {
                if (other.plot != source) {
                    other.plot->setLatestTime(m_waveLastTime);
                    other.plot->setTimeRange(lower, upper, false);
                    other.plot->queueReplot();
                }
            }
            m_waveSyncingTimeRange = false;
        });
    }
    grid->addWidget(plotColumn, 1, 0);

    m_waveTemperatureBar = new WaveTemperatureBar(panel);
    grid->addWidget(m_waveTemperatureBar, 2, 0);

    connect(m_waveRunButton, &QAbstractButton::toggled, this, [this](bool checked) {
        if (checked) {
            startWaveStreaming();
        } else {
            stopWaveStreaming(true);
        }
    });
    connect(m_waveClearButton, &QAbstractButton::clicked, this, &MainWindow::clearWaveData);
    connect(m_waveChannelLimitSpin, &QSpinBox::valueChanged, this, [this](int limit) {
        while (enabledChannelCount() > limit && !m_waveSelectionOrder.isEmpty()) {
            const QString name = m_waveSelectionOrder.takeLast();
            for (AxisUi &axis : m_axes) {
                for (QAction *action : axis.actions) {
                    if (action->data().toString() == name && action->isChecked()) {
                        action->setChecked(false);
                        break;
                    }
                }
            }
        }
        updateChannelAvailability();
        if (m_waveRunning) {
            reconfigureWaveStreaming();
        }
    });
    connect(m_waveAutoScaleButton, &QAbstractButton::toggled, this, [this](bool checked) {
        m_waveAutoScale = checked;
        for (AxisUi &axis : m_axes) {
            axis.plot->setAutoScaleEnabled(checked);
        }
        if (checked) {
            for (AxisUi &axis : m_axes) {
                axis.plot->rescaleVisible();
                axis.plot->queueReplot();
            }
            if (!m_waveAutoScaleElapsed.isValid()) {
                m_waveAutoScaleElapsed.start();
            }
            m_waveNextAutoScaleMs = m_waveAutoScaleElapsed.elapsed() + WaveAutoScaleIntervalMs;
            m_waveAutoScaleDue = false;
        }
        updateWaveIconStates();
    });
    connect(m_waveVerticalZoomButton, &QAbstractButton::toggled, this, [this](bool checked) {
        m_waveVerticalZoom = checked;
        for (AxisUi &axis : m_axes) {
            axis.plot->setZoomDirections(m_waveHorizontalZoom, m_waveVerticalZoom);
        }
        updateWaveIconStates();
    });
    connect(m_waveHorizontalZoomButton, &QAbstractButton::toggled, this, [this](bool checked) {
        m_waveHorizontalZoom = checked;
        for (AxisUi &axis : m_axes) {
            axis.plot->setZoomDirections(m_waveHorizontalZoom, m_waveVerticalZoom);
        }
        updateWaveIconStates();
    });

    m_waveRenderTimer = new QTimer(panel);
    m_waveRenderTimer->setTimerType(Qt::PreciseTimer);
    m_waveRenderTimer->setInterval(20);
    connect(m_waveRenderTimer, &QTimer::timeout, this, &MainWindow::renderPendingWaveSamples);
    m_waveRenderTimer->start();
    m_waveAutoScaleElapsed.start();
    m_waveNextAutoScaleMs = WaveAutoScaleIntervalMs;

    updateChannelAvailability();
    updateWaveLegends();
    updateWaveControlStates();
    updateWaveIconStates();
    if (m_serial && m_serial->isOpen()) {
        queryWaveCapabilities();
    }
    return panel;
}

MainWindow::AxisUi MainWindow::createAxis(const QString &title,
                                          const QString &unit,
                                          const QList<PlotChannel> &channels,
                                          const QStringList &defaults,
                                          QWidget *parent)
{
    AxisUi axis;
    axis.channels = channels;
    auto *card = new QFrame(parent);
    card->setObjectName("waveAxisCard");
    card->setMinimumWidth(0);
    card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    card->setStyleSheet(QStringLiteral(
        "QFrame#waveAxisCard { background:#ffffff; border:1px solid #d6dee9; border-radius:7px; }"));
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(1, 1, 1, 1);
    cardLayout->setSpacing(0);

    auto *header = new QWidget(card);
    header->setFixedHeight(26);
    header->setStyleSheet(QStringLiteral("background:#ffffff; border-bottom:1px solid #e8eef6;"));
    auto *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(4, 1, 4, 1);
    headerLayout->setSpacing(0);

    axis.selector = makeWaveButton(header,
                                   QStringLiteral(":/wave_select.png"),
                                   QStringLiteral("\u9009\u62e9\u6ce2\u5f62\u53d8\u91cf"));
    headerLayout->addWidget(axis.selector, 0, Qt::AlignVCenter);
    headerLayout->addSpacing(AxisPlotWidget::PlotAreaLeftMargin - 4 - WaveButtonSize);
    axis.legendContainer = new QWidget(header);
    axis.legendContainer->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
    axis.legendContainer->setMinimumWidth(0);
    axis.legendContainer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    axis.legendLayout = new QHBoxLayout(axis.legendContainer);
    axis.legendLayout->setContentsMargins(0, 0, 0, 0);
    axis.legendLayout->setSpacing(4);
    headerLayout->addWidget(axis.legendContainer, 1);
    cardLayout->addWidget(header);

    axis.plot = new AxisPlotWidget(card);
    axis.plot->setAxisInfo(title, unit);
    axis.plot->setAvailableChannels(channels);
    axis.plot->setEnabledChannels(defaults);
    cardLayout->addWidget(axis.plot, 1);

    for (const PlotChannel &channel : channels) {
        auto *action = new QAction(waveIcon(QStringLiteral(":/wave_hidden.png")), channel.label, axis.selector);
        action->setCheckable(true);
        action->setChecked(defaults.contains(channel.name));
        action->setData(channel.name);
        axis.actions.append(action);

        connect(action, &QAction::toggled, this, [this, plot = axis.plot](bool checked) {
            auto *changedAction = qobject_cast<QAction *>(sender());
            if (!changedAction) {
                return;
            }
            const QString name = changedAction->data().toString();
            const int limit = m_waveChannelLimitSpin ? m_waveChannelLimitSpin->value() : 5;
            if (checked && enabledChannelCount() > limit) {
                const QSignalBlocker blocker(changedAction);
                changedAction->setChecked(false);
                return;
            }

            m_waveSelectionOrder.removeAll(name);
            if (checked) {
                m_waveSelectionOrder.append(name);
            }

            QStringList enabled;
            for (const AxisUi &item : m_axes) {
                if (item.plot != plot) {
                    continue;
                }
                for (QAction *action : item.actions) {
                    if (action->isChecked()) {
                        enabled.append(action->data().toString());
                    }
                }
            }
            plot->setEnabledChannels(enabled);
            updateChannelAvailability();
            updateWaveLegends();
            if (m_waveRunning) {
                reconfigureWaveStreaming();
            }
        });
    }

    connect(axis.selector, &QToolButton::clicked, this, [this, selector = axis.selector]() {
        for (AxisUi &item : m_axes) {
            if (item.selector != selector) {
                continue;
            }
            if (!item.menu) {
                item.menu = new QMenu(selector);
                item.menu->setStyleSheet(AxisMenuStyle);
                for (QAction *action : item.actions) {
                    item.menu->addAction(action);
                }
            }
            updateChannelAvailability();
            item.menu->popup(selector->mapToGlobal(QPoint(0, selector->height())));
            break;
        }
        if (m_serial && m_serial->isOpen()) {
            queryWaveCapabilities();
        }
    });

    axis.wrap = card;
    return axis;
}

int MainWindow::enabledChannelCount() const
{
    int count = 0;
    for (const AxisUi &axis : m_axes) {
        for (QAction *action : axis.actions) {
            if (action->isChecked()) {
                ++count;
            }
        }
    }
    return count;
}

QVector<quint16> MainWindow::selectedWaveChannelIds() const
{
    QVector<quint16> result;
    for (const AxisUi &axis : m_axes) {
        for (const PlotChannel &channel : axis.channels) {
            for (QAction *action : axis.actions) {
                if (action->data().toString() == channel.name && action->isChecked()) {
                    result.append(channel.channelId);
                    break;
                }
            }
        }
    }
    return result;
}

QString MainWindow::waveNameForChannelId(quint16 channelId) const
{
    for (const AxisUi &axis : m_axes) {
        for (const PlotChannel &channel : axis.channels) {
            if (channel.channelId == channelId) {
                return channel.name;
            }
        }
    }
    return {};
}

void MainWindow::rebuildWaveChannelRoutes()
{
    m_waveActiveChannelRoutes.clear();
    m_waveActiveChannelRoutes.reserve(m_waveActiveChannelIds.size());
    for (quint16 channelId : m_waveActiveChannelIds) {
        WaveChannelRoute route;
        for (int axisIndex = 0; axisIndex < m_axes.size() && route.axisIndex < 0; ++axisIndex) {
            for (const PlotChannel &channel : m_axes.at(axisIndex).channels) {
                if (channel.channelId == channelId) {
                    route.axisIndex = axisIndex;
                    route.name = channel.name;
                    break;
                }
            }
        }
        m_waveActiveChannelRoutes.append(route);
    }
}

void MainWindow::updateChannelAvailability()
{
    const int limit = m_waveChannelLimitSpin ? m_waveChannelLimitSpin->value() : 5;
    const auto channelFor = [](const AxisUi &axis, const QString &name) -> const PlotChannel * {
        for (const PlotChannel &channel : axis.channels) {
            if (channel.name == name) {
                return &channel;
            }
        }
        return nullptr;
    };

    for (AxisUi &axis : m_axes) {
        for (QAction *action : axis.actions) {
            const PlotChannel *channel = channelFor(axis, action->data().toString());
            bool encoderAvailable = true;
            if (channel && channel->encoderRequirement == PlotEncoderRequirement::OnBoard) {
                encoderAvailable = (m_waveEncoderMask & 0x01U) != 0U;
            } else if (channel && channel->encoderRequirement == PlotEncoderRequirement::External) {
                encoderAvailable = (m_waveEncoderMask & 0x02U) != 0U;
            }
            if (!encoderAvailable && action->isChecked()) {
                const QSignalBlocker blocker(action);
                action->setChecked(false);
                m_waveSelectionOrder.removeAll(action->data().toString());
            }
        }
    }

    const int total = enabledChannelCount();
    for (AxisUi &axis : m_axes) {
        QStringList enabled;
        for (QAction *action : axis.actions) {
            const PlotChannel *channel = channelFor(axis, action->data().toString());
            bool encoderAvailable = true;
            if (channel && channel->encoderRequirement == PlotEncoderRequirement::OnBoard) {
                encoderAvailable = (m_waveEncoderMask & 0x01U) != 0U;
            } else if (channel && channel->encoderRequirement == PlotEncoderRequirement::External) {
                encoderAvailable = (m_waveEncoderMask & 0x02U) != 0U;
            }
            action->setEnabled(encoderAvailable && (action->isChecked() || total < limit));
            action->setIcon(waveIcon(action->isChecked()
                                         ? QStringLiteral(":/wave_visible.png")
                                         : QStringLiteral(":/wave_hidden.png")));
            if (action->isChecked()) {
                enabled.append(action->data().toString());
            }
        }
        axis.plot->setEnabledChannels(enabled);
    }
    updateWaveLegends();
    updateWaveControlStates();
}

void MainWindow::updateWaveLegends()
{
    for (AxisUi &axis : m_axes) {
        if (!axis.legendLayout) {
            continue;
        }
        while (QLayoutItem *item = axis.legendLayout->takeAt(0)) {
            if (item->widget()) {
                item->widget()->deleteLater();
            }
            delete item;
        }
        for (const PlotChannel &channel : axis.channels) {
            if (!axis.plot->enabledChannels().contains(channel.name)) {
                continue;
            }
            auto *tab = new QFrame(axis.legendContainer);
            tab->setObjectName(QStringLiteral("waveLegendTab"));
            tab->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
            tab->setStyleSheet(QStringLiteral(
                "QFrame#waveLegendTab { background:#ffffff; border:none; border-left:3px solid #d8e1ed; border-radius:0; }"));
            auto *layout = new QHBoxLayout(tab);
            layout->setContentsMargins(3, 0, 4, 0);
            layout->setSpacing(3);
            auto *icon = new QLabel(tab);
            icon->setStyleSheet(QStringLiteral("background:transparent; border:none;"));
            icon->setAlignment(Qt::AlignCenter);
            icon->setPixmap(wavePixmap(QStringLiteral(":/wave_legend.png"), QColor("#2d2d2d"), 14));
            icon->setFixedSize(16, 16);
            auto *text = new QLabel(channel.label, tab);
            QFont textFont = text->font();
            textFont.setPixelSize(10);
            text->setFont(textFont);
            text->setStyleSheet(QStringLiteral("color:%1; border:none; background:transparent;")
                                    .arg(channel.color.name()));
            layout->addWidget(icon);
            layout->addWidget(text);
            tab->setFixedHeight(18);
            axis.legendLayout->addWidget(tab, 0, Qt::AlignVCenter);
        }
        axis.legendLayout->addStretch(1);
    }
}

void MainWindow::updateWaveControlStates()
{
    if (m_waveSaveButton) {
        bool hasData = false;
        for (const AxisUi &axis : m_axes) hasData |= axis.plot->hasEnabledData();
        m_waveSaveButton->setEnabled(hasData);
    }
    const bool connected = m_serial && m_serial->isOpen();
    if (m_waveRunButton) {
        const QSignalBlocker blocker(m_waveRunButton);
        m_waveRunButton->setChecked(m_waveRunning || m_waveStartPending);
        m_waveRunButton->setEnabled(connected && enabledChannelCount() > 0);
        m_waveRunButton->setToolTip(m_waveRunning
                                        ? QStringLiteral("\u6682\u505c\u6ce2\u5f62\u663e\u793a")
                                        : QStringLiteral("\u542f\u52a8\u6ce2\u5f62\u663e\u793a"));
    }
}

void MainWindow::updateWaveIconStates()
{
    auto apply = [](QAbstractButton *button, const QString &path, bool active) {
        if (!button) {
            return;
        }
        button->setIcon(waveIcon(path, active ? QColor("#2d2d2d") : QColor("#b8c0cc")));
        button->setIconSize(QSize(WaveIconSize, WaveIconSize));
    };
    apply(m_waveAutoScaleButton, QStringLiteral(":/wave_auto_scale.png"), m_waveAutoScale);
    apply(m_waveVerticalZoomButton, QStringLiteral(":/wave_zoom_vertical.png"), m_waveVerticalZoom);
    apply(m_waveHorizontalZoomButton, QStringLiteral(":/wave_zoom_horizontal.png"), m_waveHorizontalZoom);
}

void MainWindow::queryWaveCapabilities()
{
    if (!m_serial || !m_serial->isOpen() || m_firmwareUploadActive) {
        return;
    }
    m_waveQuerySeq = ++m_waveProtocolSeq;
    m_serial->write(VectorLinkProtocol::buildStreamQueryFrame(m_waveQuerySeq));
}

void MainWindow::startWaveStreaming()
{
    if (!m_serial || !m_serial->isOpen()) {
        updateWaveControlStates();
        return;
    }
    const QVector<quint16> ids = selectedWaveChannelIds();
    const QByteArray frame = VectorLinkProtocol::buildStreamStartFrame(ids, ++m_waveProtocolSeq);
    if (frame.isEmpty()) {
        updateWaveControlStates();
        return;
    }
    m_waveStartSeq = m_waveProtocolSeq;
    m_waveStartPending = true;
    m_waveSegmentStarted = false;
    m_waveHaveExpectedSampleId = false;
    m_serial->write(frame);
    updateWaveControlStates();
}

void MainWindow::stopWaveStreaming(bool sendCommand)
{
    if (sendCommand && m_serial && m_serial->isOpen() && (m_waveRunning || m_waveStartPending)) {
        m_serial->write(VectorLinkProtocol::buildStreamStopFrame(++m_waveProtocolSeq));
    }
    m_waveRunning = false;
    m_waveStartPending = false;
    m_waveElapsedOffset = m_waveLastTime;
    m_waveSegmentStarted = false;
    m_waveHaveExpectedSampleId = false;
    m_pendingWaveSamples.clear();
    updateWaveControlStates();
}

void MainWindow::clearWaveData()
{
    m_pendingWaveSamples.clear();
    m_waveElapsedOffset = 0.0;
    m_waveLastTime = 0.0;
    m_waveSegmentStarted = false;
    m_waveHaveExpectedSampleId = false;
    m_waveTimeSpan = 5.0;
    m_waveInteractionActive = false;
    m_waveAutoScaleDue = true;
    if (!m_waveAutoScaleElapsed.isValid()) {
        m_waveAutoScaleElapsed.start();
    }
    m_waveNextAutoScaleMs = m_waveAutoScaleElapsed.elapsed();
    for (AxisUi &axis : m_axes) {
        axis.plot->clearData();
    }
    updateWaveControlStates();
}

void MainWindow::exportWaveCsv()
{
    renderPendingWaveSamples();
    QVector<WaveformCsv::Channel> snapshot;
    bool hasData = false;
    for (int axisIndex = 0; axisIndex < m_axes.size(); ++axisIndex) {
        const AxisUi &axis = m_axes[axisIndex];
        const QStringList enabled = axis.plot->enabledChannels();
        for (const PlotChannel &channel : axis.channels) {
            if (!enabled.contains(channel.name)) continue;
            const QString unit = axisIndex == 0 ? (channel.rightAxis ? QStringLiteral("V") : QStringLiteral("A"))
                                 : axisIndex == 1 ? QStringLiteral("Turns/s") : QStringLiteral("Turns");
            WaveformCsv::Channel column;
            column.header = channel.label + QStringLiteral(" (") + unit + QLatin1Char(')');
            column.samples = axis.plot->channelSnapshot(channel.name, qMax(0.0, m_waveLastTime - WaveHistorySeconds));
            hasData |= !column.samples.isEmpty();
            snapshot.append(std::move(column));
        }
    }
    if (!hasData) return;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("保存波形数据"),
        csvExportPath(QStringLiteral("waveform_%1.csv").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")))),
        QStringLiteral("CSV 文件 (*.csv)"));
    if (path.isEmpty()) return;
    if (!WaveformCsv::save(path, snapshot)) {
        StyledMessageDialog::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法写入所选文件。"));
    }
}

void MainWindow::reconfigureWaveStreaming()
{
    if (!m_waveRunning || !m_serial || !m_serial->isOpen()) {
        return;
    }
    m_waveElapsedOffset = m_waveLastTime;
    m_waveSegmentStarted = false;
    m_waveHaveExpectedSampleId = false;
    startWaveStreaming();
}

void MainWindow::handleStreamConfigFrame(quint8 seq, quint8 status, const QByteArray &payload)
{
    VectorLinkProtocol::StreamConfig config;
    if (!VectorLinkProtocol::parseStreamConfigPayload(payload, &config)) {
        return;
    }

    const quint8 previousMask = m_waveEncoderMask;
    m_waveEncoderMask = config.encoderMask;
    updateChannelAvailability();

    if (m_waveStartPending && seq == m_waveStartSeq) {
        m_waveStartPending = false;
        if (status == 0 && config.accepted && !config.channelIds.isEmpty()) {
            if (!m_pendingWaveSamples.isEmpty()) {
                renderPendingWaveSamples();
            }
            m_waveActiveChannelIds = config.channelIds;
            rebuildWaveChannelRoutes();
            m_waveRunning = true;
            m_waveSegmentStarted = false;
            m_waveHaveExpectedSampleId = false;
        } else if (config.channelIds.isEmpty()) {
            m_waveRunning = false;
        } else {
            if (!m_pendingWaveSamples.isEmpty()) {
                renderPendingWaveSamples();
            }
            m_waveActiveChannelIds = config.channelIds;
            rebuildWaveChannelRoutes();
            m_waveRunning = true;
        }
    }

    if (previousMask != m_waveEncoderMask && m_waveRunning) {
        const QVector<quint16> selected = selectedWaveChannelIds();
        if (selected != m_waveActiveChannelIds) {
            reconfigureWaveStreaming();
        }
    }
    updateWaveControlStates();
}

void MainWindow::handleStreamDataFrame(const QByteArray &payload)
{
    if (!m_waveRunning) {
        return;
    }

    VectorLinkProtocol::StreamSample sample;
    if (!VectorLinkProtocol::parseStreamDataPayload(payload, &sample) ||
        sample.values.size() != m_waveActiveChannelIds.size()) {
        return;
    }

    if (m_waveHaveExpectedSampleId && sample.sampleId != m_waveExpectedSampleId) {
        m_waveDroppedSamples += quint16(sample.sampleId - m_waveExpectedSampleId);
    }
    m_waveExpectedSampleId = quint16(sample.sampleId + 1U);
    m_waveHaveExpectedSampleId = true;

    if (!m_waveSegmentStarted) {
        m_waveSegmentTimestampBaseUs = sample.timestampUs;
        m_waveSegmentStarted = true;
    }
    const quint32 deltaUs = sample.timestampUs - m_waveSegmentTimestampBaseUs;

    PendingWaveSample pending;
    pending.timeSeconds = m_waveElapsedOffset + double(deltaUs) / 1000000.0;
    pending.temperatureC = sample.temperatureC;
    pending.validMask = sample.validMask;
    pending.values = std::move(sample.values);
    m_waveLastTime = pending.timeSeconds;
    m_pendingWaveSamples.append(std::move(pending));
}

void MainWindow::renderPendingWaveSamples()
{
    if (m_pendingWaveSamples.isEmpty()) {
        return;
    }
    QVector<PendingWaveSample> samples;
    samples.swap(m_pendingWaveSamples);

    QVector<QHash<QString, PlotSeriesBatch>> axisBatches(m_axes.size());
    for (const PendingWaveSample &sample : samples) {
        const int valueCount = qMin(sample.values.size(), m_waveActiveChannelRoutes.size());
        for (int valueIndex = 0; valueIndex < valueCount; ++valueIndex) {
            if ((sample.validMask & (1U << valueIndex)) == 0U) {
                continue;
            }
            const WaveChannelRoute &route = m_waveActiveChannelRoutes.at(valueIndex);
            if (route.axisIndex < 0 || route.axisIndex >= axisBatches.size()) {
                continue;
            }
            const double value = sample.values.at(valueIndex);
            if (!qIsFinite(value)) {
                continue;
            }
            PlotSeriesBatch &batch = axisBatches[route.axisIndex][route.name];
            if (batch.keys.isEmpty()) {
                batch.keys.reserve(samples.size());
                batch.values.reserve(samples.size());
            }
            batch.keys.append(sample.timeSeconds);
            batch.values.append(value);
        }
    }
    if (m_waveTemperatureBar) {
        m_waveTemperatureBar->setTemperature(samples.constLast().temperatureC);
        m_waveTemperatureBar->setAvailable(true);
    }

    const double trimTime = qMax(0.0, m_waveLastTime - WaveHistorySeconds);
    bool autoScaleCheck = false;
    if (m_waveAutoScale && !m_waveInteractionActive) {
        if (!m_waveAutoScaleElapsed.isValid()) {
            m_waveAutoScaleElapsed.start();
        }
        const qint64 now = m_waveAutoScaleElapsed.elapsed();
        autoScaleCheck = m_waveAutoScaleDue || now >= m_waveNextAutoScaleMs;
        if (autoScaleCheck) {
            m_waveAutoScaleDue = false;
            m_waveNextAutoScaleMs = now + WaveAutoScaleIntervalMs;
        }
    }

    QVector<PlotAppendResult> appendResults;
    appendResults.reserve(m_axes.size());
    for (int axisIndex = 0; axisIndex < m_axes.size(); ++axisIndex) {
        appendResults.append(m_axes[axisIndex].plot->appendSamples(axisBatches.at(axisIndex)));
    }

    const WaveformInteraction::Range followRange =
        WaveformInteraction::followLatest(m_waveLastTime, m_waveTimeSpan);
    for (int axisIndex = 0; axisIndex < m_axes.size(); ++axisIndex) {
        AxisUi &axis = m_axes[axisIndex];
        axis.plot->trimBefore(trimTime);
        axis.plot->setLatestTime(m_waveLastTime);
        if (m_waveRunning && !m_waveInteractionActive) {
            axis.plot->setTimeRange(followRange.lower, followRange.upper, false);
            if (m_waveAutoScale) {
                const PlotAppendResult &appendResult = appendResults.at(axisIndex);
                axis.plot->expandVisibleIfClipped(appendResult.leftAxisClipped,
                                                  appendResult.rightAxisClipped);
            }
        }
        if (autoScaleCheck) {
            axis.plot->rescaleVisibleIfNeeded();
        }
        axis.plot->queueReplot();
    }
    updateWaveControlStates();
}
