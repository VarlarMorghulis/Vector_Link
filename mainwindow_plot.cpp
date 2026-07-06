#include "mainwindow.h"

#include <QAction>
#include <QColor>
#include <QGridLayout>
#include <QMenu>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
constexpr int MaxWaveChannels = 5;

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
        padding: 5px 24px 5px 20px;
    }
    QMenu::item:selected {
        background: #eef4ff;
        color: #111827;
    }
    QMenu::item:disabled {
        color: #94a3b8;
    }
)";
}
QWidget *MainWindow::createPlotPanel()
{
    auto *panel = new QWidget(m_workArea);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    m_axes.append(createAxis("CURRENT",
                             "",
                             {{"ia", "ia", QColor("#2563eb")},
                              {"ib", "ib", QColor("#16a34a")},
                              {"ic", "ic", QColor("#f97316")},
                              {"id", "id", QColor("#7c3aed")},
                              {"iq", "iq", QColor("#dc2626")},
                              {"i_set", "i_set", QColor("#0891b2")}},
                             {"ia", "ib", "ic"},
                             panel));
    m_axes.append(createAxis("SPEED",
                             "",
                             {{"speed1", "speed1", QColor("#2563eb")},
                              {"speed2", "speed2", QColor("#16a34a")},
                              {"speed_set", "speed_set", QColor("#dc2626")}},
                             {"speed1"},
                             panel));
    m_axes.append(createAxis("POS",
                             "",
                             {{"pos1", "pos1", QColor("#7c3aed")},
                              {"pos2", "pos2", QColor("#f97316")},
                              {"pos_set", "pos_set", QColor("#0891b2")}},
                             {"pos1"},
                             panel));

    for (auto &axis : m_axes) {
        auto *wrap = new QWidget(panel);
        auto *stack = new QGridLayout(wrap);
        stack->setContentsMargins(0, 0, 0, 0);
        stack->setSpacing(0);
        stack->addWidget(axis.plot, 0, 0);

        auto *overlay = new QWidget(wrap);
        overlay->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        overlay->setStyleSheet("background: transparent;");
        auto *overlayLayout = new QVBoxLayout(overlay);
        overlayLayout->setContentsMargins(8, 3, 0, 0);
        overlayLayout->setSpacing(0);
        overlayLayout->addWidget(axis.selector, 0, Qt::AlignLeft | Qt::AlignTop);
        overlayLayout->addStretch();
        stack->addWidget(overlay, 0, 0);
        overlay->raise();

        axis.wrap = wrap;
        layout->addWidget(wrap, 1);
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
    axis.plot = new AxisPlotWidget(parent);
    axis.plot->setAxisInfo(title, unit);
    axis.plot->setAvailableChannels(channels);
    axis.plot->setEnabledChannels(defaults);

    axis.selector = new QToolButton(parent);
    axis.selector->setPopupMode(QToolButton::DelayedPopup);
    axis.selector->setToolButtonStyle(Qt::ToolButtonTextOnly);
    axis.selector->setObjectName("axisSelector");
    axis.selector->setCursor(Qt::PointingHandCursor);
    axis.selector->setMinimumSize(48, 24);
    axis.selector->setMaximumSize(54, 24);

    for (const auto &channel : channels) {
        auto *action = new QAction(channel.label, axis.selector);
        action->setCheckable(true);
        action->setChecked(defaults.contains(channel.name));
        action->setData(channel.name);
        axis.actions.append(action);

        connect(action, &QAction::toggled, this, [this, plot = axis.plot](bool checked) {
            if (checked && enabledChannelCount() > MaxWaveChannels) {
                auto *action = qobject_cast<QAction *>(sender());
                if (action) {
                    action->blockSignals(true);
                    action->setChecked(false);
                    action->blockSignals(false);
                }
                return;
            }

            QStringList enabled;
            for (const auto &axis : m_axes) {
                if (axis.plot != plot) {
                    continue;
                }
                for (auto *item : axis.actions) {
                    if (item->isChecked()) {
                        enabled.append(item->data().toString());
                    }
                }
                break;
            }
            plot->setEnabledChannels(enabled);
            updateChannelAvailability();
        });
    }

    connect(axis.selector, &QToolButton::clicked, this, [this, selector = axis.selector]() {
        for (auto &item : m_axes) {
            if (item.selector != selector) {
                continue;
            }
            if (!item.menu) {
                item.menu = new QMenu(selector);
                item.menu->setStyleSheet(AxisMenuStyle);
                for (auto *action : item.actions) {
                    item.menu->addAction(action);
                }
            }
            item.menu->popup(selector->mapToGlobal(QPoint(0, selector->height())));
            break;
        }
    });

    return axis;
}

int MainWindow::enabledChannelCount() const
{
    int count = 0;
    for (const auto &axis : m_axes) {
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++count;
            }
        }
    }
    return count;
}

void MainWindow::updateChannelAvailability()
{
    const int total = enabledChannelCount();
    for (const auto &axis : m_axes) {
        int axisCount = 0;
        for (auto *action : axis.actions) {
            if (action->isChecked()) {
                ++axisCount;
            }
            action->setEnabled(action->isChecked() || total < MaxWaveChannels);
        }

        if (axis.selector && axis.plot) {
            axis.selector->setText(QString("%1/%2")
                                       .arg(axisCount)
                                       .arg(axis.actions.size()));
        }
    }
}
